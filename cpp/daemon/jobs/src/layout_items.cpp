// What an item of a flex or grid container is: layout.cpp's header comment states the rule.
#include "layout_items.h"

#include <algorithm>
#include <cmath>

#include <flatbuffers/flatbuffers.h>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"

namespace palladion::daemon::jobs::layout {

namespace S = palladion::schema;

namespace {

// The range of a typeset item's own scale: the typesetting interface's leaf scale (version 5,
// PLD_TS_NODE_SCALE), 2^-16 to 2^16.
constexpr double kMinScale = 1.0 / 65536, kMaxScale = 65536;

// Whether a node under a group item counts in the group's box: a clip and a mask do not, nor does a whole SoftPicture
// (a shadow, a glow), whose own turn and size say where it falls and may follow the scene.
bool has_room(const S::Node& n) {
  const S::Path2D* path = n.kind_as_Path2D();
  return eval::takes_room(n.part()) && !(path && path->source_type() == S::PathSource::NONE);
}

}  // namespace

ir::Diagnostic& at_node(ir::Diagnostics& d, const S::ScenePackage& pkg, std::uint32_t i, std::string message) {
  const S::Node* n = pkg.composition()->nodes()->Get(i);
  const std::string name = n->type_name() ? n->type_name()->str() : "node";
  ir::Diagnostic& x = d.add(ir::code("LAYOUT_UNSUPPORTED"), name + " (node " + std::to_string(i) + "): " + message);
  x.node_id = n->id();
  if (const S::Provenance* p = n->provenance()) {
    if (p->file()) x.file = p->file()->str();
    x.line = p->line();
  }
  return x;
}

std::string named(const S::ScenePackage& pkg, std::uint32_t i) {
  const S::Node& n = *pkg.composition()->nodes()->Get(i);
  std::string s = n.type_name() ? n.type_name()->str() : std::string("node");
  if (n.key()) s += "[" + n.key()->str() + "]";
  s += " (node " + std::to_string(i);
  if (const S::Provenance* p = n.provenance(); p && p->file()) s += ", " + p->file()->str() + ":" + std::to_string(p->line());
  return s + ")";
}

std::optional<std::string> read_reached(const S::ScenePackage& pkg, const eval::Graph& graph,
                                        std::span<const std::uint32_t> outputs) {
  std::vector<bool> seen(graph.nodes.size(), false);
  std::vector<std::uint32_t> stack(outputs.begin(), outputs.end());
  std::optional<std::uint32_t> first;
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (x >= graph.nodes.size() || seen[x]) continue;
    seen[x] = true;
    const eval::ExprNode& e = graph.nodes[x];
    if (e.op == eval::ExprOp::Read && (!first || e.index < *first)) first = e.index;
    for (const std::uint32_t o : e.operands()) stack.push_back(o);
  }
  if (!first) return std::nullopt;
  const auto* reads = pkg.composition()->reads();
  const std::uint32_t count = pkg.composition()->nodes()->size();
  const S::Read* r = reads && *first < reads->size() ? reads->Get(*first) : nullptr;
  if (!r || r->node() >= count) return "Composition.reads[" + std::to_string(*first) + "], a read of another node";
  if (r->channel() == S::ReadChannel::Property) {
    const eval::PropertyInfo* info = eval::property_info(r->property());
    return "the " + std::string(info ? info->name : "?") + " of " + named(pkg, r->node());
  }
  return (r->channel() == S::ReadChannel::World ? "the transform of " : "the box of ") + named(pkg, r->node());
}

// x' = m[r][0] x + m[r][1] y + m[r][2] z + m[r][3] for rows x, y, z.
struct Items::Affine {
  double m[3][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};

  // True when a point of the plane z = 0 lands on itself in x and y, which is all the layout
  // reads: such a point is taken as it is, with no arithmetic that could touch its last bit.
  bool planar_identity() const {
    return m[0][0] == 1 && m[0][1] == 0 && m[0][3] == 0 && m[1][0] == 0 && m[1][1] == 1 && m[1][3] == 0;
  }
  Affine operator*(const Affine& b) const {
    Affine r;
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 4; ++j) {
        double v = j == 3 ? m[i][3] : 0;
        for (int k = 0; k < 3; ++k) v = v + m[i][k] * b.m[k][j];
        r.m[i][j] = v;
      }
    return r;
  }
};

