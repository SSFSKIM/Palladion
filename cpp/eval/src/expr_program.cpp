#include "palladion/eval/expr_program.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <map>
#include <utility>

#include "line_lanes.h"
#include "node_marks.h"
#include "palladion/eval/fields.h"

namespace palladion::eval {

std::optional<Program> Program::compile(const Graph& graph, std::span<const std::uint32_t> outputs,
                                        std::uint32_t param_count, std::string& error,
                                        std::span<const NodeFacts> facts) {
  const auto& src = graph.nodes;
  const bool checked = !facts.empty();
  // The live subgraph: what the outputs reach, in source order. Its cost is its own size, not the
  // graph's: creating an evaluator compiles every expression of the package from the one graph.
  NodeMarks live(src.size());
  // Kept across calls: an evaluator compiles tens of thousands of expressions.
  thread_local std::vector<std::uint32_t> stack, from_live;
  stack.clear();
  from_live.clear();
  std::size_t operands = 0;
  for (std::uint32_t o : outputs) {
    if (o >= src.size()) {
      error = "output " + std::to_string(o) + " is not a node of the graph";
      return std::nullopt;
    }
    stack.push_back(o);
  }
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (!live.mark(x)) continue;
    from_live.push_back(x);
    // The shape first: what the remapping below follows must be in range and the
    // op's own (a malformed node may carry both a, b, c and args).
    if (!checked)
      if (std::string e = shape_error(src[x], x); !e.empty()) {
        error = e;
        return std::nullopt;
      }
    for (std::uint32_t o : src[x].operands()) stack.push_back(o), ++operands;
  }
  std::sort(from_live.begin(), from_live.end());
  for (std::uint32_t k = 0; k < from_live.size(); ++k) live.value(from_live[k]) = k;
  std::vector<NodeFacts> own;  // of the live nodes, where the caller has none of the graph's
  if (!checked && !from_live.empty()) {
    Graph sub;
    sub.nodes.reserve(from_live.size());
    for (const std::uint32_t at : from_live) {
      ExprNode n = src[at];
      for (std::uint32_t* o : {&n.a, &n.b, &n.c})
        if (*o != kNone) *o = live.value(*o);
      for (std::uint32_t& o : n.args) o = live.value(o);
      if (n.op == ExprOp::Sampled)
        if (const auto t = graph.tables.find(n.resource); t != graph.tables.end()) sub.tables.insert(*t);
      if (n.op == ExprOp::Field)
        if (const auto f = graph.fields.find(n.index); f != graph.fields.end()) sub.fields.insert(*f);
      if (n.op == ExprOp::ScaleColor)
        if (const auto s = graph.scales.find(n.index); s != graph.scales.end()) sub.scales.insert(*s);
      sub.nodes.push_back(std::move(n));
    }
    own = validate(sub, error);
    if (own.empty()) {
      // Name the node by its index in the caller's graph.
      for (std::size_t i = 0; i < from_live.size(); ++i) {
        const std::string local = "expression node " + std::to_string(i) + " ";
        if (error.starts_with(local)) {
          error = "expression node " + std::to_string(from_live[i]) + error.substr(local.size() - 1);
          break;
        }
      }
      return std::nullopt;
    }
  }

  Program p;
  p.param_count_ = param_count;
  p.nodes_.reserve(from_live.size());
  p.top_.reserve(from_live.size());
  p.operands_.reserve(operands);
  p.outputs_.reserve(outputs.size());
  for (std::uint32_t i = 0; i < from_live.size(); ++i) {
    const ExprNode& n = src[from_live[i]];
    const NodeFacts& fact = checked ? facts[from_live[i]] : own[i];
    if (n.op == ExprOp::Param && n.index >= param_count) {
      error = "expression node " + std::to_string(from_live[i]) + " reads Param " + std::to_string(n.index) +
              ", but its consumer has " + std::to_string(param_count) + " parameter(s)";
      return std::nullopt;
    }
    Node c{n.op, n.type, fact.free, from_live[i], static_cast<std::uint32_t>(p.operands_.size()), 0,
           n.value, n.index, fact.states, kNone, nullptr, nullptr, nullptr};
    if (n.op == ExprOp::Sampled) {
      const auto t = graph.tables.find(n.resource);
      if (t == graph.tables.end() || !t->second || t->second->count() < 2) {
        error = "expression node " + std::to_string(from_live[i]) + " reads sampled function resource " +
                std::to_string(n.resource) +
                ", which is not bound to a valid table (a bare graph has no resources; a package's graph binds them)";
        return std::nullopt;
      }
      p.tables_.push_back(t->second);
      c.table = t->second.get();
    }
    if (n.op == ExprOp::Field) {
      const auto f = graph.fields.find(n.index);
      if (f == graph.fields.end() || !f->second) {
        error = "expression node " + std::to_string(from_live[i]) + " reads a field, Composition.column_reads[" + std::to_string(n.index) +
                "], which is not bound to one (a bare graph has no resources; a package's graph binds them)";
        return std::nullopt;
      }
      p.fields_.push_back(f->second);
      c.field = f->second.get();
    }
    if (n.op == ExprOp::ScaleColor) {
      const auto s = graph.scales.find(n.index);
      if (s == graph.scales.end() || !s->second) {
        error = "expression node " + std::to_string(from_live[i]) + " reads the colour of a scale, Composition.column_reads[" +
                std::to_string(n.index) + "], which is not bound to one (a bare graph has no scales; a package's graph binds them)";
        return std::nullopt;
      }
      p.scales_.push_back(s->second);
      c.scale = s->second.get();
    }
    for (std::uint32_t o : n.operands()) p.operands_.push_back(live.value(o));
    c.count = static_cast<std::uint32_t>(p.operands_.size()) - c.first;
    if (n.op == ExprOp::Loop) c.body = p.loops_++;
    p.columns_ = p.columns_ || n.op == ExprOp::Column;
    p.nodes_.push_back(c);
    if (!c.free) p.top_.push_back(i);
  }
  for (std::uint32_t o : outputs) {
    const std::uint32_t l = live.value(o);
    if (p.nodes_[l].free) {
      error = "expression node " + std::to_string(o) + " depends on a loop variable outside its loop";
      return std::nullopt;
    }
    if (p.nodes_[l].type == ExprType::Tuple) {
      error = "expression node " + std::to_string(o) + " is a loop; its values are read with LoopResult";
      return std::nullopt;
    }
    p.outputs_.push_back(l);
  }
  // Each loop's body: the free nodes its updates reach, its nested loops' updates excluded.
  if (p.loops_ == 0) return p;
  p.bodies_.resize(p.loops_);
  std::vector<std::uint32_t> mark(p.nodes_.size(), kNone);
  for (std::uint32_t l = 0; l < p.nodes_.size(); ++l) {
    const Node& loop = p.nodes_[l];
    if (loop.op != ExprOp::Loop) continue;
    std::vector<std::uint32_t>& body = p.bodies_[loop.body];
    stack.assign(p.operands_.begin() + loop.first + loop.states, p.operands_.begin() + loop.first + loop.count);
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      stack.pop_back();
      if (!p.nodes_[x].free || mark[x] == l) continue;
      mark[x] = l;
      body.push_back(x);
      const Node& n = p.nodes_[x];
      const std::uint32_t reach = n.op == ExprOp::Loop ? n.states : n.count;
      for (std::uint32_t k = 0; k < reach; ++k) stack.push_back(p.operands_[n.first + k]);
    }
    std::sort(body.begin(), body.end());
  }
  p.lay_out();
  return p;
}

