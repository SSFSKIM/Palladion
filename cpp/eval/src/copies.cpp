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
#include "row_checks.h"

namespace palladion::eval {

namespace S = palladion::schema;

namespace {

template <class V>
std::uint32_t size_of(const V* v) { return v ? v->size() : 0; }

}  // namespace

namespace {
bool draws_2d(S::NodeKind k) {
  return k == S::NodeKind::Path2D || k == S::NodeKind::Text || k == S::NodeKind::Equation || k == S::NodeKind::Glyph;
}
bool holds_2d(S::NodeKind k) { return k == S::NodeKind::Group || k == S::NodeKind::FlexContainer || k == S::NodeKind::GridContainer; }
}  // namespace

bool own_of_each_copy(S::NodeKind kind, S::PropertyId id) {
  using P = S::PropertyId;
  if (kind == S::NodeKind::Surface || kind == S::NodeKind::SurfaceMark) return id == P::BaseColor || id == P::Metalness || id == P::Roughness || id == P::Emission || id == P::Opacity;
  if (id == P::Opacity) return draws_2d(kind) || holds_2d(kind);
  return draws_2d(kind) && (id == P::FillColor || id == P::StrokeColor || id == P::FillOpacity || id == P::StrokeOpacity);
}

namespace {
struct HeldBy {  // a Copies: what is below it
  bool copies = false, solid = false, marks = false;
};
std::vector<HeldBy> held_by_copies(const S::Composition& comp) {
  std::vector<HeldBy> out(size_of(comp.nodes()));
  std::vector<std::int32_t> over(out.size(), -1);
  for (std::uint32_t i = 0; i < out.size(); ++i) {
    const S::Node& n = *comp.nodes()->Get(i);
    out[i].copies = n.kind_as_Copies() != nullptr;
    if (const std::int32_t up = n.parent(); up >= 0 && up < std::int32_t(i))
      over[i] = comp.nodes()->Get(std::uint32_t(up))->kind_as_Copies() ? up : over[std::size_t(up)];
    if (over[i] < 0) continue;
    HeldBy& at = out[std::size_t(over[i])];
    at.solid |= n.kind_as_Surface() || n.kind_as_Lines(), at.marks |= n.kind_as_SurfaceMark() != nullptr;
  }
  return out;
}
}  // namespace

std::vector<char> flat_copies(const S::Composition& comp) {
  std::vector<char> out;
  for (const HeldBy& c : held_by_copies(comp)) out.push_back(c.copies && !c.solid && !c.marks);
  return out;
}

std::vector<char> mark_copies(const S::Composition& comp) {
  std::vector<char> out;
  for (const HeldBy& c : held_by_copies(comp)) out.push_back(c.copies && !c.solid && c.marks);
  return out;
}

namespace {

/// Why node `i` cannot be copied in 2D yet, and what can be done in its place, if anything; empty where it can. What a
/// frame does to a picture as a whole, it does to that of all copies: their Copies takes it. A blend mode over more than one
/// draw is refused where the scene is prepared, which knows (scene.cpp).
std::pair<std::string, std::string> not_copied_2d(const S::Node& n) {
  const S::NodeKind k = n.kind_type();
  if (!draws_2d(k) && !holds_2d(k) && k != S::NodeKind::Tracker && !is_definition(k)) return {std::string("is a ") + S::EnumNameNodeKind(k), ""};
  if (n.embedding() != S::Embedding::Inherit && n.embedding() != S::Embedding::Screen) return {std::string("is ") + S::EnumNameEmbedding(n.embedding()) + " content", ""};
  if (n.part() == S::Part::Clip || n.part() == S::Part::Mask)
    return {n.part() == S::Part::Clip ? "clips its group" : "masks its group", "a group around all the copies can be clipped or masked"};
  if (n.isolate() || (n.blend() != S::BlendMode::Normal && holds_2d(k)))
    return {"is a group that shows as one picture", "all the copies together can, and what is a fill or a stroke alone can blend by itself"};
  if (size_of(n.order_by())) return {"may be painted beside another node", "all the copies together can be"};
  if (has_layers(n)) return {"stands before the camera in a way of its own", "all the copies together can"};
  if (const S::Path2D* path = n.kind_as_Path2D(); path && path->source_type() == S::PathSource::LatticeLines) return {"is a path of lattice lines", ""};
  for (std::uint32_t p = 0; p < size_of(n.properties()); ++p) {
    if (n.properties()->Get(p)->id() != S::PropertyId::LayerOpacity) continue;
    const S::Constant* c = n.properties()->Get(p)->value_as_Constant();
    if (!c || size_of(c->values()) != 1 || c->values()->Get(0) != 1)
      return {"fades as one picture (LayerOpacity)", "an Opacity fades each of its draws, and all the copies together can fade as one"};
  }
  return {};
}

/// Why each copy cannot have its own `id` of node `n`, a 2D one; empty where it can.
std::string not_its_own_2d(const S::Composition& comp, const S::Node& n, S::PropertyId id) {
  using P = S::PropertyId;
  if (!own_of_each_copy(n.kind_type(), id))
    return "; only the FillColor, StrokeColor, FillOpacity and StrokeOpacity of what is drawn and the Opacity of it and of "
           "groups can be so yet, and place, turn and size by the table's columns";
  if (id == P::Opacity) return {};
  const S::Path2D* path = n.kind_as_Path2D();
  std::string why;
  if (path)
    each_drawing(*path, [&](const auto& drawing) {
      const S::PaintUse* use = id == P::FillColor || id == P::FillOpacity ? drawing.fill_paint() : drawing.stroke_paint();
      if (!use) return;
      const bool colour = id == P::FillColor || id == P::StrokeColor;
      if (colour) why = ", and a gradient or a picture paints it there";
      else if (use->node() < size_of(comp.nodes()) && comp.nodes()->Get(use->node())->kind_as_SoftPicture()) why = ", and a picture of other nodes paints it there";
    });
  return why;
}

}  // namespace

std::array<std::uint32_t, kCloudColumns> cloud_columns(const S::CloudOf& c) {
  return {c.place(), c.radius(), c.flat(), c.heads(), c.torn(), c.thin(), c.streaks(), c.came(), c.life(), c.rises(), c.spreads(), c.drawn()};
}

bool of_the_row(const Graph& graph, std::span<const std::uint32_t> outputs) {
  bool found = false;
  each_reached(graph, outputs, [&](const ExprNode& n) { found = found || (n.op == ExprOp::Column && n.a == kNone); });
  return found;
}

std::vector<std::uint32_t> form_values(const Graph& graph, const S::Surface& surface) {
  if (!surface.bend() || !surface.bend()->outputs()) return {};
  const std::span<const std::uint32_t> outputs(surface.bend()->outputs()->data(), surface.bend()->outputs()->size());
  if (!of_the_row(graph, outputs)) return {};
  std::vector<std::uint32_t> out, stack(outputs.rbegin(), outputs.rend());
  std::set<std::uint32_t> seen;
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (!seen.insert(x).second) continue;
    if (graph.nodes[x].op == ExprOp::Column) {
      out.push_back(x);
      continue;
    }
    const auto of = graph.nodes[x].operands();
    for (std::size_t k = of.size(); k-- > 0;) stack.push_back(of[k]);
  }
  return out;
}