// A positive uniform scale in the container's plane: the projected 2x2 block is s I up to a
// relative 1e-12 (a full turn, or a turn and its inverse, leaves rounding of that order), and
// s is its first diagonal entry (exactly 1 for the identity).
std::optional<double> Items::uniform_scale(const Affine& a) {
  const double k = std::max({std::abs(a.m[0][0]), std::abs(a.m[0][1]), std::abs(a.m[1][0]), std::abs(a.m[1][1])});
  const double tol = 1e-12 * k;
  // Each test is written so that a NaN entry fails it.
  if (!(a.m[0][0] > 0) || !(a.m[1][1] > 0) || !std::isfinite(k) || !(std::abs(a.m[0][1]) <= tol) ||
      !(std::abs(a.m[1][0]) <= tol) || !(std::abs(a.m[0][0] - a.m[1][1]) <= tol))
    return std::nullopt;
  return a.m[0][0];
}

// A positive uniform scale in all three axes: the whole 3x3 linear part is s I up to the
// same relative tolerance. A nested container needs this, since its subtree may have depth.
std::optional<double> Items::uniform_scale3(const Affine& a) {
  double k = 0;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) k = std::max(k, std::abs(a.m[i][j]));
  const double tol = 1e-12 * k;
  if (!std::isfinite(k) || !(a.m[0][0] > 0)) return std::nullopt;
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      if (!(std::abs(a.m[i][j] - (i == j ? a.m[0][0] : 0)) <= tol)) return std::nullopt;  // NaN fails too
  return a.m[0][0];
}

struct Items::Bounds {
  double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
  void add(const Affine& a, double x, double y) {
    if (a.planar_identity()) return put(x, y);
    put(a.m[0][0] * x + a.m[0][1] * y + a.m[0][3], a.m[1][0] * x + a.m[1][1] * y + a.m[1][3]);
  }
  void put(double x, double y) {
    x0 = std::min(x0, x), x1 = std::max(x1, x);
    y0 = std::min(y0, y), y1 = std::max(y1, y);
  }
  // The box, with the origin (the point the transform took the local origin to, here (0, 0))
  // measured from its top-left corner. An empty extent is a point at the origin.
  Extent extent() const {
    Extent e;
    if (x0 <= x1) e.w = x1 - x0, e.h = y1 - y0, e.ox = -x0, e.oy = y1;
    return e;
  }
};

Items::Items(ir::PackageBuild& build, std::function<const eval::Graph&()> graph)
    : build_(build), pkg_(build.view()), graph_(std::move(graph)) {
  const auto* nodes = pkg_.composition()->nodes();
  children_.resize(nodes->size());
  typeset_.resize(nodes->size(), nullptr);
  for (std::uint32_t i = 1; i < nodes->size(); ++i)
    if (const int p = nodes->Get(i)->parent(); p >= 0) children_[std::uint32_t(p)].push_back(i);
  if (pkg_.baked() && pkg_.baked()->typeset())
    for (const S::TypesetResult* t : *pkg_.baked()->typeset())
      if (t->node() < typeset_.size()) typeset_[t->node()] = t;
  holds_view_.assign(nodes->size(), 0);
  for (std::int64_t a = pkg_.composition()->view_group(); a >= 0 && std::uint64_t(a) < nodes->size();
       a = nodes->Get(std::uint32_t(a))->parent())
    holds_view_[std::size_t(a)] = 1;
}

