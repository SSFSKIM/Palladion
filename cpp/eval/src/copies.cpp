#include "palladion/eval/copies.h"

#include <array>
#include <map>
#include <set>
#include <string>
#include <utility>

#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "row_checks.h"

namespace palladion::eval {

namespace S = palladion::schema;

namespace {

template <class V>
std::uint32_t size_of(const V* v) { return v ? v->size() : 0; }

}  // namespace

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
  if (!comp) return true;
  bool any = false;
  RowChecks check(*comp, graph, d);
  const auto refuse = [&](const ir::DiagnosticCode& code, std::uint32_t node, const std::string& what) { check.refuse(code, node, what); };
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
      if (k != S::NodeKind::Group && k != S::NodeKind::Surface && k != S::NodeKind::Lines && k != S::NodeKind::Tracker && !is_definition(k))
        refuse(ir::code("NOT_DRAWN_YET"), i, "is a " + std::string(S::EnumNameNodeKind(k)) + " below " + check.named(std::uint32_t(over[i])) +
                                                 ", and only 3D surfaces, lines in space and groups of them can be copied yet");
      if (const S::Surface* f = n.kind_as_Surface(); f && f->source_as_ParametricSurface())
        refuse(ir::code("NOT_DRAWN_YET"), i, "is a surface given by a formula below " + check.named(std::uint32_t(over[i])) +
                                                 ", and only meshes can be copied yet: solids, models, curves through points");
    }
    const S::Copies* c = n.kind_as_Copies();
    if (!c) continue;
    if (!check.table_of(ir::code("COPIES_INVALID"), i, c->table())) continue;
    using K = S::ColumnKind;
    const RowChecks::Wanted wanted[] = {{"place", c->place(), {K::Place, K::Place}, {3, 3}, "a Place 3 wide"},
                                        {"turn", c->turn(), {K::Turn, K::Turn}, {4, 4}, "a Turn"},
                                        {"size", c->size(), {K::Number, K::Number}, {1, 3}, "a Number 1 or 3 wide"},
                                        {"shown", c->shown(), {K::Number, K::Whole}, {1, 1}, "a Number or a Whole 1 wide"},
                                        {"which", c->which(), {K::Number, K::Whole}, {1, 1}, "a Number or a Whole 1 wide"}};
    check.columns(ir::code("COPIES_INVALID"), i, c->table(), wanted);
  }
  if (!any) return check.ok();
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
        refuse(ir::code("COPIES_INVALID"), i, "has a " + what + " of the row of " + (of < count ? check.named(of) : "node " + std::to_string(of)) +
                                                  ", and what it stands in is copied for the rows of " + check.named(table));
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
        refuse(ir::code("COPIES_INVALID"), v, "gives a shader's field a value of the row, and " + check.named(i) + " wears that shader without being a copy");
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
  if (!check.ok()) return false;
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
    if (check.sampled(std::move(columns), std::move(roots)))
      refuse(ir::code("NOT_DRAWN_YET"), i, "is of copies that a formula with a sampled function or a field places or colours; work its values out in "
                                               "the script, as a column of constants or samples");
  }
  for (std::uint32_t k = 0; !own.empty() && k < size_of(comp->tracks()); ++k) {
    const S::Track& t = *comp->tracks()->Get(k);
    for (const auto& [node, property] : own)
      if (t.node() == node && t.property() == property)
        refuse(ir::code("NOT_DRAWN_YET"), node, "has a " + std::string(S::EnumNamePropertyId(property)) + " that each copy has its own of and an "
                                                    "animation of it; put the change into the column, which can be a formula of time and trackers");
  }
  return check.ok();
}

}  // namespace palladion::eval
