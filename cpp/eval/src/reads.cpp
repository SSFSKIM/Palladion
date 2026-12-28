#include "palladion/eval/reads.h"
#include "palladion/eval/copies.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <queue>
#include <set>
#include <unordered_map>
#include <unordered_set>

#include "palladion/eval/properties.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/shaders.h"
#include "palladion/ir/named.h"
#include "palladion/eval/wide_selection.h"
#include "node_marks.h"
#include "scene_impl.h"

namespace palladion::eval {

namespace {

namespace S = palladion::schema;

constexpr std::uint32_t kProps = std::uint32_t(kPropertyCount);
constexpr std::uint32_t kStepsPerNode = kProps + 5;  // properties, transform, paint, geometry, gradient, content

bool is_glyph(const S::Node& n) { return n.kind_type() == S::NodeKind::Glyph; }
/// What the eye is made of besides the camera's place and the view group's: all that says where a layer is seen, and not
/// how sharp (package.fbs ReadChannel.Seen).
constexpr S::PropertyId kEyeProps[] = {S::PropertyId::VerticalFov, S::PropertyId::LensShift};
constexpr S::PropertyId kStandProps[] = {S::PropertyId::WorldChoice, S::PropertyId::Distance};
/// Calls `of` with each property that says how layer `l` stands.
template <class F>
void each_stand_prop(const S::Composition& comp, std::uint32_t l, F&& of) {
  for (S::PropertyId p : kStandProps) of(p);
  for (const S::WorldLayer* e : *comp.nodes()->Get(l)->world())
    if (e->plane() != S::LayerPlane::Upright) return of(S::PropertyId::PlaneTurn);
}
/// A redraw slot or a switch (package.fbs PathChoice, PathSwitch): its Choice selects its points.
bool is_slot(const S::Node& n) {
  const S::Path2D* path = n.kind_as_Path2D();
  return path && (path->source_type() == S::PathSource::PathChoice || path->source_type() == S::PathSource::PathSwitch);
}
/// Calls `of` with an eye's camera where it has one, and with its group where it has one: what places it, each with its
/// ancestors.
template <class F>
void each_eye(const S::Composition& comp, const Viewer& eye, F&& of) {
  if (eye.camera < comp.nodes()->size()) of(eye.camera);
  if (eye.group < comp.nodes()->size()) of(eye.group);
}
bool is_box(S::ReadChannel c) { return c == S::ReadChannel::AnchorBox || c == S::ReadChannel::PointsBox; }

void append(std::vector<std::uint32_t>& out, const S::ExprRef* ref) {
  if (ref && ref->outputs()) out.insert(out.end(), ref->outputs()->begin(), ref->outputs()->end());
}
void append(std::vector<std::uint32_t>& out, S::Value type, const void* v) {
  if (type == S::Value::ExprRef) append(out, static_cast<const S::ExprRef*>(v));
}
void append_node(std::vector<std::uint32_t>& out, std::uint32_t n) {
  if (n != kNone) out.push_back(n);
}

/// The expressions of a package, by what evaluation computes from them.
bool uses_rows(const S::Node& n) { return n.kind_as_Copies() || n.kind_as_Lines() || (n.kind_as_Density() && n.kind_as_Density()->cloud()); }
struct Roots {
  /// (node, property) -> the expressions of its base value and of every clip on it.
  std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> property;
  /// Whether (node, property) has a track with clips.
  std::unordered_map<std::uint64_t, bool> tracked;
  /// node -> the expressions of its geometry.
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> geometry;
  /// A Copies, a Lines or a Cloud -> the tables its rows are worked out from.
  std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> tables;

  static std::uint64_t key(std::uint32_t node, S::PropertyId p) { return std::uint64_t(node) * kProps + std::uint32_t(p); }

  explicit Roots(const S::Composition& comp) {
    const auto* nodes = comp.nodes();
    std::optional<Graph> graph;  // of one that uses rows
    for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
      const S::Node& n = *nodes->Get(i);
      if (const auto* props = n.properties())
        for (const S::Property* p : *props)  // a constant value has no expression: no entry, as none would hold
          if (std::uint32_t(p->id()) < kProps && p->value_type() == S::Value::ExprRef)
            append(property[key(i, p->id())], p->value_type(), p->value());
      std::vector<std::uint32_t> g;
      each_point_root(n, [&](std::uint32_t o) { append_node(g, o); });
      if (const S::Surface* s = n.kind_as_Surface()) {
        if (const S::ParametricSurface* ps = s->source_as_ParametricSurface()) {
          append_node(g, ps->x());
          append_node(g, ps->y());
          append_node(g, ps->z());
          if (const S::ColorBy* c = s->color_by(); c && c->value() == S::SurfaceValue::Formula) append_node(g, c->formula());
        } else if (const S::SkinnedMesh* k = s->source_as_SkinnedMesh()) {
          if (const S::Rig* rig = k->rig() < nodes->size() ? nodes->Get(k->rig())->kind_as_Rig() : nullptr) append(g, rig->values());
        }
      } else if (const S::Rig* rig = n.kind_as_Rig()) {
        append(g, rig->values());
      } else if (const S::Form* f = n.kind_as_Form()) {
        append(g, f->values());
      } else if (const auto* w = n.kind_as_WideLight()) {
        append(g, w->values());
      } else if (const S::RestMesh* net = n.kind_as_RestMesh(); net && net->terms()) {
        for (const S::LinearTerm* t : *net->terms()) append(g, t->values());
      }
      if (uses_rows(n)) {
        if (!graph) graph = from_schema(comp.expr());
        RowSources from = row_sources(comp, *graph, i);
        g = std::move(from.outputs), tables[i] = std::move(from.tables);
      }
      if (!g.empty()) geometry[i] = std::move(g);
    }
    if (const auto* tracks = comp.tracks())
      for (const S::Track* tr : *tracks) {
        if (!nodes || tr->node() >= nodes->size() || std::uint32_t(tr->property()) >= kProps) continue;
        auto& out = property[key(tr->node(), tr->property())];
        if (tr->clips() && tr->clips()->size()) tracked[key(tr->node(), tr->property())] = true;
        for (std::uint32_t c = 0; tr->clips() && c < tr->clips()->size(); ++c) {
          const S::Clip& clip = *tr->clips()->Get(c);
          if (const S::Tween* tw = clip.content_as_Tween()) {
            append(out, tw->from_type(), tw->from());
            append(out, tw->to_type(), tw->to());
            append_node(out, tw->rate());
          } else if (const S::ExprClip* ec = clip.content_as_ExprClip()) {
            append(out, ec->value());
          } else if (const S::Spring* sp = clip.content_as_Spring()) {
            append(out, sp->target_type(), sp->target());
          } else if (const S::ProgressClip* pc = clip.content_as_ProgressClip()) {
            append(out, pc->value());
          } else if (const S::WarpClip* wc = clip.content_as_WarpClip()) {
            append(out, wc->map());
          }
        }
      }
  }

  const std::vector<std::uint32_t>& of(std::uint32_t node, S::PropertyId p) const {
    static const std::vector<std::uint32_t> none;
    auto it = property.find(key(node, p));
    return it == property.end() ? none : it->second;
  }
  const std::vector<std::uint32_t>& of_geometry(std::uint32_t node) const {
    static const std::vector<std::uint32_t> none;
    auto it = geometry.find(node);
    return it == geometry.end() ? none : it->second;
  }
};

}  // namespace

struct ValueRoots::Impl {
  explicit Impl(const S::Composition& comp) : roots(comp) {}
  Roots roots;
};
ValueRoots::ValueRoots(const S::Composition& comp) : impl_(std::make_unique<Impl>(comp)) {}
ValueRoots::~ValueRoots() = default;
std::span<const std::uint32_t> ValueRoots::property(std::uint32_t node, S::PropertyId property) const {
  return impl_->roots.of(node, property);
}
std::span<const std::uint32_t> ValueRoots::geometry(std::uint32_t node) const {
  return impl_->roots.of_geometry(node);
}

std::vector<std::vector<std::uint32_t>> content_of(const S::Composition& comp) {
  const std::size_t count = comp.nodes() ? comp.nodes()->size() : 0;
  std::vector<std::vector<std::uint32_t>> out(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::int32_t p = comp.nodes()->Get(i)->parent();
    if (p >= 0 && std::uint32_t(p) < i && takes_room(comp.nodes()->Get(i)->part())) out[std::size_t(p)].push_back(i);
  }
  return out;
}

namespace {

void subtree(std::uint32_t node, std::span<const std::vector<std::uint32_t>> children,
             std::vector<std::uint32_t>& out) {
  std::vector<std::uint32_t> stack{node};
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    out.push_back(x);
    for (std::uint32_t c : children[x]) stack.push_back(c);
  }
}

std::string node_name(const S::Composition& comp, std::uint32_t i) {
  return ir::named(*comp.nodes()->Get(i), i);
}

/// Of two frames on one parent chain (kWorldFrame above all, kOwnPoints below all), the higher.
std::uint32_t higher(const S::Composition& comp, std::uint32_t a, std::uint32_t b) {
  if (a == kOwnPoints) return b;
  if (b == kOwnPoints) return a;
  if (a == kWorldFrame || b == kWorldFrame) return kWorldFrame;
  for (std::int32_t m = std::int32_t(a); m >= 0; m = comp.nodes()->Get(std::uint32_t(m))->parent())
    if (std::uint32_t(m) == b) return b;  // b is a or above it
  return a;
}

}  // namespace

const S::OutlineBake* outline_bake(const S::ScenePackage& pkg, std::uint32_t node, std::uint32_t alternate) {
  const auto* rows = pkg.baked() ? pkg.baked()->outlines() : nullptr;
  if (!rows) return nullptr;
  const auto it = std::lower_bound(rows->begin(), rows->end(), std::pair(node, alternate),
                                   [](const S::OutlineBake* a, const auto& key) { return std::pair(a->node(), a->alternate()) < key; });
  return it != rows->end() && it->node() == node && it->alternate() == alternate ? *it : nullptr;
}

const S::PathAlternate* alternate_of(const S::Node& n, std::int32_t drawing) {
  const auto* alternates = alternates_of(n);
  if (is_glyph(n)) drawing -= 1 + std::int32_t(n.kind_as_Glyph()->alternates() ? n.kind_as_Glyph()->alternates()->size() : 0);
  return alternates && drawing >= 0 && std::uint32_t(drawing) < alternates->size() ? alternates->Get(std::uint32_t(drawing))
                                                                                   : nullptr;
}

std::uint32_t embedding_of(const S::Composition& comp, std::uint32_t node) {
  // Its card: the nearest node from it up that sets an embedding (scene.cpp Preparer::node).
  std::uint32_t m = node;
  while (comp.nodes()->Get(m)->embedding() == S::Embedding::Inherit && comp.nodes()->Get(m)->parent() >= 0)
    m = std::uint32_t(comp.nodes()->Get(m)->parent());
  if (comp.nodes()->Get(m)->embedding() == S::Embedding::PlanarInWorld) return m;
  // Under the view group (Screen content only, check_view_group): the group's coordinates.
  if (const std::uint32_t g = comp.view_group(); g != kWorldFrame)
    for (std::int32_t a = comp.nodes()->Get(node)->parent(); a >= 0; a = comp.nodes()->Get(std::uint32_t(a))->parent())
      if (std::uint32_t(a) == g) return g;
  return kWorldFrame;
}

std::vector<std::uint32_t> warp_frames(const S::Composition& comp) {
  const std::uint32_t count = comp.nodes() ? comp.nodes()->size() : 0;
  std::vector<std::uint32_t> out(count, kOwnPoints);
  if (const auto* tracks = comp.tracks())
    for (const S::Track* tr : *tracks) {
      const std::uint32_t i = tr->node();
      if (tr->property() != S::PropertyId::Geometry || i >= count || !tr->clips() || !tr->clips()->size()) continue;
      out[i] = embedding_of(comp, i);
    }
  return out;
}

std::uint32_t drawings_of(const S::Node& n) {
  if (const auto* g = n.kind_as_Glyph())
    return 1 + (g->alternates() ? g->alternates()->size() : 0) + (g->outlines() ? g->outlines()->size() : 0);
  if (const auto* alternates = alternates_of(n)) return alternates->size();
  const auto* path = n.kind_as_Path2D();
  const auto* slot = path ? path->source_as_PathChoice() : nullptr;
  return slot && slot->alternates() ? slot->alternates()->size() : 0;
}

std::int32_t drawing_of(const S::Node& n, double choice) {
  const std::uint32_t count = drawings_of(n);
  const auto k = is_glyph(n) ? glyph_choice(choice, count) : slot_choice(choice, count);
  return k ? std::int32_t(*k) : kNothing;
}

