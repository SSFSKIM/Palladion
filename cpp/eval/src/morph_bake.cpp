#include "palladion/eval/morph_bake.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "palladion/curve/morph.h"
#include "palladion/curve/shape_key.h"
#include "palladion/eval/expr_graph.h"
#include "palladion/eval/path_ops.h"
#include "palladion/eval/reads.h"
#include "scene_impl.h"

namespace palladion::eval {

namespace {

// curve::align's verbs are written as a MorphData's, and read back as a path's.
static_assert(std::uint8_t(curve::Verb::Move) == std::uint8_t(S::PathVerb::MoveTo) &&
              std::uint8_t(curve::Verb::Line) == std::uint8_t(S::PathVerb::LineTo) &&
              std::uint8_t(curve::Verb::Quad) == std::uint8_t(S::PathVerb::QuadTo) &&
              std::uint8_t(curve::Verb::Cubic) == std::uint8_t(S::PathVerb::CubicTo) &&
              std::uint8_t(curve::Verb::Close) == std::uint8_t(S::PathVerb::Close));

constexpr std::size_t kStyle = 9;  // fill rgb, fill opacity, stroke rgb, stroke opacity, stroke width

// Separate calls, so that sin and cos of one angle are never fused into a sincos whose last bit
// differs (expr_ops.cpp).
[[gnu::noinline]] double lsin(double x) { return std::sin(x); }
[[gnu::noinline]] double lcos(double x) { return std::cos(x); }

std::string name_of(const S::Composition& comp, std::uint32_t i) {
  const S::Node& n = *comp.nodes()->Get(i);
  std::string s = n.type_name() ? n.type_name()->str() : "node";
  if (n.key()) s += "[" + n.key()->str() + "]";
  return s + " (node " + std::to_string(i) + ")";
}

/// A diagnostic at node `i`: its id and where it was written.
bool report(ir::Diagnostics& d, const ir::DiagnosticCode& code, const S::Composition& comp, std::uint32_t i,
            std::string message) {
  ir::Diagnostic& diag = d.add(code, std::move(message));
  const S::Node& n = *comp.nodes()->Get(i);
  diag.node_id = n.id();
  if (const auto* p = n.provenance()) {
    if (p->file()) diag.file = p->file()->str();
    diag.line = p->line();
  }
  return false;
}
bool invalid(ir::Diagnostics& d, const S::Composition& comp, std::uint32_t i, std::string message) {
  return report(d, ir::code("PACKAGE_INVALID"), comp, i, std::move(message));
}

const S::Morph* morph_of(const S::Node& n) {
  const S::Path2D* path = n.kind_as_Path2D();
  return path ? path->source_as_Morph() : nullptr;
}

/// The Morph nodes of a composition, ascending.
std::vector<std::uint32_t> morph_nodes(const S::Composition& comp) {
  std::vector<std::uint32_t> out;
  if (const auto* nodes = comp.nodes())
    for (std::uint32_t i = 0; i < nodes->size(); ++i)
      if (morph_of(*nodes->Get(i))) out.push_back(i);
  return out;
}

/// The nodes a morph's bake reads from: its source, its target, and its parent (whose world
/// transform at each instant places the endpoint in the morph's space), or -1 for a root.
std::array<std::int64_t, 3> bake_roots(const S::Composition& comp, std::uint32_t node) {
  const S::Node& n = *comp.nodes()->Get(node);
  const S::Morph& m = *morph_of(n);
  return {m.source(), m.target(), n.parent()};
}
constexpr const char* kRootNames[3] = {"source", "target", "parent"};

/// C3 AD15: a morph's endpoint may be an earlier morph held at its end, which the bake reads as
/// it draws there (its shape and paint at its last progress, as Manim's transformed object
/// holds them): one whose solved interval ends at or before the start of the morph that names
/// it, as source or as target. False, with MORPH_ENDPOINT, where endpoint `k` of the morph
/// `node`, itself a Morph, has not ended by then: still playing, or not yet started, where its
/// shape is not one Manim's object holds. True where it has, and where the package holds no
/// solved intervals to tell by (the wire form: the build decides it after the solve, in
/// plan_morphs), and where the endpoint is the morph itself (a cycle, no_endpoint_cycle's). An
/// interval that does not exist is reported by check_morphs.
bool held_endpoint(const S::ScenePackage& pkg, std::uint32_t node, std::size_t k, ir::Diagnostics& d) {
  const S::Composition& comp = *pkg.composition();
  const S::Morph& m = *morph_of(*comp.nodes()->Get(node));
  const std::uint32_t end = k == 0 ? m.source() : m.target();
  // The morph itself is a cycle, which check_morphs' walk over endpoints reports alone.
  const S::Morph* e = end < comp.nodes()->size() && end != node ? morph_of(*comp.nodes()->Get(end)) : nullptr;
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  if (e == nullptr || solved == nullptr || m.interval() >= solved->size() || e->interval() >= solved->size())
    return true;
  const S::SolvedInterval& own = *solved->Get(m.interval());
  const S::SolvedInterval& its = *solved->Get(e->interval());
  if (its.end() <= own.start()) return true;
  return report(d, ir::code("MORPH_ENDPOINT"), comp, node,
                name_of(comp, node) + ": its morph's " + kRootNames[k] + " " + name_of(comp, end) +
                    " is a Morph that has not ended by this morph's start: it runs over frames " +
                    std::to_string(its.start()) + " to " + std::to_string(its.end()) +
                    ", and this morph starts at frame " + std::to_string(own.start()) +
                    ". A morph's endpoint may be an earlier morph held at its end: order the two so that "
                    "it ends by this one's start, or name a shape of its own.");
}

/// C3 AD15: a Morph node's own fill and stroke clips apply over its style once it has ended
/// (morph_bake.h), so each starts at or after the solved end of its interval: inside it the
/// style is the morph's at every progress, as Manim's Transform writes it on every frame, and a
/// clip held from before would stand over it. False, with MORPH_PAINT_DURING for each clip
/// that starts before; true where the package holds no solved intervals to tell by (the
/// build decides it after the solve, in plan_morphs). The interval's end, not the end of the
/// progress's own clips, which a lagged member's may come before.
bool paint_after_end(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition& comp = *pkg.composition();
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  if (solved == nullptr || comp.tracks() == nullptr || comp.nodes() == nullptr) return true;
  bool ok = true;
  for (const S::Track* tr : *comp.tracks()) {
    if (!is_morph_style(tr->property()) || !tr->clips() || tr->node() >= comp.nodes()->size()) continue;
    const S::Morph* m = morph_of(*comp.nodes()->Get(tr->node()));
    if (m == nullptr || m->interval() >= solved->size()) continue;
    const std::int64_t end = solved->Get(m->interval())->end();
    for (std::uint32_t c = 0; c < tr->clips()->size(); ++c) {
      const S::Clip& clip = *tr->clips()->Get(c);
      if (clip.interval() >= solved->size() || solved->Get(clip.interval())->start() >= end) continue;
      const PropertyInfo* info = property_info(tr->property());
      ir::Diagnostic& diag = d.add(
          ir::code("MORPH_PAINT_DURING"),
          name_of(comp, tr->node()) + ": its " + std::string(info ? info->name : "paint") + " clip " +
              std::to_string(c) + " starts at frame " + std::to_string(solved->Get(clip.interval())->start()) +
              ", before its morph ends at frame " + std::to_string(end) +
              ". Until then its fill and stroke are the morph's at its progress; start the clip at or after "
              "the morph's end, or paint the morph's endpoints.");
      diag.node_id = comp.nodes()->Get(tr->node())->id();
      if (const auto* p = clip.provenance()) {
        if (p->file()) diag.file = p->file()->str();
        diag.line = p->line();
      }
      ok = false;
    }
  }
  return ok;
}

/// BAKE_INPUT_UNAVAILABLE for each track of a Morph's fill or stroke that holds a Spring (C3
/// AD15): springs bake before morphs, and the spring would start from the morph's style, the
/// bake's. One check for the build and for a built package (check_morphs runs in both).
bool no_spring_on_morph_paint(const S::Composition& comp, ir::Diagnostics& d) {
  if (comp.tracks() == nullptr) return true;
  bool ok = true;
  for (std::uint32_t t = 0; t < comp.tracks()->size(); ++t) {
    const S::Track& tr = *comp.tracks()->Get(t);
    if (!is_morph_style(tr.property()) || !tr.clips() || tr.node() >= comp.nodes()->size() ||
        !morph_of(*comp.nodes()->Get(tr.node())))
      continue;
    for (std::uint32_t c = 0; c < tr.clips()->size(); ++c) {
      const S::Clip& clip = *tr.clips()->Get(c);
      if (clip.content_type() != S::ClipContent::Spring) continue;
      const PropertyInfo* info = property_info(tr.property());
      ir::Diagnostic& diag =
          d.add(ir::code("BAKE_INPUT_UNAVAILABLE"),
                "track " + std::to_string(t) + ", clip " + std::to_string(c) + ": the Spring on " +
                    name_of(comp, tr.node()) + "'s " + std::string(info ? info->name : "property") +
                    " starts from that Morph's style, the bake's; springs are baked before morphs, so it cannot "
                    "start from it");
      diag.node_id = comp.nodes()->Get(tr.node())->id();
      if (const auto* p = clip.provenance()) {
        if (p->file()) diag.file = p->file()->str();
        diag.line = p->line();
      }
      ok = false;
      break;  // one per track, as the spring check before morphs reports
    }
  }
  return ok;
}

/// EXPR_READ_CYCLE, naming them, for morphs that name one another as source or target round a
/// cycle (or one that names itself): none of them has a shape before another is baked. The held
/// rule leaves such a cycle only among morphs of zero length at one instant, which plan_morphs
/// refuses at build; this refuses it on a package that carries their bakes. A walk over the
/// endpoint edges, iterative (a chain may be long); one diagnostic, for the first cycle met.
bool no_endpoint_cycle(const S::Composition& comp, std::span<const std::uint32_t> morphs, ir::Diagnostics& d) {
  const auto* nodes = comp.nodes();
  const std::uint32_t count = nodes->size();
  std::vector<std::uint8_t> state(count, 0);  // 0 not met, 1 on the walk, 2 done
  for (std::uint32_t start : morphs) {
    if (state[start]) continue;
    std::vector<std::pair<std::uint32_t, int>> walk{{start, 0}};  // a morph, and its next endpoint
    state[start] = 1;
    while (!walk.empty()) {
      const std::uint32_t x = walk.back().first;
      const int k = walk.back().second++;
      if (k == 2) {
        state[x] = 2;
        walk.pop_back();
        continue;
      }
      const S::Morph& m = *morph_of(*nodes->Get(x));
      const std::uint32_t y = k == 0 ? m.source() : m.target();
      if (y >= count || !morph_of(*nodes->Get(y)) || state[y] == 2) continue;
      if (state[y] == 0) {
        state[y] = 1;
        walk.push_back({y, 0});
        continue;
      }
      std::vector<std::uint32_t> cycle;  // y is on the walk: from it to x
      for (auto it = walk.rbegin(); it != walk.rend(); ++it) {
        cycle.push_back(it->first);
        if (it->first == y) break;
      }
      std::sort(cycle.begin(), cycle.end());
      std::string names;
      for (std::uint32_t n : cycle) names += (names.empty() ? "" : ", ") + name_of(comp, n);
      return report(d, ir::code("EXPR_READ_CYCLE"), comp, cycle.front(),
                    cycle.size() == 1
                        ? names + ": its morph's source or target is the morph itself, which has no shape before "
                                  "it is baked"
                        : "these morphs name one another as source or target in a cycle, so none of them has a "
                          "shape to start from: " + names);
    }
  }
  return true;
}

/// Calls `visit(expression)` for every ExprGraph node a clip's content names (kNone where a
/// tween has no rate).
template <class F>
void each_clip_root(const S::Clip& clip, F&& visit) {
  auto ref = [&](const S::ExprRef* r) {
    if (r && r->outputs())
      for (std::uint32_t o : *r->outputs()) visit(o);
  };
  auto value = [&](S::Value type, const void* v) {
    if (type == S::Value::ExprRef) ref(static_cast<const S::ExprRef*>(v));
  };
  if (const S::Tween* tw = clip.content_as_Tween()) {
    value(tw->from_type(), tw->from());
    value(tw->to_type(), tw->to());
    visit(tw->rate());
  } else if (const S::ExprClip* ec = clip.content_as_ExprClip()) {
    ref(ec->value());
  } else if (const S::Spring* sp = clip.content_as_Spring()) {
    value(sp->target_type(), sp->target());
  } else if (const S::ProgressClip* pc = clip.content_as_ProgressClip()) {
    ref(pc->value());
  } else if (const S::WarpClip* wc = clip.content_as_WarpClip()) {
    ref(wc->map());
  }
}

/// The parts of a node's evaluated state a morph's bake holds: an endpoint's points and style,
/// and the transform that places it or the morph's parent.
/// A held morph read as an endpoint (C3 AD15) draws its points and style at its progress: that
/// is a part of what the bake holds too.
enum : std::uint8_t { kPartTransform = 1, kPartPoints = 2, kPartStyle = 4, kPartProgress = 8 };
/// The part a property's value goes into; 0 for a property no bake holds (opacity, visibility,
/// paint order, a tracker's value, an inherited stroke scale, the 3D material).
std::uint8_t part_of(S::PropertyId p) {
  switch (p) {
    case S::PropertyId::Translation:
    case S::PropertyId::Rotation:
    case S::PropertyId::Angle:
    case S::PropertyId::Scale:
    case S::PropertyId::Choice: return kPartTransform;  // Choice: a glyph's item, its placement and outline
    case S::PropertyId::TrimStart:
    case S::PropertyId::TrimEnd:
    case S::PropertyId::DashOffset:
    case S::PropertyId::Geometry: return kPartPoints;  // Geometry: a warp's map
    case S::PropertyId::FillColor:
    case S::PropertyId::FillOpacity:
    case S::PropertyId::StrokeColor:
    case S::PropertyId::StrokeOpacity:
    case S::PropertyId::StrokeWidth: return kPartStyle;
    case S::PropertyId::MorphProgress: return kPartProgress;  // a morph's points and style, held
    default: return 0;
  }
}

/// Calls `visit(node, part, expression)` for every ExprGraph node named by a value that goes
/// into a part of a node (part_of): a property's base value, a clip on its track, and for the
/// points an expression of the node's geometry.
template <class F>
void each_part_root(const S::Composition& comp, F&& visit) {
  const auto* nodes = comp.nodes();
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const S::Node& n = *nodes->Get(i);
    if (const auto* props = n.properties())
      for (const S::Property* p : *props)
        if (const std::uint8_t part = part_of(p->id()); part && p->value_type() == S::Value::ExprRef)
          if (const auto* outputs = static_cast<const S::ExprRef*>(p->value())->outputs())
            for (std::uint32_t o : *outputs) visit(i, part, o);
    if (const S::Path2D* path = n.kind_as_Path2D()) {
      if (const S::ParametricCurve* c = path->source_as_ParametricCurve()) {
        for (std::uint32_t o : {c->x(), c->y(), c->z()}) visit(i, kPartPoints, o);
      } else if (const S::ExprPath* e = path->source_as_ExprPath(); e && e->points() && e->points()->outputs()) {
        for (std::uint32_t o : *e->points()->outputs()) visit(i, kPartPoints, o);
      }
    }
  }
  if (const auto* tracks = comp.tracks())
    for (const S::Track* tr : *tracks) {
      const std::uint32_t i = tr->node();
      const std::uint8_t part = part_of(tr->property());
      if (i >= nodes->size() || !tr->clips() || !part) continue;
      for (const S::Clip* clip : *tr->clips()) each_clip_root(*clip, [&](std::uint32_t o) { visit(i, part, o); });
    }
}

/// Per node, the parts (a mask) a runtime input reaches: through a value that goes into the
/// part, or through what that value reads, since a read carries the binding times of what it
/// reads, by channel (reads.h). Nothing when the expression graph or a read is malformed:
/// validate_expressions reports that.
struct RuntimeParts {
  std::vector<std::uint8_t> parts;
  Graph graph;
  std::vector<NodeFacts> facts;  // through reads
};
std::optional<RuntimeParts> parts_with_runtime_input(const S::ScenePackage& pkg, const S::Composition& comp) {
  RuntimeParts out;
  out.graph = from_schema(comp.expr());
  std::string error;
  const std::vector<NodeFacts> own =
      validate(out.graph, pkg.runtime_inputs() ? pkg.runtime_inputs()->size() : 0, error);
  if (own.empty() && !out.graph.nodes.empty()) return std::nullopt;
  ir::Diagnostics unreported;
  auto facts = facts_through_reads(pkg, out.graph, own, unreported);
  if (!facts) return std::nullopt;
  out.facts = std::move(*facts);
  out.parts.assign(comp.nodes()->size(), 0);
  each_part_root(comp, [&](std::uint32_t node, std::uint8_t part, std::uint32_t o) {
    // Not kNone, and in range (validate_expressions' to report otherwise).
    if (o < out.facts.size() && out.facts[o].has_runtime_input) out.parts[node] |= part;
  });
  return out;
}

/// The name of the first runtime input that an expression of node `x`'s linear part (Scale,
/// Angle, Rotation: what changes a stretch, not Translation) names itself, not through a read.
std::optional<std::string> linear_input(const S::ScenePackage& pkg, const S::Composition& comp, const Graph& g,
                                        std::uint32_t x) {
  auto linear = [](S::PropertyId p) {
    return p == S::PropertyId::Scale || p == S::PropertyId::Angle || p == S::PropertyId::Rotation;
  };
  std::optional<std::string> out;
  auto search = [&](std::uint32_t root) {
    if (out || root >= g.nodes.size()) return;
    std::vector<std::uint32_t> stack{root};
    std::vector<char> seen(g.nodes.size(), 0);
    while (!stack.empty()) {
      const std::uint32_t e = stack.back();
      stack.pop_back();
      if (seen[e]) continue;
      seen[e] = 1;
      if (g.nodes[e].op == ExprOp::RuntimeInput) {
        const std::uint32_t slot = g.nodes[e].index;
        if (slot < pkg.runtime_inputs()->size() && pkg.runtime_inputs()->Get(slot)->name())
          out = pkg.runtime_inputs()->Get(slot)->name()->str();
        return;
      }
      for (std::uint32_t o : g.nodes[e].operands()) stack.push_back(o);
    }
  };
  if (const auto* props = comp.nodes()->Get(x)->properties())
    for (const S::Property* p : *props)
      if (linear(p->id()) && p->value_type() == S::Value::ExprRef)
        if (const auto* outputs = static_cast<const S::ExprRef*>(p->value())->outputs())
          for (std::uint32_t o : *outputs) search(o);
  if (const auto* tracks = comp.tracks())
    for (const S::Track* tr : *tracks)
      if (tr->node() == x && linear(tr->property()) && tr->clips())
        for (const S::Clip* clip : *tr->clips()) each_clip_root(*clip, search);
  return out;
}

/// Each node's children. Parents precede children (facts_through_reads checks it).
std::vector<std::vector<std::uint32_t>> children_of(const S::Composition& comp) {
  const std::uint32_t count = comp.nodes()->size();
  std::vector<std::vector<std::uint32_t>> out(count);
  for (std::uint32_t i = 0; i < count; ++i)
    if (const std::int32_t parent = comp.nodes()->Get(i)->parent(); parent >= 0 && std::uint32_t(parent) < i)
      out[std::size_t(parent)].push_back(i);
  return out;
}
/// Appends what a read targets: its node, and for a box read every node under it.
void add_targets(const S::Read& read, std::span<const std::vector<std::uint32_t>> children,
                 std::vector<std::uint32_t>& out) {
  const std::size_t first = out.size();
  out.push_back(read.node());
  if (read.channel() != S::ReadChannel::AnchorBox && read.channel() != S::ReadChannel::PointsBox) return;
  for (std::size_t at = first; at < out.size(); ++at)
    for (std::uint32_t child : children[out[at]]) out.push_back(child);
}

/// The instant and state a sample is taken in, on the frame grid. The default is every
/// instant: for a package not solved yet, and for a reader that has no instant of its own.
struct Instant {
  std::int64_t frame = std::numeric_limits<std::int64_t>::max();
  bool steps = true;  // with the steps at `frame` applied (state 2); false, its left limit (state 1)
  bool every() const { return frame == std::numeric_limits<std::int64_t>::max(); }
};

/// Where what the bake takes of bake root `root` (bake_roots: 0 the source, 1 the target, 2 the
/// morph's parent) stops reaching up: the camera's view group (C3 AD4) for the parent and for an
/// endpoint whose points are known not to read its world transform, when it is the group or lies
/// under it, since the bake takes them in the group's coordinates (take_endpoint); kWorldFrame,
/// its whole chain, otherwise. Points known to be an endpoint's own: a path resource, a sampled
/// function, an expression path, a morph's bake, text, an equation, a glyph (static_path.cpp's
/// Geometry case: of the world transform, only a curve's sampling reads it). A curve's sampling
/// follows its drawn stretch, the camera's included (scene.cpp run_geometry, the view group's
/// named exception), and a source not listed may too. (A curve is what reads.h point_frames
/// places at kWorldFrame; the list is that classification's complement, closed against a source
/// appended to PathSource.)
/// A root or a parent the package does not hold: kWorldFrame, for the caller's own check to report.
std::uint32_t bake_stop(const S::Composition& comp, std::uint32_t root, std::size_t k) {
  const std::uint32_t g = comp.view_group();
  const std::uint32_t count = comp.nodes() ? comp.nodes()->size() : 0;
  if (g == kWorldFrame || root >= count) return kWorldFrame;
  bool under = false;
  // Bounded: parents precede their children (a parent not lower than its child ends the walk;
  // facts_through_reads refuses it).
  for (std::int64_t x = root; x >= 0 && x < std::int64_t(count) && !under;) {
    under = std::uint32_t(x) == g;
    const std::int32_t p = comp.nodes()->Get(std::uint32_t(x))->parent();
    x = p < x ? p : -1;
  }
  if (!under) return kWorldFrame;
  if (k >= 2) return g;
  const S::Node& n = *comp.nodes()->Get(root);
  if (n.kind_as_Text() || n.kind_as_Equation() || n.kind_as_Glyph()) return g;
  const S::Path2D* path = n.kind_as_Path2D();
  if (!path) return kWorldFrame;
  switch (path->source_type()) {
    case S::PathSource::PathResource:
    case S::PathSource::SampledCurve:
    case S::PathSource::ExprPath:
    case S::PathSource::Morph: return g;
    case S::PathSource::LatticeLines:  // drawn from the view group's world (its levels and window), as a curve's sampling is; unreachable while scene.cpp refuses a lattice endpoint (C3 V7)
    case S::PathSource::StepTrail:  // unreachable while check_morphs refuses a trail endpoint (MORPH_ENDPOINT; C3 V7)
    case S::PathSource::PathChoice:  // unreachable while validation refuses a redraw slot (validate.cpp; C3's redraw floor)
    default:
      static_assert(S::PathSource::MAX == S::PathSource::PathChoice, "bake_stop: a new PathSource member");
      return kWorldFrame;
  }
}

/// What a node's evaluated state depends on at an instant and state: the nodes a walk over
/// (node, instant, state) visits, by the rules below. They may count more than evaluation
/// reads, never less.
///
/// - A node depends on its parent, and on what the reads in its base values and in its
///   geometry's expressions target, in the same state.
/// - A clip on one of its tracks counts when it can give the value there: it starts before
///   the instant, or at it with the steps applied (in the left limit of its start a clip is
///   absent); and it is not a released clip that ended before the instant, which holds
///   nothing. A clip that starts later counts for nothing.
/// - A clip that counts brings the targets of its reads that are not captured in the same
///   state, and at its end where it has ended (its held end value was computed there);
///   the targets of its captured reads at its start with the steps applied, which is when
///   they are taken, so that what the target comes to depend on later is not followed; the
///   base values' targets at its start (the value it may start from); and for a warp the node
///   itself at its start (the points it captures).
/// - A box read targets every node under its node. A read in a frame (Read.frame) brings a
///   target's ancestors only up to below the frame (reads.h read_targets), and a target that
///   is its own frame nothing of what places it (reads.h places). A warp's placement is
///   followed at its start only, in its embedding (reads.h warp_frames).
///
/// Asked about every instant, a node depends on all it reaches (reads.h NodeReach).
class SampleReach {
 public:
  static std::optional<SampleReach> of(const S::ScenePackage& pkg, ir::Diagnostics& d) {
    SampleReach out;
    // Every edge at every instant, and the checks that make the walks below safe: the
    // expressions, the read entries and Read leaves, and parent order.
    auto all = NodeReach::of(pkg, d);
    if (!all) return std::nullopt;
    out.all_ = std::move(*all);
    const S::Composition* comp = pkg.composition();
    const auto* reads = comp ? comp->reads() : nullptr;
    const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
    // Without reads a node depends on its ancestors at every instant; not solved (a wire
    // form), no clip has an instant.
    if (comp != nullptr && comp->nodes() != nullptr)
      for (const S::Node* n : *comp->nodes()) out.parents_.push_back(n->parent());
    if (reads == nullptr || reads->size() == 0 || solved == nullptr || comp->nodes() == nullptr) return out;

    const auto* nodes = comp->nodes();
    const std::uint32_t count = nodes->size();
    const Graph graph = from_schema(comp->expr());
    const auto children = children_of(*comp);
    // A warp's start brings its placement in its embedding; where no read names a frame,
    // its whole chain, as it did before frames (a frameless package's reach is unchanged).
    const bool framed = std::any_of(reads->begin(), reads->end(), [](const S::Read* r) { return r->frame() != kWorldFrame; });
    const std::vector<std::uint32_t> placed = point_frames(*comp, false);
    // Under the view group a warp captures below it (warp_frames) whether or not a read names a
    // frame: the evaluator takes it there (captures.cpp embedding_frame).
    std::vector<std::uint32_t> warped = point_frames(*comp);
    if (!framed)
      for (std::uint32_t& f : warped)
        if (f != comp->view_group() || f == kWorldFrame) f = kWorldFrame;
    out.nodes_.resize(count);
    std::vector<std::uint32_t> stamp(graph.nodes.size(), 0), stack;
    std::uint32_t mark = 0;
    // The targets of the reads under the roots in `stack`, each with the frame its
    // ancestors stop at (reads.h read_targets): captured ones into `captured`.
    auto targets = [&](std::vector<ReadTarget>& live, std::vector<ReadTarget>& captured) {
      ++mark;
      while (!stack.empty()) {
        const std::uint32_t x = stack.back();
        stack.pop_back();
        if (x >= graph.nodes.size() || stamp[x] == mark) continue;
        stamp[x] = mark;
        const ExprNode& n = graph.nodes[x];
        if (n.op == ExprOp::Read) {
          const S::Read& e = *reads->Get(n.index);
          read_targets(*comp, e, children, placed, e.captured() ? captured : live);
        }
        for (std::uint32_t o : n.operands()) stack.push_back(o);
      }
      for (auto* v : {&live, &captured}) {
        std::sort(v->begin(), v->end());
        v->erase(std::unique(v->begin(), v->end()), v->end());
      }
    };
    for (std::uint32_t i = 0; i < count; ++i) {
      const S::Node& n = *nodes->Get(i);
      Node& node = out.nodes_[i];
      node.parent = n.parent();
      node.warp_frame = warped[i];
      auto values = [&](bool placing) {
        if (const auto* props = n.properties())
          for (const S::Property* p : *props)
            if (p->value_type() == S::Value::ExprRef && places(p->id()) == placing)
              if (const auto* outputs = static_cast<const S::ExprRef*>(p->value())->outputs())
                stack.insert(stack.end(), outputs->begin(), outputs->end());
      };
      values(true);
      targets(node.place, node.place);
      values(false);
      if (const S::Path2D* path = n.kind_as_Path2D()) {
        if (const S::ParametricCurve* c = path->source_as_ParametricCurve()) {
          stack.insert(stack.end(), {c->x(), c->y(), c->z()});
        } else if (const S::ExprPath* e = path->source_as_ExprPath(); e && e->points() && e->points()->outputs()) {
          stack.insert(stack.end(), e->points()->outputs()->begin(), e->points()->outputs()->end());
        }
      } else if (const S::Surface* surface = n.kind_as_Surface()) {
        if (const S::ParametricSurface* ps = surface->source_as_ParametricSurface())
          stack.insert(stack.end(), {ps->x(), ps->y(), ps->z()});
      }
      // A captured read is valid in a clip only (validation refuses one here): as a live one.
      targets(node.always, node.always);
    }
    // C3 AD15: a clip on a Morph's fill or stroke that starts from the current value with the
    // base before it starts from the morph's style at the progress in force at its start.
    std::set<std::pair<std::uint32_t, std::uint32_t>> from_clip;  // (track, clip) after another clip
    if (const auto* resolved = pkg.baked()->resolved_from())
      for (const S::ResolvedFrom* r : *resolved)
        if (r->predecessor() >= 0) from_clip.insert({r->track(), r->clip()});
    if (const auto* tracks = comp->tracks())
      for (std::uint32_t t = 0; t < tracks->size(); ++t) {
        const S::Track* tr = tracks->Get(t);
        if (tr->node() >= count || !tr->clips()) continue;
        const bool paint = is_morph_style(tr->property()) && morph_of(*nodes->Get(tr->node()));
        for (std::uint32_t k = 0; k < tr->clips()->size(); ++k) {
          const S::Clip* clip = tr->clips()->Get(k);
          Clip c;
          each_clip_root(*clip, [&](std::uint32_t o) { stack.push_back(o); });
          targets(c.live, c.captured);
          c.warp = clip->content_type() == S::ClipContent::WarpClip;
          const S::Tween* tween = clip->content_as_Tween();
          c.from_style = paint && !from_clip.count({t, k}) &&
                         (clip->content_type() == S::ClipContent::ProgressClip ||
                          (tween && tween->from_type() == S::Value::FromCurrent));
          c.place = places(tr->property());
          const Node& n = out.nodes_[tr->node()];
          if (c.live.empty() && c.captured.empty() && !c.warp && !c.from_style && n.always.empty() &&
              n.place.empty())
            continue;
          if (clip->interval() < solved->size()) {
            c.start = solved->Get(clip->interval())->start();
            c.end = solved->Get(clip->interval())->end();
            c.released = clip->release();
          }  // otherwise at every instant: a span that covers them all, never released
          out.nodes_[tr->node()].clips.push_back(std::move(c));
        }
      }
    return out;
  }

