// SceneEvaluator::snapshot: one frame's shutter interval realized for the view and
// narrowed to float32, in its one encoding (snapshot.fbs header):
//
// - Steps: the scene is evaluated at each of the preset's shutter steps
//   (step_times), a step of evaluation that holds over the frame only once
//   (static_path.cpp); a frame in which none varies is realized from one scene.
//   Every per-step vector collapses on its own to one entry when its entries are
//   bit-identical as stored; overlay steps compare whole step tables as their
//   canonical encodings do (every field but the entity, scalars by their bits), a
//   kernel's params per step slice. A node whose evaluation no later step runs again
//   draws at each later step its step-0 draws, the same objects (Realizer::overlay).
// - With several steps none stands at the shutter's opening, the frame's start (step_time).
//   What a frame has once is read there, so that it is the same under any shutter: which
//   Tier-1 draws and cards exist, their materials, a card's draws (read_at_opening). Where
//   such a value differs from the first step's, the opening is evaluated for itself
//   (evaluate_opening). The exposure is the first step's, which needs no evaluation, and so is the
//   background where it changes. A lamp, the sky and the fill hold the distinct values they take
//   over the steps (frame_light.h).
// - Tier 1 is view-relative: the world's axes with the origin next to the camera's position at
//   the first step (lens.h counted_from), as the camera and every place in the frame count from
//   the same origin, whichever it is. A frame with no Tier-1 draw and no card holds the empty
//   section, a zero exposure and the sentinel camera.
// - 2D draws, in paint order (siblings by z_index, then by paint_rank, ties in node order;
//   a node before its children; a node its order places beside another there: paint_order.h):
//   a fill when its alpha is above zero, then a stroke when its width and alpha are. A stroke draw holds NonZero whatever the path's rule; a fill keeps
//   the path's. A path resource of the package (a Path2D's, a Glyph's outline, or typeset
//   outlines) goes out as PathGeometry, by its hash (a re-based draw excepted, below); a path
//   evaluated for the frame (a curve, or a resource trimmed or dashed) inline, its verbs kept.
//   A resource under path operations goes out by its hash only when they are the identity at
//   every shutter step of the frame (path_ops.h draws_as_source), else inline at every step,
//   cut or not.
// - An overlay draw of a node under the view group (Composition.view_group) carries its
//   scene map at every step, whatever its value: the locals below the group composed as a
//   framed read composes them (Impl::relative), in double, narrowed once. Its `transform`
//   is the world's, except for a re-based draw. No other draw carries one, a card's included.
// - A LatticeLines node (C3 V7, lattice_lines.h) draws its lines for the view at each
//   shutter step, after the opacity and stroke gates: up to kLatticeMaxDraws stroke draws,
//   contiguous, in the schema's order, each with the node's entity, none a fill, and none
//   that cannot show. Their points are re-based (rebase): written as p - q0, q0 an anchor
//   near the view computed from that step's world alone, with `transform` = world T(q0)
//   and `scene_map` = relative T(q0), each composed in double and narrowed once; so both
//   map the written points as their definitions say, and the picture and the coincidence
//   test do not depend on q0 (a poor anchor costs precision only).
// - Any other overlay draw of a node under the view group takes the re-based form where its
//   plain form cannot hold 0.05 px (C3 V7, K5.d): where its magnitude, the largest a frame
//   axis of its float32 transform and points carries (overlay_magnitude), exceeds
//   kRebaseM0 frame units. Its doubles (an evaluated path, a clipped plot's cut, or a
//   resource's PathData or path operations' result) are cut to a box about the view
//   (curve_clip.h view_cut, the fill and the stroke apart), written inline through the
//   anchor step as a lattice's are, q0 clamped into the cut's bounds; a draw whose bounds
//   miss its box is left out. A draw whose fill cut refuses anything (a crossing it does not
//   place, curve_clip.h) keeps the plain form whole, its stroke too. A clipped plot's stroke has
//   the seams of its cut decided again at the re-based scale (curve_clip.h CutSeam): the stroker
//   tests a seam's ends as the re-based draw writes them, so where the plain form's narrowing
//   joined a seam the re-based stroker would leave open, or left open one it would close, the
//   subpath is recut; the anchor counts every seam's closing piece, so it depends on none of
//   those decisions (rebase_anchor). The decision and its whole
//   order are decide_rebase's (scene_impl.h), a pure function a second writer calls as this one
//   does; rebased_draws writes what it decides, after keeps_plain's inline overlay_keeps_plain.
//   Against the plain form, which refuses a frame whose draw holds a transform or scene map
//   float32 cannot hold: a re-based draw left out writes no map, so it does not refuse its frame,
//   as for any draw that cannot show; and a written re-based draw's maps are composed about q0,
//   so it refuses its frame only where those maps do not fit float32 either. Where the points
//   themselves lie past float32 (as when the linear part is small), a stroke's line segments are
//   cut to nothing by the cut's float32 test on the points as written, before re-basing
//   (curve_clip.cpp cut_line); its curve pieces kept whole are not tested. So past the switch such
//   a draw can be written with its fill and without its stroke, and its frame is accepted (a named
//   limit). A draw past the switch that
//   keeps the plain form (a stroke's reach past float32's, a refused fill), and every draw below
//   the switch, refuses as the plain form does.
//   So a draw past the switch is written inline, cut and re-based at every shutter step it is
//   drawn at, with no reuse of that work between draws (view_cut runs on every call; only a
//   clipped plot's own cut is reused, drawn_once, as in the plain form), except that a node no
//   later step evaluates again replays its step-0 draws, cut geometry included, at the later
//   steps of the frame (Realizer::overlay): it no longer draws by its resource's hash, and
//   while the view moves it shares no path bytes between steps or frames; one whose box test
//   fails is absent, so a frame's key changes where a far draw crosses that box (twice the
//   frame about its centre, grown by the stroke's reach), not where it crosses the frame's
//   edge; and the switch is decided per draw and per step, so one frame may hold a node
//   re-based at one step and plain at another.
//   Every other draw is written as before, and so is every draw of a scene whose draws all
//   stay at or below kRebaseM0 (no supported example passes it): the switch is a pure
//   function of the step's values. A plot the curve clip cuts is the named exception: its
//   cut reaches that clip's box, 2^7 frames each way (curve_clip.h; 1,024 frame units in y,
//   kRebaseM0 exactly, and about 1,820 in x at 16:9). Its magnitude there is about that
//   reach plus twice the view's offset along the axis (z |c|, c the view's centre in the
//   plot's units), so one cut at the box's y edge sits at the switch while the view is centred
//   on the plot's origin, at any zoom, and passes it once the view moves off it; one cut at the
//   box's x edge passes it even then. At that tie its magnitude is kRebaseM0 to within the
//   clip's placement error (within 2^-10 of the half extent, measured up to 8.7e-5 over its
//   ordinary range: curve_clip.h), so which form it takes is decided by that rounding; either
//   form holds the bound, and the frame is still a pure function of its inputs.
// - A draw, card or light that cannot show (hidden, or of zero opacity) is left out,
//   so it cannot move a key. Opacities and alphas are clamped to [0, 1], NaN to 0.
//   A display-referred Tier-1 draw, drawn unlit, holds zero emission, metalness and
//   roughness.
#include <algorithm>
#include <atomic>
#include <optional>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <limits>
#include <unordered_map>
#include <utility>

#include "palladion/eval/curve_clip.h"
#include "palladion/eval/finish.h"
#include "palladion/eval/inside.h"
#include "palladion/eval/loose_curves.h"
#include "palladion/ir/draw_groups.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/self_check.h"
#include "palladion/ir/snapshot.h"
#include "frame_light.h"
#include "lens.h"
#include "frame_layers.h"
#include "groups.h"
#include "scene_impl.h"

