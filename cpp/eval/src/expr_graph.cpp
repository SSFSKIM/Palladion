#include "palladion/eval/expr_graph.h"

#include "palladion/eval/fields.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/scales.h"
#include "node_marks.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>

#include <flatbuffers/flatbuffers.h>

namespace palladion::eval {

// ------------------------------------------------------------------ marks

namespace {
thread_local std::uint64_t t_slots_cleared = 0;
}  // namespace

std::uint64_t NodeMarks::slots_cleared() { return t_slots_cleared; }

std::vector<std::unique_ptr<NodeMarks::Table>>& NodeMarks::free_tables() {
  thread_local std::vector<std::unique_ptr<Table>> tables;
  return tables;
}

NodeMarks::NodeMarks(std::size_t size) {
  auto& tables = free_tables();
  if (tables.empty()) {
    table_ = std::make_unique<Table>();
  } else {
    table_ = std::move(tables.back());
    tables.pop_back();
  }
  if (table_->slots.size() < size) {
    t_slots_cleared += size - table_->slots.size();
    table_->slots.resize(size);
  }
  if (++table_->walk == 0) {  // wrapped: an old mark could pass for this walk's
    t_slots_cleared += table_->slots.size();
    std::fill(table_->slots.begin(), table_->slots.end(), Slot{});
    table_->walk = 1;
  }
}

NodeMarks::~NodeMarks() { free_tables().push_back(std::move(table_)); }

Graph from_schema(const schema::ExprGraph* graph) {
  Graph g;
  if (graph == nullptr || graph->nodes() == nullptr) return g;
  g.nodes.reserve(graph->nodes()->size());
  for (const schema::ExprNode* n : *graph->nodes()) {
    ExprNode e;
    e.op = n->op();
    e.type = n->type();
    e.a = n->a();
    e.b = n->b();
    e.c = n->c();
    e.value = n->value();
    e.index = n->index();
    if (n->args()) e.args.assign(n->args()->begin(), n->args()->end());
    if (n->resource()) e.resource = n->resource()->index();
    g.nodes.push_back(std::move(e));
  }
  if (const auto* tables = graph->tables())
    for (const schema::Hash256* h : *tables) std::copy(h->bytes()->begin(), h->bytes()->end(), g.contents.emplace_back().bytes.begin());
  if (const auto* folds = graph->folds())
    for (const schema::KernelFold* f : *folds) g.grid_folds.push_back(*f);
  return g;
}

std::optional<Graph> kernel_graph(std::span<const std::uint8_t> bytes,
                                  const std::function<std::span<const std::uint8_t>(const ir::Hash&)>& resource, TablesByContent& tables) {
  if (bytes.empty()) return std::nullopt;
  flatbuffers::Verifier v(bytes.data(), bytes.size());
  if (!v.VerifyBuffer<schema::ExprGraph>(nullptr)) return std::nullopt;
  Graph g = from_schema(flatbuffers::GetRoot<schema::ExprGraph>(bytes.data()));
  for (std::uint32_t i = 0; i < g.contents.size(); ++i) {
    const auto [at, first] = tables.try_emplace(g.contents[i]);
    if (first)
      if (auto t = sampled_table(resource(g.contents[i]))) at->second = std::make_shared<const SampledTable>(std::move(*t));
    if (at->second) g.tables.emplace(i, at->second);
  }
  return g;
}

Graph package_graph(const schema::ScenePackage& package, const PackageResources& resources) {
  Graph g = from_schema(package.composition() ? package.composition()->expr() : nullptr);
  bind_tables(g, package, resources);
  return g;
}

void bind_tables(Graph& g, const schema::ScenePackage& package, const PackageResources& resources) {
  std::map<std::uint32_t, std::shared_ptr<const GridField>> grids;     // by node
  std::map<std::uint32_t, std::shared_ptr<const ColourScale>> colours;  // likewise
  const auto* comp = package.composition();
  const auto* reads = comp ? comp->column_reads() : nullptr;
  for (const ExprNode& n : g.nodes) {
    if (n.op != ExprOp::Field || !reads || n.index >= reads->size() || g.fields.count(n.index)) continue;
    const schema::ColumnRead& r = *reads->Get(n.index);
    const schema::SampledField* f = comp->nodes() && r.table() < comp->nodes()->size() ? comp->nodes()->Get(r.table())->kind_as_SampledField() : nullptr;
    if (!f || !f->columns() || r.column() >= f->columns()->size() || r.component() >= f->columns()->Get(r.column())->width()) continue;
    auto [at, first] = grids.try_emplace(r.table());
    if (first) at->second = grid_field(*f, resources);
    if (at->second) g.fields.emplace(n.index, std::make_shared<const FieldReading>(FieldReading{at->second, r.column(), r.component()}));
  }
  for (const ExprNode& n : g.nodes) {
    if (n.op != ExprOp::ScaleColor || !reads || n.index >= reads->size() || g.scales.count(n.index)) continue;
    const schema::ColumnRead& r = *reads->Get(n.index);
    if (!comp->nodes() || r.table() >= comp->nodes()->size() || r.component() > 3) continue;
    auto [at, first] = colours.try_emplace(r.table());
    if (first) at->second = ColourScale::of(*comp, r.table());
    if (at->second) g.scales.emplace(n.index, std::make_shared<const ScaleReading>(ScaleReading{at->second, r.component()}));
  }
  for (const ExprNode& n : g.nodes) {
    if (n.op != ExprOp::Sampled || n.resource >= resources.count || g.tables.count(n.resource)) continue;
    if (auto t = sampled_table(resources.bytes(n.resource)))
      g.tables.emplace(n.resource, std::make_shared<const SampledTable>(std::move(*t)));
  }
}

Graph part_of(const Graph& graph, std::span<const std::uint32_t> outputs, std::vector<std::uint32_t>& renumbered,
              const std::function<void(ExprNode&)>& leaf,
              const std::function<std::optional<ExprNode>(std::uint32_t)>& instead) {
  NodeMarks placed(graph.nodes.size());  // each with its place in the part
  std::vector<std::uint32_t> stack;
  Graph out;
  constexpr std::uint32_t kWaits = kNone;  // met, its operands not yet all placed
  for (std::uint32_t output : outputs) {
    stack.push_back(output);
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      const ExprNode& from = graph.nodes[x];
      if (placed.mark(x)) {
        if (std::optional<ExprNode> n = instead ? instead(x) : std::nullopt) {
          stack.pop_back();
          placed.value(x) = std::uint32_t(out.nodes.size());
          out.nodes.push_back(std::move(*n));
          continue;
        }
        placed.value(x) = kWaits;
        const ExprNode::Operands operands = from.operands();
        for (std::size_t k = operands.size(); k-- > 0;) stack.push_back(operands[k]);  // the first on top
        continue;
      }
      stack.pop_back();
      if (placed.value(x) != kWaits) continue;
      placed.value(x) = std::uint32_t(out.nodes.size());
      ExprNode n = from;
      for (std::uint32_t* o : {&n.a, &n.b, &n.c})
        if (*o != kNone) *o = placed.value(*o);
      for (std::uint32_t& o : n.args) o = placed.value(o);
      leaf(n);
      out.nodes.push_back(std::move(n));
    }
  }
  renumbered.clear();
  for (std::uint32_t o : outputs) renumbered.push_back(placed.value(o));
  return out;
}

