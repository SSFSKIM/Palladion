// A worker (the plan's D6, D7, D17): one scene, owning the nodes with a step that can vary (copied
// from the resident scene at first need) and reading every other node from the resident scene, and
// per shutter step the records of every varying node it wrote at that step's previous instant. A
// frame moves the scene through its shutter steps' instants in order (M3d: one scene across a
// frame's steps, so a worker's state holds the owned nodes once whatever the step count), each
// move running the steps that can vary between the scene's instant and the next (D5.4), a
// geometry step whose input list N1 states through the worker's memo (geometry_key below, D2c's
// mirror); the writer (writer.h) writes each step's records again only where a step they read ran
// since they were written (the scene's Clock). A frame whose shutter interval holds uses one step
// whatever the preset's step count; a package in which nothing varies gives a worker no copy at all.
// With several steps the frame's opening is an instant before them all, at which it reads a few things
// (eval::read_at_opening): where one of them changes before the first step, the scene is first moved
// there by the steps those need alone (State::open).
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <span>
#include <iterator>
#include <optional>
#include <string>
#include <unordered_set>

#include "palladion/ir/self_check.h"
#include "palladion/ir/snapshot.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/frame_program.h"
#include "palladion/scene/moments.h"
#include "around.h"
#include "compare.h"
#include "layers.h"
#include "program.h"
#include "readers.h"
#include "writer.h"

namespace palladion::scene {

namespace {

/// (<format> takes a float apart by functions that the plan's D12 has in neither list.)
std::string two_digits(double x) {
  char to[32];
  std::snprintf(to, sizeof to, "%.2g", x);
  return to;
}
/// The type of a call's shader, as its author named it.
std::string shader_name(const OpenedScene::Impl& o, const ShaderCall& c) {
  return o.e->pkg->baked()->shaders()->Get(c.shader)->type_name()->str();
}

using detail::EvaluatedScene;
using detail::Scene;
using P = schema::PropertyId;

/// Node i of a scene a worker holds: the one accessor of a worker's scene's nodes outside the
/// evaluator's run_step, for reading and (a geometry step's effect from the memo) for writing; the
/// writer has the other (writer.h). A worker's scene owns only the nodes with a step that can
/// vary, and reads every other node from the resident scene (D6); writing one it does not own
/// aborts.
const eval::EvaluatedNode& node(const Scene& sc, std::size_t i) { return sc.node(std::uint32_t(i)); }
eval::EvaluatedNode& node_to_write(const Scene& sc, std::size_t i) { return sc.write(std::uint32_t(i)); }

std::uint64_t bits(double v) { return std::bit_cast<std::uint64_t>(v); }

/// Node i of a worker's scene as D19's readers read it (readers.h).
detail::NodeRef at(const OpenedScene::Impl& o, const Scene& sc, std::uint32_t i) {
  return {sc.node(i), i, o.inexact.empty() || !o.inexact[i]};
}

// -- the geometry memo's key (D7, mirror D2c: run_geometry of cpp/eval/src/scene.cpp) -------------

/// The tolerance exponent run_geometry samples a curve at: its world's largest stretch, as there
/// (a node under a box read in a frame, whose stretch is its locals', is not memoized).
int curve_exponent(const detail::EvalImpl& e, const eval::NodePrep& p, const detail::NodeRef& n) {
  const double z = p.embedding == schema::Embedding::Screen ? 0.0 : 1.0;
  const eval::Mat4& linear = detail::world(n, detail::Reader::E3);
  const double u[3] = {linear[0], linear[1], z * linear[2]};
  const double v[3] = {linear[4], linear[5], z * linear[6]};
  const double uu = u[0] * u[0] + u[1] * u[1] + u[2] * u[2], vv = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
  const double uv = u[0] * v[0] + u[1] * v[1] + u[2] * v[2];
  const double tr = uu + vv, det = uu * vv - uv * uv;
  const double stretch = std::sqrt((tr + std::sqrt(std::max(0.0, tr * tr - 4 * det))) * 0.5);
  const double local = stretch > 0 && std::isfinite(stretch) ? e.curve_tolerance / stretch : e.curve_tolerance;
  int exponent = 0;
  std::frexp(std::max(local, 0x1p-1000), &exponent);
  return exponent;
}

}  // namespace

namespace detail {
/// Everything a memoized geometry step reads (its sources' input list, D7): the node (its
/// constants: the curve's, ExprPath's or LinearPath's program, the curve's parameter range and declared cuts, the path
/// operations and their source, a glyph's items; of a node with alternates the drawn one's, which its Choice names);
/// every value its live reads took, in the step's order, and the instant if its expressions read time themselves,
/// or, of a curve, the values its expressions make of the two (SourcePrep::curve_split) and the box of values it is
/// cut for, where it is cut for more than the instant's own (SourcePrep::TimedCuts);
/// a glyph's or a switch's Choice; a trim's and dash's TrimStart, TrimEnd and DashOffset;
/// a curve's tolerance exponent. A warp, a box read in a frame and every other source are run as
/// they are (D3; open.cpp sets which nodes come here).
/// `sc`: the scene as the node takes it (Impl::seen_by), its reads taken.
ir::Hash geometry_key(const OpenedScene::Impl& o, const Scene& sc, const eval::EvalStep& step) {
  const std::uint32_t i = step.node;
  const eval::NodePrep& p = o.e->nodes[i];
  const eval::EvaluatedNode& n = node(sc, i);
  const eval::SourcePrep& source = p.drawn(n);
  const int exponent = source.curve ? curve_exponent(*o.e, p, at(o, sc, i)) : 0;
  Encoder h("palladion.scene.memo.geometry.v2");
  h.u32(i).u8(source.curve_split ? 1 : 0);
  if (source.curve_split) {
    const eval::Program& instant = source.curve_split->instant;
    std::vector<double> values(instant.output_count());
    instant.evaluate(eval::Point{eval::FrameGrid::seconds(sc.time), {}, sc.reads}, std::span<double>(values));
    h.u64(values.size());
    for (double v : values) h.u64(bits(v));
    const auto cuts = o.e->timed_cuts(source, sc.time, values, exponent);
    h.u8(cuts ? 1 : 0);
    if (cuts)
      for (const eval::Interval& v : cuts->around) h.u64(bits(v.lo)).u64(bits(v.hi));
  } else {
    const std::span<const std::uint32_t> reads = o.e->reads_taken(step, sc);
    const bool time = !p.alternates.empty() ? source.own_time : o.varies->geometry_time(i);
    h.u64(reads.size());
    for (std::uint32_t r : reads) h.u64(bits(sc.reads[r]));
    h.u8(time ? 1 : 0);
    if (time) h.u64(std::uint64_t(sc.time));
  }
  if (p.chooses) h.u64(bits(n[P::Choice][0]));
  if (source.ops.any) h.u64(bits(n[P::TrimStart][0])).u64(bits(n[P::TrimEnd][0])).u64(bits(n[P::DashOffset][0]));
  if (source.curve) h.u32(std::uint32_t(exponent));
  return h.done();
}
}  // namespace detail

namespace {
using detail::geometry_key;

/// The step's effect as run_geometry writes it, the world bounds made from the node's world. Row E4
/// of D19's table: the world is read here as run_geometry reads it, so a hit equals the step run
/// (effect_difference); for a node whose world is not exact the bounds written are exempt as its
/// world is, and nothing reads them (no box read exists under the view group, E5).
void apply(const detail::GeometryEffect& g, const eval::NodePrep& p, eval::EvaluatedNode& n) {
  n.embedding = p.embedding;
  n.domain = p.domain;
  n.geometry = g.geometry;
  if (p.in_paint_box()) n.paint_box = g.paint_box;
  if (g.empty_choice) {
    n.bounds = eval::Bounds{};
    n.local_bounds = eval::Bounds{};
  } else {
    n.local_bounds = g.local_bounds;
    n.bounds = eval::world_bounds(g.local_bounds, n.world);
  }
}

std::size_t bytes_of(const detail::GeometryEffect& g) {
  const auto& path = g.geometry.path;
  return sizeof g + (path ? path->verbs.size() + path->points.size() * sizeof(double) : 0);
}

/// What differs between a node with a memo's effect and the same node with the step run (empty
/// when nothing does).
bool same_bent(const eval::NodeGeometry& a, const eval::NodeGeometry& b) {
  return a.bent == b.bent || (a.bent && b.bent && a.bent->size() == b.bent->size() && std::memcmp(a.bent->data(), b.bent->data(), a.bent->size() * sizeof(float)) == 0);
}
std::string effect_difference(const eval::EvaluatedNode& a, const eval::EvaluatedNode& b) {
  auto same = [](const auto& x, const auto& y) { return std::memcmp(&x, &y, sizeof x) == 0; };
  if (a.embedding != b.embedding || a.domain != b.domain) return "embedding";
  if (!same(a.paint_box, b.paint_box)) return "paint box";
  if (a.geometry.kind != b.geometry.kind || a.geometry.resource != b.geometry.resource || !a.geometry.path != !b.geometry.path)
    return "geometry";
  if (a.geometry.path && a.geometry.path != b.geometry.path &&
      (a.geometry.path->verbs != b.geometry.path->verbs || a.geometry.path->complete != b.geometry.path->complete ||
       (!a.geometry.path->complete &&
        (a.geometry.path->refusal != b.geometry.path->refusal || a.geometry.path->loose != b.geometry.path->loose)) ||
       !std::ranges::equal(std::as_bytes(std::span(a.geometry.path->points)), std::as_bytes(std::span(b.geometry.path->points)))))
    return "points";
  if (a.geometry.kind == eval::NodeGeometry::Kind::Trail &&  // C3 V7: the range, its head and window
      (a.geometry.first != b.geometry.first || a.geometry.last != b.geometry.last || a.geometry.head != b.geometry.head ||
       !same(a.geometry.head_point, b.geometry.head_point) || !same(a.geometry.window_bounds, b.geometry.window_bounds)))
    return "trail";
  if (!same(a.geometry.along, b.geometry.along)) return "samples";
  if (!same_bent(a.geometry, b.geometry)) return "how its rig bends it";
  if (!same(a.local_bounds, b.local_bounds) || !same(a.bounds, b.bounds)) return "bounds";
  return {};
}

[[noreturn]] void defect(std::int64_t frame, std::uint32_t steps, const std::string& what) {
  std::fprintf(stderr, "palladion: N1 frame %lld at %u shutter steps: %s\n", static_cast<long long>(frame), steps,
               what.c_str());
  std::abort();
}

/// What a worker's scene leaves stale at a frame under presence (Varies::needed_at): the values of the
/// steps nothing present there needs, which no step runs until something does. Per node, the
/// properties whose steps are not needed and whether its transform, paint and geometry steps are not;
/// per read, whether a step not needed takes it and none needed does.
struct Stale {
  std::vector<eval::PropertySet> properties;
  std::vector<char> transform, paint, opacity, geometry, gradient, read;
};

Stale stale_at(const OpenedScene::Impl& o, std::int64_t frame) {
  Stale st;
  const std::size_t count = o.e->nodes.size(), reads = o.resident.reads.size();
  st.properties.assign(count, {});
  st.transform.assign(count, 0);
  st.paint.assign(count, 0);
  st.opacity.assign(count, 0);
  st.geometry.assign(count, 0);
  st.gradient.assign(count, 0);
  st.read.assign(reads, 0);
  if (!o.varies->presence()) return st;
  std::vector<char> taken(reads, 0);
  for (std::uint32_t s : o.varies->ever()) {
    const eval::EvalStep& step = o.e->order[s];
    const bool needed = o.varies->needed_at(s, frame);
    // The scene's reads: a domain whose nodes read what lies outside it keeps its own (DomainState::reads).
    if (o.e->domains.empty() || o.e->domains[o.e->domain_of[step.node]].seen_from.empty())
      for (std::uint32_t r : step.reads)
        if (r < reads) (needed ? taken[r] : st.read[r]) = 1;
    if (needed) {
      // A paint step needed for its node's visibility alone: its opacity and stroke scale are stale.
      if (step.kind == eval::EvalStep::Kind::Paint) {
        bool in = false;
        for (const auto& [a, b] : o.varies->opacity_needed(step.node)) in = in || (a <= frame && frame < b);
        st.opacity[step.node] = !in;
      }
      continue;
    }
    switch (step.kind) {
      case eval::EvalStep::Kind::Property: st.properties[step.node].add(step.property); break;
      case eval::EvalStep::Kind::Transform: st.transform[step.node] = 1; break;
      case eval::EvalStep::Kind::Paint: st.paint[step.node] = 1; break;
      case eval::EvalStep::Kind::Geometry: st.geometry[step.node] = 1; break;
      case eval::EvalStep::Kind::Gradient: st.gradient[step.node] = 1; break;
      case eval::EvalStep::Kind::Content: break;  // it computes nothing
    }
  }
  for (std::size_t r = 0; r < reads; ++r) st.read[r] = st.read[r] && !taken[r];
  return st;
}

bool same_field(const eval::EvaluatedPaint::Field& a, const eval::EvaluatedPaint::Field& b) {
  const auto bits = [](const auto& x, const auto& y) { return std::memcmp(x.data(), y.data(), sizeof x) == 0; };
  const auto numbers = [](const eval::EvaluatedPaint::Field& f) { return std::array{f.from, f.to, f.width, f.height, f.offset, f.softness, f.grain_strength}; };
  const auto of = [](const eval::EvaluatedPaint::FieldSet& s) { return std::array{s.weight, s.low, s.high, s.softness_high}; };
  return bits(numbers(a), numbers(b)) && a.grain == b.grain && bits(a.grain_place, b.grain_place) && a.grain_size == b.grain_size && a.grain_u == b.grain_u && a.grain_v == b.grain_v && a.keeps_width == b.keeps_width &&
         std::ranges::equal(a.sets, b.sets, [&](const auto& x, const auto& y) {
           return x.picture == y.picture && x.distance == y.distance && x.softness == y.softness && bits(of(x), of(y));
         });
}

bool same_paint(const std::optional<eval::EvaluatedPaint>& a, const std::optional<eval::EvaluatedPaint>& b);
bool same_form(const eval::EvaluatedPaint::Form* a, const eval::EvaluatedPaint::Form* b) {
  if (!a || !b) return a == b;
  const auto bits = [](const auto& x, const auto& y) { return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), sizeof(x[0]) * x.size()) == 0); };
  const auto of = [](const eval::EvaluatedPaint::FormLight& l) {
    return std::array{l.lamp[0], l.lamp[1], l.lamp[2], l.at, l.softness, l.gain, l.reach, l.from, l.to, l.cut, l.rim_from, l.rim_to, l.grain, l.factor[0], l.factor[1], l.factor[2], l.sheen, double(l.on_base), l.shadowed, double(l.node)};
  };
  const auto shades = [&](const eval::EvaluatedPaint::FormCaster& x, const eval::EvaluatedPaint::FormCaster& y) {
    if (x.shadow != y.shadow || !x.stands != !y.stands || (x.stands && !bits(*x.stands, *y.stands))) return false;
    if (!std::ranges::equal(x.softer, y.softer, [](const auto& l, const auto& r) { return same_paint(*l, *r); })) return false;
    if (!x.picture != !y.picture || (x.picture && (x.lies != y.lies || x.far != y.far || x.inverse != y.inverse || x.lamp != y.lamp || x.over_all != y.over_all || !same_paint(*x.picture, *y.picture)))) return false;
    // A limb borrowed from a fill is made round when stood in a sheet. Its pieces may then be a fresh list.
    if (x.pieces != y.pieces && (!x.pieces || !y.pieces || !std::ranges::equal(*x.pieces, *y.pieces, [](const auto& a, const auto& b) {
          return a.shape == b.shape && a.from == b.from && a.to == b.to && a.flat == b.flat;
        }))) return false;
    return (x.picture || bits(x.marks->points, y.marks->points)) && bits(x.place, y.place) && bits(std::array{x.rise, x.alpha}, std::array{y.rise, y.alpha});
  };
  return a->wide_gain == b->wide_gain && a->wide == b->wide && bits(a->standing, b->standing) && a->pieces == b->pieces && bits(a->marks->points, b->marks->points) && bits(std::array{a->melt, a->stroke_reach, a->stroke_share, a->torn}, std::array{b->melt, b->stroke_reach, b->stroke_share, b->torn}) &&
         bits(std::array{a->shade[0], a->shade[1], a->shade[2], a->shade_sheen}, std::array{b->shade[0], b->shade[1], b->shade[2], b->shade_sheen}) && a->base_at_rest == b->base_at_rest &&
         !a->base == !b->base && (!a->base || same_paint(*a->base, *b->base)) &&
         bits(std::array{a->shadow_reach, a->shadow_softness, a->shadow_lift, a->shadow_spread}, std::array{b->shadow_reach, b->shadow_softness, b->shadow_lift, b->shadow_spread}) && std::ranges::equal(a->casters, b->casters, shades) &&
         a->strokes == b->strokes && a->strokes_u == b->strokes_u && a->strokes_v == b->strokes_v && bits(a->strokes_place, b->strokes_place) &&
         std::ranges::equal(a->lights, b->lights, [&](const auto& x, const auto& y) { return bits(of(x), of(y)) && bits(x.stops, y.stops); });
}