namespace palladion::eval {

namespace {

float f32(double v) { return static_cast<float>(v); }

std::atomic<bool> g_clip_reuse{true};          // set_clip_reuse
std::atomic<std::uint64_t> g_clip_entries{0};  // clip_entries

double clamp01(double v) { return v > 0 ? (v < 1 ? v : 1) : 0; }
/// A colour as it is painted: a clip whose rate overshoots leaves 0 to 1, and is held there (a NaN stays one, and is refused).
std::array<double, 4> held(const std::array<double, 4>& c) {
  const auto in = [](double v) { return v >= 0 ? std::min(v, 1.0) : v < 0 ? 0.0 : v; };
  return {in(c[0]), in(c[1]), in(c[2]), c[3]};
}

S::Mat4f mat4f(const Mat4& m) {
  float f[16];
  for (int i = 0; i < 16; ++i) f[i] = f32(m[i]);
  return S::Mat4f(flatbuffers::span<const float, 16>(f));
}

S::Hash256 hash256(const ir::Hash& h) { return S::Hash256(flatbuffers::span<const std::uint8_t, 32>(h.bytes)); }

bool same(const S::Mat4f& a, const S::Mat4f& b) { return std::memcmp(&a, &b, sizeof(S::Mat4f)) == 0; }

// -- the anchor step (K5.c; C1, 2026-12-10) -------------------------------------------
// A draw whose points are written re-based: p - q0 in place of p, its maps composed with
// T(q0) in double before they are narrowed. Any finite q0 gives the same picture and the
// same coincidence test; q0 is a pure function of the step's world matrix (no state).

/// The local point the world draws at the frame's centre, or (0, 0) where the world's 2D
/// part is singular or that point is not finite.
std::array<double, 2> anchor(const Mat4& w) {
  const double det = w[0] * w[5] - w[1] * w[4];
  if (det == 0 || !std::isfinite(det)) return {0, 0};
  const std::array<double, 2> q{(-w[5] * w[12] + w[4] * w[13]) / det, (w[1] * w[12] - w[0] * w[13]) / det};
  return std::isfinite(q[0]) && std::isfinite(q[1]) ? q : std::array<double, 2>{0, 0};
}

/// `path` with every point less `q0`, in double.
EvaluatedPath rebase(const EvaluatedPath& path, std::array<double, 2> q0) {
  EvaluatedPath out = path;
  for (std::size_t k = 0; k + 1 < out.points.size(); k += 2) {
    out.points[k] -= q0[0];
    out.points[k + 1] -= q0[1];
  }
  return out;
}

/// A 2D affine (affine2's order: m0, m1, m4, m5, m12, m13) composed with T(q0), in double.
std::array<double, 6> rebased(std::array<double, 6> m, std::array<double, 2> q0) {
  m[4] = m[0] * q0[0] + m[2] * q0[1] + m[4];
  m[5] = m[1] * q0[0] + m[3] * q0[1] + m[5];
  return m;
}

// -- K5.d's re-based form (C3 V7; design revision 3) ------------------------------------
// An overlay draw of a node under the view group whose magnitude (overlay_magnitude) exceeds
// kRebaseM0 is cut to a box about the view in double (curve_clip.h view_cut), its fill and its
// stroke apart, then written through the anchor step: its points less q0, its maps composed with
// T(q0). q0 is anchor(world) clamped, axis by axis, into the cut geometry's bounds, so the written
// points stay within the geometry's own extent whatever the world's determinant (anchor's far
// point where it is tiny, (0, 0) where it is 0); any finite q0 gives the same picture. The box:
// half extents 2 H + r about the frame's centre, H the frame's half extents and r the stroke's
// reach (0 for a fill), so every end the cut makes, with its cap or join, lies at least H outside
// the frame, and the same box culls: a draw whose bounds, through the world, miss it writes
// nothing, read from its bounds alone. The fill is cut first: where its cut refuses anything
// (curve_clip.h view_cut's `refused`), the whole draw, its stroke too, keeps the plain form.

/// Half extents of the frame, the fallback frame for one the snapshot cannot write (curve_clip.h).
std::array<double, 2> frame_half(const std::array<double, 2>& size) {
  const bool ok = size[0] > 0 && size[1] > 0 && std::isfinite(f32(size[0])) && std::isfinite(f32(size[1]));
  return ok ? std::array<double, 2>{size[0] / 2, size[1] / 2} : std::array<double, 2>{8.0 * 16 / 9 / 2, 4};
}

/// The finite points' bounds.
Bounds bounds_of(const EvaluatedPath& p) {
  Bounds b;
  for (std::size_t k = 0; k + 1 < p.points.size(); k += 2) {
    const double x = p.points[k], y = p.points[k + 1];
    if (!std::isfinite(x) || !std::isfinite(y)) continue;
    b.min = {std::min(b.min[0], x), std::min(b.min[1], y), 0};
    b.max = {std::max(b.max[0], x), std::max(b.max[1], y), 0};
  }
  return b;
}

/// Whether the local bounds, through the 2D affine `a`, miss the box of half extents `half` about
/// the origin: their four corners' images all beyond one edge. A NaN image misses nothing.
bool misses(const std::array<double, 6>& a, const Bounds& b, const std::array<double, 2>& half) {
  bool left = true, right = true, below = true, above = true;
  for (double x : {b.min[0], b.max[0]})
    for (double y : {b.min[1], b.max[1]}) {
      const double ix = a[0] * x + a[2] * y + a[4], iy = a[1] * x + a[3] * y + a[5];
      left = left && ix < -half[0];
      right = right && ix > half[0];
      below = below && iy < -half[1];
      above = above && iy > half[1];
    }
  return left || right || below || above;
}

/// anchor(world) clamped into `b`, axis by axis (b not empty).
std::array<double, 2> clamped_anchor(const Mat4& w, const Bounds& b) {
  const std::array<double, 2> q = anchor(w);
  return {std::clamp(q[0], b.min[0], b.max[0]), std::clamp(q[1], b.min[1], b.max[1])};
}

std::unique_ptr<S::Affine2f> affine2f(const std::array<double, 6>& a) {
  float v[6];
  for (int k = 0; k < 6; ++k) v[k] = f32(a[std::size_t(k)]);
  return std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(v));
}

/// Collapses a per-step vector whose entries are all bit-identical to its first.
void collapse(std::vector<S::Mat4f>& v) {
  if (std::all_of(v.begin(), v.end(), [&](const S::Mat4f& m) { return same(m, v[0]); })) v.resize(1);
}

template <class T>
bool same_bits(const T& a, const T& b) {
  return std::memcmp(&a, &b, sizeof(T)) == 0;
}
template <class T>
bool same_bits(const std::unique_ptr<T>& a, const std::unique_ptr<T>& b) {
  return !a == !b && (!a || same_bits(*a, *b));
}

// What same_draw compares: every member a canonical encoding of a Draw2D holds
// (static_path_test.cpp checks the schema's fields against this list).
static_assert(S::Geometry2D::MAX == S::Geometry2D::InlinePath, "same_draw: a new Geometry2D member");
static_assert(S::Paint2D::MAX == S::Paint2D::RadialPaint, "same_draw: a new Paint2D member");

bool same_gradient(const S::GradientPaintT* a, const S::GradientPaintT* b) {
  if (!a || !b || !a->stops != !b->stops) return a == b;
  if (a->stops) {
    const S::GradientStopsT &x = *a->stops, &y = *b->stops;
    if (x.places.size() != y.places.size() || x.colors.size() != y.colors.size() || x.interpolation != y.interpolation ||
        x.premultiplied != y.premultiplied ||
        (!x.places.empty() && std::memcmp(x.places.data(), y.places.data(), x.places.size() * sizeof(float)) != 0) ||
        (!x.colors.empty() && std::memcmp(x.colors.data(), y.colors.data(), x.colors.size() * sizeof(S::Vec4f)) != 0))
      return false;
  }
  return a->spread == b->spread && same_bits(a->place, b->place) && same_bits(a->from, b->from) && same_bits(a->to, b->to) &&
         same_bits(a->from_radius, b->from_radius) && same_bits(a->to_radius, b->to_radius) && same_bits(a->alpha, b->alpha);
}

void set_light(S::Draw2DT& d, double brightness) {
  if (const float b = f32(brightness); b != 1) d.brightness = b;
  else d.brightness = flatbuffers::nullopt;
}

void set_blend(S::Draw2DT& d, const NodePrep& p) {
  if (p.draw_blend() != S::BlendMode::Normal) d.blend = p.blend;
}

/// What `d` paints with, a draw of node `n` with this colour property and alpha, and how it blends; false where its
/// gradient paints nothing. `q0`: the point its geometry is re-based about, as its maps are.
bool painted(const SceneEvaluator::Impl& e, S::Draw2DT& d, const EvaluatedNode& n, const NodePrep& p, S::PropertyId color, float alpha,
             const std::array<double, 2>* q0) {
  set_blend(d, p);
  if (p.part != S::Part::Clip) set_light(d, e.overlay_light(n.brightness, e.fixed(p.entity)));
  const auto solid = [&](const std::array<double, 4>& c, float a) {
    S::SolidPaintT paint;
    paint.color = std::make_unique<S::Vec4f>(f32(c[0]), f32(c[1]), f32(c[2]), a);
    d.paint.Set(std::move(paint));
    return true;
  };
  if (p.part == S::Part::Clip) return solid({}, 1);  // its paint shows nowhere, so it is always the same one
  const std::optional<EvaluatedPaint>* use =
      n.paints ? (color == S::PropertyId::FillColor ? &n.paints->fill : &n.paints->stroke) : nullptr;
  if (!use || !*use) return solid(held(n[color]), alpha);
  using K = EvaluatedPaint::Kind;
  const EvaluatedPaint& g = **use;
  if (g.kind == K::None) return false;
  if (g.kind == K::Solid) return solid(g.color, f32(g.color[3] * alpha));
  auto out = std::make_unique<S::GradientPaintT>();
  out->stops = std::make_unique<S::GradientStopsT>();
  for (const auto& s : g.stops) {
    out->stops->places.push_back(f32(s.place));
    out->stops->colors.emplace_back(f32(s.color[0]), f32(s.color[1]), f32(s.color[2]), f32(s.color[3]));
  }
  out->stops->interpolation = g.interpolation;
  out->stops->premultiplied = g.premultiplied;
  out->spread = g.spread;
  std::array<double, 6> place = g.place;
  if (q0) place[4] -= (*q0)[0], place[5] -= (*q0)[1];
  out->place = std::make_unique<S::Affine2d>(flatbuffers::span<const double, 6>(place));
  out->from = std::make_unique<S::Vec2>(g.from[0], g.from[1]);
  out->to = std::make_unique<S::Vec2>(g.to[0], g.to[1]);
  out->from_radius = g.from[2];
  out->to_radius = g.to[2];
  out->alpha = alpha;
  if (g.kind == K::Radial) {
    S::RadialPaintT paint;
    paint.gradient = std::move(out);
    d.paint.Set(std::move(paint));
  } else {
    S::LinearPaintT paint;
    paint.gradient = std::move(out);
    d.paint.Set(std::move(paint));
  }
  return true;
}

/// Whether two draws have the same canonical encoding: every field but the
/// non_semantic entity, each scalar by its bits.
bool same_draw(const S::Draw2DT& a, const S::Draw2DT& b) {
  if (a.geometry.type != b.geometry.type || a.paint.type != b.paint.type || a.fill_rule != b.fill_rule ||
      a.blend != b.blend || a.brightness.has_value() != b.brightness.has_value() ||
      (a.brightness && !same_bits(*a.brightness, *b.brightness)) || !same_bits(a.opacity, b.opacity) || !same_bits(a.transform, b.transform) ||
      !same_bits(a.scene_map, b.scene_map) || !a.stroke != !b.stroke)
    return false;
  if (const auto* x = a.geometry.AsPathGeometry()) {
    const auto* y = b.geometry.AsPathGeometry();
    if (!x != !y || (x && !same_bits(x->path, y->path))) return false;
  }
  if (const auto* x = a.geometry.AsInlinePath()) {
    const auto* y = b.geometry.AsInlinePath();
    if (!y || x->verbs != y->verbs || x->points.size() != y->points.size() || x->widths != y->widths ||
        (!x->points.empty() && std::memcmp(x->points.data(), y->points.data(), x->points.size() * sizeof(S::Vec2f)) != 0))
      return false;
  }
  if (const auto* x = a.paint.AsSolidPaint()) {
    const auto* y = b.paint.AsSolidPaint();
    if (!y || !same_bits(x->color, y->color)) return false;
  }
  if (const auto* x = a.paint.AsLinearPaint())
    if (const auto* y = b.paint.AsLinearPaint(); !y || !same_gradient(x->gradient.get(), y->gradient.get())) return false;
  if (const auto* x = a.paint.AsRadialPaint())
    if (const auto* y = b.paint.AsRadialPaint(); !y || !same_gradient(x->gradient.get(), y->gradient.get())) return false;
  if (a.stroke) {
    const S::StrokeT &x = *a.stroke, &y = *b.stroke;
    if (!same_bits(x.width, y.width) || x.join != y.join || x.cap != y.cap || !same_bits(x.miter_limit, y.miter_limit))
      return false;
  }
  return true;
}

bool same_step(const S::OverlayStepT& a, const S::OverlayStepT& b) {
  if (a.draws.size() != b.draws.size()) return false;
  for (std::size_t k = 0; k < a.draws.size(); ++k)
    if (a.draws[k] != b.draws[k] && !same_draw(*a.draws[k], *b.draws[k])) return false;  // a shared draw is itself
  return a.groups.size() == b.groups.size() &&
         std::equal(a.groups.begin(), a.groups.end(), b.groups.begin(),
                    [](const S::DrawGroup& x, const S::DrawGroup& y) { return same_bits(x, y); });
}

/// A frame's object tree, with the draws its later overlay steps borrow from step 0
/// (Realizer::overlay: a node whose evaluation no later shutter step ran again draws there what
/// it drew at step 0, the same objects). One owner, one lifetime: the generated object API owns
/// every draw through a unique_ptr, so each borrowed slot is released, never deleted, before the
/// tree goes (here, on any path out) or before a collapse drops its step. Packing reads a borrowed
/// draw as any other, so the bytes are those of a copy.
class FrameObjects {
 public:
  FrameObjects() = default;
  FrameObjects(const FrameObjects&) = delete;
  FrameObjects& operator=(const FrameObjects&) = delete;
  ~FrameObjects() { release(); }

  S::FrameSnapshotT& tree() { return tree_; }
  const S::FrameSnapshotT& tree() const { return tree_; }
  /// Appends the overlay's step 0 draw `draw` to its step `step`. Noexcept: a slot is never held
  /// without its record (an allocation that fails ends the process).
  void borrow(std::size_t step, std::size_t draw) noexcept {
    S::OverlaySectionT& o = *tree_.overlay;
    borrowed_.emplace_back(std::uint32_t(step), std::uint32_t(o.steps[step]->draws.size()));
    o.steps[step]->draws.emplace_back(o.steps[0]->draws[draw].get());
  }
  /// Gives every borrowed slot back to step 0, which owns it; those slots are then null.
  void release() noexcept {
    for (const auto& [step, k] : borrowed_) (void)tree_.overlay->steps[step]->draws[k].release();
    borrowed_.clear();
  }

 private:
  S::FrameSnapshotT tree_;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> borrowed_;  // (step, draw)
};

class Realizer {
 public:
  /// `reference`: the overlay's steps compared by canonical encoding (set_static_path), each
  /// step's scene evaluated whole into a FrameSteps of the Realizer's own. Otherwise the steps
  /// are evaluated into `steps`, a FrameSteps no other caller holds (Impl::take_steps), which
  /// outlives the Realizer.
  Realizer(const SceneEvaluator::Impl& e, FrameLayers& layers, bool reference, FrameSteps& steps)
      : e_(e), layers_(layers), reference_(reference), opens_(layers.opens()), times_(layers.times()), steps_(reference ? own_ : steps) {
    const std::span<const std::int64_t> times = times_;
    const std::int64_t opens = opens_;
    if (reference) {
      for (std::int64_t t : times) steps_.scenes.push_back(e.evaluate(t));
      steps_.opens_apart = opens != times[0];
      if (steps_.opens_apart) steps_.opening = e.evaluate(opens);
    } else {
      e.evaluate_steps(times, steps_);
      e.evaluate_opening(opens, steps_);
    }
    if (e.camera >= 0) {
      const EvaluatedNode& cam = steps_.scenes[0].nodes[std::size_t(e.camera)];
      const S::Projection projection = e.nodes[std::size_t(e.camera)].projection;
      origin_ = counted_from(cam.world, projection, nearest_height(projection, cam), e.seen_by_several);
    }
    // A resource under path operations goes out by its hash only when every step draws it so;
    // with one scene, each draw is that scene's own route, as on a card, drawn at the opening alone.
    if (steps_.size() > 1)
      for (std::uint32_t i : e.ops_on_resources)
        for (std::size_t k = 0; prep(i).card < 0 && k < steps_.size(); ++k)
          if (steps_.node(k, i).geometry.kind == NodeGeometry::Kind::Path) {
            inline_.push_back(i);
            break;
          }
  }

  /// The curves a draw of run() read while they were incomplete.
  const std::vector<IncompleteDraw>& unresolved() const { return unresolved_; }
  /// K5.d's counts for the frame run() wrote: draws re-based, and left out as off the view.
  std::pair<std::uint64_t, std::uint64_t> rebase_counts() const { return {rebased_, culled_}; }
  /// The draws past the switch in the frame run() wrote (the census's count).
  std::uint64_t switched_count() const { return switched_; }
  /// What is wrong with the size of the camera's frame at the first step where something is, or nothing.
  std::string frame_size_fault() const {
    std::string why;
    for (std::size_t k = 0; e_.view_group != kWorldFrame && k < steps_.size() && why.empty(); ++k)
      why = eval::frame_size_fault(e_, steps_.node(k, e_.view_group)[S::PropertyId::Scale][0]);
    return why;
  }

  /// The frame's object tree, written into `frame`'s.
  void run(FrameObjects& frame) const {
    S::FrameSnapshotT& s = frame.tree();
    s.tier1 = tier1();
    s.view = view(s.tier1->draws.empty() && s.tier1->cards.empty());
    if (shows_light(*s.tier1)) s.view->look = e_.look;
    overlay(frame);
    if (std::vector<FrameLayers::Picture> pictures = layers_.pictures(); !pictures.empty()) s.world = world(pictures);
    // Draws that blend in a frame without 3D lie on the background (snapshot.fbs OverlayStep.base).
    if (e_.blends && !s.world && s.tier1->draws.empty() && s.tier1->cards.empty() &&
        std::any_of(s.overlay->steps.begin(), s.overlay->steps.end(), [](const auto& step) {
          return ir::blends_with_ground(
              step->draws.size(), [&](std::size_t i) { return step->draws[i]->blend.value_or(S::BlendMode::Normal); },
              [&](const auto& take) {
                for (const S::DrawGroup& g : step->groups)
                  take(g.first(), g.last(), ir::isolates(g.isolate(), g.opacity(), g.blend(), g.mask()), g.blend());
              });
        }))
      for (auto& step : s.overlay->steps) step->base = std::make_unique<S::Vec3f>(*s.view->background);
  }

 private:
  static constexpr std::size_t kOpening = std::size_t(-1);  // node()'s and paint()'s k
  const EvaluatedNode& node(std::size_t k, std::uint32_t i) const { return k == kOpening ? steps_.opened(i) : steps_.node(k, i); }
  std::size_t steps() const { return steps_.size(); }  // 1 for a held frame, however many shutter steps
  const NodePrep& prep(std::uint32_t i) const { return e_.nodes[i]; }

  /// A world matrix in the view-relative frame.
  Mat4 relative(const Mat4& m) const {
    Mat4 r = m;
    r[12] = r[12] - origin_[0];
    r[13] = r[13] - origin_[1];
    r[14] = r[14] - origin_[2];
    return r;
  }
  std::vector<S::Mat4f> per_step(std::uint32_t node) const {
    std::vector<S::Mat4f> out;
    for (std::size_t k = 0; k < steps_.size(); ++k) out.push_back(mat4f(relative(steps_.node(k, node).world)));
    collapse(out);
    return out;
  }