std::uint32_t SameNodes::first(std::uint32_t node) {
  first_.resize(graph_.nodes.size(), kNone);
  std::vector<std::uint32_t> stack{node};
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    if (first_[x] != kNone) {
      stack.pop_back();
      continue;
    }
    const ExprNode& n = graph_.nodes[x];
    const ExprNode::Operands operands = n.operands();
    bool ready = true;
    for (const std::uint32_t o : operands)
      if (first_[o] == kNone) stack.push_back(o), ready = false;
    if (!ready) continue;
    stack.pop_back();
    std::uint64_t key = std::uint64_t(n.op) << 8 | std::uint64_t(n.type);
    const auto add = [&](std::uint64_t v) { key = (key ^ v) * 0x9E3779B97F4A7C15u, key ^= key >> 32; };
    add(std::bit_cast<std::uint64_t>(n.value)), add(std::uint64_t(n.resource) << 32 | n.index), add(operands.size());
    for (const std::uint32_t o : operands) add(first_[o]);
    const auto [from, to] = by_content_.equal_range(key);
    const auto known = std::find_if(from, to, [&](const auto& k) {
      const ExprNode& m = graph_.nodes[k.second];
      return m.op == n.op && m.type == n.type && std::bit_cast<std::uint64_t>(m.value) == std::bit_cast<std::uint64_t>(n.value) &&
             m.index == n.index && m.resource == n.resource &&
             std::ranges::equal(m.operands(), operands, {}, [&](std::uint32_t o) { return first_[o]; }, [&](std::uint32_t o) { return first_[o]; });
    });
    first_[x] = known != to ? known->second : by_content_.emplace(key, x)->second;
  }
  return first_[node];
}