bool same_grain(const eval::EvaluatedPaint::Grain& a, const eval::EvaluatedPaint::Grain& b) {
  return a.image == b.image && std::memcmp(a.place.data(), b.place.data(), sizeof a.place) == 0 && a.size == b.size && a.wrap_u == b.wrap_u && a.wrap_v == b.wrap_v &&
         std::bit_cast<std::uint64_t>(a.strength) == std::bit_cast<std::uint64_t>(b.strength);
}

template <class Paint>
bool same_corners(const Paint& a, const Paint& b) {
  if (a.net != b.net || !a.corners != !b.corners) return false;
  if (a.corners == b.corners) return true;
  const auto &x = a.corners->points, &y = b.corners->points;
  return x.size() == y.size() && std::memcmp(x.data(), y.data(), x.size() * sizeof(double)) == 0;
}

bool same_paint(const std::optional<eval::EvaluatedPaint>& a, const std::optional<eval::EvaluatedPaint>& b) {
  if (!a || !b) return !a && !b;
  const auto bits = [](const auto& x, const auto& y) {
    return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), sizeof(x[0]) * x.size()) == 0);
  };
  static_assert(sizeof(eval::EvaluatedPaint::Stop) == 5 * sizeof(double));
  return a->kind == b->kind && bits(a->color, b->color) && bits(a->stops, b->stops) && a->spread == b->spread &&
         a->interpolation == b->interpolation && a->premultiplied == b->premultiplied && bits(a->place, b->place) &&
         bits(a->from, b->from) && bits(a->to, b->to) && a->source == b->source && a->shades == b->shades && bits(a->sigma, b->sigma) && bits(a->growth.by, b->growth.by) && bits(a->growth.horizon, b->growth.horizon) &&
         std::bit_cast<std::uint64_t>(a->alpha) == std::bit_cast<std::uint64_t>(b->alpha) &&
         std::bit_cast<std::uint64_t>(a->brightness) == std::bit_cast<std::uint64_t>(b->brightness) && bits(a->box, b->box) && a->tinted == b->tinted &&
         a->inverse == b->inverse && a->pixelated == b->pixelated && a->image == b->image && a->size == b->size && a->wrap_u == b->wrap_u &&
         a->wrap_v == b->wrap_v &&
         same_grain(a->grain, b->grain) && same_field(a->field, b->field) && same_form(a->form.get(), b->form.get()) && same_corners(*a, *b);
}

bool same_edge(const eval::EvaluatedEdge* a, const eval::EvaluatedEdge* b) {
  if (!a || !b) return a == b;
  const auto bits = [](const auto& x, const auto& y) { return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), sizeof(x[0]) * x.size()) == 0); };
  const auto of = [](const eval::EvaluatedEdge& e) { return std::array{e.softness, e.from, e.to}; };
  static_assert(sizeof(eval::EvaluatedEdge::Place) == 3 * sizeof(double));
  return bits(of(*a), of(*b)) && bits(a->places, b->places) && bits(a->stops, b->stops) && a->interpolation == b->interpolation && a->premultiplied == b->premultiplied &&
         same_grain(a->grain, b->grain) && same_corners(*a, *b);
}