  // -- 2D ---------------------------------------------------------------------------

  /// Calls `emit` on the nodes under `siblings` in paint order at step `k` (or kOpening), skipping what is hidden (paint_order.h),
  /// and `apart` alone on a node that stands apart (FrameLayers), in place of all it holds.
  template <class Emit, class Apart>
  void paint(std::size_t k, std::span<const std::uint32_t> siblings, Emit&& emit, Apart&& apart) const {
    const auto at = [&](std::uint32_t i) -> const EvaluatedNode& { return node(k, i); };
    paint_in_order(siblings, Beside(e_.ordered, at), at,
                   [&](std::uint32_t i) { return std::span<const std::uint32_t>(prep(i).children); },
                   [&](std::uint32_t i) { return prep(i).part; },
                   [&](std::uint32_t i) {
                     if (!at(i).visible) return false;
                     if (!layers_.apart(i)) return true;
                     apart(i);  // nothing outside it is ordered beside what it holds (check_layers)
                     return false;
                   },
                   emit);
  }

  /// What `top` and all below it draw at step `k`, in its own space, into `out`: from there on its Opacity and Brightness,
  /// its Visible and what is above it count for nothing, but its StrokeScale does. `from`: that space's place, and what
  /// opacity, light and stroke scale go down from it. `drawn(i, m, opacity, count)`: node i, at m in top's space, has
  /// drawn the next `count`; `opacity` is what reached it.
  struct Space {
    std::optional<std::array<double, 6>> map;  // nothing: the layer's own space
    double opacity = 1, light = 1, stroke = 1;
    bool lit = false;  // a brightness above 1 is one
  };
  template <class Drawn>
  void content(std::size_t k, std::uint32_t top, const Space& from, std::vector<std::unique_ptr<S::Draw2DT>>& out, Drawn&& drawn) const {
    static constexpr Mat4 kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    struct Passed {
      Mat4 m;
      double opacity, light, scale;
    };
    const auto at = [&](std::uint32_t i) -> const EvaluatedNode& { return steps_.node(k, i); };
    const auto parent = [&](std::uint32_t i) { return prep(i).parent; };
    const Beside beside(e_.ordered, at);
    const auto host = [&](std::uint32_t i) { return beside.host(i); };
    const auto fades = [&](std::uint32_t i) { return prep(i).fades; };
    const auto fader = [&](std::uint32_t i) { return faded_by(e_.nodes, i); };
    // What fades the draws of a node that stands beside another, and of those it holds (package.fbs Node.order_by).
    const auto opacity_there = [&](std::uint32_t i) {
      std::vector<std::uint32_t> around = opacities_over(top, parent, host, fades, fader);
      opacities_around(i, parent, host, fades, fader, around);
      const double fade = opacity_apart(i, around, true, fades, fader, [&](std::uint32_t a) { return at(a)[S::PropertyId::Opacity][0]; });
      return from.opacity == 1 ? fade : fade * opacity_from(top, i, from.opacity, parent, host, fades, fader);
    };
    // What comes down to node i by its parents, as each in turn hands it on: one that fades as one picture has the fade itself.
    const std::function<Passed(std::uint32_t)> down = [&](std::uint32_t i) -> Passed {
      if (i == top) return {kIdentity, from.opacity, from.light, from.stroke * at(top)[S::PropertyId::StrokeScale][0]};
      Passed up = down(std::uint32_t(parent(i)));
      if (fades(std::uint32_t(parent(i)))) up.opacity = 1;
      const EvaluatedNode& n = at(i);
      const double fade = n[S::PropertyId::Opacity][0], own = light_value(n[S::PropertyId::Brightness][0]);
      const bool mask = prep(i).part == S::Part::Mask;  // it takes neither from above its group
      const double opacity = prep(i).part == S::Part::Clip ? 0.0 : mask ? fade : beside.away(i) ? opacity_there(i) : up.opacity * fade;
      return {multiply(up.m, n.local), opacity, mask ? own : own * up.light,
              up.scale * n[S::PropertyId::StrokeScale][0]};
    };
    // Each by its own Visible, those of the nodes above it as far as `top`, and of what it stands beside.
    const std::function<bool(std::uint32_t)> shown = [&](std::uint32_t i) {
      for (std::uint32_t a = std::uint32_t(parent(i)); a != top; a = std::uint32_t(parent(a))) {
        if (at(a)[S::PropertyId::Visible][0] == 0) return false;
        if (const auto by = host(a); by && !shown(*by)) return false;
      }
      const auto by = host(i);
      return !by || shown(*by);
    };
    const auto draw = [&](std::uint32_t i) {
      const Passed x = down(i);
      const std::size_t before = out.size();
      if (prep(i).draws_2d()) {
        EvaluatedNode n = at(i);
        n.opacity = n.within = x.opacity, n.stroke_scale = x.scale;
        Mat4 m = x.m;
        const std::array<double, 6> to = from.map ? after(*from.map, affine2(m)) : affine2(m);
        m[0] = to[0], m[1] = to[1], m[4] = to[2], m[5] = to[3], m[12] = to[4], m[13] = to[5];
        draws(n, i, times_[k], m, out);
        for (std::size_t d = before; d < out.size() && prep(i).part != S::Part::Clip; ++d) set_light(*out[d], from.lit ? x.light : e_.overlay_light(x.light, e_.fixed(prep(i).entity)));
      }
      drawn(i, x.m, x.opacity, std::uint32_t(out.size() - before));
    };
    draw(top);
    paint_in_order(prep(top).children, beside, at, [&](std::uint32_t i) { return std::span<const std::uint32_t>(prep(i).children); },
                   [&](std::uint32_t i) { return prep(i).part; },
                   [&](std::uint32_t i) { return at(i)[S::PropertyId::Visible][0] != 0 && (!beside.away(i) || shown(i)); }, draw);
  }

  /// The layers in the world, each with what it shows.
  std::unique_ptr<S::WorldSectionT> world(const std::vector<FrameLayers::Picture>& pictures) const {
    auto out = std::make_unique<S::WorldSectionT>();
    for (const FrameLayers::Picture& p : pictures) {
      auto l = std::make_unique<S::SeenLayerT>();
      GroupRuns runs(e_, Beside(e_.ordered, [&](std::uint32_t i) -> const EvaluatedNode& { return steps_.node(0, i); }), p.node);
      std::vector<double> within(e_.grouped.size(), 1);  // by the group: what fades its picture in this one
      content(0, p.node, {.lit = true}, l->draws, [&](std::uint32_t i, const Mat4&, double opacity, std::uint32_t count) {
        if (!e_.grouped.empty()) runs.add(e_.group_of[i], count);
        if (prep(i).fades) within[std::size_t(e_.group_of[i])] = opacity;
        if (i != p.node) return;  // how the layer itself is laid down is said once, for its picture
        for (std::size_t d = l->draws.size() - count; d < l->draws.size(); ++d) l->draws[d]->blend = flatbuffers::nullopt;
      });
      if (l->draws.empty()) continue;
      if (!e_.grouped.empty())
        l->groups = runs.made([&](std::uint32_t i) -> const EvaluatedNode& { return steps_.node(0, i); },
                              [&](std::uint32_t i) { return steps_.node(0, i)[S::PropertyId::Visible][0] != 0; },
                              [&](std::uint32_t i) { return within[std::size_t(e_.group_of[i])]; });
      l->entity = prep(p.node).entity;
      for (const LayerMap& m : p.seen) l->seen.emplace_back(S::Affine2d(flatbuffers::span<const double, 6>(m.affine)), m.stroke);
      l->z = p.z, l->blur = p.blur, l->opacity = p.opacity, l->brightness = p.brightness, l->blend = prep(p.node).blend;
      out->layers.push_back(std::move(l));
    }
    return out->layers.empty() ? nullptr : std::move(out);
  }

  /// Node i's Path as drawn (drawn_path), a clipped curve cut once within the frame while its
  /// path, local bounds, world matrix, box (drawn_half_extents: a stroke scale can change
  /// while the rest holds) and the draw's scene map (draw_scene_map: the clip's weld reads it)
  /// are bit-identical from one shutter step to the next
  /// (the steps' scenes hold every path alive while the frame is realized). Never kept past it.
  /// Where `bounds` is given, it receives the drawn path's (drawn_path's), kept with the cut; where
  /// `seams` is given, it is pointed at the cut's seams (drawn_path's), kept with the cut too (the
  /// key needs nothing more: they are a function of it), valid until the next call.
  std::shared_ptr<const EvaluatedPath> drawn_once(const EvaluatedNode& n, std::uint32_t i, const curve::Affine& map,
                                                  Bounds* bounds = nullptr,
                                                  const std::vector<CutSeam>** seams = nullptr) const {
    if (!prep(i).clipped(n) || !g_clip_reuse.load(std::memory_order_relaxed)) {
      if (seams) *seams = &seams_;
      return drawn_path(e_, n, i, map, bounds, seams ? &seams_ : nullptr);
    }
    Cut& c = cuts_[i];
    const std::array<double, 2> half = drawn_half_extents(e_, n, prep(i).drawn(n));
    if (!(c.drawn && c.source == n.geometry.path.get() && same_bits(c.world, n.world) &&
          same_bits(c.local_bounds, n.local_bounds) && same_bits(c.half, half) && same_bits(c.map, map))) {
      c = {n.geometry.path.get(), n.world, n.local_bounds, half, map, nullptr, {}, {}};
      c.drawn = drawn_path(e_, n, i, map, &c.bounds, &c.seams);
    }
    if (bounds) *bounds = c.bounds;
    if (seams) *seams = &c.seams;
    return c.drawn;
  }

  /// Node i's geometry as a snapshot union, or nothing when it has none to draw. `map`: the
  /// draw's scene map (draw_scene_map).
  std::optional<S::Geometry2DUnion> geometry(const EvaluatedNode& n, std::uint32_t i, const curve::Affine& map) const {
    S::Geometry2DUnion u;
    const std::shared_ptr<const EvaluatedPath> drawn =
        n.geometry.kind == NodeGeometry::Kind::Path ? drawn_once(n, i, map) : nullptr;  // a plot cut to the view
    const EvaluatedPath* path = drawn.get();
    std::shared_ptr<const EvaluatedPath> trail;  // a trail shown partly, materialised (trail.h)
    if (n.geometry.kind == NodeGeometry::Kind::Trail) {
      const auto range = held_range(*prep(i).trail, n.geometry);
      if (!range) return std::nullopt;
      if (range->whole()) {  // by its resource's hash, as a wholly shown resource
        S::PathGeometryT g;
        g.path = std::make_unique<S::Hash256>(hash256(range->resource));
        u.Set(std::move(g));
        return u;
      }
      trail = materialise_trail(*range);
      path = trail.get();
    }
    if (n.geometry.kind == NodeGeometry::Kind::PathResource) {
      if (inline_.empty() || !std::binary_search(inline_.begin(), inline_.end(), i)) {
        S::PathGeometryT g;
        g.path = std::make_unique<S::Hash256>(hash256(n.geometry.resource));
        u.Set(std::move(g));
        return u;
      }
      path = prep(i).ops_source_at(n).get();  // another step of the frame draws it cut: inline here too
    }
    if (!path) return std::nullopt;
    S::InlinePathT g = narrowed_path(*path);
    if (g.verbs.empty()) return std::nullopt;
    u.Set(std::move(g));
    return u;
  }

  /// A LatticeLines node's stroke draws at one step (lattice_lines.h): the opacity gate is
  /// the caller's; each draw that can show, its points re-based (rebase). Its width takes
  /// the StrokeScale of the node and of each ancestor except the view group, multiplied
  /// root-down as the inherited scale is (so at a view scale of 1 its bits are stroke_width's).
  void lattice(const EvaluatedNode& n, std::uint32_t i, std::vector<std::unique_ptr<S::Draw2DT>>& out,
               const StepScene* scene) const {
    if (!scene) return;  // a card's draws: preparation refuses a lattice on a card
    std::vector<std::uint32_t> chain;
    for (std::int32_t x = std::int32_t(i); x >= 0; x = prep(std::uint32_t(x)).parent) chain.push_back(std::uint32_t(x));
    double scale = 1;
    for (auto it = chain.rbegin(); it != chain.rend(); ++it)
      if (*it != e_.view_group) scale *= scene->node(*it)[S::PropertyId::StrokeScale][0];
    const double width = n[S::PropertyId::StrokeWidth][0] * scale;
    const double alpha = n[S::PropertyId::StrokeOpacity][0];
    if (!stroke_shows(width, alpha)) return;
    double z = 1;
    if (e_.view_group != kWorldFrame) {
      const Mat4& v = scene->node(e_.view_group).world;
      z = std::hypot(v[0], v[1]);
    }
    const Mat4& world = n.world;
    const std::array<double, 2> q0 = anchor(world);
    std::optional<std::array<double, 6>> to_scene;
    if (prep(i).in_view) to_scene = affine2(e_.relative(*scene, i, e_.view_group, Activation{}));
    for (const LatticeDraw& ld : lattice_draws(*prep(i).lattice, world, z, e_.frame_size)) {
      const double w = width * ld.weight, a = alpha * ld.weight;
      if (!stroke_shows(w, a)) continue;
      S::InlinePathT g = narrowed_path(rebase(ld.path, q0));
      if (g.verbs.empty()) continue;
      auto d = std::make_unique<S::Draw2DT>();
      d->entity = prep(i).entity;
      d->geometry.Set(std::move(g));
      d->transform = affine2f(rebased(affine2(world), q0));
      if (to_scene) d->scene_map = affine2f(rebased(*to_scene, q0));
      S::SolidPaintT paint;
      const auto c = held(n[S::PropertyId::StrokeColor]);
      paint.color = std::make_unique<S::Vec4f>(f32(c[0]), f32(c[1]), f32(c[2]), f32(clamp01(a)));
      d->paint.Set(std::move(paint));
      set_blend(*d, prep(i));
      set_light(*d, e_.overlay_light(n.brightness, e_.fixed(prep(i).entity)));
      d->opacity = f32(clamp01(n.within));
      d->fill_rule = S::FillRule::NonZero;  // a stroke is filled non-zero (snapshot.fbs)
      d->stroke = std::make_unique<S::StrokeT>();
      d->stroke->width = f32(w);
      d->stroke->join = prep(i).drawn(n).join;
      d->stroke->cap = prep(i).drawn(n).cap;
      d->stroke->miter_limit = prep(i).drawn(n).written_miter();
      out.push_back(std::move(d));
    }
  }