std::unique_ptr<schema::ExprGraphT> to_schema(const Graph& graph) {
  auto out = std::make_unique<schema::ExprGraphT>();
  for (const ExprNode& n : graph.nodes) {
    auto t = std::make_unique<schema::ExprNodeT>();
    t->op = n.op;
    t->type = n.type;
    t->a = n.a;
    t->b = n.b;
    t->c = n.c;
    t->value = n.value;
    t->index = n.index;
    t->args = n.args;
    if (n.resource != kNone) t->resource = std::make_unique<schema::ResourceRef>(n.resource);
    out->nodes.push_back(std::move(t));
  }
  for (const ir::Hash& h : graph.contents) out->tables.emplace_back(flatbuffers::span<const std::uint8_t, 32>(h.bytes));
  out->folds = graph.grid_folds;
  return out;
}

std::vector<std::uint8_t> serialize(const Graph& graph) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  auto t = to_schema(graph);
  fbb.Finish(schema::ExprGraph::Pack(fbb, t.get()));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

namespace {

bool is_scalar_type(ExprType t) { return t == ExprType::F64 || t == ExprType::Bool; }

bool operand_fits(Operand want, const ExprNode& operand) {
  switch (want) {
    case Operand::F64: return operand.type == ExprType::F64;
    case Operand::Bool: return operand.type == ExprType::Bool;
    case Operand::Any: return is_scalar_type(operand.type);
    case Operand::Tuple: return operand.op == ExprOp::Loop && operand.type == ExprType::Tuple;
  }
  return false;
}

std::string at(std::uint32_t i, const ExprNode& n) {
  const char* name = schema::EnumNameExprOp(n.op);
  return "expression node " + std::to_string(i) + " (" + (name && *name ? name : "unknown op") + ")";
}

/// A Sampled node that reads a component its bound table does not have, or a Field one with other operands than its grid's.
std::string component_error(const Graph& graph, std::uint32_t i) {
  const ExprNode& n = graph.nodes[i];
  if (n.op == ExprOp::Field) {
    const auto f = graph.fields.find(n.index);
    if (f == graph.fields.end() || n.args.size() == f->second->operands()) return {};
    if (n.args.size() == f->second->operands() + 1)
      return f->second->field->made(f->second->column) ? "" : at(i, n) + ": is the mean of a field whose numbers are given; only a column that a shader makes has its means";
    return at(i, n) + ": has " + std::to_string(n.args.size()) + " operands, and its grid takes " + std::to_string(f->second->operands());
  }
  if (n.op != ExprOp::Sampled) return {};
  const auto t = graph.tables.find(n.resource);
  if (t == graph.tables.end() || !t->second || n.index < t->second->dims) return {};
  return at(i, n) + ": reads component " + std::to_string(n.index) + " of a sampled function of " +
         std::to_string(t->second->dims);
}

}  // namespace

std::string sampled_error(const Graph& graph) {
  for (std::uint32_t i = 0; i < graph.nodes.size(); ++i)
    if (std::string e = component_error(graph, i); !e.empty()) return e;
  return {};
}

void find_made(const Graph& graph, std::span<NodeFacts> facts) {
  if (std::ranges::none_of(graph.fields, [](const auto& f) { return f.second->field->made(f.second->column); })) return;
  for (std::uint32_t i = 0; i < graph.nodes.size(); ++i) {
    const ExprNode& n = graph.nodes[i];
    if (n.op == ExprOp::Field)
      if (const auto f = graph.fields.find(n.index); f != graph.fields.end()) facts[i].made = f->second->field->made(f->second->column);
    for (const std::uint32_t o : n.operands()) facts[i].made |= facts[o].made;
  }
}