/// The first difference between a scene a worker ran steps in (`a`) and the scene evaluated in
/// full at its instant (`b`), every value by its bits (read_varies_test.cpp's scene_difference,
/// with every read the full evaluation took compared, taken again or not: a kernel reads them). The
/// resident scene, which a worker of a package where nothing varies uses at every instant, holds
/// the first instant's time. Row W10 of D19's table: a node `inexact` names (under a moving view
/// group, no read node) is exempt in exactly its world, world bounds and stroke scale. Presence: what
/// `stale` names is exempt (its world bounds with its transform's or geometry's).
std::string scene_difference(const Scene& a, std::size_t count, const EvaluatedScene& b, bool resident,
                             const std::vector<char>& inexact, const Stale& stale) {
  auto bits = [](const auto& x, const auto& y) {
    return x.size() == y.size() && (x.empty() || std::memcmp(x.data(), y.data(), sizeof(x[0]) * x.size()) == 0);
  };
  auto same = [](double x, double y) { return std::bit_cast<std::uint64_t>(x) == std::bit_cast<std::uint64_t>(y); };
  auto same_bounds = [&](const eval::Bounds& x, const eval::Bounds& y) { return bits(x.min, y.min) && bits(x.max, y.max); };
  if (a.time != b.time && !resident) return "time";  // the resident scene serves every instant
  if (count != b.nodes.size()) return "node count";
  for (std::size_t i = 0; i < count; ++i) {
    const eval::EvaluatedNode &x = a.node(std::uint32_t(i)), &y = b.nodes[i];
    const std::string at = "node " + std::to_string(i) + ": ";
    const bool exempt = !inexact.empty() && inexact[i];
    const bool transform_stale = stale.transform[i] != 0, paint_stale = stale.paint[i] != 0,
               opacity_stale = paint_stale || stale.opacity[i] != 0, geometry_stale = stale.geometry[i] != 0;
    for (std::size_t k = 0; k < eval::kPropertyCount; ++k)
      if (!stale.properties[i].has(P(k)) && !bits(x.properties[k], y.properties[k]))
        return at + "property " + std::to_string(k);
    if (!transform_stale && ((!exempt && !bits(x.world, y.world)) || !bits(x.local, y.local))) return at + "transform";
    if ((!paint_stale && x.visible != y.visible) ||
        (!opacity_stale && (!same(x.opacity, y.opacity) || !same(x.within, y.within) || !same(x.brightness, y.brightness) ||
                            (!exempt && !same(x.stroke_scale, y.stroke_scale)))))
      return at + "paint";
    if (!stale.gradient[i]) {
      if (!x.paints != !y.paints) return at + "paints";
      if (x.paints && !(same_edge(x.paints->edge.get(), y.paints->edge.get()) && same_paint(x.paints->fill, y.paints->fill) && same_paint(x.paints->stroke, y.paints->stroke) &&
                         std::ranges::equal(x.paints->maps, y.paints->maps, [](const auto& p, const auto& q) { return same_paint(p, q); }) &&
                         std::ranges::equal(x.paints->shader, y.paints->shader, [&](const auto& p, const auto& q) { return bits(p, q); })))
        return at + "gradient";
    }
    if (geometry_stale) continue;
    if (!bits(x.paint_box, y.paint_box)) return at + "paint box";
    if (!x.along != !y.along || (x.along && !std::ranges::equal(*x.along, *y.along, same))) return at + "where its tables stand";
    if (x.embedding != y.embedding || x.domain != y.domain) return at + "embedding";
    if ((!exempt && !transform_stale && !same_bounds(x.bounds, y.bounds)) || !same_bounds(x.local_bounds, y.local_bounds))
      return at + "bounds";
    if (x.geometry.kind != y.geometry.kind || x.geometry.resource != y.geometry.resource ||
        !x.geometry.path != !y.geometry.path)
      return at + "geometry";
    if (!same(x.geometry.along, y.geometry.along)) return at + "samples";
    if (!same_bent(x.geometry, y.geometry)) return at + "how its rig bends it";
    if (x.geometry.kind == eval::NodeGeometry::Kind::Trail &&  // C3 V7: the range, its head and window by bits
        (x.geometry.first != y.geometry.first || x.geometry.last != y.geometry.last ||
         x.geometry.head != y.geometry.head || !bits(x.geometry.head_point, y.geometry.head_point) ||
         !same_bounds(x.geometry.window_bounds, y.geometry.window_bounds)))
      return at + "trail";
    if (x.geometry.path && x.geometry.path != y.geometry.path &&
        (x.geometry.path->verbs != y.geometry.path->verbs || !bits(x.geometry.path->points, y.geometry.path->points) ||
         !bits(x.geometry.path->widths, y.geometry.path->widths) ||
         x.geometry.path->complete != y.geometry.path->complete ||
         (!x.geometry.path->complete &&
          (x.geometry.path->refusal != y.geometry.path->refusal || x.geometry.path->loose != y.geometry.path->loose))))
      return at + "points";
  }
  if (a.reads.size() != b.reads.size()) return "read count";
  for (std::size_t r = 0; r < b.reads.size(); ++r)
    if (b.has_read[r] && !stale.read[r] && !same(a.reads[r], b.reads[r])) return "read " + std::to_string(r);
  return {};
}

std::string messages(const ir::Diagnostics& d) {
  std::string out;
  for (const ir::Diagnostic& x : d.items()) out += std::string(x.code->code) + ": " + x.message + "\n";
  return out;
}

bool finite(std::span<const float> v) {
  for (float x : v)
    if (!std::isfinite(x)) return false;
  return true;
}

}  // namespace

namespace {

/// The scenes a worker's frames read their layers from, one an instant of the shutter: kept from frame to frame, each moved to
/// the next frame's instant by the steps that can vary between the two, and never put back. What doesn't vary stands in the
/// resident scene.
class LayersKept final : public eval::LayerScenes {
 public:
  LayersKept(const OpenedScene::Impl& o, detail::Varies::Scratch& scratch) : o_(o), scratch_(scratch) {}

  void release() override {
    for (std::size_t k = 0; k < used_; ++k) scenes_[k]->own.views.reset();  // whole scenes, which the next instant makes anew
    used_ = 0;
    // Of a shutter of very many moments not all are kept.
    const std::size_t each = 1 + sizeof(eval::EvaluatedNode) * o_.layer_owned.size() + (sizeof(double) + 1) * o_.resident.reads.size() * std::max<std::size_t>(o_.e->domains.size(), 1);
    if (const std::size_t most = std::max<std::size_t>(4, kKept / each); scenes_.size() > most) scenes_.resize(most);
  }
  const Scene& at(std::int64_t t) override {
    for (std::size_t k = 0; k < used_; ++k)
      if (scenes_[k]->own.time == t) return *scenes_[k]->view;
    if (used_ == scenes_.size()) scenes_.push_back(made());
    One& s = *scenes_[used_++];
    if (s.stands && s.own.time == t) return *s.view;
    if (s.stands) o_.varies->layer_steps(s.own.time, t, scratch_, run_);
    else o_.varies->layer_steps(run_);
    s.stands = false;  // until all of them ran
    o_.e->stand_at(s.own, t);
    std::ranges::fill(s.own.has_read, 0);
    s.own.in_frame.clear();
    for (const std::uint32_t step : run_) o_.e->run_step(*s.view, step, t, {});
    s.stands = true;
    if (ir::self_check()) check(*s.view);
    return *s.view;
  }

  template <class F>
  void each(F&& f) const {
    for (const auto& s : scenes_) f(s->own);
  }

 private:
  struct One {
    EvaluatedScene own;
    std::unique_ptr<Scene> view;
    bool stands = false;
  };
  std::unique_ptr<One> made() const {
    auto s = std::make_unique<One>();
    o_.e->shell_of(o_.resident, s->own);
    s->own.nodes.reserve(o_.layer_owned.size());
    for (const std::uint32_t i : o_.layer_owned) s->own.nodes.push_back(o_.resident.nodes[i]);
    s->view = std::make_unique<Scene>(s->own, std::span<const eval::EvaluatedNode>(o_.resident.nodes), std::span<const std::int32_t>(o_.layer_place));
    return s;
  }

  /// What Impl::layer_run makes, against the full evaluation.
  void check(const Scene& s) const {
    const detail::EvalImpl& e = *o_.e;
    Stale others;
    others.properties.assign(e.nodes.size(), {});  // first those that it makes
    for (auto* of : {&others.transform, &others.paint, &others.opacity, &others.geometry, &others.gradient}) of->assign(e.nodes.size(), 1);
    // Of what the steps may read only what they took: a track takes the reads of its clip in force.
    const auto alone = e.run_at(s.time, {}, e.layer_run);
    for (const char took : alone->has_read) others.read.push_back(!took);
    for (const std::uint32_t k : e.layer_run) {
      const eval::EvalStep& step = e.order[k];
      switch (step.kind) {
        case eval::EvalStep::Kind::Property: others.properties[step.node].add(step.property); break;
        case eval::EvalStep::Kind::Transform: others.transform[step.node] = 0; break;
        case eval::EvalStep::Kind::Paint: others.paint[step.node] = others.opacity[step.node] = 0; break;
        case eval::EvalStep::Kind::Geometry: others.geometry[step.node] = 0; break;
        case eval::EvalStep::Kind::Gradient: others.gradient[step.node] = 0; break;
        case eval::EvalStep::Kind::Content: break;
      }
    }
    for (eval::PropertySet& p : others.properties)
      for (std::uint64_t& w : p.words) w = ~w;
    if (const std::string d = scene_difference(s, e.nodes.size(), e.evaluate(s.time), false, o_.inexact, others); !d.empty())
      defect(e.grid.frame_at(s.time), std::uint32_t(used_), "the scene its layers are read from differs from the full evaluation at " + std::to_string(s.time) + " Flicks: " + d);
  }

  static constexpr std::size_t kKept = std::size_t(256) << 20;  // bytes
  const OpenedScene::Impl& o_;
  detail::Varies::Scratch& scratch_;
  std::vector<std::unique_ptr<One>> scenes_;
  std::size_t used_ = 0;  // by this frame, the first so many
  std::vector<std::uint32_t> run_;
};

/// The scene that a worker reads the lights alone from, kept from instant to instant as those of the layers are
/// (OpenedScene::Impl::light_steps).
class LightsKept {
 public:
  explicit LightsKept(const OpenedScene::Impl& o) : o_(o) {
    o_.e->shell_of(o_.resident, own_);
    own_.nodes.reserve(o_.light_owned.size());
    for (const std::uint32_t i : o_.light_owned) own_.nodes.push_back(o_.resident.nodes[i]);
    view_ = std::make_unique<Scene>(own_, std::span<const eval::EvaluatedNode>(o_.resident.nodes), std::span<const std::int32_t>(o_.light_place));
  }
  const Scene& at(std::int64_t t, detail::Varies::Scratch& scratch) {
    if (stands_ && own_.time == t) return *view_;
    if (stands_) o_.varies->part_steps(o_.light_steps, own_.time, t, scratch, run_);
    else o_.varies->part_steps(o_.light_steps, run_);
    stands_ = false;  // until all of them ran
    o_.e->stand_at(own_, t);
    std::ranges::fill(own_.has_read, 0);
    own_.in_frame.clear();
    for (const std::uint32_t step : run_) o_.e->run_step(*view_, step, t, {});
    stands_ = true;
    return *view_;
  }
  void release() { own_.views.reset(); }  // whole scenes, which the next frame makes anew

 private:
  const OpenedScene::Impl& o_;
  EvaluatedScene own_;
  std::unique_ptr<Scene> view_;
  bool stands_ = false;
  std::vector<std::uint32_t> run_;
};

/// Every light finite, every panel's sides at right angles (validate_snapshot's rules).
bool sound_lights(const Scene3& s) {
  const auto finite_all = [](const auto& values) { return std::ranges::all_of(values, [](const auto& v) { return ir::finite_light(v); }); };
  return std::ranges::all_of(s.lamps, [&](const Lamp& l) {
           return finite_all(l.value.values) && (l.kind != schema::LightKind::Rectangle || std::ranges::all_of(l.value.values, [](const LampValue& v) { return ir::square_panel(v.place); }));
         }) &&
         finite_all(s.sky.values) && finite_all(s.fill.values) && finite_all(s.sent.light.values) && (!s.picture || finite_all(s.picture->value.values));
}

}  // namespace