  /// K5.d's writer half for node i's draws at one step (decide_rebase decides): the geometry the
  /// plain form would write and its bounds (a clipped plot's cut's, as the clip took them), the
  /// decision, the census, and each Written draw's record, its maps composed with T(q0) in double
  /// and narrowed once. True when the decision is Rebased (the draws written, culled or empty);
  /// false for the plain form. `fill` and `stroke`: the alphas of the draws that show.
  bool rebased_draws(const EvaluatedNode& n, std::uint32_t i, const Mat4& transform,
                     std::vector<std::unique_ptr<S::Draw2DT>>& out, const StepScene& scene, std::optional<float> fill,
                     std::optional<float> stroke, float width, float opacity, const curve::Affine& map) const {
    RebaseInput in;
    in.to_scene = affine2(e_.relative(scene, i, e_.view_group, Activation{}));  // the view map, every call
    std::shared_ptr<const EvaluatedPath> cut;  // a clipped plot's, held while it is read
    if (n.geometry.kind == NodeGeometry::Kind::Path) {
      if (prep(i).clipped(n)) {
        const std::vector<CutSeam>* seams = nullptr;  // the cut's, held with it
        cut = drawn_once(n, i, map, &in.bounds, &seams);
        if (!cut) return false;
        in.path = cut.get();
        in.seams = *seams;
      } else {
        in.path = n.geometry.path.get();  // drawn as it is (drawn_path): no copy of its pointer
        if (!in.path) return false;
        in.bounds = n.local_bounds;
      }
    } else if (n.geometry.kind == NodeGeometry::Kind::PathResource) {
      if (!inline_.empty() && std::binary_search(inline_.begin(), inline_.end(), i))
        in.path = prep(i).ops_source_at(n).get();
      else
        in.data = prep(i).path_data_at(n);
      if (!in.path && !in.data) return false;
      in.bounds = n.local_bounds;
    } else if (n.geometry.kind == NodeGeometry::Kind::Trail) {  // C3 V7: whole, its resource; else materialised
      const auto range = held_range(*prep(i).trail, n.geometry);
      if (!range) return false;
      if (range->whole()) {
        in.data = range->data;
      } else {
        cut = materialise_trail(*range);
        in.path = cut.get();
      }
      in.bounds = n.local_bounds;  // the whole polyline's: the switch's and the cull's superset
    } else {
      return false;
    }
    in.world = affine2(transform);
    in.fill = fill.has_value();
    in.stroke = stroke.has_value();
    in.reach = stroke ? stroke_reach(n, prep(i).drawn(n)) : 0;
    in.frame_size = e_.frame_size;
    in.form = form_;
    RebaseDecision d = decide_rebase(in);
    if (d.form == RebaseDecision::Form::Plain) return false;
    switched_ += std::uint64_t(in.fill) + std::uint64_t(in.stroke);  // at the decision, whatever is written
    if (d.form == RebaseDecision::Form::PlainPastSwitch) return false;
    using Part = RebaseDecision::Part;
    culled_ += std::uint64_t(d.fill.part == Part::Culled) + std::uint64_t(d.stroke.part == Part::Culled);
    if (d.fill.part != Part::Written && d.stroke.part != Part::Written) return true;
    const std::array<double, 6>& to_scene = in.to_scene;
    auto write = [&](RebaseDecision::Draw draw, S::PropertyId color, float alpha, bool is_fill) {
      auto r = std::make_unique<S::Draw2DT>();
      if (!painted(e_, *r, n, prep(i), color, alpha, &draw.q0)) return;
      r->entity = prep(i).entity;
      r->geometry.Set(std::move(draw.points));
      r->transform = affine2f(rebased_affine(in.world, draw.q0));
      r->scene_map = affine2f(rebased_affine(to_scene, draw.q0));
      r->opacity = opacity;
      if (is_fill) {
        r->fill_rule = prep(i).drawn(n).fill_rule;
      } else {
        r->fill_rule = S::FillRule::NonZero;  // a stroke is filled non-zero (snapshot.fbs)
        r->stroke = std::make_unique<S::StrokeT>();
        r->stroke->width = width;
        r->stroke->join = prep(i).drawn(n).join;
        r->stroke->cap = prep(i).drawn(n).cap;
        r->stroke->miter_limit = prep(i).drawn(n).written_miter();
      }
      out.push_back(std::move(r));
      ++rebased_;
    };
    if (d.fill.part == Part::Written) write(std::move(d.fill), S::PropertyId::FillColor, *fill, true);
    if (d.stroke.part == Part::Written) write(std::move(d.stroke), S::PropertyId::StrokeColor, *stroke, false);
    return true;
  }

  /// Whether node i's draw keeps its plain form by K5.d's cheap test, decided before
  /// rebased_draws looks anything up (RebaseForm::Switch only): for a resource and for a Path that
  /// is not a clipped curve, the bounds decide_rebase would read are the node's own; a kind it
  /// does not draw is plain. A clipped curve's bounds are its cut's: rebased_draws decides it.
  bool keeps_plain(const EvaluatedNode& n, std::uint32_t i, const Mat4& t) const {
    switch (n.geometry.kind) {
      case NodeGeometry::Kind::Path:
        if (prep(i).clipped(n)) return false;
        break;
      case NodeGeometry::Kind::PathResource:
      case NodeGeometry::Kind::Trail: break;
      default: return true;
    }
    return overlay_keeps_plain({t[0], t[1], t[4], t[5], t[12], t[13]}, n.local_bounds);  // affine2's
  }

  /// A node's fill and stroke draws, path-local -> `frame` (an inverse world, or
  /// identity for the screen). `scene`, for an overlay draw: the state whose relative()
  /// gives a node under the view group its scene map (Draw2D.scene_map). A clip gives one draw whatever it is: where
  /// nothing of it is left (no points, or none by the view), a path without points, inside which nothing shows.
  void draws(const EvaluatedNode& n, std::uint32_t i, std::int64_t time, const Mat4& transform,
             std::vector<std::unique_ptr<S::Draw2DT>>& out, const StepScene* scene = nullptr) const {
    const std::size_t drawn = out.size(), refused = unresolved_.size();
    drawn_by(n, i, time, transform, out, scene);
    if (prep(i).part != S::Part::Clip || out.size() != drawn) return;
    if (unresolved_.size() != refused && !unresolved_.back().drawn) return;
    constexpr float identity[6] = {1, 0, 0, 1, 0, 0};
    const S::Affine2f at(flatbuffers::span<const float, 6>{identity});
    auto d = std::make_unique<S::Draw2DT>();
    painted(e_, *d, n, prep(i), S::PropertyId::FillColor, 1, nullptr);
    d->entity = prep(i).entity;
    d->geometry.Set(S::InlinePathT{});
    d->transform = std::make_unique<S::Affine2f>(at);
    if (scene && prep(i).in_view) d->scene_map = std::make_unique<S::Affine2f>(at);
    d->fill_rule = prep(i).fill_rule;
    d->opacity = 1;
    out.push_back(std::move(d));
  }
  void drawn_by(const EvaluatedNode& n, std::uint32_t i, std::int64_t time, const Mat4& transform,
                std::vector<std::unique_ptr<S::Draw2DT>>& out, const StepScene* scene) const {
    const bool clip = prep(i).part == S::Part::Clip;  // its fill region alone, whatever its paint
    if (!clip && !opacity_shows(n.opacity)) return;
    if (prep(i).lattice) return lattice(n, i, out, scene);
    const float opacity = clip ? 1.0f : f32(clamp01(n.within));
    const bool fills = clip || fill_shows(n[S::PropertyId::FillOpacity][0]);
    const bool strokes = !clip && stroke_shows(stroke_width(n), n[S::PropertyId::StrokeOpacity][0]);
    if (!fills && !strokes) return;
    const float fill = clip ? 1.0f : f32(clamp01(n[S::PropertyId::FillOpacity][0]));
    const float width = f32(stroke_width(n));
    const float stroke = f32(clamp01(n[S::PropertyId::StrokeOpacity][0]));
    if (n.geometry.path && !n.geometry.path->complete) {
      unresolved_.push_back(IncompleteDraw::of(i, time, *n.geometry.path));
      if (!unresolved_.back().drawn) return;
    }
    // Under the view group, by structure: the locals below it composed in double as the world
    // transform composes them (relative), narrowed once; the identity included. The map the
    // stroker reads for the draw, which the clip's weld reads too: that, else the transform.
    const Mat4* relative = scene && prep(i).in_view ? &e_.relative(*scene, i, e_.view_group, Activation{}) : nullptr;
    const curve::Affine map = draw_scene_map(transform, relative);
    if (scene && prep(i).in_view && form_ != RebaseForm::Plain &&
        !(form_ == RebaseForm::Switch && keeps_plain(n, i, transform)) &&
        rebased_draws(n, i, transform, out, *scene, fills ? std::optional<float>(fill) : std::nullopt,
                      strokes ? std::optional<float>(stroke) : std::nullopt, width, opacity, map))
      return;
    const auto geom = geometry(n, i, map);
    if (!geom) return;
    const std::array<double, 6> a = affine2(transform);
    float m[6];
    for (int k = 0; k < 6; ++k) m[k] = f32(a[k]);
    std::optional<S::Affine2f> to_scene;
    if (relative) {
      const float v[6] = {map.a, map.b, map.c, map.d, map.e, map.f};
      to_scene.emplace(flatbuffers::span<const float, 6>(v));
    }
    auto make = [&](S::PropertyId color, float alpha) {
      auto d = std::make_unique<S::Draw2DT>();
      if (!painted(e_, *d, n, prep(i), color, alpha, nullptr)) return std::unique_ptr<S::Draw2DT>();
      d->entity = prep(i).entity;
      d->geometry = *geom;
      d->transform = std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(m));
      if (to_scene) d->scene_map = std::make_unique<S::Affine2f>(*to_scene);
      d->opacity = opacity;
      return d;
    };
    if (fills) {  // the one fill test: a curve is not clipped where it holds (NodePrep::clipped)
      if (auto d = make(S::PropertyId::FillColor, fill)) {
        d->fill_rule = prep(i).drawn(n).fill_rule;
        out.push_back(std::move(d));
      }
    }
    if (auto d = strokes ? make(S::PropertyId::StrokeColor, stroke) : nullptr) {
      d->fill_rule = S::FillRule::NonZero;  // a stroke is filled non-zero (snapshot.fbs)
      d->stroke = std::make_unique<S::StrokeT>();
      d->stroke->width = width;
      d->stroke->join = prep(i).drawn(n).join;
      d->stroke->cap = prep(i).drawn(n).cap;
      d->stroke->miter_limit = prep(i).drawn(n).written_miter();
      out.push_back(std::move(d));
    }
  }

  /// Per node, whether no step of its evaluation ran again after the first shutter step
  /// (static_path.cpp evaluate_steps), so that its values, and its ancestors' that its draws read,
  /// are the first step's bit for bit at every step. Empty, none held, for one scene and under
  /// the reference path, which shares nothing. Left out: a lattice, which reads the view group's
  /// world whether or not it is an ancestor; and a clipped curve while clip reuse is off, which
  /// then cuts at every step (set_clip_reuse).
  std::vector<char> held_nodes() const {
    std::vector<char> held;
    if (reference_ || steps() < 2) return held;
    held.assign(e_.nodes.size(), 1);
    for (std::uint32_t s : steps_.rerun) held[e_.order[s].node] = 0;  // evaluate_steps' own list
    const bool clip_reuse = g_clip_reuse.load(std::memory_order_relaxed);
    for (std::uint32_t i = 0; i < held.size(); ++i)
      if (prep(i).lattice || (prep(i).clipped_curve && !clip_reuse)) held[i] = 0;
    return held;
  }