std::string shape_error(const ExprNode& n, std::uint32_t i) {
  const OpRow* row = find_op(static_cast<std::uint32_t>(n.op));
  if (row == nullptr) return "expression node " + std::to_string(i) + ": unknown op " + std::to_string(int(n.op));
  auto fail = [&](const std::string& what) { return at(i, n) + ": " + what; };
  if (row->flags & kOfGrid) {
    if (n.a != kNone || n.b != kNone || n.c != kNone) return fail("a field lists its operands in args");
    if (n.args.size() < 2 || n.args.size() > kMostOperands) return fail("a field takes one to three places, a moment and, of at most two places, the width of a mean");
  } else if (row->flags & kVariadic) {
    if (n.a != kNone || n.b != kNone || n.c != kNone) return fail("a loop lists its operands in args");
    if (n.args.empty() || n.args.size() % 2 != 0) return fail("a loop has m initial values and m updates, m >= 1");
  } else {
    if (!n.args.empty()) return fail("only a loop and a field have args");
    const std::uint32_t slots[3] = {n.a, n.b, n.c};
    for (std::uint32_t k = row->flags & kOfRow ? 1 : 0; k < 3; ++k)
      if (row->flags & kOptional && k >= row->arity ? slots[k] != kNone && slots[k - 1] == kNone : (k < row->arity) != (slots[k] != kNone))
        return fail("takes " + std::to_string(row->arity) + " operand(s) in a, b, c");
  }
  for (std::uint32_t o : n.operands())
    if (o >= i) return fail("an operand does not precede it (topological order)");
  // NodeFacts::params counts Param indices from 1.
  if (n.op == ExprOp::Param && n.index == std::numeric_limits<std::uint32_t>::max())
    return fail("Param index " + std::to_string(n.index) + " is not representable");
  if ((n.op == ExprOp::Sampled) != (n.resource != kNone))
    return fail(n.op == ExprOp::Sampled ? "a sampled function names no resource" : "only a Sampled node names a resource");
  return {};
}