struct Worker::State {
  Views views;  // who describes them, but by default `own_views`, by OpenedScene::views()
  std::vector<std::optional<Worker>> own_views;
  std::shared_ptr<const FrameDescription> seen_in(std::uint32_t node, std::int64_t frame, const eval::Shutter& shutter, bool layers, ir::Diagnostics& d) {
    if (views) return views(node, frame, shutter, layers, d);
    const auto at = std::ranges::find(o.views, node, &OpenedScene::View::node);
    if (at == o.views.end()) return nullptr;
    own_views.resize(o.views.size());
    auto& by = own_views[std::size_t(at - o.views.begin())];
    if (!by) by.emplace(at->scene);
    return by->describe(frame, shutter, d, layers);
  }
  bool bare = false;  // it describes the key views' scenes (OpenedScene::Impl::key_scenes), which have none themselves
  std::vector<detail::Drawn3> drew;  // of the last frame described: its 3D draws, where a light from all round asks
  std::array<double, 3> origin{};    // and where its space's origin is in the world
  std::shared_ptr<const OpenedScene> scene;
  const OpenedScene::Impl& o;
  detail::Varies::Scratch scratch;
  LayersKept layers_kept{o, scratch};
  std::optional<LightsKept> lights_kept;
  // The one scene (D6, M3d): its own nodes (OpenedScene::Impl::owned), reads and time, and its view
  // over the resident scene's nodes; what its advances changed; and per shutter step the records
  // kept (made at first need, by index).
  std::unique_ptr<EvaluatedScene> own;
  std::unique_ptr<Scene> view;
  detail::Clock clock;
  std::vector<detail::Kept> kept;
  detail::Kept none;  // a package in which nothing varies: no node to keep
  std::vector<detail::KeptPicture> pictures;  // by OpenedScene::Impl::picture_slot
  std::vector<std::uint32_t> inline_guess;  // the resources under path operations the last frame drew inline
  std::vector<std::uint32_t> rerun;
  std::vector<std::uint32_t> fresh;  // the steps a scene copied from the resident scene runs
  // What a frame's moves run again, asked of Varies before the writer moves the scene (plan_within, plan_first):
  // `first_hop` from the scene's instant to the shutter's first, where the two differ (`asked`); and `within` for every
  // move between instants of `shutter`, asked once for them all, since what moves mostly moves all the way through.
  struct Hop {
    std::int64_t from = 0, to = 0;
    bool asked = false;
    std::vector<std::uint32_t> run;
  } first_hop;
  detail::Span shutter{0, 0};
  std::vector<std::uint32_t> within;
  // The scene's instant is own->time but after open(), until the next advance: then only Varies::opening_steps are at
  // own->time, and every other step at `rest`, or at none in a scene just made.
  bool opened = false;
  std::optional<std::int64_t> rest;
  std::vector<std::uint32_t> opening_run, joined;
  WorkerCounts counts;
  detail::Memos memos;
  /// The geometry memo's gate, by geometry slot (D7). A node whose step missed the memo kMissRun times running is run
  /// past it for a stretch of its runs: no key, no lookup, no entry, so no narrowing or cut memo for its paths either
  /// (their keys start from the geometry key). A probe at the stretch's end that misses again doubles the stretch, up
  /// to kSkipFirst << kLevels runs; one that hits opens the gate. A path that is a formula of a running clock never
  /// repeats: keyed, each of its steps paid a hash, a miss and a put that evicted a cold entry another node might hit.
  /// What the gate changes is the memos' cost alone: a step run past the memo writes what a miss writes.
  struct Gate {
    std::uint32_t skip = 0;  // runs left past the memo
    std::uint16_t misses = 0;  // misses running
    std::uint8_t level = 0;  // probes missed since the gate last opened
  };
  static constexpr std::uint16_t kMissRun = 8;
  static constexpr std::uint32_t kSkipFirst = 16;
  static constexpr std::uint8_t kLevels = 6;
  std::vector<Gate> gates;
  Leaf4Hasher leaves;  // the Draw2 lists' leaves of four (D18), its accumulators kept across frames
  detail::PathHasher paths;  // the hashes of the paths written into a block (D20), its accumulators likewise
  std::unique_ptr<detail::LayerRule> layers;  // at the first frame described with them
  std::unique_ptr<detail::StillCards> cards;
  detail::ResidentView resident_view;  // the resident scene, read through a view (D6)
  // This worker's hold on the generation of the resident slots it last read (detail::ResidentHold),
  // and that generation's epoch: weak, so emptied slots are freed once no frame or description pins
  // them (the opened scene keeps the hold while its generation is current). A frame takes one
  // reference, on this hold's own lines, and its description keeps it.
  std::weak_ptr<const detail::ResidentHold> hold;
  std::uint64_t epoch = ~std::uint64_t(0);
  /// D20: this worker's blocks; its last frame's, whose 2D records its next frame may keep (Writer::keep), held until
  /// that frame is written, and null where it wrote none; and that frame's serial.
  std::shared_ptr<FrameBlocks> blocks = std::make_shared<FrameBlocks>();
  std::shared_ptr<FrameBlock> last_block;
  std::uint64_t block_serial = 0;
  std::int64_t frame = 0;  // the frame being described, for a defect's message
  std::uint32_t steps = 0;

  bool time_steps = false;
  bool stretch_bound = true;
  bool formulas = true;
  bool memo_gate = true;
  bool all_light = false;
  double layer_least = 0;
  eval::FormulaTable table;             // the formulas' values at the instants expected
  std::vector<std::int64_t> expected;   // those instants

  /// Tells the table the instants asked next. The scene's first frames asked one instant at a time do not
  /// pay for finding its formulas.
  void expect(std::vector<std::int64_t> times) {
    expected = std::move(times);
    if (!formulas || expected.empty()) return;
    if (!table.used()) {
      if (expected.size() < 2 && o.alone.load(std::memory_order_relaxed) < 8) {
        o.alone.fetch_add(1, std::memory_order_relaxed);
        return;
      }
      table.use(o.formulas());
    }
    table.expect(0, expected);
    for (std::uint32_t d = 1; d < o.e->domains.size(); ++d)
      if (table.of(d)) table.expect(d, o.e->shown_at(d, expected));
  }

  State(std::shared_ptr<const OpenedScene> s, const WorkerOptions& options)
      : scene(std::move(s)), o(scene->impl()), scratch(o.varies->scratch()), resident_view(o),
        time_steps(options.time_steps), stretch_bound(options.stretch_bound), formulas(options.formulas),
        memo_gate(options.memo_gate), all_light(options.all_light), layer_least(options.layer_least) {
    memos.geometry.bound(options.memo_entries, options.memo_bytes);
    memos.narrow.bound(options.memo_entries, options.memo_bytes);
    memos.cut.bound(options.memo_entries, options.memo_bytes);
    memos.lattice.bound(options.memo_entries, options.memo_bytes);
    o.e->walkers.fetch_add(1, std::memory_order_relaxed);
  }
  ~State() {
    o.e->walkers.fetch_sub(1, std::memory_order_relaxed);
    last_block.reset();
    blocks->close();
    o.release(hold);
  }
  State(const State&) = delete;
  State& operator=(const State&) = delete;

  static std::shared_ptr<const FrameDescription> describe_in(State&, std::int64_t frame, const eval::Shutter&, ir::Diagnostics&, bool layers = false, bool cards = false,
                                                             std::span<const ir::Hash> drawn = {}, Shade shade = Shade::AtSteps);
  std::shared_ptr<const FrameDescription> oracle(std::int64_t frame, const eval::Shutter&, bool layers, Shade shade = Shade::AtSteps);
  /// The first of the frames that are alike with `frame` and follow one another up to it (OpenedScene::runs). What goes by a
  /// frame's number goes by this one's, so that they stay alike.
  std::int64_t first_alike(std::int64_t frame, const eval::Shutter& shutter) const;
  /// The light from all round of a frame `d` whose 3D draws are `drawn` and whose origin is at `at` in the world; null
  /// where a key view cannot be described.
  std::shared_ptr<const Around> around_of(const FrameDescription& d, std::span<const detail::Drawn3> drawn,
                                          const std::array<double, 3>& at, std::int64_t frame);

  /// Runs step s of Impl::order at t in scene ss: a geometry step N1 has the input list of
  /// through the memo, any other as it is; and marks what the step makes the kept records read.
  void run(std::uint32_t s, std::int64_t t) {
    const Scene& sc = *view;
    const eval::EvalStep& step = o.e->order[s];
    const std::uint32_t i = step.node;
    const std::int32_t g = o.geometry_slot[i];
    if (step.kind == eval::EvalStep::Kind::Geometry && g >= 0) {
      // The table's points first: they cost less than the memo's key, so no memo is asked and none keeps them. The
      // path is left unkeyed as one the gate ran past is (through_memo), so the narrowing keeps it once it holds; the
      // table's bits are the interpreter's (formulas.h), so its key names the same path by either route. The memo's
      // gate then covers what the table does not hold.
      if (table.holds_path(s, o.e->instant_of(sc, i))) {
        o.e->run_step(sc, s, t, {}, &table);
        clock.identity[std::size_t(g)] = {};
        if (memos.geometry.on()) {
          clock.unkeyed_step[std::size_t(g)] = s + 1;
          clock.unkeyed_at[std::size_t(g)] = clock.advance;
        }
      } else if (!memos.geometry.on() || !through_memo(s, t, std::size_t(g))) {
        o.e->run_step(sc, s, t, {});
        clock.identity[std::size_t(g)] = {};
      }
    } else {
      o.e->run_step(sc, s, t, {}, &table);
    }
    // A rank's or an order's step moves its node in the paint order and nothing a record or a local
    // holds (D6): no field of a Draw2 reads ZIndex, PaintRank or Order, which only the paint order
    // reads (eval/paint_order.h; and Order the node's visibility, its paint step's), so its records
    // and scene maps hold and its mover is placed again from the scene. The self-check's from-scratch comparison of
    // every description holds this to the oracle (AFrameWhereOnlyARankMovesKeepsItsRecords).
    if (step.kind == eval::EvalStep::Kind::Property && (step.property == P::ZIndex || step.property == P::PaintRank || step.property == P::Order)) {
      if (const std::int32_t m = o.mover_at[i]; m >= 0) clock.movers[std::size_t(m)].dirty = true;
      return;
    }
    if (step.kind == eval::EvalStep::Kind::Content) {  // the picture of the node shows something else now
      clock.content_at[std::size_t(o.picture_slot[i])] = clock.advance;
      if (const std::int32_t d = o.draw_slot[i]; d >= 0 && o.e->nodes[i].flat_copies()) clock.changed_at[std::size_t(d)] = clock.advance;  // its draws are its copies'
      return;
    }
    // Nor does a fade of what a node draws as one: the step's groups hold it, made again at every walk.
    if (step.kind == eval::EvalStep::Kind::Property && step.property == P::LayerOpacity) return;
    if (const std::int32_t d = o.draw_slot[i]; d >= 0) {
      // A draw in view's own transform and paint steps follow the view group's, which its records
      // do not read (D18): moved, and kept where what they read holds (Writer::still_holds).
      const bool moves = o.moves_only[i] && (step.kind == eval::EvalStep::Kind::Transform ||
                                             step.kind == eval::EvalStep::Kind::Paint);
      (moves ? clock.moved_at : clock.changed_at)[std::size_t(d)] = clock.advance;
    }
    if (step.kind == eval::EvalStep::Kind::Property) {
      clock.local_at[std::size_t(o.place[i])] = clock.advance;
      if (o.above_view[i] && (step.property == P::Opacity || step.property == P::Visible || step.property == P::Brightness))
        clock.above_at = clock.advance;
    }
    if (std::int32_t(s) == o.view_transform)
      for (std::uint32_t slot : o.lattice_slots) clock.changed_at[slot] = clock.advance;
  }