// ------------------------------------------------------------------ evaluation

std::size_t Program::graph_nodes() const {
  std::size_t n = 0;
  for (const Node& x : nodes_) n = std::max(n, std::size_t(x.graph_index) + 1);
  return n;
}

/// A program with loops as `evaluate` runs it for values: each loop's body a straight list of its operations with every
/// place they read and write known, in one array of numbers. First the values outside every loop, by node; then for each loop
/// its iteration's index, its states, what they become, and the values of its body.
struct Program::Laid {
  struct Op {
    ExprOp op;
    std::uint32_t node, out;
    std::uint32_t x[kMostOperands];
  };
  // A column is the values of one place for a block of consecutive iterations.
  // Only the additions into the states run in iteration order, with no regrouping.
  struct Sums {
    struct Term {
      std::uint32_t column;
      bool first;  // term + state, rather than state + term
    };
    std::vector<std::pair<std::uint32_t, std::uint32_t>> fixed;  // column, place outside the loop
    std::vector<Op> ops;
    std::vector<std::vector<Term>> terms;
    std::vector<std::pair<std::uint32_t, std::shared_ptr<const std::vector<double>>>> samples;
    std::uint32_t columns = 1;  // column zero is the index

    void run(const Program& p, std::uint32_t count, double* state, const double* v) const {
      constexpr std::uint32_t width = line::kLanes;
      struct alignas(64) Column {
        double lane[width];
      };
      thread_local std::vector<Column> space;
      if (space.size() < columns) space.resize(columns);
      Column* const r = space.data();
      for (const auto& [col, place] : fixed) std::fill_n(r[col].lane, width, v[place]);
      const auto& k = line::kernels();
      for (std::uint32_t start = 0; start < count; start += width) {
        const std::uint32_t n = std::min(width, count - start);
        for (std::uint32_t i = 0; i < width; ++i) r[0].lane[i] = double(start + i);
        for (const auto& [col, values] : samples) std::copy_n(values->data() + start, n, r[col].lane);
        for (const Op& o : ops) {
          double* const out = r[o.out].lane;
          const double *a = r[o.x[0]].lane, *b = r[o.x[1]].lane;
          switch (o.op) {
            case ExprOp::Add: k.add_points(out, a, b, false, n); break;
            case ExprOp::Sub: k.subtract_points(out, a, b, false, n); break;
            case ExprOp::Mul: k.multiply_points(out, a, b, false, n); break;
            case ExprOp::Div: k.divide_points(out, a, b, false, n); break;
            case ExprOp::Neg:
              for (std::uint32_t i = 0; i < n; ++i) out[i] = -a[i];
              break;
            case ExprOp::Sin:
            case ExprOp::Cos:
              if (k.sine_points) {
                k.sine_points(out, a, o.op == ExprOp::Sin, false, n);
                break;
              }
              [[fallthrough]];
            default: {
              const Node& node = p.nodes_[o.node];
              const auto rule = op_row(o.op).value;
              const auto ctx = node.context();
              if (node.count == 1 && !(op_row(o.op).flags & kOptional)) {
                for (std::uint32_t i = 0; i < n; ++i) out[i] = rule(a + i, ctx);
              } else {
                for (std::uint32_t i = 0; i < n; ++i) {
                  double x[kMostOperands]{};
                  for (std::uint32_t j = 0; j < node.count; ++j) x[j] = r[o.x[j]].lane[i];
                  out[i] = rule(x, ctx);
                }
              }
            }
          }
        }
        for (std::size_t j = 0; j < terms.size(); ++j) {
          const auto& chain = terms[j];
          double sum = state[j];
          if (chain.size() == 1) {
            const double* add = r[chain[0].column].lane;
            if (chain[0].first) {
              for (std::uint32_t i = 0; i < n; ++i) sum = add[i] + sum;
            } else {
              for (std::uint32_t i = 0; i < n; ++i) sum += add[i];
            }
          } else {
            for (std::uint32_t i = 0; i < n; ++i)
              for (const auto& [col, first] : chain) sum = first ? r[col].lane[i] + sum : sum + r[col].lane[i];
          }
          state[j] = sum;
        }
      }
    }
  };
  struct Loop {
    std::uint32_t count = 0, index = 0, states = 0, many = 0;     // the times it runs; the places of its index and first state; how many states
    std::vector<std::uint32_t> from;                             // where each state begins
    std::vector<std::pair<std::uint32_t, std::uint32_t>> becomes; // of the states that change, which, and where its next value is
    std::vector<Op> body;
    std::unique_ptr<Sums> sums;
  };
  std::vector<Op> top;
  std::vector<Loop> loops;
  std::uint32_t places = 0;