std::vector<NodeFacts> validate(const Graph& graph, std::string& error) {
  const auto& nodes = graph.nodes;
  std::vector<NodeFacts> facts(nodes.size());
  auto fail = [&](std::uint32_t i, const std::string& what) {
    error = at(i, nodes[i]) + ": " + what;
    return std::vector<NodeFacts>{};
  };
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    const ExprNode& n = nodes[i];
    if (std::string e = shape_error(n, i); !e.empty()) {
      error = e;
      return {};
    }
    const OpRow* row = find_op(static_cast<std::uint32_t>(n.op));
    NodeFacts& f = facts[i];
    if (row->flags & kVariadic) {
      if (n.type != ExprType::Tuple) return fail(i, "a loop's type is Tuple");
      if (n.index >= (1u << 24)) return fail(i, "the trip count is 2^24 or more (f32 counts below 2^24 exactly)");
      f.states = static_cast<std::uint32_t>(n.args.size() / 2);
    }
    const ExprNode::Operands ops = n.operands();

    // Types.
    if (row->flags & kVariadic) {
      for (std::uint32_t j = 0; j < f.states; ++j) {
        const ExprType t0 = nodes[n.args[j]].type, t1 = nodes[n.args[f.states + j]].type;
        if (!is_scalar_type(t0) || t0 != t1)
          return fail(i, "state " + std::to_string(j) + "'s initial value and update differ in type or are not scalars");
      }
    } else {
      if ((row->flags & kOfRow) && n.a != kNone && !operand_fits(Operand::F64, nodes[n.a])) return fail(i, "operand 0 has the wrong type");
      for (std::uint32_t k = row->arity; (row->flags & (kOfGrid | kOptional)) && k < ops.size(); ++k)
        if (!operand_fits(Operand::F64, nodes[ops[k]])) return fail(i, "operand " + std::to_string(k) + " has the wrong type");
      for (std::uint32_t k = 0; k < row->arity; ++k)
        if (!operand_fits(row->operands[k], nodes[ops[k]])) return fail(i, "operand " + std::to_string(k) + " has the wrong type");
      switch (n.op) {
        case ExprOp::Const:
          if (!is_scalar_type(n.type)) return fail(i, "a constant is F64 or Bool");
          if (n.type == ExprType::Bool && n.value != 0 && n.value != 1) return fail(i, "a Bool constant is 0 or 1");
          break;
        case ExprOp::Select:
          if (nodes[n.b].type != nodes[n.c].type || n.type != nodes[n.b].type)
            return fail(i, "both branches and the result have one type");
          break;
        case ExprOp::LoopState:
          if (!is_scalar_type(n.type)) return fail(i, "a loop state is F64 or Bool");
          break;
        case ExprOp::LoopResult: {
          const NodeFacts& loop = facts[n.a];
          if (n.index >= loop.states) return fail(i, "reads a state the loop does not have");
          if (n.type != nodes[nodes[n.a].args[n.index]].type) return fail(i, "its type is not the state's");
          break;
        }
        default:
          if (row->result == Operand::F64 && n.type != ExprType::F64) return fail(i, "the result is F64");
          if (row->result == Operand::Bool && n.type != ExprType::Bool) return fail(i, "the result is Bool");
      }
    }
    if (std::string e = component_error(graph, i); !e.empty()) {
      error = std::move(e);
      return {};
    }

    // Facts.
    f.has_time = n.op == ExprOp::Time;
    f.has_read = n.op == ExprOp::Read || n.op == ExprOp::Column;
    f.sampled = n.op == ExprOp::Sampled || n.op == ExprOp::Field || n.op == ExprOp::ScaleColor;
    f.params = n.op == ExprOp::Param ? n.index + 1 : 0;
    for (std::uint32_t o : ops) {
      f.has_time |= facts[o].has_time;
      f.has_read |= facts[o].has_read;
      f.sampled |= facts[o].sampled;
      f.params = std::max(f.params, facts[o].params);
    }
    if (n.op == ExprOp::LoopIndex || n.op == ExprOp::LoopState) {
      f.free = true;
    } else if (n.op == ExprOp::Loop) {
      for (std::uint32_t j = 0; j < f.states; ++j) f.free |= facts[n.args[j]].free;
    } else {
      for (std::uint32_t o : ops) f.free |= facts[o].free;
    }
  }

  // Every LoopState names a state of each loop whose body holds it, with its type.
  std::vector<std::uint32_t> mark(nodes.size(), kNone), stack;
  for (std::uint32_t l = 0; l < nodes.size(); ++l) {
    if (nodes[l].op != ExprOp::Loop) continue;
    const std::uint32_t m = facts[l].states;
    stack.assign(nodes[l].args.begin() + m, nodes[l].args.end());
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      stack.pop_back();
      if (!facts[x].free || mark[x] == l) continue;
      mark[x] = l;
      const ExprNode& n = nodes[x];
      if (n.op == ExprOp::LoopState) {
        if (n.index >= m) return fail(x, "reads state " + std::to_string(n.index) + " of a loop with " + std::to_string(m));
        if (n.type != nodes[nodes[l].args[n.index]].type) return fail(x, "its type is not the loop state's");
      }
      if (n.op == ExprOp::Loop)
        stack.insert(stack.end(), n.args.begin(), n.args.begin() + facts[x].states);
      else
        for (std::uint32_t o : n.operands()) stack.push_back(o);
    }
  }
  return facts;
}

std::vector<Fold> folds_of(const Graph& graph, std::span<const std::uint32_t> outputs) {
  const auto& nodes = graph.nodes;
  if (graph.grid_folds.empty() && std::ranges::none_of(graph.tables, [](const auto& t) { return t.second && t.second->between == schema::SamplesBetween::Straight; })) return {};
  std::vector<std::uint8_t> live(nodes.size(), 0);
  std::vector<std::uint32_t> stack(outputs.begin(), outputs.end());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (live[x]) continue;
    live[x] = 1;
    for (std::uint32_t o : nodes[x].operands()) stack.push_back(o);
  }
  // What each node goes by: u, v, and the leaves of the innermost loop around it.
  constexpr std::uint8_t kWays = 3, kLoop = 4;
  std::vector<std::uint8_t> by(nodes.size(), 0);
  std::vector<std::uint8_t> rises(nodes.size(), 0);  // whether it has a slope: one that goes from whole number to whole number folds nothing
  std::vector<Fold> out;
  const auto one_way = [&](std::uint32_t place) { return rises[place] && (by[place] == 1 || by[place] == 2); };
  const auto put = [&](Fold f) {
    f.axis = by[f.place] - 1u;
    if (std::ranges::find(out, f) == out.end()) out.push_back(f);  // a table's columns are read at one place
  };
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    if (!live[i]) continue;
    const ExprNode& n = nodes[i];
    const ExprNode::Operands ops = n.operands();
    if (n.op == ExprOp::Param) by[i] = n.index < 2 ? std::uint8_t(1u << n.index) : 0;
    if (n.op == ExprOp::LoopIndex || n.op == ExprOp::LoopState) by[i] = kLoop;
    for (std::uint32_t k = 0; k < ops.size(); ++k)  // a loop's updates go by its own leaves, and what comes of it does not
      by[i] |= n.op == ExprOp::Loop && 2 * k >= ops.size() ? by[ops[k]] & kWays : by[ops[k]];
    switch (n.op) {
      case ExprOp::Param: rises[i] = 1; break;
      case ExprOp::Floor:
      case ExprOp::Ceil: break;
      case ExprOp::Select: rises[i] = rises[n.b] || rises[n.c]; break;
      default: rises[i] = n.type != ExprType::Bool && std::ranges::any_of(ops, [&](std::uint32_t o) { return rises[o] != 0; });
    }
    if (n.op != ExprOp::Sampled || !one_way(n.a)) continue;
    const auto t = graph.tables.find(n.resource);
    if (t == graph.tables.end() || !t->second || t->second->between != schema::SamplesBetween::Straight) continue;
    const double last = t->second->count() - 1.;
    put({.place = n.a, .first = t->second->domain_min, .scale = last / (t->second->domain_max - t->second->domain_min), .last = last});
  }
  for (const schema::KernelFold& f : graph.grid_folds)
    if (f.place() < nodes.size() && live[f.place()] && one_way(f.place())) put({.place = f.place(), .last = f.last(), .endless = f.endless()});
  return out;
}