// A property's base value where its binding time is Constant, and the value it holds unset
// otherwise (an expression of time acts on top of the layout and takes no room). An
// expression's binding time is the validator's: validate()'s facts carried through the scene
// reads (reads.h, facts_through_reads), so a read of a tweened tracker varies. One that is
// Constant only through a read (a node no clip animates) is refused, with refused_ set, rather than measured as the identity and drawn at
// another size. A Glyph's is resolved where what it reads is a base value in turn: its text built
// before its glyphs were measured one by one.
std::array<double, 4> Items::base(std::uint32_t node, S::PropertyId id, ir::Diagnostics& d) {
  const eval::PropertyInfo& info = *eval::property_info(id);
  std::array<double, 4> v = info.unset;
  const S::Node* n = pkg_.composition()->nodes()->Get(node);
  const S::Property* prop = nullptr;
  if (n->properties())
    for (const S::Property* p : *n->properties())
      if (p->id() == id) prop = p;
  if (prop == nullptr) return v;
  if (const S::Constant* c = prop->value_as_Constant()) {
    if (c->values())
      for (std::uint32_t k = 0; k < info.components && k < c->values()->size(); ++k) v[k] = c->values()->Get(k);
  } else if (const S::ExprRef* r = prop->value_as_ExprRef(); r && r->outputs()) {
    const eval::Graph& graph = graph_();
    if (!facts_) {
      std::string error;
      const std::vector<eval::NodeFacts> own = eval::validate(graph, error);
      ir::Diagnostics ignored;  // the validate stage has checked the reads already
      facts_ = eval::facts_through_reads(pkg_, graph, own, ignored).value_or(std::vector<eval::NodeFacts>{});
    }
    std::vector<std::uint32_t> outputs;
    bool read = false;
    for (const std::uint32_t o : *r->outputs()) {
      if (o >= facts_->size()) return info.unset;  // an invalid graph has no facts
      const eval::NodeFacts& f = (*facts_)[o];
      if (f.has_time || f.free || f.params) return info.unset;
      read |= f.has_read;
      outputs.push_back(o);
    }
    if (read) {
      if (n->kind_as_Glyph()) {
        if (!constant_) constant_ = eval::constant_evaluator(pkg_, graph);
        if (const auto x = constant_(outputs)) {
          for (std::size_t k = 0; k < info.components && k < x->size(); ++k) v[k] = (*x)[k];
          return v;
        }
      }
      at_node(d, pkg_, node,
              std::string("its base ") + S::EnumNamePropertyId(id) +
                  " is constant but read from the scene (another node's value that nothing animates), which the "
                  "build cannot evaluate before layout, so the room it takes is unknown: write the value itself");
      refused_ = true;
      return info.unset;
    }
    std::string error;
    const std::optional<eval::Program> program = eval::Program::compile(graph, outputs, 0, error);
    if (!program) return info.unset;
    std::vector<double> out(outputs.size());
    program->evaluate(eval::Point{}, out);
    for (std::size_t k = 0; k < info.components && k < out.size(); ++k) v[k] = out[k];
  }
  return v;
}

// T * R * Rz(angle) * K * S of the node's constant base values (T only when asked for), the evaluator's own
// linear part (properties.h linear_part).
Items::Affine Items::transform(std::uint32_t node, bool translation, ir::Diagnostics& d) {
  const auto q = eval::unit_quaternion(base(node, S::PropertyId::Rotation, d));
  const double angle = base(node, S::PropertyId::Angle, d)[0];
  const auto skew = base(node, S::PropertyId::Skew, d), s = base(node, S::PropertyId::Scale, d);
  const eval::Linear linear = eval::linear_part(q, angle, skew, s);
  Affine a;
  for (int row = 0; row < 3; ++row)
    for (int col = 0; col < 3; ++col) a.m[row][col] = linear[std::size_t(row)][std::size_t(col)];
  if (translation) {
    const auto t = base(node, S::PropertyId::Translation, d);
    for (int row = 0; row < 3; ++row) a.m[row][3] = t[std::size_t(row)];
  }
  return a;
}

const S::PathData* Items::path_data(std::uint32_t node, ir::Diagnostics& d) {
  const S::Node& n = *pkg_.composition()->nodes()->Get(node);
  const S::Path2D* p = n.kind_as_Path2D();
  if (!p) return nullptr;
  const S::PathResource* source = p->source_as_PathResource();
  if (p->source_as_PathSwitch())  // one of several: the one its base Choice picks, whatever it becomes later
    if (const auto* one = eval::alternate_of(n, eval::drawing_of(n, base(node, S::PropertyId::Choice, d)[0])))
      source = one->source_as_PathResource();
  if (!source || !source->data() || source->data()->index() >= build_.resource_count()) return nullptr;
  return flatbuffers::GetRoot<S::PathData>(build_.resource(source->data()->index()).data());
}