bool draws_curve(const S::Node& n) {
  const auto curve = [](const auto& source) { return source.source_type() == S::PathSource::ParametricCurve; };
  if (const auto* alternates = alternates_of(n))
    return std::any_of(alternates->begin(), alternates->end(), [&](const S::PathAlternate* a) { return curve(*a); });
  return n.kind_as_Path2D() && curve(*n.kind_as_Path2D());
}

Viewer eye_of(const S::Composition& comp) {
  return {std::uint32_t(scene_camera(comp)), comp.view_group(), comp.frame_size() ? comp.frame_size()->y() : 0};
}
Viewer laid_for(const S::Composition& comp) {
  const S::Eye* e = comp.laid_for();
  return e ? Viewer{e->camera(), e->group(), e->height()} : eye_of(comp);
}
Viewer asked_of(const S::Composition& comp, std::uint32_t through) {
  Viewer out = laid_for(comp);
  const S::Footage* f = through < comp.nodes()->size() ? comp.nodes()->Get(through)->kind_as_Footage() : nullptr;
  const S::View* v = f ? f->view() : nullptr;
  if (!v) return out;
  const bool own = v->camera() != kNone && v->camera() != out.camera;
  // A Space has no camera's group: its views see it where it stands, or by their own frame.
  const std::uint32_t group = out.group;
  if (const S::Things* sees = v->sees(); sees && sees->only() && sees->only()->size())
    for (std::int32_t m = std::int32_t(sees->only()->Get(0)); m >= 0 && std::uint32_t(m) < comp.nodes()->size(); m = comp.nodes()->Get(std::uint32_t(m))->parent())
      if (const S::Group* g = comp.nodes()->Get(std::uint32_t(m))->kind_as_Group(); g && g->space()) out.group = kNone;
  // In the scene of a view whose frame this one shares, that frame's own numbers are the view group's (view_scene.h).
  if (v->frame() != kNone) out.group = comp.laid_for() && v->frame() == group ? comp.view_group() : v->frame();
  else if (own) out.group = kNone;
  if (own) out.camera = v->camera();
  if (v->size()) out.height = v->size()->y();
  return out;
}

std::vector<std::uint32_t> point_frames(const S::Composition& comp) {
  std::vector<std::uint32_t> out = warp_frames(comp);
  for (std::uint32_t i = 0; i < out.size(); ++i)
    if (draws_curve(*comp.nodes()->Get(i))) out[i] = kWorldFrame;
  return out;
}

bool places(S::PropertyId p) {
  return std::find(std::begin(kTransformProps), std::end(kTransformProps), p) != std::end(kTransformProps);
}

void read_targets(const S::Composition& comp, const S::Read& read, std::span<const std::vector<std::uint32_t>> children,
                  std::span<const std::uint32_t> frames, std::vector<ReadTarget>& out) {
  // What a layer states of itself, and not where its parents place it.
  const auto layer = [&](std::uint32_t n) {
    for (const std::uint32_t l : layers_under(comp, n)) out.push_back({l, l});
  };
  if (read.channel() == S::ReadChannel::PlaceIn) {
    for (const std::uint32_t n : {read.node(), read.frame()}) out.push_back({n, layout_space(comp, n)}), layer(n);
    return;
  }
  if (read.channel() == S::ReadChannel::Seen) {
    layer(read.node());
    each_eye(comp, asked_of(comp, read.frame()), [&](std::uint32_t m) { out.push_back({m, kWorldFrame}); });
    return;
  }
  if (read.channel() == S::ReadChannel::RigNumber) return out.push_back({read.node(), read.node()});  // its inputs, wherever it stands
  if (!is_box(read.channel())) {
    if (read.node() != read.frame()) out.push_back({read.node(), read.frame()});
    return;
  }
  std::vector<std::uint32_t> sub;
  if (read.drawing() != kAnyDrawing)
    sub = {read.node()};
  else
    subtree(read.node(), children, sub);
  for (std::uint32_t x : sub) out.push_back({x, higher(comp, read.frame(), frames[x])});
}

std::vector<std::uint32_t> nodes_read(const S::Composition& comp, std::uint32_t node, S::ReadChannel channel, std::uint32_t frame) {
  std::vector<std::uint32_t> out{node};
  const auto layer = [&](std::uint32_t n) {
    const std::vector<std::uint32_t> all = layers_under(comp, n);
    out.insert(out.end(), all.begin(), all.end());
    return !all.empty();
  };
  bool eye = channel == S::ReadChannel::Seen;
  if (eye) layer(node);
  if (channel == S::ReadChannel::PlaceIn) {
    out.push_back(frame);
    const bool lamp = layer(node), part = layer(frame);
    eye = lamp || part;
  }
  if (eye) each_eye(comp, asked_of(comp, channel == S::ReadChannel::Seen ? frame : kWorldFrame), [&](std::uint32_t m) { out.push_back(m); });
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

std::vector<std::uint32_t> layers_under(const S::Composition& comp, std::uint32_t node) {
  std::vector<std::uint32_t> out;
  const auto add = [&](auto&& self, std::int32_t l) -> void {
    if (l < 0 || std::ranges::find(out, std::uint32_t(l)) != out.end()) return;
    out.push_back(std::uint32_t(l));
    for (const S::WorldLayer* e : *comp.nodes()->Get(std::uint32_t(l))->world())
      if (e->on_as() == S::OnLayer::Lies && e->on() < comp.nodes()->size() && has_layers(*comp.nodes()->Get(e->on()))) self(self, std::int32_t(e->on()));
  };
  add(add, layer_holding(comp, node));
  return out;
}

std::size_t step_index(std::uint32_t node, EvalStep::Kind kind, S::PropertyId property) {
  const std::size_t base = std::size_t(node) * kStepsPerNode;
  switch (kind) {
    case EvalStep::Kind::Property: return base + std::size_t(property);
    case EvalStep::Kind::Transform: return base + kProps;
    case EvalStep::Kind::Paint: return base + kProps + 1;
    case EvalStep::Kind::Gradient: return base + kProps + 3;
    case EvalStep::Kind::Content: return base + kProps + 4;
    default: return base + kProps + 2;
  }
}

std::optional<std::string> read_entry_invalid(const S::Composition& comp, const ReadAt& read, std::uint32_t component) {
  const auto [node, channel, property, frame, drawing] = read;
  const std::uint32_t nodes = comp.nodes() ? comp.nodes()->size() : 0;
  if (node >= nodes) return "node " + std::to_string(node) + " does not exist";
  if (channel > S::ReadChannel::MAX) return "an unknown channel";
  if (property > S::PropertyId::MAX) return "an unknown property";
  if (channel != S::ReadChannel::Property && property != S::PropertyId::Translation)
    return "only a Property read names a property (Translation otherwise)";
  const std::uint32_t n = read_components(channel, property);
  if (component >= n) return "component " + std::to_string(component) + " of " + std::to_string(n);
  if (drawing != kAnyDrawing) {
    if (!is_box(channel)) return "only a box read names a drawing";
    if (drawing_of(*comp.nodes()->Get(node), drawing) == kNothing)
      return node_name(comp, node) + " has no drawing that its choice picks with " + std::to_string(drawing);
  }
  if (frame == kWorldFrame)
    return channel == S::ReadChannel::PlaceIn ? std::optional<std::string>("a PlaceIn read names no part (frame) to answer for") : std::nullopt;
  if (channel == S::ReadChannel::Seen) {
    const S::Footage* through = frame < nodes ? comp.nodes()->Get(frame)->kind_as_Footage() : nullptr;
    return through && through->view() ? std::nullopt : std::optional("a Seen read goes through node " + std::to_string(frame) + ", which is no view");
  }
  if (channel == S::ReadChannel::RigNumber) return "a RigNumber read names a frame; it answers in the figure's own space";
  if (channel == S::ReadChannel::PlaceIn)
    return frame < nodes ? std::nullopt : std::optional("a PlaceIn read's part, node " + std::to_string(frame) + ", does not exist");
  const std::string at =
      frame < nodes ? node_name(comp, frame) : "node " + std::to_string(frame) + ", which does not exist";
  if (channel == S::ReadChannel::Property)
    return "a Property read of " + node_name(comp, node) + " names a frame (" + at +
           "); only a World or box read answers in a frame";
  // Parents precede children (checked before a read is): the walk ends.
  for (std::int32_t m = std::int32_t(node); m >= 0; m = comp.nodes()->Get(std::uint32_t(m))->parent())
    if (std::uint32_t(m) == frame) return std::nullopt;
  return "its frame (" + at + ") is not " + node_name(comp, node) + " or an ancestor of it";
}

std::vector<std::size_t> drawing_place(const S::Composition& comp, std::uint32_t node, std::uint32_t frame) {
  using K = EvalStep::Kind;
  if (node == frame) return {};
  const S::Node& n = *comp.nodes()->Get(node);
  if (frame == kWorldFrame && !is_glyph(n)) return {step_index(node, K::Transform)};
  // A Glyph's: its own transform properties, on its parent's place.
  std::vector<std::size_t> out;
  if (n.parent() >= 0)
    out = read_dependencies(comp, {std::uint32_t(n.parent()), S::ReadChannel::World, S::PropertyId::Translation, frame}, {}, {});
  for (S::PropertyId p : kTransformProps) out.push_back(step_index(node, K::Property, p));
  return out;
}

std::vector<std::size_t> read_dependencies(const S::Composition& comp, const ReadAt& read,
                                           std::span<const std::vector<std::uint32_t>> children,
                                           std::span<const char> unplaced) {
  const auto [node, channel, property, frame, drawing] = read;
  using K = EvalStep::Kind;
  if (channel == S::ReadChannel::RigNumber) return {};  // what its inputs read: read_graph has that
  if (drawing != kAnyDrawing) {
    std::vector<std::size_t> out = drawing_place(comp, node, frame);
    out.push_back(step_index(node, K::Property, S::PropertyId::Geometry));
    const S::PathAlternate* a = alternate_of(*comp.nodes()->Get(node), drawing_of(*comp.nodes()->Get(node), drawing));
    if (a && a->source_as_ParametricCurve()) out.push_back(step_index(node, K::Transform));  // its sampling
    return out;
  }
  std::vector<std::size_t> out;
  auto parent_of = [&](std::uint32_t m) { return comp.nodes()->Get(m)->parent(); };
  // What a node's local transform is made of (scene.cpp local_of): its transform
  // properties, and a Glyph's Choice, whose item's placement is in it.
  auto local_props = [&](std::uint32_t m) {
    for (S::PropertyId p : kTransformProps) out.push_back(step_index(m, K::Property, p));
    if (is_glyph(*comp.nodes()->Get(m))) out.push_back(step_index(m, K::Property, S::PropertyId::Choice));
  };
  // What R(m) of a read in a frame is made of: the local transforms of each node from
  // `m` up to below `frame` (scene.cpp relative), and no transform step.
  auto in_frame = [&](std::uint32_t m0) {
    for (std::int32_t m = std::int32_t(m0); std::uint32_t(m) != frame; m = parent_of(std::uint32_t(m)))
      local_props(std::uint32_t(m));
  };
  auto of_layer = [&](std::uint32_t m) {
    for (const std::uint32_t l : layers_under(comp, m)) each_stand_prop(comp, l, [&](S::PropertyId p) { out.push_back(step_index(l, K::Property, p)); });
  };
  switch (channel) {
    case S::ReadChannel::Property:
      out = {step_index(node, K::Property, property)};
      break;
    case S::ReadChannel::World:
      if (frame == kWorldFrame)
        out = {step_index(node, K::Transform)};
      else
        in_frame(node);
      break;
    case S::ReadChannel::Seen:
      each_eye(comp, asked_of(comp, frame), [&](std::uint32_t m) { out.push_back(step_index(m, K::Transform)); });
      if (const std::uint32_t camera = asked_of(comp, frame).camera; camera < comp.nodes()->size())
        for (S::PropertyId p : kEyeProps) out.push_back(step_index(camera, K::Property, p));
      of_layer(node);
      break;
    case S::ReadChannel::PlaceIn:
      for (const std::uint32_t n : {node, frame}) {
        const std::uint32_t space = layout_space(comp, n);
        for (std::int32_t m = std::int32_t(n); m >= 0 && std::uint32_t(m) != space; m = parent_of(std::uint32_t(m))) local_props(std::uint32_t(m));
        of_layer(n);
      }
      break;
    default: {
      std::vector<std::uint32_t> sub;
      subtree(node, children, sub);
      for (std::uint32_t m : sub) out.push_back(step_index(m, K::Geometry));  // each after its transform, but unplaced
      if (frame == kWorldFrame) {
        for (std::uint32_t m : sub)
          if (!unplaced.empty() && unplaced[m]) out.push_back(step_index(m, K::Transform));
      } else {
        for (std::uint32_t m : sub)  // R(m): the locals below the frame, the frame's own not
          if (m != frame) local_props(m);
        if (node != frame) in_frame(std::uint32_t(parent_of(node)));
      }
    }
  }
  return out;
}

std::uint32_t read_components(S::ReadChannel channel, S::PropertyId property) {
  switch (channel) {
    case S::ReadChannel::Property: {
      const PropertyInfo* info = property_info(property);
      return info ? info->components : 0;
    }
    case S::ReadChannel::World: return 16;
    case S::ReadChannel::AnchorBox:
    case S::ReadChannel::PointsBox: return 6;
    case S::ReadChannel::Seen: return 10;
    case S::ReadChannel::PlaceIn: return 3;
    case S::ReadChannel::RigNumber: return kMostRigNumbers;
    default: return 0;
  }
}

std::vector<char> reading_nodes(const Graph& graph) {
  std::vector<char> out(graph.nodes.size(), 0);
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = graph.nodes[i].op == ExprOp::Read;
    for (std::uint32_t o : graph.nodes[i].operands()) out[i] |= o < i ? out[o] : char(1);  // not in order: walked
  }
  return out;
}

