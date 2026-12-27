#include "node_marks.h"
#include "palladion/eval/copies.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "palladion/ir/hash.h"
#include "scene_impl.h"

namespace palladion::eval {

namespace S = palladion::schema;

namespace {

template <class V>
std::uint32_t size_of(const V* v) { return v ? v->size() : 0; }

std::string named(const S::Composition& comp, std::uint32_t node) {
  const S::Node& n = *comp.nodes()->Get(node);
  const std::string type = n.type_name() ? n.type_name()->str() : S::EnumNameNodeKind(n.kind_type());
  return type + (n.key() ? "[" + n.key()->str() + "]" : "") + " (node " + std::to_string(node) + ")";
}

/// f(node) of every node that `outputs` reach, each once.
template <class F>
void each_reached(const Graph& graph, std::span<const std::uint32_t> outputs, F&& f) {
  NodeMarks met(graph.nodes.size());
  std::vector<std::uint32_t> stack(outputs.begin(), outputs.end());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (x >= graph.nodes.size() || !met.mark(x)) continue;
    f(graph.nodes[x]);
    for (std::uint32_t o : graph.nodes[x].operands()) stack.push_back(o);
  }
}

using K = S::ColumnKind;
/// A column that a user of a table names, and what it has to be.
struct Wanted {
  const char* what;
  std::uint32_t column;
  std::array<K, 2> kinds;
  std::array<std::uint32_t, 2> widths;
  const char* is;
};
/// refuse(what) of each that isn't.
template <class F>
void check_columns(const S::Composition& comp, std::uint32_t table, std::span<const Wanted> wanted, F&& refuse) {
  const S::Table& t = *comp.nodes()->Get(table)->kind_as_Table();
  for (const Wanted& w : wanted) {
    if (w.column == kNone) continue;
    if (w.column >= size_of(t.columns())) {
      refuse(std::string("takes its ") + w.what + " from column " + std::to_string(w.column) + " of " + named(comp, table) + ", which has " + std::to_string(size_of(t.columns())));
      continue;
    }
    const S::Column& x = *t.columns()->Get(w.column);
    if ((x.kind() != w.kinds[0] && x.kind() != w.kinds[1]) || (x.width() != w.widths[0] && x.width() != w.widths[1]))
      refuse(std::string("takes its ") + w.what + " from the column \"" + (x.name() ? x.name()->str() : "") + "\", a " + S::EnumNameColumnKind(x.kind()) + " " + std::to_string(x.width()) + " wide, and it is " + w.is);
  }
}

}  // namespace

std::array<std::uint32_t, kCloudColumns> cloud_columns(const S::CloudOf& c) {
  return {c.place(), c.radius(), c.flat(), c.heads(), c.torn(), c.thin(), c.streaks(), c.came(), c.life(), c.rises(), c.spreads(), c.drawn()};
}

bool own_of_each_copy(S::PropertyId id) {
  return id == S::PropertyId::BaseColor || id == S::PropertyId::Metalness || id == S::PropertyId::Roughness || id == S::PropertyId::Emission ||
         id == S::PropertyId::Opacity;
}

bool of_the_row(const Graph& graph, std::span<const std::uint32_t> outputs) {
  bool found = false;
  each_reached(graph, outputs, [&](const ExprNode& n) { found = found || (n.op == ExprOp::Column && n.a == kNone); });
  return found;
}

std::vector<std::uint32_t> values_of_the_row(const S::Composition& comp, const Graph& graph, std::uint32_t shader) {
  std::vector<std::uint32_t> out;
  for (const std::uint32_t v : values_of(comp, shader))
    for (std::uint32_t k = 0; k < size_of(comp.nodes()->Get(v)->properties()); ++k) {
      const S::Property& p = *comp.nodes()->Get(v)->properties()->Get(k);
      const S::ExprRef* e = p.value_as_ExprRef();
      if (p.id() == S::PropertyId::ShaderElement && e && e->outputs() && of_the_row(graph, {e->outputs()->data(), e->outputs()->size()})) out.push_back(v);
    }
  return out;
}

std::vector<std::uint32_t> column_reads_of(const Graph& graph, std::span<const std::uint32_t> outputs) {
  std::set<std::uint32_t> found;
  each_reached(graph, outputs, [&](const ExprNode& n) {
    if (n.op == ExprOp::Column) found.insert(n.index);
  });
  return {found.begin(), found.end()};
}