  /// The geometry step of slot g through the memo, unless its gate is shut (Gate): false then, and the step is the
  /// caller's to run.
  bool through_memo(std::uint32_t s, std::int64_t t, std::size_t g) {
    clock.unkeyed_step[g] = 0;
    if (!memo_gate) {
      geometry(s, t, g);
      return true;
    }
    Gate& gate = gates[g];
    if (gate.skip) {
      --gate.skip;
      ++counts.memo_gated;
      clock.unkeyed_step[g] = s + 1;  // its path is keyed where it is drawn once it holds (Writer::identity_of)
      clock.unkeyed_at[g] = clock.advance;
      return false;
    }
    if (geometry(s, t, g)) {
      gate = {};
    } else if (++gate.misses >= kMissRun) {
      gate.skip = kSkipFirst << gate.level;
      gate.level = std::uint8_t(std::min<int>(gate.level + 1, kLevels));
      gate.misses = kMissRun - 1;  // the probe at the stretch's end decides alone
    }
    return true;
  }

  /// A geometry step through the first-level memo (D7): its reads taken as run_step takes them,
  /// then its whole effect from the memo, or the step run and its effect kept. True on a hit.
  bool geometry(std::uint32_t s, std::int64_t t, std::size_t g) {
    const Scene& sc = *view;
    const eval::EvalStep& step = o.e->order[s];
    const std::uint32_t i = step.node;
    const eval::NodePrep& p = o.e->nodes[i];
    const Scene its = o.e->seen_by(sc, i);
    if (!step.reads.empty()) o.e->take_reads(step, its, o.e->activation_at(sc, i, {}));
    const ir::Hash key = geometry_key(o, its, step);
    clock.identity[g] = key;
    if (const detail::GeometryEffect* hit = memos.geometry.find(key)) {
      apply(*hit, p, node_to_write(sc, i));
      if (ir::self_check()) {  // the hit made again without the memo (D4)
        const eval::EvaluatedNode from_memo = node(sc, i);
        o.e->run_step(sc, s, t, {});
        if (const std::string d = effect_difference(from_memo, node(sc, i)); !d.empty())
          defect(frame, steps,
                 "the geometry memo's hit for node " + std::to_string(i) + " at " + std::to_string(t) +
                     " Flicks differs from the step run again (" + d + "): a missing input in its key");
      }
      return true;
    }
    o.e->run_step(sc, s, t, {});
    const eval::EvaluatedNode& n = node(sc, i);
    detail::GeometryEffect effect{n.geometry, n.local_bounds, p.chooses && !p.chosen(n), n.paint_box};
    const std::size_t size = bytes_of(effect);
    memos.geometry.put(key, std::move(effect), size);
    return false;
  }

  /// The one maker of a worker's scene (D6): exactly the owned nodes (OpenedScene::Impl::owned),
  /// each the resident scene's copy, with the resident scene's time and reads, and its view over
  /// the resident scene's nodes through the shared place index (checked at open).
  void owned_scene() {
    ++counts.scene_copies;
    own = std::make_unique<EvaluatedScene>();
    o.e->shell_of(o.resident, *own);
    own->waited = false;
    own->nodes.reserve(o.owned.size());
    for (std::uint32_t i : o.owned) own->nodes.push_back(o.resident.nodes[i]);
    view = std::make_unique<Scene>(*own, std::span<const eval::EvaluatedNode>(o.resident.nodes),
                                   std::span<const std::int32_t>(o.place));
    clock.changed_at.assign(o.draw_slots, 0);
    clock.moves = std::any_of(o.moves_only.begin(), o.moves_only.end(), [](char x) { return x != 0; });
    if (clock.moves) clock.moved_at.assign(o.draw_slots, 0);
    clock.identity.assign(o.geometry_slots, {});
    gates.assign(o.geometry_slots, {});
    clock.unkeyed_step.assign(o.geometry_slots, 0);
    clock.unkeyed_at.assign(o.geometry_slots, 0);
    clock.local_at.assign(o.owned.size(), 0);
    clock.content_at.assign(o.picture_slots, 0);
    clock.movers.assign(o.movers.size(), {});
  }

  /// The records kept for shutter step k, made at first need (sized for the frame before its first
  /// advance, so a pointer to one stays valid through the frame).
  detail::Kept& kept_at(std::size_t k) {
    detail::Kept& kp = kept[k];
    if (kp.nodes.empty() && o.draw_slots) {
      kp.nodes.assign(o.draw_slots, {});
    }
    return kp;
  }

  /// Asks Varies what frame `f` runs again between any two of its instants `times`; whether that is anything.
  bool plan_within(std::int64_t f, std::span<const std::int64_t> times) {
    shutter = {times.front(), times.back()};
    within.clear();
    if (times.size() > 1) asking([&] { o.varies->steps(f, shutter, scratch, within); });
    return !within.empty();
  }
  /// And what the move to the first of them, `t`, does. The queries read only Varies' tables, so asked before the writer
  /// starts they keep them in cache, which the walk and the hash evict.
  void plan_first(std::int64_t t) {
    const std::int64_t from = !own ? t : opened && rest ? *rest : own->time;  // a scene made at t needs no query to reach it
    first_hop.from = from, first_hop.to = t, first_hop.asked = t != from && !o.varies->ever().empty();
    if (first_hop.asked) asking([&] { o.varies->steps(from, t, scratch, first_hop.run); });
  }
  template <class F>
  void asking(F&& f) {
    const auto v0 = std::chrono::steady_clock::now();
    f();
    counts.varies_ns += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - v0).count());
  }

  /// The scene at the frame's opening t, for what is read there: made from the resident scene, or moved from its instant,
  /// by the steps that those reads need. Before the frame's first advance.
  const Scene* open(std::int64_t t) {
    ++counts.openings;
    if (!own) {
      owned_scene();
      rest.reset();
      o.varies->opening_steps(t, opening_run);
    } else {
      if (!opened) rest = own->time;  // else a frame that threw left it so
      o.varies->opening_steps(own->time, t, scratch, opening_run);
    }
    opened = true;
    run_all(opening_run, t);
    return view.get();
  }

  /// Runs `steps` at t in the scene, which is then at t.
  void run_all(const std::vector<std::uint32_t>& steps, std::int64_t t) {
    using Clock = std::chrono::steady_clock;
    EvaluatedScene& sc = *own;
    o.e->stand_at(sc, t);
    if (steps.empty()) return;
    // As evaluate_steps: each step that runs again takes its reads anew, and no framed product
    // of the previous instant is kept.
    std::fill(sc.has_read.begin(), sc.has_read.end(), 0);
    sc.in_frame.clear();
    ++clock.advance;
    const auto t0 = Clock::now();
    for (std::uint32_t s : steps) {
      const eval::EvalStep& step = o.e->order[s];
      const bool under = o.e->nodes[step.node].in_view;
      const int c = under && step.kind == eval::EvalStep::Kind::Transform ? 0
                    : under && step.kind == eval::EvalStep::Kind::Paint   ? 1
                                                                          : 2;
      ++counts.steps_by_class[c];
      if (!time_steps) {
        run(s, t);
        continue;
      }
      const auto a = Clock::now();
      run(s, t);
      counts.steps_ns_by_class[c] += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - a).count());
    }
    counts.advance_ns += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - t0).count());
    counts.steps_run += steps.size();
  }

  /// The scene at instant t: made from the resident scene with every step that can vary run, or
  /// moved from its instant by the steps that can vary between the two; null when nothing can vary.
  const Scene* advance(std::int64_t t) {
    // Nothing can vary: every record and the whole overlay are resident, so nothing writes into
    // the scene and it serves every frame uncopied.
    if (o.varies->ever().empty()) return nullptr;
    using Clock = std::chrono::steady_clock;
    if (own && !opened && own->time == t) return view.get();
    const auto v0 = Clock::now();
    const std::vector<std::uint32_t>* run_list = &rerun;
    if (!own || (opened && !rest)) {
      if (!own) owned_scene();
      o.varies->needed(t, fresh);  // every step something present at t needs
      run_list = &fresh;
    } else {
      const std::int64_t from = opened ? *rest : own->time;
      const auto inside = [&](std::int64_t x) { return shutter.t0 <= x && x <= shutter.t1; };
      if (first_hop.asked && first_hop.from == from && first_hop.to == t) run_list = &first_hop.run;
      else if (inside(from) && inside(t)) run_list = &within;
      else o.varies->steps(from, t, scratch, rerun);
      if (opened) {  // and what stands at the opening, from there
        o.varies->opening_steps(own->time, t, scratch, opening_run);
        joined.clear();
        std::ranges::set_union(*run_list, opening_run, std::back_inserter(joined));
        run_list = &joined;
      }
    }
    opened = false;
    counts.varies_ns += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - v0).count());
    run_all(*run_list, t);
    return view.get();
  }
};

Worker::Worker(std::shared_ptr<const OpenedScene> scene, const WorkerOptions& options)
    : s_(std::make_unique<State>(std::move(scene), options)) {}
Worker::~Worker() = default;
Worker::Worker(Worker&&) noexcept = default;
Worker& Worker::operator=(Worker&&) noexcept = default;

std::shared_ptr<const FrameBlocks> Worker::blocks() const { return s_->blocks; }

WorkerCounts Worker::counts() const {
  WorkerCounts c = s_->counts;
  c.geometry = s_->memos.geometry.counts();
  c.narrow = s_->memos.narrow.counts();
  c.cut = s_->memos.cut.counts();
  c.lattice = s_->memos.lattice.counts();
  c.blocks = s_->blocks->counts();
  return c;
}