std::vector<std::uint32_t> reads_of(const Graph& graph, std::span<const std::uint32_t> roots, std::span<const char> reading) {
  std::vector<std::uint32_t> out, stack(roots.begin(), roots.end());
  NodeMarks seen(graph.nodes.size());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (x >= graph.nodes.size() || (!reading.empty() && !reading[x]) || !seen.mark(x)) continue;
    const ExprNode& n = graph.nodes[x];
    if (n.op == ExprOp::Read) out.push_back(n.index);
    for (std::uint32_t o : n.operands()) stack.push_back(o);
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

bool progress_clip_varies(const S::ScenePackage& package, const Graph& graph, std::span<const NodeFacts> facts,
                          std::span<const std::uint32_t> outputs, std::uint32_t components) {
  // By the leaves that bring time in (expr_graph.cpp: Time; reads.cpp: a Read's
  // taint), not by the transitive facts, which a captured read taints too.
  const auto* reads = package.composition() ? package.composition()->reads() : nullptr;
  std::vector<std::uint32_t> stack(outputs.begin(), outputs.end());
  NodeMarks seen(graph.nodes.size());
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (x >= graph.nodes.size() || !seen.mark(x)) continue;
    const ExprNode& n = graph.nodes[x];
    if (n.op == ExprOp::Time) return true;
    if (n.op == ExprOp::Read) {  // a capture is fixed over the clip; a live read as what it reads
      const bool captured = reads && n.index < reads->size() && reads->Get(n.index)->captured();
      if (!captured && x < facts.size() && facts[x].has_time) return true;
      continue;
    }
    if (n.op == ExprOp::Param && (n.index == 0 || n.index == components + 1)) return true;
    for (std::uint32_t o : n.operands()) stack.push_back(o);
  }
  return false;
}

namespace {

/// What read `e` is computed from (the header's binding times), one source at a time:
/// `value(node, property)` for a property whose base value and clips it carries, `geometry(node)`
/// for a node whose geometry's own expressions it
/// carries, and `placed(node)` for each node of a world transform it carries, where the layout
/// may move it. In a frame, a world transform is the nodes' below the frame; a box adds a curve's
/// sampling stretch above it and a warp's captured transform. facts_through_reads and read_sources
/// both walk it, so a diagnostic names what the binding times found.
template <class Value, class Geometry, class Placed>
void each_source(const S::Composition& comp, const ReadAt& e, std::span<const std::vector<std::uint32_t>> children,
                 std::span<const std::uint32_t> warped, Value&& value, Geometry&& geometry, Placed&& placed) {
  const auto* nodes = comp.nodes();
  const bool shown = e.drawing == kAnyDrawing;  // else one drawing of the node alone, whatever its Choice holds
  // The world transform's, or in a frame the nodes' below it (the frame excluded).
  const auto of_world = [&](std::uint32_t node, std::uint32_t frame) {
    for (std::int32_t m = std::int32_t(node); m >= 0 && std::uint32_t(m) != frame;
         m = nodes->Get(std::uint32_t(m))->parent()) {
      for (S::PropertyId p : kTransformProps) value(std::uint32_t(m), p);
      if (is_glyph(*nodes->Get(std::uint32_t(m))) && (shown || std::uint32_t(m) != e.node))
        value(std::uint32_t(m), S::PropertyId::Choice);
      placed(std::uint32_t(m));
    }
  };
  const auto of_layer = [&](std::uint32_t node) {
    for (const std::uint32_t l : layers_under(comp, node)) each_stand_prop(comp, l, [&](S::PropertyId p) { value(l, p); });
  };
  switch (e.channel) {
    case S::ReadChannel::Property:
      value(e.node, e.property);
      return;
    case S::ReadChannel::World:
      of_world(e.node, e.frame);
      return;
    case S::ReadChannel::Seen:
      each_eye(comp, asked_of(comp, e.frame), [&](std::uint32_t m) { of_world(m, kWorldFrame); });
      if (const std::uint32_t camera = asked_of(comp, e.frame).camera; camera < comp.nodes()->size())
        for (S::PropertyId p : kEyeProps) value(camera, p);
      of_layer(e.node);
      return;
    case S::ReadChannel::PlaceIn:
      for (const std::uint32_t n : {e.node, e.frame}) of_world(n, layout_space(comp, n)), of_layer(n);
      return;
    case S::ReadChannel::RigNumber:
      geometry(e.node);
      return;
    default: {
      std::vector<std::uint32_t> sub{e.node};
      if (shown) sub.clear(), subtree(e.node, children, sub);
      bool curve = false;
      for (std::uint32_t m : sub) {
        for (S::PropertyId p : kGeometryProps)
          if (shown || p == S::PropertyId::Geometry) value(m, p);  // one drawing is read untrimmed
        // A Glyph's outline is its chosen item's, in any frame (of_world takes its Choice
        // only with its placement, which a read in its own frame leaves out).
        if (shown && (is_glyph(*nodes->Get(m)) || is_slot(*nodes->Get(m)))) value(m, S::PropertyId::Choice);
        geometry(m);
        of_world(m, e.frame);
        curve = curve || draws_curve(*nodes->Get(m));
        // A warp's points went through the transform into its embedding it captured
        // (a curve's too: that placement is not its sampling's linear part).
        if (warped[m] != kOwnPoints) of_world(m, warped[m]);
      }
      // A curve's points in a frame follow the linear part above it too (a Glyph's is
      // its chosen item's, glyph_nodes.h).
      if (curve && e.frame != kWorldFrame)
        for (std::int32_t m = std::int32_t(e.frame); m >= 0; m = nodes->Get(std::uint32_t(m))->parent()) {
          for (S::PropertyId p : kLinearProps) value(std::uint32_t(m), p);
          if (is_glyph(*nodes->Get(std::uint32_t(m)))) value(std::uint32_t(m), S::PropertyId::Choice);
        }
    }
  }
}

}  // namespace

std::vector<ReadSource> read_sources(const S::Composition& comp, const ReadAt& read) {
  std::vector<ReadSource> out;
  if (!comp.nodes() || read.node >= comp.nodes()->size()) return out;
  const auto children = content_of(comp);
  const std::vector<std::uint32_t> warped = warp_frames(comp);
  each_source(
      comp, read, children, warped, [&](std::uint32_t node, S::PropertyId p) { out.push_back({node, p}); },
      [&](std::uint32_t node) { out.push_back({node, std::nullopt}); }, [](std::uint32_t) {});
  return out;
}

std::optional<std::vector<NodeFacts>> facts_through_reads(const S::ScenePackage& pkg, const Graph& graph,
                                                          std::span<const NodeFacts> base, ir::Diagnostics& d) {
  std::vector<NodeFacts> facts(base.begin(), base.end());
  const S::Composition* comp = pkg.composition();
  const auto* reads = comp ? comp->reads() : nullptr;
  const std::uint32_t count = reads ? reads->size() : 0;
  const std::uint32_t nodes = comp && comp->nodes() ? comp->nodes()->size() : 0;
  auto invalid = [&](const std::string& what) -> std::optional<std::vector<NodeFacts>> {
    d.add(ir::code("PACKAGE_INVALID"), what);
    return std::nullopt;
  };
  // Parents precede children (a built package is read without the wire's structure
  // check): the walks below follow them.
  for (std::uint32_t i = 0; i < nodes; ++i) {
    const std::int32_t p = comp->nodes()->Get(i)->parent();
    if (p < -1 || p >= std::int32_t(i))
      return invalid("node " + std::to_string(i) + "'s parent " + std::to_string(p) + " does not precede it");
  }
  for (std::uint32_t r = 0; r < count; ++r) {
    const S::Read& e = *reads->Get(r);
    if (auto why = read_entry_invalid(*comp, ReadAt::of(e), e.component()))
      return invalid("Composition.reads[" + std::to_string(r) + "]: " + *why);
  }
  for (std::uint32_t i = 0; i < graph.nodes.size(); ++i)
    if (graph.nodes[i].op == ExprOp::Read && graph.nodes[i].index >= count)
      return invalid("expression node " + std::to_string(i) + " reads Composition.reads[" +
                     std::to_string(graph.nodes[i].index) + "], which does not exist");
  // The values of tables: a sampled column's vary with time, and whether a row is there where the table has samples.
  const auto* columns = comp ? comp->column_reads() : nullptr;
  std::vector<char> of_time(columns ? columns->size() : 0, 0);
  std::vector<std::pair<std::uint32_t, const S::ExprRef*>> worked_out;  // those that are a formula's
  for (std::uint32_t k = 0; k < of_time.size(); ++k) {
    const S::ColumnRead& x = *columns->Get(k);
    const S::Table* t = x.table() < nodes ? comp->nodes()->Get(x.table())->kind_as_Table() : nullptr;
    if (!t) continue;
    of_time[k] = t->samples() && t->samples()->size() > 0;
    if (const S::ExprRef* f = t->columns() && x.column() < t->columns()->size() ? t->columns()->Get(x.column())->formula() : nullptr;
        f && f->outputs())
      worked_out.push_back({k, f});
  }
  if (count == 0 && of_time.empty()) return facts;

  const Roots roots(*comp);
  const auto children = content_of(*comp);
  const std::vector<std::uint32_t> warped = warp_frames(*comp);
  std::vector<char> timed(count, 0);  // per read: its value varies with time
  auto of_roots = [&](const std::vector<std::uint32_t>& rs, char& t) {
    for (std::uint32_t o : rs)
      if (o < facts.size() && facts[o].has_time) t = 1;
  };
  auto of_own = [&](std::uint32_t node, S::PropertyId p, char& t) {
    if (roots.tracked.count(Roots::key(node, p))) t = 1;
    of_roots(roots.of(node, p), t);
  };
  // The nodes a travel places (Baked.layout_travel), and those that state avoid and that a
  // re-choice pose (one with no sets) names, which the layout stage gives a box at each pose
  // whose choice changes and a travel over its span: their layout origin moves with time.
  std::vector<char> travels(nodes, 0);
  if (const auto* rows = pkg.baked() ? pkg.baked()->layout_travel() : nullptr)
    for (const S::LayoutTravel* row : *rows)
      if (row->node() < nodes) travels[row->node()] = 1;
  if (const auto* poses = comp->layout_poses())
    for (const S::LayoutPose* pose : *poses)
      if (pose->node() < nodes && (!pose->sets() || pose->sets()->size() == 0) &&
          comp->nodes()->Get(pose->node())->avoid())
        travels[pose->node()] = 1;
  // Where the layout may move a node of a world transform the read carries: a travel or a
  // re-choice places it, or a container's key poses (an item of its flow; a node that states
  // avoid is none: validated out of it and set by no pose, its own poses the re-choices above).
  auto placed = [&](std::uint32_t m, char& t) {
    if (travels[std::size_t(m)]) t = 1;
    const std::int32_t parent = comp->nodes()->Get(m)->parent();
    if (parent >= 0 && !comp->nodes()->Get(m)->avoid()) {
      const auto kind = comp->nodes()->Get(std::uint32_t(parent))->kind_type();
      if (kind == S::NodeKind::FlexContainer || kind == S::NodeKind::GridContainer) t = 1;  // key poses
    }
  };
  for (bool changed = true; changed;) {
    // Facts with each Read leaf carrying its read's binding times; graphs are in
    // topological order, so one pass propagates them.
    for (std::uint32_t i = 0; i < graph.nodes.size(); ++i) {
      const ExprNode& n = graph.nodes[i];
      NodeFacts& f = facts[i];
      f.has_time = base[i].has_time || (n.op == ExprOp::Read && timed[n.index]) ||
                   (n.op == ExprOp::Column && n.index < of_time.size() && of_time[n.index]);
      for (std::uint32_t o : n.operands()) f.has_time |= facts[o].has_time;
    }
    changed = false;
    for (const auto& [k, f] : worked_out)
      for (std::uint32_t o : *f->outputs())
        if (!of_time[k] && o < facts.size() && facts[o].has_time) of_time[k] = 1, changed = true;
    for (std::uint32_t r = 0; r < count; ++r) {
      char t = 0;
      each_source(
          *comp, ReadAt::of(*reads->Get(r)), children, warped,
          [&](std::uint32_t node, S::PropertyId p) { of_own(node, p, t); },
          [&](std::uint32_t node) {
            of_roots(roots.of_geometry(node), t);
            if (const auto from = roots.tables.find(node); from != roots.tables.end())  // where its rows lie among samples
              for (const std::uint32_t table : from->second) of_own(table, S::PropertyId::SampleTime, t);
            // A StepTrail's range moves with time over its clips (trail.h), with no expression of its own.
            if (const S::Path2D* path = comp->nodes()->Get(node)->kind_as_Path2D();
                path && path->source_type() == S::PathSource::StepTrail)
              t = 1;
          },
          [&](std::uint32_t node) { placed(node, t); });
      if (t != timed[r]) {
        timed[r] = t;
        changed = true;
      }
    }
  }
  return facts;
}