  /// The overlay's steps, written into `frame`'s tree. A held node (held_nodes) draws at a later
  /// step what it drew at step 0: the same objects (FrameObjects::borrow), the same curves
  /// unresolved at that step's time, and the same K5.d counts, as draws() would give again.
  void overlay(FrameObjects& frame) const {
    frame.release();  // a section already in `frame` gives its borrowed slots back before it goes
    frame.tree().overlay = std::make_unique<S::OverlaySectionT>();
    S::OverlaySectionT* const o = frame.tree().overlay.get();
    std::vector<std::vector<std::uint8_t>> encodings;
    const std::size_t first = unresolved_.size();
    const std::vector<char> held_node = held_nodes();
    struct AtFirst {  // a held node's draws at step 0, and what drawing them counted
      std::uint32_t begin = 0, end = 0;
      std::uint64_t rebased = 0, culled = 0, switched = 0;
      bool drawn = false;
      std::optional<IncompleteDraw> incomplete;  // what draws() recorded at step 0
    };
    std::vector<AtFirst> at_first(held_node.size());
    for (std::size_t k = 0; k < steps_.size(); ++k) {
      const StepScene sc = steps_.step(k);
      o->steps.push_back(std::make_unique<S::OverlayStepT>());
      S::OverlayStepT& step = *o->steps.back();
      const auto draw = [&](std::uint32_t i) {
        if (!prep(i).draws_2d() || prep(i).embedding != S::Embedding::Screen) return;
        const EvaluatedNode& n = steps_.node(k, i);
        if (held_node.empty() || !held_node[i]) return draws(n, i, sc.time, n.world, step.draws, &sc);
        AtFirst& a = at_first[i];
        if (k == 0) {
          const std::size_t begin = step.draws.size(), unresolved = unresolved_.size();
          const std::uint64_t rebased = rebased_, culled = culled_, switched = switched_;
          draws(n, i, sc.time, n.world, step.draws, &sc);
          a = {std::uint32_t(begin), std::uint32_t(step.draws.size()), rebased_ - rebased, culled_ - culled,
               switched_ - switched, true,
               unresolved_.size() != unresolved ? std::optional(unresolved_.back()) : std::nullopt};
        } else if (a.drawn) {
          for (std::uint32_t d = a.begin; d < a.end; ++d) frame.borrow(k, d);
          if (a.incomplete) {
            a.incomplete->time = sc.time;
            unresolved_.push_back(*a.incomplete);
          }
          rebased_ += a.rebased, culled_ += a.culled, switched_ += a.switched;
        } else {  // not reached at step 0 (paint skipped it): drawn as its own
          draws(n, i, sc.time, n.world, step.draws, &sc);
        }
      };
      const auto at = [&](std::uint32_t i) -> const EvaluatedNode& { return steps_.node(k, i); };
      GroupRuns runs(e_, Beside(e_.ordered, at));
      const auto apart = [&](std::uint32_t top) {
        const std::optional<FrameLayers::Flat> f = layers_.flat(top, times_[k]);
        if (!f) return;
        const Mat4 up = prep(top).in_view ? e_.relative(sc, top, e_.view_group, Activation{}) : Mat4{};
        content(k, top, {f->map, f->opacity, f->brightness, f->stroke}, step.draws, [&](std::uint32_t i, const Mat4& m, double, std::uint32_t count) {
          for (std::size_t d = step.draws.size() - count; d < step.draws.size() && prep(i).in_view; ++d)
            step.draws[d]->scene_map = affine2f(affine2(multiply(up, m)));
          if (!e_.grouped.empty()) runs.add(e_.group_of[i], count);
        });
      };
      if (e_.grouped.empty()) {
        paint(k, e_.roots, draw, apart);
      } else {
        paint(k, e_.roots, [&](std::uint32_t i) {
          const std::size_t before = step.draws.size();
          draw(i);
          runs.add(e_.group_of[i], std::uint32_t(step.draws.size() - before));
        }, apart);
        step.groups = runs.made(at, [&](std::uint32_t i) { return at(i).visible; },
                                [&](std::uint32_t i) { return at(i).within; });
      }
      if (reference_ && steps() > 1) {
        flatbuffers::FlatBufferBuilder fbb;
        fbb.ForceDefaults(true);
        fbb.Finish(S::OverlayStep::Pack(fbb, &step));
        encodings.push_back(ir::canonical_encoding(ir::object_of<S::OverlayStep>(),
                                                   *flatbuffers::GetRoot<flatbuffers::Table>(fbb.GetBufferPointer())));
      }
    }
    const bool held =
        reference_ ? std::all_of(encodings.begin(), encodings.end(), [&](const auto& e) { return e == encodings[0]; })
                   : std::all_of(o->steps.begin() + 1, o->steps.end(),
                                 [&](const auto& step) { return same_step(*step, *o->steps[0]); });
    if (held) {
      frame.release();
      o->steps.resize(1);
    }
    // A held frame's one scene stands for every shutter step: the curves its draws
    // read unresolved are so at each step's time, as the reference path names them.
    const std::size_t last = unresolved_.size();
    for (std::size_t k = steps_.size(); k < times_.size(); ++k)
      for (std::size_t u = first; u < last; ++u) {
        IncompleteDraw x = unresolved_[u];
        x.time = times_[k];
        unresolved_.push_back(x);
      }
  }

  // -- Tier 1 ---------------------------------------------------------------------

  /// Ink is drawn unlit: what light there is, and its look, shows on scene-referred draws and cards alone.
  static bool shows_light(const S::Tier1SectionT& t) {
    const auto lit = [](const auto& x) { return x->domain == S::RadiometricDomain::SceneReferred; };
    return std::any_of(t.draws.begin(), t.draws.end(), lit) || std::any_of(t.cards.begin(), t.cards.end(), lit);
  }

  std::unique_ptr<S::Tier1SectionT> tier1() const {
    auto t = std::make_unique<S::Tier1SectionT>();
    std::vector<std::uint32_t> nodes, cards;  // of the draws, and of the cards
    for (std::uint32_t i = 0; i < e_.nodes.size(); ++i) {
      const NodePrep& p = prep(i);
      if (!steps_.opened(i).visible) continue;
      // Independent: a Surface that sets PlanarInWorld is a draw and a card root.
      if (p.kind == S::NodeKind::Surface)
        if (auto d = draw3d(i)) t->draws.push_back(std::move(d)), nodes.push_back(i);
      if (p.card == std::int32_t(i))
        if (auto c = card(i)) t->cards.push_back(std::move(c)), cards.push_back(i);
    }
    if (!shows_light(*t)) return t;
    std::vector<std::uint32_t> lights;
    for (std::uint32_t i = 0; i < e_.nodes.size(); ++i)
      if (prep(i).kind == S::NodeKind::Light) lights.push_back(i);
    LightSteps steps(e_, lights);
    steps.open([&](std::uint32_t i) -> const EvaluatedNode& { return steps_.opened(i); });
    // With one scene for all of the steps what surfaces send on may still go on from step to step.
    const std::size_t each = steps.within(times_.front(), times_.back()) ? times_.size() : steps_.size();
    for (std::size_t n = 0; n < each; ++n) {
      const std::size_t k = std::min(n, steps_.size() - 1);
      steps.add(times_[n], origin_, [&](std::uint32_t i) -> const EvaluatedNode& { return steps_.node(k, i); }, [&](std::uint32_t i) -> const Mat4& { return steps_.node(k, i).world; });
    }
    const FrameLight light = steps.done();
    const auto vec = [](const std::array<float, 3>& v) { return S::Vec3f(v[0], v[1], v[2]); };
    for (const FrameLight::Lamp& l : light.lamps) {
      const NodePrep& p = prep(l.node);
      auto lamp = std::make_unique<S::LampT>();
      lamp->kind = p.light;
      lamp->angular_size = p.angular_size;
      lamp->width = p.width;
      lamp->height = p.height;
      lamp->two_sided = p.two_sided;
      lamp->casts_shadows = p.casts_shadows;
      for (const ir::LampValue& v : l.value.values) {
        auto value = std::make_unique<S::LampValueT>();
        value->direction = std::make_unique<S::Vec3f>(vec(v.direction));
        if (p.light == S::LightKind::Rectangle) value->place = std::make_unique<S::Mat4f>(flatbuffers::span<const float, 16>(v.place));
        value->color = std::make_unique<S::Vec3f>(vec(v.color));
        value->strength = v.strength;
        if (p.light == S::LightKind::Ball) value->at = std::make_unique<S::Vec3f>(vec(v.at)), value->radius = v.radius, value->angle = v.angle, value->softness = v.softness;
        lamp->values.push_back(std::move(value));
      }
      lamp->steps = l.value.steps;
      if (p.stands_in >= 0 && p.casts_shadows)
        for (std::size_t k = 0; k < nodes.size(); ++k)
          if (is_under(e_.nodes, nodes[k], p.stands_in)) lamp->stands_in.push_back(std::uint32_t(k));
      t->lamps.push_back(std::move(lamp));
    }
    if (FrameReach reach(e_, light.lamps); reach.asks()) {
      for (std::size_t k = 0; k < nodes.size(); ++k)
        reach.add(nodes[k], t->draws[k]->domain == S::RadiometricDomain::SceneReferred, t->draws[k]->casts_shadows);
      for (std::size_t k = 0; k < cards.size(); ++k) reach.add(cards[k], t->cards[k]->domain == S::RadiometricDomain::SceneReferred, false);
      reach.done();
      for (const ir::DrawLamps& r : reach.rows) t->draw_lamps.push_back(S::DrawLamps(r.lights, r.casts));
      for (std::size_t k = 0; k < reach.of.size(); ++k) (k < nodes.size() ? t->draws[k]->lamps : t->cards[k - nodes.size()]->lamps) = reach.of[k];
    }
    if (const auto sky = ir::matte_part(light.sky); !sky.dark()) {
      t->sky = std::make_unique<S::SkyLightT>();
      for (const ir::SkyValue& v : sky.values) t->sky->values.push_back(S::SkyValue(vec(v.overhead), vec(v.horizon), vec(v.ground)));
      t->sky->steps = sky.steps;
    }
    if (const auto fill = ir::matte_part(light.fill); !fill.dark()) {
      t->fill = std::make_unique<S::FillLightT>();
      for (const auto& v : fill.values) t->fill->values.push_back(vec(v.color));
      t->fill->steps = fill.steps;
    }
    if (!light.sent.places.empty()) t->sent = ir::sent_table(light.sent);
    return t;
  }

  std::unique_ptr<S::Tier1DrawT> draw3d(std::uint32_t i) const {
    const NodePrep& p = prep(i);
    const EvaluatedNode& n = steps_.opened(i);
    const float alpha = f32(clamp01(n.opacity));
    if (!(alpha > 0)) return nullptr;
    auto d = std::make_unique<S::Tier1DrawT>();
    d->entity = p.entity;
    if (p.geometry.kind == NodeGeometry::Kind::Mesh) {
      S::MeshGeometryT g;
      g.mesh = std::make_unique<S::Hash256>(hash256(p.geometry.resource));
      d->geometry.Set(std::move(g));
    } else {
      const KernelInfo& k = p.kernel;
      S::KernelGeometryT g;
      g.kernel = std::make_unique<S::Hash256>(hash256(k.hash));
      g.outputs.assign(k.outputs.begin(), k.outputs.end());
      g.leaf_count = std::uint32_t(k.leaves.size());
      std::vector<std::vector<float>> slices;
      for (const EvaluatedScene& sc : steps_.scenes) {  // each step's own time and reads
        std::vector<float> slice;
        for (double v : e_.surface_values(i, sc)) slice.push_back(f32(v));
        slices.push_back(std::move(slice));
      }
      const bool held = std::all_of(slices.begin(), slices.end(), [&](const std::vector<float>& s) {
        return s.empty() || std::memcmp(s.data(), slices[0].data(), s.size() * sizeof(float)) == 0;
      });
      for (std::size_t s = 0; s < (held ? 1 : slices.size()); ++s)
        g.params.insert(g.params.end(), slices[s].begin(), slices[s].end());
      g.u_samples = k.u_samples;
      g.v_samples = k.v_samples;
      g.domain = std::make_unique<S::Vec4f>(f32(k.domain[0]), f32(k.domain[1]), f32(k.domain[2]), f32(k.domain[3]));
      d->geometry.Set(std::move(g));
    }
    d->model = per_step(i);
    d->material = std::make_unique<S::MaterialT>();
    const auto& base = n[S::PropertyId::BaseColor];
    const auto& emission = n[S::PropertyId::Emission];
    d->material->base_color = std::make_unique<S::Vec4f>(f32(base[0]), f32(base[1]), f32(base[2]), alpha);
    d->material->metalness = f32(n[S::PropertyId::Metalness][0]);
    d->material->roughness = f32(n[S::PropertyId::Roughness][0]);
    d->material->emission = std::make_unique<S::Vec3f>(f32(emission[0]), f32(emission[1]), f32(emission[2]));
    if (const float share = p.color_by ? f32(clamp01(n[S::PropertyId::ColorByShare][0])) : 0; share > 0) {
      const NodePrep::ColorByPrep& by = *p.color_by;
      if (share == 1) d->material->base_color = std::make_unique<S::Vec4f>(0, 0, 0, alpha);
      auto c = std::make_unique<S::ValueColorT>();
      c->value = by.value;
      c->low = by.low;
      c->high = by.high;
      c->share = share;
      c->stops = std::make_unique<S::GradientStopsT>();
      c->stops->interpolation = by.interpolation;
      for (const auto& [place, rgb] : by.stops) {
        c->stops->places.push_back(place);
        c->stops->colors.push_back(S::Vec4f(rgb[0], rgb[1], rgb[2], 1));
      }
      d->material->color_by = std::move(c);
    }
    d->translucent = alpha < 1.0f;
    d->domain = p.domain == S::RadiometricDomain::Inherit ? S::RadiometricDomain::SceneReferred : p.domain;
    if (d->domain == S::RadiometricDomain::DisplayReferred) {  // drawn unlit: these show nothing
      d->material->metalness = 0;
      d->material->roughness = 0;
      d->material->emission = std::make_unique<S::Vec3f>(0, 0, 0);
    }
    d->double_sided = p.double_sided || (p.closed && holds_camera(i));
    d->casts_shadows = p.casts_shadows && d->domain == S::RadiometricDomain::SceneReferred;
    d->glass = d->translucent && d->domain == S::RadiometricDomain::SceneReferred && e_.never_opaque(i);
    return d;
  }

  /// Whether the camera is in the box round node i at a step of the frame (inside.h).
  bool holds_camera(std::uint32_t i) const {
    const std::uint32_t cam = std::uint32_t(e_.camera);
    for (std::size_t k = 0; k < steps_.size(); ++k) {
      const EvaluatedNode &n = steps_.node(k, i), &c = steps_.node(k, cam);
      const auto [time, reads] = e_.taken_by(i, steps_.scenes[k]);
      if (holds_eye(prep(i).closed_in(n, time, reads), n.world, eye_box(c, c.world, prep(cam).projection, e_.frame_size))) return true;
    }
    return false;
  }