  // Track each place as either a column or a partial sum of one state. A partial
  // sum may feed only another addition of an independent term, and must come
  // back to that same state. Every operation here reaches at least one update.
  static void collect(const Program& p, Loop& l) {
    // Don't inflate a very large straight-line body into megabytes of per-thread scratch.
    if (l.count < 16 || l.becomes.empty() || l.body.size() > 1024) return;
    Sums s;
    s.terms.resize(l.many);
    std::map<std::uint32_t, std::uint32_t> column{{l.index, 0}}, carried;
    for (std::uint32_t j = 0; j < l.many; ++j) carried.emplace(l.states + j, j);
    for (const Op& o : l.body) {
      if (o.op == ExprOp::Loop || o.op == ExprOp::LoopResult) return;
      const Node& node = p.nodes_[o.node];
      Op wide{o.op, o.node, 0, {}};
      std::uint32_t sum = kNone, side = 0;
      for (std::uint32_t k = 0; k < node.count; ++k) {
        if (const auto it = carried.find(o.x[k]); it != carried.end()) {
          if (o.op != ExprOp::Add || sum != kNone) return;
          sum = it->second, side = k;
        } else {
          const auto [at, fresh] = column.try_emplace(o.x[k], s.columns);
          if (fresh) s.fixed.emplace_back(s.columns++, o.x[k]);
          wide.x[k] = at->second;
        }
      }
      if (sum != kNone) {
        carried.emplace(o.out, sum);
        s.terms[sum].push_back({wide.x[1 - side], side == 1});
      } else {
        wide.out = s.columns++;
        column.emplace(o.out, wide.out);
        s.ops.push_back(wide);
      }
    }
    for (const auto& [j, place] : l.becomes) {
      const auto it = carried.find(place);
      if (it == carried.end() || it->second != j) return;
    }
    std::erase_if(s.ops, [&](const Op& o) {
      if (o.op != ExprOp::Sampled || o.x[0] != 0) return false;
      const Node& node = p.nodes_[o.node];
      if (l.count > node.table->count() || node.index >= node.table->dims) return false;
      s.samples.emplace_back(o.out, node.table->at_integers(node.index, l.count));
      return true;
    });
    l.sums = std::make_unique<Sums>(std::move(s));
  }

  void run(const Program& p, const Point& pt, std::span<const Op> ops, double* v) const {
    for (const Op& o : ops) {
      const std::uint32_t* const x = o.x;
      double& out = v[o.out];
      switch (o.op) {
        case ExprOp::Const: out = p.nodes_[o.node].value; break;
        case ExprOp::Time: out = pt.time; break;
        case ExprOp::Read: out = pt.reads[p.nodes_[o.node].index]; break;
        case ExprOp::Param: out = pt.params[p.nodes_[o.node].index]; break;
        case ExprOp::Add: out = v[x[0]] + v[x[1]]; break;
        case ExprOp::Sub: out = v[x[0]] - v[x[1]]; break;
        case ExprOp::Mul: out = v[x[0]] * v[x[1]]; break;
        case ExprOp::Div: out = v[x[0]] / v[x[1]]; break;
        case ExprOp::Neg: out = -v[x[0]]; break;
        case ExprOp::Sqrt: out = std::sqrt(v[x[0]]); break;
        case ExprOp::Lt: out = v[x[0]] < v[x[1]] ? 1.0 : 0.0; break;
        case ExprOp::Le: out = v[x[0]] <= v[x[1]] ? 1.0 : 0.0; break;
        case ExprOp::Eq: out = v[x[0]] == v[x[1]] ? 1.0 : 0.0; break;
        case ExprOp::Not: out = v[x[0]] != 0 ? 0.0 : 1.0; break;
        case ExprOp::And: out = v[x[0]] != 0 && v[x[1]] != 0 ? 1.0 : 0.0; break;
        case ExprOp::Or: out = v[x[0]] != 0 || v[x[1]] != 0 ? 1.0 : 0.0; break;
        case ExprOp::Select: out = v[x[0]] != 0 ? v[x[1]] : v[x[2]]; break;
        case ExprOp::LoopResult: out = v[x[0]]; break;
        case ExprOp::Loop: loop(p, pt, loops[x[0]], v); break;
        default: {
          const Node& n = p.nodes_[o.node];
          // An omitted operand (Random) is zero, not the value in place zero.
          const double a[kMostOperands] = {v[x[0]], n.count > 1 ? v[x[1]] : 0, n.count > 2 ? v[x[2]] : 0, n.count > 3 ? v[x[3]] : 0};
          out = op_row(o.op).value(a, n.context());
        }
      }
    }
  }