void Worker::expect(std::span<const std::int64_t> frames, const eval::Shutter& shutter) {
  const eval::SceneEvaluator& ev = *s_->o.evaluator;
  std::vector<std::int64_t> times;
  if (shutter.fault().empty())
    for (std::int64_t f : frames)
      if (ev.grid().frame_in_range(f))
        for (std::int64_t t : ev.step_times(f, shutter)) times.push_back(t);
  s_->expect(std::move(times));
}

void Worker::empty_memos() {
  s_->memos.geometry.clear();
  s_->memos.narrow.clear();
  s_->memos.cut.clear();
  s_->memos.lattice.clear();
}

std::size_t Worker::state_bytes() const {
  const StateParts p = state_parts();
  return p.fixed + p.nodes + p.node_paths + p.slots + p.records + p.record_paths + p.lists + p.blocks;
}

Worker::StateParts Worker::state_parts() const {
  // The geometry a memo holds is the memo's (counts() gives its bytes), and the resident scene's is
  // the opened scene's; any other allocation the worker holds is counted once, wherever it is
  // reached from (a step scene's path, a kept record's narrowed path, the same in several steps).
  StateParts out;
  std::unordered_set<const void*> counted;
  const detail::Memos& memos = s_->memos;
  memos.geometry.each([&](const detail::GeometryEffect& g) { counted.insert(g.geometry.path.get()); });
  memos.narrow.each([&](const std::optional<GeometryRef>& g) {
    if (g) counted.insert(g->path.get());
  });
  memos.cut.each([&](const detail::CutEntry& c) { counted.insert(c.drawn.get()); });
  memos.lattice.each([&](const std::vector<detail::LatticeLine>& lines) {
    for (const detail::LatticeLine& l : lines)
      if (l.geometry) counted.insert(l.geometry->path.get());
  });
  for (const eval::EvaluatedNode& n : s_->o.resident.nodes) counted.insert(n.geometry.path.get());
  counted.erase(nullptr);
  auto once = [&](const void* p) { return p && counted.insert(p).second; };
  // The state itself, its scenes' slots, and the resident view's own tables (its time, reads and
  // framed products, which the view keeps apart from the published scene).
  out.fixed = sizeof(State) - sizeof(Leaf4Hasher) + s_->leaves.bytes() - sizeof(detail::PathHasher) + s_->paths.bytes() + s_->kept.capacity() * sizeof(detail::Kept) +
              s_->inline_guess.capacity() * sizeof(std::uint32_t) + s_->table.bytes() +
              s_->expected.capacity() * sizeof(std::int64_t);
  const EvaluatedScene& shell = s_->resident_view.shell;
  out.fixed += sizeof(Scene) + shell.reads.capacity() * sizeof(double) + shell.has_read.capacity() +
               shell.in_frame.size() * (sizeof(eval::Mat4) + 32);
  auto kept_bytes = [&](const detail::Kept& k) {
    out.slots += k.nodes.capacity() * sizeof(detail::Kept::Node) +
                 k.node_stretches.capacity() * sizeof(detail::Kept::NodeStretch) +
                 k.plains.capacity() * sizeof(detail::PlainForm);
    out.lists += k.pieces.capacity() * sizeof(detail::Kept::Piece) + k.groups.capacity() * sizeof(ir::Hash) +
                 k.leaves.capacity() * sizeof(std::vector<ir::Hash>);
    for (const std::vector<ir::Hash>& l : k.leaves) out.lists += l.capacity() * sizeof(ir::Hash);
    for (const detail::Kept::Node& n : k.nodes) {
      if (n.block || !once(n.draws.get())) continue;  // in the last frame's block, or an older one that is gone
      out.records += sizeof(std::vector<Draw2>) + n.count * sizeof(Draw2);
      out.kept_records += n.count;
      for (const Draw2& x : n.records())
        if (const Path32* p = x.geometry.path.get(); once(p))
          out.record_paths += sizeof(Path32) + p->verbs.capacity() + p->points.capacity() * sizeof(Vec2) + p->widths.capacity() * sizeof(float);
    }
  };
  const auto scene_bytes = [&](const EvaluatedScene& of) {  // its own nodes only (D6)
    out.nodes += sizeof(EvaluatedScene) + sizeof(Scene) + of.nodes.capacity() * sizeof(eval::EvaluatedNode) +
                 of.reads.capacity() * sizeof(double) + of.has_read.capacity() +
                 of.in_frame.size() * (sizeof(eval::Mat4) + 32);
    for (const eval::EvaluatedNode& n : of.nodes)
      if (const eval::EvaluatedPath* p = n.geometry.path.get(); once(p))
        out.node_paths += sizeof(eval::EvaluatedPath) + p->verbs.capacity() + (p->points.capacity() + p->widths.capacity()) * sizeof(double);
  };
  if (s_->own) ++out.step_scenes, scene_bytes(*s_->own);
  s_->layers_kept.each(scene_bytes);
  const detail::Clock& c = s_->clock;
  out.slots += (c.changed_at.capacity() + c.moved_at.capacity() + c.local_at.capacity()) * sizeof(std::uint64_t) +
               c.identity.capacity() * sizeof(ir::Hash) + c.movers.capacity() * sizeof(detail::Clock::Placed) +
               c.unkeyed_step.capacity() * sizeof(std::uint32_t) + c.unkeyed_at.capacity() * sizeof(std::uint64_t) +
               s_->gates.capacity() * sizeof(State::Gate);
  for (const detail::Kept& k : s_->kept) {
    // A step with no varying draw slot can still keep a list (a moving group over resident draws).
    if (!k.nodes.empty() || k.has_list) ++out.kept_steps;
    kept_bytes(k);
  }
  kept_bytes(s_->none);
  out.blocks = (s_->last_block ? s_->last_block->used() : 0) + s_->blocks->counts().spare_bytes;
  const detail::Varies::Scratch& x = s_->scratch;
  out.fixed += x.properties.capacity() * sizeof(x.properties[0]) + x.geometry.capacity() * sizeof(x.geometry[0]) + x.transform.capacity() + x.paint.capacity() +
               x.transform_carried.capacity() + x.paint_carried.capacity() + x.paint_vo.capacity() + x.step.capacity() + x.read.capacity() + x.touched_reads.capacity() * sizeof(std::uint32_t) +
               (s_->rerun.capacity() + s_->fresh.capacity()) * sizeof(std::uint32_t) +
               (s_->first_hop.run.capacity() + s_->within.capacity()) * sizeof(std::uint32_t) + (s_->opening_run.capacity() + s_->joined.capacity()) * sizeof(std::uint32_t);
  if (const auto h = s_->hold.lock()) out.fixed += h->held3.capacity() * sizeof(h->held3[0]) + h->inside3.capacity() * sizeof(h->inside3[0]) + h->held_cards.capacity() * sizeof(h->held_cards[0]);
  if (s_->layers) out.fixed += s_->layers->bytes();
  if (s_->cards) out.fixed += s_->cards->bytes();
  out.owned_nodes = s_->o.owned.size();
  out.draw_slots = s_->o.draw_slots;
  return out;
}

namespace {

/// Whether light from all round falls on anything of the frame that things darken. Such light has a fill in it, or what
/// those things send on (eval's frame_light.h), or is of a sky that casts shadows: one that casts none arrives whole. Or something is
/// polished: what stands about it is seen in it, whatever light there is; in a flat scene (AroundTimes::flat), as clean mathematics is, in
/// metals alone.
bool lit_around(const OpenedScene::Impl& o, const Scene3& s) {
  return (!s.fill.dark() || !s.sent.places.empty() || (!s.sky.dark() && o.around->times(o).sky()) ||
          ((!s.lamps.empty() || !s.sky.dark()) && may_mirror(s, !o.around->times(o).flat(), o.around->times(o).flat()))) &&
         std::ranges::any_of(s.runs, [](const Scene3::Placed& p) { return p.run->lit; });
}

}  // namespace

void Worker::show_views(Views by) { s_->views = std::move(by); }

std::shared_ptr<const FrameDescription> Worker::describe_oracle(std::int64_t frame,
                                                                const eval::Shutter& shutter) const {
  return s_->oracle(frame, shutter, false);
}

std::shared_ptr<const FrameDescription> Worker::State::oracle(std::int64_t frame, const eval::Shutter& shutter, bool layers, Shade shade) {
  const eval::SceneEvaluator& ev = *o.evaluator;
  if (!shutter.fault().empty() || !ev.grid().frame_in_range(frame)) return nullptr;
  eval::FrameLayers stand(*o.e, frame, shutter, true);
  const std::vector<std::int64_t>& times = stand.times();
  const std::int64_t opens = stand.opens();
  std::vector<EvaluatedScene> full;
  full.reserve(times.size());
  for (std::int64_t t : times) full.push_back(o.e->evaluate(t));
  EvaluatedScene opening = opens == times[0] ? full[0] : o.e->evaluate(opens);
  const Scene opening_view(opening);
  std::vector<std::unique_ptr<Scene>> views;
  for (EvaluatedScene& f : full) views.push_back(std::make_unique<Scene>(f));
  WorkerCounts counts;
  detail::FrameContext ctx;
  ctx.frame = frame;
  ctx.steps = shutter.steps;
  ctx.counts = &counts;
  ctx.oracle = true;
  ctx.all_light = all_light;
  if (stand.any()) ctx.stand = &stand;
  ctx.opens = opens;
  ir::Diagnostics unsaid;  // by the frame itself
  if (!o.views.empty() && !bare) ctx.view = [&](std::uint32_t node, std::int64_t of) { return seen_in(node, of, shutter, layers, unsaid); };
  ctx.opening = [&] { return &opening_view; };
  std::optional<EvaluatedScene> middle;
  std::optional<Scene> at_middle;
  if (shade == Shade::AtMiddle) ctx.shading = [&] {
    middle.emplace(o.e->evaluate(eval::step_time(ev.grid(), frame, {3, shutter.angle}, 1)));
    return &at_middle.emplace(*middle);
  };
  detail::Writer w(o, views.size(), [&](std::size_t k) -> const Scene* { return views[k].get(); }, times, ctx);
  auto d = w.run(scene);
  if (d && !bare && lit_around(o, *d->scene3)) {
    d->around = around_of(*d, w.drawn(), w.origin(), first_alike(frame, shutter));
    if (!d->around) return nullptr;
    d->digest = digest_with(d->digest, *d->around);
  }
  return d;
}

std::int64_t Worker::State::first_alike(std::int64_t frame, const eval::Shutter& shutter) const {
  std::vector<OpenedScene::Run> runs;
  for (std::int64_t back = 1;; back *= 16) {
    const std::int64_t from = std::max<std::int64_t>(0, frame - back);
    o.varies->runs(from, frame + 1, shutter, runs);
    if (runs.empty()) return frame;
    if (from == 0 || runs.back().first > from) return runs.back().first;
  }
}