std::vector<std::uint32_t> form_values_below(const S::Composition& comp, const Graph& graph, std::uint32_t copies) {
  std::vector<std::uint32_t> out;
  std::vector<char> below(size_of(comp.nodes()));
  for (std::uint32_t i = copies + 1; i < below.size(); ++i) {
    const S::Node& n = *comp.nodes()->Get(i);
    below[i] = n.parent() == std::int32_t(copies) || (n.parent() >= 0 && below[std::size_t(n.parent())]);
    if (const S::Surface* f = below[i] ? n.kind_as_Surface() : nullptr)
      for (const std::uint32_t x : form_values(graph, *f))
        if (std::ranges::find(out, x) == out.end()) out.push_back(x);
  }
  return out;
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
  const std::vector<char> flat = flat_copies(*comp), marks = mark_copies(*comp);
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Node& n = *nodes->Get(i);
    const std::int32_t up = n.parent();
    if (up >= 0 && up < std::int32_t(i)) {
      const bool copies = nodes->Get(std::uint32_t(up))->kind_as_Copies() != nullptr;
      over[i] = copies ? up : over[std::size_t(up)];
      if (copies && n.part() == S::Part::Content && !is_definition(n.kind_type()) && n.kind_type() != S::NodeKind::Tracker && (n.kind_type() != S::NodeKind::SurfaceMark || marks[std::size_t(up)])) ++children[std::size_t(up)];
    }
    any = any || n.kind_as_Copies();
    if (over[i] >= 0 && flat[std::size_t(over[i])]) {
      if (const auto [why, instead] = not_copied_2d(n); !why.empty())
        refuse(ir::code("NOT_DRAWN_YET"), i, why + " below " + check.named(std::uint32_t(over[i])) + ", which cannot be copied yet" +
                                                 (instead.empty() ? ": in 2D paths, text, equations and groups of them can, in 3D surfaces, lines in space and groups of them" : "; " + instead));
    } else if (over[i] >= 0) {
      const S::NodeKind k = n.kind_type();
      if (draws_2d(k))
        refuse(ir::code("NOT_DRAWN_YET"), i, "is 2D and stands beside what is of the 3D scene below " + check.named(std::uint32_t(over[i])) +
                                                 ", which cannot be copied together yet; give each a Copies of the same table");
      else if (k != S::NodeKind::Group && k != S::NodeKind::Surface && k != S::NodeKind::SurfaceMark && k != S::NodeKind::Lines && k != S::NodeKind::Tracker && !is_definition(k))
        refuse(ir::code("NOT_DRAWN_YET"), i, "is a " + std::string(S::EnumNameNodeKind(k)) + " below " + check.named(std::uint32_t(over[i])) +
                                                 ", and only 3D surfaces, lines in space and groups of them can be copied yet");
      if (const S::Surface* f = n.kind_as_Surface(); f && f->source_as_ParametricSurface())
        refuse(ir::code("NOT_DRAWN_YET"), i, "is a surface given by a formula below " + check.named(std::uint32_t(over[i])) +
                                                 ", and only meshes can be copied yet: solids, models, curves through points");
    }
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
      using K = S::ColumnKind;
      std::vector<RowChecks::Wanted> wanted{{"place", at[0], {{K::Place, 3}}, "a Place 3 wide"}};
      constexpr std::array names{"place", "radius", "flat", "heads", "torn", "thin", "streaks", "came", "life", "rises", "spreads", "drawn"};
      for (std::size_t k = 1; k < at.size(); ++k) {
        const std::uint32_t wide = k == 8 ? 4 : k == 7 || k == 9 || k == 10 ? 3 : 1;
        wanted.push_back({names[k], at[k], {{K::Number, wide}}, wide == 4 ? "a Number 4 wide" : wide == 3 ? three : one});
      }
      check.columns(ir::code("DENSITY_INVALID"), i, c.table(), wanted);
    }
    const S::Copies* c = n.kind_as_Copies();
    if (!c) continue;
    if (!check.table_of(ir::code("COPIES_INVALID"), i, c->table())) continue;
    using K = S::ColumnKind;
    const bool two = flat[i];
    if (two) {
      std::int32_t card = std::int32_t(i);
      while (nodes->Get(std::uint32_t(card))->embedding() == S::Embedding::Inherit && nodes->Get(std::uint32_t(card))->parent() >= 0 &&
             nodes->Get(std::uint32_t(card))->parent() < card)
        card = nodes->Get(std::uint32_t(card))->parent();
      if (const S::Embedding e = nodes->Get(std::uint32_t(card))->embedding(); e != S::Embedding::Inherit && e != S::Embedding::Screen)
        refuse(ir::code("NOT_DRAWN_YET"), i, std::string("copies 2D nodes on ") + S::EnumNameEmbedding(e) + " content, a card or a curve in the 3D "
                                                 "scene, and they are only copied on the screen yet");
    }
    using May = decltype(RowChecks::Wanted::may);
    const RowChecks::Wanted wanted[] = {{"place", c->place(), two ? May{{K::Place, 2}, {K::Place, 3}} : May{{K::Place, 3}}, two ? "a Place 2 or 3 wide" : "a Place 3 wide"},
                             {"turn", c->turn(), two ? May{{K::Turn, 4}, {K::Number, 1}} : May{{K::Turn, 4}}, two ? "a Turn or a Number 1 wide" : "a Turn"},
                             {"size", c->size(), two ? May{{K::Number, 1}, {K::Number, 2}, {K::Number, 3}} : May{{K::Number, 1}, {K::Number, 3}},
                              two ? "a Number 1, 2 or 3 wide" : "a Number 1 or 3 wide"},
                             {"shown", c->shown(), {{K::Number, 1}, {K::Whole, 1}}, "a Number or a Whole 1 wide"},
                             {"which", c->which(), {{K::Number, 1}, {K::Whole, 1}}, "a Number or a Whole 1 wide"}};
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
    if (const std::uint32_t of = matter_of(*comp, *nodes->Get(i)); of < count && over[i] < 0)
      for (const std::uint32_t v : values_of_the_row(*comp, graph, of))
        refuse(ir::code("COPIES_INVALID"), v, "gives a shader's field a value of the row, and " + check.named(i) + " is made of that inside without being a copy");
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
      if (flat[std::size_t(over[i])]) {
        if (const std::string why = not_its_own_2d(*comp, *nodes->Get(i), p.id()); !why.empty())
          refuse(ir::code("NOT_DRAWN_YET"), i, "has a " + property + " that each copy has its own of" + why);
        else if (outputs.size() != property_info(p.id())->components)
          refuse(ir::code("COPIES_INVALID"), i, "has a " + property + " of " + std::to_string(outputs.size()) + " values, and it is " +
                                                    std::to_string(property_info(p.id())->components));
      } else if (nodes->Get(i)->kind_type() == S::NodeKind::SurfaceMark && !marks[std::size_t(over[i])])
        refuse(ir::code("NOT_DRAWN_YET"), i, "is painted onto what is copied with it, and has a " + property + " that each copy has its own of, which nothing draws yet");
      else if ((nodes->Get(i)->kind_type() != S::NodeKind::Surface && nodes->Get(i)->kind_type() != S::NodeKind::SurfaceMark) || !own_of_each_copy(nodes->Get(i)->kind_type(), p.id()))
        refuse(ir::code("NOT_DRAWN_YET"), i, "has a " + property + " that each copy has its own of; only a surface's or a mark's BaseColor, Metalness, "
                                                 "Roughness, Emission and Opacity can be so yet, and place, turn and size by the table's columns");
      else if (outputs.size() != property_info(p.id())->components)
        refuse(ir::code("COPIES_INVALID"), i, "has a " + property + " of " + std::to_string(outputs.size()) + " values, and it is " +
                                                  std::to_string(property_info(p.id())->components));
      own.push_back({i, p.id()});
    }
  }
  // A form of each copy's own (form_values).
  for (std::uint32_t i = 0; i < count; ++i) {
    const S::Surface* f = over[i] < 0 ? nullptr : nodes->Get(i)->kind_as_Surface();
    if (!f) continue;
    const std::vector<std::uint32_t> values = form_values(graph, *f);
    if (values.empty()) continue;
    of_table(i, "bend", {f->bend()->outputs()->data(), f->bend()->outputs()->size()}, std::uint32_t(over[i]));
    bool by_place = false;
    each_reached(graph, values, [&](const ExprNode& n) { by_place = by_place || n.op == ExprOp::Param || n.op == ExprOp::LoopIndex || n.op == ExprOp::LoopState; });
    if (by_place)
      refuse(ir::code("NOT_DRAWN_YET"), i, "has a bend that asks a table for a row that it works out from the place of a point, which nothing draws yet; one that it works out from the copy's own row can be asked for");
    if (values.size() > kMostFormValues)
      refuse(ir::code("NOT_DRAWN_YET"), i, "has a bend that reads " + std::to_string(values.size()) + " numbers of each copy's row, and " + std::to_string(kMostFormValues) + " are the most yet");
    if (f->body() || f->body_with() != kNone)
      refuse(ir::code("NOT_DRAWN_YET"), i, "holds a body of matter and has a bend of each copy's own; only skins can have one yet");
    if (f->source_type() != S::SurfaceSource::SampledMesh)
      refuse(ir::code("NOT_DRAWN_YET"), i, "is a formula's surface or posed by a rig, and has a bend of each copy's own; only a mesh by itself can have one yet");
  }
  // The node has no value of what each copy has its own of, and nothing asks it for one.
  for (std::uint32_t r = 0; r < size_of(comp->reads()); ++r) {
    const S::Read& e = *comp->reads()->Get(r);
    if (e.channel() == S::ReadChannel::Property && std::ranges::find(own, std::pair(e.node(), e.property())) != own.end())
      refuse(ir::code("NOT_DRAWN_YET"), e.node(), "has a " + std::string(S::EnumNamePropertyId(e.property())) + " that each copy has its own of, and something "
                                                      "follows it, which has no one value; follow what the column is worked out from");
  }
  // A picture of nodes is made once for all copies: of what is copied it shows nothing that a row decides.
  const auto up = [&](std::uint32_t m) { return nodes->Get(m)->parent() < std::int32_t(m) ? nodes->Get(m)->parent() : -1; };
  for (std::uint32_t i = 0; i < count; ++i)
    for (const S::PaintUse* use : paint_uses(*nodes->Get(i))) {
      const S::SoftPicture* soft = use->node() < count ? nodes->Get(use->node())->kind_as_SoftPicture() : nullptr;
      if (!soft || soft->source() >= count) continue;
      const std::uint32_t from = soft->source();
      const bool here = over[i] >= 0 && flat[std::size_t(over[i])], there = over[from] >= 0 && flat[std::size_t(over[from])];
      if ((here || there) && over[i] != over[from])
        refuse(ir::code("NOT_DRAWN_YET"), i, "is painted by a picture of " + check.named(from) + ", and only one of the two is copied, or each for other rows" +
                                                 (there && !here ? "; a picture of " + check.named(std::uint32_t(over[from])) + " shows all the copies" : std::string()));
      else if (here)
        for (const auto& [node, property] : own)
          for (std::int32_t m = std::int32_t(node); m >= std::int32_t(from); m = up(std::uint32_t(m)))
            if (m == std::int32_t(from)) {
              refuse(ir::code("NOT_DRAWN_YET"), node, "has a " + std::string(S::EnumNamePropertyId(property)) + " that each copy has its own of, and " +
                                                          check.named(i) + " is painted by a picture of it, which is one for all copies yet");
              break;
            }
    }
  if (!check.ok()) return false;
  // What the GPU works out for every row has no form for a field yet, however far back it is read. What is
  // copied in 2D is worked out on the processor, which has.
  for (std::uint32_t i = 0; i < count; ++i) {
    std::uint32_t table = kNone;
    std::vector<std::vector<std::uint32_t>> roots;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> columns;
    if (const S::Copies* c = nodes->Get(i)->kind_as_Copies()) {
      table = c->table();
      const std::uint32_t most = flat[i] ? kMostFlatCopies : marks[i] ? kMostMarks : kMostCopies;
      if (nodes->Get(table)->kind_as_Table()->rows() > most)
        refuse(ir::code("NOT_DRAWN_YET"), i, "copies something for " + std::to_string(nodes->Get(table)->kind_as_Table()->rows()) +
                                                 " rows, and at most " + std::to_string(most) + " are drawn yet" + (flat[i] ? " in 2D" : marks[i] ? " of what is painted onto things" : ""));
      if (flat[i]) continue;
      for (std::uint32_t x : {c->place(), c->turn(), c->size(), c->shown(), c->which()})
        if (x != kNone) columns.push_back({table, x});
    }
    for (const auto& [node, property] : own)
      if (node == i && !flat[std::size_t(over[i])])
        for (const S::Property* p : *nodes->Get(i)->properties())
          if (const S::ExprRef* e = p->value_as_ExprRef(); p->id() == property && e && e->outputs()) roots.emplace_back(e->outputs()->begin(), e->outputs()->end());
    if (check.sampled(std::move(columns), std::move(roots)))
      refuse(ir::code("NOT_DRAWN_YET"), i, "is of copies that a formula with a sampled field places or colours, or a bend that reads one; "
                                               "a function of one number (X.SampledTable) is drawn, and so are values worked out in the "
                                               "script, as a column of constants or samples");
  }
  for (std::uint32_t k = 0; k < size_of(comp->tracks()); ++k) {
    const S::Track& t = *comp->tracks()->Get(k);
    if (t.property() == S::PropertyId::LayerOpacity && t.node() < count && over[t.node()] >= 0 && flat[std::size_t(over[t.node()])])
      refuse(ir::code("NOT_DRAWN_YET"), t.node(), "fades as one picture (LayerOpacity) below " + check.named(std::uint32_t(over[t.node()])) +
                                                      ", which cannot be copied yet; an Opacity fades each of its draws, and all the copies together can fade as one");
    for (const auto& [node, property] : own)
      if (t.node() == node && t.property() == property)
        refuse(ir::code("NOT_DRAWN_YET"), node, "has a " + std::string(S::EnumNamePropertyId(property)) + " that each copy has its own of and an "
                                                    "animation of it; put the change into the column, which can be a formula of time and trackers");
  }
  return check.ok();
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