  void loop(const Program& p, const Point& pt, const Loop& l, double* v) const {
    double* const state = v + l.states;
    double* const next = state + l.many;
    // Its states begin from places that may be its own, of the time it ran before.
    for (std::uint32_t j = 0; j < l.many; ++j) next[j] = v[l.from[j]];
    std::copy(next, next + l.many, state);
    if (l.sums) return l.sums->run(p, l.count, state, v);
    for (std::uint32_t k = 0; k < l.count; ++k) {
      v[l.index] = double(k);
      run(p, pt, l.body, v);
      for (std::size_t j = 0; j < l.becomes.size(); ++j) next[j] = v[l.becomes[j].second];
      for (std::size_t j = 0; j < l.becomes.size(); ++j) state[l.becomes[j].first] = next[j];
    }
  }
};

void Program::lay_out() {
  laid_.reset();
  if (loops_ == 0 || columns_) return;
  auto laid = std::make_shared<Laid>();
  laid->loops.resize(loops_);
  std::uint32_t places = std::uint32_t(nodes_.size());
  std::vector<std::uint32_t> loop_of(loops_, kNone), first(loops_);
  for (std::uint32_t i = 0; i < nodes_.size(); ++i)
    if (nodes_[i].op == ExprOp::Loop) loop_of[nodes_[i].body] = i;
  for (std::uint32_t b = 0; b < loops_; ++b) {
    Laid::Loop& l = laid->loops[b];
    l.count = nodes_[loop_of[b]].index, l.many = nodes_[loop_of[b]].states;
    l.index = places, l.states = places + 1;
    first[b] = l.states + 2 * l.many;
    places = first[b] + std::uint32_t(bodies_[b].size());
  }
  // Where what is read in body `b` (kNone: outside every loop) stands.
  const auto place = [&](std::uint32_t i, std::uint32_t b) -> std::uint32_t {
    const Node& n = nodes_[i];
    if (!n.free) return i;
    if (n.op == ExprOp::LoopIndex) return laid->loops[b].index;
    if (n.op == ExprOp::LoopState) return laid->loops[b].states + n.index;
    return first[b] + std::uint32_t(std::lower_bound(bodies_[b].begin(), bodies_[b].end(), i) - bodies_[b].begin());
  };
  const auto lay = [&](std::span<const std::uint32_t> from, std::uint32_t b, std::vector<Laid::Op>& to) {
    to.reserve(from.size());
    for (const std::uint32_t i : from) {
      const Node& n = nodes_[i];
      if (n.op == ExprOp::LoopIndex || n.op == ExprOp::LoopState) continue;
      Laid::Op o{n.op, i, place(i, b), {}};
      if (n.op == ExprOp::Loop) {
        Laid::Loop& l = laid->loops[n.body];
        o.x[0] = n.body;
        // A loop in a loop runs in the body of whichever holds it: each of its runs begins from that one's places.
        for (std::uint32_t j = 0; j < n.states; ++j) l.from.push_back(place(operands_[n.first + j], b));
      } else if (n.op == ExprOp::LoopResult) {
        o.x[0] = laid->loops[nodes_[operands_[n.first]].body].states + n.index;
      } else {
        for (std::uint32_t k = 0; k < n.count; ++k) o.x[k] = place(operands_[n.first + k], b);
      }
      to.push_back(o);
    }
  };
  lay(top_, kNone, laid->top);
  for (std::uint32_t b = 0; b < loops_; ++b) {
    Laid::Loop& l = laid->loops[b];
    lay(bodies_[b], b, l.body);
    const Node& n = nodes_[loop_of[b]];
    for (std::uint32_t j = 0; j < l.many; ++j)
      if (const std::uint32_t at = place(operands_[n.first + n.states + j], b); at != l.states + j) l.becomes.emplace_back(j, at);
  }
  // A loop that two bodies hold, which would begin from the places of both: as Run goes.
  for (const Laid::Loop& l : laid->loops)
    if (l.from.size() != l.many) return;
  for (Laid::Loop& l : laid->loops) Laid::collect(*this, l);
  laid->places = places;
  laid_ = std::move(laid);
}

Program::Split Program::split() const {
  Split out{*this, *this};
  // What reads a parameter, itself or through its operands (a loop's include its updates).
  std::vector<char> varies(nodes_.size(), 0);
  for (std::uint32_t i = 0; i < nodes_.size(); ++i) {
    const Node& n = nodes_[i];
    varies[i] = n.op == ExprOp::Param;
    for (std::uint32_t k = 0; k < n.count; ++k) varies[i] |= varies[operands_[n.first + k]];
  }
  // From the outputs down to the first nodes on each way that read none, outside every loop.
  std::vector<char> in_line(nodes_.size(), 0), in_instant(nodes_.size(), 0);
  std::vector<std::uint32_t> stack(outputs_.begin(), outputs_.end()), ends;
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (in_line[x]) continue;
    in_line[x] = 1;
    const Node& n = nodes_[x];
    if (n.free || varies[x]) stack.insert(stack.end(), operands_.begin() + n.first, operands_.begin() + n.first + n.count);
    else if (n.op != ExprOp::Const) ends.push_back(x);
  }
  std::sort(ends.begin(), ends.end());
  for (std::uint32_t j = 0; j < ends.size(); ++j) {
    Node& n = out.line.nodes_[ends[j]];
    n.op = ExprOp::Read, n.index = j, n.count = 0, n.table = nullptr, n.field = nullptr, n.scale = nullptr;
  }
  stack = ends;
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (in_instant[x]) continue;
    in_instant[x] = 1;
    const Node& n = nodes_[x];
    stack.insert(stack.end(), operands_.begin() + n.first, operands_.begin() + n.first + n.count);
  }
  out.instant.outputs_ = std::move(ends);
  out.instant.param_count_ = 0;
  out.line.keep(in_line);
  out.instant.keep(in_instant);
  return out;
}