std::uint32_t fold_axes(const Graph& graph, std::span<const std::uint32_t> outputs) {
  std::uint32_t axes = 0;
  for (const Fold& f : folds_of(graph, outputs)) axes |= 1u << f.axis;
  return axes;
}

// ------------------------------------------------------------------ Builder

Builder::E Builder::add(ExprNode n) {
  const std::uint64_t bits = n.op == ExprOp::Const ? std::bit_cast<std::uint64_t>(n.value) : 0;
  auto key = std::make_tuple(int(n.op), int(n.type), n.a, n.b, n.c, bits, n.index, n.args, n.resource);
  auto it = memo_.find(key);
  if (it != memo_.end()) return {this, it->second};
  graph.nodes.push_back(std::move(n));
  const auto id = static_cast<std::uint32_t>(graph.nodes.size() - 1);
  memo_.emplace(std::move(key), id);
  return {this, id};
}

Builder::E Builder::append(ExprNode n) {
  graph.nodes.push_back(std::move(n));
  return {this, std::uint32_t(graph.nodes.size() - 1)};
}
Builder::E Builder::texel(std::uint32_t index, E x, E y) { return add({.op = kFetch, .a = x.id, .b = y.id, .index = index}); }

Builder::E Builder::constant(double v) { return add({.op = ExprOp::Const, .value = v}); }
Builder::E Builder::boolean(bool v) {
  return add({.op = ExprOp::Const, .type = ExprType::Bool, .value = v ? 1.0 : 0.0});
}
Builder::E Builder::time() { return add({.op = ExprOp::Time}); }
Builder::E Builder::param(std::uint32_t i) { return add({.op = ExprOp::Param, .index = i}); }
Builder::E Builder::read(std::uint32_t index) { return add({.op = ExprOp::Read, .index = index}); }
Builder::E Builder::column(std::uint32_t index) { return add({.op = ExprOp::Column, .index = index}); }
Builder::E Builder::column(std::uint32_t index, E row) { return add({.op = ExprOp::Column, .a = row.id, .index = index}); }
Builder::E Builder::field(std::shared_ptr<const FieldReading> reading, std::uint32_t index, std::span<const E> place) {
  if (reading) graph.fields.try_emplace(index, std::move(reading));
  ExprNode n{.op = ExprOp::Field, .index = index};
  for (const E& e : place) n.args.push_back(e.id);
  return add(std::move(n));
}
Builder::E Builder::sampled(std::shared_ptr<const SampledTable> table, std::uint32_t resource, E x, std::uint32_t component) {
  // A resource index names one table, the first bound; none bound: unbound, which a
  // program refuses.
  if (table) graph.tables.try_emplace(resource, std::move(table));
  return add({.op = ExprOp::Sampled, .a = x.id, .index = component, .resource = resource});
}