  /// Node i's transform at the opening in the frame of its ancestor `root`: the local transforms
  /// from just below the root down to i, composed (the identity for the root),
  /// never an inverse, which a flattened card (a zero scale) does not have.
  Mat4 in_card_frame(std::uint32_t i, std::uint32_t root) const {
    static constexpr Mat4 kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    Mat4 m = kIdentity;
    for (std::uint32_t j = i; j != root; j = std::uint32_t(prep(j).parent)) m = multiply(steps_.opened(j).local, m);
    return m;
  }

  /// An in-world card: its root's plane per step, and the 2D content on it at the
  /// opening in plane units.
  std::unique_ptr<S::InWorldCardT> card(std::uint32_t root) const {
    auto c = std::make_unique<S::InWorldCardT>();
    const std::uint32_t self[1] = {root};
    const auto at = [&](std::uint32_t i) -> const EvaluatedNode& { return steps_.opened(i); };
    GroupRuns runs(e_, Beside(e_.ordered, at));
    paint(kOpening, self, [&](std::uint32_t i) {
      if (!prep(i).draws_2d() || prep(i).card != std::int32_t(root)) return;
      const std::size_t before = c->draws.size();
      draws(steps_.opened(i), i, opens_, in_card_frame(i, root), c->draws);
      if (!e_.grouped.empty()) runs.add(e_.group_of[i], std::uint32_t(c->draws.size() - before));
    }, [](std::uint32_t) {});  // no layer lies on a card
    if (c->draws.empty()) return nullptr;
    if (!e_.grouped.empty())
      c->groups = runs.made(at, [&](std::uint32_t i) { return at(i).visible; }, [&](std::uint32_t i) { return at(i).within; });
    c->entity = prep(root).entity;
    c->plane = per_step(root);
    c->domain =
        prep(root).domain == S::RadiometricDomain::Inherit ? S::RadiometricDomain::DisplayReferred : prep(root).domain;
    return c;
  }

  // -- view ----------------------------------------------------------------------

  std::unique_ptr<S::ViewSectionT> view(bool tier1_empty) const {
    auto v = std::make_unique<S::ViewSectionT>();
    v->background = std::make_unique<S::Vec3f>(f32(e_.background[0]), f32(e_.background[1]), f32(e_.background[2]));
    if (e_.background_of != kWorldFrame) {
      const auto& c = steps_.scenes[0].nodes[e_.background_of][S::PropertyId::FillColor];
      v->background = std::make_unique<S::Vec3f>(f32(c[0]), f32(c[1]), f32(c[2]));
    }
    v->frame_size = std::make_unique<S::Vec2f>(f32(e_.frame_size[0]), f32(e_.frame_size[1]));
    if (tier1_empty) {
      // Nothing shows the camera or the exposure: the sentinel (snapshot.fbs header).
      auto step = std::make_unique<S::CameraStepT>();
      static constexpr Mat4 kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
      step->view_from_world = std::make_unique<S::Mat4f>(mat4f(kIdentity));
      v->steps.push_back(std::move(step));
      return v;
    }
    const std::uint32_t cam = std::uint32_t(e_.camera);
    const NodePrep& p = prep(cam);
    v->exposure_ev100 = f32(steps_.scenes[0].nodes[cam][S::PropertyId::ExposureEv100][0]);
    std::vector<std::unique_ptr<S::CameraStepT>> steps;
    for (std::size_t k = 0; k < steps_.size(); ++k) {
      const EvaluatedNode& n = steps_.node(k, cam);
      auto step = std::make_unique<S::CameraStepT>();
      step->view_from_world = std::make_unique<S::Mat4f>(mat4f(inverse(relative(n.world))));
      step->projection = p.projection;
      if (p.projection == S::Projection::Perspective)
        step->vertical_fov = f32(n[S::PropertyId::VerticalFov][0]);
      else
        step->ortho_height = f32(n[S::PropertyId::OrthoHeight][0]);
      step->near = f32(n[S::PropertyId::NearClip][0]);
      step->far = f32(n[S::PropertyId::FarClip][0]);
      const Lens lens = lens_of(p.projection, n, e_.frame_size[1]);
      if (lens.shift != std::array<float, 2>{}) step->shift = std::make_unique<S::Vec2f>(lens.shift[0], lens.shift[1]);
      if (lens.aperture != 0) step->aperture = lens.aperture, step->focus = lens.focus;
      steps.push_back(std::move(step));
    }
    auto equal = [](const S::CameraStepT& a, const S::CameraStepT& b) {
      auto bits = [](float f) {
        std::uint32_t u;
        std::memcpy(&u, &f, sizeof u);
        return u;
      };
      return same(*a.view_from_world, *b.view_from_world) && a.projection == b.projection &&
             bits(a.vertical_fov) == bits(b.vertical_fov) && bits(a.ortho_height) == bits(b.ortho_height) &&
             bits(a.near) == bits(b.near) && bits(a.far) == bits(b.far) && !a.shift == !b.shift &&
             (!a.shift || (bits(a.shift->x()) == bits(b.shift->x()) && bits(a.shift->y()) == bits(b.shift->y()))) &&
             bits(a.aperture.value_or(0)) == bits(b.aperture.value_or(0)) && bits(a.focus.value_or(0)) == bits(b.focus.value_or(0));
    };
    if (std::all_of(steps.begin(), steps.end(), [&](const auto& s) { return equal(*s, *steps[0]); })) steps.resize(1);
    v->steps = std::move(steps);
    return v;
  }

  const SceneEvaluator::Impl& e_;
  FrameLayers& layers_;
  const bool reference_;
  const std::int64_t opens_;
  const std::span<const std::int64_t> times_;
  FrameSteps own_;  // the reference path's steps
  // The frame's steps (FrameSteps: a later step owns only the nodes it ran again): own_, or
  // the caller's. Written through in const members for relative()'s products
  // (EvaluatedScene::in_frame), which draws() keeps in the step's own scene: one Realizer per
  // realize() call, on one thread, as cuts_.
  FrameSteps& steps_;
  mutable std::vector<IncompleteDraw> unresolved_;  // run()'s, by draws()
  std::array<double, 3> origin_{};
  std::vector<std::uint32_t> inline_;  // of e_.ops_on_resources, those some step draws cut: ascending
  const RebaseForm form_ = e_.rebase.form.load(std::memory_order_relaxed);  // read once a frame
  // K5.d's counts for this frame (Impl::rebase), added to the evaluator's once, by snapshot().
  mutable std::uint64_t rebased_ = 0, culled_ = 0, switched_ = 0;
  struct Cut {  // drawn_once: a clipped curve's last cut in this frame, and what it was cut from
    const EvaluatedPath* source = nullptr;
    Mat4 world{};
    Bounds local_bounds;
    std::array<double, 2> half{};
    curve::Affine map;
    std::shared_ptr<const EvaluatedPath> drawn;
    Bounds bounds;                // drawn's (drawn_path's)
    std::vector<CutSeam> seams;  // drawn's (drawn_path's): decide_rebase's RebaseInput::seams
  };
  mutable std::vector<CutSeam> seams_;  // drawn_once's, where it does not keep the cut
  // Mutable in a const Realizer: each realize() call builds its own Realizer and runs it on one
  // thread, so the memo is never shared between threads or outlives its frame.
  mutable std::unordered_map<std::uint32_t, Cut> cuts_;
};

std::atomic<bool> g_static_path{true};

/// Which frames the self-check also realizes through the reference path: every frame
/// while this is 1, else those whose index is a multiple of it. A pure function of the
/// frame, so a run checks the same frames in any order and from any thread; frame 0,
/// which most tests snapshot, is always among them.
constexpr std::int64_t kReferenceEvery = 1;
bool reference_checked(std::int64_t frame) { return kReferenceEvery == 1 || frame % kReferenceEvery == 0; }

/// About what one overlay draw by a resource's hash packs to, with its stroke (a transform, a
/// paint, the hash and their tables): the builder's first size per draw (realize).
constexpr std::size_t kPackedDrawBytes = 160;

/// A frame realized and serialized, but for one with a curve it cannot draw, and the curves it read
/// unresolved.
struct Realized {
  std::vector<std::uint8_t> bytes;
  std::vector<IncompleteDraw> unresolved;
  std::pair<std::uint64_t, std::uint64_t> rebase;  // Realizer::rebase_counts
  std::uint64_t switched = 0;                       // Realizer::switched_count
  std::string no_frame;                             // Realizer::frame_size_fault
  std::vector<std::pair<std::uint32_t, std::string>> faults;  // FrameLayers::faults: no bytes then
  bool blends = false;  // a flat drawing blends with a world that is behind it as light
  bool operator==(const Realized& o) const { return bytes == o.bytes && unresolved == o.unresolved && faults == o.faults && blends == o.blends; }
};

/// Impl::take_steps' FrameSteps, given back (Impl::give_steps) on any path out.
class StepsLease {
 public:
  explicit StepsLease(const SceneEvaluator::Impl& e) : e_(e), steps_(e.take_steps()) {}
  StepsLease(const StepsLease&) = delete;
  StepsLease& operator=(const StepsLease&) = delete;
  ~StepsLease() { e_.give_steps(std::move(steps_)); }
  FrameSteps& operator*() const { return *steps_; }

 private:
  const SceneEvaluator::Impl& e_;
  std::unique_ptr<FrameSteps> steps_;
};

/// Impl::take_builder's builder, given back cleared (Impl::give_builder) once its frame is packed
/// and copied out (done). One a throw leaves mid-pack is dropped, not given back: a growth that
/// fails to allocate leaves the builder's size ahead of its buffer, which Clear would keep.
class BuilderLease {
 public:
  BuilderLease(const SceneEvaluator::Impl& e, std::size_t size) : e_(e), fbb_(e.take_builder(size)) {}
  BuilderLease(const BuilderLease&) = delete;
  BuilderLease& operator=(const BuilderLease&) = delete;
  ~BuilderLease() {
    if (done_) e_.give_builder(std::move(fbb_));
  }
  flatbuffers::FlatBufferBuilder& operator*() const { return *fbb_; }
  void done() { done_ = true; }

 private:
  const SceneEvaluator::Impl& e_;
  std::unique_ptr<flatbuffers::FlatBufferBuilder> fbb_;
  bool done_ = false;
};

Realized realize(const SceneEvaluator::Impl& e, FrameLayers& layers, bool reference) {
  // Declared before the Realizer, which reads it, so that it outlives it. The reference path
  // takes none: its steps are evaluated whole, as they always were, into the Realizer's own.
  std::optional<StepsLease> lease;
  FrameSteps none;
  if (!reference) lease.emplace(e);
  const Realizer realizer(e, layers, reference, lease ? **lease : none);
  if (std::string why = realizer.frame_size_fault(); !why.empty()) {
    Realized refused;
    refused.no_frame = std::move(why);
    return refused;
  }
  FrameObjects frame;  // its borrowed slots are null once it goes: only the packed bytes leave
  realizer.run(frame);
  const S::FrameSnapshotT* const snapshot = &frame.tree();
  Realized out;
  out.unresolved = realizer.unresolved();
  out.rebase = realizer.rebase_counts();
  out.switched = realizer.switched_count();
  if (!layers.faults().empty()) {
    out.faults = layers.faults();
    return out;
  }
  if (snapshot->world && std::any_of(snapshot->overlay->steps.begin(), snapshot->overlay->steps.end(), [](const auto& step) {
        return ir::blends_with_light(
            step->draws.size(), [&](std::size_t i) { return step->draws[i]->blend.value_or(S::BlendMode::Normal); },
            [&](const auto& take) {
              for (const S::DrawGroup& g : step->groups)
                take(g.first(), g.last(), ir::isolates(g.isolate(), g.opacity(), g.blend(), g.mask()), g.blend());
            });
      }))
    out.blends = true;
  if (std::any_of(out.unresolved.begin(), out.unresolved.end(), [](const IncompleteDraw& x) { return !x.drawn; })) return out;
  // A new builder is sized for the overlay's draws, which are most of a large frame, so that it
  // seldom grows (each growth copies what it holds); a kept one has its largest frame's size
  // (Impl::builder_scratch). Neither size, nor what the builder held, changes a byte it writes.
  std::size_t size = 4096;
  for (const auto& step : snapshot->overlay->steps) size += kPackedDrawBytes * step->draws.size();
  BuilderLease builder(e, size);
  flatbuffers::FlatBufferBuilder& fbb = *builder;
  fbb.Finish(S::FrameSnapshot::Pack(fbb, snapshot));
  out.bytes.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  builder.done();
  return out;
}

/// A step's bytes but for its entities, by which two are told apart.
std::vector<std::uint8_t> encoded(const S::OverlayStepT& step) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::OverlayStep::Pack(fbb, &step));
  return ir::canonical_encoding(ir::object_of<S::OverlayStep>(), *flatbuffers::GetRoot<flatbuffers::Table>(fbb.GetBufferPointer()));
}