/// Of `pairs`, for each step the other's of those it is the first of (or, by the second, the first's), in their order.
static StepLists lists_of(std::size_t steps, std::span<const std::pair<std::uint32_t, std::uint32_t>> pairs, bool by_second) {
  StepLists out;
  out.starts.assign(steps + 1, 0);
  for (const auto& [a, b] : pairs) ++out.starts[(by_second ? b : a) + 1];
  for (std::size_t s = 0; s < steps; ++s) out.starts[s + 1] += out.starts[s];
  std::vector<std::uint32_t> at(out.starts.begin(), out.starts.end() - 1);
  out.steps.resize(pairs.size());
  for (const auto& [a, b] : pairs) out.steps[at[by_second ? b : a]++] = by_second ? a : b;
  return out;
}

/// The refusal of a cycle of reads through `nodes`.
static std::nullopt_t cyclic(const S::Composition& comp, std::vector<std::uint32_t> nodes, ir::Diagnostics& d) {
  std::sort(nodes.begin(), nodes.end());
  std::string names;
  for (std::uint32_t n : nodes) names += (names.empty() ? "" : ", ") + ir::named_with_line(*comp.nodes()->Get(n), n);
  ir::Diagnostic& diag =
      d.add(ir::code("EXPR_READ_CYCLE"), "these nodes read one another's evaluated state in a cycle: " + names);
  const S::Node& first = *comp.nodes()->Get(nodes.front());
  diag.node_id = first.id();
  if (const auto* p = first.provenance()) {
    if (p->file()) diag.file = p->file()->str();
    diag.line = p->line();
  }
  return std::nullopt;
}

std::vector<std::uint32_t> earliest_ready_order(const StepLists& deps, const StepLists& users) {
  // Nearly every step becomes ready in its natural place: one ready at or past a cursor is marked on a bitset the
  // cursor sweeps once, and only one made ready behind the cursor waits in a heap. Each choice is the least of both.
  const std::size_t steps = deps.size();
  std::vector<std::uint32_t> pending(steps), order;
  order.reserve(steps);
  std::vector<std::uint64_t> ahead((steps + 63) / 64, 0);
  std::priority_queue<std::uint32_t, std::vector<std::uint32_t>, std::greater<>> behind;
  const auto mark = [&](std::size_t s) { ahead[s >> 6] |= std::uint64_t(1) << (s & 63); };
  for (std::size_t s = 0; s < steps; ++s)
    if ((pending[s] = std::uint32_t(deps[s].size())) == 0) mark(s);
  std::size_t cursor = 0;  // nothing below it is marked
  for (;;) {
    std::size_t a = steps;  // the least marked, which the cursor moves up to
    for (std::size_t w = cursor >> 6; w < ahead.size(); ++w)
      if (const std::uint64_t bits = w == cursor >> 6 ? ahead[w] & (~std::uint64_t(0) << (cursor & 63)) : ahead[w]) {
        a = (w << 6) + std::size_t(std::countr_zero(bits));
        break;
      }
    cursor = std::min(a, steps);
    std::size_t s;
    if (!behind.empty() && behind.top() < a) {
      s = behind.top();
      behind.pop();
    } else if (a < steps) {
      s = a;
      ahead[s >> 6] &= ~(std::uint64_t(1) << (s & 63));
      cursor = s + 1;
    } else {
      break;
    }
    order.push_back(std::uint32_t(s));
    for (const std::uint32_t u : users[s])
      if (--pending[u] == 0) {
        if (u >= cursor)
          mark(u);
        else
          behind.push(u);
      }
  }
  return order;
}

std::optional<std::vector<std::uint32_t>> rig_inputs(const S::Rig& rig, std::uint32_t component) {
  std::uint32_t at = 0;
  for (std::uint32_t k = 0; rig.readings() && k < rig.readings()->size(); ++k) {
    const S::RigReading& of = *rig.readings()->Get(k);
    if (component >= at && component - at < of.count()) {
      std::vector<std::uint32_t> out;
      for (std::uint32_t w = 0; of.waits() && w < of.waits()->size(); ++w) out.push_back(of.waits()->Get(w));
      return out;
    }
    at += of.count();
  }
  return std::nullopt;
}

std::optional<RigWaits> rig_waits(const S::ScenePackage& pkg, const Graph& graph, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* reads = comp ? comp->reads() : nullptr;
  RigWaits made;
  auto &out = made.all, &own = made.own;
  const auto is_rig = [&](std::uint32_t r) { return reads->Get(r)->channel() == S::ReadChannel::RigNumber; };
  bool any = false;
  for (std::uint32_t r = 0; reads && r < reads->size() && !any; ++r) any = is_rig(r);
  if (!any) return made;
  out.resize(reads->size()), own.resize(reads->size());
  std::map<std::pair<std::uint32_t, std::vector<std::uint32_t>>, std::vector<std::uint32_t>> known;  // the numbers of a bone wait for the same
  const std::vector<char> reading = reading_nodes(graph);
  for (std::uint32_t r = 0; r < reads->size(); ++r) {
    const S::Rig* rig = is_rig(r) ? comp->nodes()->Get(reads->Get(r)->node())->kind_as_Rig() : nullptr;  // else check_rigs has refused it
    const auto inputs = rig ? rig_inputs(*rig, reads->Get(r)->component()) : std::nullopt;
    if (!inputs || !rig->values() || !rig->values()->outputs()) continue;
    const auto [at, fresh] = known.try_emplace({reads->Get(r)->node(), *inputs});
    if (fresh) {
      std::vector<std::uint32_t> roots;
      for (const std::uint32_t k : *inputs)
        if (k < rig->values()->outputs()->size()) roots.push_back(rig->values()->outputs()->Get(k));
      at->second = reads_of(graph, roots, reading);
      std::erase_if(at->second, [&](std::uint32_t q) { return reads->Get(q)->captured(); });
    }
    own[r] = at->second;
  }
  std::vector<char> state(reads->size(), 0);  // 1: being gone through, 2: done
  std::function<bool(std::uint32_t)> go = [&](std::uint32_t r) {
    if (state[r] == 2) return true;
    if (state[r] == 1) {
      d.add(ir::code("EXPR_READ_CYCLE"), "a bone of " + node_name(*comp, reads->Get(r)->node()) + " follows itself: an input that moves it reads where it is");
      return false;
    }
    state[r] = 1;
    for (const std::uint32_t q : own[r]) {
      if (!is_rig(q)) {
        out[r].push_back(q);
      } else {
        if (!go(q)) return false;
        out[r].insert(out[r].end(), out[q].begin(), out[q].end());
      }
    }
    std::sort(out[r].begin(), out[r].end());
    out[r].erase(std::unique(out[r].begin(), out[r].end()), out[r].end());
    state[r] = 2;
    return true;
  };
  for (std::uint32_t r = 0; r < reads->size(); ++r)
    if (is_rig(r) && !go(r)) return std::nullopt;
  return made;
}