Builder::E Builder::scale_color(std::shared_ptr<const ScaleReading> reading, std::uint32_t index, E value, E low, E high) {
  if (reading) graph.scales.try_emplace(index, std::move(reading));
  return add({.op = ExprOp::ScaleColor, .a = value.id, .b = low.id, .c = high.id, .index = index});
}
Builder::E Builder::random(std::uint32_t seed, std::span<const E> numbers) {
  const auto at = [&](std::size_t k) { return k < numbers.size() ? numbers[k].id : kNone; };
  return add({.op = ExprOp::Random, .a = at(0), .b = at(1), .c = at(2), .index = seed});
}

Builder::E Builder::op(ExprOp op, E a) {
  const OpRow& row = op_row(op);
  return add({.op = op, .type = row.result == Operand::Bool ? ExprType::Bool : ExprType::F64, .a = a.id});
}
Builder::E Builder::op(ExprOp op, E a, E b) {
  const OpRow& row = op_row(op);
  return add({.op = op, .type = row.result == Operand::Bool ? ExprType::Bool : ExprType::F64, .a = a.id, .b = b.id});
}
Builder::E Builder::op(ExprOp op, E a, E b, E c) {
  const ExprType t = op == ExprOp::Select ? type_of(b.id) : ExprType::F64;
  return add({.op = op, .type = t, .a = a.id, .b = b.id, .c = c.id});
}

std::vector<Builder::E> Builder::loop(std::uint32_t count, std::vector<E> init,
                                      const std::function<std::vector<E>(E, std::span<const E>)>& body) {
  std::vector<E> states;
  for (std::uint32_t j = 0; j < init.size(); ++j)
    states.push_back(add({.op = ExprOp::LoopState, .type = type_of(init[j].id), .index = j}));
  const E k = add({.op = ExprOp::LoopIndex});
  std::vector<E> next = body(k, states);
  ExprNode loop{.op = ExprOp::Loop, .type = ExprType::Tuple, .index = count};
  for (E e : init) loop.args.push_back(e.id);
  for (E e : next) loop.args.push_back(e.id);
  const E l = add(std::move(loop));
  std::vector<E> out;
  for (std::uint32_t j = 0; j < init.size(); ++j)
    out.push_back(add({.op = ExprOp::LoopResult, .type = type_of(init[j].id), .a = l.id, .index = j}));
  return out;
}

E operator+(E a, E b) { return a.b->op(ExprOp::Add, a, b); }
E operator-(E a, E b) { return a.b->op(ExprOp::Sub, a, b); }
E operator*(E a, E b) { return a.b->op(ExprOp::Mul, a, b); }
E operator/(E a, E b) { return a.b->op(ExprOp::Div, a, b); }
E operator-(E a) { return a.b->op(ExprOp::Neg, a); }
E operator+(E a, double k) { return a + a.b->constant(k); }
E operator+(double k, E a) { return a.b->constant(k) + a; }
E operator-(E a, double k) { return a - a.b->constant(k); }
E operator-(double k, E a) { return a.b->constant(k) - a; }
E operator*(E a, double k) { return a * a.b->constant(k); }
E operator*(double k, E a) { return a.b->constant(k) * a; }
E operator/(E a, double k) { return a / a.b->constant(k); }
E operator/(double k, E a) { return a.b->constant(k) / a; }
E pow(E a, E b) { return a.b->op(ExprOp::Pow, a, b); }
E sin(E a) { return a.b->op(ExprOp::Sin, a); }
E cos(E a) { return a.b->op(ExprOp::Cos, a); }
E tan(E a) { return a.b->op(ExprOp::Tan, a); }
E exp(E a) { return a.b->op(ExprOp::Exp, a); }
E log(E a) { return a.b->op(ExprOp::Log, a); }
E sqrt(E a) { return a.b->op(ExprOp::Sqrt, a); }
E abs(E a) { return a.b->op(ExprOp::Abs, a); }
E floor(E a) { return a.b->op(ExprOp::Floor, a); }
E min(E a, E b) { return a.b->op(ExprOp::Min, a, b); }
E max(E a, E b) { return a.b->op(ExprOp::Max, a, b); }
E lt(E a, E b) { return a.b->op(ExprOp::Lt, a, b); }
E eq(E a, E b) { return a.b->op(ExprOp::Eq, a, b); }
E select(E c, E a, E b) { return c.b->op(ExprOp::Select, c, a, b); }

}  // namespace palladion::eval