/// The snapshot `bytes` under the finish of the frame that starts at `starts` (package.fbs FrameFinish): what is fixed to the frame
/// is taken out of the overlay and laid over it. The frame program does the same to a description (writer.cpp).
std::vector<std::uint8_t> finished(const SceneEvaluator::Impl& e, const FrameLayers& layers, std::int64_t starts, std::vector<std::uint8_t> bytes, std::string& fault) {
  std::optional<FinishNumbers> n;
  if (e.finish >= 0) {
    const EvaluatedScene at = e.evaluate(layers.opens());
    n = finish_at([&](S::PropertyId id, std::size_t x) { return at.nodes[std::size_t(e.finish)][id][x]; }, starts, &fault);
  }
  const bool rests = !n && fault.empty() && e.captions_over() && (!e.fixed_entity.empty() || (layers.any() && !e.fixes_entity.empty()));
  if (!n && !rests && !e.above_white) return bytes;
  const std::unique_ptr<S::FrameSnapshotT> s(flatbuffers::GetRoot<S::FrameSnapshot>(bytes.data())->UnPack());
  if (rests) {  // where it changes nothing it is there for what lies over it, if something does
    const S::OverlayStepT none, &step = s->overlay->steps.empty() ? none : *s->overlay->steps[s->overlay->steps.size() / 2];
    if (over_finish(step.draws.size(), [&](std::size_t i) { return layers.fixed(step.draws[i]->entity); }, [&](const auto& group) {
          for (const S::DrawGroup& g : step.groups) group(g.first(), g.last());
        }) < step.draws.size()) n.emplace();
    else if (!e.above_white) return bytes;
  }
  s->finish = std::make_unique<S::FinishSectionT>();
  S::FinishSectionT& f = *s->finish;
  FinishNumbers v = n.value_or(FinishNumbers{});
  if (s->tier1->draws.empty() && s->tier1->cards.empty() && e.draws_3d()) v.beside_3d();
  f.above_white = e.above_white, f.overlay_above = e.shines;
  f.bloom = v.bloom, f.bloom_from = v.bloom_from, f.halation = v.halation, f.glare = v.glare, f.vignette = v.vignette;
  f.contrast = v.contrast, f.contrast_around = v.contrast_around, f.saturation = v.saturation, f.contrast_color = v.contrast_color;
  f.tint_darks = std::make_unique<S::Vec3f>(v.tint_darks[0], v.tint_darks[1], v.tint_darks[2]);
  f.tint_lights = std::make_unique<S::Vec3f>(v.tint_lights[0], v.tint_lights[1], v.tint_lights[2]);
  f.grain = v.grain, f.exposure = v.exposure, f.time = v.time;
  if (n) {
    auto& steps = s->overlay->steps;
    const std::size_t middle = steps.size() / 2;
    bool taken = false;
    for (std::size_t k = 0; k < steps.size(); ++k) {
      S::OverlayStepT& step = *steps[k];
      const std::size_t count = step.draws.size();
      const std::size_t from = over_finish(count, [&](std::size_t i) { return layers.fixed(step.draws[i]->entity); }, [&](const auto& group) {
        for (const S::DrawGroup& g : step.groups) group(g.first(), g.last());
      });
      if (from == count) continue;
      taken = true;
      auto over = std::make_unique<S::OverlayStepT>();
      over->draws.assign(std::make_move_iterator(step.draws.begin() + std::ptrdiff_t(from)), std::make_move_iterator(step.draws.end()));
      step.draws.resize(from);
      for (auto& d : over->draws)
        if (d->brightness && *d->brightness > 1) d->brightness = flatbuffers::nullopt;  // over the finish nothing is above white
      const auto by = std::uint32_t(from);
      for (const S::DrawGroup& g : step.groups)
        if (g.first() >= from)
          over->groups.emplace_back(g.first() - by, g.last() - by, g.mask() == S::MaskKind::None ? g.mask_first() : g.mask_first() - by, g.mask(),
                                    g.clipped(), g.isolate(), g.blend(), g.opacity());
      std::erase_if(step.groups, [&](const S::DrawGroup& g) { return g.first() >= from; });
      if (k == middle) f.fixed = std::move(over);
    }
    const auto blends = [](const auto& step) {
      return ir::blends_with_ground(
          step->draws.size(), [&](std::size_t i) { return step->draws[i]->blend.value_or(S::BlendMode::Normal); },
          [&](const auto& take) {
            for (const S::DrawGroup& g : step->groups)
              take(g.first(), g.last(), ir::isolates(g.isolate(), g.opacity(), g.blend(), g.mask()), g.blend());
          });
    };
    if (taken && std::ranges::none_of(steps, blends))
      for (auto& step : steps) step->base.reset();
    if (taken && steps.size() > 1) {
      const std::vector<std::uint8_t> first = encoded(*steps[0]);
      if (std::all_of(steps.begin() + 1, steps.end(), [&](const auto& step) { return encoded(*step) == first; })) steps.resize(1);
    }
  }
  flatbuffers::FlatBufferBuilder fbb(bytes.size());
  fbb.ForceDefaults(true);
  fbb.Finish(S::FrameSnapshot::Pack(fbb, s.get()));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

}  // namespace

/// A path's points narrowed to float32 for the snapshot's InlinePath (declared in
/// scene_impl.h): Realizer::geometry's narrowing, a free function so a test can drive it.
S::InlinePathT narrowed_path(const EvaluatedPath& p) {
  S::InlinePathT g;
  narrowed_path(p, g);
  return g;
}

void narrowed_path(const EvaluatedPath& p, S::InlinePathT& g) {
  // Verbs kept (a curve stays a curve). Narrowed: a segment with a point float32
  // cannot hold, as with a non-finite one, is left out and ends the run; the next
  // segment starts a new one where the pen is: at the left-out segment's end when
  // that point holds (a curve lost to a handle), else at its own end.
  //
  // A Close returns the pen to where the authored subpath started (`sub`). When the
  // emitted run starts there, it is a Close. When a segment of the subpath was left
  // out, the run starts elsewhere, and its closing edge is drawn as a line to `sub`
  // (from the pen, when the left-out segment was the last before the Close), with no
  // Close: closing the run would draw an edge the path does not have. The subpath's
  // first run (from `sub` to the first left-out segment) then follows that line, so
  // the closed subpath stays one run with its one break where the segment was: a fill
  // closes each run, and two would fill a region the path does not bound.
  // The widths go with their points.
  g.verbs.clear();
  g.points.clear();
  g.widths.clear();
  const bool wide = p.widths.size() * 2 == p.points.size() && !p.widths.empty();
  // At most a verb and its points more than the source holds for each break it makes; as many as it holds
  // is what nearly every path writes, so the vectors are made once.
  g.verbs.reserve(p.verbs.size());
  g.points.reserve(p.points.size() / 2);
  bool open = false;
  bool run_is_sub = false;  // the open run starts at `sub`
  bool dropped = false;     // a segment of the current subpath was left out
  std::size_t at = 0;       // the next point
  std::optional<S::Vec2f> sub, resume;
  float sub_width = 1, resume_width = 1;
  // Where the subpath's first run starts and ends in `g` (verb, point), when it starts at `sub`.
  std::optional<std::pair<std::size_t, std::size_t>> prefix, prefix_end;
  auto move = [&](const S::Vec2f& q, float width) {
    if (wide) g.widths.push_back(width);
    g.verbs.push_back(std::uint8_t(S::PathVerb::MoveTo));
    g.points.push_back(q);
  };
  auto first_run = [&] {  // a run that starts at `sub` with nothing of the subpath left out
    prefix.emplace(g.verbs.size() - 1, g.points.size() - 1);
    prefix_end.reset();
  };
  for (std::size_t k = 0; k < p.verbs.size(); ++k) {
    const auto verb = S::PathVerb(p.verbs[k]);
    const std::size_t count = verb == S::PathVerb::Close     ? 0
                              : verb == S::PathVerb::QuadTo  ? 2
                              : verb == S::PathVerb::CubicTo ? 3
                                                             : 1;
    if (2 * (at + count) > p.points.size()) break;  // a malformed tail draws nothing
    if (verb == S::PathVerb::Close) {
      if (open && run_is_sub) {
        g.verbs.push_back(std::uint8_t(verb));
      } else if (dropped && sub) {
        if (!open && resume) move(*resume, resume_width);
        if (open || resume) {
          g.verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
          g.points.push_back(*sub);
          if (wide) g.widths.push_back(sub_width);
          if (prefix && prefix_end) {  // the first run's segments follow, its MoveTo dropped
            const auto [bv, bp] = *prefix;
            const auto [ev, ep] = *prefix_end;
            const std::vector<std::uint8_t> verbs(g.verbs.begin() + std::ptrdiff_t(bv + 1),
                                                  g.verbs.begin() + std::ptrdiff_t(ev));
            const std::vector<S::Vec2f> points(g.points.begin() + std::ptrdiff_t(bp + 1),
                                               g.points.begin() + std::ptrdiff_t(ep));
            g.verbs.erase(g.verbs.begin() + std::ptrdiff_t(bv), g.verbs.begin() + std::ptrdiff_t(ev));
            g.points.erase(g.points.begin() + std::ptrdiff_t(bp), g.points.begin() + std::ptrdiff_t(ep));
            g.verbs.insert(g.verbs.end(), verbs.begin(), verbs.end());
            g.points.insert(g.points.end(), points.begin(), points.end());
            if (wide) {  // the same points of the widths, from behind what was there to its end
              const auto from = g.widths.begin() + std::ptrdiff_t(bp);
              g.widths.erase(from);
              std::rotate(g.widths.begin() + std::ptrdiff_t(bp), g.widths.begin() + std::ptrdiff_t(ep - 1), g.widths.end());
            }
          }
        }
      }
      // Where the subpath started is not known (its first point was not finite, or a
      // path with no MoveTo was first placed by a segment that was not), the Close is
      // a segment back to that point: left out, as are the next subpath's segments
      // from it: a finite segment only places the pen, and the start stays unknown
      // until a finite MoveTo.
      open = false;
      dropped = !sub;
      prefix.reset();
      resume = sub;
      resume_width = sub_width;
      continue;
    }
    bool finite = true;
    std::array<S::Vec2f, 3> pts;
    for (std::size_t j = 0; j < count; ++j) {
      pts[j] = narrowed_point(p.points[2 * (at + j)], p.points[2 * (at + j) + 1]);
      finite = finite && std::isfinite(pts[j].x()) && std::isfinite(pts[j].y());
    }
    std::array<float, 3> widths{1, 1, 1};
    if (wide)
      for (std::size_t j = 0; j < count; ++j) widths[j] = f32(p.widths[at + j]);
    at += count;
    if (!finite) {
      if (prefix && !prefix_end && !dropped) prefix_end.emplace(g.verbs.size(), g.points.size());
      open = false;
      dropped = true;
      const S::Vec2f& end = pts[count - 1];
      if (verb != S::PathVerb::MoveTo && std::isfinite(end.x()) && std::isfinite(end.y()))
        resume = end, resume_width = widths[count - 1];
      else
        resume.reset();
      if (verb == S::PathVerb::MoveTo) {  // where this subpath starts is not known
        sub.reset();
        prefix.reset();
      }
      continue;
    }
    if (verb == S::PathVerb::MoveTo) {
      move(pts[0], widths[0]);
      sub = pts[0];
      sub_width = widths[0];
      run_is_sub = true;
      dropped = false;
      first_run();
    } else if (!open && !resume) {  // no pen: the segment only places it
      move(pts[count - 1], widths[count - 1]);
      run_is_sub = !dropped;
      if (!dropped) {
        sub = pts[count - 1];
        sub_width = widths[count - 1];
        first_run();
      }
    } else {
      if (!open) {  // after a Close, or a left-out segment: the pen is at `resume`
        move(*resume, resume_width);
        run_is_sub = !dropped;
        if (!dropped) first_run();
      }
      g.verbs.push_back(std::uint8_t(verb));
      g.points.insert(g.points.end(), pts.begin(), pts.begin() + std::ptrdiff_t(count));
      if (wide) g.widths.insert(g.widths.end(), widths.begin(), widths.begin() + std::ptrdiff_t(count));
    }
    open = true;
    resume.reset();
  }
}

curve::Affine draw_scene_map(const Mat4& transform, const Mat4* relative) {
  return narrowed_transform(relative ? *relative : transform);
}

std::shared_ptr<const EvaluatedPath> drawn_path(const SceneEvaluator::Impl& e, const EvaluatedNode& n,
                                                std::uint32_t i, const curve::Affine& to_scene, Bounds* bounds,
                                                std::vector<CutSeam>* seams) {
  // A clipped curve is Screen content (clips_curve), so only the overlay's draws reach the
  // cut: an in-world card's content is PlanarInWorld, never clipped.
  if (!e.nodes[i].clipped(n) || n.geometry.kind != NodeGeometry::Kind::Path || !n.geometry.path) {
    if (bounds) *bounds = n.local_bounds;
    if (seams) seams->clear();
    return n.geometry.path;
  }
  g_clip_entries.fetch_add(1, std::memory_order_relaxed);
  return clip_curve(n.geometry.path, n.local_bounds, n.world, to_scene, drawn_half_extents(e, n, e.nodes[i].drawn(n)),
                    nullptr, bounds, seams);
}

std::array<double, 2> drawn_half_extents(const SceneEvaluator::Impl& e, const StrokeValues& s, const SourcePrep& drawn) {
  return curve_clip_half_extents(e.frame_size, stroke_reach(s, drawn));
}

double stroke_reach(const StrokeValues& s, const SourcePrep& drawn) {
  // The reach of the stroke as `draws` writes it: its width as float32 (in frame units after
  // the transform, snapshot.fbs Stroke, so in the box's units whatever the node's matrix)
  // and a Miter join's limit capped at float32's largest, both promoted to double. A Miter
  // join reaches miter_limit half widths at most (never less than 1), a square cap sqrt(2)
  // (the corner of its square), a round or bevel join and a butt or round cap one. A width
  // float32 writes as infinite is taken at float32's largest, so the reach stays under
  // about 2^255.
  constexpr double kFloatMax = std::numeric_limits<float>::max();
  const double written = std::abs(double(f32(stroke_width(s))));
  const double width = written > kFloatMax ? kFloatMax : written;  // NaN stays: it reaches nothing
  double factor = drawn.join == S::LineJoin::Miter ? std::max(1.0, double(drawn.written_miter())) : 1.0;
  if (drawn.cap == S::LineCap::Square) factor = std::max(factor, std::sqrt(2.0));
  return width / 2 * factor * drawn.widest;
}

bool opacity_shows(double opacity) { return f32(clamp01(opacity)) > 0; }
bool fill_shows(double fill_opacity) { return f32(clamp01(fill_opacity)) > 0; }
bool stroke_shows(double stroke_width, double stroke_opacity) {
  return f32(stroke_width) > 0 && f32(clamp01(stroke_opacity)) > 0;
}
double stroke_width(const StrokeValues& s) { return s.width * s.scale; }