// A glyph's whole transform in its typeset, for what is beneath it: T(origin) * local * L of its
// chosen item, choice 0's at the empty choice (cpp/eval/src/scene.cpp, local_of).
Items::Affine Items::glyph_transform(const S::TypesetResult& t, std::uint32_t glyph, ir::Diagnostics& d) {
  Affine local = transform(glyph, true, d);
  if (!t.items() || t.items()->size() == 0) return local;
  const auto& g = *pkg_.composition()->nodes()->Get(glyph)->kind_as_Glyph();
  const auto count = g.alternates() ? g.alternates()->size() : 0;
  const auto choice = eval::glyph_choice(base(glyph, S::PropertyId::Choice, d)[0], 1 + count).value_or(0);
  const auto* a = t.items()->Get(choice == 0 ? g.item() : g.alternates()->Get(choice - 1)->item())->transform();
  Affine linear;
  linear.m[0][0] = a->Get(0), linear.m[1][0] = a->Get(1);
  linear.m[0][1] = a->Get(2), linear.m[1][1] = a->Get(3);
  local = local * linear;
  local.m[0][3] += a->Get(4);
  local.m[1][3] += a->Get(5);
  return local;
}

// A declaration alone (paint, animation, etc.) must not change layout. Once
// any glyph is placed, the original line box no longer describes the setting:
// measure all the chosen glyphs together, including those that did not move.
bool Items::placed(const S::TypesetResult& t, const Affine& m, Bounds& b, ir::Diagnostics& d,
                   std::optional<double>* baseline) {
  if (!t.items() || t.items()->size() == 0) return false;
  const auto* nodes = pkg_.composition()->nodes();
  std::vector<std::pair<std::uint32_t, Affine>> glyphs;
  glyphs.reserve(children_[t.node()].size());
  bool moved = false;
  for (const auto k : children_[t.node()]) {
    if (!nodes->Get(k)->kind_as_Glyph()) continue;
    const auto& a = glyphs.emplace_back(k, transform(k, true, d)).second;
    moved |= !a.planar_identity() || a.m[2][0] != 0 || a.m[2][1] != 0 || a.m[2][3] != 0;
  }
  if (!moved || refused_) return false;

  const auto& ink = build_.glyph_ink.at(t.node());
  std::optional<double> line;
  bool common = true;
  for (const auto& [k, local] : glyphs) {
    const auto& g = *nodes->Get(k)->kind_as_Glyph();
    const auto count = g.alternates() ? g.alternates()->size() : 0;
    const auto choice = eval::glyph_choice(base(k, S::PropertyId::Choice, d)[0], 1 + count);
    if (!choice) continue;  // empty choice: no geometry. Visibility alone never removes room.
    const auto index = *choice == 0 ? g.item() : g.alternates()->Get(*choice - 1)->item();
    const auto& box = ink[index];  // glyph_stage bound every key to its own item
    if (std::isnan(box[0])) continue;

    // The ink already includes the item's transform. As in scene.cpp, the glyph's
    // own transform acts about the item's placed origin, before its parent's.
    const auto* a = t.items()->Get(index)->transform();
    const double x = a->Get(4), y = a->Get(5);
    Affine placed = local;
    placed.m[0][3] += x;
    placed.m[1][3] += y;
    const Affine map = m * placed;
    for (const double u : {box[0], box[2]})
      for (const double v : {box[1], box[3]}) b.add(map, u - x, v - y);
    if (baseline) {
      const double y0 = map.m[1][3] - map.m[1][1] * y;
      if (!uniform_scale(map) || (line && std::abs(y0 - *line) > 1e-12)) common = false;
      if (!line) line = y0;
    }
  }
  if (baseline && common && line) *baseline = b.y1 - *line;
  return true;
}