std::shared_ptr<const Around> Worker::State::around_of(const FrameDescription& d, std::span<const detail::Drawn3> drawn,
                                                       const std::array<double, 3>& at, std::int64_t f) {
  const detail::AroundTimes& times = o.around->times(o);
  const std::size_t which = times.stretch_at(f);
  const detail::AroundTimes::Stretch& stretch = times.stretches()[which];
  const auto still_in = [&](const Scene3& t, std::span<const detail::Drawn3> of) {
    std::vector<std::uint8_t> out(t.draw_count);
    t.each_draw([&](std::uint32_t i, const Draw3& draw) {
      out[i] = draw.domain == schema::RadiometricDomain::SceneReferred && times.still(stretch, of[i].node);
    });
    return out;
  };
  auto out = std::make_shared<Around>();
  out->still = still_in(*d.scene3, drawn);
  out->reach = d.scene3->sent.places.empty() ? float(times.reach()) : d.scene3->sent.near;
  out->sky = times.sky();
  d.scene3->each_draw([&](std::uint32_t i, const Draw3& draw) {
    const eval::Bounds& held = drawn[i].box;
    if (out->still[i] || draw.domain != schema::RadiometricDomain::SceneReferred || held.empty()) return;
    Around::Box b{i, {}, {}, times.loose(which, f, drawn[i].node)};
    for (int k = 0; k < 3; ++k) {
      // Never smaller than it is.
      b.lo[k] = std::nextafter(float(held.min[k]), -INFINITY), b.hi[k] = std::nextafter(float(held.max[k]), INFINITY);
      if (draw.copied) b.lo[k] = -INFINITY, b.hi[k] = INFINITY;  // how far its copies reach is known on the GPU alone
    }
    out->moving.push_back(b);
  });
  if (std::ranges::any_of(out->still, [](std::uint8_t x) { return x != 0; })) {
    const auto key_at = [&](std::int64_t frame) {
      if (auto held = o.around->find(which, frame)) return held;
      // One describes for all, and who comes for a scene that is being described waits for it.
      const std::lock_guard lock(o.key_scenes_mutex);
      if (auto held = o.around->find(which, frame)) return held;
      auto keys = std::static_pointer_cast<State>(o.key_scenes);
      if (!keys) {
        // Of the scene that holds it, so it does not hold that itself.
        o.key_scenes = keys = std::make_shared<State>(std::shared_ptr<const OpenedScene>(std::shared_ptr<const OpenedScene>(), scene.get()), WorkerOptions{});
        keys->bare = true;
      }
      ir::Diagnostics none;
      const auto seen = describe_in(*keys, frame, {}, none, false);
      if (!seen) return std::shared_ptr<const detail::KeyScene>();
      auto made = std::make_shared<detail::KeyScene>();
      made->seen = detail::only_still(*seen, still_in(*seen->scene3, keys->drew));
      made->origin = keys->origin;
      return o.around->keep(which, frame, std::move(made));
    };
    const auto between = times.between(stretch, f);
    const auto add = [&](std::int64_t frame) {
      const auto key = key_at(frame);
      if (!key) return false;  // refused as a frame of its own is
      out->keys.push_back({key->seen, {float(at[0] - key->origin[0]), float(at[1] - key->origin[1]), float(at[2] - key->origin[2])}});
      return true;
    };
    if (!add(between.before) || (between.after != between.before && !add(between.after))) return nullptr;
    if (out->keys.size() == 2) {
      if (out->keys[0].seen->digest == out->keys[1].seen->digest && out->keys[0].origin == out->keys[1].origin) out->keys.pop_back();
      else out->weight = between.weight;
    }
  }
  out->hash = around_hash(*out);
  return out;
}

bool Worker::shading_varies(std::int64_t frame, const eval::Shutter& shutter) {
  const auto& o = s_->o;
  if (o.shading_steps.empty()) return false;
  std::vector<std::uint32_t> changed;
  o.varies->steps(o.e->grid.frame_start(frame), eval::last_instant(*o.e, frame, shutter), s_->scratch, changed);
  return std::ranges::any_of(o.shading_steps, [&](std::uint32_t step) { return std::ranges::binary_search(changed, step); });
}

std::shared_ptr<const FrameDescription> Worker::lights(const FrameDescription& of, std::int64_t frame, const eval::Shutter& shutter) {
  State& s = *s_;
  const OpenedScene::Impl& o = s.o;
  const eval::SceneEvaluator& ev = *o.evaluator;
  if (!of.scene3 || !shutter.fault().empty() || !ev.grid().frame_in_range(frame)) return nullptr;
  auto out = std::make_shared<FrameDescription>();
  auto scene = std::make_shared<Scene3>();
  scene->runs = of.scene3->runs;  // whether light falls on any
  if (detail::shows_light(*of.scene3)) {
    if (!s.lights_kept) s.lights_kept.emplace(o);
    eval::LightSteps steps(*o.e, o.lights, s.all_light);
    const auto add = [&](const Scene& at, const auto& to) {
      to([&](std::uint32_t i) -> const eval::EvaluatedNode& { return at.node(i); },
         [&](std::uint32_t i) -> const eval::Mat4& { return detail::world(detail::NodeRef{at.node(i), i}, detail::Reader::W9); });
    };
    add(s.lights_kept->at(ev.grid().frame_start(frame), s.scratch), [&](const auto& node, const auto&) { steps.open(node); });
    const std::array<double, 3> origin{of.scene3->origin[0], of.scene3->origin[1], of.scene3->origin[2]};
    for (const std::int64_t t : ev.step_times(frame, shutter))
      add(s.lights_kept->at(t, s.scratch), [&](const auto& node, const auto& world) { steps.add(t, origin, node, world); });
    s.lights_kept->release();
    eval::FrameLight light = steps.done();
    for (eval::FrameLight::Lamp& l : light.lamps) scene->lamps.push_back(detail::lamp_of(o, std::move(l)));
    scene->sky = std::move(light.sky), scene->fill = std::move(light.fill), scene->sent = std::move(light.sent);
    if (o.e->sky_picture >= 0 && !light.picture.dark()) scene->picture.emplace(SkyPicture{{}, true, {}, std::move(light.picture)});
  }
  if (!sound_lights(*scene)) return nullptr;  // the whole description says which
  if (!s.bare && lit_around(o, *scene)) out->around = std::make_shared<Around>();
  out->scene3 = std::move(scene);
  if (ir::self_check() && light_steps(*of.scene3).value_or(3) <= 2)
    if (const auto whole = s.oracle(frame, shutter, false)) {
      const bool same = same_lights(of, *whole);
      if (same != same_lights(of, *out) || (same && with_still_light(of, *whole)->digest != with_still_light(of, *out)->digest))
        defect(frame, shutter.steps, "its lights, worked out alone, differ from the full evaluation's");
    }
  return out;
}

std::shared_ptr<const FrameDescription> Worker::describe(std::int64_t frame, const eval::Shutter& shutter,
                                                         ir::Diagnostics& diagnostics, bool layers, bool cards, std::span<const ir::Hash> drawn, Shade shade) {
  return State::describe_in(*s_, frame, shutter, diagnostics, layers, cards, drawn, shade);
}