bool Program::shares_loop(const Program& other) const {
  // Both are in the graph's order.
  auto a = nodes_.begin(), b = other.nodes_.begin();
  if (loops_ == 0 || other.loops_ == 0) return false;
  while (a != nodes_.end() && b != other.nodes_.end()) {
    if (a->graph_index == b->graph_index) {
      if (a->op == ExprOp::Loop) return true;
      ++a, ++b;
    } else if (a->graph_index < b->graph_index) {
      ++a;
    } else {
      ++b;
    }
  }
  return false;
}

bool Program::reads_param(std::uint32_t from, std::uint32_t to) const {
  return std::any_of(nodes_.begin(), nodes_.end(), [&](const Node& n) { return n.op == ExprOp::Param && n.index >= from && n.index < to; });
}

Program Program::joined(std::span<const Program* const> of) {
  Program out;
  std::map<std::uint32_t, std::pair<const Program*, std::uint32_t>> all;  // by the graph's node: who has it, and where
  for (const Program* p : of) {
    out.param_count_ = std::max(out.param_count_, p->param_count_);
    out.columns_ = out.columns_ || p->columns_;
    out.tables_.insert(out.tables_.end(), p->tables_.begin(), p->tables_.end());
    out.fields_.insert(out.fields_.end(), p->fields_.begin(), p->fields_.end());
    out.scales_.insert(out.scales_.end(), p->scales_.begin(), p->scales_.end());
    for (std::uint32_t i = 0; i < p->nodes_.size(); ++i) all.try_emplace(p->nodes_[i].graph_index, p, i);
  }
  std::map<std::uint32_t, std::uint32_t> at;
  for (const auto& [g, _] : all) at.emplace_hint(at.end(), g, std::uint32_t(at.size()));
  const auto place = [&](const Program& p, std::uint32_t i) { return at.at(p.nodes_[i].graph_index); };
  for (const auto& [g, from] : all) {
    const auto& [p, i] = from;
    Node n = p->nodes_[i];
    const std::uint32_t first = std::uint32_t(out.operands_.size());
    for (std::uint32_t k = 0; k < n.count; ++k) out.operands_.push_back(place(*p, p->operands_[n.first + k]));
    n.first = first;
    if (n.op == ExprOp::Loop) {
      std::vector<std::uint32_t>& body = out.bodies_.emplace_back();
      for (const std::uint32_t b : p->bodies_[n.body]) body.push_back(place(*p, b));  // in the graph's order still
      n.body = std::uint32_t(out.bodies_.size() - 1);
    }
    if (!n.free) out.top_.push_back(std::uint32_t(out.nodes_.size()));
    out.nodes_.push_back(n);
  }
  for (const Program* p : of)
    for (const std::uint32_t o : p->outputs_) out.outputs_.push_back(place(*p, o));
  out.loops_ = std::uint32_t(out.bodies_.size());
  out.lay_out();
  return out;
}

bool Program::chooses() const {
  return std::any_of(nodes_.begin(), nodes_.end(), [&](const Node& n) {
    return n.op == ExprOp::Select && nodes_[operands_[n.first]].op == ExprOp::Read;
  });
}

std::vector<char> Program::reads_taken(std::span<const double> reads) const {
  std::vector<char> out(reads.size(), 0), seen(nodes_.size(), 0);
  std::vector<std::uint32_t> stack(outputs_.begin(), outputs_.end());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (seen[x]) continue;
    seen[x] = 1;
    const Node& n = nodes_[x];
    if (n.op == ExprOp::Read) out[n.index] = 1;
    const std::uint32_t* of = operands_.data() + n.first;
    if (n.op == ExprOp::Select && nodes_[of[0]].op == ExprOp::Read) {
      stack.push_back(of[0]), stack.push_back(of[reads[nodes_[of[0]].index] != 0 ? 1 : 2]);
      continue;
    }
    stack.insert(stack.end(), of, of + n.count);
  }
  return out;
}