std::optional<ReadGraph> read_graph(const S::ScenePackage& pkg, const Graph& graph, ir::Diagnostics& d) {
  ReadGraph out;
  const S::Composition* comp = pkg.composition();
  const std::uint32_t count = comp && comp->nodes() ? comp->nodes()->size() : 0;
  out.reads_nodes.resize(count);
  const std::size_t steps = std::size_t(count) * kStepsPerNode;
  std::vector<EvalStep> natural(steps);
  for (std::uint32_t i = 0; i < count; ++i) {
    for (std::uint32_t k = 0; k < kProps; ++k)
      natural[std::size_t(i) * kStepsPerNode + k] = {EvalStep::Kind::Property, i, S::PropertyId(k), {}};
    natural[std::size_t(i) * kStepsPerNode + kProps] = {EvalStep::Kind::Transform, i, S::PropertyId::Translation, {}};
    natural[std::size_t(i) * kStepsPerNode + kProps + 1] = {EvalStep::Kind::Paint, i, S::PropertyId::Translation, {}};
    natural[std::size_t(i) * kStepsPerNode + kProps + 2] = {EvalStep::Kind::Geometry, i, S::PropertyId::Translation,
                                                            {}};
    natural[std::size_t(i) * kStepsPerNode + kProps + 3] = {EvalStep::Kind::Gradient, i, S::PropertyId::Translation,
                                                            {}};
    natural[std::size_t(i) * kStepsPerNode + kProps + 4] = {EvalStep::Kind::Content, i, S::PropertyId::Translation, {}};
  }
  const auto* reads = comp ? comp->reads() : nullptr;
  bool captures = false;  // a Geometry track, whose warps capture a part of the scene, or a captured outline (captures.h)
  if (const auto* tracks = comp ? comp->tracks() : nullptr)
    for (const S::Track* tr : *tracks) captures = captures || tr->property() == S::PropertyId::Geometry;
  if (comp) each_captured(*comp, [&](auto, auto, const auto&) { captures = true; });
  bool gradients = false;  // a use of one: its step comes after its definition's, which may be later nodes
  for (std::uint32_t i = 0; i < count && !gradients; ++i) gradients = uses_paint(*comp->nodes()->Get(i));
  // A node with an order_by: its place shows as the nodes it may be ordered by do, which may be later nodes.
  const std::vector<Ordered> ordered = comp ? ordered_nodes(*comp) : std::vector<Ordered>{};
  // An external StepClip (step_bake.h): the stage asks for reads the package does not
  // declare, through the steps' dependencies (read_dependencies).
  bool external = false;
  if (const auto* tracks = comp ? comp->tracks() : nullptr)
    for (const S::Track* tr : *tracks)
      for (std::uint32_t c = 0; tr->clips() && c < tr->clips()->size() && !external; ++c)
        if (const auto* st = tr->clips()->Get(c)->content_as_StepClip())
          external = st->source() != S::StepSource::Traced && st->source() != S::StepSource::Planned;
  bool rows = false;  // copies, lines and clouds, which come after where the tables of their rows stand, which may be later nodes
  for (std::uint32_t i = 0; i < count && !rows; ++i) rows = uses_rows(*comp->nodes()->Get(i));
  // And what goes by rows that a simulation gives: whether anything that the simulation reads does is seen by the steps (check_bake_reads).
  rows = rows || (count && std::ranges::any_of(*comp->nodes(), [](const S::Node* n) { return n->kind_as_Bake() && n->kind_as_Bake()->solver_as_StiffSolver(); }));
  bool stands = false;  // a node with entries: its layout is made at its moment, from a part of the scene (captures.h)
  for (std::uint32_t i = 0; i < count && !stands; ++i) stands = has_layers(*comp->nodes()->Get(i));
  // Copies of 2D nodes: their Copies draws what lies below it, so its Content step follows it all, and its rows.
  const std::vector<char> flat = comp ? flat_copies(*comp) : std::vector<char>{};
  const bool copied = std::ranges::find(flat, char(1)) != flat.end();
  if ((reads == nullptr || reads->size() == 0) && !captures && !gradients && ordered.empty() && !external && !rows &&
      !stands) {  // node by node, as without reads
    out.order = std::move(natural);
    return out;
  }
  const std::uint32_t read_count = reads ? reads->size() : 0;

  // The live reads of each step's expressions.
  const Roots roots(*comp);
  const std::vector<char> reading = reading_nodes(graph);
  auto live = [&](std::vector<std::uint32_t> rs) {
    rs.erase(std::remove_if(rs.begin(), rs.end(), [&](std::uint32_t r) { return reads->Get(r)->captured(); }),
             rs.end());
    return rs;
  };
  // Nearly every expression reads no node's state: those make no walk (reads_of would find nothing).
  const auto reads_in = [&](std::span<const std::uint32_t> rs) {
    if (std::none_of(rs.begin(), rs.end(), [&](std::uint32_t r) { return r < reading.size() && reading[r]; }))
      return std::vector<std::uint32_t>{};
    return live(reads_of(graph, rs, reading));
  };
  for (const auto& [key, rs] : roots.property) {
    const std::uint32_t node = std::uint32_t(key / kProps), k = std::uint32_t(key % kProps);
    natural[std::size_t(node) * kStepsPerNode + k].reads = reads_in(rs);
  }
  for (const auto& [node, rs] : roots.geometry) natural[std::size_t(node) * kStepsPerNode + kProps + 2].reads = reads_in(rs);

  // Dependencies: the step indices each waits for, first as (the step, one it waits for).
  std::vector<std::pair<std::uint32_t, std::uint32_t>> found;
  found.reserve(steps);
  const auto waits_for = [&](std::size_t step, std::size_t dep) { found.emplace_back(std::uint32_t(step), std::uint32_t(dep)); };
  const auto children = content_of(*comp);
  std::vector<std::vector<std::uint32_t>> painted_children(gradients || stands || copied ? count : 0);  // each node's but for Sources
  for (std::uint32_t i = 0; i < painted_children.size(); ++i)
    if (const S::Node& n = *comp->nodes()->Get(i); n.parent() >= 0 && n.part() != S::Part::Source)
      painted_children[std::size_t(n.parent())].push_back(i);
  auto prop = [](std::uint32_t node, S::PropertyId p) { return std::size_t(node) * kStepsPerNode + std::size_t(p); };
  auto transform = [](std::uint32_t node) { return std::size_t(node) * kStepsPerNode + kProps; };
  auto paint = [](std::uint32_t node) { return std::size_t(node) * kStepsPerNode + kProps + 1; };
  auto geometry = [](std::uint32_t node) { return std::size_t(node) * kStepsPerNode + kProps + 2; };
  auto gradient = [](std::uint32_t node) { return std::size_t(node) * kStepsPerNode + kProps + 3; };
  auto shown = [](std::uint32_t node) { return std::size_t(node) * kStepsPerNode + kProps + 4; };
  const auto wait = [&](std::size_t s, std::uint32_t node, std::span<const S::PropertyId> ids) {
    for (S::PropertyId p : ids) waits_for(s, prop(node, p));
  };
  // What a node's local transform is made of, but the layout, which no step holds.
  const auto wait_place = [&](std::size_t s, std::uint32_t node) {
    wait(s, node, kTransformProps);
    if (is_glyph(*comp->nodes()->Get(node))) waits_for(s, prop(node, S::PropertyId::Choice));
  };
  // A SoftPicture's source: what its place holds, drawn in its own space (package.fbs SoftPicture): it and its subtree,
  // but for what may stand elsewhere, and whatever may stand beside a node in there. A clip or a mask counts here, and a
  // Source below it does not: it is painted there no more than anywhere.
  // `at`: whose Content step follows it, the source's own, or where it shades a form its SoftPicture's: there the forms in it are
  // what they cover alone (package.fbs FormCaster), and wait for nothing that lights or shades them, which may be made of it.
  std::vector<char> pictured(count, 0);
  const auto up = [&](std::uint32_t m) { return comp->nodes()->Get(m)->parent(); };
  std::set<std::uint32_t> rooms;
  enum class Takes { All, Covers, Coloured };
  std::function<void(std::size_t, std::uint32_t, Takes)> takes_paints;
  const auto is_lit = [&](std::uint32_t m) {
    return std::ranges::any_of(paint_uses(*comp->nodes()->Get(m)), [&](const S::PaintUse* use) { return use->node() < count && comp->nodes()->Get(use->node())->kind_as_FormPaint(); });
  };
  const auto picture = [&](std::uint32_t source, std::uint32_t at) {
    if (pictured[at]) return;
    pictured[at] = 1;
    constexpr S::PropertyId drawn[] = {S::PropertyId::StrokeScale,  S::PropertyId::FillColor,     S::PropertyId::FillOpacity,
                                       S::PropertyId::StrokeColor, S::PropertyId::StrokeOpacity, S::PropertyId::StrokeWidth};
    constexpr S::PropertyId below[] = {S::PropertyId::Opacity, S::PropertyId::Visible, S::PropertyId::LayerOpacity,
                                       S::PropertyId::ZIndex, S::PropertyId::PaintRank, S::PropertyId::Brightness};
    const std::size_t s = shown(at);
    std::set<std::uint32_t> above;  // the nodes above some of them that are none of them: a place that goes through them
    std::set<std::uint32_t> held;
    const std::vector<std::uint32_t> inside = may_hold(source, painted_children, ordered);
    if (!ordered.empty()) held.insert(inside.begin(), inside.end());
    for (const std::uint32_t m : inside) {
      wait(s, m, drawn);
      waits_for(s, geometry(m));
      if (at != source && is_lit(m)) takes_paints(s, m, comp->nodes()->Get(at)->kind_as_SoftPicture()->tinted() ? Takes::Covers : Takes::Coloured);
      else if (uses_paint(*comp->nodes()->Get(m))) waits_for(s, gradient(m));
      if (m != source) wait(s, m, below), wait_place(s, m);
      if (ordered.empty()) continue;
      const std::int32_t common = common_above(m, source, up);  // -1, or a node that holds both
      if (common == std::int32_t(source)) continue;
      for (std::int32_t a = up(m); a != common; a = up(std::uint32_t(a)))
        if (!held.contains(std::uint32_t(a))) above.insert(std::uint32_t(a));
      for (std::int32_t a = std::int32_t(source); a != common; a = up(std::uint32_t(a))) above.insert(std::uint32_t(a));
    }
    for (const std::uint32_t a : above) {
      constexpr S::PropertyId ids[] = {S::PropertyId::StrokeScale, S::PropertyId::Opacity, S::PropertyId::Visible,
                                       S::PropertyId::LayerOpacity, S::PropertyId::Brightness};
      wait(s, a, ids), wait_place(s, a);
    }
    // Where each of those that may be ordered stands, and whether that place shows.
    std::vector<std::uint32_t> asked;
    std::set<std::uint32_t> known;
    const auto ask = [&](std::uint32_t m) {
      const auto* by = comp->nodes()->Get(m)->order_by();
      if (by && by->size() && known.insert(m).second) asked.push_back(m);
    };
    for (const std::uint32_t m : held) ask(m);
    for (const std::uint32_t a : above) ask(a);
    for (std::size_t k = 0; k < asked.size(); ++k) {
      const std::uint32_t m = asked[k];
      waits_for(s, prop(m, S::PropertyId::Order));
      for (const S::OrderBy* e : *comp->nodes()->Get(m)->order_by()) {
        ask(e->node());
        const std::int32_t common = common_above(e->node(), source, up);
        for (std::int32_t a = up(e->node()); a >= 0 && a > common; a = up(std::uint32_t(a)))
          waits_for(s, prop(std::uint32_t(a), S::PropertyId::Visible)), ask(std::uint32_t(a));
      }
    }
  };
  // A use of the picture of a node that may stand elsewhere, or whose user may: whether the source shows, and what fades
  // the one and not the other (scene.cpp picture_of), whichever places they take.
  const auto layers = [&](std::size_t s, std::uint32_t user, std::uint32_t source) {
    const auto listed = [&](std::uint32_t m) { return comp->nodes()->Get(m)->order_by(); };
    bool placed = false;
    for (const std::uint32_t n : {user, source})
      for (std::int32_t a = std::int32_t(n); a >= 0; a = up(std::uint32_t(a)))
        placed = placed || (listed(std::uint32_t(a)) && listed(std::uint32_t(a))->size());
    if (!placed) return;
    waits_for(s, paint(source));
    std::vector<std::uint32_t> over{user, source};
    std::set<std::uint32_t> known(over.begin(), over.end());
    for (std::size_t k = 0; k < over.size(); ++k) {
      const std::uint32_t m = over[k];
      waits_for(s, prop(m, S::PropertyId::LayerOpacity)), waits_for(s, prop(m, S::PropertyId::Opacity));
      if (listed(m) && listed(m)->size()) waits_for(s, prop(m, S::PropertyId::Order));
      if (const std::int32_t a = up(m); a >= 0 && known.insert(std::uint32_t(a)).second) over.push_back(std::uint32_t(a));
      if (const auto* by = listed(m))
        for (const S::OrderBy* e : *by)
          if (known.insert(e->node()).second) over.push_back(e->node());
    }
  };
  // How `n`, a lamp or what shades a form, lies to `part`: both up to `common`, or on two sheets each up to its own, or where
  // their planes may differ each up to its layout (Impl::two_of); but a card in the world is a sheet of its own.
  const auto lies = [&](std::size_t s, std::uint32_t n, std::uint32_t part, std::int32_t common) {
    const std::array under = sheets_of(*comp, part, n, common);
    const bool apart = lie_apart(*comp, part, n) && sheet_of(*comp, part) == sheet_of(*comp, n);
    for (const std::size_t k : {0u, 1u}) {
      const std::uint32_t from = k ? n : part;
      const std::int32_t to = apart ? std::int32_t(layout_space(*comp, from)) : under[k];  // kWorldFrame is -1
      for (std::int32_t m = std::int32_t(from); m != to; m = up(std::uint32_t(m))) wait_place(s, std::uint32_t(m));
      if (!apart) continue;
      for (const std::uint32_t l : layers_under(*comp, from)) each_stand_prop(*comp, l, [&](S::PropertyId p) { waits_for(s, prop(l, p)); });
    }
  };
  // What step `s` waits for of the paints of `i`: its own Gradient step for all they are, and one for a picture that shades a
  // form for what they cover, or glass before a lamp for their colours without their lights too.
  takes_paints = [&](std::size_t s, std::uint32_t i, Takes takes) {
    waits_for(s, geometry(i));
    if (const std::uint32_t inside = inside_of(*comp->nodes()->Get(i)); inside < count)
      for (const std::uint32_t c : children[inside])
        if (comp->nodes()->Get(c)->kind_as_ShaderValue()) waits_for(s, prop(c, S::PropertyId::ShaderElement));
    for (const std::uint32_t shader : shaders_worn(*comp, i)) {
      if (shader >= count || !comp->nodes()->Get(shader)->kind_as_Shader()) continue;
      for (const std::uint32_t one : shaders_of(*comp, shader))
        for (const std::uint32_t c : children[one])
          if (comp->nodes()->Get(c)->kind_as_ShaderValue()) waits_for(s, prop(c, S::PropertyId::ShaderElement));
      for (const std::uint32_t f : fields_of(*comp, shader)) waits_for(s, prop(f, S::PropertyId::SampleTime));
    }
    if (const std::uint32_t scale = scale_of(*comp->nodes()->Get(i)); scale < count) waits_for(s, prop(scale, S::PropertyId::ScaleRange));
    // The picture of a node, as `i` paints with it or is shaded by it (`shades`).
    const auto shows = [&](std::uint32_t at, const S::SoftPicture& soft, bool shades) {
      const std::uint32_t source = soft.source();
      for (S::PropertyId p : kImageProps) waits_for(s, prop(at, p));
      for (S::PropertyId p : kBlurProps) waits_for(s, prop(at, p));
      waits_for(s, shown(shades ? at : source));
      picture(source, shades ? at : source);
      const std::int32_t common = common_above(i, source, up);
      const auto [own, its] = sheets_of(*comp, i, source, common);
      for (std::int32_t m = std::int32_t(i); m != own; m = up(std::uint32_t(m))) wait_place(s, std::uint32_t(m));
      for (std::int32_t m = std::int32_t(source); m != its; m = up(std::uint32_t(m))) wait_place(s, std::uint32_t(m));
      constexpr S::PropertyId fades[] = {S::PropertyId::Opacity, S::PropertyId::Visible, S::PropertyId::LayerOpacity,
                                         S::PropertyId::Brightness};
      for (std::int32_t m = std::int32_t(source); m != common; m = up(std::uint32_t(m))) wait(s, std::uint32_t(m), fades);
      layers(s, i, source);
    };
    for (const S::PaintUse* use : paint_uses_under(*comp, i)) {
      if (use->node() >= count || comp->nodes()->Get(use->node())->kind_as_Shader()) continue;  // validation refuses the first
      if (const S::SoftPicture* soft = comp->nodes()->Get(use->node())->kind_as_SoftPicture()) {
        if (soft->source() < count) shows(use->node(), *soft, false);
      } else if (comp->nodes()->Get(use->node())->kind_as_ImagePaint())
        for (S::PropertyId p : kImageProps) waits_for(s, prop(use->node(), p));
      else
        for (S::PropertyId p : kGradientProps) waits_for(s, prop(use->node(), p));
      if (const S::ImagePaint* image = comp->nodes()->Get(use->node())->kind_as_ImagePaint(); image && image->footage() < count)
        waits_for(s, prop(image->footage(), S::PropertyId::SampleTime));
      if (comp->nodes()->Get(use->node())->kind_type() == S::NodeKind::FieldPaint) {
        for (S::PropertyId p : kFieldProps) waits_for(s, prop(use->node(), p));
        for (std::uint32_t c : children[use->node()])
          for (S::PropertyId p : kSetProps) waits_for(s, prop(c, p));
      }
      if (const S::FormPaint* lit = comp->nodes()->Get(use->node())->kind_as_FormPaint()) {
        waits_for(s, prop(use->node(), S::PropertyId::Opacity));
        if (takes == Takes::Coloured) waits_for(s, prop(use->node(), S::PropertyId::FillColor));
        if (takes != Takes::All) continue;  // its base is a use of its own above
        wait(s, use->node(), kFormPaintProps);
        if (lit->form() < count) wait(s, lit->form(), kFormProps), waits_for(s, geometry(lit->form()));
        // Both a form and a caster can stand in a sheet. Its marks are in the space that holds it:
        // caster_in takes that space to the user's, not necessarily the space of the caster's drawing.
        const auto sheet = [&](std::uint32_t form) {
          if (form >= count) return;
          waits_for(s, geometry(form));
          lies(s, form, i, common_above(i, form, up));
        };
        sheet(lit->stands());
        if (auto room = lit->wide(); room < count && comp->nodes()->Get(room)->kind_as_WideLight()) {
          rooms.insert(room);
          waits_for(s, shown(room));
          lies(s, room, i, common_above(i, room, up));
          for (auto m = up(room); m >= 0; m = up(std::uint32_t(m))) wait_place(shown(room), std::uint32_t(m));
        }
        for (std::uint32_t c : children[use->node()]) {
          const S::FormLight* light = comp->nodes()->Get(c)->kind_as_FormLight();
          if (!light) continue;
          wait(s, c, kLightProps);
          if (light->stops() < count)
            for (std::uint32_t stop : children[light->stops()]) wait(s, stop, kStopProps);
          const std::uint32_t lamp = light->lamp();
          if (lamp >= count) continue;
          wait(s, lamp, kLampProps);
          // A far one's Translation is its direction, wherever it stands: one that is a card of its own too, or a layer.
          if (const auto* of = comp->nodes()->Get(lamp)->kind_as_FormLamp(); of && of->kind() == S::FormLampKind::Far) waits_for(s, prop(lamp, S::PropertyId::Translation));
          lies(s, lamp, i, lit_above(i, lamp, up));
        }
        for (std::uint32_t k = 0; lit->casters() && k < lit->casters()->size(); ++k) {
          const S::FormCaster& c = *lit->casters()->Get(k);
          if (c.node() >= count || (c.node() == i && c.picture() >= count)) continue;
          sheet(c.stands());
          const std::int32_t common = common_above(i, c.node(), up);
          lies(s, c.node(), i, common);
          if (common == std::int32_t(c.node())) wait_place(s, c.node());  // its own size (scene_impl.h CasterIn::unit)
          if (const std::uint32_t ground = lit->ground(); c.lies() && ground < count) waits_for(s, geometry(ground));
          constexpr S::PropertyId fades[] = {S::PropertyId::Opacity, S::PropertyId::Visible, S::PropertyId::LayerOpacity};
          for (std::int32_t m = std::int32_t(c.node()); m != common; m = up(std::uint32_t(m))) wait(s, std::uint32_t(m), fades);
          layers(s, i, c.node());
          if (c.filled()) waits_for(s, prop(c.node(), S::PropertyId::FillOpacity));
          const S::Node& caster = *comp->nodes()->Get(c.node());
          if (is_slot(caster)) waits_for(s, prop(c.node(), S::PropertyId::Choice));
          if (c.picture() < count) {
            const auto level = [&](std::uint32_t at) {
              if (at < count)
                if (const S::SoftPicture* soft = comp->nodes()->Get(at)->kind_as_SoftPicture(); soft && soft->source() < count) shows(at, *soft, true);
            };
            level(c.picture());
            if (c.softer())
              for (std::uint32_t at : *c.softer()) level(at);
            continue;
          }
          if (c.form() < count) {
            waits_for(s, geometry(c.form()));
            continue;
          }
          for (const S::PaintUse* of : fill_forms(*comp, caster))
            if (const std::uint32_t form = comp->nodes()->Get(of->node())->kind_as_FormPaint()->form(); form < count) waits_for(s, geometry(form));
        }
      }
      const std::uint32_t list = stops_of(*comp->nodes()->Get(use->node()));
      if (list >= count) continue;
      for (std::uint32_t c : children[list])
        for (S::PropertyId p : kStopProps) waits_for(s, prop(c, p));
    }
    if (const std::uint32_t e = edge_of(*comp->nodes()->Get(i)); e < count) {
      wait(s, e, kEdgeProps);
      for (std::uint32_t c : children[e])
        if (comp->nodes()->Get(c)->kind_type() == S::NodeKind::EdgePlace) wait(s, c, kEdgePlaceProps);
      if (const std::uint32_t list = stops_of(*comp->nodes()->Get(e)); list < count)
        for (std::uint32_t c : children[list]) wait(s, c, kStopProps);
    }
    if (const S::Path2D* path = comp->nodes()->Get(i)->kind_as_Path2D())
      each_drawing(*path, [&](const auto& drawing) {
        if (drawing.rest() < count) waits_for(s, geometry(drawing.rest()));
      });
  };
  for (std::uint32_t i = 0; (stands || copied) && i < count; ++i)
    if (has_layers(*comp->nodes()->Get(i)) || flat[i]) picture(i, i);
  std::vector<std::vector<std::size_t>> read_deps(read_count);
  // The nodes under a box read in a frame whose geometry steps need not wait for their
  // transforms: their points do not follow their current placement (not a curve; a
  // warp's capture waits for its own, warp_waits).
  for (std::uint32_t r = 0; r < read_count; ++r) {
    const S::Read& e = *reads->Get(r);
    if (e.frame() == kWorldFrame || !is_box(e.channel()) || e.drawing() != kAnyDrawing) continue;
    if (out.unplaced.empty()) out.unplaced.assign(count, 0);
    std::vector<std::uint32_t> sub;
    subtree(e.node(), children, sub);
    for (std::uint32_t m : sub) out.unplaced[m] = !draws_curve(*comp->nodes()->Get(m));
  }
  auto unplaced = [&](std::uint32_t node) { return !out.unplaced.empty() && out.unplaced[node]; };
  // A read of one drawing waits for what that drawing's expressions read too, some of them such reads of others, and a rig's
  // number for what its inputs read: false where one comes back to itself.
  const auto rigs = rig_waits(pkg, graph, d);
  if (!rigs) return std::nullopt;
  enum : char { New, Open, Done };
  std::vector<char> state(read_count, New);
  const auto waiting = [&](const auto& self, std::uint32_t r) -> bool {
    if (state[r] != New) return state[r] == Done;
    state[r] = Open;
    const S::Read& e = *reads->Get(r);
    std::vector<std::size_t>& all = read_deps[r] = read_dependencies(*comp, ReadAt::of(e), children, out.unplaced);
    const auto with = [&](std::uint32_t of) {
      if (!self(self, of)) return false;
      all.insert(all.end(), read_deps[of].begin(), read_deps[of].end());
      return true;
    };
    if (r < rigs->all.size())  // a rig's number: what the inputs that reach it read
      for (const std::uint32_t of : rigs->all[r])
        if (!with(of)) return false;
    const S::Node& n = *comp->nodes()->Get(e.node());
    if (const auto* a = e.drawing() == kAnyDrawing ? nullptr : alternate_of(n, drawing_of(n, e.drawing()))) {
      std::vector<std::uint32_t> points;
      each_point_root(*a, [&](std::uint32_t o) { append_node(points, o); });
      for (std::uint32_t of : live(reads_of(graph, points, reading)))
        if (!with(of)) return false;
    }
    std::sort(all.begin(), all.end());
    all.erase(std::unique(all.begin(), all.end()), all.end());
    state[r] = Done;
    return true;
  };
  for (std::uint32_t r = 0; r < read_count; ++r)
    if (!waiting(waiting, r)) return cyclic(*comp, {reads->Get(r)->node()}, d);
  for (std::uint32_t i = 0; i < count; ++i) {
    for (S::PropertyId p : kTransformProps) waits_for(transform(i), prop(i, p));
    if (is_glyph(*comp->nodes()->Get(i))) waits_for(transform(i), prop(i, S::PropertyId::Choice));
    const std::int32_t parent = comp->nodes()->Get(i)->parent();
    for (S::PropertyId p : kPaintProps) waits_for(paint(i), prop(i, p));
    if (parent >= 0) {
      waits_for(transform(i), transform(std::uint32_t(parent)));
      waits_for(paint(i), paint(std::uint32_t(parent)));
    }
    if (!unplaced(i)) waits_for(geometry(i), transform(i));
    for (S::PropertyId p : kGeometryProps) waits_for(geometry(i), prop(i, p));
    if (const auto t = roots.tables.find(i); t != roots.tables.end())
      for (const std::uint32_t table : t->second) waits_for(geometry(i), prop(table, S::PropertyId::SampleTime));
    // A Glyph's outline is its chosen item's: an unplaced one's waits for its Choice itself.
    // So is a redraw slot's: its Choice selects the alternate drawn.
    if (is_glyph(*comp->nodes()->Get(i)) || is_slot(*comp->nodes()->Get(i)))
      waits_for(geometry(i), prop(i, S::PropertyId::Choice));
    if (uses_paint(*comp->nodes()->Get(i))) takes_paints(gradient(i), i, Takes::All);
  }
  for (const Ordered& o : ordered) {  // scene_impl.h place_shows
    waits_for(paint(o.node), prop(o.node, S::PropertyId::Order));
    for (std::uint32_t by : o.reach) {
      waits_for(paint(o.node), prop(by, S::PropertyId::Order));
      if (const std::int32_t p = comp->nodes()->Get(by)->parent(); p >= 0) waits_for(paint(o.node), paint(std::uint32_t(p)));
    }
  }
  for (std::size_t s = 0; s < steps; ++s)
    for (std::uint32_t r : natural[s].reads) {
      for (std::size_t dep : read_deps[r]) waits_for(s, dep);
      out.reads_nodes[natural[s].node].push_back(reads->Get(r)->node());
    }
  for (auto& v : out.reads_nodes) {
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
  }

  // Content(room) follows the inputs of each picture drawn with wide light off, not its final
  // paint. Expand Gradient and Content edges transitively, stopping at every WideLight. Thus even
  // a mask made from a blur of a receiver can shine on that receiver. No new per-node step.
  if (!rooms.empty()) {
    std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> inputs;
    for (auto [s, dep] : found)
      if (natural[s].kind == EvalStep::Kind::Gradient || natural[s].kind == EvalStep::Kind::Content) inputs[s].push_back(dep);
    for (auto room : rooms) {
      const auto& w = *comp->nodes()->Get(room)->kind_as_WideLight();
      const auto s = shown(room);
      waits_for(s, geometry(room));
      std::vector<std::uint32_t> expand;
      const auto drawing = [&](auto sheet, const auto* list) {
        if (sheet < count) waits_for(s, geometry(sheet));
        if (!list) return;
        const WideSelection selected(*comp, *list);
        for (std::uint32_t i = 0; i < count; ++i) {
          const auto part = selected.of[i];
          if (part == WideSelection::skipped) continue;
          wait_place(s, i), waits_for(s, paint(i));
          for (auto q : {S::PropertyId::ZIndex, S::PropertyId::PaintRank, S::PropertyId::LayerOpacity, S::PropertyId::Order})
            waits_for(s, prop(i, q));
          if (part == WideSelection::ancestor) continue;
          for (auto q : {S::PropertyId::FillColor, S::PropertyId::StrokeColor, S::PropertyId::FillOpacity,
                         S::PropertyId::StrokeOpacity, S::PropertyId::StrokeWidth}) waits_for(s, prop(i, q));
          waits_for(s, geometry(i));
          expand.push_back(std::uint32_t(gradient(i)));
        }
      };
      if (w.gives()) for (auto* g : *w.gives()) {
        if (auto* p = g->kind_as_WidePicture()) drawing(g->stands(), p->nodes());
        if (auto* p = g->kind_as_WideSurface()) drawing(g->stands(), p->nodes());
      }
      if (w.stoppers()) for (auto* p : *w.stoppers()) drawing(p->stands(), p->nodes());
      std::unordered_set<std::uint32_t> seen;
      for (std::size_t j = 0; j < expand.size(); ++j) {
        if (!seen.insert(expand[j]).second) continue;
        for (auto dep : inputs[expand[j]]) {
          const auto& d = natural[dep];
          if (d.kind == EvalStep::Kind::Content && comp->nodes()->Get(d.node)->kind_as_WideLight()) continue;
          if (d.kind == EvalStep::Kind::Gradient || d.kind == EvalStep::Kind::Content) expand.push_back(dep);
          else waits_for(s, dep);
        }
      }
    }
  }
  // Kahn's order, the earliest natural step first among those ready.
  const StepLists deps = lists_of(steps, found, false), users = lists_of(steps, found, true);
  std::vector<char> done(steps, 0);
  out.order.reserve(steps);
  out.position.assign(steps, 0);
  for (const std::uint32_t s : earliest_ready_order(deps, users)) {
    done[s] = 1;
    out.position[s] = std::uint32_t(out.order.size());
    out.order.push_back(std::move(natural[s]));
  }
  if (out.order.size() == steps) {
    out.waits.starts.reserve(steps + 1);
    out.waits.steps.reserve(found.size());
    out.waits.starts.push_back(0);
    for (const EvalStep& step : out.order) {
      for (std::uint32_t dep : deps[step_index(step.node, step.kind, step.property)])
        out.waits.steps.push_back(out.position[dep]);
      out.waits.starts.push_back(std::uint32_t(out.waits.steps.size()));
    }
    out.read_steps.resize(read_count);
    for (std::uint32_t r = 0; r < read_count; ++r)
      for (std::size_t dep : read_deps[r]) out.read_steps[r].push_back(out.position[dep]);
    // An unplaced warp's start capture, and one under the view group (not a curve's, whose
    // sampling follows its world transform): its placement in its embedding (captures.cpp), the
    // locals below the group for one under it, which never wait for the camera.
    const std::uint32_t group = comp->view_group();
    const bool viewed = group < count;
    const std::vector<std::uint32_t> placed =
        out.unplaced.empty() && !viewed ? std::vector<std::uint32_t>{} : warp_frames(*comp);
    for (std::uint32_t i = 0; i < placed.size(); ++i) {
      if (placed[i] == kOwnPoints) continue;
      const bool below = viewed && placed[i] == group && !draws_curve(*comp->nodes()->Get(i));
      if (!unplaced(i) && !below) continue;
      if (below) {
        if (out.capture_in_view.empty()) out.capture_in_view.resize(count);
        out.capture_in_view[i] = 1;
      }
      if (out.warp_waits.empty()) out.warp_waits.resize(count);
      if (placed[i] == kWorldFrame) {
        out.warp_waits[i].push_back(out.position[transform(i)]);
      } else {
        // R(i) in its frame: what a World read of it there waits for.
        for (std::size_t dep :
             read_dependencies(*comp, {i, S::ReadChannel::World, S::PropertyId::Translation, placed[i]}, children, {}))
          out.warp_waits[i].push_back(out.position[dep]);
      }
    }
    return out;
  }

  // A cycle: walk waiting dependencies from a waiting step until one repeats.
  std::uint32_t s = 0;
  while (done[s]) ++s;
  std::vector<std::uint32_t> path;
  std::vector<std::int64_t> seen_at(steps, -1);
  while (seen_at[s] < 0) {
    seen_at[s] = std::int64_t(path.size());
    path.push_back(s);
    for (std::uint32_t dep : deps[s])
      if (!done[dep]) {
        s = dep;
        break;
      }
  }
  std::vector<std::uint32_t> cycle_nodes;
  for (std::size_t k = std::size_t(seen_at[s]); k < path.size(); ++k)
    if (std::find(cycle_nodes.begin(), cycle_nodes.end(), natural[path[k]].node) == cycle_nodes.end())
      cycle_nodes.push_back(natural[path[k]].node);
  return cyclic(*comp, std::move(cycle_nodes), d);
}