bool check_copies(const S::ScenePackage& pkg, const Graph& graph, ir::Diagnostics& d, std::vector<std::int32_t>& over) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const std::uint32_t count = size_of(nodes);
  over.assign(count, -1);
  bool ok = true, any = false;
  const auto refuse = [&](const ir::DiagnosticCode& code, std::uint32_t node, const std::string& what) {
    ir::Diagnostic& x = d.add(code, named(*comp, node) + " " + what);
    x.node_id = nodes->Get(node)->id();
    if (const auto* p = nodes->Get(node)->provenance()) {
      if (p->file()) x.file = p->file()->str();
      x.line = p->line();
    }
    ok = false;
  };
  std::vector<std::uint32_t> children(count, 0);  // of a Copies: those that are content
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node& n = *nodes->Get(i);
    const std::int32_t up = n.parent();
    if (up >= 0 && up < std::int32_t(i)) {
      const bool copies = nodes->Get(std::uint32_t(up))->kind_as_Copies() != nullptr;
      over[i] = copies ? up : over[std::size_t(up)];
      if (copies && n.part() == S::Part::Content && !is_definition(n.kind_type()) && n.kind_type() != S::NodeKind::Tracker) ++children[std::size_t(up)];
    }
    any = any || n.kind_as_Copies();
    if (over[i] >= 0) {
      const S::NodeKind k = n.kind_type();
      if (k != S::NodeKind::Group && k != S::NodeKind::Surface && k != S::NodeKind::Tracker && !is_definition(k))
        refuse(ir::code("NOT_DRAWN_YET"), i, "is a " + std::string(S::EnumNameNodeKind(k)) + " below " + named(*comp, std::uint32_t(over[i])) +
                                                 ", and only 3D surfaces and groups of them can be copied yet");
      if (const S::Surface* f = n.kind_as_Surface(); f && f->source_as_ParametricSurface())
        refuse(ir::code("NOT_DRAWN_YET"), i, "is a surface given by a formula below " + named(*comp, std::uint32_t(over[i])) +
                                                 ", and only meshes can be copied yet: solids, models, curves through points");
    }
    if (const S::Surface* f = n.kind_as_Surface(); over[i] >= 0 && f && f->source_as_SampledMesh())
      refuse(ir::code("NOT_DRAWN_YET"), i, "is a mesh whose points are given over time below " + named(*comp, std::uint32_t(over[i])) +
                                               ", and only meshes that keep their shape can be copied yet");
    if (const S::Density* a = n.kind_as_Density(); a && a->cloud()) {
      const S::CloudOf& c = *a->cloud();
      const auto wrong = [&](const std::string& what) { refuse(ir::code("DENSITY_INVALID"), i, "is a Cloud that " + what); };
      const S::Table* t = c.table() < count ? nodes->Get(c.table())->kind_as_Table() : nullptr;
      if (!t) {
        wrong("names node " + std::to_string(c.table()) + " as its table, which is no Table");
        continue;
      }
      if (c.place() == kNone || c.radius() == kNone) wrong("has no column for where its balls are, or for how large");
      if (t->rows() > kMostPuffs)
        refuse(ir::code("NOT_DRAWN_YET"), i, "is a Cloud of " + std::to_string(t->rows()) + " balls, and at most " + std::to_string(kMostPuffs) + " are drawn yet");
      constexpr const char *one = "a Number 1 wide", *three = "a Number 3 wide";
      const auto at = cloud_columns(c);
      std::vector<Wanted> wanted{{"place", at[0], {K::Place, K::Place}, {3, 3}, "a Place 3 wide"}};
      constexpr std::array names{"place", "radius", "flat", "heads", "torn", "thin", "streaks", "came", "life", "rises", "spreads", "drawn"};
      for (std::size_t k = 1; k < at.size(); ++k) {
        const std::uint32_t wide = k == 8 ? 4 : k == 7 || k == 9 || k == 10 ? 3 : 1;
        wanted.push_back({names[k], at[k], {K::Number, K::Number}, {wide, wide}, wide == 4 ? "a Number 4 wide" : wide == 3 ? three : one});
      }
      check_columns(*comp, c.table(), wanted, wrong);
    }
    const S::Copies* c = n.kind_as_Copies();
    if (!c) continue;
    const S::Table* t = c->table() < count ? nodes->Get(c->table())->kind_as_Table() : nullptr;
    if (!t) {
      refuse(ir::code("COPIES_INVALID"), i, "names node " + std::to_string(c->table()) + " as its table, which is no Table");
      continue;
    }
    const Wanted wanted[] = {{"place", c->place(), {K::Place, K::Place}, {3, 3}, "a Place 3 wide"},
                             {"turn", c->turn(), {K::Turn, K::Turn}, {4, 4}, "a Turn"},
                             {"size", c->size(), {K::Number, K::Number}, {1, 3}, "a Number 1 or 3 wide"},
                             {"shown", c->shown(), {K::Number, K::Whole}, {1, 1}, "a Number or a Whole 1 wide"},
                             {"which", c->which(), {K::Number, K::Whole}, {1, 1}, "a Number or a Whole 1 wide"}};
    check_columns(*comp, c->table(), wanted, [&](const std::string& what) { refuse(ir::code("COPIES_INVALID"), i, what); });
  }
  if (!any) return ok;
  for (std::uint32_t i = 0; i < count; ++i)
    if (const S::Copies* c = nodes->Get(i)->kind_as_Copies()) {
      if (children[i] == 0) refuse(ir::code("COPIES_INVALID"), i, "has nothing below it to copy");
      if (children[i] > 1 && c->which() == kNone)
        refuse(ir::code("COPIES_INVALID"), i, "has " + std::to_string(children[i]) + " children and no column that says which of them a row is");
    }

  // What is each copy's own: of the row of the table that its Copies names, and of a value that no clip changes.
  std::vector<std::pair<std::uint32_t, S::PropertyId>> own;
  const auto of_table = [&](std::uint32_t i, const std::string& what, std::span<const std::uint32_t> outputs, std::uint32_t copies) {
    const std::uint32_t table = nodes->Get(copies)->kind_as_Copies()->table();
    each_reached(graph, outputs, [&](const ExprNode& n) {
      if (n.op != ExprOp::Column || n.a != kNone || n.index >= size_of(comp->column_reads())) return;
      const std::uint32_t of = comp->column_reads()->Get(n.index)->table();
      if (of != table)
        refuse(ir::code("COPIES_INVALID"), i, "has a " + what + " of the row of " + (of < count ? named(*comp, of) : "node " + std::to_string(of)) +
                                                  ", and what it stands in is copied for the rows of " + named(*comp, table));
    });
  };
  // A shader's value may be of the row where every surface that wears it is copied for that table's rows.
  std::map<std::uint32_t, std::vector<std::uint32_t>> by_row;  // of a Shader node, those of its values
  std::set<std::uint32_t> worn;                                // those that a copied surface's material has
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Surface* f = nodes->Get(i)->kind_as_Surface();
    if (!f || f->shader() >= count) continue;
    const auto [at, fresh] = by_row.try_emplace(f->shader());
    if (fresh) at->second = values_of_the_row(*comp, graph, f->shader());
    for (const std::uint32_t v : at->second) {
      if (over[i] < 0) {
        refuse(ir::code("COPIES_INVALID"), v, "gives a shader's field a value of the row, and " + named(*comp, i) + " wears that shader without being a copy");
        continue;
      }
      for (const S::Property* p : *nodes->Get(v)->properties()) {
        if (p->id() != S::PropertyId::ShaderElement) continue;
        const std::span<const std::uint32_t> outputs(p->value_as_ExprRef()->outputs()->data(), p->value_as_ExprRef()->outputs()->size());
        of_table(v, "value", outputs, std::uint32_t(over[i]));
        if (outputs.size() != property_info(p->id())->components)
          refuse(ir::code("COPIES_INVALID"), v, "has a value of " + std::to_string(outputs.size()) + " numbers, and it is " + std::to_string(property_info(p->id())->components));
      }
      if (over[v] < 0) over[v] = over[i];  // its shader may lie below the Copies itself
      if (worn.insert(v).second) own.push_back({v, S::PropertyId::ShaderElement});
    }
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    if (over[i] < 0 || worn.contains(i)) continue;
    for (std::uint32_t k = 0; k < size_of(nodes->Get(i)->properties()); ++k) {
      const S::Property& p = *nodes->Get(i)->properties()->Get(k);
      const S::ExprRef* e = p.value_as_ExprRef();
      if (!e || !e->outputs()) continue;
      const std::span<const std::uint32_t> outputs(e->outputs()->data(), e->outputs()->size());
      if (!of_the_row(graph, outputs)) continue;
      const std::string property = S::EnumNamePropertyId(p.id());
      of_table(i, property, outputs, std::uint32_t(over[i]));
      if (nodes->Get(i)->kind_type() != S::NodeKind::Surface || !own_of_each_copy(p.id()))
        refuse(ir::code("NOT_DRAWN_YET"), i, "has a " + property + " that each copy has its own of; only a surface's BaseColor, Metalness, "
                                                 "Roughness, Emission and Opacity can be so yet, and place, turn and size by the table's columns");
      else if (outputs.size() != property_info(p.id())->components)
        refuse(ir::code("COPIES_INVALID"), i, "has a " + property + " of " + std::to_string(outputs.size()) + " values, and it is " +
                                                  std::to_string(property_info(p.id())->components));
      own.push_back({i, p.id()});
    }
  }
  if (!ok) return false;
  // What the GPU works out for every row has no form for a sampled function yet, however far back it is read.
  for (std::uint32_t i = 0; i < count; ++i) {
    std::uint32_t table = kNone;
    std::vector<std::vector<std::uint32_t>> roots;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> columns;
    if (const S::Copies* c = nodes->Get(i)->kind_as_Copies()) {
      table = c->table();
      if (nodes->Get(table)->kind_as_Table()->rows() > kMostCopies)
        refuse(ir::code("NOT_DRAWN_YET"), i, "copies something for " + std::to_string(nodes->Get(table)->kind_as_Table()->rows()) +
                                                 " rows, and at most " + std::to_string(kMostCopies) + " are drawn yet");
      for (std::uint32_t x : {c->place(), c->turn(), c->size(), c->shown(), c->which()})
        if (x != kNone) columns.push_back({table, x});
    }
    for (const auto& [node, property] : own)
      if (node == i)
        for (const S::Property* p : *nodes->Get(i)->properties())
          if (const S::ExprRef* e = p->value_as_ExprRef(); p->id() == property && e && e->outputs()) roots.emplace_back(e->outputs()->begin(), e->outputs()->end());
    std::set<std::pair<std::uint32_t, std::uint32_t>> met;
    bool sampled = false;
    while (!roots.empty() || !columns.empty()) {
      if (!columns.empty()) {
        const auto at = columns.back();
        columns.pop_back();
        if (!met.insert(at).second) continue;
        const S::Table* t = nodes->Get(at.first)->kind_as_Table();
        const S::ExprRef* f = at.second < size_of(t->columns()) ? t->columns()->Get(at.second)->formula() : nullptr;
        if (f && f->outputs()) roots.emplace_back(f->outputs()->begin(), f->outputs()->end());
        continue;
      }
      const std::vector<std::uint32_t> from = std::move(roots.back());
      roots.pop_back();
      each_reached(graph, from, [&](const ExprNode& n) {
        sampled = sampled || n.op == ExprOp::Sampled || n.op == ExprOp::Field;
        if (n.op != ExprOp::Column) return;
        const S::ColumnRead& r = *comp->column_reads()->Get(n.index);
        if (r.component() != kRowItself && r.component() != kRowNumber) columns.push_back({r.table(), r.column()});
      });
    }
    if (sampled)
      refuse(ir::code("NOT_DRAWN_YET"), i, "is of copies that a formula with a sampled function places or colours; work its values out in "
                                               "the script, as a column of constants or samples");
  }
  for (std::uint32_t k = 0; !own.empty() && k < size_of(comp->tracks()); ++k) {
    const S::Track& t = *comp->tracks()->Get(k);
    for (const auto& [node, property] : own)
      if (t.node() == node && t.property() == property)
        refuse(ir::code("NOT_DRAWN_YET"), node, "has a " + std::string(S::EnumNamePropertyId(property)) + " that each copy has its own of and an "
                                                    "animation of it; put the change into the column, which can be a formula of time and trackers");
  }
  return ok;
}