// Adds what `node`, under `to_item` (its transform into the item's measured frame), and its
// subtree contribute to the extent of Group item `item`; false, with the refusal added, where
// a node beneath the group is of a kind the layout cannot measure.
bool Items::contribute(std::uint32_t item, std::uint32_t node, const Affine& to_item, Bounds& b,
                       ir::Diagnostics& d) {
  const S::Node& n = *pkg_.composition()->nodes()->Get(node);
  bool ok = true;
  switch (n.kind_type()) {
    case S::NodeKind::Text:
    case S::NodeKind::Equation:
      if (const S::TypesetResult* t = typeset_[node]) {
        if (!placed(*t, to_item, b, d))
          for (const double x : {0.0, t->width()})
            for (const double y : {-t->depth(), t->height()}) b.add(to_item, x, y);
      } else {
        ok = false;
      }
      break;
    case S::NodeKind::Path2D:
      if (n.kind_as_Path2D()->source_type() == S::PathSource::NONE) break;  // a whole SoftPicture: no box
      if (n.kind_as_Path2D()->source_type() == S::PathSource::PathSwitch &&
          !eval::alternate_of(n, eval::drawing_of(n, base(node, S::PropertyId::Choice, d)[0])))
        break;  // at rest it draws nothing: a change of shape draws there while it plays
      if (const S::PathData* data = path_data(node, d)) {
        if (data->points())
          for (std::uint32_t k = 0; k + 1 < data->points()->size(); k += 2)
            b.add(to_item, data->points()->Get(k), data->points()->Get(k + 1));
      } else {
        ok = false;
      }
      break;
    case S::NodeKind::Group:
    case S::NodeKind::Glyph:  // accounted for with its typeset parent
    case S::NodeKind::Tracker:
    case S::NodeKind::GradientStop:
    case S::NodeKind::StopList:
    case S::NodeKind::ColorScale:
    case S::NodeKind::LinearGradient:
    case S::NodeKind::RadialGradient:
    case S::NodeKind::SoftPicture:
    case S::NodeKind::ImagePaint:
    case S::NodeKind::Shader:
    case S::NodeKind::ShaderValue:
    case S::NodeKind::FieldPaint:
    case S::NodeKind::FieldSet:
    case S::NodeKind::Form:
    case S::NodeKind::FormLamp:
    case S::NodeKind::FormPaint:
    case S::NodeKind::FormLight:
    case S::NodeKind::RestMesh:
    case S::NodeKind::Edge:
    case S::NodeKind::EdgePlace:
    case S::NodeKind::FrameFinish:
    case S::NodeKind::Table:
    case S::NodeKind::SampledField:
    case S::NodeKind::Wind:
    case S::NodeKind::Pin:
    case S::NodeKind::Vent:
    case S::NodeKind::Bake:
    case S::NodeKind::Footage:
    case S::NodeKind::Rig:
    case S::NodeKind::AudioStemNode: break;  // nothing drawn of its own
    default: ok = false;
  }
  if (!ok) {
    const bool container =
        n.kind_type() == S::NodeKind::FlexContainer || n.kind_type() == S::NodeKind::GridContainer;
    at_node(d, pkg_, item,
            "a Group is laid out as one box over the paths with path data, texts and groups beneath it, and node " +
                std::to_string(node) + " beneath it is of kind " + S::EnumNameNodeKind(n.kind_type()) +
                (container ? ", a container, whose size is the layout's to solve" : "") +
                ": make that node an item of its own, or place the group by its transform outside the container");
  }
  for (const std::uint32_t k : children_[node]) {
    if (!has_room(*pkg_.composition()->nodes()->Get(k))) continue;
    const bool glyph = pkg_.composition()->nodes()->Get(k)->kind_as_Glyph() != nullptr;
    if (glyph && children_[k].empty()) continue;
    const S::TypesetResult* t = glyph ? typeset_[node] : nullptr;
    ok = contribute(item, k, to_item * (t ? glyph_transform(*t, k, d) : transform(k, true, d)), b, d) && ok;
  }
  return ok;
}