bool own_end_apart(const S::Node& n, const S::OutlineEnd& end) {
  const auto* glyph = n.kind_as_Glyph();
  if (glyph == nullptr || glyph->alternates() == nullptr || glyph->alternates()->size() == 0) return false;
  if (end.choice() == kNone) return true;
  const std::int32_t drawing = drawing_of(n, end.choice());
  return drawing > 0 && std::uint32_t(drawing) <= glyph->alternates()->size();
}

void outline_targets(const S::Composition& comp, std::uint32_t node, const S::OutlineCapture& capture,
                     std::span<const std::vector<std::uint32_t>> children, std::span<const std::uint32_t> frames,
                     std::vector<ReadTarget>& out) {
  const std::uint32_t frame = embedding_of(comp, node);
  out.push_back({outline_place(node, capture), frame});
  // How each is seen, of what lies in another layer than the node (outline_capture.cpp seen_elsewhere).
  for (const std::uint32_t n : {outline_place(node, capture), capture.source()->node(), capture.target()->node()})
    if (n != kNone && layer_holding(comp, n) != layer_holding(comp, node))
      for (const std::uint32_t x : {n, node})
        for (const std::uint32_t m : nodes_read(comp, x, S::ReadChannel::Seen, kWorldFrame)) out.push_back({m, kWorldFrame});
  for (const S::OutlineEnd* end : {capture.source(), capture.target()}) {
    if (end->node() == kNone) continue;
    if (end->node() == node && !end->point() && !own_end_apart(*comp.nodes()->Get(node), *end)) {
      if (frames[node] != kOwnPoints) out.push_back({node, frames[node]});  // its points as they are, wherever it is
      continue;
    }
    std::vector<std::uint32_t> sub{end->node()};
    if (end->point()) sub.clear(), subtree(end->node(), children, sub);
    const bool together = embedding_of(comp, end->node()) == frame;  // else through both cards' places in the world
    if (!together) out.push_back({node, kWorldFrame});
    for (std::uint32_t x : sub) out.push_back({x, together ? higher(comp, frame, frames[x]) : kWorldFrame});
  }
}