  /// What `node` depends on at `at`: sorted, without `node`. Its ancestors only strictly below
  /// `stop` (an ancestor-or-self of it, or kWorldFrame), as a read in that frame reaches them,
  /// nothing of its own place where it is `stop`; what reads reach, whole. Null, with
  /// NodeReach's PACKAGE_INVALID, for a node the package does not hold: what asked is refused.
  /// Asked about every instant (an unsolved package), the whole of NodeReach's, whatever `stop`.
  const std::vector<std::uint32_t>* of(std::uint32_t node, Instant at, ir::Diagnostics& d,
                                       std::uint32_t stop = kWorldFrame) {
    if (nodes_.empty() && !at.every() && stop != kWorldFrame && node < parents_.size()) {
      // A solved package without reads: a node depends on its ancestors alone, here those
      // strictly below `stop` (none where it is `stop`).
      const State from{node, at.frame, at.steps, stop};
      if (auto it = cache_.find(from); it != cache_.end()) return &it->second;
      std::vector<std::uint32_t> out;
      for (std::int64_t p = node == stop ? -1 : parents_[node]; p >= 0 && std::uint32_t(p) != stop &&
                                                                 p < std::int64_t(parents_.size());
           p = parents_[std::size_t(p)])
        out.push_back(std::uint32_t(p));
      std::sort(out.begin(), out.end());
      return &cache_.emplace(from, std::move(out)).first->second;
    }
    if (nodes_.empty() || at.every() || node >= nodes_.size()) {
      auto it = every_.find(node);
      if (it == every_.end()) it = every_.emplace(node, all_.reached(node, d)).first;
      return it->second ? &*it->second : nullptr;
    }
    const State from{node, at.frame, at.steps, stop};
    if (auto it = cache_.find(from); it != cache_.end()) return &it->second;
    // Each state once: the walk is bounded by the states there are, and it costs what it
    // visits, nothing the size of the scene.
    std::set<State> seen{from};
    std::vector<State> pending{from};
    std::vector<std::uint32_t> out;  // the node of each state visited
    auto visit = [&](ReadTarget x, std::int64_t frame, bool steps) {
      if (!seen.insert({x.node, frame, steps, x.frame}).second) return;
      pending.push_back({x.node, frame, steps, x.frame});
      out.push_back(x.node);
    };
    while (!pending.empty()) {
      const auto [m, frame, steps, stop] = pending.back();
      pending.pop_back();
      const Node& n = nodes_[m];
      // Its ancestors strictly below the frame a read in a frame stops them at.
      if (n.parent >= 0 && m != stop && std::uint32_t(n.parent) != stop)
        visit({std::uint32_t(n.parent), stop}, frame, steps);
      const bool placed = m != stop;  // a node in its own frame: nothing of its place
      for (const ReadTarget& x : n.always) visit(x, frame, steps);
      if (placed)
        for (const ReadTarget& x : n.place) visit(x, frame, steps);
      for (const Clip& c : n.clips) {
        if (!(c.start < frame || (c.start == frame && steps))) continue;  // not started
        if (c.released && c.end < frame) continue;                        // over, and holds nothing
        if (c.place && !placed) continue;
        for (const ReadTarget& x : c.live) {
          visit(x, frame, steps);
          if (c.end < frame) visit(x, c.end, true);
        }
        for (const ReadTarget& x : c.captured) visit(x, c.start, true);
        for (const ReadTarget& x : n.always) visit(x, c.start, true);
        if (placed)
          for (const ReadTarget& x : n.place) visit(x, c.start, true);
        if (c.warp) visit({m, n.warp_frame}, c.start, true);  // its placement in its embedding
        // The morph's style at its progress at the clip's start: what its progress depends on
        // there, with the steps applied (as what a capture reads; C3 AD15). The node in the
        // frame this state stops at, so the edge adds nothing a read in a frame cuts.
        if (c.from_style) visit({m, stop}, c.start, true);
      }
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    out.erase(std::remove(out.begin(), out.end(), node), out.end());
    return &cache_.emplace(from, std::move(out)).first->second;
  }

 private:
  struct Clip {
    // The solved span, in frames.
    std::int64_t start = std::numeric_limits<std::int64_t>::min();
    std::int64_t end = std::numeric_limits<std::int64_t>::max();
    bool released = false, warp = false;
    bool from_style = false;  // starts from a Morph's style at the progress then (C3 AD15)
    bool place = false;  // on a property that places the node (reads.h places)
    std::vector<ReadTarget> live, captured;  // what its reads target: sorted, unique
  };
  struct Node {
    std::int32_t parent = -1;
    std::vector<ReadTarget> always;  // the targets of its base values' and geometry's reads
    std::vector<ReadTarget> place;   // those of its placing base values' (reads.h places)
    std::uint32_t warp_frame = kOwnPoints;  // where a warp's start captures its points (reads.h point_frames)
    std::vector<Clip> clips;            // those that bring a dependency
  };
  using State = std::tuple<std::uint32_t, std::int64_t, bool, std::uint32_t>;  // node, frame, steps applied, stop

  NodeReach all_;
  std::vector<std::int32_t> parents_;  // each node's, for a package without reads
  std::vector<Node> nodes_;  // empty: every query is about every instant, or the package has no reads
  std::map<std::uint32_t, std::optional<std::vector<std::uint32_t>>> every_;
  std::map<State, std::vector<std::uint32_t>> cache_;
};

/// RUNTIME_INPUT_IN_BAKED_SINK for each morph whose bake holds a value a runtime input reaches
/// (root I1): the points or the style of its source or target (a held morph's progress among
/// them, C3 AD15), or a transform that places one of them or the morph's parent (the node's
/// own and its ancestors'). A runtime input elsewhere on those nodes is not baked, nor in a
/// morph's own progress where no other morph names it.
bool check_binding_times(const S::ScenePackage& pkg, const S::Composition& comp,
                         std::span<const std::uint32_t> morphs, ir::Diagnostics& d) {
  if (!pkg.runtime_inputs() || pkg.runtime_inputs()->size() == 0 || morphs.empty()) return true;
  // A package whose expressions or reads do not validate is validate_expressions' to refuse,
  // after this stage: nothing is said of it here.
  const std::optional<RuntimeParts> runtime = parts_with_runtime_input(pkg, comp);
  if (!runtime) return true;
  const std::vector<std::uint8_t>* parts = &runtime->parts;
  bool ok = true;
  const std::uint32_t group = comp.view_group();
  for (std::uint32_t node : morphs) {
    const auto roots = bake_roots(comp, node);
    bool found = false;
    for (std::size_t k = 0; k < roots.size() && !found; ++k) {
      // An endpoint's points, style and transform; of every node above it, and of the
      // morph's parent, the transform.
      // A morph endpoint, held at its end (C3 AD15), is its points and style at its progress;
      // any other node's progress (a plain path may carry one) is not read.
      const bool held_morph = k < 2 && roots[k] >= 0 && morph_of(*comp.nodes()->Get(std::uint32_t(roots[k])));
      std::uint8_t held = k < 2 ? kPartPoints | kPartStyle | kPartTransform : kPartTransform;
      if (held_morph) held |= kPartProgress;
      const bool stop = roots[k] >= 0 && bake_stop(comp, std::uint32_t(roots[k]), k) != kWorldFrame;
      bool past_group = false;  // at the view group or above it
      for (std::int64_t x = roots[k]; x >= 0 && !found; x = comp.nodes()->Get(std::uint32_t(x))->parent()) {
        if (std::uint32_t(x) == group) {
          if (stop) break;  // the camera's transform is not baked
          past_group = true;
        }
        const std::uint8_t hit = (*parts)[std::size_t(x)] & held;
        held = kPartTransform;
        if (!hit) continue;
        // Nothing below the camera reaches the endpoint, which is a ParametricCurve whose own
        // function is constant: what the input reaches is its sampling, at the scale the camera
        // gives it, and the same function sampled at build has points of its own.
        if (past_group && k < 2) {
          const S::Path2D* path = comp.nodes()->Get(std::uint32_t(roots[k]))->kind_as_Path2D();
          const S::ParametricCurve* c = path ? path->source_as_ParametricCurve() : nullptr;
          // Constant, and of nothing but itself: a function reading another node is not one the
          // SDK samples at construction (functions.py), so the remedy would not hold for it.
          auto fixed = [&](std::uint32_t o) {
            if (o >= runtime->facts.size()) return false;
            const NodeFacts& f = runtime->facts[o];
            return !f.has_time && !f.has_runtime_input && !f.has_read;
          };
          const std::optional<std::string> input =
              c && c->z() == kNone && fixed(c->x()) && fixed(c->y())
                  ? linear_input(pkg, comp, runtime->graph, std::uint32_t(x))
                  : std::nullopt;
          if (input) {
            ok = report(d, ir::code("RUNTIME_INPUT_IN_BAKED_SINK"), comp, node,
                        name_of(comp, node) + ": a Morph is baked at build, but its " + kRootNames[k] + " " +
                            name_of(comp, std::uint32_t(roots[k])) + ", a ParametricCurve under the camera's group " +
                            name_of(comp, group) + ", is sampled at the scale the camera's transform gives it, and " +
                            "runtime input '" + *input + "' enters that transform. Morph the same function sampled at " +
                            "build (a SampledCurve) in its place: its points do not follow the camera's transform.");
            found = true;
            continue;
          }
        }
        const char* what = hit & kPartPoints     ? "points"
                           : hit & kPartStyle    ? "style"
                           : hit & kPartProgress ? "progress (a held morph's points and style)"
                                                 : "transform";
        const std::string where =
            x == roots[k] ? std::string("'s ") + what + " depend"
                          : ", under " + name_of(comp, std::uint32_t(x)) + " whose transform depends,";
        ok = report(d, ir::code("RUNTIME_INPUT_IN_BAKED_SINK"), comp, node,
                    name_of(comp, node) + ": a Morph is baked at build, but its " + kRootNames[k] + " " +
                        name_of(comp, std::uint32_t(roots[k])) + where + " on a runtime input. Make the points, " +
                        "style and transform it morphs " + (k == 0 ? "from" : k == 1 ? "to" : "in") +
                        " independent of the runtime input.");
        found = true;  // one diagnostic per morph
      }
    }
  }
  return ok;
}

}  // namespace

// ---------------------------------------------------------------- validation

bool check_morphs(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const auto* bakes = pkg.baked() ? pkg.baked()->morphs() : nullptr;
  if (nodes == nullptr) {
    if (bakes && bakes->size()) d.add(ir::code("PACKAGE_INVALID"), "Baked.morphs names nodes of a package that has none");
    return !(bakes && bakes->size());
  }
  const std::uint32_t count = nodes->size();
  const std::uint32_t intervals =
      comp->timing() && comp->timing()->intervals() ? comp->timing()->intervals()->size() : 0;
  std::optional<std::vector<char>> glyph_parents;  // C3 AD9: nodes their Glyph children draw
  auto glyph_parent = [&](std::uint32_t node) {
    if (!glyph_parents) {
      glyph_parents.emplace(count, 0);
      for (std::uint32_t i = 0; i < count; ++i) {
        const S::Node& n = *nodes->Get(i);
        if (n.kind_type() == S::NodeKind::Glyph && n.parent() >= 0 && std::uint32_t(n.parent()) < count)
          (*glyph_parents)[std::uint32_t(n.parent())] = 1;
      }
    }
    return (*glyph_parents)[node] != 0;
  };
  bool ok = true;
  const std::vector<std::uint32_t> morphs = morph_nodes(*comp);
  for (std::uint32_t i : morphs) {
    const S::Morph& m = *morph_of(*nodes->Get(i));
    // Messages are built only for what is refused: this runs at every evaluator's creation.
    auto bad = [&](const std::string& why) { return invalid(d, *comp, i, name_of(*comp, i) + ": its morph's " + why); };
    if (m.rule() != S::MorphRule::Manim && m.rule() != S::MorphRule::Topology)
      ok = bad("rule is not one the schema declares") && ok;
    if (!std::isfinite(m.path_arc())) ok = bad("path arc is not finite") && ok;
    if (m.interval() >= intervals) ok = bad("interval " + std::to_string(m.interval()) + " does not exist") && ok;
    const std::uint32_t ends[2] = {m.source(), m.target()};
    for (std::size_t k = 0; k < 2; ++k) {
      if (ends[k] >= count) {
        ok = bad(std::string(kRootNames[k]) + ", node " + std::to_string(ends[k]) + ", does not exist") && ok;
        continue;
      }
      const S::Node& e = *nodes->Get(ends[k]);
      const S::NodeKind kind = e.kind_type();
      auto what = [&] { return std::string(kRootNames[k]) + " " + name_of(*comp, ends[k]) + " is "; };
      if (morph_of(e)) {  // a morph held at its end (C3 AD15), where the package is solved
        ok = held_endpoint(pkg, i, k, d) && ok;
      } else if (const S::Path2D* path = e.kind_as_Path2D(); path && path->source_type() == S::PathSource::StepTrail) {
        // C3 V7 (the design's ruling): not a morph endpoint yet; an author can write Transform(trail,
        // x), so it takes the author's code, not PACKAGE_INVALID.
        ok = report(d, ir::code("MORPH_ENDPOINT"), *comp, i,
                    name_of(*comp, i) + ": its morph's " + what() +
                        "a StepTrail (a traced path), whose points are a range of its history at each "
                        "instant, not a shape a morph can take; morph a shape that copies the trail's points, or "
                        "fade the trail out and another shape in") &&
             ok;
      } else if (kind != S::NodeKind::Path2D && kind != S::NodeKind::Text && kind != S::NodeKind::Equation &&
               kind != S::NodeKind::Glyph)
        ok = bad(what() + "a " + std::string(S::EnumNameNodeKind(kind)) + ", which has no control points to morph") &&
             ok;
      else if ((kind == S::NodeKind::Text || kind == S::NodeKind::Equation) && glyph_parent(ends[k]))
        ok = bad(what() + "a " + std::string(S::EnumNameNodeKind(kind)) +
                 " drawn by its Glyph children, which has no control points of its own; morph the glyphs") &&
             ok;
    }
  }
  ok = no_endpoint_cycle(*comp, morphs, d) && ok;
  // Baked.morphs (absent in the wire form): one bake per Morph node, sorted by node, which is
  // how prepare_morph finds a node's.
  if (bakes)
    for (std::uint32_t k = 0; k < bakes->size(); ++k) {
      const S::MorphBake& b = *bakes->Get(k);
      const std::string at = "Baked.morphs[" + std::to_string(k) + "]";
      if (b.node() >= count || !morph_of(*nodes->Get(b.node()))) {
        d.add(ir::code("PACKAGE_INVALID"), at + ": node " + std::to_string(b.node()) + " is not a Morph");
        ok = false;
      } else if (k > 0 && bakes->Get(k - 1)->node() >= b.node()) {
        ok = invalid(d, *comp, b.node(), at + " is out of order or repeated; morph bakes are sorted by node, one each") && ok;
      } else if (b.data() == nullptr) {
        ok = invalid(d, *comp, b.node(), at + " names no resource") && ok;
      }
    }
  if (!morphs.empty()) {
    ok = paint_after_end(pkg, d) && ok;
    ok = no_spring_on_morph_paint(*comp, d) && ok;
  }
  if (!ok) return false;
  return check_binding_times(pkg, *comp, morphs, d);
}

// ---------------------------------------------------------------- springs and morphs

bool check_springs_before_morphs(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const auto* tracks = comp ? comp->tracks() : nullptr;
  const auto* reads = comp ? comp->reads() : nullptr;
  if (nodes == nullptr || tracks == nullptr) return true;
  const std::uint32_t count = nodes->size();
  std::vector<char> is_morph(count, 0);
  bool any = false;
  for (std::uint32_t i = 0; i < count; ++i) any = (is_morph[i] = morph_of(*nodes->Get(i)) != nullptr) || any;
  if (!any) return true;
  const bool any_reads = reads != nullptr && reads->size() != 0;

  // What reaches what at any instant, made for the first spring track that has an
  // expression. A package whose expressions or reads do not validate is
  // validate_expressions' to refuse: nothing is said of it here.
  std::optional<NodeReach> reach;
  std::optional<Graph> graph;
  std::vector<std::vector<std::uint32_t>> children;
  std::vector<std::uint32_t> roots, targets;
  bool ok = true;
  for (std::uint32_t t = 0; t < tracks->size(); ++t) {
    const S::Track& tr = *tracks->Get(t);
    if (!tr.clips() || tr.node() >= count) continue;
    std::int64_t spring = -1;
    for (std::uint32_t c = 0; c < tr.clips()->size() && spring < 0; ++c)
      if (tr.clips()->Get(c)->content_type() == S::ClipContent::Spring) spring = c;
    if (spring < 0) continue;
    auto locate = [&](ir::Diagnostic& diag) {
      diag.node_id = nodes->Get(tr.node())->id();
      if (const auto* p = tr.clips()->Get(std::uint32_t(spring))->provenance()) {
        if (p->file()) diag.file = p->file()->str();
        diag.line = p->line();
      }
    };
    if (!any_reads || (is_morph[tr.node()] && is_morph_style(tr.property())))  // that: check_morphs'
      continue;
    roots.clear();
    for (const S::Clip* clip : *tr.clips()) each_clip_root(*clip, [&](std::uint32_t o) { roots.push_back(o); });
    if (const auto* props = nodes->Get(tr.node())->properties())
      for (const S::Property* p : *props)
        if (p->id() == tr.property() && p->value_type() == S::Value::ExprRef)
          if (const auto* outputs = static_cast<const S::ExprRef*>(p->value())->outputs())
            roots.insert(roots.end(), outputs->begin(), outputs->end());
    if (roots.empty()) continue;
    if (!reach) {
      ir::Diagnostics unreported;
      reach = NodeReach::of(pkg, unreported);
      if (!reach) return true;
      graph = from_schema(comp->expr());
      children = children_of(*comp);
    }
    targets.clear();
    for (std::uint32_t r : reads_of(*graph, roots)) add_targets(*reads->Get(r), children, targets);
    std::int64_t read = -1, morph = -1;  // the first node read that is a morph or depends on one
    for (std::size_t k = 0; k < targets.size() && morph < 0; ++k) {
      const std::uint32_t x = targets[k];
      if (is_morph[x]) {
        read = morph = x;
        break;
      }
      const auto reached = reach->reached(x, d);
      if (!reached) return false;
      const auto hit = std::find_if(reached->begin(), reached->end(), [&](std::uint32_t y) { return is_morph[y] != 0; });
      if (hit == reached->end()) continue;
      read = x;
      morph = *hit;
    }
    if (morph < 0) continue;
    const PropertyInfo* info = property_info(tr.property());
    ir::Diagnostic& diag = d.add(
        ir::code("BAKE_INPUT_UNAVAILABLE"),
        "track " + std::to_string(t) + ", clip " + std::to_string(spring) + ": the Spring on " +
            name_of(*comp, tr.node()) + "'s " + std::string(info ? info->name : "property") + " reads " +
            name_of(*comp, std::uint32_t(read)) +
            (read == morph ? ", a Morph" : ", which depends on " + name_of(*comp, std::uint32_t(morph)) + ", a Morph") +
            "; springs are baked before morphs, so the spring cannot read it");
    locate(diag);
    ok = false;
  }
  return ok;
}

// ---------------------------------------------------------------- the bake order

std::optional<std::vector<std::vector<std::uint32_t>>> plan_morphs(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  std::vector<std::vector<std::uint32_t>> levels;
  const S::Composition* comp = pkg.composition();
  if (comp == nullptr || comp->nodes() == nullptr) return levels;
  const auto* nodes = comp->nodes();
  const std::uint32_t count = nodes->size();
  const std::vector<std::uint32_t> morphs = morph_nodes(*comp);
  if (morphs.empty()) return levels;
  std::vector<std::int32_t> slot(count, -1);  // a Morph node's index in `morphs`
  for (std::size_t k = 0; k < morphs.size(); ++k) slot[morphs[k]] = std::int32_t(k);

  // An endpoint that is a morph is one held at its end (C3 AD15): decided here, where the
  // intervals are solved, as check_morphs decides it on a package that carries them.
  bool held = true;
  for (std::uint32_t m : morphs)
    for (std::size_t k = 0; k < 2; ++k) held = held_endpoint(pkg, m, k, d) && held;
  held = paint_after_end(pkg, d) && held;  // C3 AD15, as check_morphs decides it
  if (!held) return std::nullopt;

  std::optional<SampleReach> reach = SampleReach::of(pkg, d);
  if (!reach) return std::nullopt;
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;

  // What each morph waits for: the morphs among its endpoints, its parent and what they
  // depend on where the bake samples them: the source at the interval's start with the steps
  // applied, the target in the left limit of its end, the parent at both.
  std::vector<std::vector<std::uint32_t>> waits(morphs.size()), users(morphs.size());
  std::vector<std::int64_t> self_via(morphs.size(), -1);  // the first root through which a morph waits for itself
  for (std::size_t k = 0; k < morphs.size(); ++k) {
    const auto roots = bake_roots(*comp, morphs[k]);
    const std::uint32_t interval = morph_of(*nodes->Get(morphs[k]))->interval();
    Instant start, end;  // every instant where the package is not solved
    if (solved && interval < solved->size()) {
      start = {solved->Get(interval)->start(), true};
      end = {solved->Get(interval)->end(), false};
    }
    // Each up to where the bake stops reaching (bake_stop: the view group's coordinates).
    const std::tuple<std::int64_t, Instant, std::size_t> asks[] = {
        {roots[0], start, 0}, {roots[1], end, 1}, {roots[2], start, 2}, {roots[2], end, 2}};
    for (const auto& [root, at, which] : asks) {
      if (root < 0) continue;  // a root node has no parent
      // A parent that is the view group: the bake takes it as the identity, nothing of it.
      if (which == 2 && bake_stop(*comp, std::uint32_t(root), 2) == std::uint32_t(root)) continue;
      const auto* reached = reach->of(std::uint32_t(root), at, d, bake_stop(*comp, std::uint32_t(root), which));
      if (!reached) return std::nullopt;  // an endpoint the package does not hold
      if (slot[std::size_t(root)] >= 0) waits[k].push_back(std::uint32_t(slot[std::size_t(root)]));
      for (std::uint32_t x : *reached)
        if (slot[x] >= 0) waits[k].push_back(std::uint32_t(slot[x]));
      if (self_via[k] < 0 && (std::uint32_t(root) == morphs[k] ||
                              std::binary_search(reached->begin(), reached->end(), morphs[k])))
        self_via[k] = root;
    }
    std::sort(waits[k].begin(), waits[k].end());
    waits[k].erase(std::unique(waits[k].begin(), waits[k].end()), waits[k].end());
    for (std::uint32_t w : waits[k]) users[w].push_back(std::uint32_t(k));
  }
  std::vector<std::uint32_t> pending(morphs.size());
  std::vector<std::uint32_t> ready;
  for (std::size_t k = 0; k < morphs.size(); ++k) {
    pending[k] = std::uint32_t(waits[k].size());
    if (pending[k] == 0) ready.push_back(std::uint32_t(k));
  }
  std::size_t placed = 0;
  while (!ready.empty()) {
    std::vector<std::uint32_t> next;
    levels.emplace_back();
    for (std::uint32_t k : ready) {  // ascending: `ready` is filled in order of k
      levels.back().push_back(morphs[k]);
      ++placed;
      for (std::uint32_t u : users[k])
        if (--pending[u] == 0) next.push_back(u);
    }
    std::sort(next.begin(), next.end());
    ready = std::move(next);
  }
  if (placed == morphs.size()) return levels;

  // A cycle: follow waiting morphs from one that was not placed until one repeats.
  std::uint32_t k = 0;
  while (pending[k] == 0) ++k;
  std::vector<std::uint32_t> walk;
  std::vector<std::int64_t> seen_at(morphs.size(), -1);
  while (seen_at[k] < 0) {
    seen_at[k] = std::int64_t(walk.size());
    walk.push_back(k);
    for (std::uint32_t w : waits[k])
      if (pending[w] != 0) {
        k = w;
        break;
      }
  }
  std::vector<std::uint32_t> cycle;
  for (std::size_t j = std::size_t(seen_at[k]); j < walk.size(); ++j) cycle.push_back(morphs[walk[j]]);
  std::sort(cycle.begin(), cycle.end());
  std::string names;
  for (std::uint32_t n : cycle) names += (names.empty() ? "" : ", ") + name_of(*comp, n);
  std::string via;  // a morph that waits for itself: the root it reaches itself through
  if (cycle.size() == 1)
    if (const std::int64_t r = self_via[std::size_t(slot[cycle.front()])]; r >= 0) {
      const auto roots = bake_roots(*comp, cycle.front());
      const std::size_t which = std::size_t(std::find(roots.begin(), roots.end(), r) - roots.begin());
      via = std::string(kRootNames[std::min<std::size_t>(which, 2)]) + " " + name_of(*comp, std::uint32_t(r));
    }
  report(d, ir::code("EXPR_READ_CYCLE"), *comp, cycle.front(),
         cycle.size() == 1
             ? names + ": its morph's " + (via.empty() ? std::string("source, target or parent") : via) +
                   " reaches the morph itself, whose geometry is baked from it"
             : "these morphs wait for one another in a cycle, each one's source, target or parent reaching "
               "another's geometry: " + names);
  return std::nullopt;
}

// ---------------------------------------------------------------- the bake

namespace {

struct Endpoint {
  std::vector<double> points;  // Manim's layout, in the morph's parent space
  std::array<double, kStyle> style{};
  bool point = false;  // a glyph at the empty choice: one null curve at its placement
};

/// The root of the in-world card node `i` is drawn on, or -1 for a node drawn on the screen
/// (scene.cpp's Preparer::node: the nearest node, from `i` up, that sets its embedding).
std::int32_t card_of(const S::Composition& comp, std::uint32_t i) {
  const auto* nodes = comp.nodes();
  while (nodes->Get(i)->embedding() == S::Embedding::Inherit && nodes->Get(i)->parent() >= 0)
    i = std::uint32_t(nodes->Get(i)->parent());
  return nodes->Get(i)->embedding() == S::Embedding::PlanarInWorld ? std::int32_t(i) : -1;
}

/// The 2D camera's view group (Composition.view_group) if node `i` is it or lies below it, else
/// -1 (a root's parent, `i` < 0, lies below nothing). The group is Screen content outside any
/// in-world card (validate.cpp check_view_group).
std::int32_t view_frame(const S::Composition& comp, std::int32_t i) {
  const std::uint32_t g = comp.view_group();
  if (g == kWorldFrame) return -1;
  for (; i >= 0; i = comp.nodes()->Get(std::uint32_t(i))->parent())
    if (std::uint32_t(i) == g) return std::int32_t(g);
  return -1;
}

/// The 2D affine node `i`'s points are taken through: the 2D part of the product of the local
/// transforms from just below `frame` down to `i`, `frame` an in-world card's root (the affine the
/// renderer draws the card's content with, frame_snapshot.cpp) or the view group (the content's
/// scene coordinates, which Manim aligns in, without the camera's transform: C3 AD4); of its world
/// transform where `frame` < 0. The identity for `i` < 0 and for `frame` itself.
std::array<double, 6> drawn_affine(const S::Composition& comp, const EvaluatedScene& scene, std::int32_t i,
                                   std::int32_t frame) {
  if (i < 0) return {1, 0, 0, 1, 0, 0};
  if (frame < 0) return affine2(scene.nodes[std::size_t(i)].world);
  Mat4 m = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (std::int32_t j = i; j != frame; j = comp.nodes()->Get(std::uint32_t(j))->parent())
    m = multiply(scene.nodes[std::size_t(j)].local, m);
  return affine2(m);
}

/// The plane a card's content is drawn in, in the world: frame_snapshot.cpp places a card by
/// its root's world transform, and the content has z = 0 there, so what reaches the picture is
/// that transform's origin and its X and Y axes. Its Z axis does not: a card flattened along
/// z, or stretched along it, draws the same plane.
struct Plane {
  std::array<double, 3> origin, x, y;
  explicit Plane(const Mat4& w) : origin{w[12], w[13], w[14]}, x{w[0], w[1], w[2]}, y{w[4], w[5], w[6]} {}
};
double dot(const std::array<double, 3>& a, const std::array<double, 3>& b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

enum class Onto { Same, NoPlane, Apart };
/// The 2D affine `out` from coordinates on the plane `from` to coordinates on the plane `to`,
/// where the two are one plane in the world. NoPlane when `to`'s axes span no plane (one is
/// zero, or they are parallel); Apart when `from` does not lie in `to`'s plane.
///
/// kInPlane is the largest part of a length that may stand out of the plane, along its unit
/// normal: 1e-9. A product of some tens of transforms in doubles is off by about 1e-14 of its
/// size, so two cards an author placed in one plane pass with five orders to spare; and what
/// passes is displaced by less than 1e-9 of the extent drawn, four orders below the 2^-16 of
/// the frame's height curves are flattened to. The measure is in world units against the unit
/// normal, so no scale of either card along its own z changes the answer.
Onto onto_plane(const Plane& from, const Plane& to, std::array<double, 6>& out) {
  constexpr double kInPlane = 1e-9;
  const double xx = dot(to.x, to.x), yy = dot(to.y, to.y), xy = dot(to.x, to.y);
  std::array<double, 3> normal = {to.x[1] * to.y[2] - to.x[2] * to.y[1], to.x[2] * to.y[0] - to.x[0] * to.y[2],
                                  to.x[0] * to.y[1] - to.x[1] * to.y[0]};
  const double area = std::sqrt(dot(normal, normal));  // |x| |y| sin of the angle between the axes
  if (!std::isfinite(area) || !(area > kInPlane * std::sqrt(xx) * std::sqrt(yy))) return Onto::NoPlane;
  for (double& v : normal) v = v / area;
  const std::array<double, 3> offset = {from.origin[0] - to.origin[0], from.origin[1] - to.origin[1],
                                        from.origin[2] - to.origin[2]};
  const double fx = std::sqrt(dot(from.x, from.x)), fy = std::sqrt(dot(from.y, from.y));
  const double extent = std::sqrt(dot(offset, offset)) + fx + fy + std::sqrt(xx) + std::sqrt(yy);
  if (!(std::fabs(dot(normal, from.x)) <= kInPlane * fx) || !(std::fabs(dot(normal, from.y)) <= kInPlane * fy) ||
      !(std::fabs(dot(normal, offset)) <= kInPlane * extent))
    return Onto::Apart;
  // A vector of the plane in `to`'s coordinates: the least squares solution on its two axes
  // (exact for a vector in the plane; what stands out of it, below kInPlane, is dropped).
  const double det = xx * yy - xy * xy;  // area squared: not zero
  auto coordinates = [&](const std::array<double, 3>& w) -> std::array<double, 2> {
    const double wx = dot(to.x, w), wy = dot(to.y, w);
    return {(yy * wx - xy * wy) / det, (xx * wy - xy * wx) / det};
  };
  const auto cx = coordinates(from.x), cy = coordinates(from.y), co = coordinates(offset);
  out = {cx[0], cx[1], cy[0], cy[1], co[0], co[1]};
  for (double v : out)
    if (!std::isfinite(v)) return Onto::NoPlane;
  return Onto::Same;
}

/// Node `x` of `scene` as an endpoint of the morph `node`.
bool take_endpoint(const SceneEvaluator& e, const S::Composition& comp, const EvaluatedScene& scene,
                   std::uint32_t node, std::uint32_t x, const char* which, Endpoint& out, ir::Diagnostics& d) {
  const EvaluatedNode& n = scene.nodes[x];
  const std::string what = name_of(comp, node) + ": its morph's " + which + " " + name_of(comp, x);
  curve::PathD path;
  // A glyph at the empty choice is an empty path at choice 0's placement, whatever the scene
  // gives it there: the morph grows from or shrinks to that point (C3 AD9), its local origin,
  // taken below as Manim's null curve there. (An empty path of any other node aligns as a null
  // curve at the morph's parent origin, as Manim's empty mobject does at the origin.)
  const S::Glyph* glyph = comp.nodes()->Get(x)->kind_as_Glyph();
  const std::size_t choices = glyph && glyph->alternates() ? 1 + std::size_t(glyph->alternates()->size()) : 1;
  const bool empty_choice = glyph && !glyph_choice(n[S::PropertyId::Choice][0], choices);
  if (!empty_choice) {
    switch (n.geometry.kind) {
      case NodeGeometry::Kind::Path:
        if (n.geometry.path) {
          if (!n.geometry.path->complete) {
            if (n.geometry.path->refusal == EvaluatedPath::Refusal::TrimUnderWarp)
              return report(d, ir::code("PLOT_TRIM_UNDER_WARP"), comp, node,
                            what + " is a curve whose partial trim is under a warp at the morph's instant: the "
                                   "trim is measured on the curve's parameter, which a warp does not keep");
            return report(d, ir::code("PLOT_UNRESOLVED"), comp, node,
                          what + " is a curve whose sampling did not resolve at the morph's instant");
          }
          path = {n.geometry.path->verbs, n.geometry.path->points};
        }
        break;
      case NodeGeometry::Kind::PathResource: {
        const auto bytes = e.resource(n.geometry.resource);
        if (!bytes) return invalid(d, comp, node, what + " names a path resource the package does not hold");
        const EvaluatedPath p = evaluated_path(*flatbuffers::GetRoot<S::PathData>(bytes->data()));
        path = {p.verbs, p.points};
        break;
      }
      default: return invalid(d, comp, node, what + " has no control points to morph");
    }
  }
  // Into the morph's parent space, in the two dimensions the renderer draws in: the endpoint
  // through the affine it is drawn with, onto the morph's plane where it is drawn on another
  // card, then back through the affine the morph's parent gives the morph (on a card whose
  // root is the morph, none). Not through the inverse of a
  // 4x4: a parent turned out of the plane, or flattened along z, still draws by its 2D part.
  const std::int32_t parent = comp.nodes()->Get(node)->parent();
  const std::int32_t card = card_of(comp, node), from = card_of(comp, x);
  // On the screen, below the camera's view group (C3 AD4): the endpoint and the morph's parent
  // in the group's coordinates, so that no step of the bake reads the camera's transform. The
  // validator holds a morph and its endpoints all under the group or none of them
  // (check_view_group); where they are not, both are taken through their world transforms.
  const std::int32_t view = from < 0 && card < 0 && view_frame(comp, std::int32_t(x)) == view_frame(comp, std::int32_t(node))
                                ? view_frame(comp, std::int32_t(node))
                                : -1;
  std::array<double, 6> a = drawn_affine(comp, scene, std::int32_t(x), from >= 0 ? from : view);
  if (from != card) {
    // Drawn in another plane than the morph's: onto the morph's, where the two coincide.
    if (from < 0 || card < 0)
      return report(d, ir::code("MORPH_ENDPOINT"), comp, node,
                    what + " is drawn " + (from < 0 ? "on the screen" : "on the in-world card " + name_of(comp, std::uint32_t(from))) +
                        ", and the morph " + (card < 0 ? "on the screen" : "on the in-world card " + name_of(comp, std::uint32_t(card))) +
                        ". A camera places a card on the screen, so the two have no fixed relation: put the morph "
                        "and its endpoints on the screen together, or on cards in one plane.");
    // A morph that is its own card's root is placed in the world by its own transform, and
    // nothing of the morph's own is baked (it applies on top of the baked points, when the
    // morph is drawn, like any path's; and no check of the bake looks at it). Its points are
    // baked in the plane its parent's frame gives it, the world's for a root: the card's
    // placement without the morph's own transform.
    const bool own = card == std::int32_t(node);
    const Mat4 to = !own          ? scene.nodes[std::size_t(card)].world
                    : parent >= 0 ? scene.nodes[std::size_t(parent)].world
                                  : Mat4{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const std::string where =
        !own          ? "on the in-world card " + name_of(comp, std::uint32_t(card))
        : parent >= 0 ? "as an in-world card of its own, in the frame of " + name_of(comp, std::uint32_t(parent)) +
                            " (its own transform applies after the bake)"
                      : "as an in-world card of its own, in the world's frame (its own transform applies after the bake)";
    std::array<double, 6> c;
    const Onto onto = onto_plane(Plane(scene.nodes[std::size_t(from)].world), Plane(to), c);
    if (onto != Onto::Same)
      return report(d, ir::code("MORPH_ENDPOINT"), comp, node,
                    what + " is drawn on the in-world card " + name_of(comp, std::uint32_t(from)) +
                        ", and the morph " + where +
                        (onto == Onto::Apart
                             ? ": at the morph's instant the two do not lie in one plane. A morph is drawn in one "
                               "plane: put its endpoints on cards that lie in it."
                             : ": at the morph's instant that frame spans no plane (its X and Y axes are zero or "
                               "parallel there), so nothing can be placed in it."));
    a = {c[0] * a[0] + c[2] * a[1], c[1] * a[0] + c[3] * a[1], c[0] * a[2] + c[2] * a[3],
         c[1] * a[2] + c[3] * a[3], c[0] * a[4] + c[2] * a[5] + c[4], c[1] * a[4] + c[3] * a[5] + c[5]};
  }
  const std::array<double, 6> b = drawn_affine(comp, scene, card == std::int32_t(node) ? -1 : parent, card >= 0 ? card : view);
  const double det = b[0] * b[3] - b[1] * b[2];
  if (det == 0 || !std::isfinite(det))
    return invalid(d, comp, node,
                   what + " has no place in the morph's parent space at the morph's instant: the 2D transform " +
                       name_of(comp, std::uint32_t(parent)) + " draws its content with cannot be inverted there");
  if (empty_choice) path.points = {0, 0};  // the local origin, choice 0's placement
  for (std::size_t k = 0; k + 1 < path.points.size(); k += 2) {
    const double px = path.points[k], py = path.points[k + 1];
    const double qx = a[0] * px + a[2] * py + a[4] - b[4], qy = a[1] * px + a[3] * py + a[5] - b[5];
    path.points[k] = (b[3] * qx - b[2] * qy) / det;
    path.points[k + 1] = (b[0] * qy - b[1] * qx) / det;
  }
  for (double v : path.points)
    if (!std::isfinite(v))
      return invalid(d, comp, node,
                     what + " has no finite place in the morph's parent space at the morph's instant: a point or "
                            "a transform it is drawn through is not finite");
  out.point = empty_choice;
  if (empty_choice) {
    out.points = {path.points[0], path.points[1], path.points[0], path.points[1],
                  path.points[0], path.points[1], path.points[0], path.points[1]};
  } else if (morph_of(*comp.nodes()->Get(x))) {
    // A morph held at its end (C3 AD15): its points as Manim's transformed object holds them,
    // a curve per aligned cubic, padding included and no closing curve added.
    try {
      out.points = curve::aligned_manim_points(path);
    } catch (const std::invalid_argument& error) {
      return invalid(d, comp, node, what + " is a morph whose drawn path does not read (" + error.what() + ")");
    }
  } else {
    out.points = curve::manim_points(path);
  }
  const std::array<double, 4>& fill = n[S::PropertyId::FillColor];
  const std::array<double, 4>& stroke = n[S::PropertyId::StrokeColor];
  out.style = {fill[0], fill[1], fill[2], n[S::PropertyId::FillOpacity][0], stroke[0], stroke[1], stroke[2],
               n[S::PropertyId::StrokeOpacity][0], n[S::PropertyId::StrokeWidth][0]};
  for (double v : out.style)
    if (!std::isfinite(v))
      return invalid(d, comp, node, what + " has a fill or stroke value that is not finite at the morph's instant");
  return true;
}

}  // namespace

std::optional<std::vector<MorphBaked>> bake_morphs(const ir::Container& package, std::span<const std::uint32_t> level,
                                                   ir::Diagnostics& d) {
  std::vector<MorphBaked> out;
  if (level.empty()) return out;
  // No runtime input reaches what is sampled (check_morphs, which creating the evaluator runs
  // again), so the slots' defaults stand for any values.
  const auto e = SceneEvaluator::create(package, d);
  if (!e) return std::nullopt;
  const S::ScenePackage& pkg = *package.package();
  const S::Composition& comp = *pkg.composition();
  const auto* nodes = comp.nodes();
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;

  struct Sample {
    std::int64_t t = 0;
    InstantState state = InstantState::LeftLimit;
    std::uint32_t k = 0, end = 0;  // the morph (index in `level`) and which endpoint
    std::uint32_t node = 0;        // the endpoint
    Instant at;                    // `t` and `state` on the frame grid
  };
  std::vector<Sample> samples;
  for (std::uint32_t k = 0; k < level.size(); ++k) {
    const S::Morph* m = level[k] < nodes->size() ? morph_of(*nodes->Get(level[k])) : nullptr;
    if (m == nullptr || solved == nullptr || m->interval() >= solved->size()) {
      d.add(ir::code("PACKAGE_INVALID"), "node " + std::to_string(level[k]) + " is not a Morph on a solved interval");
      return std::nullopt;
    }
    const S::SolvedInterval& span = *solved->Get(m->interval());
    // The source before activation at the start, the target in the left limit of the end.
    samples.push_back({e->grid().frame_start(span.start()), InstantState::StepsApplied, k, 0, m->source(),
                       {span.start(), true}});
    samples.push_back({e->grid().frame_start(span.end()), InstantState::LeftLimit, k, 1, m->target(),
                       {span.end(), false}});
  }
  // One evaluation per instant and state, shared by every morph that samples it.
  std::stable_sort(samples.begin(), samples.end(), [](const Sample& a, const Sample& b) {
    return std::tuple(a.t, a.state) < std::tuple(b.t, b.state);
  });
  std::vector<std::array<Endpoint, 2>> ends(level.size());
  // For the ties a state holds (below): what depends on what, and nodes by id. Made at the
  // first.
  std::optional<SampleReach> reach;
  std::unordered_map<std::uint64_t, std::uint32_t> by_id;
  bool ok = true;
  for (std::size_t i = 0; i < samples.size();) {
    // A state before activation may hold a property through two writers neither of which
    // comes before the other (scene.h evaluate_in): its value is then one of the two, and a
    // morph whose sample depends on it is refused. A tie nothing sampled depends on is not
    // this stage's to judge.
    ir::Diagnostics held;
    const EvaluatedScene scene = e->evaluate_in(samples[i].t, samples[i].state, held);
    std::vector<std::pair<std::uint32_t, const ir::Diagnostic*>> ties;  // the node tied, by index
    for (const ir::Diagnostic& x : held.items()) {
      if (by_id.empty())
        for (std::uint32_t n = 0; n < nodes->size(); ++n) by_id.emplace(nodes->Get(n)->id(), n);
      const auto at = by_id.find(x.node_id);
      if (x.code->code != "AMBIGUOUS_PREDECESSOR" || at == by_id.end()) {  // not a tie of a node: as it is
        d.add(*x.code, x.message) = x;
        ok = false;
        continue;
      }
      ties.emplace_back(at->second, &x);
    }
    if (!ties.empty() && !reach) {
      reach = SampleReach::of(pkg, d);
      if (!reach) return std::nullopt;
    }
    std::size_t j = i;
    for (; j < samples.size() && samples[j].t == samples[i].t && samples[j].state == samples[i].state; ++j) {
      const Sample& s = samples[j];
      const std::uint32_t node = level[s.k];
      const std::int32_t parent = nodes->Get(node)->parent();
      // What this sample takes: the endpoint and the morph's parent, with all they depend on
      // in this state; and the morph's own node.
      const ir::Diagnostic* tie = nullptr;
      if (!ties.empty()) {
        // A parent that is the view group is taken as the identity: nothing of it is sampled.
        const bool takes_parent =
            parent >= 0 && bake_stop(comp, std::uint32_t(parent), 2) != std::uint32_t(parent);
        const auto* from_end = reach->of(s.node, s.at, d, bake_stop(comp, s.node, s.end));
        const auto* from_parent =
            takes_parent ? reach->of(std::uint32_t(parent), s.at, d, bake_stop(comp, std::uint32_t(parent), 2)) : nullptr;
        if (!from_end || (takes_parent && !from_parent)) return std::nullopt;
        auto in = [](const std::vector<std::uint32_t>* reached, std::uint32_t x) {
          return reached && std::binary_search(reached->begin(), reached->end(), x);
        };
        for (const auto& [x, diagnostic] : ties)
          if (x == node || x == s.node || in(from_end, x) || (takes_parent && x == std::uint32_t(parent)) ||
              in(from_parent, x)) {
            tie = diagnostic;
            break;
          }
      }
      if (tie) {
        ir::Diagnostic& out = d.add(*tie->code, name_of(comp, node) + ": its morph's " + kRootNames[s.end] + " " +
                                                    name_of(comp, s.node) + " is taken at frame " +
                                                    std::to_string(e->grid().frame_at(s.t)) +
                                                    (s.state == InstantState::StepsApplied
                                                         ? ", before what starts there"
                                                         : ", in the left limit of that instant") +
                                                    ", where a value it depends on is not decided: " + tie->message);
        out.node_id = tie->node_id;
        out.file = tie->file;
        out.line = tie->line;
        ok = false;
        continue;
      }
      ok = take_endpoint(*e, comp, scene, node, s.node, kRootNames[s.end], ends[s.k][s.end], d) && ok;
    }
    i = j;
  }
  if (!ok) return std::nullopt;

  for (std::uint32_t k = 0; k < level.size(); ++k) {
    const S::Morph& m = *morph_of(*nodes->Get(level[k]));
    curve::Aligned aligned;
    const bool topology = m.rule() == S::MorphRule::Topology;
    try {
      aligned = curve::align(ends[k][0].points, ends[k][1].points,
                             topology ? curve::MorphRule::Topology : curve::MorphRule::Manim);
      // Against a glyph at the empty choice every contour of the other end meets its one point
      // (C3 AD9). Manim's rule does so; the topology rule's box map has no scale to carry from a
      // point, so each contour would keep its own offset from it: its empty end is set to the
      // point, the other end left as the rule aligns it.
      for (int end = 0; end < 2 && topology; ++end)
        if (ends[k][end].point && !ends[k][1 - end].point) {
          std::vector<double>& side = end == 0 ? aligned.source : aligned.target;
          for (std::size_t c = 0; c + 1 < side.size(); c += 2) {
            side[c] = ends[k][end].points[0];
            side[c + 1] = ends[k][end].points[1];
          }
        }
    } catch (const std::invalid_argument& error) {
      invalid(d, comp, level[k], name_of(comp, level[k]) + ": its endpoints do not align (" + error.what() + ")");
      return std::nullopt;
    }
    const std::vector<double> source_style(ends[k][0].style.begin(), ends[k][0].style.end());
    const std::vector<double> target_style(ends[k][1].style.begin(), ends[k][1].style.end());
    flatbuffers::FlatBufferBuilder fbb;
    fbb.ForceDefaults(true);
    fbb.Finish(S::CreateMorphDataDirect(fbb, &aligned.verbs, &aligned.source, &aligned.target, &source_style,
                                        &target_style));
    out.push_back({level[k], {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()}});
  }
  return out;
}

// ---------------------------------------------------------------- evaluation

struct MorphPrep::Data {
  curve::Aligned aligned;
  std::array<double, kStyle> source_style{}, target_style{};
  bool arc = false;     // along an arc of `path_arc`, else Manim's straight path
  double path_arc = 0;
  double tan_half = 0;  // tan(path_arc / 2)
  // The last path drawn: a morph rests at its source and at its target for most of a scene.
  struct Last {
    std::mutex mutex;
    bool set = false;
    double p = 0;
    std::shared_ptr<const EvaluatedPath> path;
  };
  mutable Last last;
};

namespace {

// Manim's STRAIGHT_PATH_THRESHOLD: below it path_along_arc is the straight path.
constexpr double kStraightPathThreshold = 0.01;
constexpr double kPi = 3.141592653589793;  // numpy.pi

// Ported from Manim Community 0.20.1, manim/utils/paths.py path_along_arc with the axis OUT
// (MANIM_LICENSE beside this file): each point moves on a circular arc of `path_arc` radians
// from its source to its target.
//   vects = end - start;  centers = start + 0.5 * vects
//   if arc_angle != pi: centers += cross(OUT, vects / 2.0) / tan(arc_angle / 2)
//   result = centers + dot(start - centers, rotation_matrix(alpha * arc_angle, OUT).T)
// In the plane cross(OUT, v) is (0 - v.y, v.x) and the rotation's rows are (cos, -sin) and
// (sin, cos). Changed: the tangent is sin / cos of the half angle and the rotation's entries
// are cos and sin of the angle themselves, where Manim calls numpy.tan and builds the matrix
// through SciPy's quaternion; the products of the dot are summed left to right.
std::vector<double> along_arc(const MorphPrep::Data& data, double alpha) {
  const std::vector<double>& start = data.aligned.source;
  const std::vector<double>& end = data.aligned.target;
  const double angle = alpha * data.path_arc;
  const double c = lcos(angle), s = lsin(angle);
  std::vector<double> out(start.size());
  for (std::size_t k = 0; k + 1 < start.size(); k += 2) {
    const double vx = end[k] - start[k], vy = end[k + 1] - start[k + 1];
    double cx = start[k] + 0.5 * vx, cy = start[k + 1] + 0.5 * vy;
    if (data.path_arc != kPi) {
      cx = cx + (0.0 - vy / 2.0) / data.tan_half;
      cy = cy + (vx / 2.0) / data.tan_half;
    }
    const double dx = start[k] - cx, dy = start[k + 1] - cy;
    out[k] = cx + (dx * c + dy * (0.0 - s));
    out[k + 1] = cy + (dx * s + dy * c);
  }
  return out;
}

}  // namespace

bool prepare_morph(const ir::Container& package, std::uint32_t node, const S::Morph& morph, MorphPrep& out,
                   const std::string& name, ir::Diagnostics& diagnostics) {
  out = {};
  const S::ScenePackage& pkg = *package.package();
  const S::Composition& comp = *pkg.composition();
  // The node's bake, by node (check_morphs holds Baked.morphs sorted). None: the build's own
  // evaluator, before this morph's level is baked.
  const auto* bakes = pkg.baked() ? pkg.baked()->morphs() : nullptr;
  const S::MorphBake* bake = nullptr;
  for (std::uint32_t lo = 0, hi = bakes ? bakes->size() : 0; lo < hi;) {
    const std::uint32_t mid = lo + (hi - lo) / 2;
    const S::MorphBake* b = bakes->Get(mid);
    if (b->node() == node) {
      bake = b;
      break;
    }
    if (b->node() < node)
      lo = mid + 1;
    else
      hi = mid;
  }
  if (bake == nullptr) return true;
  auto bad = [&](const std::string& why) { return invalid(diagnostics, comp, node, name + ": its morph bake " + why); };
  if (bake->data() == nullptr || bake->data()->index() >= package.resources.size())
    return bad("names a resource that is missing or out of range");
  const auto bytes = package.resource(bake->data()->index());
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<S::MorphData>(nullptr)) return bad("is not a MorphData buffer");
  const auto* data = flatbuffers::GetRoot<S::MorphData>(bytes.data());
  auto size = [](const auto* v) { return v ? std::size_t(v->size()) : std::size_t(0); };
  std::size_t used = 0;
  if (data->verbs())
    for (std::uint8_t v : *data->verbs()) {
      switch (S::PathVerb(v)) {
        case S::PathVerb::MoveTo:
        case S::PathVerb::LineTo: used += 1; break;
        case S::PathVerb::QuadTo: used += 2; break;
        case S::PathVerb::CubicTo: used += 3; break;
        case S::PathVerb::Close: break;
        default: return bad("holds a verb no path has");
      }
    }
  if (size(data->verbs()) && S::PathVerb(data->verbs()->Get(0)) != S::PathVerb::MoveTo)
    return bad("does not begin with a MoveTo");
  if (size(data->source_points()) != 2 * used || size(data->target_points()) != 2 * used)
    return bad("has verbs and points that disagree");
  if (size(data->source_style()) != kStyle || size(data->target_style()) != kStyle)
    return bad("does not hold 9 style values for each end");
  auto prep = std::make_shared<MorphPrep::Data>();
  if (data->verbs()) prep->aligned.verbs.assign(data->verbs()->begin(), data->verbs()->end());
  if (data->source_points()) prep->aligned.source.assign(data->source_points()->begin(), data->source_points()->end());
  if (data->target_points()) prep->aligned.target.assign(data->target_points()->begin(), data->target_points()->end());
  std::copy(data->source_style()->begin(), data->source_style()->end(), prep->source_style.begin());
  std::copy(data->target_style()->begin(), data->target_style()->end(), prep->target_style.begin());
  prep->path_arc = morph.path_arc();
  prep->arc = std::fabs(prep->path_arc) >= kStraightPathThreshold;  // finite: check_morphs
  if (prep->arc) {
    const double half = prep->path_arc / 2;
    prep->tan_half = lsin(half) / lcos(half);
  }
  out.data = std::move(prep);
  return true;
}

bool is_morph_style(S::PropertyId property) {
  switch (property) {
    case S::PropertyId::FillColor:
    case S::PropertyId::FillOpacity:
    case S::PropertyId::StrokeColor:
    case S::PropertyId::StrokeOpacity:
    case S::PropertyId::StrokeWidth: return true;
    default: return false;
  }
}

bool morph_style(const MorphPrep& prep, S::PropertyId property, double p, std::array<double, 4>& out) {
  std::size_t at = 0, components = 1;  // where the property's values are among the nine
  switch (property) {
    case S::PropertyId::FillColor: at = 0, components = 3; break;
    case S::PropertyId::FillOpacity: at = 3; break;
    case S::PropertyId::StrokeColor: at = 4, components = 3; break;
    case S::PropertyId::StrokeOpacity: at = 7; break;
    case S::PropertyId::StrokeWidth: at = 8; break;
    default: return false;
  }
  if (!prep.data || !std::isfinite(p)) return false;
  // Interpolated as the straight path interpolates points: the source's at 0 and the target's
  // at 1 exactly.
  for (std::size_t k = 0; k < components; ++k)
    out[k] = (1 - p) * prep.data->source_style[at + k] + p * prep.data->target_style[at + k];
  return true;
}

std::shared_ptr<const EvaluatedPath> morph_at(const MorphPrep& prep, double p) {
  static const std::shared_ptr<const EvaluatedPath> nothing = std::make_shared<const EvaluatedPath>();
  if (!prep.data || !std::isfinite(p)) return nothing;
  const MorphPrep::Data& data = *prep.data;
  {
    std::lock_guard lock(data.last.mutex);
    if (data.last.set && std::bit_cast<std::uint64_t>(data.last.p) == std::bit_cast<std::uint64_t>(p))
      return data.last.path;
  }
  auto path = std::make_shared<EvaluatedPath>();
  path->verbs = data.aligned.verbs;
  path->points = data.arc ? along_arc(data, p) : curve::morph_points(data.aligned, p);
  std::lock_guard lock(data.last.mutex);
  data.last.set = true;
  data.last.p = p;
  data.last.path = path;
  return path;
}

}  // namespace palladion::eval