std::shared_ptr<const FrameDescription> Worker::State::describe_in(State& s, std::int64_t frame, const eval::Shutter& shutter,
                                                                   ir::Diagnostics& diagnostics, bool layers, bool cards, std::span<const ir::Hash> drawn, Shade shade) {
  const OpenedScene::Impl& o = s.o;
  const eval::SceneEvaluator& ev = *o.evaluator;
  if (layers) o.begin_layers();
  ir::Diagnostics own;
  std::shared_ptr<const FrameDescription> out, layered;
  std::vector<std::int64_t> times;
  const Scene& resident = *s.resident_view.view;
  // SceneEvaluator::snapshot's refusals before any evaluation, with its messages (D15).
  if (const std::string fault = shutter.fault(); !fault.empty()) {
    own.add(ir::code("SNAPSHOT_INVALID"), fault);
  } else if (!ev.grid().frame_in_range(frame)) {
    own.add(ir::code("SNAPSHOT_INVALID"),
            "frame " + std::to_string(frame) + " is outside the Flicks range: its span does not fit in int64");
  } else {
    ++s.counts.frames;
    s.frame = frame;
    s.steps = shutter.steps;
    // The resident slots' generation, through this worker's hold on it: a new hold when the control
    // has emptied them (D7). The hold is the description's one pin (of the generation it was made
    // from, and of the opened scene).
    std::shared_ptr<const detail::ResidentHold> hold;
    if (o.resident_epoch.load(std::memory_order_acquire) == s.epoch) hold = s.hold.lock();
    if (!hold) {
      hold = o.hold(s.scene, s.epoch);
      s.hold = hold;
    }
    std::optional<eval::FrameLayers> stand;
    if (!o.e->layers.empty()) stand.emplace(*o.e, frame, shutter, false, &s.layers_kept);
    times = stand ? stand->times() : ev.step_times(frame, shutter);
    const bool held = !s.plan_within(frame, times) && !o.e->sent_goes_on(times.front(), times.back());
    const std::size_t m = held ? 1 : times.size();
    // Per step the records it keeps; the one scene is moved to each step's instant as the writer
    // reaches it (Stepper).
    const bool varies = !o.varies->ever().empty();
    std::vector<detail::Kept*> kept;
    if (s.kept.size() < m) s.kept.resize(m);
    for (std::size_t k = 0; k < m; ++k) kept.push_back(varies ? &s.kept_at(k) : &s.none);
    if (std::find(s.expected.begin(), s.expected.end(), times[0]) == s.expected.end())
      s.expect({times.begin(), times.begin() + std::ptrdiff_t(m)});
    s.plan_first(times[0]);
    std::vector<EvaluatedScene> full;  // under the self-check: each step's full evaluation
    Stale stale;                       // and what presence leaves stale at the frame
    if (ir::self_check()) {
      for (std::size_t k = 0; k < m; ++k) full.push_back(o.e->evaluate(times[k]));
      stale = stale_at(o, frame);
    }
    const auto step = [&](std::size_t k) -> const Scene* {
      const Scene* sc = s.advance(times[k]);
      if (!sc) sc = &resident;
      if (ir::self_check())
        if (const std::string d =
                scene_difference(*sc, o.resident.nodes.size(), full[k], sc == &resident, o.inexact, stale);
            !d.empty())
          defect(frame, shutter.steps,
                 "the scene of shutter step " + std::to_string(k) + " differs from the full evaluation at " +
                     std::to_string(times[k]) + " Flicks: " + d);
      return sc;
    };
    detail::FrameContext ctx;
    ctx.frame = frame;
    ctx.steps = shutter.steps;
    ctx.resident = hold->generation.get();
    ctx.held3 = hold->held3;
    ctx.inside3 = hold->inside3;
    ctx.held_cards = hold->held_cards;
    ctx.resident_view = &resident;
    ctx.kept = kept;
    ctx.memos = &s.memos;
    ctx.counts = &s.counts;
    ctx.leaves = &s.leaves;
    ctx.blocks = s.blocks.get();
    ctx.paths = &s.paths;
    ctx.block_serial = ++s.block_serial;
    ctx.check = ir::self_check();
    ctx.time = s.time_steps;
    ctx.stretch_bound = s.stretch_bound;
    ctx.all_light = s.all_light;
    ctx.full = full;
    ctx.clock = &s.clock;
    if (s.pictures.size() < o.picture_slots) s.pictures.resize(o.picture_slots);
    ctx.pictures = s.pictures;
    ctx.inline_guess = &s.inline_guess;
    if (layers && !s.layers) s.layers = std::make_unique<detail::LayerRule>(o, s.layer_least);
    if (layers) s.layers->under(shutter), s.layers->draw(drawn), ctx.layers = s.layers.get();
    if ((layers || cards) && !o.card_roots.empty()) {
      if (!s.cards) s.cards = std::make_unique<detail::StillCards>(o);
      s.cards->under(shutter), ctx.cards = s.cards.get();
    }
    if (stand && stand->any()) ctx.stand = &*stand;
    if (!o.views.empty() && !s.bare)
      ctx.view = [&](std::uint32_t node, std::int64_t of) {
        ir::Diagnostics said;
        auto seen = s.seen_in(node, of, shutter, layers, said);
        for (const ir::Diagnostic& x : said.items()) {
          ir::Diagnostic& to = own.add(*x.code, {});
          to = x, to.message = "in the view of node " + std::to_string(node) + ": " + x.message;
        }
        if (!seen && !said.has_errors()) own.add(ir::code("SNAPSHOT_INVALID"), "frame " + std::to_string(frame) + ": the view of node " + std::to_string(node) + " could not be described");
        return seen;
      };
    ctx.opens = stand ? stand->opens() : ev.grid().frame_start(frame);
    if (ctx.opens != times[0] && o.varies->opening_varies(ctx.opens, times[0])) ctx.opening = [&] { return s.open(ctx.opens); };
    if (shade == Shade::AtMiddle) ctx.shading = [&] {
      // The middle of three equal parts is also the middle of the whole. Never approximate a jump
      // or a whole number from the neighbouring poses. No additional scene or render is needed.
      const auto* at = s.advance(eval::step_time(ev.grid(), frame, {3, shutter.angle}, 1));
      return at ? at : &resident;
    };
    detail::Writer w(o, m, step, times, ctx);
    // The frame's block is the worker's until its next frame, whatever comes of this one, where records are in it.
    struct Last {
      std::shared_ptr<FrameBlock>&last, &made;
      const std::uint64_t &records, before = records;
      ~Last() { last = records == before ? nullptr : std::move(made); }
    } last{s.last_block, ctx.block, s.counts.records_made};
    auto d = w.run(std::move(hold));
    const bool no_frame = !w.frame_size_fault().empty();  // nothing that was made of it is worth a word more
    if (no_frame) eval::frame_size_refused(*o.e, frame, w.frame_size_fault(), own), d = nullptr;
    else eval::settle_incomplete(w.unresolved(), frame, *o.e->pkg->composition(), ev.grid(), own);
    if (stand && !no_frame) {
      const bool blends = d && stand->world() && (!d->world.empty() || (d->scene3 && !d->scene3->cards.empty())) && std::ranges::any_of(d->overlay, [](const auto& s) { return blends_with_light(*s); });
      eval::layer_faults(frame, stand->faults(), blends, own);
      if (blends) d = nullptr;
    }
    if (d) {
      for (const eval::IncompleteDraw& x : w.unresolved()) {
        const auto of = std::ranges::find(d->loose, x.node, &eval::IncompleteDraw::node);
        if (of == d->loose.end()) d->loose.push_back(x);
        else if (x.loose.bound > of->loose.bound) *of = x;
      }
      // Every transform and every light finite, every panel's sides at right angles (validate_snapshot's rules); where one is not, the snapshot's own
      // check names it, with its message.
      bool ok = true;
      for (const CameraStep& c : d->view->steps)
        ok = ok && finite(c.view_from_world) && finite(c.shift) && std::isfinite(c.aperture) && std::isfinite(c.focus);
      double far = 0;  // the origin's largest coordinate: within float32 of every place in a run, which then is finite
      for (const double x : d->scene3->origin) far = std::max(far, std::fabs(x));
      for (const Scene3::Placed& p : d->scene3->runs)
        if (!(p.run->reach + far < 0x1p126))
          for (const Draw3& x : p.run->draws)
            for (const Pose& place : x.model) ok = ok && finite(seen_from(place, d->scene3->origin));
      for (const Card& c : d->scene3->cards)
        for (const Mat4& m4 : c.plane) ok = ok && finite(m4);
      for (const Density& a : d->scene3->densities) {
        ok = ok && std::isfinite(a.amount) && std::ranges::all_of(a.color, [](float v) { return std::isfinite(v); }) && (!a.shader || a.shader->finite);
        for (const Pose& place : a.pose) ok = ok && finite(seen_from(place, d->scene3->origin));
      }
      const auto rows_ok = [](const auto& x) { return (!x.places || x.places->finite) && (!x.looks || x.looks->finite); };
      for (const Scene3::Placed& p : d->scene3->runs)
        if (p.run->copied)
          for (const Draw3& x : p.run->draws) ok = ok && (!x.copied || rows_ok(*x.copied));
      for (const Lines& l : d->scene3->lines) {
        ok = ok && rows_ok(l) && (!l.copied || rows_ok(*l.copied));
        ok = ok && std::isfinite(l.width) && std::isfinite(l.glow_size) && std::isfinite(l.glow_strength);
        ok = ok && std::ranges::all_of(l.color, [](float v) { return std::isfinite(v); }) && std::ranges::all_of(l.glow_color, [](float v) { return std::isfinite(v); });
        for (const Pose& place : l.pose) ok = ok && finite(seen_from(place, d->scene3->origin));
        for (std::size_t k = 0; l.copied && k < l.copied->below.size(); ++k) ok = ok && finite(l.copied->below[k]);
      }
      ok = ok && sound_lights(*d->scene3);
      for (const Scene3::Placed& p : d->scene3->runs)
        for (std::size_t k = 0; p.run->formula && k < p.run->draws.size(); ++k)
          for (const FrameTexture& t : p.run->draws[k].kernel.textures) ok = ok && (!t.maker() || t.maker()->finite);
      for (const Scene3::Placed& p : d->scene3->runs)
        for (std::size_t k = 0; p.run->shaded && k < p.run->draws.size(); ++k) {
          const Draw3& x = p.run->draws[k];
          ok = ok && (!x.shader || x.shader->finite) && (!x.cut_shader || x.cut_shader->finite);
        }
      ok = ok && w.effects_finite() && w.overlay_finite() && w.cards_finite();  // every 2D record's, checked where it was written
      if (!ok && !o.has_snapshots()) {  // no snapshot holds them, to name the field
        own.add(ir::code("SNAPSHOT_INVALID"), "frame " + std::to_string(frame) + ": a transform, a light, a gradient, a picture as paint (its place, its blur or what it shows), a glow's or a mist's colour or strength or lines' colour or width is not finite, or a shader's value or reach is no number");
      } else if (!ok) {
        const std::vector<std::uint8_t> bytes = to_snapshot(*d);
        const ir::Diagnostics invalid = ir::validate_snapshot(bytes, shutter.steps, ir::producer_snapshot_checks());
        for (const ir::Diagnostic& x : invalid.items())
          own.add(*x.code, "frame " + std::to_string(frame) + ": " + x.message);
      }
    }
    if (d && !w.finish_fault().empty()) eval::finish_fault(frame, w.finish_fault(), own);
    if (d && !own.has_errors()) {
      s.drew = w.drawn(), s.origin = w.origin();
      if (!s.bare && lit_around(s.o, *d->scene3)) {
        d->around = s.around_of(*d, s.drew, s.origin, s.first_alike(frame, shutter));
        if (!d->around) own.add(ir::code("SNAPSHOT_INVALID"), "frame " + std::to_string(frame) + ": a view of what stands still about it could not be described");
        else d->digest = digest_with(d->digest, *d->around);
      }
      d->keeps_none = !w.keeps_overlay();
      if (!own.has_errors()) out = std::move(d);
    }
    if (out && (layers || cards)) layered = w.layered(out);
  }
  if (ir::self_check()) {
    // The oracle (D4): the opened scene's own evaluator, its bytes and its refusal.
    // A package with pictures or shaders has no snapshots: the description's oracle alone.
    const bool alone = !o.has_snapshots();
    ir::Diagnostics want_d;
    auto want = alone ? std::nullopt : ev.snapshot(frame, shutter, want_d);
    if (s.all_light && want) want = detail::with_all_light(*want, out.get());
    // With all the light the snapshot alone may refuse a frame, for a fill that isn't asked for.
    if (!alone && !(s.all_light && !want) && (!want != !out || messages(want_d) != messages(own)))
      defect(frame, shutter.steps,
             std::string("refused ") + (out ? "by the snapshot only" : (want ? "by N1 only" : "by both, differently")) +
                 "\nN1:\n" + messages(own) + "snapshot:\n" + messages(want_d));
    if (out && (want || alone)) {
      if (want) {
        // Against production: byte for byte, or after composing where a draw is in view (D18).
        const detail::Comparison c = detail::compare_with_production(*out, *want, shutter.steps, o.view_depth);
        if (!c.difference.empty()) defect(frame, shutter.steps, c.difference);
        s.counts.composed_values += c.composed;
        s.counts.largest_composed_ratio = std::max(s.counts.largest_composed_ratio, c.largest_ratio);
      }
      // Against the description's oracle (D4, D18): the same writer over the full evaluations with
      // nothing kept, equal byte for byte (its digest) and entity for entity.
      const auto oracle = s.oracle(frame, shutter, layers, shade);
      if (!oracle) defect(frame, shutter.steps, "the description's oracle refused a frame the worker described");
      if (const std::string d = detail::compare_with_oracle(*out, *oracle); !d.empty()) defect(frame, shutter.steps, d);
    }
  }
  for (const ir::Diagnostic& x : own.items()) diagnostics.add(*x.code, {}) = x;
  const auto& told = layered ? layered : out;
  if (ir::self_check() && told && told->keeps_none)
    for (const auto& step : told->overlay)
      if (std::ranges::any_of(step->draws, [](const Draw2* q) { return q->picture && q->picture->kept > 0; }))
        defect(frame, shutter.steps, "a draw reads a kept picture where the frame says none does");
  return told;
}

}  // namespace palladion::scene