std::optional<NodeReach> NodeReach::of(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  NodeReach out;
  const S::Composition* comp = pkg.composition();
  if (comp == nullptr) return out;
  const std::uint32_t count = comp->nodes() ? comp->nodes()->size() : 0;
  for (std::uint32_t i = 0; i < count; ++i) out.parent_.push_back(comp->nodes()->Get(i)->parent());
  // The checks the build runs before read_graph (check_captures): the expressions,
  // the read entries and Read leaves, and parent order.
  const Graph graph = from_schema(comp->expr());
  std::string error;
  const std::vector<NodeFacts> facts = validate(graph, error);
  if (facts.empty() && !graph.nodes.empty()) {
    d.add(ir::code("PACKAGE_INVALID"), error);
    return std::nullopt;
  }
  if (!facts_through_reads(pkg, graph, facts, d)) return std::nullopt;
  const auto* reads = comp->reads();
  // A node with a captured outline without its bake, which the evaluator then makes itself.
  std::vector<std::pair<std::uint32_t, const S::OutlineCapture*>> making;
  each_captured(*comp, [&](std::uint32_t node, std::uint32_t k, const S::OutlineCapture& c) {
    if (!outline_bake(pkg, node, k)) making.emplace_back(node, &c);
  });
  if ((!reads || reads->size() == 0) && making.empty()) return out;  // nothing targets anything: queries follow parents
  if (!read_graph(pkg, graph, d)) return std::nullopt;
  // Each node's read targets, its expressions walked with one stamp array for the
  // whole pass (a node stamped for this node is seen), so nothing is cleared per node.
  const Roots roots(*comp);
  const auto children = content_of(*comp);
  out.targets_.resize(count);
  out.place_.resize(count);
  out.depth_.resize(count);
  for (std::uint32_t i = 0; i < count; ++i)
    out.depth_[i] = out.parent_[i] >= 0 ? out.depth_[std::size_t(out.parent_[i])] + 1 : 0;  // parents precede
  const std::vector<std::uint32_t> placed = point_frames(*comp);
  const auto reached_by = [&](const S::Read& r, std::vector<ReadTarget>& t) {
    read_targets(*comp, r, children, placed, t);
    if (r.channel() == S::ReadChannel::PlaceIn)  // its own two only as far up as it takes them; the rest whole
      for (const std::uint32_t x : nodes_read(*comp, r.node(), r.channel(), r.frame()))
        if (x != r.node() && x != r.frame()) t.push_back({x, kWorldFrame});
  };
  std::vector<std::uint32_t> stamp(graph.nodes.size(), 0), stack;
  for (std::uint32_t m = 0; m < count; ++m) {
    const std::uint32_t mark = m + 1;
    // What makes its points and paint first, then what only places it (an expression
    // node in both counts once, with the first).
    for (const bool placing : {false, true}) {
      stack = placing ? std::vector<std::uint32_t>{} : roots.of_geometry(m);
      for (std::uint32_t k = 0; k < kProps; ++k) {
        if (places(S::PropertyId(k)) != placing) continue;
        const auto& rs = roots.of(m, S::PropertyId(k));
        stack.insert(stack.end(), rs.begin(), rs.end());
      }
      auto& t = placing ? out.place_[m] : out.targets_[m];
      while (!stack.empty()) {
        const std::uint32_t x = stack.back();
        stack.pop_back();
        if (x >= graph.nodes.size() || stamp[x] == mark) continue;
        stamp[x] = mark;
        const ExprNode& n = graph.nodes[x];
        if (n.op == ExprOp::Read) reached_by(*reads->Get(n.index), t);  // in range
        for (std::uint32_t o : n.operands()) stack.push_back(o);
      }
      std::sort(t.begin(), t.end());
      t.erase(std::unique(t.begin(), t.end()), t.end());
    }
  }
  // Its ends, in the frame they are taken in, its own place there, and what their moves read.
  for (const auto& [m, c] : making) {
    auto& t = out.targets_[m];
    outline_targets(*comp, m, *c, children, placed, t);
    std::vector<std::uint32_t> moves;
    for (const S::OutlineEnd* end : {c->source(), c->target()}) append(moves, end->move());
    for (std::uint32_t r : reads_of(graph, moves)) reached_by(*reads->Get(r), t);
    std::sort(t.begin(), t.end());
    t.erase(std::unique(t.begin(), t.end()), t.end());
  }
  return out;
}

std::optional<std::vector<std::uint32_t>> NodeReach::reached(std::uint32_t node, ir::Diagnostics& d) const {
  if (node >= parent_.size()) {
    d.add(ir::code("PACKAGE_INVALID"),
          "node " + std::to_string(node) + " does not exist (" + std::to_string(parent_.size()) + " nodes)");
    return std::nullopt;
  }
  std::vector<std::uint32_t> out;
  if (targets_.empty()) {  // no reads: the ancestors
    for (std::int32_t p = parent_[node]; p >= 0; p = parent_[std::uint32_t(p)]) out.push_back(std::uint32_t(p));
    std::sort(out.begin(), out.end());
    return out;
  }
  // What this query visits, no more: each node with the highest frame it was reached
  // under (the fewest ancestors; the world above all), visited again only under a higher
  // one, which brings more of its ancestors. Frames of one node lie on its parent chain.
  std::unordered_map<std::uint32_t, std::uint32_t> seen{{node, kWorldFrame}};
  std::vector<ReadTarget> queue{{node, kWorldFrame}};
  auto higher = [&](std::uint32_t a, std::uint32_t b) {  // frame a brings more ancestors than b
    return b != kWorldFrame && (a == kWorldFrame || depth_[a] < depth_[b]);
  };
  auto visit = [&](ReadTarget x) {
    auto [it, fresh] = seen.try_emplace(x.node, x.frame);
    if (fresh) {
      out.push_back(x.node);
    } else if (higher(x.frame, it->second)) {
      it->second = x.frame;
    } else {
      return;
    }
    queue.push_back(x);
  };
  while (!queue.empty()) {
    const ReadTarget m = queue.back();
    queue.pop_back();
    // Its ancestors strictly below its frame: none when it is the frame.
    if (m.node != m.frame && parent_[m.node] >= 0 && std::uint32_t(parent_[m.node]) != m.frame)
      visit({std::uint32_t(parent_[m.node]), m.frame});
    for (const ReadTarget& x : targets_[m.node]) visit(x);
    if (m.node != m.frame)  // the frame's own place is not in it
      for (const ReadTarget& x : place_[m.node]) visit(x);
  }
  std::sort(out.begin(), out.end());
  return out;
}