void Program::keep(std::span<const char> kept) {
  std::vector<std::uint32_t> at(nodes_.size(), kNone), operands;
  std::vector<std::vector<std::uint32_t>> bodies;
  std::vector<Node> nodes;
  for (std::uint32_t i = 0; i < nodes_.size(); ++i) {
    if (!kept[i]) continue;
    at[i] = std::uint32_t(nodes.size());
    Node n = nodes_[i];
    const std::uint32_t first = std::uint32_t(operands.size());
    for (std::uint32_t k = 0; k < n.count; ++k) operands.push_back(at[operands_[n.first + k]]);
    n.first = first;
    if (n.op == ExprOp::Loop) {
      bodies.push_back(std::move(bodies_[n.body]));
      n.body = std::uint32_t(bodies.size() - 1);
    }
    nodes.push_back(n);
  }
  const auto move_to = [&](std::vector<std::uint32_t>& list) {
    std::erase_if(list, [&](std::uint32_t i) { return at[i] == kNone; });
    for (std::uint32_t& i : list) i = at[i];
  };
  move_to(top_), move_to(outputs_);
  for (std::vector<std::uint32_t>& body : bodies) move_to(body);
  nodes_ = std::move(nodes), operands_ = std::move(operands), bodies_ = std::move(bodies);
  loops_ = std::uint32_t(bodies_.size());
  lay_out();
}

namespace {

struct ValueD {
  using T = double;
};
struct DualD {
  using T = Dual;
};
struct IntervalD {
  using T = Interval;
};
struct IntervalDualD {
  using T = IntervalDual;
};
struct BoundD {
  struct T {
    Dual v;
    Err e;
  };
};

}  // namespace

/// One evaluation call in domain D.
template <class D>
struct Run {
  using T = typename D::T;
  using Node = Program::Node;

  const Program& p;
  const Point* point = nullptr;
  const Box* box = nullptr;
  Decisions* decisions = nullptr;
  double trial = -1;
  std::vector<T> main;
  std::vector<std::vector<T>> scratch, results;
  std::vector<std::uint32_t> occurrence;

  struct Frame {
    std::vector<T>* slots;
    double k;
    const T* states;
  };

  Run(const Program& program) : p(program), main(program.nodes_.size()), scratch(program.loops_), results(program.loops_) {}

  T& slot(std::uint32_t i, const Frame& f) { return p.nodes_[i].free ? (*f.slots)[i] : main[i]; }

  void top() {
    Frame f{&main, 0, nullptr};
    for (std::uint32_t i : p.top_) node(i, f);
  }

  void loop(std::uint32_t i, const Frame& f) {
    const Node& n = p.nodes_[i];
    const std::uint32_t m = n.states;
    std::vector<T> states(m), next(m);
    for (std::uint32_t j = 0; j < m; ++j) states[j] = slot(p.operands_[n.first + j], f);
    std::vector<T>& sc = scratch[n.body];
    if (sc.empty()) sc.resize(p.nodes_.size());
    const OpRow& row = op_row(ExprOp::Loop);
    for (std::uint32_t k = 0; k < n.index; ++k) {
      Frame g{&sc, static_cast<double>(k), states.data()};
      for (std::uint32_t b : p.bodies_[n.body]) node(b, g);
      for (std::uint32_t j = 0; j < m; ++j) next[j] = carry(row, slot(p.operands_[n.first + m + j], g));
      std::swap(states, next);
    }
    results[n.body] = std::move(states);
  }

  void node(std::uint32_t i, const Frame& f) {
    const Node& n = p.nodes_[i];
    const OpRow& row = op_row(n.op);
    T& out = slot(i, f);
    switch (n.op) {
      case ExprOp::Loop: loop(i, f); return;
      case ExprOp::LoopResult: {
        const Node& l = p.nodes_[p.operands_[n.first]];
        out = carry(row, results[l.body][n.index]);
        return;
      }
      case ExprOp::LoopState: out = carry(row, f.states[n.index]); return;
      default: break;
    }
    OpContext ctx = n.context();
    if (n.op == ExprOp::Column) {
      out = column(n, row, ctx, f);
      return;
    }
    if (row.flags & kLeaf) {
      out = leaf(n, row, ctx, f);
      return;
    }
    T x[kMostOperands]{};
    for (std::uint32_t k = 0; k < n.count; ++k) x[k] = slot(p.operands_[n.first + k], f);
    if constexpr (std::is_same_v<D, ValueD>) {
      if (trial >= 0 && n.op == ExprOp::Field && n.field->field->made(n.field->column)) {
        Interval at[kMostOperands];
        for (std::uint32_t k = 0; k < n.count; ++k) {
          if (std::isnan(x[k])) return void(out = NAN);
          at[k] = Interval::point(x[k]);
        }
        const Interval range = n.field->over(at);
        out = std::lerp(range.lo, range.hi, trial);
        return;
      }
    }
    if ((row.flags & kDecision) && decisions != nullptr) ctx.side = decide(n, row, x);
    out = apply(row, x, ctx);
  }

  /// A value of a table: no parameter moves it, since a row is chosen and never mixed with another.
  T column(const Node& n, const OpRow& row, const OpContext& ctx, const Frame& f) {
    if constexpr (std::is_same_v<D, IntervalD> || std::is_same_v<D, IntervalDualD>) {
      const Interval any{-INFINITY, INFINITY, true, true};
      if constexpr (std::is_same_v<D, IntervalD>) return any;
      else return T{any, any};
    } else {
      const double at = n.count ? value_of(slot(p.operands_[n.first], f)) : 0;
      Dual v;
      v.v = point->columns ? point->columns->value(n.index, n.count ? &at : nullptr) : NAN;
      if constexpr (std::is_same_v<D, ValueD>) return v.v;
      else if constexpr (std::is_same_v<D, DualD>) return v;
      else return T{v, finish(row.f32_bound(&v, nullptr, v, ctx), v, computes(row))};
    }
  }