std::optional<Extent> Items::measure(std::uint32_t node, ir::Diagnostics& d) {
  const S::Node& n = *pkg_.composition()->nodes()->Get(node);
  refused_ = false;
  // An item that is or holds the 2D camera's view group: its measure would compose the camera's
  // transform (the group's base) into the item's box, so the baked box would follow the camera.
  // Every item in a flow at some state is measured, so this holds for one a pose sets in flow too.
  // Validation refuses this first once V1's rule lands (check_view_group); this copy holds for a
  // build that skips it, as the stage's other refusals do.
  if (holds_view_[node]) {
    const auto* nodes = pkg_.composition()->nodes();
    const std::uint32_t g = pkg_.composition()->view_group();
    const auto named = [&](std::uint32_t i) {
      const S::Node& x = *nodes->Get(i);
      return (x.type_name() ? x.type_name()->str() : std::string("node")) + (x.key() ? "[" + x.key()->str() + "]" : "") +
             " (node " + std::to_string(i) + ")";
    };
    const std::int32_t parent = n.parent();
    const std::string container = parent >= 0 ? named(std::uint32_t(parent)) : "no container";
    // V1's validator's sentence (validate.cpp check_view_group), with no "Composition.view_group: "
    // prefix, so the author meets one wording; for the group itself, the same sentence's form.
    ir::Diagnostic& x = d.add(
        ir::code("LAYOUT_UNSUPPORTED"),
        node == g ? named(g) + ", the view group, is an in-flow item of " + container +
                        ": the item's box would be measured through the camera. Take the item out of the flow "
                        "(LayoutItem.in_flow false, set by no layout pose)"
                  : named(node) + ", which holds the view group " + named(g) + ", is an in-flow item of " + container +
                        ": the item's box would be measured through the camera. Take the view group out of the item, "
                        "or take the item out of the flow (LayoutItem.in_flow false, set by no layout pose)");
    x.node_id = n.id();
    if (const S::Provenance* pr = n.provenance()) {
      if (pr->file()) x.file = pr->file()->str();
      x.line = pr->line();
    }
    return std::nullopt;
  }
  const Affine m = transform(node, false, d);  // the measured linear part
  if (refused_) return std::nullopt;
  if (const S::TypesetResult* t = typeset_[node]) {
    const auto s = uniform_scale(m);
    const bool upright = s && *s >= kMinScale && *s <= kMaxScale;
    Bounds b;
    Extent e;
    std::optional<double> baseline;
    if (placed(*t, m, b, d, upright ? &baseline : nullptr)) {
      e = b.extent();
      e.baseline = baseline;
    } else if (upright) {
      // Set at its own scale: its typeset box, scaled, with its baseline.
      e.w = t->width() * *s;
      e.h = (t->height() + t->depth()) * *s;
      e.oy = t->height() * *s;
      e.baseline = e.oy;
    } else {
      e = sized(m, t->width(), t->height(), t->depth());
    }
    if (refused_) return std::nullopt;
    e.text = n.kind_type() == S::NodeKind::Text;
    if (upright) e.scale = *s;
    return e;
  }
  if (const S::PathData* data = path_data(node, d)) {
    Bounds b;
    if (data->points())
      for (std::uint32_t k = 0; k + 1 < data->points()->size(); k += 2)
        b.add(m, data->points()->Get(k), data->points()->Get(k + 1));
    return b.extent();
  }
  if (n.kind_type() == S::NodeKind::Group) {
    Bounds b;
    bool ok = true;
    for (const std::uint32_t k : children_[node])
      if (has_room(*pkg_.composition()->nodes()->Get(k))) ok = contribute(node, k, m * transform(k, true, d), b, d) && ok;
    if (!ok || refused_) return std::nullopt;
    return b.extent();
  }
  at_node(d, pkg_, node,
          "a layout item is a Text, an Equation, a Path with path data, a Group of those, or a flex or grid "
          "container, and this kind is not laid out yet: place it by its transform outside the container");
  return std::nullopt;
}

// A sized box: the box of a typeset extent under the linear part `m`, with no baseline.
Extent Items::sized(const Affine& m, double width, double height, double depth) {
  Bounds b;
  for (const double x : {0.0, width})
    for (const double y : {-depth, height}) b.add(m, x, y);
  return b.extent();
}

std::optional<Extent> Items::measure_set(std::uint32_t node, double width, double height, double depth,
                                         ir::Diagnostics& d) {
  refused_ = false;
  const Affine m = transform(node, false, d);
  if (refused_) return std::nullopt;
  Extent e = sized(m, width, height, depth);
  e.text = pkg_.composition()->nodes()->Get(node)->kind_type() == S::NodeKind::Text;
  return e;
}

std::optional<double> Items::container_scale(std::uint32_t node, ir::Diagnostics& d) {
  refused_ = false;
  const Affine m = transform(node, false, d);
  if (refused_) return std::nullopt;
  if (const std::optional<double> s = uniform_scale3(m)) return s;
  at_node(d, pkg_, node,
          "a container nested in another is laid out under a positive uniform scale only (the same in x, y and z), "
          "and this one's constant base Rotation, Angle, Skew or Scale turns, slants, stretches, mirrors or collapses "
          "it (a named limit): "
          "turn or stretch its items instead, give a row the other direction, or place the container outside the "
          "layout, where a root container is placed by its own transform");
  return std::nullopt;
}

}  // namespace palladion::daemon::jobs::layout