namespace {
constexpr std::uint32_t kUnseen = 0xFFFFFFFFu, kStart = 0xFFFFFFFEu;
}  // namespace

// Chains and reaching serve the evaluator's mask of what reaches an unbaked value
// (scene.cpp), which is per node: a masked node's every value is NaN, its own placement
// included. A read in a frame takes the locals of its node and of the ancestors below
// the frame, so it reads NaN when its node is masked, which it is when an ancestor above
// the frame reaches an unbaked value: here a read's target brings all its ancestors,
// whatever its frame, and a node its placing values' targets in any frame.
NodeReach::Chains NodeReach::chains(std::span<const std::uint32_t> from, std::span<const std::uint32_t> placed) const {
  // Breadth first from every node of `from` at once, each node's first visitor kept.
  Chains out;
  out.by_.assign(parent_.size(), kUnseen);
  std::vector<std::uint32_t> queue;
  auto visit = [&](std::uint32_t x, std::uint32_t by) {
    if (out.by_[x] != kUnseen) return;
    out.by_[x] = by;
    queue.push_back(x);
  };
  for (std::uint32_t n : from) visit(n, kStart);
  if (!place_.empty())
    for (std::uint32_t n : placed)
      for (std::int32_t m = std::int32_t(n); m >= 0; m = parent_[std::uint32_t(m)])
        for (const ReadTarget& x : place_[std::uint32_t(m)]) visit(x.node, kStart);
  for (std::size_t k = 0; k < queue.size(); ++k) {
    const std::uint32_t m = queue[k];
    if (parent_[m] >= 0) visit(std::uint32_t(parent_[m]), m);
    if (targets_.empty()) continue;
    for (const ReadTarget& x : targets_[m]) visit(x.node, m);
    for (const ReadTarget& x : place_[m]) visit(x.node, m);
  }
  return out;
}

std::vector<char> NodeReach::reaching(std::span<const std::uint32_t> targets) const {
  // The edges reversed: a node is reached from its children and from what reads it.
  std::vector<std::vector<std::uint32_t>> from(parent_.size());
  for (std::uint32_t m = 0; m < parent_.size(); ++m) {
    if (parent_[m] >= 0) from[std::uint32_t(parent_[m])].push_back(m);
    if (targets_.empty()) continue;
    for (const ReadTarget& x : targets_[m]) from[x.node].push_back(m);
    for (const ReadTarget& x : place_[m]) from[x.node].push_back(m);
  }
  std::vector<char> out(parent_.size(), 0);
  std::vector<std::uint32_t> queue;
  auto visit = [&](std::uint32_t x) {
    if (out[x]) return;
    out[x] = 1;
    queue.push_back(x);
  };
  for (std::uint32_t t : targets) visit(t);
  for (std::size_t k = 0; k < queue.size(); ++k)
    for (std::uint32_t m : from[queue[k]]) visit(m);
  return out;
}

std::vector<std::uint32_t> NodeReach::Chains::to(std::uint32_t target) const {
  std::vector<std::uint32_t> out;
  if (target >= by_.size() || by_[target] == kUnseen) return out;
  for (std::uint32_t x = target; x != kStart; x = by_[x]) out.push_back(x);
  std::reverse(out.begin(), out.end());
  return out;
}

namespace {

/// Gives `put` the points of the cubic with the four points x, y at `p` where, carried through `w`, it turns
/// back along x, y or z.
template <class Put>
void turns(const double* p, const Mat4& w, Put&& put) {
  for (int row = 0; row < 3; ++row) {
    double v[4];
    for (int k = 0; k < 4; ++k) v[k] = w[row] * p[2 * k] + w[4 + row] * p[2 * k + 1];
    // The derivative over 3: a t^2 + 2 b t + c.
    const double a = (v[3] - v[0]) - 3 * (v[2] - v[1]), b = (v[0] - v[1]) + (v[2] - v[1]), c = v[1] - v[0];
    const double root = std::sqrt(b * b - a * c), q = -(b + std::copysign(root, b));
    for (const double t : {q / a, c / q}) {
      if (!(t > 0 && t < 1)) continue;  // none, a NaN
      const double u = 1 - t, k[4] = {u * u * u, 3 * u * u * t, 3 * u * t * t, t * t * t};
      put(k[0] * p[0] + k[1] * p[2] + k[2] * p[4] + k[3] * p[6], k[0] * p[1] + k[1] * p[3] + k[2] * p[5] + k[3] * p[7]);
    }
  }
}

/// The box of the finite points added to it.
struct Extent {
  static constexpr double inf = std::numeric_limits<double>::infinity();
  std::array<double, 3> lo{inf, inf, inf}, hi{-inf, -inf, -inf};
  void add(double x, double y, double z) {
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return;
    lo = {std::min(lo[0], x), std::min(lo[1], y), std::min(lo[2], z)};
    hi = {std::max(hi[0], x), std::max(hi[1], y), std::max(hi[2], z)};
  }
  void add(const Mat4& w, double x, double y) {
    add(w[0] * x + w[4] * y + w[12], w[1] * x + w[5] * y + w[13], w[2] * x + w[6] * y + w[14]);
  }
  /// A path's control points through `w`, or its anchors alone; of a traced one its anchors and where it turns back; and all points of
  /// what lies in space, a mesh, a formula's surface or lines.
  void add(const LocalPath& p, bool anchors, const Mat4& w) {
    for (std::size_t k = 0; k + 2 < p.solid.size(); k += 3) {
      const double x = p.solid[k], y = p.solid[k + 1], z = p.solid[k + 2];
      add(w[0] * x + w[4] * y + w[8] * z + w[12], w[1] * x + w[5] * y + w[9] * z + w[13], w[2] * x + w[6] * y + w[10] * z + w[14]);
    }
    const auto put = [&](std::size_t k) {
      if (2 * k + 1 < p.points.size()) add(w, p.points[2 * k], p.points[2 * k + 1]);
    };
    if (!anchors && !p.traced) {
      for (std::size_t k = 0; 2 * k + 1 < p.points.size(); ++k) put(k);
      return;
    }
    std::size_t at = 0;
    for (std::uint8_t v : p.verbs) {
      const auto verb = S::PathVerb(v);
      if (p.traced && verb == S::PathVerb::CubicTo && at > 0 && 2 * at + 5 < p.points.size())
        turns(&p.points[2 * at - 2], w, [&](double x, double y) { add(w, x, y); });
      const std::size_t count = verb == S::PathVerb::Close     ? 0
                                : verb == S::PathVerb::QuadTo  ? 2
                                : verb == S::PathVerb::CubicTo ? 3
                                                               : 1;
      if (count) put(at + count - 1);  // the segment's end: an anchor
      at += count;
    }
  }
  std::array<double, 6> box() const {
    if (!(lo[0] <= hi[0])) return {0, 0, 0, 0, 0, 0};  // Manim's empty box
    return {lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]};
  }
};

/// subtree_box over the scene's node `at(m)`: a whole scene's, or a step's (scene_impl.h StepScene).
template <class NodeAt>
std::array<double, 6> box_of(std::uint32_t node, bool anchors, const NodeAt& at,
                             std::span<const std::vector<std::uint32_t>> children,
                             const std::function<std::optional<LocalPath>(std::uint32_t)>& path,
                             const std::function<const Mat4&(std::uint32_t)>& in_frame) {
  constexpr double nan = std::numeric_limits<double>::quiet_NaN();
  Extent out;
  std::vector<std::uint32_t> sub;
  subtree(node, children, sub);
  for (std::uint32_t m : sub) {
    const EvaluatedNode& n = at(m);
    if (n.geometry.kind == NodeGeometry::Kind::Trail) {  // C3 V7: its drawn window's points (trail.h)
      const Bounds& b = n.geometry.window_bounds;
      if (std::isnan(b.min[0])) return {nan, nan, nan, nan, nan, nan};  // not baked yet: nothing stands in
      const Mat4& w = in_frame ? in_frame(m) : n.world;
      // Where each output coordinate takes one input coordinate, the window's box carried through is
      // the box of its points carried through (O(1) at keep 0). Else its points, one by one: the
      // range's, then its head (`path` gives the whole polyline's points).
      const bool aligned = (w[0] == 0 || w[4] == 0) && (w[1] == 0 || w[5] == 0) && (w[2] == 0 || w[6] == 0);
      const auto p = aligned ? std::nullopt : path(m);
      if (p && n.geometry.last > 0) {
        for (std::uint64_t j = n.geometry.first - 1; j <= n.geometry.last && 2 * j + 1 < p->points.size(); ++j)
          out.add(w, p->points[2 * j], p->points[2 * j + 1]);
        if (n.geometry.head) out.add(w, n.geometry.head_point[0], n.geometry.head_point[1]);
      } else if (!p) {
        if (const Bounds wb = world_bounds(b, w); !wb.empty()) {
          out.add(wb.min[0], wb.min[1], wb.min[2]);
          out.add(wb.max[0], wb.max[1], wb.max[2]);
        }
      }
      continue;
    }
    if (n.geometry.kind == NodeGeometry::Kind::Mesh || n.geometry.kind == NodeGeometry::Kind::Kernel || n.geometry.kind == NodeGeometry::Kind::Shape) {
      const Mat4& w = in_frame ? in_frame(m) : n.world;
      // As a trail's: a mesh's own box serves where each output coordinate takes one input coordinate,
      // and a formula's points always do, whose own box is an enclosure and may be larger.
      auto one = [&](int j) { return int(w[j] != 0) + int(w[4 + j] != 0) + int(w[8 + j] != 0) <= 1; };
      const bool own = n.geometry.kind == NodeGeometry::Kind::Mesh && one(0) && one(1) && one(2);
      if (const auto p = own ? std::nullopt : path(m); p && !p->solid.empty()) {
        out.add(*p, anchors, w);
      } else if (const Bounds b = world_bounds(n.local_bounds, w); !b.empty()) {
        out.add(b.min[0], b.min[1], b.min[2]);
        out.add(b.max[0], b.max[1], b.max[2]);
      }
      continue;
    }
    if (const auto p = path(m)) {
      out.add(*p, anchors, in_frame ? in_frame(m) : n.world);
    } else if (in_frame) {
      if (const Bounds b = world_bounds(n.local_bounds, in_frame(m)); !b.empty()) {
        out.add(b.min[0], b.min[1], b.min[2]);
        out.add(b.max[0], b.max[1], b.max[2]);
      }
    } else if (!n.bounds.empty()) {
      out.add(n.bounds.min[0], n.bounds.min[1], n.bounds.min[2]);
      out.add(n.bounds.max[0], n.bounds.max[1], n.bounds.max[2]);
    }
  }
  return out.box();
}

}  // namespace

std::array<double, 6> path_box(const LocalPath& path, bool anchors, const Mat4& in_frame) {
  Extent out;
  out.add(path, anchors, in_frame);
  return out.box();
}

std::array<double, 6> subtree_box(std::uint32_t node, bool anchors, const EvaluatedScene& scene,
                                  std::span<const std::vector<std::uint32_t>> children,
                                  const std::function<std::optional<LocalPath>(std::uint32_t)>& path,
                                  const std::function<const Mat4&(std::uint32_t)>& in_frame) {
  return box_of(node, anchors, [&](std::uint32_t m) -> const EvaluatedNode& { return scene.nodes[m]; }, children,
                path, in_frame);
}

std::array<double, 6> subtree_box(std::uint32_t node, bool anchors, const StepScene& scene,
                                  std::span<const std::vector<std::uint32_t>> children,
                                  const std::function<std::optional<LocalPath>(std::uint32_t)>& path,
                                  const std::function<const Mat4&(std::uint32_t)>& in_frame) {
  return box_of(node, anchors, [&](std::uint32_t m) -> const EvaluatedNode& { return scene.node(m); }, children,
                path, in_frame);
}

}  // namespace palladion::eval