void set_static_path(bool on) { g_static_path.store(on, std::memory_order_relaxed); }
void set_clip_reuse(bool on) { g_clip_reuse.store(on, std::memory_order_relaxed); }
std::uint64_t clip_entries() { return g_clip_entries.load(std::memory_order_relaxed); }

std::array<double, 2> rebase_anchor(const Mat4& world, const Bounds& b) { return clamped_anchor(world, b); }

RebaseDecision decide_rebase(const RebaseInput& in) {
  RebaseDecision d;
  using Form = RebaseDecision::Form;
  using Part = RebaseDecision::Part;
  if (in.form == RebaseForm::Plain || (!in.path && !in.data) || (in.path && !in.path->drawable())) return d;
  const std::array<double, 6>& a = in.world;
  if (in.form == RebaseForm::Switch && !(overlay_magnitude(a, in.bounds) > kRebaseM0)) return d;  // NaN: plain
  // A world with an entry that is not finite (an overflowing product of scales) is the plain
  // form's to refuse, as it refused before: in either form, the forced one included.
  for (double v : a)
    if (!std::isfinite(v)) return d;
  d.form = Form::PlainPastSwitch;  // past the switch: counted by the caller, whatever is then written
  Mat4 w{};  // the 2D affine as the cut and the anchor read it (curve_clip.cpp Affine, anchor)
  w[0] = a[0], w[1] = a[1], w[4] = a[2], w[5] = a[3], w[12] = a[4], w[13] = a[5], w[10] = w[15] = 1;
  const std::array<double, 2> h = frame_half(in.frame_size);
  const double r = in.stroke ? in.reach : 0;
  // A soft edge's fill reaches past its outline, and the cut's own sides are edges too, which are to stay off the frame.
  const double e = in.soft / 2 * std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2] + a[3] * a[3]);
  if (in.fill && !(2 * std::max(h[0], h[1]) + e <= 0x1p100)) return d;
  const std::array<double, 2> fill_box{2 * h[0] + e, 2 * h[1] + e}, stroke_box{2 * h[0] + r, 2 * h[1] + r};
  if (in.stroke && !(stroke_box[0] <= 0x1p100 && stroke_box[1] <= 0x1p100)) return d;  // a reach past float32's
  // The cull, on the bounds alone: a draw whose bounds miss its box cannot reach a pixel. A stroke's
  // bounds count its seams' closing pieces (as the clip kept them): one the plain form left out can
  // be what a re-based draw closes and draws.
  Bounds stroke_bounds = in.bounds;
  for (const CutSeam& s : in.seams)
    if (s.has_closing && !s.joined)
      for (const auto& p : {s.closing0, s.closing1}) {
        stroke_bounds.min = {std::min(stroke_bounds.min[0], p[0]), std::min(stroke_bounds.min[1], p[1]), 0};
        stroke_bounds.max = {std::max(stroke_bounds.max[0], p[0]), std::max(stroke_bounds.max[1], p[1]), 0};
      }
  const bool fill_in = in.fill && !misses(a, in.bounds, fill_box);
  const bool stroke_in = in.stroke && !misses(a, stroke_bounds, stroke_box);
  EvaluatedPath owned;
  const EvaluatedPath* src = in.path;
  if ((fill_in || stroke_in) && !src) {  // a resource's PathData, its doubles as the package holds them
    owned = evaluated_path(*in.data);
    src = &owned;
  }
  // The fill's cut first, before anything of the draw is decided: where it refuses a subpath (a
  // crossing it does not place, curve_clip.h), the whole draw keeps the plain form.
  EvaluatedPath fill_cut;
  if (fill_in) {
    std::size_t refused = 0;
    fill_cut = view_cut(*src, w, fill_box, ViewCut::Fill, nullptr, &refused);
    if (refused) return d;
  }
  d.form = Form::Rebased;
  d.fill.part = in.fill ? Part::Culled : Part::Absent;
  d.stroke.part = in.stroke ? Part::Culled : Part::Absent;
  // Each cut about its anchor, narrowed; a cut that holds nothing, or narrows to nothing (a point
  // float32 cannot hold, as with a world of tiny scale), is Empty.
  auto write = [&](RebaseDecision::Draw& draw, const EvaluatedPath& cut, const std::array<double, 2>& q0) {
    S::InlinePathT g = narrowed_path(rebase(cut, q0));
    if (g.verbs.empty()) return;
    draw = {Part::Written, std::move(g), q0};
  };
  auto finish = [&](RebaseDecision::Draw& draw, const EvaluatedPath& cut) {
    draw.part = Part::Empty;
    const Bounds cb = bounds_of(cut);
    if (cb.empty()) return;
    write(draw, cut, clamped_anchor(w, cb));
  };
  if (fill_in) finish(d.fill, fill_cut);
  // One whose width changes is written whole: the cut knows no widths.
  if (stroke_in && in.seams.empty())
    finish(d.stroke, src->widths.empty() ? view_cut(*src, w, stroke_box, ViewCut::Stroke) : *src);
  if (stroke_in && !in.seams.empty()) {
    // A clipped plot's seams, decided again on the values the re-based stroker tests. The anchor
    // counts every seam's closing piece the plain form left out, as the stroke's cut keeps it,
    // whatever the seam's decision: so it never depends on one (rebase_anchor).
    d.stroke.part = Part::Empty;
    EvaluatedPath cut = view_cut(*src, w, stroke_box, ViewCut::Stroke);
    Bounds cb = bounds_of(cut);
    for (const CutSeam& s : in.seams) {
      if (!s.has_closing || s.joined) continue;
      EvaluatedPath piece;
      piece.verbs = {std::uint8_t(S::PathVerb::MoveTo), std::uint8_t(S::PathVerb::LineTo)};
      piece.points = {s.closing0[0], s.closing0[1], s.closing1[0], s.closing1[1]};
      const Bounds pb = bounds_of(view_cut(piece, w, stroke_box, ViewCut::Stroke));
      if (pb.empty()) continue;
      cb.min = {std::min(cb.min[0], pb.min[0]), std::min(cb.min[1], pb.min[1]), 0};
      cb.max = {std::max(cb.max[0], pb.max[0]), std::max(cb.max[1], pb.max[1]), 0};
    }
    if (cb.empty()) return d;
    const std::array<double, 2> q0 = clamped_anchor(w, cb);
    const std::array<double, 6> r = rebased(in.to_scene, q0);
    const curve::Affine scene_map{f32(r[0]), f32(r[1]), f32(r[2]), f32(r[3]), f32(r[4]), f32(r[5])};
    // A seam is closed where the re-based stroker closes its ends and its closed form gives the draw
    // no chord that can reach the frame: the guard on what the view cut leaves of its closed run,
    // beyond the frame's half plus the reach plus a quarter frame, half a frame's half inside the
    // stroke's box (curve_clip.h, the closure).
    const std::array<double, 2> beyond{stroke_box[0] - h[0] / 2, stroke_box[1] - h[1] / 2};
    std::vector<bool> close(in.seams.size());
    bool differs = false;
    for (std::size_t k = 0; k < in.seams.size(); ++k) {
      close[k] = rebased_seam_closes(in.seams[k], scene_map, q0) &&
                 !rebased_seam_shows_chord(*src, in.seams[k], w, stroke_box, beyond, scene_map, q0);
      differs = differs || close[k] != in.seams[k].joined;
    }
    if (differs) cut = view_cut(recut_seams(*src, in.seams, close), w, stroke_box, ViewCut::Stroke);
    if (!bounds_of(cut).empty()) write(d.stroke, cut, q0);
  }
  return d;
}

std::array<double, 6> rebased_affine(const std::array<double, 6>& a, const std::array<double, 2>& q0) {
  return rebased(a, q0);
}

std::optional<std::vector<std::uint8_t>> SceneEvaluator::snapshot(std::int64_t frame, const Shutter& shutter,
                                                                  ir::Diagnostics& diagnostics, LooseCurves* loose) const {
  if (const std::string fault = shutter.fault(); !fault.empty()) {
    diagnostics.add(ir::code("SNAPSHOT_INVALID"), fault);
    return std::nullopt;
  }
  if (!impl_->grid.frame_in_range(frame)) {
    diagnostics.add(ir::code("SNAPSHOT_INVALID"),
                    "frame " + std::to_string(frame) + " is outside the Flicks range: its span does not fit in int64");
    return std::nullopt;
  }
  if (impl_->pictures) {
    diagnostics.add(ir::code("PAINT_UNSUPPORTED"),
                    "a FrameSnapshot holds no SoftPicture, ImagePaint, FieldPaint, FormPaint, Edge, grain or paint at rest; the frame program (cpp/scene) describes this package's frames");
    return std::nullopt;
  }
  if (impl_->vertex_paint >= 0) {
    diagnostics.add(ir::code("SURFACE_COLOR_INVALID"),
                    "a FrameSnapshot holds no colours at vertices; the frame program (cpp/scene) describes this package's frames");
    return std::nullopt;
  }
  if (impl_->densities) {
    diagnostics.add(ir::code("DENSITY_INVALID"),
                    "a FrameSnapshot holds no Density; the frame program (cpp/scene) describes this package's frames");
    return std::nullopt;
  }
  if (impl_->space_lines) {
    diagnostics.add(ir::code("LINES_INVALID"),
                    "a FrameSnapshot holds no Lines; the frame program (cpp/scene) describes this package's frames");
    return std::nullopt;
  }
  if (impl_->scales) {
    diagnostics.add(ir::code("SCALE_INVALID"),
                    "a FrameSnapshot holds no colours by a ColorScale; the frame program (cpp/scene) describes this package's frames");
    return std::nullopt;
  }
  if (impl_->planes) {
    diagnostics.add(ir::code("LAYER_UNSUPPORTED"),
                    "a FrameSnapshot holds no layer on a plane (WorldLayer.plane); the frame program (cpp/scene) describes this package's frames");
    return std::nullopt;
  }
  if (impl_->copies) {
    diagnostics.add(ir::code("COPIES_INVALID"),
                    "a FrameSnapshot holds no copies; the frame program (cpp/scene) describes this package's frames");
    return std::nullopt;
  }
  if (impl_->bends) {
    diagnostics.add(ir::code("PACKAGE_INVALID"),
                    "a FrameSnapshot holds no surface that is bent; the frame program (cpp/scene) describes this package's frames");
    return std::nullopt;
  }
  if (impl_->effects || impl_->materials) {
    diagnostics.add(ir::code("SHADER_INVALID"),
                    "a FrameSnapshot holds no shader; the frame program (cpp/scene) describes this package's frames");
    return std::nullopt;
  }
  if (impl_->clears) {
    diagnostics.add(ir::code("SURFACE_CLEAR_INVALID"),
                    "a FrameSnapshot holds no clear solid; the frame program (cpp/scene) describes this package's frames");
    return std::nullopt;
  }
  // A spring without its bake that the frame reaches (EvaluatorOptions::defer_missing_bakes).
  if (!impl_->unbaked.empty() && !impl_->missing_bakes(impl_->snapshot_nodes, diagnostics)) return std::nullopt;
  if (!impl_->times_known(frame_instants(*impl_, frame, shutter), frame, diagnostics)) return std::nullopt;
  FrameLayers layers(*impl_, frame, shutter);
  const bool fast = g_static_path.load(std::memory_order_relaxed);
  Realized r = realize(*impl_, layers, !fast);
  // K5.d's counts, for tests (Impl::rebase): this frame's, once; the self-check's run below is not counted.
  if (r.rebase.first) impl_->rebase.rebased.fetch_add(r.rebase.first, std::memory_order_relaxed);
  if (r.rebase.second) impl_->rebase.culled.fetch_add(r.rebase.second, std::memory_order_relaxed);
  if (r.switched) impl_->rebase.switched.fetch_add(r.switched, std::memory_order_relaxed);
  // The reference path gives the same bytes and the same curves unresolved: checked
  // where a defect would be found (ir/self_check.h).
  if (fast && ir::self_check() && reference_checked(frame)) {
    FrameLayers whole(*impl_, frame, shutter, true);
    const Realized want = realize(*impl_, whole, true);
    if (!(r == want)) {
      std::fprintf(stderr, "palladion: frame %lld at %u shutter steps differs from the reference path's\n",
                   static_cast<long long>(frame), shutter.steps);
      std::abort();
    }
  }
  if (!r.no_frame.empty()) {
    frame_size_refused(*impl_, frame, r.no_frame, diagnostics);
    return std::nullopt;
  }
  if (!impl_->memos_hold(diagnostics)) return std::nullopt;
  layer_faults(frame, r.faults, r.blends, diagnostics);
  if (!r.faults.empty() || r.blends) return std::nullopt;
  // A draw of a curve that was not resolved, or has no point, says so, and one that cannot be drawn
  // (EvaluatedPath::Refusal) refuses the frame (geometry nothing draws does neither).
  if (!settle_incomplete(r.unresolved, frame, *impl_->pkg->composition(), impl_->grid, diagnostics, loose)) return std::nullopt;
  std::vector<std::uint8_t> bytes = std::move(r.bytes);
  if (impl_->finish >= 0 || impl_->above_white) {
    std::string fault;
    bytes = finished(*impl_, layers, impl_->grid.frame_start(frame), std::move(bytes), fault);
    if (!fault.empty()) finish_fault(frame, fault, diagnostics);
    if (!fault.empty()) return std::nullopt;
  }
  // Every snapshot leaves in its one encoding. A non-finite transform (an overflowing
  // scale, a camera of zero scale) or a package value no snapshot holds is the scene's;
  // any other failure is the evaluator's defect. The self-check (ir/self_check.h) adds
  // the costly checks a correct producer cannot fail (snapshot.h).
  ir::Diagnostics invalid = ir::validate_snapshot(bytes, shutter.steps, ir::producer_snapshot_checks());
  if (invalid.has_errors()) {
    for (const ir::Diagnostic& d : invalid.items())
      diagnostics.add(*d.code, "frame " + std::to_string(frame) + ": " + d.message);
    return std::nullopt;
  }
  return bytes;
}

}  // namespace palladion::eval