// ---- Where copies are, for who works out what they do ---------------------------------------------------------------------

namespace {
/// What leads from a copied node's own space to that of the Copies.
Mat4 below(const auto& nodes, std::uint32_t node, const EvaluatedScene& scene) {
  Mat4 m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (std::int32_t a = std::int32_t(node); a != nodes[node].copied; a = nodes[std::size_t(a)].parent) m = multiply(scene.nodes[std::size_t(a)].local, m);
  return m;
}
}  // namespace

std::optional<std::uint32_t> SceneEvaluator::copied_by(std::uint32_t node) const {
  const std::int32_t over = impl_->nodes[node].copied;
  return over < 0 ? std::nullopt : std::optional(std::uint32_t(over));
}

std::vector<SceneEvaluator::Copy> SceneEvaluator::copies_of(std::uint32_t node, const EvaluatedScene& scene) const {
  std::vector<Copy> out;
  const std::int32_t over = impl_->nodes[node].copied;
  if (over < 0) return out;
  const S::Copies& c = *impl_->container->package()->composition()->nodes()->Get(std::uint32_t(over))->kind_as_Copies();
  const Mat4 from = below(impl_->nodes, node, scene);
  std::vector<std::uint32_t> columns;
  std::array<std::size_t, 5> first{};
  std::size_t wide = 0;
  const std::array<std::uint32_t, 5> of{c.place(), c.turn(), c.size(), c.shown(), c.which()};
  for (std::size_t k = 0; k < 5; ++k)
    if (of[k] != kNone) first[k] = wide, wide += impl_->rows->width(c.table(), of[k]), columns.push_back(of[k]);
  const auto [time, reads] = impl_->taken_by(std::uint32_t(over), scene);
  impl_->rows->each(c.table(), columns, {time, reads}, [&](std::uint32_t row, std::span<const double> v) {  // rows.slang's rowsPlace
    const auto has = [&](std::size_t k) { return of[k] != kNone; };
    const std::array<double, 3> place = has(0) ? std::array{v[first[0]], v[first[0] + 1], v[first[0] + 2]} : std::array{0., 0., 0.};
    const std::array<double, 4> q = has(1) ? std::array{v[first[1]], v[first[1] + 1], v[first[1] + 2], v[first[1] + 3]} : std::array{0., 0., 0., 1.};
    std::array<double, 3> size{1, 1, 1};
    if (has(2)) for (std::size_t k = 0; k < 3; ++k) size[k] = v[first[2] + (impl_->rows->width(c.table(), of[2]) == 1 ? 0 : k)];
    if (has(3) && !(std::isfinite(v[first[3]]) && v[first[3]] != 0)) return;
    if (const double which = has(4) ? std::floor(v[first[4]] + .5) : 0; !(which == double(impl_->nodes[node].child))) return;
    const auto [x, y, z, w] = q;
    const Mat4 m{(1 - 2 * (y * y + z * z)) * size[0], 2 * (x * y + z * w) * size[0], 2 * (x * z - y * w) * size[0], 0,
                 2 * (x * y - z * w) * size[1], (1 - 2 * (x * x + z * z)) * size[1], 2 * (y * z + x * w) * size[1], 0,
                 2 * (x * z + y * w) * size[2], 2 * (y * z - x * w) * size[2], (1 - 2 * (x * x + y * y)) * size[2], 0,
                 place[0], place[1], place[2], 1};
    if (std::ranges::all_of(m, [](double k) { return std::isfinite(k); })) out.push_back({row, multiply(m, from)});
  });
  return out;
}

ir::Hash SceneEvaluator::copies_key(std::uint32_t node, const EvaluatedScene& scene) const {
  const std::int32_t over = impl_->nodes[node].copied;
  if (over < 0) return {};
  const S::Copies& c = *impl_->container->package()->composition()->nodes()->Get(std::uint32_t(over))->kind_as_Copies();
  const auto [time, reads] = impl_->taken_by(std::uint32_t(over), scene);
  std::vector<std::uint8_t> all;
  const auto put = [&](const void* p, std::size_t n) { all.insert(all.end(), static_cast<const std::uint8_t*>(p), static_cast<const std::uint8_t*>(p) + n); };
  const Mat4 from = below(impl_->nodes, node, scene);
  put(from.data(), sizeof from);
  put(impl_->rows->rows_key(c.table(), {time, reads}).bytes.data(), 32);
  for (const std::uint32_t k : {c.place(), c.turn(), c.size(), c.shown(), c.which()})
    if (k != kNone) put(impl_->rows->key(c.table(), k, {time, reads}).bytes.data(), 32);
  return ir::blake3(all);
}

}  // namespace palladion::eval