  int decide(const Node& n, const OpRow& row, const T* x) {
    if constexpr (std::is_same_v<D, DualD> || std::is_same_v<D, BoundD>) {
      if (occurrence.empty()) occurrence.assign(p.nodes_.size(), 0);
      const DecisionRef ref{n.graph_index, occurrence[&n - p.nodes_.data()]++};
      double v[kMostOperands];
      for (std::uint32_t k = 0; k < n.count; ++k) v[k] = value_of(x[k]);
      const Decision d = row.decide(v);
      int side = -1;
      for (const ForcedDecision& fd : decisions->forced)
        if (fd.at == ref) side = fd.side;
      if (decisions->near_margin > 0 && d.margin <= decisions->near_margin)
        decisions->near.push_back({ref, d.margin, side >= 0 ? side : d.side});
      return side;
    }
    return -1;
  }

  /// No finite bound where a bound is not a finite number (inf, or NaN from an
  /// indeterminate product), where the f64 value or a tangent is infinite, or where
  /// the reach of the value or of a tangent leaves f32's range (an f32 overflow).
  ///
  /// A number an operation computes or a constant gives (an F64 result or a Const:
  /// not a Bool decision, which is exact, nor a Select or a tuple, which pass on
  /// what they choose) also carries kUnderflow where f32 may hold it as a
  /// subnormal, an absolute allowance the rules' relative roundings lack: a result
  /// below f32's smallest normal may be flushed to zero (K8's shaders may flush
  /// subnormals; Metal's and Vulkan's defaults allow it), an error up to
  /// FLT_MIN = 2^-126, counted for up to four roundings in one operation's rule.
  /// f32 may hold a subnormal where |r| - e < FLT_MIN, except an exact zero (e = 0):
  /// an exact result that is zero or normal (an integer from floor, a loop's index,
  /// a structurally zero tangent) stays exact.
  static constexpr double kUnderflow = 4 * 0x1p-126;
  static double underflow(double v, double err) {
    if (std::fabs(v) - err >= FLT_MIN || (err == 0 && v == 0)) return err;
    return err + kUnderflow;
  }
  static Err finish(Err e, const Dual& r, bool computes) {
    auto escapes = [](double v, double err) {
      return !std::isfinite(err) || std::isinf(v) || (std::isfinite(v) && std::fabs(v) + err > FLT_MAX);
    };
    e.unbounded |= escapes(r.v, e.v);
    for (int i = 0; i < kTangents; ++i) e.unbounded |= escapes(r.d[i], e.d[i]);
    if (e.unbounded) {
      e.v = INFINITY;
      e.d.fill(INFINITY);
      return e;
    }
    if (computes) {
      e.v = underflow(r.v, e.v);
      for (int i = 0; i < kTangents; ++i) e.d[i] = underflow(r.d[i], e.d[i]);
    }
    return e;
  }
  static bool computes(const OpRow& row) { return row.result == Operand::F64 || row.op == ExprOp::Const; }

  static double value_of(const T& x) {
    if constexpr (std::is_same_v<D, DualD>) return x.v;
    else if constexpr (std::is_same_v<D, BoundD>) return x.v.v;
    else if constexpr (std::is_same_v<D, ValueD>) return x;
    else return 0;
  }

  T carry(const OpRow& row, const T& s) {
    const OpContext ctx;
    if constexpr (std::is_same_v<D, ValueD>) return row.value(&s, ctx);
    else if constexpr (std::is_same_v<D, DualD>) return row.derivative(&s, ctx);
    else if constexpr (std::is_same_v<D, IntervalD>) return row.interval(&s, ctx);
    else if constexpr (std::is_same_v<D, IntervalDualD>)
      return T{row.interval(&s.v, ctx), row.interval_derivative(&s, s.v, ctx)};
    else return T{row.derivative(&s.v, ctx), row.f32_bound(&s.v, &s.e, s.v, ctx)};
  }

  T apply(const OpRow& row, const T* x, const OpContext& ctx) {
    if constexpr (std::is_same_v<D, ValueD>) {
      return row.value(x, ctx);
    } else if constexpr (std::is_same_v<D, DualD>) {
      return row.derivative(x, ctx);
    } else if constexpr (std::is_same_v<D, IntervalD>) {
      return enclose(row, x, ctx);
    } else if constexpr (std::is_same_v<D, IntervalDualD>) {
      Interval v[kMostOperands];
      for (int k = 0; k < kMostOperands; ++k) v[k] = x[k].v;
      const Interval r = enclose(row, v, ctx);
      return T{r, row.interval_derivative(x, r, ctx)};
    } else {
      Dual xd[kMostOperands];
      Err xe[kMostOperands];
      for (int k = 0; k < kMostOperands; ++k) {
        xd[k] = x[k].v;
        xe[k] = x[k].e;
      }
      const Dual r = row.derivative(xd, ctx);
      Err e = row.f32_bound(xd, xe, r, ctx);
      // An operand with no finite bound leaves none here (Select's rule decides its own).
      if (row.op != ExprOp::Select)
        for (int k = 0; k < kMostOperands; ++k) e.unbounded |= xe[k].unbounded;
      return T{r, finish(e, r, computes(row))};
    }
  }

  static Interval enclose(const OpRow& row, const Interval* x, const OpContext& ctx) {
    Interval r = row.interval(x, ctx);
    if (r.is_point() && !r.may_be_nan) r.may_jump = false;  // constant over the box
    return r;
  }

  /// A leaf's binding, then its rule.
  T leaf(const Node& n, const OpRow& row, const OpContext& ctx, const Frame& f) {
    if constexpr (std::is_same_v<D, IntervalD> || std::is_same_v<D, IntervalDualD>) {
      Interval b;
      switch (n.op) {
        case ExprOp::Const: b = Interval::point(n.value); break;
        case ExprOp::Time: b = box->time; break;
        case ExprOp::Read: b = box->reads[n.index]; break;
        case ExprOp::Param: b = box->params[n.index]; break;
        default: b = Interval::point(f.k); break;  // LoopIndex
      }
      if constexpr (std::is_same_v<D, IntervalD>) {
        return row.interval(&b, ctx);
      } else {
        const IntervalDual seeded{b, Interval::point(n.op == ExprOp::Param && n.index == 0 ? 1.0 : 0.0)};
        return T{row.interval(&b, ctx), row.interval_derivative(&seeded, b, ctx)};
      }
    } else {
      Dual b;
      switch (n.op) {
        case ExprOp::Const: b.v = n.value; break;
        case ExprOp::Time: b.v = point->time; break;
        case ExprOp::Read: b.v = point->reads[n.index]; break;
        case ExprOp::Param:
          b.v = point->params[n.index];
          if (n.index < kTangents) b.d[n.index] = 1;
          break;
        default: b.v = f.k; break;  // LoopIndex
      }
      if constexpr (std::is_same_v<D, ValueD>) return row.value(&b.v, ctx);
      else if constexpr (std::is_same_v<D, DualD>) return row.derivative(&b, ctx);
      else {
        const Dual v = row.derivative(&b, ctx);
        return T{v, finish(row.f32_bound(&b, nullptr, v, ctx), v, computes(row))};
      }
    }
  }
};

void Program::evaluate(const Point& pt, std::span<double> out) const {
  if (loops_ == 0 && !columns_) {
    // The values of a program with no loop, which is nearly every one, evaluated once a frame for a clip
    // in force and wherever an instant is asked alone: the same rules in the same order as Run, the
    // arithmetic written here (each is one IEEE operation, the table's own) and no allocation a call.
    thread_local std::vector<double> scratch;
    if (scratch.size() < nodes_.size()) scratch.resize(nodes_.size());
    double* const v = scratch.data();
    const std::uint32_t* const from = operands_.data();
    const std::size_t count = nodes_.size();
    for (std::size_t i = 0; i < count; ++i) {
      const Node& n = nodes_[i];
      const std::uint32_t* const x = from + n.first;
      switch (n.op) {
        case ExprOp::Const: v[i] = n.value; break;
        case ExprOp::Time: v[i] = pt.time; break;
        case ExprOp::Read: v[i] = pt.reads[n.index]; break;
        case ExprOp::Param: v[i] = pt.params[n.index]; break;
        case ExprOp::Add: v[i] = v[x[0]] + v[x[1]]; break;
        case ExprOp::Sub: v[i] = v[x[0]] - v[x[1]]; break;
        case ExprOp::Mul: v[i] = v[x[0]] * v[x[1]]; break;
        case ExprOp::Div: v[i] = v[x[0]] / v[x[1]]; break;
        case ExprOp::Neg: v[i] = -v[x[0]]; break;
        case ExprOp::Lt: v[i] = v[x[0]] < v[x[1]] ? 1.0 : 0.0; break;
        case ExprOp::Le: v[i] = v[x[0]] <= v[x[1]] ? 1.0 : 0.0; break;
        case ExprOp::Select: v[i] = v[x[0]] != 0 ? v[x[1]] : v[x[2]]; break;
        default: {
          const double a[kMostOperands] = {v[x[0]], n.count > 1 ? v[x[1]] : 0, n.count > 2 ? v[x[2]] : 0, n.count > 3 ? v[x[3]] : 0};
          v[i] = op_row(n.op).value(a, n.context());
        }
      }
    }
    for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = v[outputs_[i]];
    return;
  }
  if (laid_) {  // the same rules in the same order as Run
    thread_local std::vector<double> places;
    if (places.size() < laid_->places) places.resize(laid_->places);
    laid_->run(*this, pt, laid_->top, places.data());
    for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = places[outputs_[i]];
    return;
  }
  trial(pt, -1, out);
}

void Program::trial(const Point& pt, double share, std::span<double> out) const {
  Run<ValueD> r(*this);
  r.point = &pt;
  r.trial = share;
  r.top();
  for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = r.main[outputs_[i]];
}

void Program::evaluate(const Point& pt, std::span<Dual> out, Decisions* decisions) const {
  Run<DualD> r(*this);
  r.point = &pt;
  r.decisions = decisions;
  r.top();
  for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = r.main[outputs_[i]];
}

void Program::evaluate(const Box& b, std::span<Interval> out) const {
  Run<IntervalD> r(*this);
  r.box = &b;
  r.top();
  for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = r.main[outputs_[i]];
}

void Program::evaluate(const Box& b, std::span<IntervalDual> out) const {
  Run<IntervalDualD> r(*this);
  r.box = &b;
  r.top();
  for (std::size_t i = 0; i < outputs_.size(); ++i) out[i] = r.main[outputs_[i]];
}

void Program::bound(const Point& pt, std::span<Dual> values, std::span<Err> errors, Decisions* decisions) const {
  Run<BoundD> r(*this);
  r.point = &pt;
  r.decisions = decisions;
  r.top();
  for (std::size_t i = 0; i < outputs_.size(); ++i) {
    values[i] = r.main[outputs_[i]].v;
    errors[i] = r.main[outputs_[i]].e;
  }
}

}  // namespace palladion::eval
