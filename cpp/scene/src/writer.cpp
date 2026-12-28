// The record writer: Realizer of cpp/eval/src/frame_snapshot.cpp restated for records (writer.h).
// Each function below names the one it restates; the rules are that file's header's, and a change
// there is carried here with a fixture that fails without it (the plan's D2; the tripwire names
// this file).
//
// K5.d (the float64 inline form) enters at one place: in `draws`, after the unresolved check and
// before the plain form's geometry, where Realizer::draws takes `rebased_draws`. The switch is
// trunk's own `eval::decide_rebase`, called with the arguments computed there (the fill's and
// stroke's alphas when they show, the width, the opacity, the overlay scene). Its cut is a
// generator of the narrowing memo's kind, keyed by the source's identity, the world's bits, the
// box's bits and whether it is the fill's or the stroke's cut, its value holding the cut's
// `refused` count with its output (D11); and its inputs join `Kept`'s list (writer.h).
#include "writer.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numbers>
#include <utility>

#include "palladion/eval/curve_clip.h"
#include "palladion/eval/inside.h"
#include "palladion/eval/lattice_lines.h"
#include "palladion/eval/trail.h"
#include "cloud_rows.h"
#include "palladion/eval/wide_selection.h"
#include "palladion/scene/compose.h"
#include "palladion/scene/encoder.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/rest.h"
#include "palladion/scene/stop_colours.h"
#include "compare.h"
#include "layers.h"
#include "lens.h"
#include "still.h"

namespace palladion::scene::detail {

namespace {

using P = S::PropertyId;
using eval::NodeGeometry;

float f32(double v) { return static_cast<float>(v); }
double clamp01(double v) { return v > 0 ? (v < 1 ? v : 1) : 0; }
/// A colour as it is painted: a clip whose rate overshoots leaves 0 to 1, and is held there (a NaN stays one, and is refused).
Vec4 held(const std::array<double, 4>& c, double alpha) {
  const auto in = [](double v) { return f32(v >= 0 ? std::min(v, 1.0) : v < 0 ? 0.0 : v); };
  return {in(c[0]), in(c[1]), in(c[2]), f32(alpha)};
}

/// What a scale gives where a value has no colour, in a scene with such a scale (Impl::colourless): nothing is painted in it.
bool no_colour(const std::array<double, 4>& c) { return std::isnan(c[0]) || std::isnan(c[1]) || std::isnan(c[2]); }

constexpr eval::Mat4 kIdentity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

Mat4 mat4f(const eval::Mat4& m) {
  Mat4 f;
  for (int i = 0; i < 16; ++i) f[std::size_t(i)] = f32(m[std::size_t(i)]);
  return f;
}
Affine2 affine2f(const std::array<double, 6>& a) {
  Affine2 v;
  for (std::size_t k = 0; k < 6; ++k) v[k] = f32(a[k]);
  return v;
}
template <class T>
bool same_bits(const T& a, const T& b) {
  return std::memcmp(&a, &b, sizeof(T)) == 0;
}
bool same_bits_span(const std::vector<double>& a, const std::vector<double>& b) {
  return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0);
}
/// frame_snapshot.cpp collapse: a per-step vector whose entries are all bit-identical to its first.
void collapse(std::vector<Mat4>& v) {
  if (std::all_of(v.begin(), v.end(), [&](const Mat4& m) { return same_bits(m, v[0]); })) v.resize(1);
}

/// A drawn colour's channel in linear light, held to 0 .. 1 as a stroke's is.
float decoded(double v) {
  v = v >= 0 ? std::min(v, 1.0) : v < 0 ? 0.0 : v;
  return f32(v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4));
}

/// The surface's u, v on an image that `place` puts there, its first row at 0. One with no width or height is its middle.
Affine2 to_image(const Affine2d& p) {
  const double det = p[0] * p[3] - p[1] * p[2];
  if (det == 0 || !std::isfinite(1 / det)) return {0, 0, 0, 0, 0.5f, 0.5f};
  const double a = p[3] / det, b = -p[1] / det, c = -p[2] / det, d = p[0] / det;
  return {f32(a), f32(-b), f32(c), f32(-d), f32(-(a * p[4] + c * p[5])), f32(1 + b * p[4] + d * p[5])};
}

// -- the anchor step (frame_snapshot.cpp anchor, rebase, rebased) -------------------------------

std::array<double, 2> anchor(const eval::Mat4& w) {
  const double det = w[0] * w[5] - w[1] * w[4];
  if (det == 0 || !std::isfinite(det)) return {0, 0};
  const std::array<double, 2> q{(-w[5] * w[12] + w[4] * w[13]) / det, (w[1] * w[12] - w[0] * w[13]) / det};
  return std::isfinite(q[0]) && std::isfinite(q[1]) ? q : std::array<double, 2>{0, 0};
}
eval::EvaluatedPath rebase(const eval::EvaluatedPath& path, std::array<double, 2> q0) {
  eval::EvaluatedPath out = path;
  for (std::size_t k = 0; k + 1 < out.points.size(); k += 2) {
    out.points[k] -= q0[0];
    out.points[k + 1] -= q0[1];
  }
  return out;
}
std::array<double, 6> rebased(std::array<double, 6> m, std::array<double, 2> q0) {
  m[4] = m[0] * q0[0] + m[2] * q0[1] + m[4];
  m[5] = m[1] * q0[0] + m[3] * q0[1] + m[5];
  return m;
}

/// An InlinePath, narrowed, as a generated Path32 on the heap.
std::optional<GeometryRef> generated(const S::InlinePathT& g) {
  if (g.verbs.empty()) return std::nullopt;
  std::vector<Vec2> points;
  points.reserve(g.points.size());
  for (const S::Vec2f& p : g.points) points.push_back({p.x(), p.y()});
  return GeometryRef::generated(make_path32(g.verbs, points, g.widths));
}
/// A narrowed InlinePath (frame_snapshot.cpp narrowed_path) as a generated Path32.
std::optional<GeometryRef> generated(const eval::EvaluatedPath& path) { return generated(eval::narrowed_path(path)); }

/// A stroke of `width` as node source `drawn` states it.
Stroke stroke_of(float width, const eval::SourcePrep& drawn) { return {width, drawn.join, drawn.cap, drawn.written_miter()}; }

bool finite(std::span<const float> v) {
  return std::all_of(v.begin(), v.end(), [](float x) { return std::isfinite(x); });
}

std::size_t bytes_of(const std::optional<GeometryRef>& g) {
  return sizeof(GeometryRef) + (g && g->path ? g->path->verbs.size() + g->path->points.size() * sizeof(Vec2) : 0);
}

/// Whether a memo's output equals the one made again without it (the self-check of D4): by the
/// generated path's bytes and hash.
bool same_geometry(const std::optional<GeometryRef>& a, const std::optional<GeometryRef>& b) {
  if (!a || !b) return !a == !b;
  if (a->kind != b->kind || a->hash != b->hash || !a->path != !b->path) return false;
  return !a->path || (a->path->verbs == b->path->verbs && a->path->points == b->path->points);
}

[[noreturn]] void memo_defect(const FrameContext& c, const char* memo, std::uint32_t node) {
  std::fprintf(stderr,
               "palladion: N1 frame %lld at %u shutter steps: the %s memo's hit for node %u differs from its "
               "output made again without the memo (a missing input in its key)\n",
               static_cast<long long>(c.frame), c.steps, memo, node);
  std::abort();
}

/// The narrowing memo's identity of a constant path (a node whose geometry never varies) and of
/// a resource's points (drawn inline): values, as the geometry memo's key is for a path it made.
ir::Hash constant_identity(std::uint32_t node) {
  return Encoder("palladion.scene.memo.constant-path.v1").u32(node).done();
}
ir::Hash resource_identity(const ir::Hash& resource) {
  return Encoder("palladion.scene.memo.resource-points.v1").hash(resource).done();
}

}  // namespace

std::vector<DrawGroup> listed(const std::vector<S::DrawGroup>& groups) {
  std::vector<DrawGroup> out;
  out.reserve(groups.size());
  for (const S::DrawGroup& g : groups)
    out.push_back({g.first(), g.last(), g.mask_first(), g.mask(), g.clipped(), g.isolate(), g.blend(), g.opacity()});
  return out;
}

bool finite_draws(std::span<const Draw2> draws) {
  constexpr double kReach = 0x1p64;
  const auto within = [](double x) { return std::fabs(x) <= kReach; };  // false for a NaN
  const auto share = [](float x) { return x >= 0 && x <= 1; };
  const auto shares = [&](const auto& list) {
    return std::all_of(list.stops.begin(), list.stops.end(),
                       [&](const GradientStop& s) { return share(s.place) && std::all_of(s.color.begin(), s.color.end(), share); });
  };
  for (const Draw2& d : draws) {
    if (!std::isfinite(d.brightness)) return false;
    if (d.gradient) {
      const Gradient& g = *d.gradient;
      for (const double x : g.place)
        if (!std::isfinite(x)) return false;
      for (const double x : {g.from[0], g.from[1], g.from_radius, g.to[0], g.to[1], g.to_radius})
        if (!std::isfinite(x)) return false;
      if (!shares(*g.stops) || !std::all_of(g.grain.place.begin(), g.grain.place.end(), within)) return false;
    }
    if (d.picture) {
      const PictureUse& u = *d.picture;
      if (!std::all_of(u.place.begin(), u.place.end(), within)) return false;
      if (u.soft && (!within(u.soft->sigma[0]) || !within(u.soft->sigma[1]) || !std::ranges::all_of(u.soft->growth.by, within) || !std::ranges::all_of(u.soft->growth.horizon, within) || !finite_draws(u.soft->content->draws))) return false;
    }
    if (d.field) {
      const FieldUse& f = *d.field;
      if (!shares(*f.stops)) return false;
      if (!std::all_of(f.place.begin(), f.place.end(), within) || !std::all_of(f.grain_place.begin(), f.grain_place.end(), within)) return false;
      for (const double x : {f.offset, f.softness, f.grain_strength})
        if (!within(x)) return false;
      for (const FieldSet& s : f.sets)
        if (!within(s.weight)) return false;
    }
    if (d.form) {
      const FormUse& f = *d.form;
      if (!std::all_of(f.base.begin(), f.base.end(), share) || !std::all_of(f.lights.begin(), f.lights.end(), [&](const FormLight& l) { return shares(*l.stops); }))
        return false;
      const auto valid = [&](const PictureUse& p) {
        return std::ranges::all_of(p.place, within) && std::ranges::all_of(p.soft->sigma, within);
      };
      for (const FormCaster& c : f.casters) {
        if (!std::ranges::all_of(c.place, within) || !within(c.rise) || !within(c.far) || (c.stands && !std::ranges::all_of(*c.stands, within))) return false;
        if (c.picture && (!valid(*c.picture) || !finite_draws(c.picture->soft->content->draws))) return false;
        for (const auto& level : c.softer)
          if (!valid(*level)) return false;  // the content is the picture's
      }
      if (!std::all_of(f.place.begin(), f.place.end(), within) || !std::all_of(f.strokes_place.begin(), f.strokes_place.end(), within)) return false;
      if (f.surface) {
        const Draw2 under = surface_draw(*f.surface, {});
        if (!std::all_of(under.color.begin(), under.color.end(), share) || !finite_draws({&under, 1})) return false;
        if (!std::all_of(f.shade.begin(), f.shade.end(), within) || !std::all_of(f.lights.begin(), f.lights.end(), [&](const FormLight& l) { return std::all_of(l.factor.begin(), l.factor.end(), within); }))
          return false;
      }
    }
    if (d.shader && (!d.shader->call->finite || !std::all_of(d.shader->place.begin(), d.shader->place.end(), within) || !std::all_of(d.shader->box.begin(), d.shader->box.end(), within)))
      return false;
    if (d.edge) {
      const EdgeUse& e = *d.edge;
      if (!within(e.softness) || (e.stops && !shares(*e.stops)) || !std::all_of(e.grain.place.begin(), e.grain.place.end(), within)) return false;
      for (const EdgePlace& p : e.places)
        if (!within(p.at[0]) || !within(p.at[1]) || !within(p.softness)) return false;
    }
    if (d.rest && !std::all_of(d.rest->place.begin(), d.rest->place.end(), within)) return false;
    if (d.place == Place::InView) {
      if (!std::all_of(d.placement.begin(), d.placement.end(), within)) return false;
      if (d.stroke && !within(d.width_in_view)) return false;
    } else if (!finite(d.transform) || (d.scene_map && !finite(*d.scene_map))) {
      return false;
    }
  }
  return true;
}

Writer::Writer(const OpenedScene::Impl& o, std::size_t steps, Stepper step, std::span<const std::int64_t> times,
               FrameContext& ctx)
    : o_(o), e_(*o.e), step_(std::move(step)), scenes_(steps, nullptr), times_(times), ctx_(ctx) {
  if (ctx_.paths) ctx_.paths->drop();  // of a frame that threw in the middle of a step
}

std::shared_ptr<FrameDescription> Writer::run(std::shared_ptr<const void> pin) {
  // The frame's shutter steps in order, each step's scene read only while it is the frame's (the
  // worker's one scene, moved from instant to instant: M3d): what Tier 1, the view and the overlay
  // read of it is taken at its step, and the sections are made from that once the last is done.
  //
  // A resource under path operations goes out by its hash only when every step draws it so (with one
  // scene, each draw is that scene's own route), which the steps after the first decide: the frame
  // is written with the worker's previous frame's set and the first step's, and written once again
  // from its first step with the set it found where that differs. Every kept record then holds as
  // it would after any other frame: its route is in its keep test (Kept::Node::inline_).
  const std::size_t m = scenes_.size();
  std::vector<std::uint32_t> found;
  // What the frame has once, before its steps move the scene on.
  {
    const Scene& sc = ctx_.opening ? *ctx_.opening() : *step_(0);
    const auto t0 = std::chrono::steady_clock::now();
    inline_.clear();  // a card is drawn at this one instant
    footage_.clear();
    for (const OpenedScene::Impl::FootageUse& f : o_.footage) {
      const auto& is = *prep(f.node).footage;
      const eval::EvaluatedNode& at = sc.node(f.node);
      const bool here = is.view && is.own_clock;  // it shows the frame that this one is
      Shown& s = footage_.emplace_back(Shown{f.node, here ? eval::view_name(f.node, eval::FrameGrid::seconds(e_.grid.frame_start(ctx_.frame)))
                                                          : eval::footage_picture(o_.e->nodes, f.node, at), 0, {}});
      if (!is.view) continue;
      const auto shot = is.view->shot() ? std::ranges::find(o_.views, f.node, &OpenedScene::View::node) : o_.views.end();
      const EvalImpl& its = shot != o_.views.end() ? *shot->scene->impl().e : e_;  // whose frames they are
      s.frame = here ? ctx_.frame : is.view_frame(at[P::SampleTime][0], its.grid, its.duration);
      if (std::ranges::any_of(f.users, [&](std::uint32_t n) { return sc.node(n).visible; })) describe_view(s);
    }
    footage_moved();
    tier1_opening(sc);
    if (o_.shaders) effects_ = effects_at(*o_.shaders, [&](std::uint32_t i, S::PropertyId id, std::uint32_t x) { return sc.node(i)[id][x]; }, effects_finite_, [&](std::uint32_t n) { return view_of(n); });
    if (e_.finish >= 0) finish_ = eval::finish_at([&](S::PropertyId id, std::size_t x) { return sc.node(std::uint32_t(e_.finish))[id][x]; }, e_.grid.frame_start(ctx_.frame), &finish_fault_);
    if ((finish_rests_ = !finish_ && finish_fault_.empty() && e_.captions_over() && fixes())) finish_.emplace();
    gather(0, sc);
    ctx_.counts->sections_ns +=
        std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
  }
  if (ctx_.shading && !shading3_.empty()) shade_at(*ctx_.shading(), 0);
  const std::size_t once = unresolved_.size(), once_incomplete = incomplete_.size();
  std::vector<std::uint32_t> guess;  // the guess only chooses whether the frame is written again
  if (m > 1 && ctx_.inline_guess) guess = *ctx_.inline_guess;
  for (int pass = 0;; ++pass) {
    unresolved_.resize(once);
    incomplete_.resize(once_incomplete);
    finite_ = true;
    steps_.clear();
    layered_.clear();
    found.clear();
    for (std::size_t k = 0; k < m; ++k) {
      const Scene* sc = step_(k);
      scenes_[k] = sc;
      if (frame_size_fault_.empty() && e_.view_group != eval::kWorldFrame)
        frame_size_fault_ = eval::frame_size_fault(e_, sc->node(e_.view_group)[S::PropertyId::Scale][0]);
      header_range_.clear();  // keyed by scene, and the scene now stands at another instant
      if (m > 1)
        for (std::uint32_t i : e_.ops_on_resources)
          if (prep(i).card < 0 && node(*sc, i).geometry.kind == NodeGeometry::Kind::Path) found.push_back(i);
      const std::size_t u = unresolved_.size();
      const auto t0 = std::chrono::steady_clock::now();
      if (k == 0) {
        inline_.clear();
        if (m > 1) {
          inline_ = guess;
          inline_.insert(inline_.end(), found.begin(), found.end());
          std::sort(inline_.begin(), inline_.end());
          inline_.erase(std::unique(inline_.begin(), inline_.end()), inline_.end());
        }
        inline_moved();
        tier1_first();
      }
      sections_at(*sc, k);
      ctx_.counts->sections_ns +=
          std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
      gather(u, *sc);
      if (k == 0) overlay_first_ = incomplete_.size();
      const std::size_t v = unresolved_.size();
      overlay_at(k);
      if (k == 0) {
        const auto kept = std::pair(camera_steps_, origin_);
        plane_eyes(), world_ = world_layers(*sc), plane_layers(*sc);
        if (planes_.empty()) std::tie(camera_steps_, origin_) = kept;
      }
      gather(v, *sc);
      if (ctx_.layers) layer(k);
    }
    std::sort(found.begin(), found.end());
    found.erase(std::unique(found.begin(), found.end()), found.end());
    if (m < 2 || found == inline_) break;
    if (pass > 0) {  // the second writing takes exactly the set it finds again: the steps are the same
      std::fprintf(stderr, "palladion: N1 frame %lld at %u shutter steps: the inline set moved when written again\n",
                   static_cast<long long>(ctx_.frame), ctx_.steps);
      std::abort();
    }
    guess = found;
    ++ctx_.counts->frames_written_again;
  }
  if (m > 1 && ctx_.inline_guess) *ctx_.inline_guess = found;
  auto d = std::make_shared<FrameDescription>();
  const auto t0 = std::chrono::steady_clock::now();
  d->scene3 = tier1();
  d->view = view(*d->scene3);
  ctx_.counts->sections_ns +=
      std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
  d->overlay = overlay();
  d->world = std::move(world_);
  if (finish_) {
    auto f = std::make_shared<Finish>();
    static_cast<eval::FinishNumbers&>(*f) = *finish_;
    if (!d->scene3->shows() && e_.draws_3d()) f->beside_3d();
    const auto as_drawn = d->overlay;
    if (fixes()) f->fixed = take_over_finish(d->overlay, [&](std::uint32_t entity) { return fixed(entity); }, &f->earlier);
    f->hash = finish_hash(*f);
    if (finish_rests_ && !f->fixed) d->overlay = as_drawn;  // it changes nothing, and nothing lies over it
    else d->finish = std::move(f);
  }
  d->above_white = e_.above_white, d->overlay_above = e_.shines;
  if (std::any_of(incomplete_.begin(), incomplete_.end(), [](const eval::IncompleteDraw& x) { return !x.drawn; }) ||
      (ctx_.stand && !ctx_.stand->faults().empty()))
    return nullptr;
  if (e_.blends && needs_base(*d))
    for (auto& s : d->overlay) s = with_base(std::move(s), d->view->background);
  if (e_.pictures) mark_over_scene(*d);
  mark_above(*d);
  std::vector<Hash> steps;
  steps.reserve(d->overlay.size());
  for (const auto& s : d->overlay) steps.push_back(s->hash);
  d->effects = std::move(effects_);
  d->digest = sections_digest(d->view->hash, d->scene3->hash, steps, nullptr, d->view->look, d->effects, d->world, d->finish.get(), d->above_white);
  if (pin) d->pins.push_back(std::move(pin));
  if (ctx_.block) d->pins.push_back(ctx_.block);
  return d;
}

void Writer::gather(std::size_t from, const Scene& sc) {
  for (std::size_t x = from; x < unresolved_.size(); ++x) {
    const auto& [i, time] = unresolved_[x];
    if (x > from && unresolved_[x - 1] == unresolved_[x]) continue;  // a fill and a stroke
    const EvaluatedNode& n = node(sc, i);
    const std::size_t none = incomplete_.size();
    if (prep(i).flat_copies()) {  // those of what it copies
      std::vector<eval::IncompleteDraw> loose;
      std::vector<eval::IncompleteDraw>* const before = std::exchange(content_loose_, &loose);
      picture_scene_ = &sc;
      shape(i, {kIdentity, drawn_opacity(i, n), n.brightness, scale_below_group(i, sc), LightOf::Overlay}, sc, true, kept_picture(i));
      content_loose_ = before;
      for (eval::IncompleteDraw y : loose) y.time = time, incomplete_.push_back(y);
    }
    if (n.geometry.path && !n.geometry.path->complete) incomplete_.push_back(eval::IncompleteDraw::of(i, time, *n.geometry.path));
    if (n.paints)
      for (const auto* use : {&n.paints->fill, &n.paints->stroke}) {
        const auto shown = [&](const eval::EvaluatedPaint& soft) {
          for (eval::IncompleteDraw y : content_of(soft, sc, kept_picture(soft))->loose) {
            y.time = time;
            incomplete_.push_back(y);
          }
        };
        if (*use && (*use)->kind == eval::EvaluatedPaint::Kind::Soft) shown(**use);
        if (*use && (*use)->form) {
          const auto& form = *(*use)->form;
          for (const auto& c : form.casters)
            if (c.picture) shown(*c.picture);
          if (form.wide != eval::kNone) {
            std::vector<eval::IncompleteDraw> loose;
            auto* before = std::exchange(content_loose_, &loose);
            wide_use(form.wide, i, (*use)->place, form.standing, sc);
            content_loose_ = before;
            for (auto y : loose) y.time = time, incomplete_.push_back(y);
          }
        }
      }
    if (incomplete_.size() == none) incomplete_.push_back({.node = i, .time = time});
  }
}

eval::Mat4 Writer::relative(const eval::Mat4& m) const {
  eval::Mat4 r = m;
  r[12] = r[12] - origin_[0];
  r[13] = r[13] - origin_[1];
  r[14] = r[14] - origin_[2];
  return r;
}

eval::Mat4 Writer::placed(const Scene& sc, std::uint32_t i) const {
  const std::int32_t over = prep(i).copied;
  eval::Mat4 m = world(at(sc, over >= 0 ? std::uint32_t(over) : i), Reader::W9);
  if (over >= 0) {  // the Copies' own, from where its places are counted
    eval::Mat4 from = kIdentity;
    std::copy_n(prep(std::uint32_t(over)).copies->places->placing->origin.data(), 3, from.data() + 12);
    m = eval::multiply(m, from);
  }
  return m;
}
static CutterPlace exact_of(const eval::Mat4& m) { return {m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10], m[12], m[13], m[14]}; }

Pose Writer::pose(const Scene& sc, std::uint32_t i) const {
  const eval::Mat4 m = placed(sc, i);
  Pose p;
  for (std::size_t k = 0; k < 16; ++k) p.turn[k] = f32(m[k]);
  p.turn[12] = p.turn[13] = p.turn[14] = 0;
  p.at = {m[12], m[13], m[14]};
  return p;
}

eval::Mat4 Writer::below(const Scene& sc, std::uint32_t i, std::uint32_t above) const {
  eval::Mat4 m = kIdentity;
  for (std::uint32_t j = i; j != above; j = std::uint32_t(prep(j).parent)) m = eval::multiply(node(sc, j).local, m);
  return m;
}

void Writer::step(WorkingRows& rows, const Scene& sc, std::uint32_t i) const {
  if (!rows.reads_fields()) return rows.step(rows_at(sc, i));
  rows.take(rows_at(sc, i), *o_.shaders, [&](std::uint32_t n, S::PropertyId id, std::uint32_t x) { return sc.node(n)[id][x]; },
            [&](std::uint32_t f) { return view_of(f); });
}

eval::RowTables::Instant Writer::rows_at(const Scene& sc, std::uint32_t user) const {
  const Scene its = e_.seen_by(sc, user);
  return eval::rows_at(its.time, its.reads, node(sc, user).along);
}

Writer::Rows3 Writer::rows3(const Scene& sc, std::uint32_t copies) const {
  const eval::NodePrep::CopiesPrep& c = *prep(copies).copies;
  Rows3 out{copies, {e_.rows, c.places}, nullptr};
  if (c.looks) {
    WorkingRows looks(e_.rows, c.looks);
    step(looks, sc, copies);
    out.looks = std::make_shared<const eval::RowWork>(looks.done());
  }
  return out;
}

std::shared_ptr<Copied> Writer::copied(std::uint32_t i, const Rows3& rows) const {
  const eval::NodePrep::CopiesPrep& c = *prep(rows.node).copies;
  auto out = std::make_shared<Copied>();
  out->child = prep(i).child, out->thins = c.thins;
  constexpr std::array ids{P::BaseColor, P::Metalness, P::Roughness, P::Emission, P::Opacity};
  const std::int32_t shader = prep(i).shader;
  for (std::uint32_t k = 0; k < c.look_of.size(); ++k) {
    const auto [node, property] = c.look_of[k];
    if (node == i && property == P::Emission && shader >= 0 && o_.shaders->shaders[std::size_t(o_.shaders->place(std::uint32_t(shader)))].fixed.point == S::ShaderPoint::Matter) {
      // Its kernel is given it among the shader's numbers (draw3d).
      const auto [first, size] = o_.shaders->light_words(std::uint32_t(shader));
      for (std::uint32_t x = 0; x < size; ++x) out->params.push_back({first + x, k, x});
      if (size) out->looks = rows.looks;
    } else if (node == i) {
      out->own[std::size_t(std::find(ids.begin(), ids.end(), property) - ids.begin())] = k, out->looks = rows.looks;
    } else if (shader >= 0 && property == P::ShaderElement && prep(node).parent == shader) {
      const auto [first, size, bare] = o_.shaders->words(std::uint32_t(shader), node);
      for (std::uint32_t x = 0; x < size; ++x) out->params.push_back({first + x, k, x, bare});
      out->looks = rows.looks;
    }
  }
  std::ranges::sort(out->params, {}, &Copied::Param::word);
  if (const auto& p = prep(i); p.geometry.kind == eval::NodeGeometry::Kind::Mesh && p.mesh && p.mesh->indices()) out->triangles = p.mesh->indices()->size() / 3;
  return out;
}

Writer::Marks3 Writer::marks(const Scene& sc, std::uint32_t i) {
  Marks3 out{i, 0, 0, {}, {}, {}};
  struct Order {
    bool shades;
    double z;
    std::vector<std::pair<double, std::uint32_t>> scene;  // its place in the scene's order: of all that hold it, from the first, and of itself
    std::uint32_t k;
    auto operator<=>(const Order&) const = default;
  };
  const auto number = [](double v) { return std::isnan(v) ? 0 : v; };
  const auto placed = [&](std::uint32_t j) {
    std::vector<std::pair<double, std::uint32_t>> way;
    for (std::int32_t at = std::int32_t(j); at >= 0; at = prep(std::uint32_t(at)).parent) way.push_back({number(node(sc, std::uint32_t(at))[P::PaintRank][0]), std::uint32_t(at)});
    std::ranges::reverse(way);
    return way;
  };
  std::vector<Order> order;
  for (const std::uint32_t k : prep(i).marks) {
    const auto& of = e_.marks[k];
    if (const EvaluatedNode& n = node(sc, of.node); n.visible) order.push_back({of.shades, number(n[P::ZIndex][0]), placed(of.node), k});
  }
  std::ranges::sort(order);
  for (const Order& at : order) {
    const auto& of = e_.marks[at.k];
    const eval::NodePrep& p = prep(of.node);
    const EvaluatedNode& n = node(sc, of.node);
    const std::uint32_t both = holds_both(e_, of.node, i);
    const eval::NodePrep::CopiesPrep* const by_row = of.copies == eval::kNone ? nullptr : prep(of.copies).copies.get();
    const auto has = [&](P id) { return by_row ? by_row->own_column(of.node, id) : eval::kNone; };
    const std::uint32_t fades = has(P::Opacity);
    double opacity = 1;  // what fades both is the surface's
    for (std::uint32_t j = of.node; j != both; j = std::uint32_t(prep(j).parent))
      if (j != of.node || fades == eval::kNone) opacity *= clamp01(node(sc, j)[P::Opacity][0]);
    Mark m;
    m.opacity = f32(clamp01(opacity));
    if (!(m.opacity > 0)) continue;
    m.sheer = of.sheer, m.multiplies = of.multiplies, m.shades = at.shades, m.sides = of.sides;
    const auto three = [&](P id) { return std::array<float, 3>{f32(n[id][0]), f32(n[id][1]), f32(n[id][2])}; };
    m.color = three(P::BaseColor), m.emission = three(P::Emission);
    if (!p.base.states(std::size_t(P::BaseColor)) && p.track[std::size_t(P::BaseColor)] < 0 && !p.maps.empty()) m.color = {1, 1, 1};
    m.metalness = f32(n[P::Metalness][0]), m.roughness = f32(n[P::Roughness][0]), m.coat = f32(clamp01(n[P::Coat][0])), m.coat_roughness = f32(clamp01(n[P::CoatRoughness][0]));
    if (of.sheer) m.colors = of.states[0], m.metals = of.states[1], m.roughens = of.states[2], m.glows = of.states[3], m.coats = of.states[4], m.coat_roughens = of.states[5];
    m.size = {f32(of.size[0]), f32(of.size[1])}, m.near = f32(of.near), m.far = f32(of.far), m.soft = f32(of.soft);
    m.full = f32(std::cos(of.full)), m.none = f32(std::cos(of.none));
    if (!p.maps.empty()) {
      const eval::NodePrep::MapPrep& map = p.maps[0];
      m.image = SurfaceMap{map.kind, shown(n.paints->maps[0]).picture, to_image(n.paints->maps[0].place), map.paint->wrap_u, map.paint->wrap_v, map.paint->pixelated, map.alpha, 0, 1};
    }
    const bool from_scene = prep(i).copied >= 0 && p.copied != prep(i).copied;
    const auto add = [&](std::shared_ptr<const Mark> made, std::uint32_t row) {
      out.which.push_back(at.k), out.rows.push_back(row);
      out.marks.push_back({std::move(made), {}, from_scene});
    };
    if (!by_row) {
      add(std::make_shared<const Mark>(std::move(m)), eval::kNone);
      continue;
    }
    // One for each row that shows it, a later over an earlier; what they have in common they share.
    const eval::RowColumns::Kept& kept = mark_rows(sc, of.copies);
    const eval::CopiedRows rows(*by_row, kept);
    struct Own {
      std::uint32_t column;
      float Mark::*one;
      std::array<float, 3> Mark::*three;
    };
    std::vector<Own> own;
    for (const Own& o : {Own{has(P::BaseColor), nullptr, &Mark::color}, Own{has(P::Emission), nullptr, &Mark::emission}, Own{has(P::Metalness), &Mark::metalness, nullptr}, Own{has(P::Roughness), &Mark::roughness, nullptr}})
      if (o.column != eval::kNone) own.push_back(o);
    const auto common = std::make_shared<const Mark>(m);
    for (std::uint32_t r = 0; r < rows.rows(); ++r) {
      if (rows.child(r) != p.child) continue;
      if (own.empty() && fades == eval::kNone) {
        add(common, r);
        continue;
      }
      Mark its = m;
      bool finite = true;
      const auto value = [&](std::uint32_t column, std::uint32_t k) {
        const double v = by_row->rows->values(column, kept)[std::size_t(r) * by_row->rows->width(column) + k];
        finite = finite && std::isfinite(v);
        return v;
      };
      if (fades != eval::kNone) its.opacity = f32(clamp01(opacity * clamp01(value(fades, 0))));
      for (const Own& o : own)
        if (o.one) its.*o.one = f32(value(o.column, 0));
        else its.*o.three = {f32(value(o.column, 0)), f32(value(o.column, 1)), f32(value(o.column, 2))};
      if (finite && its.opacity > 0) add(std::make_shared<const Mark>(std::move(its)), r);
    }
  }
  return out;
}

const eval::RowColumns::Kept& Writer::mark_rows(const Scene& sc, std::uint32_t copies) {
  const Scene its = e_.seen_by(sc, copies);
  const auto& along = node(sc, copies).along;
  eval::RowColumns::Kept& kept = mark_rows_[copies];
  prep(copies).copies->rows->at({its.time, its.reads, along ? std::span<const double>(*along) : std::span<const double>{}}, kept);
  return kept;
}

void Writer::lay_marks(const Scene& sc, Marks3& m) {
  const auto local = [&](std::uint32_t j) -> const eval::Mat4& { return node(sc, j).local; };
  const auto put = [&](DrawMark& to, const eval::Mat4& into) {
    CutterPlace p = exact_of(into);
    if (!std::ranges::all_of(p, [](double v) { return std::isfinite(v); })) p = {};  // flattened: it is nowhere
    to.into.push_back(p);
  };
  for (std::size_t x = 0; x < m.marks.size(); ++x) {
    const auto& of = e_.marks[m.which[x]];
    const std::uint32_t both = holds_both(e_, of.node, m.node);
    const bool copies = m.marks[x].from_scene;
    const std::uint32_t on = copies ? std::uint32_t(prep(m.node).copied) : m.node;
    eval::Mat4 into;
    const OpenedScene::Impl::Lain* lain = nullptr;
    if (of.sticks) {
      const auto& all = o_.laid.at({m.which[x], m.node});
      const std::int64_t now = e_.seen_by(sc, of.node).time;
      lain = &*std::prev(std::upper_bound(all.begin() + 1, all.end(), now, [](std::int64_t t, const auto& l) { return t < l.since; }));
    }
    if (lain && lain->still) into = lain->way;
    else into = eval::multiply(eval::inverse(among(e_, local, of.node, both)), lain ? lain->way : among(e_, local, on, both));
    if (copies) into = eval::multiply(into, eval::inverse(world(at(sc, on), Reader::W9)));
    if (of.copies == eval::kNone) {
      put(m.marks[x], into);
      continue;
    }
    // Its rows, which follow one another. `into` leaves out where each stands between the Copies and what is below it there.
    const eval::CopiedRows rows(*prep(of.copies).copies, mark_rows(sc, of.copies));
    const eval::Mat4 below = among(e_, local, of.node, of.copies), above = eval::multiply(below, into), back = eval::inverse(below);
    for (const std::uint32_t k = m.which[x];; ++x) {
      put(m.marks[x], eval::multiply(back, eval::multiply(eval::inverse(rows.map(m.rows[x]).whole()), above)));
      if (x + 1 == m.marks.size() || m.which[x + 1] != k) break;
    }
  }
}

void Writer::put_marks(const Scene& sc, Marks3&& m, Draw3& d) const {
  const eval::Bounds& box = node(sc, m.node).local_bounds;
  const bool boxed = d.kind != Draw3::Kind::Shape && box.min[0] <= box.max[0] && std::isfinite(box.min[0]);
  if (boxed && std::isfinite(box.max[0] - box.min[0]) && !(d.kind == Draw3::Kind::Kernel && d.kernel.params.size() > d.kernel.leaf_count))
    d.marks_room = {box.min[0], box.min[1], box.min[2], box.max[0], box.max[1], box.max[2]};
  std::erase_if(m.marks, [&](DrawMark& x) {
    if (std::ranges::all_of(x.into, [&](const CutterPlace& p) { return p == x.into[0]; })) x.into.resize(1);
    const Mark& mark = *x.mark;
    if (x.into.size() > 1 || x.from_scene || !d.marks_room) return false;
    const CutterPlace& p = x.into[0];
    const double reach[3] = {mark.size[0] > 0 ? mark.size[0] / 2 : HUGE_VAL, mark.size[1] > 0 ? mark.size[1] / 2 : HUGE_VAL, 0};
    for (std::size_t r = 0; r < 3; ++r) {
      double middle = p[9 + r], half = 0;
      for (std::size_t c = 0; c < 3; ++c) middle += p[3 * c + r] * (box.min[c] + box.max[c]) / 2, half += std::abs(p[3 * c + r]) * (box.max[c] - box.min[c]) / 2;
      half += 1e-4 * (half + std::abs(middle));
      if (middle - half > (r < 2 ? reach[r] : double(mark.far)) || middle + half < (r < 2 ? -reach[r] : double(mark.near))) return true;
    }
    return false;
  });
  d.marks = std::move(m.marks);
  if (prep(m.node).coated && !d.layers && std::ranges::any_of(d.marks, [](const DrawMark& x) { return x.mark->coats || x.mark->coat_roughens; })) d.layers = layers_over(node(sc, m.node));
}

std::shared_ptr<const SurfaceLayers> Writer::layers_over(const EvaluatedNode& n) {
  const auto& sheen = n[P::Sheen];
  return std::make_shared<const SurfaceLayers>(SurfaceLayers{f32(n[P::Coat][0]), f32(n[P::CoatRoughness][0]), f32(n[P::Anisotropy][0]), f32(n[P::AnisotropyTurn][0]),
                                                             {f32(sheen[0]), f32(sheen[1]), f32(sheen[2])}, f32(n[P::SheenRoughness][0])});
}

void Writer::kernel_slice(const Scene& sc, std::uint32_t i, std::vector<float>& params, std::vector<FrameTexture>& textures) const {
  const Scene its = e_.seen_by(sc, i);
  std::vector<double> tables;
  const eval::KernelInfo& kernel = prep(i).shape ? prep(i).bend_kernel : prep(i).kernel;
  for (double v : eval::leaf_values(kernel, its.time, its.reads, &tables)) params.push_back(f32(v));
  if (!kernel.fields.empty())
    surface_fields_at(*o_.shaders, kernel, tables, [&](std::uint32_t n, S::PropertyId id, std::uint32_t x) { return sc.node(n)[id][x]; }, textures, [&](std::uint32_t f) { return view_of(f); });
}

/// One step's leaves where they are the same at every one.
static std::vector<float> one_step(std::vector<float> params, std::size_t leaves, std::size_t steps) {
  bool alike = true;
  for (std::size_t s = 1; s < steps && alike; ++s) alike = leaves == 0 || std::memcmp(params.data() + s * leaves, params.data(), leaves * sizeof(float)) == 0;
  if (alike) params.resize(leaves);
  return params;
}

static std::vector<std::pair<std::uint32_t, std::uint32_t>> uses_of(const eval::NodePrep& p) {
  std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
  for (const auto& u : p.form_uses) out.emplace_back(u.value, u.component);
  return out;
}

/// A mesh whose points are data over time, where it stands along its samples at each step.
static std::shared_ptr<const Shape> shape_at(const eval::NodePrep& p, std::span<const double> along, std::vector<float> bend, std::optional<eval::RowWorking> told, std::size_t rest) {
  const eval::NodePrep::ShapePrep& of = *p.shape;
  Shape out;
  out.mesh = p.geometry.resource, out.step = f32(double(of.step) / double(eval::kFlicksPerSecond)), out.carried = of.carried, out.uv_area = of.uv_area;
  if (p.shader >= 0) out.value = p.shape_value;
  out.low.fill(INFINITY), out.high.fill(-INFINITY);
  for (const double x : along)
    for (const eval::Bounds box = of.box(x); const std::size_t a : {0, 1, 2}) out.low[a] = std::min(out.low[a], f32(box.min[a])), out.high[a] = std::max(out.high[a], f32(box.max[a]));
  if (!of.own.empty()) {  // the one nearest to the shutter's middle, at each step as far along its speeds as that is from it
    const double middle = along.size() == 2 ? (along[0] + along[1]) / 2 : along[along.size() / 2], seconds = double(of.step) / double(eval::kFlicksPerSecond);
    const std::size_t k = of.nearest(middle);
    const eval::NodePrep::ShapePrep::Own& own = of.own[k];
    const auto at = [&](double x) { return Shape::At{0, 0, f32((x - double(k)) * seconds)}; };
    out.mesh = own.mesh, out.samples = {of.blocks[k]}, out.slides = true, out.carried = false;
    out.points = out.vertices = own.points, out.triangles = own.triangles;
    const bool held = std::ranges::all_of(along, [&](double x) { return x == along[0]; });
    for (const double x : held ? along.first(1) : along) out.at.push_back(at(x));
    out.middle = at(middle);
    return std::make_shared<const Shape>(std::move(out));
  }
  out.rest = of.blocks[rest];
  out.points = of.points, out.vertices = of.vertices, out.triangles = of.triangles;
  std::vector<std::size_t> which;  // of `samples`
  const auto place = [&](std::size_t k) {
    const auto it = std::ranges::find(of.blocks.begin(), of.blocks.end(), of.blocks[k]);  // two alike are one
    const std::size_t first = std::size_t(it - of.blocks.begin());
    const std::size_t at = std::size_t(std::ranges::find(which, first) - which.begin());
    if (at == which.size()) which.push_back(first), out.samples.push_back(of.blocks[first]);
    return std::uint32_t(at);
  };
  const auto at = [&](double x) {
    const std::size_t k = std::size_t(x);
    Shape::At to{place(k), 0, f32(x - double(k))};
    to.to = to.share > 0 ? place(k + 1) : to.from;
    return to;
  };
  const bool held = std::ranges::all_of(along, [&](double x) { return x == along[0]; });
  for (const double x : held ? along.first(1) : along) out.at.push_back(at(x));
  out.middle = out.at.size() == 2 ? at((along[0] + along[1]) / 2) : out.at[0];
  if (const eval::KernelInfo& k = p.bend_kernel; p.bend)
    out.bend.kernel = k.hash, out.bend.outputs.assign(k.outputs.begin(), k.outputs.end()), out.bend.leaf_count = std::uint32_t(k.leaves.size()),
    out.bend.params = one_step(std::move(bend), k.leaves.size(), along.size());
  if (told) out.forms = p.forms, out.uses = uses_of(p), out.told = std::make_shared<const eval::RowWork>(told->done());
  return std::make_shared<const Shape>(std::move(out));
}

std::optional<eval::RowWorking> Writer::told_by(std::uint32_t i) const {
  if (!prep(i).forms) return std::nullopt;
  return eval::RowWorking(e_.rows, prep(i).forms->values);
}

/// One that a rig bends, by what its skin takes at each step.
static std::shared_ptr<const Shape> bent_at(const eval::NodePrep& p, std::span<const std::shared_ptr<const std::vector<float>>> bent, std::shared_ptr<const std::vector<float>> rest) {
  const eval::SkinPrep& of = *p.skin;
  Shape out;
  out.mesh = p.geometry.resource, out.skin = of.skin, out.bent_rest = std::move(rest);
  out.points = of.points, out.vertices = of.vertices, out.triangles = of.triangles;
  const bool held = std::ranges::all_of(bent, [&](const auto& b) { return b == bent[0] || std::memcmp(b->data(), bent[0]->data(), b->size() * sizeof(float)) == 0; });
  for (const auto& b : held ? bent.first(1) : bent) {
    const std::uint32_t k = std::uint32_t(out.bent.size());
    out.bent.push_back(b), out.at.push_back({k, k, 0});
  }
  out.middle = out.at.size() == 2 ? Shape::At{0, 1, .5f} : out.at[0];
  return std::make_shared<const Shape>(std::move(out));
}

Writer::Nearby Writer::nearby(const Scene& sc, std::uint32_t i) const {
  const eval::NodePrep& p = prep(i);
  // Small ones are kept many in one product, which is made anew when any of them goes on: they go on together.
  const auto by = [](std::uint32_t triangles, std::uint32_t whose) { return triangles < kKeyAlone ? 0 : whose; };
  if (p.skin) {
    auto near = eval::bent_near(*p.skin, eval::key_time(e_.instant_of(sc, i), e_.grid.frame_start(e_.duration), by(p.skin->triangles, p.skin->rig_node)));
    return {0, near ? std::move(near) : p.geometry.bent};
  }
  const auto& of = *p.shape;
  const std::int64_t step = std::max<std::int64_t>(of.step, 1), last = std::int64_t(of.blocks.size()) - 1;
  const std::int64_t at = eval::key_time(std::lround(node(sc, i).geometry.along * double(step)), last * step, by(of.triangles, i));
  return {std::size_t(std::min((at + step / 2) / step, last)), nullptr};
}

static void hold(eval::Bounds& box, const eval::Bounds& at) {
  for (int k = 0; k < 3; ++k) box.min[k] = std::min(box.min[k], at.min[k]), box.max[k] = std::max(box.max[k], at.max[k]);
}

bool Writer::sees_sky(const Scene& sc) const {
  return e_.sees_sky() && node(sc, std::uint32_t(e_.sky_picture)).visible;
}

void Writer::shade_at(const Scene& sc, std::size_t moment) {
  for (Shading& s : shading3_) {
    const auto& paint = node(sc, s.user).paints;
    s.take(moment, [&](std::uint32_t v, S::PropertyId, std::uint32_t x) { return paint->shader[prep(s.user).value_at(v)][x]; });
  }
}

void Writer::sections_at(const Scene& sc, std::size_t moment) {
  for (std::uint32_t i : own3_) poses3_.push_back(pose(sc, i));
  if (!o_.cutters.empty())
    for (std::uint32_t i : own3_) exacts3_.push_back(prep(i).cut_by.empty() ? CutterPlace{} : exact_of(placed(sc, i)));
  if (boxes_) {
    boxes3_.resize(own3_.size());
    for (std::size_t j = 0; j < own3_.size(); ++j) hold(boxes3_[j], node(sc, own3_[j]).local_bounds);
  }
  if (!ctx_.shading) shade_at(sc, moment);
  for (Kernel3& kd : kernels3_) kernel_slice(sc, kd.node, kd.params, kd.textures);
  std::vector<FrameTexture> none;  // a bend reads no field
  for (Shape3& s : shapes3_) {
    const auto& g = node(sc, s.node).geometry;
    g.bent ? s.bent.push_back(g.bent) : s.along.push_back(g.along);
    if (moment == 0) s.rest = nearby(sc, s.node);
    if (prep(s.node).bend) kernel_slice(sc, s.node, s.bend, none);
    if (s.told) s.told->step(rows_at(sc, std::uint32_t(prep(s.node).copied)));
  }
  for (Rows3& r : rows3_) step(r.places, sc, r.node);
  for (Marks3& m : marks3_) lay_marks(sc, m);
  for (Copied3& c : copied3_) c.below.push_back(mat4f(below(sc, c.node, rows3_[c.rows].node)));
  for (Placed& p : cards3_) p.per_step.push_back(mat4f(relative(world(at(sc, p.node), Reader::W9))));
  for (std::size_t k = 0; k < airs3_.size(); ++k) scene3_->densities[k].pose.push_back(pose(sc, airs3_[k]));
  for (std::size_t k = 0; k < lines3_.size(); ++k) {
    Lines& l = scene3_->lines[k];
    const EvaluatedNode& n = node(sc, lines3_[k].node);
    step(lines3_[k].places, sc, lines3_[k].node);
    l.pose.push_back(pose(sc, lines3_[k].node));
    l.part.push_back({f32(clamp01(n[P::TrimStart][0])), f32(clamp01(n[P::TrimEnd][0]))});
  }
  if (shows3_) {
    const std::uint32_t cam = std::uint32_t(e_.camera);
    const eval::NodePrep& p = prep(cam);
    const EvaluatedNode& n = node(sc, cam);
    CameraStep step;
    step.view_from_world = mat4f(eval::inverse(relative(world(at(sc, cam), Reader::W9))));
    step.projection = p.projection;
    if (p.projection == S::Projection::Perspective)
      step.vertical_fov = f32(n[P::VerticalFov][0]);
    else
      step.ortho_height = f32(n[P::OrthoHeight][0]);
    step.near = f32(n[P::NearClip][0]);
    step.far = f32(n[P::FarClip][0]);
    const eval::Lens lens = eval::lens_of(p.projection, n, e_.frame_size[1]);
    step.shift = lens.shift, step.aperture = lens.aperture, step.focus = lens.focus;
    if (sees_sky(*scenes_[0])) {
      // Behind everything that the camera sees: nearly all of the way to `far`, and `far` moved out for it. An orthographic
      // camera, whose every pixel looks the same way, has it so far off that one can't be told from the next.
      const double reach = std::min(std::max(4.0 * step.far, 1000.0 * step.ortho_height), 1e12);
      step.far = std::max(step.far, f32(2 * reach));
      const eval::Mat4& eye = world(at(sc, cam), Reader::W9);
      sky3_.push_back({reach, {eye[12], eye[13], eye[14]}});
    }
    camera_steps_.push_back(step);
    eyes_.push_back(world(at(sc, cam), Reader::W9));
    light_->add(sc.time, origin_, [&](std::uint32_t i) -> const EvaluatedNode& { return node(sc, i); },
                [&](std::uint32_t i) -> const eval::Mat4& { return world(at(sc, i), Reader::W9); });
    for (std::size_t c = 0; c < o_.cutters.size(); ++c) {
      const std::uint32_t i = o_.cutters[c];
      cutters3_[c].place.push_back(node(sc, i).visible ? pose(sc, i) : Pose{});
      cutters3_[c].exact.push_back(node(sc, i).visible ? exact_of(placed(sc, i)) : CutterPlace{});
    }
    eyes3_.push_back(eval::eye_box(n, world(at(sc, cam), Reader::W9), p.projection, e_.frame_size));
    hold(eye3_, eyes3_.back());
    for (Around3& c : closed3_)
      if (const std::uint32_t i = own3_[c.own]; !c.in) c.in = eval::holds_eye(closed_in(sc, i), world(at(sc, i), Reader::W9), eyes3_.back());
  }
}

// -- 2D (Realizer::paint, drawn_once, geometry, lattice, draws, overlay) ----------------------------

template <class Emit, class Apart>
void Writer::paint(const Scene& sc, std::span<const std::uint32_t> siblings, Emit&& emit, Apart&& apart) const {
  const auto at = [&](std::uint32_t i) -> const EvaluatedNode& { return node(sc, i); };
  eval::paint_in_order(siblings, eval::Beside(e_.ordered, at), at,
                       [&](std::uint32_t i) { return painted_below(i); },
                       [&](std::uint32_t i) { return prep(i).part; },
                       [&](std::uint32_t i) {
                         if (!at(i).visible) return false;
                         if (!stands_apart(i)) return true;
                         apart(i);  // nothing outside it is ordered beside what it holds (check_layers)
                         return false;
                       },
                       emit);
}

std::vector<Writer::Insert> Writer::place_movers(const Scene& sc, std::size_t walk_epoch) const {
  using Impl = OpenedScene::Impl;
  Clock& clock = *ctx_.clock;
  WorkerCounts& counts = *ctx_.counts;
  std::vector<Insert> out;
  const std::uint64_t placed = counts.movers_placed;
  // Only the movers placed at this frame (Impl::walk_movers): any other is hidden at its every instant, it or an
  // ancestor, and so is all that could stand beside it, so nothing of its segment draws; its rank's and its order's
  // steps have not run since (nothing present reads them), and run the frame something present needs them again,
  // which places it then.
  for (const Impl::WalkRange& there : o_.movers_at(walk_epoch))
    for (std::uint32_t m = there.begin; m < there.end; ++m) {
      const Impl::Mover& mv = o_.movers[m];
      if (!o_.varies->placed_at(mv.node, ctx_.frame)) continue;  // what the epochs leave in (their cap)
      // Placed when its rank's or its order's step ran (D6's settled steps).
      Clock::Placed& pl = clock.movers[m];
      if (pl.dirty) {
        const EvaluatedNode& n = node(sc, mv.node);
        std::tie(pl.z, pl.rank) = eval::Beside::key(n);
        const eval::Ordered* by = prep(mv.node).ordered;
        pl.table = o_.mover_tables[mv.places + (by ? by->pick(n[P::Order][0]) : 0)];
        pl.dirty = false;
        ++counts.movers_placed;
        if (pl.table == Impl::kNoTable) continue;
        const Impl::Table& table = o_.tables[pl.table];
        const auto first = o_.siblings.begin() + table.begin, last = o_.siblings.begin() + table.end;
        const auto below = std::partition_point(first, last, [&](const Impl::Sibling& c) {
          ++counts.mover_comparisons;
          return std::tie(c.z, c.rank, c.node) < std::tie(pl.z, pl.rank, mv.node);
        });
        pl.gap = below == first ? table.first : std::prev(below)->after;
      }
      if (pl.table == Impl::kNoTable) continue;
      // Visibility through its ancestors, and through those of the list it stands in, is read again at every step: a
      // hidden one drops the mover whatever its place, and its kept place stands for when it shows again.
      const Impl::Table& table = o_.tables[pl.table];
      bool shown = table.under < 0 || node(sc, std::uint32_t(table.under)).visible;
      for (std::int32_t a = prep(mv.node).parent; shown && a >= 0; a = prep(std::uint32_t(a)).parent)
        shown = node(sc, std::uint32_t(a)).visible && !stands_apart(std::uint32_t(a));  // all of that is written in one
      if (!shown) continue;
      // Else the place kept from the scene's previous instant holds (D6's fast path with the settled rank): neither
      // step ran, so its values are those placed by, and the lists it was placed among are fixed at open.
      out.push_back({table.segment, pl.gap, pl.z, pl.rank, mv.node, m});
    }
  std::sort(out.begin(), out.end(), [&](const Insert& a, const Insert& b) {
    ++counts.mover_comparisons;
    return std::tie(a.segment, a.gap.order, a.z, a.rank, a.node) < std::tie(b.segment, b.gap.order, b.z, b.rank, b.node);
  });
  if (counts.movers_placed == placed) ++counts.overlay_steps_settled;
  return out;
}

template <class R>
std::shared_ptr<const eval::EvaluatedPath> Writer::drawn_once(const R& r, const curve::Affine& map,
                                                              eval::Bounds* bounds,
                                                              const std::optional<ir::Hash>& identity,
                                                              const std::vector<eval::CutSeam>** seams) {
  const EvaluatedNode& n = r.n;
  const std::uint32_t i = r.i;
  // Cut once within the frame while the path, local bounds, world, box and the draw's scene map
  // (eval::draw_scene_map, which the clip's weld reads) hold from one shutter step to the next (the
  // cut holds the path it was cut from). The evaluator's switch to cut
  // at every step (set_clip_reuse) gives the same bytes; N1 always reuses. The cut's bounds and
  // seams (clip_curve's, through drawn_path: what K5.d's decision reads) are kept beside it, so a
  // plot cut to the view is not scanned again for them (D11). Across frames, the cut memo: keyed by
  // the path's value and exactly what drawn_path reads besides it (the world, the local bounds, the
  // box's half extents, the scene map), by their bits.
  static const std::vector<eval::CutSeam> kNoSeams;  // a path drawn as it is has none
  if (!prep(i).clipped(n)) {
    if (seams) *seams = &kNoSeams;
    return drawn_path(e_, r, map, bounds, nullptr, Reader::W4);
  }
  Cut& c = cuts_[i];
  const std::array<double, 2> half = drawn_half_extents(e_, r, Reader::W4);
  const eval::Mat4& w = world(r, Reader::W4);
  if (!(c.drawn && c.source == n.geometry.path && same_bits(c.world, w) &&
        same_bits(c.local_bounds, n.local_bounds) && same_bits(c.half, half) && same_bits(c.map, map))) {
    c = {n.geometry.path, w, n.local_bounds, half, map, nullptr, {}, {}};
    Memo<CutEntry>* memo = identity && ctx_.memos && ctx_.memos->cut.on() ? &ctx_.memos->cut : nullptr;
    ir::Hash key{};
    if (memo) {
      Encoder h("palladion.scene.memo.cut.v1");
      h.hash(*identity)
          .raw(w.data(), sizeof(eval::Mat4))
          .raw(n.local_bounds.min.data(), sizeof(double) * 3)
          .raw(n.local_bounds.max.data(), sizeof(double) * 3)
          .raw(half.data(), sizeof half)
          .raw(&map, sizeof map);
      key = h.done();
      if (const CutEntry* hit = memo->find(key)) {
        if (ctx_.check) {  // made again without the memo, and compared by its bits (the seams field by field)
          eval::Bounds b;
          std::vector<eval::CutSeam> again_seams;
          const auto again = drawn_path(e_, r, map, &b, &again_seams, Reader::W4);
          const bool same = !again == !hit->drawn && same_bits(b, hit->bounds) &&
                            eval::same_seams(again_seams, hit->seams) &&
                            (!again || (again->complete == hit->drawn->complete && again->verbs == hit->drawn->verbs &&
                                        same_bits_span(again->points, hit->drawn->points)));
          if (!same) memo_defect(ctx_, "cut", i);
        }
        c.drawn = hit->drawn;
        c.bounds = hit->bounds;
        c.seams = hit->seams;  // a copy: the memo's entry is not referenced past the lookup
        if (bounds) *bounds = c.bounds;
        if (seams) *seams = &c.seams;
        return c.drawn;
      }
    }
    c.drawn = drawn_path(e_, r, map, &c.bounds, &c.seams, Reader::W4);
    ++ctx_.counts->curves_cut;
    if (memo) {
      const std::size_t bytes = sizeof(CutEntry) +
                                (c.drawn ? c.drawn->verbs.size() + c.drawn->points.size() * sizeof(double) : 0) +
                                c.seams.size() * sizeof(eval::CutSeam);
      memo->put(key, CutEntry{c.drawn, c.bounds, c.seams}, bytes);
    }
  }
  if (bounds) *bounds = c.bounds;
  if (seams) *seams = &c.seams;
  return c.drawn;
}

std::optional<ir::Hash> Writer::source_identity(std::uint32_t i, std::size_t k) const {
  // As geometry() keys the narrowing: a frame's scene, outside the oracle, the memos on.
  if (k >= scenes_.size() || ctx_.oracle || !ctx_.memos) return std::nullopt;
  if (o_.constant_geometry[i]) return constant_identity(i);
  const std::int32_t g = o_.geometry_slot[i];
  if (g >= 0 && ctx_.clock && std::size_t(g) < ctx_.clock->identity.size())
    if (const ir::Hash& id = identity_of(g, k); !id.is_zero()) return id;
  return std::nullopt;
}

const ir::Hash& Writer::identity_of(std::int32_t g, std::size_t k) const {
  Clock& clock = *ctx_.clock;
  ir::Hash& id = clock.identity[std::size_t(g)];
  // A path the gate ran past while its step kept running has no key; once it holds, its key is made from the
  // scene's instant: the step did not run since, so what it read then it reads now (D3), and a run here would
  // write that path.
  if (id.is_zero() && std::size_t(g) < clock.unkeyed_step.size() && clock.unkeyed_step[std::size_t(g)] &&
      clock.unkeyed_at[std::size_t(g)] != clock.advance && k < scenes_.size()) {
    const eval::EvalStep& step = e_.order[clock.unkeyed_step[std::size_t(g)] - 1];
    const Scene its = e_.seen_by(*scenes_[k], step.node);
    if (!step.reads.empty()) e_.take_reads(step, its, e_.activation_at(*scenes_[k], step.node, {}));
    id = geometry_key(o_, its, step);
    clock.unkeyed_step[std::size_t(g)] = 0;
  }
  return id;
}

bool Writer::drawn_inline(std::uint32_t i) const {
  return !inline_.empty() && std::binary_search(inline_.begin(), inline_.end(), i);
}

template <class R>
std::optional<GeometryRef> Writer::geometry(const R& r, std::size_t k, const curve::Affine& map) {
  const EvaluatedNode& n = r.n;
  const std::uint32_t i = r.i;
  const bool overlay = k < scenes_.size();  // a frame's scene: the memos and the constant slots serve it
  Memos* memos = overlay ? ctx_.memos : nullptr;
  if (n.geometry.kind == NodeGeometry::Kind::PathResource) {
    if (!drawn_inline(i)) return GeometryRef::resource(n.geometry.resource);
    // Another step of the frame draws it cut: inline here too.
    const std::shared_ptr<const eval::EvaluatedPath>& source = prep(i).ops_source_at(n);
    if (!source) return std::nullopt;
    if (memos && memos->narrow.on()) return narrowed(r, resource_identity(n.geometry.resource), false, map);
    return generated(*source);
  }
  if (n.geometry.kind == NodeGeometry::Kind::Trail) {
    // C3 V7's trail (Realizer::geometry): shown whole, its polyline's hash as a resource; else the
    // range materialised, generated. No range: no draw. Neither memo nor constant slot serves it.
    const std::optional<eval::TrailRange> range = eval::held_range(*prep(i).trail, n.geometry);
    if (!range) return std::nullopt;
    if (range->whole()) return GeometryRef::resource(range->resource);
    return generated_at(k, *eval::materialise_trail(*range));
  }
  if (n.geometry.kind != NodeGeometry::Kind::Path || !n.geometry.path) return std::nullopt;
  const bool clipped = prep(i).clipped(n);  // a plot cut to the view
  if (overlay && !ctx_.oracle && o_.constant_geometry[i]) {
    if (!clipped) return constant_geometry(r).ref;
    if (memos && memos->narrow.on()) return narrowed(r, constant_identity(i), true, map);
  } else if (memos && memos->narrow.on()) {
    const std::int32_t g = o_.geometry_slot[i];
    if (g >= 0 && ctx_.clock && std::size_t(g) < ctx_.clock->identity.size())
      if (const ir::Hash& id = identity_of(g, k); !id.is_zero()) return narrowed(r, id, clipped, map);
  }
  const std::shared_ptr<const eval::EvaluatedPath> drawn = drawn_once(r, map, nullptr, source_identity(i, k));
  if (!drawn) return std::nullopt;
  return generated_at(k, *drawn);
}

template <class R>
std::optional<GeometryRef> Writer::narrowed(const R& r, const ir::Hash& identity, bool clipped,
                                            const curve::Affine& map) {
  const EvaluatedNode& n = r.n;
  const std::uint32_t i = r.i;
  // The narrowing to float32, with the cut to the view where the writer cuts (drawn_path): keyed by
  // the source's identity (the geometry memo's key of the step that made it, a constant node's, or a
  // resource's hash) and, for a cut, everything drawn_path reads besides the path: the world, the
  // local bounds, the box's half extents and the draw's scene map (the clip's weld), by their bits.
  Encoder h("palladion.scene.memo.narrow.v1");
  h.hash(identity).u8(clipped ? 1 : 0);
  if (clipped) {
    const std::array<double, 2> half = drawn_half_extents(e_, r, Reader::W4);
    h.raw(world(r, Reader::W4).data(), sizeof(eval::Mat4))
        .raw(n.local_bounds.min.data(), sizeof(double) * 3)
        .raw(n.local_bounds.max.data(), sizeof(double) * 3)
        .raw(half.data(), sizeof half)
        .raw(&map, sizeof map);
  }
  const ir::Hash key = h.done();
  auto make = [&]() -> std::optional<GeometryRef> {
    std::shared_ptr<const eval::EvaluatedPath> drawn =
        n.geometry.kind == NodeGeometry::Kind::PathResource ? prep(i).ops_source_at(n) : drawn_once(r, map, nullptr, identity);
    if (!drawn) return std::nullopt;
    return generated(*drawn);
  };
  Memo<std::optional<GeometryRef>>& memo = ctx_.memos->narrow;
  if (const auto* hit = memo.find(key)) {
    if (ctx_.check && !same_geometry(*hit, make())) memo_defect(ctx_, "narrowing", i);
    return *hit;
  }
  std::optional<GeometryRef> out = make();
  memo.put(key, out, bytes_of(out));
  return out;
}

template <class R>
bool Writer::weld_placed_apart(const R& r, std::size_t k, const Scene& sc, const eval::Mat4& relative,
                               const curve::Affine& map) {
  // The transform every consumer takes (the step's header, header_of, times the placement), and the
  // one the guard imaged the chords through, compared by their float32 bits at each step the plot is
  // written: a clipped plot is written again whenever its header or a local below the group moves
  // (still_holds), and past the switch it is re-based, which writes exactly the guard's transform.
  // D19: the plot is a clipped curve, a read node under the group (W4), and the group's world and
  // stroke scale are the header's (W8).
  const auto g = ref<R::carried>(sc, e_.view_group);
  Draw2 d;
  d.place = Place::InView;
  d.placement = eval::affine2(relative);
  const Affine2 composed =
      composed_transform(d, OverlayHeader{eval::affine2(world(g, Reader::W8)), stroke_scale(g, Reader::W8)});
  const curve::Affine w = eval::narrowed_transform(world(r, Reader::W4));
  const Affine2 guarded{w.a, w.b, w.c, w.d, w.e, w.f};
  if (same_bits(composed, guarded)) return false;
  const std::vector<eval::CutSeam>* seams = nullptr;  // the frame's cut, reused (rebased_draws made it)
  drawn_once(r, map, nullptr, source_identity(r.i, k), &seams);
  return !seams->empty();
}

template <class R>
const ConstantGeometry& Writer::constant_geometry(const R& r) {
  const EvaluatedNode& n = r.n;
  Slot<ConstantGeometry>& slot = ctx_.resident->geometry[r.i];
  if (const ConstantGeometry* g = slot.get()) {
    ++ctx_.counts->resident_reads;
    return *g;
  }
  auto made = std::make_unique<ConstantGeometry>();
  made->ref = generated(*n.geometry.path);
  const std::uint64_t paths = made->ref ? 1 : 0;
  return realize(slot, std::move(made), 0, paths);
}

template <class T>
const T& Writer::realize(Slot<T>& slot, std::unique_ptr<T> made, std::uint64_t draws, std::uint64_t paths) {
  bool won = false;
  const T* out = slot.publish(std::move(made), won);
  Resident& r = *ctx_.resident;
  if (won) {
    r.made.fetch_add(1, std::memory_order_relaxed);
    r.draws.fetch_add(draws, std::memory_order_relaxed);
    r.paths.fetch_add(paths, std::memory_order_relaxed);
    o_.slots_made.fetch_add(1, std::memory_order_relaxed);
    o_.slots_draws.fetch_add(draws, std::memory_order_relaxed);
    o_.slots_paths.fetch_add(paths, std::memory_order_relaxed);
  } else {
    r.dropped.fetch_add(1, std::memory_order_relaxed);
    o_.slots_dropped.fetch_add(1, std::memory_order_relaxed);
  }
  return *out;
}

const NodeRecords& Writer::resident_records(std::uint32_t i) {
  Slot<NodeRecords>& slot = ctx_.resident->records[i];
  if (const NodeRecords* r = slot.get()) {
    ++ctx_.counts->resident_reads;
    return *r;
  }
  // From the shared resident scene, read only: its scene map was made at open.
  auto made = std::make_unique<NodeRecords>();
  const Scene& rs = *ctx_.resident_view;
  const std::size_t u = unresolved_.size();
  if (inexact_resident(i)) {  // D19: the plain form's draws (its form is its run form's)
    PlainForm pf;
    draws(at(rs, i), rs.time, made->draws, &rs, kResident, nullptr, &pf);
    if (ctx_.check) {
      PlainForm f;
      make_form(i, f);
      if (f.per_step != pf.per_step || f.switches != pf.switches || !same_bits(f.q, pf.q) ||
          f.has_below != pf.has_below || !same_bits(f.below, pf.below))
        known_differs(i, kResident, "plain form, made without its draws,");
    }
  } else {  // its world is exact
    draws(ExactRef{node(rs, i), i}, rs.time, made->draws, &rs, kResident);
  }
  made->unresolved = unresolved_.size() > u;
  unresolved_.resize(u);
  made->finite = finite_draws(made->draws);
  made->in_view = std::any_of(made->draws.begin(), made->draws.end(), [](const Draw2& d) { return d.place == Place::InView; });
  std::uint64_t paths = 0;
  for (const Draw2& d : made->draws) paths += d.geometry.path ? 1 : 0;
  const std::uint64_t count = made->draws.size();
  return realize(slot, std::move(made), count, paths);
}

void Writer::make_form(std::uint32_t i, PlainForm& out) {
  // draws() up to the form: what decides it per step, without the geometry, its narrowing or any
  // record (form_only_), so nothing of the draws' own state (unresolved_) is touched.
  const Scene& rs = *ctx_.resident_view;
  std::vector<Draw2> none;
  form_only_ = true;
  draws(at(rs, i), rs.time, none, &rs, kResident, nullptr, &out);
  form_only_ = false;
  ++ctx_.counts->plain_forms_made;
}

const RunForm& Writer::resident_run_form(std::uint32_t run) {
  Slot<RunForm>& slot = ctx_.resident->run_forms[run];
  if (const RunForm* f = slot.get()) return *f;
  auto made = std::make_unique<RunForm>();
  for (std::uint32_t at = o_.run_starts[run]; at < o_.run_starts[run + 1]; ++at) {
    const std::uint32_t i = o_.run_nodes[at];
    if (!inexact_resident(i)) continue;
    const std::uint32_t x = at - o_.run_starts[run], idx = std::uint32_t(made->inexact.size());
    made->inexact.push_back(x);
    PlainForm& pf = made->forms.emplace_back();
    make_form(i, pf);
    if (pf.per_step) {
      made->per_step.push_back(idx);
    } else if (pf.switches) {
      auto& st = made->stretches;
      if (st.empty() || x >= st.back().from + kStretch) st.push_back({x, x, idx, idx, {}});
      st.back().to = x + 1;
      st.back().last = idx + 1;
      for (std::size_t j = 0; j < 4; ++j) {  // a NaN is kept: it never certifies
        double& m = st.back().q[j];
        const double v = pf.q[j];
        m = std::isnan(m) || std::isnan(v) ? std::numeric_limits<double>::quiet_NaN() : std::max(m, v);
      }
    }
  }
  bool won = false;
  const RunForm* out = slot.publish(std::move(made), won);
  if (won) ctx_.resident->forms_made.fetch_add(1, std::memory_order_relaxed);
  return *out;
}

const RunRecords& Writer::resident_run(std::uint32_t run) {
  Slot<RunRecords>& slot = ctx_.resident->runs[run];
  if (const RunRecords* r = slot.get()) {
    ++ctx_.counts->resident_reads;
    return *r;
  }
  auto made = std::make_unique<RunRecords>();
  for (std::uint32_t at = o_.run_starts[run]; at < o_.run_starts[run + 1]; ++at) {
    const NodeRecords& r = resident_records(o_.run_nodes[at]);
    if (r.unresolved) made->unresolved.push_back(at - o_.run_starts[run]);
    made->finite = made->finite && r.finite;
    for (const Draw2& d : r.draws) made->draws.push_back(&d);
    made->ends.push_back(std::uint32_t(made->draws.size()));
    made->view_ends.push_back((made->view_ends.empty() ? 0 : made->view_ends.back()) + (r.in_view ? 1 : 0));
  }
  return realize(slot, std::move(made), 0, 0);  // its records are counted in their nodes' slots
}

const ResidentOverlay& Writer::resident_overlay() {
  Slot<ResidentOverlay>& slot = ctx_.resident->overlay;
  if (const ResidentOverlay* r = slot.get()) {
    ++ctx_.counts->resident_reads;
    return *r;
  }
  // Every visible node's resident records in the static paint order, at the resident instant
  // (nothing of the overlay varies, visibility included).
  auto made = std::make_unique<ResidentOverlay>();
  std::vector<const Draw2*> draws;
  eval::GroupRuns runs(e_, beside_in_groups(*ctx_.resident_view));
  const auto& list = o_.paint_list;
  for (std::size_t k = 0; k < list.size();) {
    const std::uint32_t i = list[k].node;
    if (!o_.resident.nodes[i].visible) {  // the resident scene, whole
      k = list[k].end;
      continue;
    }
    ++k;
    const eval::NodePrep& p = prep(i);
    if (!p.paints_2d() || p.embedding != S::Embedding::Screen) continue;
    const NodeRecords& r = resident_records(i);
    if (r.unresolved) made->unresolved.push_back(i);
    made->finite = made->finite && r.finite;
    made->in_view = made->in_view || r.in_view;
    for (const Draw2& d : r.draws) draws.push_back(&d);
    if (!e_.grouped.empty()) runs.add(e_.group_of[i], std::uint32_t(r.draws.size()));
  }
  auto step = make_overlay_step(std::move(draws), {}, std::nullopt);  // its draws live in the generation that owns it
  if (!e_.grouped.empty())
    if (auto groups = groups_of(runs, *ctx_.resident_view); !groups.empty()) step = with_groups(std::move(step), std::move(groups));
  made->step = *step;
  return realize(slot, std::move(made), 0, 0);
}

template <class R>
void Writer::lattice(const R& r, std::vector<Draw2>& out, const Scene* scene, std::size_t k) {
  const EvaluatedNode& n = r.n;
  const std::uint32_t i = r.i;
  if (!scene) return;  // a card's draws: preparation refuses a lattice on a card
  std::vector<std::uint32_t> chain;
  for (std::int32_t x = std::int32_t(i); x >= 0; x = prep(std::uint32_t(x)).parent) chain.push_back(std::uint32_t(x));
  double scale = 1;
  for (auto it = chain.rbegin(); it != chain.rend(); ++it)
    if (*it != e_.view_group) scale *= node(*scene, *it)[P::StrokeScale][0];
  const double width = n[P::StrokeWidth][0] * scale;
  const double alpha = n[P::StrokeOpacity][0];
  if (!eval::stroke_shows(width, alpha)) return;
  double z = 1;
  if (e_.view_group != eval::kWorldFrame) {
    const eval::Mat4& v = detail::world(ref<R::carried>(*scene, e_.view_group), Reader::W5);
    z = std::hypot(v[0], v[1]);
  }
  const eval::Mat4& world = detail::world(r, Reader::W5);
  const std::array<double, 2> q0 = anchor(world);
  std::optional<std::array<double, 6>> to_scene;
  if (prep(i).in_view) to_scene = eval::affine2(view_map(*scene, i, k));
  // The lines for this view: a generator of the node's constants, its world and the zoom (the
  // frame's size is the scene's), each re-based about the anchor of its world and narrowed.
  auto make = [&] {
    std::vector<LatticeLine> lines;
    for (const eval::LatticeDraw& ld : eval::lattice_draws(*prep(i).lattice, world, z, e_.frame_size))
      lines.push_back({ld.weight, generated(rebase(ld.path, q0))});
    return lines;
  };
  std::vector<LatticeLine> own;
  const std::vector<LatticeLine>* lines = &own;
  Memos* memos = k < scenes_.size() ? ctx_.memos : nullptr;
  if (memos && memos->lattice.on()) {
    const ir::Hash key =
        Encoder("palladion.scene.memo.lattice.v1").u32(i).raw(world.data(), sizeof(eval::Mat4)).raw(&z, sizeof z).done();
    if (const auto* hit = memos->lattice.find(key)) {
      if (ctx_.check) {
        const std::vector<LatticeLine> again = make();
        bool same = again.size() == hit->size();
        for (std::size_t x = 0; same && x < again.size(); ++x)
          same = same_bits(again[x].weight, (*hit)[x].weight) && same_geometry(again[x].geometry, (*hit)[x].geometry);
        if (!same) memo_defect(ctx_, "lattice", i);
      }
      lines = hit;
    } else {
      own = make();
      std::size_t bytes = 0;
      for (const LatticeLine& l : own) bytes += bytes_of(l.geometry);
      memos->lattice.put(key, own, bytes);
    }
  } else {
    own = make();
  }
  for (const LatticeLine& line : *lines) {
    const double w = width * line.weight, a = alpha * line.weight;
    if (!eval::stroke_shows(w, a)) continue;
    if (!line.geometry) continue;
    Draw2 d;
    d.entity = prep(i).entity;
    d.geometry = *line.geometry;
    d.place = placement_of(i, scene);
    d.transform = affine2f(rebased(eval::affine2(world), q0));
    if (to_scene) d.scene_map = affine2f(rebased(*to_scene, q0));
    d.paint = PaintKind::Solid;
    d.color = held(n[P::StrokeColor], clamp01(a));
    d.blend = prep(i).draw_blend();
    d.opacity = f32(clamp01(n.within));
    d.brightness = f32(e_.overlay_light(n.brightness, e_.fixed(d.entity)));
    d.fill_rule = S::FillRule::NonZero;  // a stroke is filled non-zero (snapshot.fbs)
    d.stroke = stroke_of(f32(w), prep(i));
    out.push_back(std::move(d));
  }
}

/// The list as the draws of the frames before hold it, where one does: draws of one list hold one.
std::shared_ptr<const StopList> Writer::kept_list(std::shared_ptr<const StopList> list) {
  if (stop_lists_.size() > 1024) stop_lists_.clear();
  auto& kept = stop_lists_[list->hash];
  if (auto held = kept.lock()) return held;
  kept = list;
  return list;
}

/// The drawing at rest that a paint lies on, its corners in the draw's geometry: re-based about `q0` before they are
/// narrowed, as the geometry is.
template <class Paint>
std::shared_ptr<const Rest> Writer::at_rest(const Paint& g, const std::array<double, 2>* q0) {
  const auto made = [&](const std::array<double, 2>& about) {
    const std::vector<double>& xy = g.corners->points;
    std::vector<Vec2> corners(xy.size() / 2);
    for (std::size_t k = 0; k < corners.size(); ++k) corners[k] = {f32(xy[2 * k] - about[0]), f32(xy[2 * k + 1] - about[1])};
    return make_rest(o_.nets.at(g.net), std::move(corners));
  };
  if (q0) return made(*q0);
  auto& [held, rest] = rests_[g.corners.get()];
  if (!rest) rest = made({0, 0}), held = g.corners;
  return rest;
}

/// What `d` paints with, a draw of node `n` with this colour property and alpha, and how it blends; false where its
/// gradient paints nothing. `q0`: the point its geometry is re-based about, as its maps are.
bool Writer::painted(Draw2& d, const EvaluatedNode& n, std::uint32_t i, P color, float alpha,
                     const std::array<double, 2>* q0, double light, LightOf light_of) {
  if (!coloured(d, n, i, color, alpha, q0, light, light_of)) return false;
  if (color == P::FillColor && n.paints && n.paints->edge && prep(i).part != S::Part::Clip) edged(d, *n.paints->edge, q0);
  return true;
}

namespace {
/// An image's pixels, y down from its first corner, to its unit square, y up; then its place.
template <class Size>
Affine2d of_pixels(const Affine2d& m, const std::array<Size, 2>& size) {
  const double w = 1.0 / size[0], h = 1.0 / size[1];
  return {m[0] * w, m[1] * w, -m[2] * h, -m[3] * h, m[2] + m[4], m[3] + m[5]};
}
/// `q0`: the point that what it lies in is re-based about.
Grain grain_of(const eval::EvaluatedPaint::Grain& g, const std::array<double, 2>* q0) {
  if (!(g.strength > 0)) return {};
  Affine2d place = of_pixels(g.place, g.size);
  if (q0) place[4] -= (*q0)[0], place[5] -= (*q0)[1];
  return make_grain({g.image, place, g.wrap_u, g.wrap_v, g.strength, {}});
}
}  // namespace

std::shared_ptr<const StopList> Writer::stops_of(const std::vector<eval::EvaluatedPaint::Stop>& from, S::Interpolation interpolation, bool premultiplied) {
  std::vector<GradientStop> stops;
  stops.reserve(from.size());
  for (const auto& s : from)
    stops.push_back({f32(s.place), {f32(s.color[0]), f32(s.color[1]), f32(s.color[2]), f32(s.color[3])}});
  return kept_list(make_stop_list(std::move(stops), interpolation, premultiplied));
}

/// The edge of `d`, a fill whose paint is there: what its places and its grain lie in is re-based as the geometry is.
void Writer::edged(Draw2& d, const eval::EvaluatedEdge& from, const std::array<double, 2>* q0) {
  EdgeUse e;
  e.softness = from.softness;
  for (const auto& p : from.places) e.places.push_back({p.at, p.share});
  if (!from.stops.empty()) e.stops = stops_of(from.stops, from.interpolation, from.premultiplied), e.from = from.from, e.to = from.to;
  if (from.grain.strength > 0 && from.net && !d.rest) d.rest = at_rest(from, q0);
  e.grain = grain_of(from.grain, d.rest ? nullptr : q0);
  if (q0)
    for (EdgePlace& p : e.places) p.at[0] -= (*q0)[0], p.at[1] -= (*q0)[1];
  d.edge = make_edge(std::move(e));
}

/// The call of Shader node `shader`, by the values that `n`, node `p`, has of what it wears.
std::shared_ptr<const ShaderCall> Writer::worn(const EvaluatedNode& n, const eval::NodePrep& p, std::uint32_t shader, const Stated& stated) const {
  return material_at(*o_.shaders, shader, [&](std::uint32_t v, S::PropertyId, std::uint32_t x) {
    return n.paints->shader[p.value_at(v)][x];
  }, [&](std::uint32_t f) { return view_of(f); }, stated);
}

namespace {
constexpr std::array<double, 4> kBlack{0, 0, 0, 1};  // where what covers counts alone, and not its colour (Writer::black_)
}

bool Writer::coloured(Draw2& d, const EvaluatedNode& n, std::uint32_t i, P color, float alpha,
                      const std::array<double, 2>* q0, double light, LightOf light_of) {
  d.blend = prep(i).draw_blend();
  if (prep(i).part == S::Part::Clip) {  // its paint shows nowhere, so it is always the same one
    d.color = {0, 0, 0, 1};
    return true;
  }
  const std::optional<eval::EvaluatedPaint>* use =
      n.paints ? (color == P::FillColor ? &n.paints->fill : &n.paints->stroke) : nullptr;
  // A blurred picture has the light of its source too; a tinted one, as a glow, that of whoever shows it alone
  // (EvaluatedPaint::brightness is 1).
  if (use && *use && (*use)->kind == eval::EvaluatedPaint::Kind::Soft) light *= (*use)->brightness;
  d.brightness = black_ ? 1 : f32(light_of == LightOf::World ? light : light_of == LightOf::Picture ? clamp01(light) : e_.overlay_light(light, e_.fixed(prep(i).entity)));
  const std::array<double, 4>& own = black_ ? kBlack : n[color];
  if (!use || !*use) {
    if (e_.colourless && no_colour(n[color])) return false;
    d.color = held(own, alpha);
    return true;
  }
  return painted_by(d, **use, n, own, i, alpha, q0);
}

/// The same by the paint `g`, `own` being the colour that a tinted one takes.
bool Writer::painted_by(Draw2& d, const eval::EvaluatedPaint& g, const EvaluatedNode& n, const std::array<double, 4>& own, std::uint32_t i,
                        float alpha, const std::array<double, 2>* q0) {
  using K = eval::EvaluatedPaint::Kind;
  if (g.kind == K::None) return false;
  if (g.kind == K::Solid) {  // its own alpha and the node's, multiplied as the snapshot's writer does
    const std::array<double, 4>& c = black_ ? kBlack : g.color;
    d.color = {f32(c[0]), f32(c[1]), f32(c[2]), f32(g.color[3] * alpha)};
    return true;
  }
  // At rest the paint's places stand, and the net is re-based in their stead.
  const std::array<double, 2>* const posed = q0;
  if (g.net) {
    if (g.kind != K::Soft) d.rest = at_rest(g, q0);
    q0 = nullptr;
  }
  if (g.kind == K::Soft || g.kind == K::Image) {
    Affine2d place = g.place;
    if (q0) place[4] -= (*q0)[0], place[5] -= (*q0)[1];
    if (g.kind == K::Soft) {
      blurred(d, i, g, place, own, alpha, *picture_scene_);
      if (g.net) d.rest = at_rest(g, posed);  // paint_with replaces the previous paint, including its net
      return true;
    }
    auto use = std::make_shared<PictureUse>();
    Shown is = shown(g);
    use->image = is.picture, use->view = std::move(is.view);
    use->place = of_pixels(place, g.size);
    use->tinted = g.tinted;
    use->pixelated = g.pixelated;
    use->wrap_u = g.wrap_u, use->wrap_v = g.wrap_v;
    d.paint = PaintKind::Picture;
    d.color = g.tinted ? held(own, alpha) : Vec4{0, 0, 0, alpha};
    d.picture = std::move(use);
    return true;
  }
  if (g.kind == K::Shader) {
    ShaderUse u{worn(n, e_.nodes[i], g.source), g.place, g.box, {}};
    if (q0)
      for (std::size_t k = 0; k < 2; ++k) u.place[4 + k] -= (*q0)[k], u.box[k] -= (*q0)[k], u.box[2 + k] -= (*q0)[k];
    d.paint = PaintKind::Shader;
    d.color = {0, 0, 0, alpha};
    d.shader = make_shader_use(std::move(u));
    return true;
  }
  if (g.kind == K::Form) {
    using Shape = FormPiece::Shape;
    const eval::EvaluatedPaint::Form& from = *g.form;
    if (covers_) {
      const std::array<double, 4>& c = black_ ? kBlack : g.color;
      if (from.base) return painted_by(d, *from.base, n, c, i, f32(g.color[3] * alpha), from.base_at_rest ? nullptr : posed);
      d.color = {f32(c[0]), f32(c[1]), f32(c[2]), f32(g.color[3] * alpha)};
      return true;
    }
    const std::vector<double>& marks = from.marks->points;
    const auto mark_of = [](const std::vector<double>& of, std::size_t m) { return std::array{of[4 * m], of[4 * m + 1], of[4 * m + 2], of[4 * m + 3]}; };
    std::vector<FormPiece> pieces;
    for (const auto& q : *from.pieces) {
      if (!q.there(marks)) continue;
      const auto mark = [&](std::uint32_t m) { return mark_of(marks, m); };
      FormPiece p;
      p.shape = static_cast<Shape>(q.shape);
      p.from = p.to = mark(q.from), p.flat = q.flat;
      if (p.shape == Shape::Capsule || p.shape == Shape::Plane) p.to = mark(q.to);
      if (p.shape == Shape::Picture) {
        p.from = p.to = {0, 0, p.from[2], 0};
        p.picture = q.picture, p.channel = q.channel, p.place = q.place, p.width = q.width, p.height = q.height, p.low = q.low, p.high = q.high;
      }
      pieces.push_back(p);
    }
    FormUse f;
    f.form = scene::make_form(from.melt, std::move(pieces));
    f.place = g.place;
    f.wide_gain = from.wide_gain;
    if (!direct_ && from.wide != eval::kNone) f.wide = wide_use(from.wide, i, g.place, from.standing, *picture_scene_);
    f.base = {f32(g.color[0]), f32(g.color[1]), f32(g.color[2]), f32(g.color[3])};
    std::vector<std::uint32_t> lamps;  // of each of those lights
    for (const auto& l : from.lights)
      if (!l.stops.empty() && l.gain > l.cut)  // the rest are nowhere
        f.lights.push_back({stops_of(l.stops, l.interpolation, l.premultiplied), l.from, l.to, l.far, l.add, l.lamp, l.at, l.softness, l.gain, l.cut, l.far ? 0 : l.reach, l.rim_from, l.rim_to, l.grain,
                            l.on_base, l.factor, l.sheen, l.shadowed}), lamps.push_back(l.node);
    if (from.base) {
      Draw2 under;
      if (!painted_by(under, *from.base, n, g.color, i, f.base[3], from.base_at_rest ? nullptr : posed)) under.color = {};
      f.surface = std::make_shared<const FormSurface>(FormSurface{under.paint, under.color, under.gradient, under.picture, under.field, under.shader, from.base_at_rest && under.paint != PaintKind::Solid});
      f.base = {}, f.shade = from.shade, f.shade_sheen = from.shade_sheen;
    }
    const bool shaded = std::ranges::any_of(f.lights, [](const FormLight& l) { return l.shadowed > 0; });
    const auto which = [&](std::uint32_t lamp) { return std::int32_t(std::ranges::find(lamps, lamp) - lamps.begin()); };
    for (const auto& c : from.casters) {
      const std::int32_t lamp = c.lamp == eval::EvaluatedPaint::kNone ? -1 : which(c.lamp);
      if (((lamp < 0 || c.shadow) && !shaded) || lamp == std::int32_t(lamps.size())) continue;
      if (c.picture) {
        Draw2 by;
        if (!painted_by(by, *c.picture, n, kBlack, i, 1, nullptr) || !by.picture) continue;
        FormCaster caster{nullptr, c.place, c.rise, c.alpha, by.picture, c.lies, c.far, c.inverse, lamp, c.over_all, c.stands, {}, c.shadow};
        caster.softer.reserve(c.softer.size());
        for (const auto& level : c.softer) {
          auto blur = std::make_shared<PictureUse>(*by.picture);
          blur->place = level->place;
          blur->soft = with_blur(*by.picture->soft, level->sigma, level->interpolation);
          caster.softer.push_back(std::move(blur));
        }
        f.casters.push_back(std::move(caster));
        continue;
      }
      std::vector<FormPiece> bodies;
      for (const auto& q : *c.pieces)
        if (q.shape == S::FormShape::Capsule && q.there(c.marks->points))
          bodies.push_back({.from = mark_of(c.marks->points, q.from), .to = mark_of(c.marks->points, q.to), .flat = q.flat});
      if (!bodies.empty()) f.casters.push_back({scene::make_form(0, std::move(bodies)), c.place, c.rise, c.alpha});
    }
    if (std::ranges::all_of(f.casters, [](const FormCaster& c) { return c.lamp >= 0 && !c.shadow; }))
      for (FormLight& l : f.lights) l.shadowed = 0;
    if (std::ranges::any_of(f.casters, [](const FormCaster& c) { return c.lamp >= 0; }))
      for (std::size_t k = 0; k < lamps.size(); ++k) f.lights[k].which = std::uint32_t(which(lamps[k]));
    if (!f.casters.empty())
      f.shadow_reach = from.shadow_reach, f.shadow_softness = from.shadow_softness, f.shadow_lift = from.shadow_lift, f.shadow_spread = from.shadow_spread;
    if (!from.strokes.is_zero()) {
      f.strokes = from.strokes, f.strokes_place = of_pixels(from.strokes_place, from.strokes_size);
      f.strokes_u = from.strokes_u, f.strokes_v = from.strokes_v, f.stroke_reach = from.stroke_reach, f.stroke_share = from.stroke_share, f.torn = from.torn;
    }
    for (std::size_t k = 0; k < 2; ++k) {
      if (posed) f.place[4 + k] -= (*posed)[k];
      if (q0) f.strokes_place[4 + k] -= (*q0)[k];
    }
    d.paint = PaintKind::Form;
    d.color = {0, 0, 0, alpha};
    d.form = make_form_use(std::move(f));
    return true;
  }
  auto list = stops_of(g.stops, g.interpolation, g.premultiplied);
  if (g.kind == K::Field) {
    const eval::EvaluatedPaint::Field& from = g.field;
    FieldUse f;
    f.stops = std::move(list);
    f.from = from.from, f.to = from.to, f.width = from.width, f.height = from.height, f.offset = from.offset, f.softness = from.softness, f.keeps_width = from.keeps_width;
    f.place = g.place;
    for (const auto& s : from.sets) f.sets.push_back({s.picture, s.distance, s.softness, s.weight, s.low, s.high, s.softness_high});
    if (!from.grain.is_zero()) f.grain = from.grain, f.grain_u = from.grain_u, f.grain_v = from.grain_v, f.grain_place = of_pixels(from.grain_place, from.grain_size), f.grain_strength = from.grain_strength;
    if (q0)
      for (std::size_t k = 0; k < 2; ++k) f.place[4 + k] -= (*q0)[k], f.grain_place[4 + k] -= (*q0)[k];
    d.paint = PaintKind::Field;
    d.color = {0, 0, 0, alpha};
    d.field = make_field(std::move(f));
    return true;
  }
  auto out = std::make_shared<Gradient>();
  out->stops = std::move(list);
  out->spread = g.spread;
  out->place = g.place;
  if (q0) out->place[4] -= (*q0)[0], out->place[5] -= (*q0)[1];
  out->from = {g.from[0], g.from[1]};
  out->to = {g.to[0], g.to[1]};
  out->from_radius = g.from[2];
  out->to_radius = g.to[2];
  out->grain = grain_of(g.grain, q0);
  d.paint = g.kind == K::Radial ? PaintKind::Radial : PaintKind::Linear;
  d.color = {0, 0, 0, alpha};
  d.gradient = std::move(out);
  return true;
}

void Writer::blurred(Draw2& d, std::uint32_t i, const eval::EvaluatedPaint& g, const Affine2d& place, const std::array<double, 4>& color,
                     float alpha, const Scene& sc) {
  KeptPicture* kept = kept_picture(g);
  std::shared_ptr<const PictureContent> content = content_of(g, sc, kept);
  if (!content->loose.empty()) {
    if (content_loose_) content_loose_->insert(content_loose_->end(), content->loose.begin(), content->loose.end());
    else unresolved_.emplace_back(i, sc.time);
  }
  std::optional<Vec4> tint;
  if (g.tinted) tint = held(color, alpha);
  const float fade = g.tinted ? f32(g.alpha) : f32(alpha * g.alpha);
  if (!kept || kept->content != content) {  // the oracle's
    paint_with(d, make_soft_picture(std::move(content), g.sigma, g.interpolation, g.tinted, g.inverse, g.shades != eval::EvaluatedPaint::kNone, g.growth), place, tint, fade, g.inverse);
    return;
  }
  const auto same = [&](const KeptPicture::Blurred& b) {
    return b.sigma == g.sigma && b.growth == g.growth && b.light == g.interpolation && b.tinted == g.tinted && b.inverse == g.inverse;
  };
  auto it = std::find_if(kept->blurred.begin(), kept->blurred.end(), same);
  if (it == kept->blurred.end()) {
    if (kept->blurred.size() >= KeptPicture::kBlurred) kept->blurred.erase(kept->blurred.begin());
    kept->blurred.push_back(
        {g.sigma, g.growth, g.interpolation, g.tinted, g.inverse, make_soft_picture(content, g.sigma, g.interpolation, g.tinted, g.inverse, g.shades != eval::EvaluatedPaint::kNone, g.growth)});
    it = kept->blurred.end() - 1;
  }
  paint_with(d, it->paint, place, tint, fade, g.inverse);
}

void Writer::filled(Draw2&& d, const EvaluatedNode& n, std::vector<Draw2>& out) const {
  if (d.blend == S::BlendMode::Atop && d.picture && d.geometry.kind == GeometryRef::Kind::Whole) {
    KeptPicture* const kept = kept_picture(*n.paints->fill);
    std::optional<bool> once;
    const auto resource = [&](const ir::Hash& h) { return o_.evaluator->resource(h).value_or(std::span<const std::uint8_t>{}); };
    if (as_draws(d, resource, kept ? kept->apart : once, out)) return;
  }
  out.push_back(std::move(d));
}

void Writer::describe_view(Shown& s) const {
  auto frame = ctx_.view ? ctx_.view(s.node, s.frame) : nullptr;
  if (!frame) return;
  const auto& size = prep(s.node).footage->size;
  s.picture = frame->digest;
  s.view = std::make_shared<const ViewUse>(ViewUse{std::move(frame), {f32(size[0]), f32(size[1])}});
}

std::shared_ptr<const ViewUse> Writer::view_of(std::uint32_t node) const {
  const auto s = std::ranges::find(footage_, node, &Shown::node);
  if (s == footage_.end()) return nullptr;
  if (!s->view) describe_view(*s);
  return s->view;
}

void Writer::footage_moved() {
  if (!ctx_.clock) return;
  Clock& clock = *ctx_.clock;
  clock.footage.resize(footage_.size());
  bool counted = false;
  for (std::size_t f = 0; f < footage_.size(); ++f) {
    if (std::exchange(clock.footage[f], footage_[f].picture) == footage_[f].picture) continue;
    if (!std::exchange(counted, true)) ++clock.advance;  // after all that was written up to now
    for (const std::uint32_t slot : o_.footage[f].draws) clock.changed_at[slot] = clock.advance;
    for (const std::uint32_t slot : o_.footage[f].pictures) clock.content_at[slot] = clock.advance;
  }
}

void Writer::inline_moved() {
  if (!ctx_.clock || ctx_.clock->inlined == inline_) return;
  Clock& clock = *ctx_.clock;
  std::vector<std::uint32_t> other;
  std::ranges::set_symmetric_difference(clock.inlined, inline_, std::back_inserter(other));
  clock.inlined = inline_;
  bool counted = false;
  for (const std::uint32_t i : other)
    if (const std::int32_t over = prep(i).copied; over >= 0 && prep(std::uint32_t(over)).flat_copies())
      if (const std::int32_t slot = o_.draw_slot[std::size_t(over)]; slot >= 0) {
        if (!std::exchange(counted, true)) ++clock.advance;  // after all that was written up to now
        clock.changed_at[std::size_t(slot)] = clock.advance;
      }
}

namespace {
/// The node whose Content step says when what a picture is of is another.
std::uint32_t followed_at(const eval::EvaluatedPaint& g) { return g.shades == eval::EvaluatedPaint::kNone ? g.source : g.shades; }
}  // namespace

// Only called with a complete step. In particular the room's own picture can include a receiver,
// which has its ordinary FormLights here, but whose room is never entered from inside a picture.
std::shared_ptr<const WideUse> Writer::wide_use(std::uint32_t id, std::uint32_t user, const Affine2d& place,
                                                const std::array<double, 4>& standing, const Scene& frame) {
  const Scene own = e_.seen_by(frame, user);
  // seen_by changes only the clock and the reads. A picture needs all
  // its nodes at that instant, not the film's nodes with a different time.
  const auto view = [&]() -> Scene {
    if (own.reader == frame.state.domain) return frame;
    auto [it, fresh] = room_views_.try_emplace(std::pair{own.reader, own.time});
    if (fresh) it->second = e_.evaluate(own.time, e_.activation_at(frame, user, {}), own.reader);
    return it->second;
  };
  const Scene sc = view();
  const auto& comp = *e_.pkg->composition();
  const auto& w = *comp.nodes()->Get(id)->kind_as_WideLight();
  const auto at = [&](std::uint32_t i) -> const EvaluatedNode& { return node(sc, i); };
  // Compose the locals, not a world matrix which can be carried by the view group.
  const auto world_of = [&](std::int32_t i) {
    eval::Mat4 m = kIdentity;
    for (; i >= 0; i = prep(std::uint32_t(i)).parent) m = eval::multiply(e_.local_in(sc, std::uint32_t(i)), m);
    return m;
  };
  const auto m = eval::affine2(world_of(prep(id).parent));
  const double det = m[0] * m[3] - m[1] * m[2];
  if (!std::isfinite(det) || det == 0) return {};
  auto back = kIdentity;
  back[0] = m[3] / det, back[1] = -m[1] / det, back[4] = -m[2] / det, back[5] = m[0] / det;
  back[12] = (m[2] * m[5] - m[3] * m[4]) / det, back[13] = (m[1] * m[4] - m[0] * m[5]) / det;
  if (!std::ranges::all_of(back, [](double x) { return std::isfinite(x); })) return {};
  const auto into = [&](std::uint32_t i) { return eval::multiply(back, world_of(std::int32_t(i))); };
  auto& made = rooms_[{id, sc.reader, sc.time}];
  if (!made) {
    const auto& values = at(id).geometry.path->points;
    const auto value = [&](std::uint32_t k) { return std::isfinite(values[k]) ? std::max(0., values[k]) : 0.; };
    auto room = std::make_shared<WideRoom>();
    room->factor = value(w.factor()), room->closed = w.closed();
    const eval::Beside beside(e_.ordered, at);
    const auto* previous = std::exchange(picture_scene_, &sc);
    direct_ = true;
    const auto drawing = [&](WideSheet::Kind kind, std::uint32_t sheet, const auto& nodes, double strength,
                             const flatbuffers::Vector<std::uint32_t>* shares, const S::WideSurface* surface = nullptr) {
      const auto& marks = at(sheet).geometry.path->points;
      const auto& piece = *comp.nodes()->Get(sheet)->kind_as_Form()->pieces()->Get(0);
      WideSheet plane{kind};
      std::copy_n(marks.data() + 4 * piece.from(), 4, plane.sheet.data());
      std::copy_n(marks.data() + 4 * piece.to(), 16, plane.sheet.data() + 4);
      if (!std::ranges::all_of(plane.sheet, [](double x) { return std::isfinite(x); })) plane.sheet = {};
      plane.strength = strength;
      const eval::WideSelection selected(comp, nodes);
      // What is drawn only in a picture that one of them is painted with has a share of its own.
      std::vector<std::int32_t> inside;
      if (surface && surface->within() && surface->within()->size() > 0) inside = eval::WideSelection(comp, *surface->within()).of;
      const std::function<std::shared_ptr<const WideShares>(const Draw2&)> within = [&](const Draw2& d) -> std::shared_ptr<const WideShares> {
        if (!d.picture || !d.picture->soft || d.picture->tinted) return nullptr;
        const PictureContent& c = *d.picture->soft->content;
        if (c.by.size() != c.draws.size()) return nullptr;
        WideShares s;
        bool any = false;
        for (std::size_t k = 0; k < c.draws.size(); ++k) {
          const auto which = inside[c.by[k]];
          s.gives.push_back(which < 0 ? -1. : value(surface->within_gives()->Get(std::uint32_t(which))));
          s.within.push_back(within(c.draws[k]));
          any = any || which >= 0 || s.within.back();
        }
        return any ? std::make_shared<const WideShares>(std::move(s)) : nullptr;
      };
      eval::GroupRuns runs(e_, beside);
      std::vector<Draw2> draws;
      std::vector<eval::IncompleteDraw> loose;
      auto* before = std::exchange(content_loose_, &loose);
      eval::paint_in_order(e_.roots, beside, at,
          [&](std::uint32_t i) { return painted_below(i); },
          [&](std::uint32_t i) { return selected.of[i] == eval::WideSelection::skipped ? S::Part::Source :
                                     prep(i).part == S::Part::Source ? S::Part::Content : prep(i).part; },
          [&](std::uint32_t i) { return at(i).visible; },
          [&](std::uint32_t i) {
            const auto which = selected.of[i];
            if (which < eval::WideSelection::mask) return;
            const auto& n = at(i);
            const auto first = draws.size();
            // A carried view may leave the composed stroke scale stale. As in content_walk,
            // take the local factors instead; an ancestor of the room scales the room as a whole.
            double stroke = 1;
            for (auto m = std::int32_t(i); m >= 0 && m != prep(id).parent; m = prep(std::uint32_t(m)).parent)
              stroke *= at(std::uint32_t(m))[P::StrokeScale][0];
            const Passed from{into(i), prep(i).fades ? 1. : n.within, n.brightness, stroke};
            if (prep(i).flat_copies()) {
              // A copied receiver may be in the middle of its own shape walk.
              auto outer = std::exchange(shapes_, {});
              auto places = std::exchange(copied_places_, {});
              copies(i, {Place::Direct, from.place, {}}, from, sc, false, nullptr, draws);
              shapes_ = std::move(outer);
              copied_places_ = std::move(places);
            } else content_draws(i, {}, from, sc, nullptr, draws);
            const auto count = std::uint32_t(draws.size() - first);
            if (!e_.grouped.empty()) runs.add(e_.group_of[i], count);
            if (shares) plane.gives.insert(plane.gives.end(), count, which < 0 ? -1. : value(shares->Get(std::uint32_t(which))));
            if (!inside.empty())
              for (auto k = first; k < draws.size(); ++k) plane.within.push_back(within(draws[k]));
          });
      content_loose_ = before;
      auto groups = listed(runs.made(at, [&](std::uint32_t i) { return at(i).visible; }, [&](std::uint32_t i) { return at(i).within; }));
      plane.picture = make_picture_content(std::move(draws), std::move(groups), std::move(loose), true);
      room->sheets.push_back(std::move(plane));
    };
    for (const auto* g : *w.gives()) {
      if (const auto* s = g->kind_as_WideSurface()) drawing(WideSheet::Kind::Surface, g->stands(), *s->nodes(), 1., s->gives(), s);
      if (const auto* p = g->kind_as_WidePicture()) drawing(WideSheet::Kind::Picture, g->stands(), *p->nodes(), value(p->strength()), nullptr);
      if (const auto* sky = g->kind_as_WideSky()) {
        auto& ways = room->skies.emplace_back();
        for (auto k : *sky->ways()) {
          std::array<double, 6> way;
          std::copy_n(values.data() + k, 6, way.data());
          if (std::ranges::all_of(way, [](double x) { return std::isfinite(x); })) ways.push_back(way);
        }
      }
    }
    if (w.stoppers()) for (const auto* s : *w.stoppers()) drawing(WideSheet::Kind::Stopper, s->stands(), *s->nodes(), 1., nullptr);
    direct_ = false;
    picture_scene_ = previous;
    room->hash = wide_room_hash(*room);
    made = std::move(room);
  }
  for (const auto& s : made->sheets) {
    const auto& loose = s.picture->loose;
    if (content_loose_) content_loose_->insert(content_loose_->end(), loose.begin(), loose.end());
    else if (!loose.empty()) {
      // Records remember the receiver; gather() resolves its sources
      // anew at the step being replayed, including on a resident hit.
      unresolved_.emplace_back(user, frame.time);
      break;
    }
  }
  WideUse use{made,eval::after(eval::affine2(into(user)),place),standing,{}};
  std::uint32_t index=0;
  const auto skip = [&](const auto* nodes) {
    for (auto m=std::int32_t(user); m>=0; m=prep(std::uint32_t(m)).parent)
      if (std::find(nodes->begin(),nodes->end(),std::uint32_t(m))!=nodes->end()) {
        use.omit.push_back(index);
        break;
      }
    ++index;
  };
  for (const auto* g : *w.gives()) {
    if (g->kind_as_WideSurface()) ++index;
    else if (const auto* p = g->kind_as_WidePicture()) skip(p->nodes());
  }
  if (w.stoppers()) for (const auto* s : *w.stoppers()) skip(s->nodes());
  return std::make_shared<const WideUse>(std::move(use));
}

KeptPicture* Writer::kept_picture(std::uint32_t node) const {
  return direct_ || ctx_.oracle || ctx_.pictures.empty() ? nullptr : &ctx_.pictures[std::size_t(o_.picture_slot[node])];
}

KeptPicture* Writer::kept_picture(const eval::EvaluatedPaint& g) const {
  return g.source == eval::EvaluatedPaint::kNone ? nullptr : kept_picture(followed_at(g));
}

std::uint64_t Writer::content_ran(std::uint32_t node) const {
  // The resident scene's user is one whose picture never varies: no Content step of it runs, and any scene shows the same.
  const std::vector<std::uint64_t>& ran = ctx_.clock->content_at;
  return ran.empty() ? 0 : ran[std::size_t(o_.picture_slot[node])];
}

std::shared_ptr<const PictureContent> Writer::content_of(const eval::EvaluatedPaint& g, const Scene& sc, KeptPicture* kept) {
  if (g.source == eval::EvaluatedPaint::kNone) return make_picture_content({}, {}, {}, direct_);
  if (!kept || !ctx_.clock) return make_content(g, sc, nullptr);
  if (kept->content && content_ran(followed_at(g)) <= kept->made_at) {
    if (ctx_.check && make_content(g, sc, nullptr)->hash != kept->content->hash) memo_defect(ctx_, "picture", followed_at(g));
    return kept->content;
  }
  auto made = make_content(g, sc, kept);
  kept->made_at = ctx_.clock->advance;
  if (kept->content && kept->content->hash == made->hash && kept->content->loose == made->loose)
    return kept->content;  // a step ran and changed nothing
  kept->blurred.clear();
  kept->apart.reset();
  kept->content = made;
  return made;
}

template <class Drawn>
void Writer::content_walk(std::uint32_t source, const Passed& from, const Scene& sc, const eval::Beside& beside, KeptPicture* kept,
                          std::vector<Draw2>& out, Drawn&& drawn) {
  const auto at = [&](std::uint32_t i) -> const EvaluatedNode& { return node(sc, i); };
  const auto parent = [&](std::uint32_t i) { return prep(i).parent; };
  // The paint walk from the source down (paint()), on the nodes' own values: a node here may be hidden in the frame, or
  // out of its paint order, and what lies above the source is no part of its picture.
  const auto below = [&](const Passed& up, std::uint32_t i) {
    const EvaluatedNode& n = at(i);
    const double fade = n[P::Opacity][0], light = eval::light_value(n[P::Brightness][0]);
    const bool mask = prep(i).part == S::Part::Mask;  // it takes neither from above its group
    return Passed{eval::multiply(up.place, e_.local_in(sc, i)),
                  prep(i).part == S::Part::Clip ? 0.0 : mask ? fade : up.opacity * fade, mask ? light : light * up.light,
                  up.scale * n[P::StrokeScale][0], up.light_of};
  };
  Passed own = from;
  own.scale = from.scale * at(source)[P::StrokeScale][0];
  const auto over = [&](std::int32_t a) {  // whether it is the source or holds it, as what lies above every node does
    std::int32_t s = std::int32_t(source);
    while (s > a) s = parent(std::uint32_t(s));
    return s == a;
  };
  // A node beside one in here, by the nodes above it: from the source where it lies under it, and else from the nearest
  // node above both, in the source's coordinates and by its stroke scale there.
  const auto from_above = [&](std::uint32_t i) -> std::optional<Passed> {
    std::vector<std::uint32_t> path;
    std::int32_t a = std::int32_t(i);
    for (; !over(a); a = parent(std::uint32_t(a))) path.push_back(std::uint32_t(a));
    Passed x = own;
    if (a != std::int32_t(source)) {
      x = {kIdentity, 1, 1, 1, from.light_of};
      std::vector<std::uint32_t> to_source;
      for (std::int32_t s = std::int32_t(source); s != a; s = parent(std::uint32_t(s))) to_source.push_back(std::uint32_t(s));
      for (std::size_t k = to_source.size(); k-- > 0;) {
        x.place = eval::multiply(x.place, e_.local_in(sc, to_source[k]));
        if (k > 0) x.scale *= at(to_source[k])[P::StrokeScale][0];
      }
      const Affine2d s = eval::affine2(x.place);
      const double det = s[0] * s[3] - s[1] * s[2];
      if (det == 0) return std::nullopt;  // a source that is a line shows nothing
      x.place = kIdentity;
      x.place[0] = s[3] / det, x.place[1] = -s[1] / det, x.place[4] = -s[2] / det, x.place[5] = s[0] / det;
      x.place[12] = (s[2] * s[5] - s[3] * s[4]) / det, x.place[13] = (s[1] * s[4] - s[0] * s[5]) / det;
      x.scale = x.scale == 0 ? 0 : 1 / x.scale;
    }
    for (std::size_t k = path.size(); k-- > 0;) x = below(x, path[k]);
    return x;
  };
  // What fades the own draws of such a node, or of any in here, as a product of its own: neither what fades a group in
  // here that its place lies in, nor what whoever paints with the picture has of it.
  const auto host_of = [&](std::uint32_t i) { return beside.host(i); };
  const auto fades = [&](std::uint32_t i) { return prep(i).fades; };
  const auto fader = [&](std::uint32_t i) { return eval::faded_by(e_.nodes, i); };
  const std::vector<std::uint32_t> users =
      beside.empty() ? std::vector<std::uint32_t>() : eval::opacities_over(source, parent, host_of, fades, fader);
  const auto opacity_there = [&](std::uint32_t i) {
    std::vector<std::uint32_t> around = users;
    eval::opacities_around(i, parent, host_of, fades, fader, around);
    const double fade = eval::opacity_apart(i, around, true, fades, fader, [&](std::uint32_t a) { return at(a)[P::Opacity][0]; });
    return from.opacity == 1 ? fade : fade * eval::opacity_from(source, i, from.opacity, parent, host_of, fades, fader);
  };
  // Its own visibility, as the evaluator's paint step has it, up to the source or to the nearest node above both.
  const std::function<bool(std::uint32_t)> shown = [&](std::uint32_t i) {
    for (std::int32_t a = parent(i); !over(a); a = parent(std::uint32_t(a))) {
      if (at(std::uint32_t(a))[P::Visible][0] == 0) return false;
      if (const auto host = beside.host(std::uint32_t(a)); host && !shown(*host)) return false;
    }
    const auto host = beside.host(i);
    return !host || shown(*host);
  };
  const bool layer = prep(source).layered && !covers_;
  std::vector<std::pair<std::uint32_t, Passed>> above;  // the node drawn last and those it was reached through
  const auto draw = [&](std::uint32_t i, const Passed& x) {
    above.emplace_back(i, x);
    if (prep(i).fades) above.back().second.opacity = 1;  // its picture has it, and no draw of it
    const std::size_t before = out.size();
    if (prep(i).flat_copies()) copies(i, {Place::Direct, x.place, {}}, above.back().second, sc, layer, kept, out);
    else content_draws(i, {i == source, layer, nullptr}, x, sc, kept, out);
    drawn(i, x, std::uint32_t(out.size() - before));
  };
  draw(source, own);
  eval::paint_in_order(
      painted_below(source), beside, at, [&](std::uint32_t i) { return painted_below(i); },
      [&](std::uint32_t i) { return prep(i).part; },
      [&](std::uint32_t i) { return at(i)[P::Visible][0] != 0 && (!beside.away(i) || shown(i)); },
      [&](std::uint32_t i) {
        auto up = above.end();
        while (up != above.begin() && std::prev(up)->first != std::uint32_t(parent(i))) --up;
        const bool anew = up == above.begin();  // it is beside a node of another branch, or comes after such a one
        std::optional<Passed> x = anew ? from_above(i) : below(std::prev(up)->second, i);
        above.erase(up, above.end());
        if (x && (anew || beside.away(i))) x->opacity = opacity_there(i);
        draw(i, x.value_or(Passed{kIdentity, 0, 0, 0, from.light_of}));
      });
}

std::shared_ptr<const PictureContent> Writer::make_content(const eval::EvaluatedPaint& g, const Scene& sc, KeptPicture* kept) {
  std::vector<Draw2> out;
  std::vector<eval::IncompleteDraw> loose;
  struct Within {  // a picture in it is made meanwhile, and gives this one what it has
    std::vector<eval::IncompleteDraw>*&to, *before;
    bool &covers, covered, &black, blackened;
    ~Within() { to = before, covers = covered, black = blackened; }
  } restored{content_loose_, std::exchange(content_loose_, &loose), covers_, std::exchange(covers_, g.shades != eval::EvaluatedPaint::kNone), black_, std::exchange(black_, g.shades != eval::EvaluatedPaint::kNone && g.tinted)};
  std::vector<std::uint32_t> by;
  std::vector<DrawGroup> groups = content_drawn(g.source, sc, kept, out, std::nullopt, 1, direct_ ? &by : nullptr);
  return make_picture_content(std::move(out), std::move(groups), std::move(loose), direct_, std::move(by));
}

std::vector<DrawGroup> Writer::content_drawn(std::uint32_t source, const Scene& sc, KeptPicture* kept, std::vector<Draw2>& out,
                                             const std::optional<Affine2d>& stretch, double width, std::vector<std::uint32_t>* by) {
  const bool layer = prep(source).layered && !covers_;
  const eval::Beside beside(e_.ordered, [&](std::uint32_t i) -> const EvaluatedNode& { return node(sc, i); });
  eval::GroupRuns runs(e_, beside, source);
  std::vector<double> within(e_.grouped.size(), 1);  // by the group: what fades its picture here
  if (kept) kept->listed.clear();
  eval::Mat4 place = kIdentity;
  if (const auto& a = stretch) place[0] = (*a)[0], place[1] = (*a)[1], place[4] = (*a)[2], place[5] = (*a)[3], place[12] = (*a)[4], place[13] = (*a)[5];
  content_walk(source, {place, 1, 1, width, layer ? LightOf::World : LightOf::Picture}, sc, beside, kept, out, [&](std::uint32_t i, const Passed& p, std::uint32_t count) {
    if (!e_.grouped.empty()) runs.add(e_.group_of[i], count);
    if (by) by->insert(by->end(), count, i);
    if (prep(i).fades) within[std::size_t(e_.group_of[i])] = p.opacity;
    if (kept && count && layer) kept->listed.push_back({i, std::uint32_t(out.size()) - count, count});
  });
  if (e_.grouped.empty()) return {};
  return listed(runs.made([&](std::uint32_t i) -> const EvaluatedNode& { return node(sc, i); },
                          [&](std::uint32_t i) { return node(sc, i)[P::Visible][0] != 0; },
                          [&](std::uint32_t i) { return within[std::size_t(e_.group_of[i])]; }));
}

void Writer::content_draws(std::uint32_t i, const Content& in, const Passed& from, const Scene& sc, KeptPicture* kept,
                           std::vector<Draw2>& out) {
  const eval::NodePrep& p = prep(i);
  if (!p.draws_2d()) return;
  const EvaluatedNode& n = node(sc, i);
  const bool clip = p.part == S::Part::Clip;  // its fill region alone, whatever its paint
  if (!clip && !eval::opacity_shows(from.opacity)) return;
  const double width = n[P::StrokeWidth][0] * from.scale;
  // What each copy has its own of is 1 here, and each says for itself whether it shows.
  const auto alpha_of = [&](P id) { return in.copies && in.copies->own_column(i, id) != eval::kNone ? 1 : n[id][0]; };
  const double fill_alpha = alpha_of(P::FillOpacity), stroke_alpha = alpha_of(P::StrokeOpacity);
  const bool fills = clip || eval::fill_shows(fill_alpha);
  const bool strokes = !clip && !p.whole && eval::stroke_shows(width, stroke_alpha);
  if (!fills && !strokes) return;
  std::optional<GeometryRef> geometry;
  bool empty = false;
  if (p.whole) {
    geometry = GeometryRef::whole();
  } else if (n.geometry.kind == NodeGeometry::Kind::PathResource) {
    // Of a layer that stands apart, as Writer::geometry: inline where another step of the frame draws it cut. A picture's
    // content is kept over frames, and is the same whatever a frame's other steps draw.
    if (!in.of_frame || !drawn_inline(i))
      geometry = GeometryRef::resource(n.geometry.resource);
    else if (const std::shared_ptr<const eval::EvaluatedPath>& whole = p.ops_source_at(n))
      geometry = generated(*whole);
  } else if (n.geometry.kind == NodeGeometry::Kind::Trail) {
    if (const std::optional<eval::TrailRange> range = eval::held_range(*p.trail, n.geometry))
      geometry = range->whole() ? std::optional(GeometryRef::resource(range->resource)) : generated(*eval::materialise_trail(*range));
  } else if (n.geometry.kind == NodeGeometry::Kind::Path && n.geometry.path) {
    if (!n.geometry.path->complete) {
      if (content_loose_)
        content_loose_->push_back(eval::IncompleteDraw::of(i, 0, *n.geometry.path));
      else
        unresolved_.emplace_back(i, sc.time);  // a layer's own
      if (!n.geometry.path->drawable()) return;
    }
    if (kept) {
      KeptPicture::Narrowed& held = kept->narrowed[i];
      if (held.path != n.geometry.path) held = {n.geometry.path, generated(*n.geometry.path)};
      geometry = held.geometry;
    } else {
      geometry = generated(*n.geometry.path);
    }
  }
  if (!geometry) {  // of a clip nothing is left: a path without points, inside which nothing shows (draws())
    if (!clip) return;
    static const std::shared_ptr<const Path32> nothing = make_path32({}, {});
    geometry = GeometryRef::generated(nothing);
    empty = true;
  }
  const auto add = [&](P color, float alpha, std::optional<Stroke> stroke) {
    Draw2 d;
    if (!painted(d, n, i, color, alpha, nullptr, from.light, from.light_of)) return;
    if (in.source) d.blend = S::BlendMode::Normal;  // the source's own mode is no part of its picture
    if (in.of_frame) d.entity = p.entity;
    d.geometry = *geometry;
    d.transform = empty ? Affine2{1, 0, 0, 1, 0, 0} : affine2f(eval::affine2(from.place));
    d.fill_rule = stroke ? S::FillRule::NonZero : p.drawn(n).fill_rule;
    d.stroke = stroke;
    d.opacity = clip ? 1.0f : f32(clamp01(from.opacity));
    if (in.copies) out.push_back(std::move(d));  // whose places and widths are said by the shape
    else filled(std::move(d), n, out);
  };
  if (fills) add(P::FillColor, clip ? 1.0f : f32(clamp01(fill_alpha)), std::nullopt);
  if (strokes) add(P::StrokeColor, f32(clamp01(stroke_alpha)), stroke_of(f32(width), p.drawn(n)));
}

// -- copies of 2D nodes (eval/copies.h flat_copies) ----------------------------------------------------

void Writer::shape(std::uint32_t i, const Passed& from, const Scene& sc, bool of_frame, KeptPicture* kept) {
  // The paint walk below the Copies, on the nodes' own values, as content_walk's: nothing there stands beside another node,
  // clips, masks or shows as one picture (copies.cpp), so a node's draws follow one another by what is above it alone.
  const eval::NodePrep::CopiesPrep& c = *prep(i).copies;
  shapes_.list.clear(), shapes_.fades.clear(), shapes_.of_child.clear();
  const auto at = [&](std::uint32_t n) -> const EvaluatedNode& { return node(sc, n); };
  std::vector<std::pair<std::uint32_t, Passed>> above{{i, from}};
  eval::paint_in_order(
      prep(i).children, eval::Beside({}, at), at, [&](std::uint32_t n) { return std::span<const std::uint32_t>(prep(n).children); },
      [&](std::uint32_t n) { return prep(n).part; }, [&](std::uint32_t n) { return at(n)[P::Visible][0] != 0; },
      [&](std::uint32_t n) {
        while (above.back().first != std::uint32_t(prep(n).parent)) above.pop_back();
        const Passed& up = above.back().second;
        const EvaluatedNode& x = at(n);
        const Passed own{eval::multiply(up.place, e_.local_in(sc, n)), up.opacity * x[P::Opacity][0],
                         eval::light_value(x[P::Brightness][0]) * up.light, up.scale * x[P::StrokeScale][0], up.light_of};
        above.emplace_back(n, own);
        shapes_.drawn.clear();
        content_draws(n, {false, of_frame, &c}, own, sc, kept, shapes_.drawn);
        if (shapes_.drawn.empty()) return;
        const std::uint32_t begin = std::uint32_t(shapes_.fades.size());
        for (std::size_t a = 1; a < above.size(); ++a)
          if (const std::uint32_t column = c.own_column(above[a].first, P::Opacity); column != eval::kNone) shapes_.fades.push_back(column);
        const eval::Mat4& m = own.place;
        const std::uint32_t child = prep(n).child;
        if (shapes_.of_child.size() <= child) shapes_.of_child.resize(child + 1);
        auto& [first, last] = shapes_.of_child[child];
        if (first == last) first = std::uint32_t(shapes_.list.size());  // a child's draws lie together
        for (Draw2& d : shapes_.drawn) {
          Shape& s = shapes_.list.emplace_back();
          s.place = {m[0], m[1], m[2], m[4], m[5], m[6], m[12], m[13], m[14]};
          s.opacity = own.opacity, s.width = x[P::StrokeWidth][0] * own.scale;
          s.color = c.own_column(n, d.stroke ? P::StrokeColor : P::FillColor), s.alpha = c.own_column(n, d.stroke ? P::StrokeOpacity : P::FillOpacity);
          s.fades = begin, s.fades_end = std::uint32_t(shapes_.fades.size());
          s.draw = std::move(d);
        }
        last = std::uint32_t(shapes_.list.size());
      });
}

namespace {

/// What takes the plane of a shape below a Copies to x and y above it: the Copies' own map after a row's.
struct FlatMap {
  double x[4], y[4];

  FlatMap(const eval::Mat4& above, const eval::RowMap& row) {
    for (int k = 0; k < 4; ++k) {
      x[k] = above[0] * row.m[0][k] + above[4] * row.m[1][k] + above[8] * row.m[2][k];
      y[k] = above[1] * row.m[0][k] + above[5] * row.m[1][k] + above[9] * row.m[2][k];
    }
    x[3] += above[12], y[3] += above[13];
  }
  Affine2d after(const std::array<double, 9>& p) const {
    Affine2d out;
    for (std::size_t k = 0; k < 3; ++k) {
      out[2 * k] = x[0] * p[3 * k] + x[1] * p[3 * k + 1] + x[2] * p[3 * k + 2];
      out[2 * k + 1] = y[0] * p[3 * k] + y[1] * p[3 * k + 1] + y[2] * p[3 * k + 2];
    }
    out[4] += x[3], out[5] += y[3];
    return out;
  }
};

}  // namespace

void Writer::copies(std::uint32_t i, const Stands& at, const Passed& from, const Scene& sc, bool of_frame, KeptPicture* kept,
                    std::vector<Draw2>& out) {
  copied_places_.clear();
  if (!eval::opacity_shows(from.opacity)) return;
  Passed below = from;
  below.place = kIdentity;
  shape(i, below, sc, of_frame, kept);
  if (shapes_.list.empty()) return;
  const eval::NodePrep::CopiesPrep& c = *prep(i).copies;
  const eval::RowColumns& rows = *c.rows;
  KeptPicture* const own = kept_picture(i);
  eval::RowColumns::Kept once;
  eval::RowColumns::Kept& worked = own ? own->rows : once;
  const Scene its = e_.seen_by(sc, i);
  const auto& along = node(sc, i).along;
  rows.at({its.time, its.reads, along ? std::span<const double>(*along) : std::span<const double>{}}, worked);
  const eval::CopiedRows copied(c, worked);
  std::size_t most = 0;
  shapes_.of_row.resize(copied.rows());
  for (std::uint32_t r = 0; r < copied.rows(); ++r) {
    const std::uint32_t child = copied.child(r);
    const auto of = child < shapes_.of_child.size() ? shapes_.of_child[child] : std::pair{0u, 0u};
    shapes_.of_row[r] = of, most += of.second - of.first;
  }
  if (!most) return;
  struct Column {
    const double* at = nullptr;
    std::uint32_t width = 0;
    const double* row(std::uint32_t r) const { return at ? at + std::size_t(r) * width : nullptr; }
  };
  const auto column = [&](std::uint32_t k) { return k == eval::kNone ? Column{} : Column{rows.values(k, worked), rows.width(k)}; };
  std::vector<Column> fades;
  for (const std::uint32_t k : shapes_.fades) fades.push_back(column(k));
  // A node's record is written in the frame's block at once. The block holds what a shape's draws share, once, and they name
  // it and hold nothing, as into_block has it of a path of the block's.
  const bool at_once = of_frame && &out == &made_ && made_.empty();
  struct Own {
    Draw2 draw;  // what each copy's is made from
    const Shape* s;
    Column color, alpha;
    bool unhashed = false;
  };
  std::vector<Own> owns;
  owns.reserve(shapes_.list.size());
  bool finite_shapes = true;
  for (const Shape& s : shapes_.list) {
    Own& o = owns.emplace_back(Own{s.draw, &s, column(s.color), column(s.alpha)});
    Draw2& d = o.draw;
    d.place = at.place;
    if (at.place == Place::InView) {
      d.transform = {};
      if (d.stroke) d.stroke->width = 0, d.width_in_view = s.width;
    }
    if (!at_once) continue;
    o.unhashed = holds_nothing(d.geometry.path);
    const auto held = block().make(Draw2(d));
    const auto named = [](auto& p, const auto& of) {
      if (of) p = {std::remove_cvref_t<decltype(p)>(), of.get()};
    };
    named(d.geometry.path, held->geometry.path), named(d.gradient, held->gradient), named(d.picture, held->picture);
    named(d.field, held->field), named(d.form, held->form), named(d.edge, held->edge);
    finite_shapes = finite_shapes && finite_draws({&d, 1});
  }
  Draw2* const first = at_once ? block().array<Draw2>(most) : nullptr;
  Draw2* next = first;
  if (!at_once) out.reserve(out.size() + most);
  constexpr double kReach = 0x1p64;  // finite_draws' own
  const auto within = [&](const Affine2d& m) {
    bool all = true;
    for (const double v : m) all = all && std::fabs(v) <= kReach;
    return all;
  };
  for (std::uint32_t r = 0; r < copied.rows(); ++r) {
    const auto [from, to] = shapes_.of_row[r];
    if (from == to) continue;
    const eval::RowMap row = copied.map(r);
    const FlatMap map(at.map, row);
    std::optional<FlatMap> scene_map;
    if (at.scene_map) scene_map.emplace(*at.scene_map, row);
    for (std::uint32_t k = from; k < to; ++k) {
      const Own& o = owns[k];
      const Shape& s = *o.s;
      double opacity = s.opacity;
      for (std::uint32_t f = s.fades; f < s.fades_end; ++f) opacity *= *fades[f].row(r);
      if (s.fades != s.fades_end && !eval::opacity_shows(opacity)) continue;
      const double* alpha = o.alpha.row(r);
      if (alpha && !eval::fill_shows(*alpha)) continue;
      const double* color = o.color.row(r);
      if (color && !(std::isfinite(color[0]) && std::isfinite(color[1]) && std::isfinite(color[2]))) continue;
      const Affine2d m = map.after(s.place);
      if (!within(m)) continue;  // farther than a draw can be: no frame sees it
      Draw2& d = first ? *new (next++) Draw2(o.draw) : out.emplace_back(o.draw);
      if (at.place == Place::InView) {
        d.placement = m;
      } else {
        d.transform = affine2f(m);
        if (scene_map) {
          const Affine2d in_scene = scene_map->after(s.place);
          d.scene_map = affine2f(in_scene);
          finite_shapes = finite_shapes && within(in_scene);
        } else if (of_frame && !first) {
          copied_places_.push_back(m);
        }
      }
      d.opacity = f32(clamp01(opacity));
      if (color && !black_) {
        const Vec4 c4 = held({color[0], color[1], color[2], 0}, 0);
        d.color[0] = c4[0], d.color[1] = c4[1], d.color[2] = c4[2];
      }
      if (alpha) d.color[3] = f32(double(d.color[3]) * clamp01(*alpha));
      if (!first) continue;
      if (o.unhashed) unhashed_.push_back(&d);
      if (d.rest) block().owns(&d);
    }
  }
  if (!first) return;
  block().give_back(next);
  placed_ = {{first, next}, finite_shapes};
}

template <class Drawn>
void Writer::apart_draws(std::uint32_t top, std::size_t k, const Scene& sc, std::vector<Draw2>& out, Drawn&& drawn) {
  const std::optional<eval::FrameLayers::Flat> f = ctx_.stand->flat(top, times_[k]);
  if (!f) return;
  picture_scene_ = &sc;
  const eval::Mat4 up = prep(top).in_view ? to_view_group(sc, top) : kIdentity;
  const eval::Beside beside(e_.ordered, [&](std::uint32_t i) -> const EvaluatedNode& { return node(sc, i); });
  content_walk(top, {kIdentity, f->opacity, f->brightness, f->stroke, LightOf::Overlay}, sc, beside, nullptr, out,
               [&](std::uint32_t i, const Passed& p, std::uint32_t count) {
                 for (std::size_t d = out.size() - count, x = 0; d < out.size(); ++d, ++x) {
                   const Affine2d own = prep(i).flat_copies() ? copied_places_[x] : eval::affine2(p.place);
                   if (!(out[d].geometry.path && out[d].geometry.path->verbs.empty()))
                     out[d].transform = affine2f(eval::after(f->map, own));
                   if (i == top && !prep(i).flat_copies()) out[d].blend = prep(i).draw_blend();  // of copies each draw has its own
                   if (!prep(i).in_view) continue;
                   out[d].place = Place::Own;
                   out[d].scene_map = affine2f(prep(i).flat_copies() ? eval::after(eval::affine2(up), own) : eval::affine2(eval::multiply(up, p.place)));
                 }
                 drawn(i, count);
               });
}

std::shared_ptr<const OverlayStep> Writer::layer_content(std::uint32_t node, const Scene& sc) {
  // As content_of keeps a picture's, but as the step that a SeenLayer has, whose draws are hashed for it alone.
  picture_scene_ = &sc;
  KeptPicture* kept = ctx_.oracle || ctx_.pictures.empty() || !ctx_.clock ? nullptr : &ctx_.pictures[std::size_t(o_.picture_slot[node])];
  const bool holds = kept && kept->step && content_ran(node) <= kept->made_at;
  if (holds && !ctx_.check) return kept->step;
  const std::size_t refused = unresolved_.size();
  std::vector<Draw2> out;
  std::vector<DrawGroup> groups = content_drawn(node, sc, holds ? nullptr : kept, out);
  std::shared_ptr<const OverlayStep> step = own_overlay_step(std::move(out), std::move(groups), std::nullopt);
  if (holds) {
    if (step->hash != kept->step->hash) memo_defect(ctx_, "layer", node);
    return kept->step;
  }
  if (!kept || unresolved_.size() != refused) return step;
  kept->made_at = ctx_.clock->advance;
  // Else a step ran and changed nothing. Whose the draws are is no part of the hash: two alike may have changed places.
  if (!kept->step || kept->step->hash != step->hash || !std::ranges::equal(kept->step->draws, step->draws, {}, &Draw2::entity, &Draw2::entity)) kept->step = step;
  return kept->step;
}

std::vector<SeenLayer> Writer::world_layers(const Scene& sc) {
  std::vector<SeenLayer> out;
  world_kept_.clear();
  if (!ctx_.stand) return out;
  for (eval::FrameLayers::Picture& p : ctx_.stand->pictures()) {
    SeenLayer l;
    if (p.leans) {
      if (!add_plane(*p.leans, CardLayer{.nearest = f32(eval::nearest(e_.frame_distance)), .rank = p.rank}, sc)) continue;
      l.leans = true;
    } else {
      l.content = layer_content(p.node, sc);
      if (l.content->draws.empty()) continue;
      for (const Draw2* d : l.content->draws) finite_ = finite_ && finite_draws({d, 1});
    }
    for (const eval::LayerMap& m : p.seen) l.seen.push_back({m.affine, m.stroke});
    l.z = p.z, l.blur = p.blur, l.opacity = p.opacity, l.brightness = p.brightness;
    l.blend = prep(p.node).blend;
    l.entity = prep(p.node).entity;
    l.rank = p.rank, l.ground = p.ground, l.ends = p.ends;
    if (ctx_.layers && p.leans) world_kept_.push_back(nullptr);
    else if (ctx_.layers) {
      const KeptPicture& kept = ctx_.pictures[std::size_t(o_.picture_slot[p.node])];
      world_kept_.push_back(ctx_.layers->kept_content(p.node, p.laid, l, kept.listed, sc, ctx_.frame, ctx_.check));
    }
    out.push_back(make_seen_layer(std::move(l)));
  }
  return out;
}

std::shared_ptr<const CardContent> Writer::card_layer(const eval::FrameLayers::Plane& p, const Scene& sc) {
  picture_scene_ = &sc;
  KeptPicture* kept = ctx_.oracle || ctx_.pictures.empty() || !ctx_.clock ? nullptr : &ctx_.pictures[std::size_t(o_.picture_slot[p.node])];
  const bool holds = kept && kept->card && content_ran(p.node) <= kept->card_at && kept->stretch == p.stretch && kept->width == p.width;
  if (holds && !ctx_.check) return kept->card;
  const std::size_t refused = unresolved_.size();
  std::vector<Draw2> out;
  std::vector<DrawGroup> groups = content_drawn(p.node, sc, holds ? nullptr : kept, out, p.stretch, p.width);
  std::shared_ptr<const CardContent> made = make_card_content(std::move(out), std::move(groups));
  if (holds) {
    if (made->hash != kept->card->hash) memo_defect(ctx_, "layer on a plane", p.node);
    return kept->card;
  }
  if (!kept || unresolved_.size() != refused) return made;
  kept->card_at = ctx_.clock->advance;
  kept->stretch = p.stretch, kept->width = p.width;
  if (!kept->card || kept->card->hash != made->hash || !std::ranges::equal(kept->card->draws, made->draws, {}, &Draw2::entity, &Draw2::entity)) kept->card = made;
  return kept->card;
}

bool Writer::add_plane(const eval::FrameLayers::Plane& p, const CardLayer& layer, const Scene& sc) {
  Card c;
  c.content = card_layer(p, sc);
  if (c.content->draws.empty()) return false;
  finite_ = finite_ && finite_draws(c.content->draws);
  for (const eval::Mat4& m : p.map) {
    eval::Mat4 at = m;  // from the origin, which counts as often as the last number says
    for (std::size_t j = 0; j < 16; j += 4)
      for (std::size_t k = 0; k < 3; ++k) at[j + k] = at[j + k] - origin_[k] * at[j + 3];
    c.plane.push_back(mat4f(at));
  }
  collapse(c.plane);
  c.layer = layer;
  c.entity = prep(p.node).entity;
  planes_.push_back(std::move(c));
  return true;
}

void Writer::plane_eyes() {
  planes_.clear();
  if (!ctx_.stand || !ctx_.stand->any_plane()) return;
  const std::vector<eval::FrameLayers::Seer> eyes = ctx_.stand->eyes();
  if (eyes.empty()) return;
  origin_ = eval::counted_from(eyes[0].pose, S::Projection::Perspective, eval::nearest_height(S::Projection::Perspective, eyes[0].fov, eyes[0].near, 0), e_.seen_by_several);
  camera_steps_.clear();
  for (const eval::FrameLayers::Seer& e : eyes) {
    CameraStep step;
    step.view_from_world = mat4f(eval::inverse(relative(e.pose)));
    step.projection = S::Projection::Perspective;
    step.vertical_fov = f32(e.fov), step.near = f32(e.near), step.far = f32(e.far);
    step.shift = e.lens.shift, step.aperture = e.lens.aperture, step.focus = e.lens.focus;
    camera_steps_.push_back(step);
  }
}

void Writer::plane_layers(const Scene& sc) {
  if (!ctx_.stand || !ctx_.stand->any_plane()) return;
  for (const eval::FrameLayers::Plane& p : ctx_.stand->planes())
    add_plane(p, {p.opacity, p.brightness, prep(p.node).blend, f32(eval::nearest(e_.frame_distance)), p.rank, p.ground}, sc);
}

template <class R>
void Writer::draws(const R& r, std::int64_t time, std::vector<Draw2>& out, const Scene* scene, std::size_t k,
                   const eval::Mat4* frame, PlainForm* plain, const PlainForm* known) {
  // A clip gives one draw whatever it is: where nothing of it is left (no points, or none by the view), a path without
  // points, inside which nothing shows (Realizer::draws). A plain form decided per step gives it with its exact draws.
  const std::size_t drawn = out.size(), refused = unresolved_.size();
  if (scene) picture_scene_ = scene;
  drawn_by(r, time, out, scene, k, frame, plain, known);
  if (prep(r.i).part != S::Part::Clip || out.size() != drawn || form_only_ || (plain && plain->per_step)) return;
  if (unresolved_.size() != refused && !r.n.geometry.path->drawable()) return;
  static const std::shared_ptr<const Path32> nothing = make_path32({}, {});
  Draw2 d;
  painted(d, r.n, r.i, P::FillColor, 1, nullptr, 1);
  d.entity = prep(r.i).entity;
  d.geometry = GeometryRef::generated(nothing);
  d.transform = {1, 0, 0, 1, 0, 0};
  if (scene && prep(r.i).in_view) {
    d.place = Place::Own;
    d.scene_map = d.transform;
  }
  d.fill_rule = prep(r.i).fill_rule;
  d.opacity = 1;
  out.push_back(std::move(d));
}

template <class R>
void Writer::drawn_by(const R& r, std::int64_t time, std::vector<Draw2>& out, const Scene* scene, std::size_t k,
                      const eval::Mat4* frame, PlainForm* plain, const PlainForm* known) {
  // D19's plain form and known form are a NodeRef's alone: an ExactRef tests neither.
  constexpr bool C = R::carried;
  const EvaluatedNode& n = r.n;
  const std::uint32_t i = r.i;
  // Its transform: in a card's frame, or its world, read by the reader that takes it.
  const auto transform = [&](Reader reader) -> const eval::Mat4& { return frame ? *frame : world(r, reader); };
  drew_by_range_ = false;  // what overlay_step takes into Kept::Node::by_range, whatever returns early
  const bool clip = prep(i).part == S::Part::Clip;  // its fill region alone, whatever its paint
  if (!clip && !eval::opacity_shows(n.opacity)) return;
  if (prep(i).lattice) return lattice(r, out, scene, k);
  Place place = placement_of(i, scene);
  // A draw in view at exceptional values (compare.h's range) is written own: production's width,
  // transform and scene map. Decided on the frame's values: the header's (once a step) and the
  // record's own factors below the group.
  bool by_range = false, stroke_by_range = false;  // the whole draw own, or its stroke
  if (place == Place::InView) {
    // An exact draw of a node with a plain form (`known`) reads the form's verdict, within: the
    // record's own factors below the group, which cannot have changed while the form is held.
    const detail::HeaderRange rr = C && known ? detail::HeaderRange{true, true} : record_in_range(i, *scene);
    if (C && known && ctx_.check) {
      const detail::HeaderRange made = record_in_range(i, *scene);
      if (!(made.transform && made.scale)) known_differs(i, k, "record range");
    }
    if (C && plain) {
      // D19's plain form reads no header: a record outside its own range is decided at every step
      // from its exact world, as production writes it own (W3).
      if (!(rr.transform && rr.scale)) {
        plain->per_step = true;
        return;
      }
    } else {
      const detail::HeaderRange h = header_in_range(*scene);
      by_range = !(h.transform && rr.transform);
      stroke_by_range = by_range || !(h.scale && rr.scale);
    }
  }
  if (by_range) place = Place::Own;
  if (stroke_by_range) ++ctx_.counts->own_by_range;
  drew_by_range_ = stroke_by_range;
  if (prep(i).flat_copies()) {  // where a copy stands is in its draws' maps, so none is re-based, whatever the zoom
    if (!scene || form_only_) return;  // a card's: refused (copies.cpp)
    const bool in_view = place == Place::InView && !stroke_by_range;
    Stands at{in_view ? Place::InView : place == Place::Direct ? Place::Direct : Place::Own, {}, {}};
    if (place == Place::Direct) {
      at.map = transform(Reader::Direct);
    } else {
      const eval::Mat4 relative = view_map(*scene, i, k);
      if (in_view) at.map = relative;
      else at.map = transform(Reader::W3), at.scene_map = relative;
    }
    const double scale = in_view ? scale_below_group(i, *scene) : stroke_scale(r, stroke_by_range ? Reader::W3 : Reader::W7);
    return copies(i, at, {kIdentity, drawn_opacity(i, n), n.brightness, scale, LightOf::Overlay}, *scene, true, kept_picture(i), out);
  }
  const float opacity = clip ? 1.0f : f32(clamp01(n.within));
  const bool fills = clip || eval::fill_shows(n[P::FillOpacity][0]);
  const double alpha = clip ? 0 : n[P::StrokeOpacity][0];
  // A stroke in view is decided on its width below the group (D18): its opacity shows and that
  // width is neither zero nor NaN. Composing it with the header's stroke scale, every consumer
  // skips it where trunk's stroke_shows on the composed width does (compose.h).
  double below = 0;
  bool strokes = false;
  if (place == Place::InView && !stroke_by_range) {
    if (C && known && known->has_below) {
      below = known->below;
      if (ctx_.check && !same_bits(below, width_below_group(n, i, *scene))) known_differs(i, k, "width below the group");
    } else {
      below = width_below_group(n, i, *scene);
    }
    if (C && plain) {
      plain->below = below;
      plain->has_below = true;
    }
    strokes = eval::stroke_shows(1.0, alpha) && below != 0 && !std::isnan(below);
  } else {
    strokes = eval::stroke_shows(stroke_width(r, stroke_by_range ? Reader::W3 : Reader::W7), alpha);
  }
  if (prep(i).whole) strokes = false;  // it has no path but its fill's picture
  if (!fills && !strokes) return;
  const float fill = clip ? 1.0f : f32(clamp01(n[P::FillOpacity][0]));
  const float stroke = f32(clamp01(alpha));
  if (n.geometry.path && !n.geometry.path->complete) {
    // D19: whether production refuses it reads the stroke width the group's stroke scale composes:
    // decided at every step from the exact stroke scale (W6), whether or not it has a record.
    if (C && plain) {
      plain->per_step = true;
      return;
    }
    // Production records what it draws: its gate is the stroke at the width the world composes
    // (Realizer::draws), the group's stroke scale included, where a draw in view's record is
    // decided without it. A kept record in view reads this again at each step (Kept::Node::by_width).
    if (fills || eval::stroke_shows(stroke_width(r, Reader::W6), alpha)) unresolved_.emplace_back(i, time);
    if (!n.geometry.path->drawable()) return;
  }
  // K5.d's re-based form (D18's eighth property): past its switch, decided from the node's world
  // as production composes it, the draw is written per step in today's form, own (rebased_draws).
  if (C && plain) {
    // D19: the plain form, which production writes wherever K5.d's cheap test keeps it; the test is
    // taken per step on a bound of what the header carries times `q` (compare.h certifies_plain),
    // and on the exact world where that does not decide. A form other than the switch decides
    // without the world: Plain always plain, Rebased never.
    if (form_ == eval::RebaseForm::Rebased) {
      plain->per_step = true;
      return;
    }
    const NodeGeometry::Kind kind = n.geometry.kind;
    plain->switches = form_ == eval::RebaseForm::Switch && !n.local_bounds.empty() &&
                      (kind == NodeGeometry::Kind::Path || kind == NodeGeometry::Kind::PathResource ||
                       kind == NodeGeometry::Kind::Trail);
    if (plain->switches) plain->q = switch_q(r, *scene);
    if (form_only_) return;  // make_form: the form alone
  }
  // Under the view group, by structure: the locals below it composed in double as the world
  // transform composes them (view_map), made once for the draw. The map the stroker reads for the
  // draw, which the clip's weld reads too (eval::draw_scene_map): that narrowed once, else the
  // transform. Every path to the cut takes it (Realizer::draws). Made past the plain form's own
  // exit (make_form), which reads neither; a draw in view reads no world for it (D19).
  std::optional<eval::Mat4> relative;
  if (scene && prep(i).in_view) relative = view_map(*scene, i, k);
  const curve::Affine map =
      eval::draw_scene_map(relative ? *relative : transform(Reader::Direct), relative ? &*relative : nullptr);
  if ((!C || !plain) && relative && !keeps_plain(r, transform(Reader::W1))) {
    const float width = f32(stroke_width(r, Reader::W2));
    if (rebased_draws(r, transform(Reader::W2), out, k,
                      fills ? std::optional(fill) : std::nullopt,
                      eval::stroke_shows(width, alpha) ? std::optional(stroke) : std::nullopt, width, opacity, map,
                      *relative))
      return;
  }
  // C3 V7's A2: a plot cut to the view keeps a closed subpath's weld only where the chord the
  // stroker closes stays off the frame through the transform production writes for the draw. Where
  // its composed placement differs from that transform in any bit and its cut holds a seam
  // (weld_placed_apart), the draw is written own as at exceptional values: production's transform,
  // scene map and width, so every weld written is placed where the guard tested it.
  if (place == Place::InView && !by_range && prep(i).clipped(n) &&
      weld_placed_apart(r, k, *scene, *relative, map)) {
    place = Place::Own;
    by_range = true;
    if (!stroke_by_range) {
      stroke_by_range = true;
      ++ctx_.counts->own_by_range;
      drew_by_range_ = true;
      strokes = eval::stroke_shows(stroke_width(r, Reader::W3), alpha);
      if (!fills && !strokes) return;
    }
  }
  const auto geom = prep(i).whole ? std::optional(GeometryRef::whole()) : geometry(r, k, map);
  if (!geom) return;
  // A draw in view: its placement in the group's coordinates, binary64 (the locals below the
  // group composed as the world composes them, Impl::relative); the group's transform is its
  // step's header. Otherwise its transform, narrowed once.
  Affine2d placement{};
  Affine2 m{};
  std::optional<Affine2> scene_map;
  if (place == Place::InView) {
    placement = eval::affine2(*relative);
  } else {
    m = affine2f(eval::affine2(transform(by_range ? Reader::W3 : Reader::Direct)));
    if (by_range) scene_map = affine2f(eval::affine2(*relative));  // production's, narrowed once: `map`'s bits
  }
  auto make = [&](P color, float a) -> std::optional<Draw2> {
    Draw2 d;
    if (!painted(d, n, i, color, a, nullptr, n.brightness)) return std::nullopt;
    d.entity = prep(i).entity;
    d.geometry = *geom;
    d.place = place;
    d.transform = m;
    d.scene_map = scene_map;
    d.placement = placement;
    d.opacity = opacity;
    return d;
  };
  if (auto d = fills ? make(P::FillColor, fill) : std::nullopt) {
    d->fill_rule = prep(i).drawn(n).fill_rule;
    filled(std::move(*d), n, out);
  }
  if (auto made = strokes ? make(P::StrokeColor, stroke) : std::nullopt) {
    Draw2& d = *made;
    d.fill_rule = S::FillRule::NonZero;  // a stroke is filled non-zero (snapshot.fbs)
    const bool in_view = place == Place::InView && !stroke_by_range;
    d.stroke = stroke_of(in_view ? 0.0f : f32(stroke_width(r, stroke_by_range ? Reader::W3 : Reader::W7)), prep(i).drawn(n));
    if (in_view) d.width_in_view = below;
    if (stroke_by_range && !by_range) {  // production's record: its transform and scene map, each narrowed once
      d.place = Place::Own;
      d.transform = affine2f(eval::affine2(transform(Reader::W3)));
      d.scene_map = affine2f(placement);
      d.placement = {};
    }
    out.push_back(std::move(d));
  }
}

detail::HeaderRange Writer::header_in_range(const Scene& sc) {
  // Once a step: the scenes a frame writes from, and the resident one, each tested on first use.
  for (const auto& [at, ok] : header_range_)
    if (at == &sc) return ok;
  ++ctx_.counts->range_header_tests;
  const auto t0 = ctx_.time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  const NodeRef g = at(sc, e_.view_group);
  const detail::HeaderRange ok = detail::header_in_range(world(g, Reader::W8), stroke_scale(g, Reader::W8));
  header_range_.emplace_back(&sc, ok);
  if (ctx_.time)
    ctx_.counts->range_ns +=
        std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
  return ok;
}

detail::HeaderRange Writer::record_in_range(std::uint32_t i, const Scene& sc) const {
  // The record's own factors below the group (compare.h): each local's linear entries and
  // translation, and for its width the scales below the group and StrokeWidth.
  ++ctx_.counts->range_record_tests;
  const auto t0 = ctx_.time ? std::chrono::steady_clock::now() : std::chrono::steady_clock::time_point{};
  RangeCost linear, translation, width;
  std::uint32_t depth = 0;
  for (std::int32_t m = std::int32_t(i); m >= 0 && std::uint32_t(m) != e_.view_group; m = prep(std::uint32_t(m)).parent) {
    const EvaluatedNode& x = node(sc, std::uint32_t(m));
    const eval::Mat4& l = x.local;
    const double lin[9] = {l[0], l[1], l[2], l[4], l[5], l[6], l[8], l[9], l[10]};
    const double t[3] = {l[12], l[13], l[14]};
    linear.add_largest(lin);
    RangeCost one;
    one.add_largest(t);
    translation.finite = translation.finite && one.finite;
    translation.up = std::max(translation.up, one.up);
    translation.down = std::max(translation.down, one.down);
    width.add(x[P::StrokeScale][0]);
    ++depth;
  }
  width.add(node(sc, i)[P::StrokeWidth][0]);
  RangeCost transform = linear;
  transform.finite = transform.finite && translation.finite;
  transform.up += translation.up;
  transform.down += translation.down;
  const detail::HeaderRange ok{depth <= detail::kRecordDepth && transform.within(detail::kRecordUp, detail::kRecordDown),
                               width.within(detail::kWidthUp, detail::kWidthDown)};
  if (ctx_.time)
    ctx_.counts->range_ns +=
        std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - t0).count());
  return ok;
}

Place Writer::placement_of(std::uint32_t i, const Scene* scene) const {
  if (!scene || !prep(i).in_view) return Place::Direct;
  return prep(i).lattice ? Place::Own : Place::InView;
}

double Writer::width_below_group(const EvaluatedNode& n, std::uint32_t i, const Scene& sc) const {
  return n[P::StrokeWidth][0] * scale_below_group(i, sc);
}

double Writer::scale_below_group(std::uint32_t i, const Scene& sc) const {
  below_chain_.clear();  // a scratch, so a form or a draw allocates nothing here
  for (std::int32_t m = std::int32_t(i); m >= 0 && std::uint32_t(m) != e_.view_group; m = prep(std::uint32_t(m)).parent)
    below_chain_.push_back(std::uint32_t(m));
  double scale = 1;
  for (auto it = below_chain_.rbegin(); it != below_chain_.rend(); ++it) scale *= node(sc, *it)[P::StrokeScale][0];
  return scale;
}

bool Writer::still_holds(std::uint32_t i, const Clock& clock, const Kept::Node& kn, const Scene& sc) {
  if (clock.above_at > kn.made_at) return false;
  for (std::int32_t m = std::int32_t(i); m >= 0 && std::uint32_t(m) != e_.view_group; m = prep(std::uint32_t(m)).parent)
    if (const std::int32_t at = o_.place[std::size_t(m)]; at >= 0 && clock.local_at[std::size_t(at)] > kn.made_at)
      return false;
  // D19's plain form reads no world: what it reads held, and each step decides the rest (exceptional).
  if (kn.plain) return true;
  // K5.d's decision reads the node's world: kept while it keeps the plain form, by its cheap test
  // (a node moved here is no clipped curve, so its bounds are its own); a re-based draw is
  // written per step.
  if (kn.rebased) return false;
  // An unresolved curve in view: whether it is refused reads the stroke width the group's scale
  // composes, which a moved step can change (Writer::draws).
  if (kn.by_width) return false;
  // Written own at exceptional values: its transform and width are production's, from the world:
  // per step, as a re-based record. And a header outside its budget writes every draw in view own.
  if (kn.by_range || !step_header_ok_) return false;
  const NodeRef n = at(sc, i);
  ++ctx_.counts->keeps_plain_calls;
  if (!ctx_.time) return keeps_plain(n, world(n, Reader::W1));
  const auto a = std::chrono::steady_clock::now();
  const bool plain = keeps_plain(n, world(n, Reader::W1));
  ctx_.counts->keeps_plain_ns +=
      std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count());
  return plain;
}

bool Writer::still_holds_exact(std::uint32_t i, const Clock& clock, const Kept::Node& kn, const Scene& sc) {
  if (clock.above_at > kn.made_at) return false;
  for (std::int32_t m = std::int32_t(i); m >= 0 && std::uint32_t(m) != e_.view_group; m = prep(std::uint32_t(m)).parent)
    if (const std::int32_t at = o_.place[std::size_t(m)]; at >= 0 && clock.local_at[std::size_t(at)] > kn.made_at)
      return false;
  // As still_holds, with no plain form: every node's world is its own.
  if (kn.rebased) return false;
  if (kn.by_width) return false;
  if (kn.by_range || !step_header_ok_) return false;
  const ExactRef n{node(sc, i), i};
  ++ctx_.counts->keeps_plain_calls;
  if (!ctx_.time) return keeps_plain(n, world(n, Reader::W1));
  const auto a = std::chrono::steady_clock::now();
  const bool plain = keeps_plain(n, world(n, Reader::W1));
  ctx_.counts->keeps_plain_ns +=
      std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count());
  return plain;
}

template <class R>
bool Writer::keeps_plain(const R& r, const eval::Mat4& transform) const {
  const EvaluatedNode& n = r.n;
  const std::uint32_t i = r.i;
  // Realizer::draws' order (frame_snapshot.cpp keeps_plain): the form (read once a frame there; the
  // tests alone change it), then under Switch the cheap test on the node's own bounds for a
  // resource and a path that is no clipped curve; a kind decide_rebase does not draw is plain.
  const eval::RebaseForm form = form_;
  if (form == eval::RebaseForm::Plain) return true;
  if (form == eval::RebaseForm::Rebased) return false;
  switch (n.geometry.kind) {
    case NodeGeometry::Kind::Path:
      if (prep(i).clipped(n)) return false;
      break;
    case NodeGeometry::Kind::PathResource:
    case NodeGeometry::Kind::Trail:  // C3 V7: as a resource, its whole polyline's bounds
      break;
    default:
      return true;
  }
  return eval::overlay_keeps_plain(eval::affine2(transform), n.local_bounds);
}

template <class R>
bool Writer::rebased_draws(const R& rn, const eval::Mat4& transform, std::vector<Draw2>& out, std::size_t k,
                           std::optional<float> fill, std::optional<float> stroke, float width, float opacity,
                           const curve::Affine& map, const eval::Mat4& relative) {
  const EvaluatedNode& n = rn.n;
  const std::uint32_t i = rn.i;
  // Realizer::rebased_draws (frame_snapshot.cpp), K5.d's writer half: the geometry the plain form
  // would write and its bounds (a clipped plot's cut's, kept with the cut), the decision, and each
  // Written draw's record, own: its maps composed with T(q0) in double and narrowed once. True when
  // the decision is Rebased (the draws written, culled or empty); false for the plain form. Impl's
  // rebase counters are the snapshot's and are not touched.
  eval::RebaseInput in;
  in.to_scene = eval::affine2(relative);  // the view map, every call: the seams' decisions read it
  std::shared_ptr<const eval::EvaluatedPath> cut;  // a clipped plot's, held while it is read
  if (n.geometry.kind == NodeGeometry::Kind::Path) {
    if (prep(i).clipped(n)) {
      const std::vector<eval::CutSeam>* seams = nullptr;  // the cut's, held with it
      cut = drawn_once(rn, map, &in.bounds, source_identity(i, k), &seams);
      if (!cut) return false;
      in.path = cut.get();
      in.seams = *seams;
    } else {
      in.path = n.geometry.path.get();
      if (!in.path) return false;
      in.bounds = n.local_bounds;
    }
  } else if (n.geometry.kind == NodeGeometry::Kind::PathResource) {
    if (drawn_inline(i))
      in.path = prep(i).ops_source_at(n).get();
    else
      in.data = prep(i).path_data_at(n);
    if (!in.path && !in.data) return false;
    in.bounds = n.local_bounds;
  } else if (n.geometry.kind == NodeGeometry::Kind::Trail) {
    // C3 V7's trail, as Realizer::rebased_draws: no held range draws nothing (no decision); shown
    // whole, its polyline as a resource; else the range materialised. Its bounds are the whole
    // polyline's (the switch's and the cull's superset).
    const std::optional<eval::TrailRange> range = eval::held_range(*prep(i).trail, n.geometry);
    if (!range) return false;
    if (range->whole()) {
      in.data = range->data;
    } else {
      cut = eval::materialise_trail(*range);
      in.path = cut.get();
    }
    in.bounds = n.local_bounds;
  } else {
    return false;
  }
  in.world = eval::affine2(transform);
  in.fill = fill.has_value();
  in.stroke = stroke.has_value();
  in.reach = stroke ? stroke_reach(prep(i).drawn(n), rn, Reader::W2) : 0;
  in.soft = n.paints && n.paints->edge ? n.paints->edge->widest() : 0;
  in.frame_size = e_.frame_size;
  in.form = form_;
  eval::RebaseDecision d = eval::decide_rebase(in);
  if (d.form != eval::RebaseDecision::Form::Rebased) return false;
  using Part = eval::RebaseDecision::Part;
  if (d.fill.part != Part::Written && d.stroke.part != Part::Written) return true;
  const std::array<double, 6>& to_scene = in.to_scene;
  auto write = [&](eval::RebaseDecision::Draw& draw, P color, float alpha, bool is_fill) {
    const std::optional<GeometryRef> geom = generated_at(k, draw.points);
    if (!geom) return;  // a Written part is never empty (decide_rebase)
    Draw2 r;
    if (!painted(r, n, i, color, alpha, &draw.q0, n.brightness)) return;
    r.entity = prep(i).entity;
    r.geometry = *geom;
    r.place = Place::Own;
    r.transform = affine2f(eval::rebased_affine(in.world, draw.q0));
    r.scene_map = affine2f(eval::rebased_affine(to_scene, draw.q0));
    r.opacity = opacity;
    if (is_fill) {
      r.fill_rule = prep(i).drawn(n).fill_rule;
    } else {
      r.fill_rule = S::FillRule::NonZero;  // a stroke is filled non-zero (snapshot.fbs)
      r.stroke = stroke_of(width, prep(i).drawn(n));
    }
    out.push_back(std::move(r));
  };
  if (d.fill.part == Part::Written) write(d.fill, P::FillColor, *fill, true);
  if (d.stroke.part == Part::Written) write(d.stroke, P::StrokeColor, *stroke, false);
  return true;
}

template <class R>
std::array<double, 4> Writer::switch_q(const R& r, const Scene& sc) const {
  // q = |L_1| (|L_2| ( ... (|L_n| v))), v = (p_x, p_y, 0, 1): the node's own local first, then each
  // ancestor's below the group (compare.h certifies_plain).
  const eval::Bounds& b = r.n.local_bounds;
  std::array<double, 4> q{std::max(std::fabs(b.min[0]), std::fabs(b.max[0])),
                          std::max(std::fabs(b.min[1]), std::fabs(b.max[1])), 0, 1};
  for (std::int32_t m = std::int32_t(r.i); m >= 0 && std::uint32_t(m) != e_.view_group; m = prep(std::uint32_t(m)).parent)
    q = switch_reach(node(sc, std::uint32_t(m)).local, q);
  return q;
}

ExactValues Writer::exact_values(std::uint32_t i, std::size_t k, bool bounds) {
  // The evaluator's own fold (scene.cpp run_step): from the view group's evaluated world and stroke
  // scale (the group is evaluated whenever it varies, W8), each node below it parent first,
  // world = below(parent's world, local) and stroke scale = parent's times its StrokeScale. The
  // locals and StrokeScale values are exact in any scene (they read nothing above their node).
  const Scene& sc = *scenes_[k];
  chain_.clear();
  for (std::int32_t m = std::int32_t(i); m >= 0 && std::uint32_t(m) != e_.view_group; m = prep(std::uint32_t(m)).parent)
    chain_.push_back(std::uint32_t(m));
  const NodeRef g = at(sc, e_.view_group);
  ExactValues out;
  out.check = ctx_.check;
  out.world = world(g, Reader::W8);
  out.stroke_scale = stroke_scale(g, Reader::W8);
  for (std::size_t x = chain_.size(); x-- > 0;) {
    const EvaluatedNode& m = node(sc, chain_[x]);
    out.world = eval::below(&out.world, m.local);
    out.stroke_scale = out.stroke_scale * m[P::StrokeScale][0];
  }
  const EvaluatedNode& n = node(sc, i);
  // The transform step's own rule for the world bounds (a geometry step writes the same after it);
  // where it writes none, the node's own (a node with no geometry and placed).
  if (bounds) out.bounds = prep(i).unplaced || !n.local_bounds.empty() ? eval::world_bounds(n.local_bounds, out.world) : n.bounds;
  if (ctx_.check) {
    // Bit for bit with the full evaluation at the scene's instant.
    const EvaluatedNode& f = full_node(i, k);
    const char* what = !same_bits(f.world, out.world)                 ? "world transform"
                       : !same_bits(f.stroke_scale, out.stroke_scale) ? "stroke scale"
                       : bounds && !same_bits(f.bounds, out.bounds)   ? "world bounds"
                                                                      : nullptr;
    if (what) exact_differs(i, k, what);
  }
  return out;
}

const EvaluatedNode& Writer::full_node(std::uint32_t i, std::size_t k) {
  if (k < ctx_.full.size()) return ctx_.full[k].nodes[i];
  if (own_full_.size() <= k) own_full_.resize(k + 1);
  if (!own_full_[k]) own_full_[k].emplace(e_.evaluate(times_[k]));
  return own_full_[k]->nodes[i];
}

void Writer::known_differs(std::uint32_t i, std::size_t k, const char* what) const {
  std::fprintf(stderr,
               "palladion: N1 frame %lld at %u shutter steps: node %u's %s held by its plain form (D19) differs from "
               "the one made again at step %zu\n",
               static_cast<long long>(ctx_.frame), ctx_.steps, i, what, k);
  std::abort();
}

void Writer::exact_differs(std::uint32_t i, std::size_t k, const char* what) const {
  std::fprintf(stderr,
               "palladion: N1 frame %lld at %u shutter steps: node %u's %s made on demand (D19) differs from "
               "the full evaluation at step %zu\n",
               static_cast<long long>(ctx_.frame), ctx_.steps, i, what, k);
  std::abort();
}

bool Writer::exceptional(std::uint32_t i, std::size_t k, const PlainForm& pf, bool certified,
                         std::optional<ExactValues>* made) {
  if (!step_header_ok_ || pf.per_step) return true;  // own by range, or decided per step
  if (!pf.switches || certified) return false;
  ++ctx_.counts->node_bound_tests;
  const Scene& sc = *scenes_[k];
  if (certifies_plain(world(at(sc, e_.view_group), Reader::W8), pf.q)) {
    ++ctx_.counts->node_bound_certified;
    return false;
  }
  ++ctx_.counts->exact_tests;
  ExactValues x = exact_values(i, k, false);
  // K5.d's cheap test reads the node's form, kind and local bounds, and the world given it; the node
  // goes as the scene holds it (inexact), so a read of its own world there aborts (D19's first trap).
  const bool exception = !keeps_plain(at(sc, i), x.world);
  if (exception && made) *made = std::move(x);
  return exception;
}

std::span<const Draw2> Writer::exact_draws(std::uint32_t i, std::size_t k, const PlainForm& pf,
                                           std::optional<ExactValues>* made) {
  ExactValues x;
  if (made && *made) {
    x = std::move(**made);
    const EvaluatedNode& n = node(*scenes_[k], i);
    x.bounds = prep(i).unplaced || !n.local_bounds.empty() ? eval::world_bounds(n.local_bounds, x.world) : n.bounds;
    if (ctx_.check && !same_bits(full_node(i, k).bounds, x.bounds)) exact_differs(i, k, "world bounds");
  } else {
    x = exact_values(i, k, true);
  }
  made_.clear();
  draws(NodeRef{node(*scenes_[k], i), i, true, &x}, times_[k], made_, scenes_[k], k, nullptr, nullptr,
        pf.per_step ? nullptr : &pf);
  ++ctx_.counts->exact_written;
  ctx_.counts->records_made += made_.size();
  return into_block();
}

FrameBlock& Writer::block() {
  if (!ctx_.block) ctx_.block = ctx_.blocks->take();
  return *ctx_.block;
}

std::span<const Draw2* const> Writer::order_in_block(const std::vector<const Draw2*>& list) {
  if (list.empty()) return {};
  const Draw2** at = block().array<const Draw2*>(list.size());
  std::copy(list.begin(), list.end(), at);
  return {at, list.size()};
}

std::optional<GeometryRef> Writer::generated_at(std::size_t k, const S::InlinePathT& path) {
  if (k >= scenes_.size() || !ctx_.blocks) return generated(path);
  if (path.verbs.empty()) return std::nullopt;
  Path32* p = place_path32(block(), path);
  ctx_.paths->add(p->verbs, p->points, &p->hash, p->widths);
  return GeometryRef::generated({std::shared_ptr<const Path32>(), p});  // holds nothing: it is the block's
}

std::optional<GeometryRef> Writer::generated_at(std::size_t k, const eval::EvaluatedPath& path) {
  eval::narrowed_path(path, narrow_);
  return generated_at(k, narrow_);
}

void Writer::hash_paths() {
  if (unhashed_.empty()) return;
  ctx_.paths->finish();
  for (Draw2* d : unhashed_) d->geometry.hash = d->geometry.path->hash;
  unhashed_.clear();
}

std::span<const Draw2> Writer::into_block() {
  if (!placed_.draws.empty()) return std::exchange(placed_, {}).draws;
  if (made_.empty()) return {};
  FrameBlock& b = block();
  Draw2* at = b.array<Draw2>(made_.size());
  for (std::size_t x = 0; x < made_.size(); ++x) {
    Draw2* d = new (at + x) Draw2(std::move(made_[x]));
    // What it shares from outside the block is let go with the block: a path (a memo's, a constant one's), the drawing at
    // rest it lies on, what a shader paints it with, and by its paint, which is its own and goes in the block too, a list of stops
    // or a blurred picture.
    const bool in_block = holds_nothing(d->geometry.path);
    if (in_block) unhashed_.push_back(d);
    if ((d->geometry.path && !in_block) || d->rest || shader_of(*d)) b.owns(d);
    if (d->gradient) d->gradient = b.make(Gradient(*d->gradient));
    if (d->picture) d->picture = b.make(PictureUse(*d->picture));
    if (d->field) d->field = b.make(FieldUse(*d->field));
    if (d->form) d->form = b.make(FormUse(*d->form));
    if (d->edge) d->edge = b.make(EdgeUse(*d->edge));
  }
  return {at, made_.size()};
}

void Writer::written(Kept::Node& kn, bool cut) {
  const bool finite = !placed_.draws.empty() && placed_.finite;  // as copies() found
  const std::span<const Draw2> r = into_block();
  kn.finite = finite || finite_draws(r);
  kn.in_view = std::any_of(r.begin(), r.end(), [](const Draw2& d) { return d.place == Place::InView; });
  kn.inline_ = cut;
  kn.written = true;
  kn.made_at = ctx_.clock->advance;
  kn.draws = {std::shared_ptr<const Draw2>(), r.data()};
  kn.count = std::uint32_t(r.size());
  kn.block = r.empty() ? 0 : ctx_.block_serial;
  ctx_.counts->records_made += r.size();
}

void Writer::keep(Kept::Node& kn, const Kept::Node* before) {
  if (!kn.block || kn.block == ctx_.block_serial) return;
  kn.block = 0;
  if (before && before->written && !before->block && before->made_at == kn.made_at && before->inline_ == kn.inline_ &&
      before->plain == kn.plain) {
    kn.draws = before->draws;  // the step before kept the same record
    return;
  }
  const std::span<const Draw2> r = kn.records();
  auto own = std::make_shared<std::vector<Draw2>>(r.begin(), r.end());
  // What several draws name is one value again: a node's fill and stroke one path, a Copies' draws of a shape all of it.
  std::unordered_map<const void*, std::shared_ptr<const void>> moved;
  const void* last = nullptr;
  std::shared_ptr<const void> last_moved;
  const auto move = [&]<class T>(std::shared_ptr<const T>& p) {
    if (!p) return;
    if (p.get() != last) {
      last = p.get();
      std::shared_ptr<const void>& to = moved[last];
      if (!to) to = std::make_shared<const T>(*p);
      last_moved = to;
    }
    p = std::static_pointer_cast<const T>(last_moved);
  };
  for (Draw2& d : *own) {
    move(d.gradient), move(d.picture), move(d.field), move(d.form), move(d.edge);
    if (holds_nothing(d.geometry.path)) move(d.geometry.path);
  }
  ctx_.counts->records_moved += own->size();
  const Draw2* at = own->data();
  kn.draws = {std::move(own), at};
}

eval::Mat4 Writer::to_view_group(const Scene& sc, std::uint32_t i) {
  // A resident node's locals, and those of every node below the group above it, never vary (else its
  // transform step would), so its map made at open is its map at every instant.
  if (const std::int32_t at = o_.scene_map_at[i]; at >= 0) return o_.scene_maps[std::size_t(at)];
  if (is_resident(sc)) {
    const std::int32_t at = o_.scene_map_at[i];
    if (at < 0) {
      std::fprintf(stderr, "palladion: N1 would write into the shared resident scene (node %u)\n", i);
      std::abort();
    }
    return o_.scene_maps[std::size_t(at)];
  }
  return e_.relative(sc, i, e_.view_group, eval::Activation{});
}

eval::Mat4 Writer::view_map(const Scene& sc, std::uint32_t i, std::size_t k) {
  const std::int32_t slot = o_.draw_slot[i];
  if (is_resident(sc) || k >= scenes_.size() || k >= ctx_.kept.size() || slot < 0 || !ctx_.clock ||
      ctx_.clock->local_at.empty())
    return to_view_group(sc, i);
  Kept& kept = *ctx_.kept[k];
  const Clock& clock = *ctx_.clock;
  Kept::Node& kn = kept.nodes[std::size_t(slot)];
  bool holds = kn.has_map;
  // Every local the map multiplies: the node's and its ancestors' below the view group.
  for (std::int32_t m = std::int32_t(i); holds && m >= 0 && std::uint32_t(m) != e_.view_group;
       m = prep(std::uint32_t(m)).parent) {
    const eval::NodePrep& p = prep(std::uint32_t(m));
    const std::int32_t at = o_.place[std::size_t(m)];  // a node no step of which can vary holds
    holds = (at < 0 || clock.local_at[std::size_t(at)] <= kn.map_at) && p.layout.empty() && p.travels.empty();
  }
  if (holds) {
    ++ctx_.counts->scene_maps_kept;
    if (ctx_.check && !same_bits(kn.map, to_view_group(sc, i))) {
      std::fprintf(stderr,
                   "palladion: N1 frame %lld at %u shutter steps: node %u's kept scene map differs from one made "
                   "again\n",
                   static_cast<long long>(ctx_.frame), ctx_.steps, i);
      std::abort();
    }
    return kn.map;
  }
  kn.map = to_view_group(sc, i);
  kn.map_at = clock.advance;
  kn.has_map = true;
  return kn.map;
}

namespace {

using Piece = Kept::Piece;

/// The draws two lists of pieces share from their front (or, `back`, from their end): pieces of
/// the same source at the same place hold the same records, a record written again aside.
std::size_t common(std::span<const Piece> a, std::span<const Piece> b, bool back) {
  std::size_t i = 0, j = 0, oa = 0, ob = 0, out = 0;
  auto at = [&](std::span<const Piece> v, std::size_t x) -> const Piece& { return back ? v[v.size() - 1 - x] : v[x]; };
  while (i < a.size() && j < b.size()) {
    const Piece& p = at(a, i);
    const Piece& q = at(b, j);
    if (oa == p.size) {
      ++i, oa = 0;
      continue;
    }
    if (ob == q.size) {
      ++j, ob = 0;
      continue;
    }
    const std::size_t pa = back ? p.start + p.size - 1 - oa : p.start + oa;
    const std::size_t qb = back ? q.start + q.size - 1 - ob : q.start + ob;
    if (p.id != q.id || pa != qb) break;
    const std::size_t step = std::min(p.size - oa, q.size - ob);
    out += step, oa += step, ob += step;
  }
  return out;
}

}  // namespace

bool Writer::adopt(std::uint32_t i, std::size_t slot, std::size_t k, bool cut, Kept& kept, Kept::Node& kn,
                   const Scene& sc) {
  // The step before's record of the node, taken where it passes the test a step's own kept record
  // passes: nothing it reads ran since it was written, the same route, and if it moved since that
  // step saw it, still_holds. Its block is the same record the scene would write now, so a step
  // whose scene moved little from the one before writes only what moved (a first frame's steps
  // after its first, above all).
  const Kept& from = *ctx_.kept[k - 1];
  const Kept::Node& p = from.nodes[slot];
  const Clock& clock = *ctx_.clock;
  if (!p.written || !there(p) || clock.changed_at[slot] > p.made_at || p.inline_ != cut) return false;
  if (clock.moves && clock.moved_at[slot] > from.walked_at) {
    ++ctx_.counts->still_holds_calls;
    if (!(carry_ ? still_holds(i, clock, p, sc) : still_holds_exact(i, clock, p, sc))) return false;
  }
  kn = p;
  ctx_.counts->records_adopted += p.count;
  if (p.plain) {  // D19: its plain form with it; its stretch's maximum is made again with this q
    if (kept.plains.empty()) kept.plains.resize(kept.nodes.size());
    kept.plains[slot] = from.plains[slot];
    if (const std::uint32_t g = o_.node_stretch[i]; g != OpenedScene::Impl::kNoStretch && g < kept.node_stretches.size())
      kept.node_stretches[g].valid = false;
  }
  return true;
}

std::shared_ptr<const OverlayStep> Writer::overlay_step(std::size_t k) {
  const auto t0 = std::chrono::steady_clock::now();
  const Scene& sc = *scenes_[k];
  Kept& kept = *ctx_.kept[k];
  Clock& clock = *ctx_.clock;
  WorkerCounts& counts = *ctx_.counts;
  // compare.h's range, the header's half: one test of the step's header (a camera frame's only
  // range work); outside its budget every draw in view of the step is written own.
  if (e_.view_group != eval::kWorldFrame) {
    const detail::HeaderRange h = header_in_range(sc);
    step_header_ok_ = h.transform && h.scale;
  }
  std::vector<const Draw2*> list;
  list.reserve(kept.length);
  std::vector<std::shared_ptr<const void>> blocks;  // the records kept from earlier frames, each its own
  bool in_view = false;  // a draw of the list is in view: the step carries a header (header_of)
  // The list's pieces in order (Kept::pieces), and where records were written again.
  std::vector<Piece> pieces;
  pieces.reserve(kept.pieces.size());
  std::vector<std::pair<std::size_t, std::size_t>> fresh_at;  // (first position, count)
  std::vector<std::uint32_t> walked;  // under the self-check: the nodes drawn, in order
  auto piece = [&](std::uint64_t id, std::uint32_t start, std::size_t size) {
    if (size) pieces.push_back({id, start, std::uint32_t(size)});
  };
  // D19: the stretches of owned nodes (OpenedScene::Impl::node_stretch) and whether node i's
  // stretch certifies its plain form at this step: the maximum of the members' q over the plain
  // forms kept now (members not yet written are left out; writing one makes it stale, so a node's
  // own q is always in it when it is used), tested once per advance of this scene. A node written
  // again at this step (`fresh`) is decided on its own bound, and a stale maximum is made again at
  // most once an advance (else its node too is decided on its own bound): linear in the stretch
  // on the frames that rewrite it (a first frame, a moving ancestor) as on the settled ones.
  auto node_stretches = [&]() -> std::vector<Kept::NodeStretch>& {
    if (kept.node_stretches.empty() && o_.stretch_starts.size() > 1)
      kept.node_stretches.resize(o_.stretch_starts.size() - 1);
    return kept.node_stretches;
  };
  auto stretch_certifies = [&](std::uint32_t i, const PlainForm& pf, bool fresh) {
    if (fresh || !ctx_.stretch_bound || !step_header_ok_ || pf.per_step || !pf.switches) return false;
    const std::uint32_t g = o_.node_stretch[i];
    if (g == OpenedScene::Impl::kNoStretch) return false;
    Kept::NodeStretch& st = node_stretches()[g];
    if (!st.valid) {
      if (st.made_at == clock.advance) return false;  // made once at this advance already
      st.q = {};
      for (std::uint32_t at = o_.stretch_starts[g]; at < o_.stretch_starts[g + 1]; ++at) {
        const std::size_t ms = std::size_t(o_.draw_slot[o_.stretch_nodes[at]]);
        ++counts.stretch_members_read;
        if (!kept.nodes[ms].plain) continue;
        const PlainForm& mf = kept.plains[ms];
        if (mf.per_step || !mf.switches) continue;
        for (std::size_t j = 0; j < 4; ++j) {  // a NaN is kept: it never certifies
          double& x = st.q[j];
          const double v = mf.q[j];
          x = std::isnan(x) || std::isnan(v) ? std::numeric_limits<double>::quiet_NaN() : std::max(x, v);
        }
      }
      st.valid = true;
      st.made_at = clock.advance;
      st.tested_at = ~std::uint64_t(0);
    }
    if (st.tested_at != clock.advance) {
      st.certified = certifies_plain(world(at(sc, e_.view_group), Reader::W8), st.q);
      ++(st.certified ? counts.stretches_certified : counts.stretches_tested);
      st.tested_at = clock.advance;
    }
    return st.certified;
  };
  // D19: node i's draws at this step from its exact values (`made`: those its decision made), in its
  // records' place (written). Its piece is its exact draws' own, so a list that held them at the
  // previous instant never shares a group with the plain draws in their place (common()).
  auto emit_exact = [&](std::uint32_t i, const PlainForm& pf, std::optional<ExactValues>* made) {
    const std::span<const Draw2> x = exact_draws(i, k, pf, made);
    finite_ = finite_ && finite_draws(x);
    ++counts.presence_reads;
    in_view = in_view || std::any_of(x.begin(), x.end(), [](const Draw2& d) { return d.place == Place::InView; });
    piece(Kept::kExactPiece | i, 0, x.size());
    if (x.empty()) return;
    fresh_at.emplace_back(list.size(), x.size());
    for (const Draw2& d : x) list.push_back(&d);
  };
  auto emit = [&](std::uint32_t i) {
    const eval::NodePrep& p = prep(i);
    if (!p.paints_2d() || p.embedding != S::Embedding::Screen) return;
    if (ctx_.check) walked.push_back(i);
    if (o_.record_resident[i]) {
      // The walk holds a node with resident records only in a run (open.cpp: a Node item has none,
      // and a Check item's paint step varies, so its node does).
      std::fprintf(stderr, "palladion: N1's paint walk reached node %u, whose records are resident, outside a run\n", i);
      std::abort();
    }
    // A varying node: its records from this scene's previous instant unless a step of it ran
    // since, or something else they read changed (Kept); else written again into a block of its own.
    const std::size_t slot = std::size_t(o_.draw_slot[i]);
    Kept::Node& kn = kept.nodes[slot];
    const bool cut = drawn_inline(i);
    const auto holds = [&] {
      ++counts.still_holds_calls;
      if (!ctx_.time) return still_holds(i, clock, kn, sc);
      const auto a = std::chrono::steady_clock::now();
      const bool held = still_holds(i, clock, kn, sc);
      counts.still_holds_ns +=
          std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count());
      return held;
    };
    const bool inexact = !o_.inexact.empty() && o_.inexact[i];
    bool fresh = false;  // its block written again at this step
    if (kn.written && there(kn) && clock.changed_at[slot] <= kn.made_at && kn.inline_ == cut &&
        (!clock.moves || clock.moved_at[slot] <= kept.walked_at || holds())) {
      counts.records_kept += kn.count;
      keep(kn, k ? &ctx_.kept[k - 1]->nodes[slot] : nullptr);
    } else if (k > 0 && adopt(i, slot, k, cut, kept, kn, sc)) {
      fresh = true;  // a record of the step before: its leaves are made again here
      keep(kn, nullptr);
    } else if (inexact) {
      // D19: the plain form, which reads no world; each step decides whether it is drawn so.
      made_.clear();
      PlainForm pf;
      const std::size_t u = unresolved_.size();
      draws(at(sc, i), times_[k], made_, &sc, k, nullptr, &pf);
      kn.unresolved = unresolved_.size() > u;  // a picture's: a path of its own that is not complete is drawn per step
      unresolved_.resize(u);
      if (kept.plains.empty()) kept.plains.resize(kept.nodes.size());
      kept.plains[slot] = pf;
      kn.plain = true;
      if (const std::uint32_t g = o_.node_stretch[i]; g != OpenedScene::Impl::kNoStretch)
        node_stretches()[g].valid = false;  // stale: its maximum is made again with this q
      kn.rebased = kn.by_width = kn.by_range = false;
      written(kn, cut);
      fresh = true;
    } else {
      made_.clear();
      const std::size_t u = unresolved_.size();
      draws(at(sc, i), times_[k], made_, &sc, k);
      kn.plain = false;
      kn.unresolved = unresolved_.size() > u;
      unresolved_.resize(u);
      // Written past the plain test (re-based, culled or empty, or plain by decide_rebase): the
      // record read the world, so it is written again at the next step (still_holds).
      kn.rebased = !keeps_plain(at(sc, i), world(at(sc, i), Reader::W1));
      kn.by_width = prep(i).in_view && node(sc, i).geometry.path && !node(sc, i).geometry.path->complete;
      kn.by_range = drew_by_range_;
      written(kn, cut);
      fresh = true;
    }
    if (std::optional<ExactValues> made;
        kn.plain && exceptional(i, k, kept.plains[slot], stretch_certifies(i, kept.plains[slot], fresh), &made)) {
      kn.exact_shown = true;
      return emit_exact(i, kept.plains[slot], &made);
    }
    // Its leaves are made again where its block was written, or where the step before drew its
    // exact draws in its place.
    if ((fresh || kn.exact_shown) && kn.count) fresh_at.emplace_back(list.size(), kn.count);
    kn.exact_shown = false;
    if (kn.unresolved) unresolved_.emplace_back(i, times_[k]);
    finite_ = finite_ && kn.finite;
    ++counts.presence_reads;
    in_view = in_view || (kn.count && kn.in_view);
    piece(i, 0, kn.count);
    for (const Draw2& d : kn.records()) list.push_back(&d);
    if (kn.count && !kn.block) blocks.push_back(kn.draws);  // kept: its own memory
  };
  // D19: which of a run's kept stretches this step does not certify by their bound, each tested once
  // per run item (the walk goes into a mover's segment in the middle of a run, and that segment's
  // runs take theirs while the outer run's are still to be read); `all`: the step's header is out of
  // its range, so every place not exact is drawn own.
  struct RunPlan {
    bool all = false;
    std::vector<char> failing;  // by stretch
  };
  auto plan_of = [&](const RunForm& f) {
    RunPlan plan;
    if (f.inexact.empty()) return plan;
    if (!step_header_ok_) {
      plan.all = true;
      return plan;
    }
    plan.failing.assign(f.stretches.size(), 1);
    if (!ctx_.stretch_bound) return plan;
    const std::span<const double, 16> header = world(at(sc, e_.view_group), Reader::W8);
    for (std::size_t g = 0; g < f.stretches.size(); ++g) {
      const bool certified = certifies_plain(header, f.stretches[g].q);
      ++(certified ? counts.stretches_certified : counts.stretches_tested);
      plan.failing[g] = !certified;
    }
    return plan;
  };
  // Nodes [from, to) of run `run` (by their place in it), appended as one stretch of its records.
  auto run_part = [&](std::uint32_t run, const RunRecords& r, std::uint32_t from, std::uint32_t to) {
    if (from == to) return;
    const std::uint32_t d0 = from ? r.ends[from - 1] : 0, d1 = r.ends[to - 1];
    for (std::uint32_t x : r.unresolved)
      if (x >= from && x < to) unresolved_.emplace_back(o_.run_nodes[o_.run_starts[run] + x], times_[k]);
    finite_ = finite_ && r.finite;
    piece(Kept::kRunPiece | run, d0, d1 - d0);
    list.insert(list.end(), r.draws.begin() + d0, r.draws.begin() + d1);
    ++counts.presence_reads;
    in_view = in_view || r.view_ends[to - 1] > (from ? r.view_ends[from - 1] : 0);
    if (ctx_.check)
      walked.insert(walked.end(), o_.run_nodes.begin() + o_.run_starts[run] + from,
                    o_.run_nodes.begin() + o_.run_starts[run] + to);
  };
  // Nodes [from, to) of a run drawn plain. A run without D19's exceptions, a run whose records are
  // realized, and a span of at least kStretch places (or the whole run) go as one stretch of the run's
  // records, realized whole if they are not yet. A shorter span among exceptions goes node by node,
  // each node's records realized when first drawn so (a deep zoom draws few of them plain, and the
  // narrowing of the others is never made).
  auto plain_part = [&](std::uint32_t run, const RunForm& f, std::uint32_t from, std::uint32_t to) {
    if (from == to) return;
    const std::uint32_t base = o_.run_starts[run], n = o_.run_starts[run + 1] - base;
    if (const RunRecords* r = ctx_.resident->runs[run].get(); r || f.inexact.empty() || to - from >= kStretch ||
                                                              (from == 0 && to == n))
      return run_part(run, r ? *r : resident_run(run), from, to);
    for (std::uint32_t x = from; x < to; ++x) {
      const std::uint32_t i = o_.run_nodes[base + x];
      const NodeRecords& nr = resident_records(i);
      if (nr.unresolved) unresolved_.emplace_back(i, times_[k]);
      finite_ = finite_ && nr.finite;
      piece(i, 0, nr.draws.size());
      for (const Draw2& d : nr.draws) list.push_back(&d);
      in_view = in_view || nr.in_view;
      if (ctx_.check) walked.push_back(i);
      ++counts.run_nodes_appended;
    }
    ++counts.presence_reads;
  };
  // Nodes [from, to) of run `run`, each place this step does not draw as its plain form says drawn
  // from its exact values where it is decided, in order: those decided per step (or every place not
  // exact, under a header out of range), and in a stretch its bound did not certify, each node tested
  // on its own bound and then on its exact world. Nothing is kept per place between the decision and
  // the draw, and a node is read only through its form until it is drawn plain.
  auto run_span = [&](std::uint32_t run, const RunForm& f, const RunPlan& plan, std::uint32_t from,
                      std::uint32_t to) {
    const std::uint32_t base = o_.run_starts[run];
    std::uint32_t cur = from;  // the first place not yet appended
    // The node at index `idx` of the run's form drawn from its exact values, after the places before it.
    auto exception = [&](std::uint32_t idx, std::optional<ExactValues>* made) {
      const std::uint32_t x = f.inexact[idx];
      plain_part(run, f, cur, x);
      const std::uint32_t i = o_.run_nodes[base + x];
      if (ctx_.check) walked.push_back(i);
      emit_exact(i, f.forms[idx], made);
      cur = x + 1;
    };
    // The first index of `inexact` in [lo, hi) whose place is at least `x`.
    auto index_at = [&](std::uint32_t lo, std::uint32_t hi, std::uint32_t x) {
      return std::uint32_t(std::lower_bound(f.inexact.begin() + lo, f.inexact.begin() + hi, x) - f.inexact.begin());
    };
    const std::uint32_t n_inexact = std::uint32_t(f.inexact.size());
    if (plan.all) {
      for (std::uint32_t idx = index_at(0, n_inexact, from); idx < n_inexact && f.inexact[idx] < to; ++idx)
        exception(idx, nullptr);
    } else if (n_inexact) {
      auto ps = std::partition_point(f.per_step.begin(), f.per_step.end(),
                                     [&](std::uint32_t idx) { return f.inexact[idx] < from; });
      auto st = std::partition_point(f.stretches.begin(), f.stretches.end(),
                                     [&](const RunForm::Stretch& g) { return g.to <= from; });
      std::uint32_t y = from;  // the first place not yet decided
      for (;;) {
        const std::uint32_t next = ps != f.per_step.end() && f.inexact[*ps] < to ? f.inexact[*ps] : to;
        // The failing stretches' places in [y, next), node by node.
        for (; st != f.stretches.end() && st->from < next; ++st) {
          if (plan.failing[std::size_t(st - f.stretches.begin())]) {
            const std::uint32_t hi = std::min(next, st->to);
            for (std::uint32_t idx = index_at(st->first, st->last, std::max(y, st->from));
                 idx < st->last && f.inexact[idx] < hi; ++idx) {
              const PlainForm& pf = f.forms[idx];
              if (pf.per_step || !pf.switches) continue;
              const std::uint32_t i = o_.run_nodes[base + f.inexact[idx]];
              if (std::optional<ExactValues> made; exceptional(i, k, pf, false, &made)) exception(idx, &made);
            }
          }
          if (st->to > next) break;  // the stretch goes on past the next place decided per step
        }
        if (next == to) break;
        exception(*ps, nullptr);
        y = f.inexact[*ps] + 1;
        ++ps;
      }
    }
    plain_part(run, f, cur, to);
  };

  const std::size_t walk_epoch = o_.walk_epoch(ctx_.frame);
  const std::vector<Insert> inserts = place_movers(sc, walk_epoch);

  // The walk: a segment's items in order, each mover's segment where it was placed. A run of
  // resident nodes is appended whole, or split where a mover goes inside it; the scene is read
  // only where visibility can vary.
  using W = OpenedScene::Impl::Walk::Kind;
  const std::span<const OpenedScene::Impl::WalkRange> visit = o_.walk_at(walk_epoch);
  auto walk = [&](auto&& self, std::uint32_t seg) -> void {
    const OpenedScene::Impl::Segment& sg = o_.segments[seg];
    auto c = std::lower_bound(inserts.begin(), inserts.end(), seg,
                              [](const Insert& x, std::uint32_t s) { return x.segment < s; });
    auto place = [&](std::uint32_t upto) {
      while (c != inserts.end() && c->segment == seg && c->gap.at <= upto) {
        ++counts.paint_visits;
        const std::uint32_t mover = (c++)->mover;
        self(self, o_.movers[mover].segment);
      }
    };
    // Only the stretches of the segment this frame visits (Impl::walk_ranges): an outermost item absent over
    // the frame's epoch is hidden at its every instant, and skipped with its subtree as a hidden one is.
    auto rg = std::partition_point(visit.begin(), visit.end(),
                                          [&](const OpenedScene::Impl::WalkRange& r) { return r.end <= sg.walk_begin; });
    for (std::uint32_t w = sg.walk_begin;;) {
      while (rg != visit.end() && rg->end <= w) ++rg;
      if (rg == visit.end()) break;
      w = std::max(w, rg->begin);
      if (w >= sg.walk_end) break;
      const auto& item = o_.walk[w];
      place(item.at);
      ++counts.paint_visits;
      if (item.kind == W::Run) {
        const RunForm& r = resident_run_form(item.index);
        if (ctx_.resident->runs[item.index].get()) ++counts.resident_reads;  // its records, read (once an item)
        const RunPlan plan = plan_of(r);
        const std::uint32_t base = o_.run_starts[item.index], n = o_.run_starts[item.index + 1] - base;
        const std::uint32_t* pos = o_.run_pos.data() + base;
        std::uint32_t from = 0;
        while (c != inserts.end() && c->segment == seg && c->gap.at <= pos[n - 1]) {
          const std::uint32_t to = std::uint32_t(std::lower_bound(pos + from, pos + n, c->gap.at) - pos);
          run_span(item.index, r, plan, from, to);
          from = to;
          place(c->gap.at);
        }
        run_span(item.index, r, plan, from, n);
      } else if (item.kind == W::Check &&
                 (!o_.varies->present_at(item.index, ctx_.frame) || !node(sc, item.index).visible)) {
        // Hidden: its subtree is skipped, and the movers placed inside it (each dropped already by
        // its hidden ancestor) with it.
        const std::uint32_t end = o_.paint_list[item.at].end;
        while (c != inserts.end() && c->segment == seg && c->gap.at < end) ++c;
        w = item.end;
        continue;
      } else {
        emit(item.index);
      }
      ++w;
    }
    place(sg.end);
  };
  walk(walk, 0);
  kept.walked_at = clock.advance;  // a slot not visited is hidden here, and stamped when it shows again
  if (ctx_.check) {
    // The order every renderer reads, unchanged (binding, C12's writer 2026-12-12): the walk's
    // nodes are those of the sort-everything walk (paint()) of this step's scene, in its order.
    // A node not present at the frame is hidden at its every instant, whatever the stale visibility a worker's scene
    // holds for it (the presence row): left out, with its subtree, which is not present either.
    std::vector<std::uint32_t> sorted;
    paint(sc, e_.roots, [&](std::uint32_t i) {
      const eval::NodePrep& p = prep(i);
      if (p.paints_2d() && p.embedding == S::Embedding::Screen && o_.varies->present_at(i, ctx_.frame)) sorted.push_back(i);
    }, [](std::uint32_t) {});
    if (sorted != walked) {
      std::size_t at = 0;
      while (at < sorted.size() && at < walked.size() && sorted[at] == walked[at]) ++at;
      std::fprintf(stderr,
                   "palladion: N1 frame %lld at %u shutter steps: overlay step %zu's paint walk differs from the "
                   "sorted walk at draw node %zu of %zu (walk %zu nodes): node %lld, sorted %lld\n",
                   static_cast<long long>(ctx_.frame), ctx_.steps, k, at, sorted.size(), walked.size(),
                   at < walked.size() ? static_cast<long long>(walked[at]) : -1LL,
                   at < sorted.size() ? static_cast<long long>(sorted[at]) : -1LL);
      std::abort();
    }
  }
  // A resident record the list points into lives in the frame's generation, which the description's
  // one pin holds (detail::ResidentHold): the step takes no reference of its own to it.
  const auto t1 = std::chrono::steady_clock::now();
  hash_paths();
  // L2 over the list's leaves of four (form A, D18). Hashed again: the groups over the stretch
  // between the common prefix and suffix of this list's pieces and the previous instant's (or from
  // the prefix on, when the length changed), whole; and the groups holding a record written again,
  // whole the first time and then by the leaves of the records written, from the leaves the group
  // keeps (Kept::leaves); every group the first time. A group is kGroupRecords records by position.
  constexpr std::size_t kGroupRecords = kLeafGroup * kLeafRecords;
  const std::size_t n = list.size(), leaves = leaf4_count(n), groups = leaf_groups(leaves);
  counts.overlay_groups += groups;
  std::vector<char> whole(groups, kept.has_list ? 0 : 1);  // by group: every leaf made again
  if (kept.has_list) {
    const std::size_t prefix = common(kept.pieces, pieces, false);
    if (prefix < n || kept.length != n) {
      const std::size_t end = kept.length == n ? n - common(kept.pieces, pieces, true) : n;
      if (end > prefix)
        std::fill(whole.begin() + std::ptrdiff_t(prefix / kGroupRecords),
                  whole.begin() + std::ptrdiff_t((end - 1) / kGroupRecords + 1), 1);
      else if (groups && kept.length != n)
        whole[groups - 1] = 1;  // a shorter last group
    }
  }
  kept.groups.resize(groups);
  kept.leaves.resize(groups);
  std::vector<char> holds(groups, 0);  // by group: holds a record written again
  std::vector<char> stale(groups, 0);
  for (const auto& [at, count] : fresh_at)
    for (std::size_t g = at / kGroupRecords; g <= (at + count - 1) / kGroupRecords; ++g) holds[g] = 1;
  for (std::size_t g = 0; g < groups; ++g) {
    if (holds[g] && kept.leaves[g].empty()) whole[g] = 1;
    stale[g] = whole[g] || holds[g];
  }
  // The leaves to make, ascending, at once (the many-input routine's batches span groups): a whole
  // group's every leaf, and in another group the leaves of its records written again (`fresh_at`
  // is in list order).
  std::vector<std::size_t> part;
  for (const auto& [r, count] : fresh_at)
    for (std::size_t l = r / kLeafRecords; l <= (r + count - 1) / kLeafRecords; ++l)
      if (!whole[l / kLeafGroup] && (part.empty() || part.back() != l)) part.push_back(l);
  std::vector<std::size_t> at;
  for (std::size_t g = 0, y = 0; g < groups; ++g)
    if (whole[g]) {
      for (std::size_t l = g * kLeafGroup; l < std::min(leaves, (g + 1) * kLeafGroup); ++l) at.push_back(l);
    } else {
      for (; y < part.size() && part[y] / kLeafGroup == g; ++y) at.push_back(part[y]);
    }
  std::vector<Hash> made(at.size());
  const RecordEncoder encode = [&list](std::size_t r, std::uint8_t* out) { return encode_draw2(*list[r], out); };
  // The worker's hasher; one of the writer's own only where it has none (a tool's or a test's writer).
  std::optional<Leaf4Hasher> local;
  (ctx_.leaves ? *ctx_.leaves : local.emplace()).hash(n, at, encode, made.data());
  counts.overlay_leaves_hashed += at.size();
  // Each group's leaves: kept ones updated in place, a whole group's from `made` (kept when the
  // group holds a record written again, dropped otherwise).
  std::size_t x = 0;  // into `at` and `made`, in order
  for (std::size_t g = 0; g < groups; ++g) {
    if (!stale[g]) continue;
    const std::size_t first = g * kLeafGroup, count = std::min(leaves, first + kLeafGroup) - first;
    std::vector<Hash>& keep = kept.leaves[g];
    if (whole[g]) {
      if (holds[g]) {
        keep.assign(made.begin() + std::ptrdiff_t(x), made.begin() + std::ptrdiff_t(x + count));
        kept.groups[g] = leaf_group_hash(std::span<const Hash>(keep).first(count));
      } else {
        keep.clear();
        keep.shrink_to_fit();
        kept.groups[g] = leaf_group_hash(std::span<const Hash>(made).subspan(x, count));
      }
      x += count;
    } else {
      while (x < at.size() && at[x] < first + count) {
        keep[at[x] - first] = made[x];
        ++x;
      }
      kept.groups[g] = leaf_group_hash(std::span<const Hash>(keep).first(count));
    }
    ++counts.overlay_groups_hashed;
  }
  kept.pieces = std::move(pieces);
  kept.length = n;
  kept.has_list = true;
  const Hash hash = list_root(kDraw2ListDomain, leaves, kept.groups);
  if (ctx_.check && hash != overlay_list_hash(list)) {
    std::fprintf(stderr,
                 "palladion: N1 frame %lld at %u shutter steps: overlay step %zu's list hash differs from the one "
                 "made from scratch (a group or a leaf not hashed again)\n",
                 static_cast<long long>(ctx_.frame), ctx_.steps, k);
    std::abort();
  }
  if (ctx_.check &&
      in_view != std::any_of(list.begin(), list.end(), [](const Draw2* d) { return d->place == Place::InView; })) {
    std::fprintf(stderr,
                 "palladion: N1 frame %lld at %u shutter steps: overlay step %zu's header presence differs from its "
                 "list's (a record's or a run's presence not made with it)\n",
                 static_cast<long long>(ctx_.frame), ctx_.steps, k);
    std::abort();
  }
  std::optional<OverlayHeader> h = header_of(k, in_view);
  auto out = make_overlay_step(order_in_block(list), std::move(blocks), h, hash);
  if (!e_.grouped.empty())
    if (auto groups = groups_of(kept.pieces, sc); !groups.empty()) out = with_groups(std::move(out), std::move(groups));
  const auto t2 = std::chrono::steady_clock::now();
  counts.overlay_ns += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t2 - t0).count());
  counts.overlay_hash_ns += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t2 - t1).count());
  return out;
}

// The walk of a frame with no inexact node (carry_ off): overlay_step as it stood before D19, written
// apart so that its per-node path (the kept record's test, still_holds_exact, draws of an ExactRef,
// the list's pieces) and a run's (its records appended whole) stay in one body, with no D19 test, run
// form or plan; overlay_step's walk on such a frame writes the same list.
std::shared_ptr<const OverlayStep> Writer::overlay_step_exact(std::size_t k) {
  const auto t0 = std::chrono::steady_clock::now();
  const Scene& sc = *scenes_[k];
  Kept& kept = *ctx_.kept[k];
  Clock& clock = *ctx_.clock;
  WorkerCounts& counts = *ctx_.counts;
  // compare.h's range, the header's half: one test of the step's header (a camera frame's only
  // range work); outside its budget every draw in view of the step is written own.
  if (e_.view_group != eval::kWorldFrame) {
    const detail::HeaderRange h = header_in_range(sc);
    step_header_ok_ = h.transform && h.scale;
  }
  std::vector<const Draw2*> list;
  list.reserve(kept.length);
  std::vector<std::shared_ptr<const void>> blocks;  // the records kept from earlier frames, each its own
  bool in_view = false;  // a draw of the list is in view: the step carries a header (header_of)
  // The list's pieces in order (Kept::pieces), and where records were written again.
  std::vector<Piece> pieces;
  pieces.reserve(kept.pieces.size());
  std::vector<std::pair<std::size_t, std::size_t>> fresh_at;  // (first position, count)
  std::vector<std::uint32_t> walked;  // under the self-check: the nodes drawn, in order
  auto piece = [&](std::uint64_t id, std::uint32_t start, std::size_t size) {
    if (size) pieces.push_back({id, start, std::uint32_t(size)});
  };
  auto emit = [&](std::uint32_t i) {
    const eval::NodePrep& p = prep(i);
    if (!p.paints_2d() || p.embedding != S::Embedding::Screen) return;
    if (o_.record_resident[i]) {
      if (p.layered) return;  // its item only says whether it stands apart; a run has its records
      // The walk holds a node with resident records only in a run (open.cpp: a Node item has none,
      // and a Check item's paint step varies, so its node does).
      std::fprintf(stderr, "palladion: N1's paint walk reached node %u, whose records are resident, outside a run\n", i);
      std::abort();
    }
    if (ctx_.check) walked.push_back(i);
    // A varying node: its records from this scene's previous instant unless a step of it ran
    // since, or something else they read changed (Kept); else written again into a block of its own.
    const std::size_t slot = std::size_t(o_.draw_slot[i]);
    Kept::Node& kn = kept.nodes[slot];
    const bool cut = drawn_inline(i);
    const auto holds = [&] {
      ++counts.still_holds_calls;
      if (!ctx_.time) return still_holds_exact(i, clock, kn, sc);
      const auto a = std::chrono::steady_clock::now();
      const bool held = still_holds_exact(i, clock, kn, sc);
      counts.still_holds_ns +=
          std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - a).count());
      return held;
    };
    if (kn.written && there(kn) && clock.changed_at[slot] <= kn.made_at && kn.inline_ == cut &&
        (!clock.moves || clock.moved_at[slot] <= kept.walked_at || holds())) {
      counts.records_kept += kn.count;
      keep(kn, k ? &ctx_.kept[k - 1]->nodes[slot] : nullptr);
    } else {
      // The step before's record where it holds here (adopt), else written again; either way its
      // leaves are made again (one site for both, so the walk's body grows by the call alone).
      if (k > 0 && adopt(i, slot, k, cut, kept, kn, sc)) {
        keep(kn, nullptr);
      } else {
        made_.clear();
        const std::size_t u = unresolved_.size();
        const ExactRef r{node(sc, i), i};
        draws(r, times_[k], made_, &sc, k);
        kn.unresolved = unresolved_.size() > u;
        unresolved_.resize(u);
        // Written past the plain test (re-based, culled or empty, or plain by decide_rebase): the
        // record read the world, so it is written again at the next step (still_holds).
        kn.rebased = !keeps_plain(r, world(r, Reader::W1));
        kn.by_width = prep(i).in_view && node(sc, i).geometry.path && !node(sc, i).geometry.path->complete;
        kn.by_range = drew_by_range_;
        written(kn, cut);
      }
      if (kn.count) fresh_at.emplace_back(list.size(), kn.count);
    }
    if (kn.unresolved) unresolved_.emplace_back(i, times_[k]);
    finite_ = finite_ && kn.finite;
    ++counts.presence_reads;
    in_view = in_view || (kn.count && kn.in_view);
    piece(i, 0, kn.count);
    for (const Draw2& d : kn.records()) list.push_back(&d);
    if (kn.count && !kn.block) blocks.push_back(kn.draws);  // kept: its own memory
  };
  // Nodes [from, to) of run `run` (by their place in it), appended as one stretch.
  auto run_part = [&](std::uint32_t run, const RunRecords& r, std::uint32_t from, std::uint32_t to) {
    if (from == to) return;
    const std::uint32_t d0 = from ? r.ends[from - 1] : 0, d1 = r.ends[to - 1];
    for (std::uint32_t x : r.unresolved)
      if (x >= from && x < to) unresolved_.emplace_back(o_.run_nodes[o_.run_starts[run] + x], times_[k]);
    finite_ = finite_ && r.finite;
    piece(Kept::kRunPiece | run, d0, d1 - d0);
    list.insert(list.end(), r.draws.begin() + d0, r.draws.begin() + d1);
    ++counts.presence_reads;
    in_view = in_view || r.view_ends[to - 1] > (from ? r.view_ends[from - 1] : 0);
    if (ctx_.check)
      walked.insert(walked.end(), o_.run_nodes.begin() + o_.run_starts[run] + from,
                    o_.run_nodes.begin() + o_.run_starts[run] + to);
  };

  // A flat layer that stands apart, written anew: a piece for each node of it that draws. Out of line, or the walk, which
  // every scene pays for, is slower by it.
  bool passed_over = false;
  auto apart = [&](std::uint32_t top) __attribute__((noinline)) {
    passed_over = true;
    auto block = std::make_shared<std::vector<Draw2>>();
    std::vector<std::pair<std::uint32_t, std::uint32_t>> drew;  // a node, and how many
    apart_draws(top, k, sc, *block, [&](std::uint32_t i, std::uint32_t count) {
      if (count) drew.emplace_back(i, count);
    });
    if (block->empty()) return;
    finite_ = finite_ && finite_draws(*block);
    fresh_at.emplace_back(list.size(), block->size());
    for (const auto& [i, count] : drew) piece(Kept::kApartPiece | i, 0, count);
    for (const Draw2& d : *block) list.push_back(&d);
    blocks.push_back(std::move(block));
  };

  const std::size_t walk_epoch = o_.walk_epoch(ctx_.frame);
  const std::vector<Insert> inserts = place_movers(sc, walk_epoch);

  // The walk: a segment's items in order, each mover's segment where it was placed. A run of
  // resident nodes is appended whole, or split where a mover goes inside it; the scene is read
  // only where visibility can vary.
  using W = OpenedScene::Impl::Walk::Kind;
  const std::span<const OpenedScene::Impl::WalkRange> visit = o_.walk_at(walk_epoch);
  auto walk = [&](auto&& self, std::uint32_t seg) -> void {
    const OpenedScene::Impl::Segment& sg = o_.segments[seg];
    auto c = std::lower_bound(inserts.begin(), inserts.end(), seg,
                              [](const Insert& x, std::uint32_t s) { return x.segment < s; });
    auto place = [&](std::uint32_t upto) {
      while (c != inserts.end() && c->segment == seg && c->gap.at <= upto) {
        ++counts.paint_visits;
        const std::uint32_t mover = (c++)->mover;
        self(self, o_.movers[mover].segment);
      }
    };
    // Only the stretches of the segment this frame visits (Impl::walk_ranges): an outermost item absent over
    // the frame's epoch is hidden at its every instant, and skipped with its subtree as a hidden one is.
    auto rg = std::partition_point(visit.begin(), visit.end(),
                                          [&](const OpenedScene::Impl::WalkRange& r) { return r.end <= sg.walk_begin; });
    for (std::uint32_t w = sg.walk_begin;;) {
      while (rg != visit.end() && rg->end <= w) ++rg;
      if (rg == visit.end()) break;
      w = std::max(w, rg->begin);
      if (w >= sg.walk_end) break;
      const auto& item = o_.walk[w];
      place(item.at);
      ++counts.paint_visits;
      if (item.kind == W::Run) {
        const RunRecords& r = resident_run(item.index);
        const std::uint32_t base = o_.run_starts[item.index], n = o_.run_starts[item.index + 1] - base;
        const std::uint32_t* pos = o_.run_pos.data() + base;
        std::uint32_t from = 0;
        while (c != inserts.end() && c->segment == seg && c->gap.at <= pos[n - 1]) {
          const std::uint32_t to = std::uint32_t(std::lower_bound(pos + from, pos + n, c->gap.at) - pos);
          run_part(item.index, r, from, to);
          from = to;
          place(c->gap.at);
        }
        run_part(item.index, r, from, n);
      } else if (const bool there = item.kind != W::Check || (o_.varies->present_at(item.index, ctx_.frame) && node(sc, item.index).visible);
                 !there || (item.kind == W::Check && stands_apart(item.index))) {
        if (there) apart(item.index);
        // Hidden, or written already: its subtree is skipped, and the movers placed inside it (each dropped already by
        // its hidden ancestor) with it.
        const std::uint32_t end = o_.paint_list[item.at].end;
        while (c != inserts.end() && c->segment == seg && c->gap.at < end) ++c;
        w = item.end;
        continue;
      } else {
        emit(item.index);
      }
      ++w;
    }
    place(sg.end);
  };
  walk(walk, 0);
  // A slot not visited is hidden here, and stamped when it shows again; but for one in a layer that stood apart, which may
  // have moved meanwhile, so that every slot's last such walk is an earlier one.
  if (!passed_over) kept.walked_at = clock.advance;
  if (ctx_.check) {
    // The order every renderer reads, unchanged (binding, C12's writer 2026-12-12): the walk's
    // nodes are those of the sort-everything walk (paint()) of this step's scene, in its order.
    // A node not present at the frame is hidden at its every instant, whatever the stale visibility a worker's scene
    // holds for it (the presence row): left out, with its subtree, which is not present either.
    std::vector<std::uint32_t> sorted;
    paint(sc, e_.roots, [&](std::uint32_t i) {
      const eval::NodePrep& p = prep(i);
      if (p.paints_2d() && p.embedding == S::Embedding::Screen && o_.varies->present_at(i, ctx_.frame)) sorted.push_back(i);
    }, [](std::uint32_t) {});
    if (sorted != walked) {
      std::size_t at = 0;
      while (at < sorted.size() && at < walked.size() && sorted[at] == walked[at]) ++at;
      std::fprintf(stderr,
                   "palladion: N1 frame %lld at %u shutter steps: overlay step %zu's paint walk differs from the "
                   "sorted walk at draw node %zu of %zu (walk %zu nodes): node %lld, sorted %lld\n",
                   static_cast<long long>(ctx_.frame), ctx_.steps, k, at, sorted.size(), walked.size(),
                   at < walked.size() ? static_cast<long long>(walked[at]) : -1LL,
                   at < sorted.size() ? static_cast<long long>(sorted[at]) : -1LL);
      std::abort();
    }
  }
  // A resident record the list points into lives in the frame's generation, which the description's
  // one pin holds (detail::ResidentHold): the step takes no reference of its own to it.
  const auto t1 = std::chrono::steady_clock::now();
  hash_paths();
  // L2 over the list's leaves of four (form A, D18). Hashed again: the groups over the stretch
  // between the common prefix and suffix of this list's pieces and the previous instant's (or from
  // the prefix on, when the length changed), whole; and the groups holding a record written again,
  // whole the first time and then by the leaves of the records written, from the leaves the group
  // keeps (Kept::leaves); every group the first time. A group is kGroupRecords records by position.
  constexpr std::size_t kGroupRecords = kLeafGroup * kLeafRecords;
  const std::size_t n = list.size(), leaves = leaf4_count(n), groups = leaf_groups(leaves);
  counts.overlay_groups += groups;
  std::vector<char> whole(groups, kept.has_list ? 0 : 1);  // by group: every leaf made again
  if (kept.has_list) {
    const std::size_t prefix = common(kept.pieces, pieces, false);
    if (prefix < n || kept.length != n) {
      const std::size_t end = kept.length == n ? n - common(kept.pieces, pieces, true) : n;
      if (end > prefix)
        std::fill(whole.begin() + std::ptrdiff_t(prefix / kGroupRecords),
                  whole.begin() + std::ptrdiff_t((end - 1) / kGroupRecords + 1), 1);
      else if (groups && kept.length != n)
        whole[groups - 1] = 1;  // a shorter last group
    }
  }
  kept.groups.resize(groups);
  kept.leaves.resize(groups);
  std::vector<char> holds(groups, 0);  // by group: holds a record written again
  std::vector<char> stale(groups, 0);
  for (const auto& [at, count] : fresh_at)
    for (std::size_t g = at / kGroupRecords; g <= (at + count - 1) / kGroupRecords; ++g) holds[g] = 1;
  for (std::size_t g = 0; g < groups; ++g) {
    if (holds[g] && kept.leaves[g].empty()) whole[g] = 1;
    stale[g] = whole[g] || holds[g];
  }
  // The leaves to make, ascending, at once (the many-input routine's batches span groups): a whole
  // group's every leaf, and in another group the leaves of its records written again (`fresh_at`
  // is in list order).
  std::vector<std::size_t> part;
  for (const auto& [r, count] : fresh_at)
    for (std::size_t l = r / kLeafRecords; l <= (r + count - 1) / kLeafRecords; ++l)
      if (!whole[l / kLeafGroup] && (part.empty() || part.back() != l)) part.push_back(l);
  std::vector<std::size_t> at;
  for (std::size_t g = 0, y = 0; g < groups; ++g)
    if (whole[g]) {
      for (std::size_t l = g * kLeafGroup; l < std::min(leaves, (g + 1) * kLeafGroup); ++l) at.push_back(l);
    } else {
      for (; y < part.size() && part[y] / kLeafGroup == g; ++y) at.push_back(part[y]);
    }
  std::vector<Hash> made(at.size());
  const RecordEncoder encode = [&list](std::size_t r, std::uint8_t* out) { return encode_draw2(*list[r], out); };
  // The worker's hasher; one of the writer's own only where it has none (a tool's or a test's writer).
  std::optional<Leaf4Hasher> local;
  (ctx_.leaves ? *ctx_.leaves : local.emplace()).hash(n, at, encode, made.data());
  counts.overlay_leaves_hashed += at.size();
  // Each group's leaves: kept ones updated in place, a whole group's from `made` (kept when the
  // group holds a record written again, dropped otherwise).
  std::size_t x = 0;  // into `at` and `made`, in order
  for (std::size_t g = 0; g < groups; ++g) {
    if (!stale[g]) continue;
    const std::size_t first = g * kLeafGroup, count = std::min(leaves, first + kLeafGroup) - first;
    std::vector<Hash>& keep = kept.leaves[g];
    if (whole[g]) {
      if (holds[g]) {
        keep.assign(made.begin() + std::ptrdiff_t(x), made.begin() + std::ptrdiff_t(x + count));
        kept.groups[g] = leaf_group_hash(std::span<const Hash>(keep).first(count));
      } else {
        keep.clear();
        keep.shrink_to_fit();
        kept.groups[g] = leaf_group_hash(std::span<const Hash>(made).subspan(x, count));
      }
      x += count;
    } else {
      while (x < at.size() && at[x] < first + count) {
        keep[at[x] - first] = made[x];
        ++x;
      }
      kept.groups[g] = leaf_group_hash(std::span<const Hash>(keep).first(count));
    }
    ++counts.overlay_groups_hashed;
  }
  kept.pieces = std::move(pieces);
  kept.length = n;
  kept.has_list = true;
  const Hash hash = list_root(kDraw2ListDomain, leaves, kept.groups);
  if (ctx_.check && hash != overlay_list_hash(list)) {
    std::fprintf(stderr,
                 "palladion: N1 frame %lld at %u shutter steps: overlay step %zu's list hash differs from the one "
                 "made from scratch (a group or a leaf not hashed again)\n",
                 static_cast<long long>(ctx_.frame), ctx_.steps, k);
    std::abort();
  }
  if (ctx_.check &&
      in_view != std::any_of(list.begin(), list.end(), [](const Draw2* d) { return d->place == Place::InView; })) {
    std::fprintf(stderr,
                 "palladion: N1 frame %lld at %u shutter steps: overlay step %zu's header presence differs from its "
                 "list's (a record's or a run's presence not made with it)\n",
                 static_cast<long long>(ctx_.frame), ctx_.steps, k);
    std::abort();
  }
  std::optional<OverlayHeader> h = header_of(k, in_view);
  auto out = make_overlay_step(order_in_block(list), std::move(blocks), h, hash);
  if (!e_.grouped.empty())
    if (auto groups = groups_of(kept.pieces, sc); !groups.empty()) out = with_groups(std::move(out), std::move(groups));
  const auto t2 = std::chrono::steady_clock::now();
  counts.overlay_ns += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t2 - t0).count());
  counts.overlay_hash_ns += std::uint64_t(std::chrono::duration_cast<std::chrono::nanoseconds>(t2 - t1).count());
  return out;
}

std::vector<DrawGroup> Writer::groups_of(const eval::GroupRuns& runs, const Scene& sc) const {
  const bool whole = ctx_.oracle || is_resident(sc);  // else a node not present may hold a stale visibility
  return listed(runs.made([&](std::uint32_t i) -> const EvaluatedNode& { return node(sc, i); }, [&](std::uint32_t i) {
    return (whole || o_.varies->present_at(i, ctx_.frame)) && node(sc, i).visible;
  }, [&](std::uint32_t i) { return node(sc, i).within; }));
}

eval::Beside Writer::beside_in_groups(const Scene& sc) const {
  return eval::Beside(e_.grouped.empty() ? std::span<const eval::Ordered>{} : std::span<const eval::Ordered>(e_.ordered),
                      [&](std::uint32_t i) -> const EvaluatedNode& { return node(sc, i); });
}

std::vector<DrawGroup> Writer::groups_of(std::span<const Kept::Piece> pieces, const Scene& sc) const {
  eval::GroupRuns runs(e_, beside_in_groups(sc));
  for (const Kept::Piece& p : pieces) {
    if (!(p.id & Kept::kRunPiece)) {
      runs.add(e_.group_of[std::size_t(p.id & ~(Kept::kExactPiece | Kept::kApartPiece))], p.size);
      continue;
    }
    // A stretch of a run's draws: cut where the run goes from one innermost group into another.
    const std::size_t run = std::size_t(p.id & ~Kept::kRunPiece);
    const std::vector<std::uint32_t>& ends = ctx_.resident->runs[run].get()->ends;  // by the run's nodes
    const auto first = o_.run_groups.begin() + o_.run_group_starts[run], last = o_.run_groups.begin() + o_.run_group_starts[run + 1];
    const auto begins = [&](const auto& stretch) { return stretch.first ? ends[stretch.first - 1] : 0; };
    auto s = std::partition_point(first, last, [&](const auto& x) { return begins(x) <= p.start; }) - 1;
    for (std::uint32_t at = p.start; at < p.start + p.size; ++s) {
      const std::uint32_t to = s + 1 == last ? p.start + p.size : std::min(p.start + p.size, begins(*(s + 1)));
      if (to > at) runs.add(s->second, to - at), at = to;
    }
  }
  return groups_of(runs, sc);
}

std::shared_ptr<const OverlayStep> Writer::oracle_step(std::size_t k) {
  const Scene& sc = *scenes_[k];
  auto block = std::make_shared<std::vector<Draw2>>();
  eval::GroupRuns runs(e_, beside_in_groups(sc));
  paint(sc, e_.roots, [&](std::uint32_t i) {
    const eval::NodePrep& p = prep(i);
    if (!p.paints_2d() || p.embedding != S::Embedding::Screen) return;
    const std::size_t before = block->size();
    draws(at(sc, i), times_[k], *block, &sc, k);
    if (!e_.grouped.empty()) runs.add(e_.group_of[i], std::uint32_t(block->size() - before));
  }, [&](std::uint32_t top) {
    apart_draws(top, k, sc, *block, [&](std::uint32_t i, std::uint32_t count) {
      if (!e_.grouped.empty()) runs.add(e_.group_of[i], count);
    });
  });
  finite_ = finite_ && finite_draws(*block);
  std::vector<const Draw2*> list;
  list.reserve(block->size());
  for (const Draw2& d : *block) list.push_back(&d);
  std::optional<OverlayHeader> h = header(k, list);
  auto step = make_overlay_step(std::move(list), {std::move(block)}, h);
  if (!e_.grouped.empty())
    if (auto groups = groups_of(runs, sc); !groups.empty()) step = with_groups(std::move(step), std::move(groups));
  return step;
}

std::optional<OverlayHeader> Writer::header(std::size_t k, std::span<const Draw2* const> draws) {
  if (e_.view_group == eval::kWorldFrame) return std::nullopt;
  return header_of(k, std::any_of(draws.begin(), draws.end(), [&](const Draw2* d) {
                     ++ctx_.counts->presence_reads;
                     return d->place == Place::InView;
                   }));
}

std::optional<OverlayHeader> Writer::header_of(std::size_t k, bool in_view) const {
  if (e_.view_group == eval::kWorldFrame || !in_view) return std::nullopt;
  const NodeRef g = at(*scenes_[k], e_.view_group);
  return OverlayHeader{eval::affine2(world(g, Reader::W8)), stroke_scale(g, Reader::W8)};
}

void Writer::overlay_at(std::size_t k) {
  if (ctx_.oracle) {
    steps_.push_back(oracle_step(k));
  } else if (o_.overlay_resident) {
    // One realization whatever the instant; its curves named unresolved at the frame's instants.
    const ResidentOverlay& r = resident_overlay();
    for (std::uint32_t i : r.unresolved) unresolved_.emplace_back(i, times_[k]);
    finite_ = finite_ && r.finite;
    // A view of the generation's step, owning nothing (no count to write): the description's pin
    // holds the generation.
    std::shared_ptr<const OverlayStep> list(std::shared_ptr<const OverlayStep>(), &r.step);
    if (k == 0) {
      ++ctx_.counts->presence_reads;
      overlay_held_ = !header_of(0, r.in_view);
    }
    if (overlay_held_) {
      if (k == 0) steps_.push_back(std::move(list));
    } else {  // the list holds still; the camera is the header's, per step
      steps_.push_back(with_header(list, header_of(k, r.in_view)));
    }
  } else if (carry_) {
    steps_.push_back(overlay_step(k));
  } else {
    steps_.push_back(overlay_step_exact(k));
  }
}

void Writer::layer(std::size_t k) {
  layered_.push_back(nullptr);
  if (o_.overlay_resident || shows3_) return;  // nothing moves, or 3D, over which none is read
  // What stands beside a node elsewhere is in that one's pictures, and a layer's are by the nodes above it (layers.cpp).
  // One that isn't there is asked nothing: which steps ran for it depends on the frames drawn before.
  if (std::ranges::any_of(e_.ordered, [&](const eval::Ordered& o) {
        if (!o_.varies->present_at(o.node, ctx_.frame)) return false;
        const EvaluatedNode& n = node(*scenes_[k], o.node);
        return n.visible && o.at(n[P::Order][0]);
      }))
    return;
  std::vector<LayerRule::Listed> nodes;
  const std::span<const Draw2* const> drawn = steps_.back()->draws;
  std::uint32_t at = 0;
  for (const Kept::Piece& p : ctx_.kept[k]->pieces) {
    if (!(p.id & Kept::kRunPiece)) {
      nodes.push_back({std::uint32_t(p.id & ~(Kept::kExactPiece | Kept::kApartPiece)), at, p.size, (p.id & Kept::kApartPiece) != 0, LayerRule::kind_of(drawn.subspan(at, p.size))});
    } else {
      const std::size_t run = std::size_t(p.id & ~Kept::kRunPiece);
      const std::vector<std::uint32_t>& ends = ctx_.resident->runs[run].get()->ends;
      std::size_t n = std::size_t(std::upper_bound(ends.begin(), ends.end(), p.start) - ends.begin());
      for (std::uint32_t d = p.start; d < p.start + p.size; ++n) {
        const std::uint32_t to = std::min(ends[n], p.start + p.size);
        const std::size_t k = o_.run_starts[run] + n;
        const auto own = drawn.subspan(at + d - p.start, to - d);
        const bool whole = d == (n ? ends[n - 1] : 0) && to == ends[n];
        if (to > d) nodes.push_back({o_.run_nodes[k], at + d - p.start, to - d, false, whole ? ctx_.layers->kind_of_resident(k, own) : LayerRule::kind_of(own)});
        d = to;
      }
    }
    at += p.size;
  }
  layered_.back() = ctx_.layers->layered(steps_.back(), nodes, *scenes_[k], ctx_.frame, ctx_.check);
}

std::shared_ptr<const FrameDescription> Writer::layered(const std::shared_ptr<const FrameDescription>& d) const {
  const auto any = [](const auto& some) { return std::ranges::any_of(some, [](const auto& s) { return bool(s); }); };
  const bool still = std::ranges::any_of(cards3_, &Placed::still);
  if (!still && !any(layered_) && !any(world_kept_)) return nullptr;
  auto out = std::make_shared<FrameDescription>(*d);
  for (std::size_t l = 0; l < world_kept_.size(); ++l)
    if (world_kept_[l]) {
      SeenLayer kept = out->world[l];
      kept.content = world_kept_[l];
      out->world[l] = make_seen_layer(std::move(kept));
    }
  if (still) {
    auto s = std::make_shared<Scene3>(*d->scene3);
    for (std::size_t c = 0; c < cards3_.size(); ++c)
      if (cards3_[c].still) s->cards[c].still = true, s->cards[c].leaf = card_leaf(s->cards[c]);
    s->hash = scene3_hash(*s);
    out->scene3 = std::move(s);
  }
  for (std::size_t k = 0; k < layered_.size(); ++k) {
    const auto& before = d->overlay[std::min(k, d->overlay.size() - 1)];
    if (k == out->overlay.size()) out->overlay.push_back(before);
    if (!layered_[k]) continue;
    std::vector<std::shared_ptr<const OverlayStep>> step{layered_[k]};
    if (d->finish && fixes()) take_over_finish(step, [&](std::uint32_t entity) { return fixed(entity); });
    out->overlay[k] = before->base ? with_base(std::move(step[0]), *before->base) : std::move(step[0]);
  }
  mark_above(*out);
  if (std::ranges::all_of(out->overlay, [&](const auto& s) { return s->hash == out->overlay[0]->hash; })) out->overlay.resize(1);
  std::vector<Hash> steps;
  for (const auto& s : out->overlay) steps.push_back(s->hash);
  out->digest = sections_digest(out->view->hash, out->scene3->hash, steps, nullptr, out->view->look, out->effects, out->world, out->finish.get(), out->above_white);
  if (out->around) out->digest = digest_with(out->digest, *out->around);
  return out;
}

std::vector<std::shared_ptr<const OverlayStep>> Writer::overlay() {
  std::vector<std::shared_ptr<const OverlayStep>> steps = std::move(steps_);
  const std::size_t first = overlay_first_;
  if (std::all_of(steps.begin() + 1, steps.end(), [&](const auto& s) { return s->hash == steps[0]->hash; }))
    steps.resize(1);
  // A header within 2^60, over draws in view within 2^64 (finite_draws), composes to finite
  // float32 values; past that the frame's composed bytes are validated (validate_snapshot's rule).
  constexpr double kHeaderReach = 0x1p60;
  const auto within = [](double x) { return std::fabs(x) <= kHeaderReach; };  // false for a NaN
  for (const auto& s : steps)
    if (s->header && !(std::all_of(s->header->transform.begin(), s->header->transform.end(), within) &&
                       within(s->header->stroke_scale)))
      finite_ = false;
  // A held frame's one scene stands for every shutter step: the curves its draws read unresolved
  // are so at each step's time, as the reference path names them.
  const std::size_t last = incomplete_.size();
  for (std::size_t k = scenes_.size(); k < times_.size(); ++k)
    for (std::size_t u = first; u < last; ++u) {
      incomplete_.push_back(incomplete_[u]);
      incomplete_.back().time = times_[k];
    }
  return steps;
}

// -- Tier 1 (Realizer::tier1, draw3d, in_card_frame, card) --------------------------------------------

bool Writer::shares_run3(std::uint32_t x) const {
  if (ctx_.held3.empty() || o_.shining_parts[x]) return false;
  std::int64_t from = 0, to = 0;
  return ctx_.held3[x].covers(ctx_.opens, times_.back()) || o_.parts3.holds(x, ctx_.opens, times_.back(), from, to);
}

template <class T, class Holds, class Make>
const Standing<T>* Writer::shared(Standing<T>& held, SharedStanding<T>& all, WorkerCounts::Shared& counts, std::int64_t t1, Holds&& holds, Make&& make) {
  const std::int64_t t0 = ctx_.opens;
  if (held.covers(t0, t1)) {
    ++counts.kept;
    return &held;
  }
  std::int64_t from = 0, to = 0;
  if (!holds(t0, t1, from, to)) return nullptr;
  std::shared_ptr<const T> made;
  {
    std::lock_guard lock(all.mutex);  // one worker makes it, and the others that come wait for it
    if (!all.last.covers(t0, t1)) {
      std::optional<std::shared_ptr<const T>> now = make();
      if (!now) return nullptr;
      all.last = {from, to, std::move(*now)};
      ++counts.made;
    } else {
      ++counts.found;
    }
    made = all.last.made;
  }
  // The worker's own hold on it, so that its frames count on a line no other worker writes (C12's rule).
  held = {from, to, nullptr};
  if (made) {
    const T* at = made.get();
    held.made = {std::make_shared<std::shared_ptr<const T>>(std::move(made)), at};
  }
  return &held;
}

/// Run3::serial of a run that frames share.
static std::uint64_t next_serial() {
  static std::atomic<std::uint64_t> serials{0};
  return ++serials;
}

const Standing<Shown3>* Writer::shared_run3(std::uint32_t x) {
  if (ctx_.held3.empty()) return nullptr;
  const auto holds = [&](std::int64_t t0, std::int64_t t1, std::int64_t& from, std::int64_t& to) { return o_.parts3.holds(x, t0, t1, from, to); };
  return shared(ctx_.held3[x], ctx_.resident->shared3[x], ctx_.counts->runs3, times_.back(), holds, [&]() -> std::optional<std::shared_ptr<const Shown3>> {
    BlockArray<Draw3> draws;
    Shown3 shown;
    const Parts3::Part& p = o_.parts3.parts[x];
    draws.reserve(p.end - p.begin);
    const Scene& sc = *scenes_[0];
    std::vector<std::pair<Rows3, std::shared_ptr<const eval::RowWork>>> rows;
    for (std::uint32_t k = p.begin; k < p.end; ++k) {
      const std::uint32_t i = o_.parts3.nodes[k];
      if (!node(sc, i).visible) continue;
      std::optional<Draw3> d = draw3d(sc, i, true);
      if (!d) continue;
      d->model.push_back(pose(sc, i));
      if (!d->cut_by.empty()) d->exact.push_back(exact_of(placed(sc, i)));
      if (d->kind == Draw3::Kind::Kernel) kernel_slice(sc, i, d->kernel.params, d->kernel.textures);
      if (const auto& g = node(sc, i).geometry; d->kind == Draw3::Kind::Shape) {
        std::vector<float> bend;
        std::vector<FrameTexture> none;  // a bend reads no field
        if (prep(i).bend) kernel_slice(sc, i, bend, none);
        auto told = told_by(i);
        if (told) told->step(rows_at(sc, std::uint32_t(prep(i).copied)));
        // It stands as it is in every frame that shares it, whichever comes first: so one that a rig bends is its own rest.
        d->shape = g.bent ? bent_at(prep(i), {&g.bent, 1}, g.bent) : shape_at(prep(i), {&g.along, 1}, std::move(bend), std::move(told), nearby(sc, i).sample);
      }
      if (const std::int32_t over = prep(i).copied; over >= 0) {
        auto at = std::find_if(rows.begin(), rows.end(), [&](const auto& r) { return r.first.node == std::uint32_t(over); });
        if (at == rows.end()) {
          at = rows.insert(at, {rows3(sc, std::uint32_t(over)), nullptr});
          step(at->first.places, sc, std::uint32_t(over));
          at->second = std::make_shared<const eval::RowWork>(at->first.places.done());
        }
        auto c = copied(i, at->first);
        c->places = at->second;
        c->below = {mat4f(below(sc, i, std::uint32_t(over)))};
        d->copied = std::move(c);
      }
      if (!prep(i).marks.empty())
        if (Marks3 m = marks(sc, i); !m.marks.empty()) lay_marks(sc, m), put_marks(sc, std::move(m), *d);
      if (boxes_) shown.drawn.push_back({i, node(sc, i).local_bounds});
      if (prep(i).closed && !d->copied) {
        shown.closed.push_back({std::uint32_t(draws.size()), closed_in(sc, i), world(at(sc, i), Reader::W9)});
        if (shown.closed.size() % Shown3::kTogether == 1) shown.around.emplace_back();
        hold(shown.around.back(), eval::world_bounds(shown.closed.back().local, shown.closed.back().world));
      }
      draws.push_back(std::move(*d));
    }
    if (draws.empty()) return nullptr;
    shown.run = make_run3(std::move(draws), {}, nullptr, next_serial());
    return std::make_shared<const Shown3>(std::move(shown));
  });
}

std::shared_ptr<const Run3> Writer::seen_run3(std::uint32_t x, const Shown3& shown, std::shared_ptr<const Run3> run) {
  std::vector<std::uint32_t> in;
  for (std::size_t b = 0; b < shown.around.size(); ++b)
    if (eval::meet(shown.around[b], eye3_))
      for (std::size_t k = b * Shown3::kTogether, end = std::min(k + Shown3::kTogether, shown.closed.size()); k < end; ++k) {
        const Closed3& c = shown.closed[k];
        if (std::ranges::any_of(eyes3_, [&](const eval::Bounds& eye) { return eval::holds_eye(c.local, c.world, eye); })) in.push_back(c.draw);
      }
  if (in.empty()) return run;
  Inside3& held = ctx_.inside3[x];
  if (held.is(run->serial, in)) return held.run;
  std::shared_ptr<const Run3> made;
  {
    SharedInside3& all = ctx_.resident->inside3[x];
    std::lock_guard lock(all.mutex);
    if (!all.last.is(run->serial, in)) {
      BlockArray<Draw3> draws(run->draws.begin(), run->draws.end());
      BlockArray<Hash> leaves(run->leaves.leaves.begin(), run->leaves.leaves.end());
      PathHasher hasher;
      for (const std::uint32_t k : in) draws[k].double_sided = true, hasher.add(draws[k], &leaves[k]);
      hasher.finish();
      all.last = {run->serial, in, make_run3(std::move(draws), std::move(leaves), nullptr, next_serial())};
    }
    made = all.last.run;
  }
  const Run3* const at = made.get();
  held = {run->serial, std::move(in), {std::make_shared<std::shared_ptr<const Run3>>(std::move(made)), at}};  // its own hold, as shared()'s
  return held.run;
}

const Standing<CardContent>* Writer::shared_card(const Scene& s0, std::size_t k) {
  if (ctx_.held_cards.empty()) return nullptr;
  const auto holds = [&](std::int64_t t0, std::int64_t t1, std::int64_t& from, std::int64_t& to) { return holds_over((*o_.card_times)[k].changes(), t0, t1, from, to); };
  return shared(ctx_.held_cards[k], ctx_.resident->shared_cards[k], ctx_.counts->cards, ctx_.opens, holds, [&]() -> std::optional<std::shared_ptr<const CardContent>> {
    const std::size_t refused = unresolved_.size();
    auto made = card_content(s0, o_.card_roots[k]);
    // One that no frame can show is each frame's own to refuse.
    if (unresolved_.size() != refused || (made && !finite_draws(made->draws))) return unresolved_.resize(refused), std::nullopt;
    return made;
  });
}

void Writer::tier1_opening(const Scene& s0) {
  // Which nodes draw, their material bindings and the cards' content. Transforms, kernel parameters and the
  // light are taken at each step; shader numbers at each shading moment. These are sealed in tier1(). A run that frames share has
  // transforms in it, which `s0` may not have (Varies::opening_steps): it is taken at the first step (tier1_first).
  // Nothing of it changes in the frame.
  scene3_ = std::make_shared<Scene3>();
  boxes_ = std::ranges::any_of(o_.lights, [&](std::uint32_t i) {
    return !ir::is_lamp(prep(i).light) || prep(i).stands_in >= 0;
  }) || !e_.lamp_reach.sort.empty() || e_.sent;  // what surfaces send on is asked all round (worker.cpp lit_around), of a scene without a light too
  Scene3& t = *scene3_;
  for (std::uint32_t x = 0; x < o_.parts3.parts.size(); ++x) {
    if (shares_run3(x)) {
      runs3_.push_back({.part = std::int32_t(x)});
      continue;
    }
    const Parts3::Part& p = o_.parts3.parts[x];
    BlockArray<Draw3> draws;
    for (std::uint32_t k = p.begin; k < p.end; ++k) {
      const std::uint32_t i = o_.parts3.nodes[k];
      if (!node(s0, i).visible) continue;
      std::optional<Draw3> d = draw3d(s0, i);
      if (!d) continue;
      if (draws.empty()) {
        if (ctx_.blocks) draws = BlockArray<Draw3>(BlockAllocator<Draw3>(&block()));
        draws.reserve(p.end - k);
      }
      if (d->kind == Draw3::Kind::Kernel)
        kernels3_.push_back({i, std::uint32_t(runs3_.size()), std::uint32_t(draws.size()), {}});
      if (d->kind == Draw3::Kind::Shape)
        shapes3_.push_back({i, std::uint32_t(runs3_.size()), std::uint32_t(draws.size()), {}, {}, {}, {}, told_by(i)});
      if (prep(i).copied >= 0) copied3_.push_back({i, std::uint32_t(runs3_.size()), std::uint32_t(draws.size()), rows_over(s0, i), {}});
      if (!prep(i).marks.empty())
        if (Marks3 m = marks(s0, i); !m.marks.empty()) m.run = std::uint32_t(runs3_.size()), m.draw = std::uint32_t(draws.size()), marks3_.push_back(std::move(m));
      if (prep(i).closed && prep(i).copied < 0) closed3_.push_back({std::uint32_t(own3_.size())});
      own3_.push_back(i);
      draws.push_back(std::move(*d));
    }
    if (!draws.empty()) runs3_.push_back({.draws = std::move(draws)});
  }
  for (std::size_t k = 0; k < o_.card_roots.size(); ++k) {
    const std::uint32_t i = o_.card_roots[k];
    if (!node(s0, i).visible) continue;
    if (auto c = card(s0, k)) {
      cards3_.push_back({i, {}, ctx_.cards && ctx_.cards->still(k, ctx_.frame)});
      t.cards.push_back(std::move(*c));
    }
  }
  for (const std::uint32_t i : o_.densities)
    if (auto a = density(s0, i)) airs3_.push_back(i), t.densities.push_back(std::move(*a));
  for (const std::uint32_t i : o_.lines) {
    auto l = lines(s0, i);
    if (!l) continue;
    if (prep(i).copied >= 0) copied3_.push_back({i, Copied3::kLines, std::uint32_t(t.lines.size()), rows_over(s0, i), {}});
    lines3_.push_back({i, {e_.rows, prep(i).space_lines->places}});
    t.lines.push_back(std::move(*l));
  }
  if (!light_) light_.emplace(e_, o_.lights, ctx_.all_light);
  light_->open([&](std::uint32_t i) -> const EvaluatedNode& { return node(s0, i); });
  light_->within(times_.front(), times_.back());
}

std::uint32_t Writer::rows_over(const Scene& s0, std::uint32_t i) {
  const std::uint32_t over = std::uint32_t(prep(i).copied);
  auto at = std::find_if(rows3_.begin(), rows3_.end(), [&](const Rows3& r) { return r.node == over; });
  if (at == rows3_.end()) at = rows3_.insert(at, rows3(s0, over));
  return std::uint32_t(at - rows3_.begin());
}

void Writer::tier1_first() {
  background_ = {f32(e_.background[0]), f32(e_.background[1]), f32(e_.background[2])};
  if (e_.background_of != eval::kWorldFrame) {
    const auto& c = node(*scenes_[0], e_.background_of)[S::PropertyId::FillColor];
    background_ = {f32(c[0]), f32(c[1]), f32(c[2])};
  }
  poses3_.clear(), exacts3_.clear();
  boxes3_.clear();
  drawn_.clear();
  for (Around3& c : closed3_) c.in = false;
  eyes3_.clear(), eye3_ = {};
  for (Kernel3& kd : kernels3_) kd.params.clear(), kd.textures.clear();
  for (Shape3& s : shapes3_) s.along.clear(), s.bend.clear(), s.bent.clear(), s.told = told_by(s.node);
  for (Rows3& r : rows3_) r.places = {e_.rows, prep(r.node).copies->places};
  for (Copied3& c : copied3_) c.below.clear();
  for (Marks3& m : marks3_)
    for (DrawMark& x : m.marks) x.into.clear();
  for (Placed& p : cards3_) p.per_step.clear();
  for (Density& a : scene3_->densities) a.pose.clear();
  for (Lines3& l : lines3_) l.places = {e_.rows, prep(l.node).space_lines->places};
  for (Lines& l : scene3_->lines) l.pose.clear(), l.part.clear();
  camera_steps_.clear(), eyes_.clear();
  cutters3_.assign(o_.cutters.size(), {});
  for (std::size_t c = 0; c < cutters3_.size(); ++c) cutters3_[c].shape = prep(o_.cutters[c]).cutter;
  sky3_.clear();
  for (Run& r : runs3_)
    if (r.part >= 0 && !r.shared)
      if (const auto& shown = shared_run3(std::uint32_t(r.part))->made) r.shared = {shown, shown->run.get()}, r.shown = shown.get();
  shows3_ = !scene3_->cards.empty() || !scene3_->densities.empty() || !scene3_->lines.empty() || sees_sky(*scenes_[0]) || std::ranges::any_of(runs3_, &Run::shows);
  if (!shows3_) return;
  light_->clear();
  // Nothing needs these two to be the opening's, so they cost no evaluation there: every place in the frame counts from the
  // one origin, and the exposure is one number.
  const Scene& s0 = *scenes_[0];
  const std::uint32_t camera = std::uint32_t(e_.camera);
  const eval::Mat4& cam = world(at(s0, camera), Reader::W9);
  origin_ = eval::counted_from(cam, prep(camera).projection, eval::nearest_height(prep(camera).projection, node(s0, camera)), e_.seen_by_several);
  exposure_ = f32(node(s0, camera)[P::ExposureEv100][0]);
}

bool shows_light(const Scene3& s) {
  return std::any_of(s.runs.begin(), s.runs.end(), [](const Scene3::Placed& p) { return p.run->lit; }) ||
         std::any_of(s.cards.begin(), s.cards.end(), [](const Card& c) { return c.domain == S::RadiometricDomain::SceneReferred; }) ||
         s.lights_air();
}

Lamp lamp_of(const OpenedScene::Impl& o, eval::FrameLight::Lamp&& from) {
  const eval::NodePrep& p = o.e->nodes[from.node];
  Lamp out{p.light, p.angular_size, p.width, p.height, p.two_sided, p.casts_shadows, std::move(from.value)};
  if (o.shaders)
    if (const auto named = o.shaders->lamps.find(from.node); named != o.shaders->lamps.end()) out.named = named->second;
  return out;
}

// A solid of one to four pixels is found by some of the raster's samples and not by others, so its light changes from frame to
// frame as it moves, by a quarter to a twentieth, and its glow and its veil with it. A soft ball in the air holds still at any
// size (view3d/src/air.cpp). So from 6 of 1080 parts of the frame's height across down to 4 the solid's light goes over to one,
// as much as its outline sends, right before it. The solid stays where it is, dark, and hides what it hid.
void Writer::small_lamps() {
  constexpr double kNone = 6, kAll = 4;
  if (ctx_.all_light) return;  // every ray finds a lamp there, however small
  // A lamp's light is only seen beside it where the finish spreads it; without one the solid is steadier, and smaller.
  const double spread = finish_ ? 20 * std::max({double(finish_->bloom), double(finish_->halation), .3 * double(finish_->glare)}) : 0;
  if (!(spread > 0) || !shows3_ || own3_.empty() || std::ranges::none_of(own3_, [&](std::uint32_t i) { return o_.shining[i] != nullptr; })) return;
  const std::size_t m = scenes_.size(), n = own3_.size(), middle = m / 2;
  // A frame that moves is looked up from two views, which know of nothing in the air (view3d/shutter.h): a lamp alone is not worth another blur.
  if (m > 1 && scene3_->densities.empty() && lines3_.empty()) return;
  using V = std::array<double, 3>;
  const auto dot = [](const V& a, const V& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; };
  const auto cross = [](const V& a, const V& b) { return V{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; };
  const auto smooth = [](double x) { x = std::clamp(x, 0., 1.); return x * x * (3 - 2 * x); };
  std::size_t at = 0;
  for (Run& r : runs3_) {
    if (r.shared) continue;
    for (Draw3& d : r.draws) {
      const std::size_t j = at++;
      const std::uint32_t i = own3_[j];
      const Facing* const facing = o_.shining[i].get();
      const auto& light = d.material.emission;
      const double most = std::max({light[0], light[1], light[2]});
      if (!facing || d.translucent || !d.cut_by.empty() || !(most > 1)) continue;
      const eval::Bounds& box = node(*scenes_[middle], i).local_bounds;
      if (box.empty()) continue;
      // The ellipsoid in its box at each step, seen from the eye; then the ball that stands for it.
      double across = 0, amount = 0;  // of 1080 parts of the frame's height, in the middle of the frame; and of its light
      std::vector<Pose> poses(m);
      for (std::size_t s = 0; s < m; ++s) {
        const Pose& p = poses3_[s * n + j];
        const eval::Mat4& eye = eyes_[s];
        const CameraStep& camera = camera_steps_[s];
        const auto column = [&](std::size_t c) { return V{p.turn[4 * c], p.turn[4 * c + 1], p.turn[4 * c + 2]}; };
        V half[3], place = p.at;
        for (std::size_t c = 0; c < 3; ++c) {
          const V along = column(c);
          const double by = .5 * (box.max[c] - box.min[c]), to = .5 * (box.max[c] + box.min[c]);
          for (std::size_t x = 0; x < 3; ++x) half[c][x] = by * along[x], place[x] += to * along[x];
        }
        const bool perspective = camera.projection == S::Projection::Perspective;
        V to = perspective ? V{place[0] - eye[12], place[1] - eye[13], place[2] - eye[14]} : V{-eye[8], -eye[9], -eye[10]};
        const double far = std::sqrt(dot(to, to));
        if (!(far > 0) || !std::isfinite(far)) { poses.clear(); break; }
        for (double& x : to) x /= far;
        // Across the line of sight, by the camera's own axes, so that the ball turns with nothing.
        V u{eye[0], eye[1], eye[2]};
        const double leans = dot(u, to);
        for (std::size_t x = 0; x < 3; ++x) u[x] -= leans * to[x];
        const double wide = std::sqrt(dot(u, u));
        if (!(wide > 0)) { poses.clear(); break; }
        for (double& x : u) x /= wide;
        const V v = cross(to, u);
        double uu = 0, uv = 0, vv = 0, deep = 0;  // and from its middle to its foremost point
        for (const V& h : half) uu += dot(h, u) * dot(h, u), uv += dot(h, u) * dot(h, v), vv += dot(h, v) * dot(h, v);
        if (facing->rim.empty())
          for (const V& h : half) deep += std::abs(dot(h, to));
        const V on{dot(column(0), to), dot(column(1), to), dot(column(2), to)};
        for (const auto& f : facing->rim) deep = std::max(deep, -(f[0] * on[0] + f[1] * on[1] + f[2] * on[2]));
        const double size = std::sqrt(uu + vv);
        deep = std::max(deep, .05 * size);  // a flat one has a ball of some depth too
        // What the camera cuts off, near or far, is the solid's to show.
        const V ahead{-eye[8], -eye[9], -eye[10]};
        const double away = dot(V{place[0] - eye[12], place[1] - eye[13], place[2] - eye[14]}, ahead) / std::sqrt(dot(ahead, ahead));
        if (!(size > 0) || (perspective && far <= 2 * deep) || away - 1.2 * deep <= camera.near || away + deep >= camera.far) { poses.clear(); break; }
        const double first = std::max(std::sqrt(uu), .02 * size), second = std::max(std::sqrt(std::max(uu * vv - uv * uv, 0.)) / first, .02 * size);
        // As wide as it but thin, and as near as its front.
        constexpr double kWide = 1.3, kThin = .05;
        const double nearer = (1 + kThin) * deep, by = kWide * (perspective ? (far - nearer) / far : 1);
        Pose& ball = poses[s];
        ball = p;
        for (std::size_t x = 0; x < 3; ++x) {
          ball.turn[x] = f32(by * (first * u[x] + uv / first * v[x])), ball.turn[4 + x] = f32(by * second * v[x]), ball.turn[8 + x] = f32(kThin * deep * to[x]);
          ball.at[x] = place[x] - nearer * to[x];
        }
        if (s != middle) continue;
        across = 1080 * std::sqrt(first * second) / (perspective ? far * std::tan(.5 * double(camera.vertical_fov)) : .5 * double(camera.ortho_height));
        // What it covers there, of what the ball does, whose light over its outline is 2/7 of its middle's.
        double covers = facing->faces.empty() ? std::numbers::pi * std::sqrt(std::max(uu * vv - uv * uv, 0.)) : 0;
        const V w{dot(cross(column(1), column(2)), to), dot(cross(column(2), column(0)), to), dot(cross(column(0), column(1)), to)};
        for (const auto& f : facing->faces) covers += std::abs(f[0] * w[0] + f[1] * w[1] + f[2] * w[2]);
        amount = covers / (std::numbers::pi * first * second * kWide * kWide * (2. / 7));
      }
      if (poses.empty() || !(across > 0) || !(amount > 0)) continue;
      const double share = smooth((kNone - across) / (kNone - kAll)) * smooth((most - 1) / 2) * smooth(spread);
      if (!(share > 0)) continue;
      Density a;
      a.kind = Density::Kind::Ball, a.domain = d.domain, a.entity = d.entity;
      a.color = light;
      a.amount = f32(share * amount);
      a.pose = std::move(poses);
      d.material.in_air = f32(share);
      scene3_->densities.push_back(std::move(a));
    }
  }
}

std::shared_ptr<const Scene3> Writer::tier1() {
  Scene3& t = *scene3_;
  const std::size_t m = scenes_.size(), n = own3_.size();
  for (Shading& s : shading3_) seal(*s.call);
  for (Kernel3& kd : kernels3_) {
    std::vector<float>& params = kd.params;
    const std::size_t leaves = prep(kd.node).kernel.leaves.size();
    bool held = true;
    for (std::size_t s = 1; s < m && held; ++s)
      held = leaves == 0 || std::memcmp(params.data() + s * leaves, params.data(), leaves * sizeof(float)) == 0;
    Kernel& to = runs3_[kd.run].draws[kd.draw].kernel;
    const std::size_t reads = to.texture_count;
    for (std::size_t s = 1; s < m && held; ++s)
      for (std::size_t t = 0; t < reads && held; ++t) {
        const FrameTexture& next = kd.textures[s * reads + t];
        held = (!next.maker() || next.maker()->finite) && texture_hash(next) == texture_hash(kd.textures[t]);
      }
    if (held) params.resize(leaves), kd.textures.resize(reads);
    to.params = std::move(params), to.textures = std::move(kd.textures);
  }
  for (Shape3& s : shapes3_) runs3_[s.run].draws[s.draw].shape = s.bent.empty() ? shape_at(prep(s.node), s.along, std::move(s.bend), std::exchange(s.told, std::nullopt), s.rest.sample) : bent_at(prep(s.node), s.bent, s.rest.bent);
  for (Marks3& m : marks3_) put_marks(*scenes_[0], std::move(m), runs3_[m.run].draws[m.draw]);
  std::vector<std::shared_ptr<const eval::RowWork>> places;
  for (Rows3& r : rows3_) places.push_back(std::make_shared<const eval::RowWork>(r.places.done()));
  for (Copied3& c : copied3_) {
    auto made = copied(c.node, rows3_[c.rows]);
    made->places = places[c.rows];
    collapse(c.below);
    made->below = std::move(c.below);
    (c.run == Copied3::kLines ? t.lines[c.draw].copied : runs3_[c.run].draws[c.draw].copied) = std::move(made);
  }
  std::size_t at = 0;  // the draw's place in own3_
  FrameBlock* const memory = ctx_.blocks && n ? &block() : nullptr;
  // The worker's hasher; one of the writer's own only where it has none (a tool's or a test's writer).
  std::optional<PathHasher> local;
  PathHasher& hasher = ctx_.paths ? *ctx_.paths : local.emplace();
  std::erase_if(runs3_, [](const Run& r) { return !r.shows(); });  // after the kernels' places in it were used
  if (boxes_) {
    std::size_t j = 0;
    for (const Run& r : runs3_)
      if (r.shared) drawn_.insert(drawn_.end(), r.shown->drawn.begin(), r.shown->drawn.end());
      else for (std::size_t k = 0; k < r.draws.size(); ++k, ++j) drawn_.push_back({own3_[j], boxes3_[j]});
  }
  small_lamps();
  auto closed = closed3_.begin();
  for (Run& r : runs3_) {
    if (r.shared) {
      r.shared = seen_run3(std::uint32_t(r.part), *r.shown, std::move(r.shared));
      continue;
    }
    r.leaves = BlockArray<Hash>(r.draws.size(), BlockAllocator<Hash>(memory));
    for (std::size_t j = 0; j < r.draws.size(); ++j) {
      Draw3& d = r.draws[j];
      // The steps are one where the view-relative matrices are, as the snapshot stores them (collapse).
      const CutterPlace* const exact = d.cut_by.empty() ? nullptr : exacts3_.data() + at;
      if (closed != closed3_.end() && closed->own == at) d.double_sided = (closed++)->in;
      const Pose* own = poses3_.data() + at++;
      bool held = true;
      if (m > 1) {
        const Mat4 first = seen_from(own[0], origin_);
        for (std::size_t k = 1; k < m && held; ++k) held = same_bits(seen_from(own[k * n], origin_), first);
      }
      const std::size_t steps = held ? 1 : m;
      BlockArray<Pose> model{BlockAllocator<Pose>(memory)};
      model.reserve(steps);
      for (std::size_t k = 0; k < steps; ++k) model.push_back(own[k * n]);
      d.model = std::move(model);
      if (exact) {  // which may tell steps apart where the poses don't
        for (std::size_t k = 0; k < m; ++k) d.exact.push_back(exact[k * n]);
        if (std::ranges::all_of(d.exact, [&](const CutterPlace& p) { return p == d.exact[0]; })) d.exact.resize(1);
      }
      hasher.add(d, &r.leaves[j]);
    }
    ++ctx_.counts->runs3.written;
    ctx_.counts->draws3_written += r.draws.size();
  }
  hasher.finish();
  for (Run& r : runs3_) t.add(r.shared ? std::move(r.shared) : make_run3(std::move(r.draws), std::move(r.leaves), memory));
  eval::FrameLight light;
  if (!sky3_.empty()) {
    light = light_->done();
    if (!light.picture.dark()) {
      const eval::NodePrep& p = prep(std::uint32_t(e_.sky_picture));
      BlockArray<Draw3> sky(1);
      Draw3& d = sky[0];
      d.mesh = sky_box(), d.entity = p.entity;
      for (std::size_t k = 0; k < sky3_.size(); ++k) {
        const ir::PictureValue& v = light.picture.at(k);
        Pose at{Mat4{}};
        for (std::size_t c = 0; c < 3; ++c)
          for (std::size_t r = 0; r < 3; ++r) at.turn[4 * c + r] = f32(v.turn[3 * c + r] * sky3_[k].reach);
        at.turn[15] = 1, at.at = sky3_[k].at;
        d.model.push_back(at);
      }
      if (std::ranges::all_of(d.model, [&](const Pose& x) { return x == d.model[0]; })) d.model.resize(1);
      const auto& color = light.picture.at(0).color;
      d.material = {{0, 0, 0, 1}, 0, 0, {color[0], color[1], color[2]}};
      d.maps.push_back({S::SurfaceMapKind::Emission, p.sky_image->image, {1, 0, 0, 1, 0, 0}, S::Spread::Repeat, S::Spread::Pad});
      t.add(make_run3(std::move(sky)));
      if (boxes_) drawn_.push_back({std::uint32_t(e_.sky_picture), {}});
    }
  }
  if (!t.runs.empty() || !t.densities.empty() || !t.lines.empty()) t.origin = origin_;
  if (!t.runs.empty()) {
    for (Cutter& c : cutters3_)
      if (std::ranges::all_of(c.place, [&](const Pose& p) { return same_bits(p, c.place[0]); })) c.place.resize(1);
    for (Cutter& c : cutters3_)
      if (std::ranges::all_of(c.exact, [&](const CutterPlace& p) { return p == c.exact[0]; })) c.exact.resize(1);
    t.cutters = std::move(cutters3_);
  }
  const auto stands = [&](std::vector<Pose>& pose) {
    if (std::ranges::all_of(pose, [&](const Pose& p) { return same_bits(seen_from(p, origin_), seen_from(pose[0], origin_)); })) pose.resize(1);
  };
  for (Density& a : t.densities) stands(a.pose);
  for (std::size_t k = 0; k < t.lines.size(); ++k) {
    Lines& l = t.lines[k];
    l.places = std::make_shared<const eval::RowWork>(lines3_[k].places.done());
    stands(l.pose);
    if (std::ranges::all_of(l.part, [&](const Vec2& p) { return same_bits(p, l.part[0]); })) l.part.resize(1);
  }
  for (std::size_t c = 0; c < t.cards.size(); ++c) {
    collapse(cards3_[c].per_step);
    t.cards[c].plane = std::move(cards3_[c].per_step);
    t.cards[c].leaf = card_leaf(t.cards[c]);
  }
  for (Card& c : planes_) {
    c.leaf = card_leaf(c);
    t.cards.push_back(std::move(c));
  }
  if (t.develops()) t.air_look = e_.look, t.air_exposure = finish_ ? finish_->exposure : 1;
  if (shows_light(t)) {
    if (sky3_.empty()) light = light_->done();
    if (eval::FrameReach reach(e_, light.lamps); reach.asks()) {
      t.each_draw([&](std::uint32_t k, const Draw3& d) { reach.add(drawn_[k].node, d.domain == S::RadiometricDomain::SceneReferred, d.casts_shadows); });
      for (std::size_t c = 0; c < t.cards.size(); ++c) reach.add(cards3_[c].node, t.cards[c].domain == S::RadiometricDomain::SceneReferred, false);
      for (std::size_t k = 0; k < airs3_.size(); ++k)
        if (t.densities[k].lit) t.densities[k].lamps = reach.lights(airs3_[k]);
      reach.done();
      t.draw_lamps = std::move(reach.rows), t.lamps_of = std::move(reach.of);
    }
    for (eval::FrameLight::Lamp& l : light.lamps) {
      const eval::NodePrep& p = prep(l.node);
      t.lamps.push_back(lamp_of(o_, std::move(l)));
      if (p.stands_in >= 0 && p.casts_shadows)
        for (std::uint32_t k = 0; k < drawn_.size(); ++k)
          if (eval::is_under(e_.nodes, drawn_[k].node, p.stands_in)) t.lamps.back().stands_in.push_back(k);
    }
    t.sky = std::move(light.sky);
    t.fill = std::move(light.fill);
    t.sent = std::move(light.sent), t.sends = light.sends;
    if (e_.sky_picture >= 0 && !light.picture.dark()) {
      const eval::NodePrep::SkyImage& of = *prep(std::uint32_t(e_.sky_picture)).sky_image;
      SkyPicture& sky = t.picture.emplace(SkyPicture{of.image, of.seen, {}, std::move(light.picture)});
      for (const auto& c : of.caps) sky.caps.push_back({{f32(c[0]), f32(c[1]), f32(c[2])}, f32(c[3]), f32(c[4])});
    }
  }
  t.hash = scene3_hash(t);
  return std::move(scene3_);
}

std::shared_ptr<const ShaderCall> Writer::worn(std::uint32_t user, std::uint32_t shader, const PropertyAt& given, const Stated& stated, bool shared) {
  const ShaderPlan& plan = *o_.shaders;
  const ShaderPrep& p = plan.shaders[std::size_t(plan.place(shader))];
  // A shared run is known to hold across the shutter and is already taken at the first step.
  Shading* moving = nullptr;
  if (!shared && (scenes_.size() > 1 || ctx_.opens != times_.front()) && std::ranges::any_of(p.values, [&](const ShaderPrep::Value& v) {
        return v.whose == ShaderPrep::Value::Scene && (prep(user).shader_from != eval::kHere || o_.varies->node_varies(v.node));
      }))
    moving = &shading3_.emplace_back(Shading{user, &p, {}});
  return material_at(plan, shader, given, [&](std::uint32_t f) { return view_of(f); }, stated, moving);
}

std::optional<Draw3> Writer::draw3d(const Scene& sc, std::uint32_t i, bool shared) {
  // At the opening; its model and a kernel's parameters per step are added by tier1().
  const eval::NodePrep& p = prep(i);
  const EvaluatedNode& n = node(sc, i);
  const float alpha = f32(clamp01(n.opacity));
  if (!(alpha > 0)) return std::nullopt;
  Draw3 d;
  d.entity = p.entity;
  if (p.geometry.kind == NodeGeometry::Kind::Mesh) {
    d.kind = Draw3::Kind::Mesh;
    d.mesh = p.geometry.resource;
  } else if (p.shape || p.skin) {
    d.kind = Draw3::Kind::Shape;  // where along its samples it stands, or how it is bent, is each step's
  } else {
    const eval::KernelInfo& k = p.kernel;
    d.kind = Draw3::Kind::Kernel;
    d.kernel.kernel = k.hash;
    d.kernel.outputs.assign(k.outputs.begin(), k.outputs.end());
    d.kernel.leaf_count = std::uint32_t(k.leaves.size());
    d.kernel.u_samples = k.u_samples;
    d.kernel.v_samples = k.v_samples;
    d.kernel.bases = k.patches, d.kernel.wide_cells = k.wide_cells;
    d.kernel.texture_count = k.texture_count();
    d.kernel.folds = k.folds;
    d.kernel.domain = {f32(k.domain[0]), f32(k.domain[1]), f32(k.domain[2]), f32(k.domain[3])};
    if (k.rest[0] != eval::kNone) d.kernel.rest.assign(k.rest.begin(), k.rest.end());
  }
  const auto& base = n[P::BaseColor];
  const auto& emission = n[P::Emission];
  if (e_.colourless && no_colour(base)) return std::nullopt;
  d.material.base_color = {f32(base[0]), f32(base[1]), f32(base[2]), alpha};
  d.material.metalness = f32(n[P::Metalness][0]);
  d.material.roughness = f32(n[P::Roughness][0]);
  d.material.specular = f32(std::max(n[P::Specular][0], 0.0));
  if (!e_.colourless || !no_colour(emission)) d.material.emission = {f32(emission[0]), f32(emission[1]), f32(emission[2])};
  // What a shader gives lights others by what the build has measured of it, but for all the light, which finds it in the frame.
  if (p.shader < 0 ? d.material.emission != Vec3{} : ctx_.all_light) d.material.throws = p.lights_others;
  if (const float share = p.color_by ? f32(clamp01(n[P::ColorByShare][0])) : 0; share > 0) {
    const eval::NodePrep::ColorByPrep& by = *p.color_by;
    if (share == 1) d.material.base_color = {0, 0, 0, alpha};
    std::vector<GradientStop> stops;
    for (const auto& [place, rgb] : by.stops) stops.push_back({place, {rgb[0], rgb[1], rgb[2], 1}});
    d.color_by = ValueColor{by.value, by.low, by.high, nullptr, share, p.shape ? p.shape_value : p.kernel.value, {}};
    if (by.scale) {
      const double low = n.paints->shader[p.scale_value][0], high = n.paints->shader[p.scale_value][1];
      d.color_by->low = f32(low), d.color_by->high = f32(high);
      d.color_by->scale = scale_of(*by.scale, low, high, stops);
      if (const auto& none = by.scale->none(); !none)
        for (std::size_t k = 0; k < 3; ++k) d.color_by->scale->none[k] = f32(base[k]);
    }
    d.color_by->stops = kept_list(make_stop_list(std::move(stops), by.interpolation, false));
    if (p.bend && by.value <= S::SurfaceValue::Z) {  // the place at rest, not where it stands
      d.color_by->value = p.shape ? S::SurfaceValue::Vertex : S::SurfaceValue::Formula;
      if (p.shape) d.color_by->output = kRestPlace + std::uint32_t(by.value);
    }
  }
  if (p.lines && p.lines->color[3] > 0 && d.kind == Draw3::Kind::Kernel)
    d.lines = SurfaceLines{p.lines->u, p.lines->v, p.lines->color, p.lines->width, {f32(clamp01(n[P::TrimStart][0])), f32(clamp01(n[P::TrimEnd][0]))}};
  if (p.overlaid && p.domain != S::RadiometricDomain::DisplayReferred) d.layers = layers_over(n);
  d.vertex_colors = p.vertex_colors;
  d.translucent = alpha < 1.0f;
  const bool unlit = p.domain == S::RadiometricDomain::DisplayReferred;
  for (std::size_t k = 0; k < p.maps.size(); ++k) {
    const eval::NodePrep::MapPrep& m = p.maps[k];
    if (unlit && m.kind != S::SurfaceMapKind::Color && m.kind != S::SurfaceMapKind::Cut) continue;
    Shown is = shown(n.paints->maps[k]);
    d.maps.push_back({m.kind, is.picture, to_image(n.paints->maps[k].place), m.paint->wrap_u, m.paint->wrap_v, m.paint->pixelated, m.alpha, m.uv_set, m.strength, std::move(is.view)});
    if (m.kind == S::SurfaceMapKind::Cut) d.cut = p.cut;
    d.translucent = d.translucent || m.alpha;
    if (m.alpha) d.material.base_color[3] = f32(n.opacity);  // held to 0 .. 1 once the image's is multiplied in
  }
  d.translucent = d.translucent || p.lets_through;
  const auto given = [&](std::uint32_t v, S::PropertyId, std::uint32_t x) {
    return n.paints->shader[p.value_at(v)][x];
  };
  const auto& size = n[P::RestSize];
  const auto rest = [&] { return eval::at_rest_of(p.at_rest, size[0], size[1], size[2]); };
  if (p.shader >= 0) {
    d.material.emission = {0, 0, 0};
    d.shader = worn(i, std::uint32_t(p.shader), given, {.light = {emission[0], emission[1], emission[2]}, .rest = rest()}, shared);
    if (d.shader->point == S::ShaderPoint::SurfaceMaterial) d.material.metalness = 0, d.material.roughness = 1;  // the shader's to say
  }
  d.domain = p.domain == S::RadiometricDomain::Inherit ? S::RadiometricDomain::SceneReferred : p.domain;
  if (d.domain == S::RadiometricDomain::DisplayReferred) {  // drawn unlit: these show nothing
    d.material.metalness = 0;
    d.material.roughness = 0;
    d.material.specular = 1, d.material.throws = 1;
    d.material.emission = {0, 0, 0};
  }
  d.double_sided = p.double_sided;
  if (!p.cut_by.empty()) {
    d.double_sided |= !p.body && p.body_with == eval::kNone;  // opened without a face, it is seen from inside
    for (const std::uint32_t c : p.cut_by) d.cut_by.push_back(std::uint32_t(std::ranges::lower_bound(o_.cutters, c) - o_.cutters.begin()));
    const std::uint32_t first = p.body_with != eval::kNone ? p.body_with : i;
    const auto joint = std::ranges::lower_bound(o_.joints, first);
    if (Draw3::InBody lies{p.at_rest, {f32(size[0]), f32(size[1]), f32(size[2])}}; (p.body || p.body_with != eval::kNone) && lies != Draw3::InBody{}) d.in_body = lies;
    d.body = p.body, d.joint = joint != o_.joints.end() && *joint == first ? std::uint32_t(joint - o_.joints.begin()) + 1 : 0;
    const auto& rgb = n[P::CutColor];
    if (p.body && (p.base.states(std::size_t(P::CutColor)) || p.track[std::size_t(P::CutColor)] >= 0)) d.cut_color = Vec3{f32(rgb[0]), f32(rgb[1]), f32(rgb[2])};
    if (p.body && p.inside >= 0) {
      const auto stated = [&](std::size_t k) -> std::optional<std::array<double, 3>> {
        if (p.inside_values[k] == eval::kNone) return std::nullopt;
        return std::array{given(p.inside_values[k], {}, 0), given(p.inside_values[k], {}, 1), given(p.inside_values[k], {}, 2)};
      };
      const auto color = stated(0), light = stated(2);
      if (color) d.cut_color = Vec3{f32((*color)[0]), f32((*color)[1]), f32((*color)[2])};
      if (light) d.cut_light = Vec3{f32((*light)[0]), f32((*light)[1]), f32((*light)[2])};
      if (p.matter >= 0) {
        // A skin that glows by an image says nothing of what its body sends inside.
        const bool pictured = std::ranges::any_of(p.maps, [](const auto& m) { return m.kind == S::SurfaceMapKind::Emission; });
        const std::array<double, 3> skin = pictured ? std::array<double, 3>{} : std::array{emission[0], emission[1], emission[2]};
        d.cut_shader = worn(i, std::uint32_t(p.matter), given, {.light = light.value_or(skin), .rest = rest()}, shared);
      }
    }
  }
  d.sheet = !p.marks.empty() && p.sheet;
  if (!p.marks.empty() && d.translucent) d.shared_fade = alpha;
  d.casts_shadows = p.casts_shadows && !p.lets_through && d.domain == S::RadiometricDomain::SceneReferred;
  d.glass = d.translucent && d.domain == S::RadiometricDomain::SceneReferred && (p.lets_through || e_.never_opaque(i));
  if (const double own = clamp01(n[P::Opacity][0]); !p.marks.empty() && d.glass && own > 0) d.shared_fade = f32(alpha / own);
  if (const auto& c = p.clear) {
    d.clear = Clear{c->ior, c->depth, c->thin};
    d.translucent = d.glass = true, d.double_sided = c->thin, d.layers = nullptr;
    d.material.metalness = 0, d.material.specular = d.material.throws = 1, d.material.emission = {0, 0, 0};
  }
  return d;
}

std::optional<Density> Writer::density(const Scene& s0, std::uint32_t i) {
  // At the opening; its pose per step is added by sections_at.
  const eval::NodePrep& p = prep(i);
  const EvaluatedNode& n = node(s0, i);
  if (!n.visible) return std::nullopt;
  if (p.density.kind == S::DensityKind::Gas) return std::nullopt;  // C12-densities draws it from its samples (package.fbs GasOf); until then nothing is
  Density a;
  a.kind = Density::Kind(p.density.kind), a.covers = p.density.covers;
  a.domain = p.domain == S::RadiometricDomain::Inherit ? S::RadiometricDomain::SceneReferred : p.domain;
  const auto& color = n[P::LightColor];
  if (e_.colourless && no_colour(color)) return std::nullopt;
  for (std::size_t c = 0; c < 3; ++c) a.color[c] = std::max(f32(color[c]), 0.f);
  // What a mist lets through is a power of its thickness: a ball that hides all of what lies behind it has no end of it.
  const double opacity = clamp01(n.opacity), of = a.covers && a.kind != Density::Kind::Haze ? -std::log(1 - std::min(opacity, .9999)) : opacity;
  a.amount = f32(std::max(n[P::Strength][0], 0.) * of);
  a.shape[0] = a.kind == Density::Kind::Haze ? p.density.height : p.density.core;
  a.entity = p.entity;
  if (a.kind == Density::Kind::Shader) {
    a.color = {}, a.amount = f32(clamp01(n[P::Strength][0]) * opacity), a.shape[0] = float(p.density.divide);
    a.boxed = p.density.boxed, a.low = p.density.low, a.high = p.density.high;
    if (!(a.amount > 0)) return std::nullopt;
    a.shader = worn(i, std::uint32_t(p.shader), [&](std::uint32_t v, S::PropertyId, std::uint32_t x) {
      return n.paints->shader[p.value_at(v)][x];
    }, {}, false);
    return a;
  }
  if (a.kind == Density::Kind::Cloud) {
    const auto& use = o_.clouds.at(i);
    const float depth = p.density.cloud->thick;
    const Pose at = pose(s0, i);
    const auto t = [&](std::size_t k) { return double(at.turn[k]); };
    const double size = std::cbrt(std::fabs(t(0) * (t(5) * t(10) - t(9) * t(6)) - t(4) * (t(1) * t(10) - t(9) * t(2)) + t(8) * (t(1) * t(6) - t(5) * t(2))));
    a.cloud = use.cloud, a.lit = a.domain == S::RadiometricDomain::SceneReferred;
    a.shape = {float(p.density.divide), f32(opacity)}, a.amount = f32(std::max(n[P::Strength][0], 0.) * depth / std::max(size, 1e-30));
    if (a.lit)  // what is left at each throw of what a thick piece sends back: the light page's formula, "Light inside things"
      for (float& c : a.color) {
        const double C = std::min(double(c), .999), s = 4.09712 + 4.20863 * C - std::sqrt(9.59217 + 41.6808 * C + 17.7126 * C * C);
        c = f32((1 - s * s) / (1 - kCloudForward * s * s));
      }
    if (!(opacity > 0) || !(size > 0)) return std::nullopt;
    const double age = n[P::Age][0];
    if (!use.cloud) {
      a.cloud = std::make_shared<const Cloud>(cloud_of(puffs_at(*e_.rows, *p.density.cloud, rows_at(s0, i), use.from), age, use.always ? &*use.always : nullptr));
    } else if (use.always) {
      a.cloud = std::make_shared<const Cloud>(cloud_of(*use.puffs, age, &*use.always));
    }
    if (a.cloud->balls.empty()) return std::nullopt;
  }
  if (!(a.amount > 0) || (!a.covers && a.color == Vec3{})) return std::nullopt;  // a NaN shows nothing
  return a;
}

std::optional<Lines> Writer::lines(const Scene& s0, std::uint32_t i) {
  // At the opening; its places, its poses and its parts per step are added by sections_at, and what it is copied for by tier1().
  static_assert(std::size_t(Lines::kOf) == eval::kLineValues && int(Lines::Line) == int(eval::LineValue::Line) && int(Lines::Along) == int(eval::LineValue::Along) &&
                Lines::kNone == eval::kNone);
  const eval::NodePrep& p = prep(i);
  const eval::NodePrep::SpaceLinesPrep& said = *p.space_lines;
  const EvaluatedNode& n = node(s0, i);
  if (!n.visible) return std::nullopt;
  Lines l;
  l.domain = p.domain == S::RadiometricDomain::Inherit ? S::RadiometricDomain::SceneReferred : p.domain;
  const bool drawn = l.domain == S::RadiometricDomain::DisplayReferred;
  const auto& color = n[drawn ? P::StrokeColor : P::Emission];
  if (e_.colourless && no_colour(color)) return std::nullopt;
  for (std::size_t c = 0; c < 3; ++c) l.color[c] = drawn ? decoded(color[c]) : std::max(f32(color[c]), 0.f);
  l.opacity = f32(clamp01(n.opacity) * (drawn ? clamp01(n[P::StrokeOpacity][0]) : 1));
  l.width = f32(stroke_width(at(s0, i), Reader::W9));
  l.covers = said.covers;
  if (!(l.opacity > 0) || !(l.width > 0)) return std::nullopt;  // a NaN shows nothing
  if (said.glow != S::LineGlow::None) {
    const auto& glow = n[P::GlowColor];
    const bool stated = said.glow == S::LineGlow::Stated;
    for (std::size_t c = 0; stated && c < 3; ++c) l.glow_color[c] = drawn ? decoded(glow[c]) : std::max(f32(glow[c]), 0.f);
    l.glow = said.glow, l.glow_size = f32(n[P::GlowSize][0]), l.glow_strength = f32(n[P::GlowStrength][0]);
    if ((stated && no_colour(glow)) || !(l.glow_size > 0) || !(l.glow_strength > 0) || (stated ? l.glow_color : l.color) == Vec3{})
      l.glow = S::LineGlow::None, l.glow_color = {}, l.glow_size = l.glow_strength = 0;
    if (said.glow == S::LineGlow::Alone) l.covers = false;
  }
  if (!l.covers && (l.color == Vec3{} || said.glow == S::LineGlow::Alone) && l.glow == S::LineGlow::None) return std::nullopt;
  l.values = said.values, l.origin = said.origin, l.rows = said.rows;
  l.color_width = said.color_width, l.color_encoded = said.color_encoded;
  l.dots = said.dots, l.closed = said.closed, l.in_space = said.in_space, l.cap = said.cap;
  l.most_smear = said.most_smear, l.blur = f32(clamp01(n[P::MotionBlur][0]));
  l.entity = p.entity;
  if (said.looks) {
    WorkingRows looks(e_.rows, said.looks);
    step(looks, s0, i);
    l.looks = std::make_shared<const eval::RowWork>(looks.done());
  }
  return l;
}

std::optional<Card> Writer::card(const Scene& s0, std::size_t k) {
  // At the opening; its plane per step and its leaf are added by tier1().
  const std::uint32_t root = o_.card_roots[k];
  Card c;
  if (const Standing<CardContent>* held = shared_card(s0, k)) {
    c.content = held->made;
  } else if ((c.content = card_content(s0, root))) {
    ++ctx_.counts->cards.written;
    cards_finite_ = cards_finite_ && finite_draws(c.content->draws);
  }
  if (!c.content) return std::nullopt;
  c.entity = prep(root).entity;
  c.domain =
      prep(root).domain == S::RadiometricDomain::Inherit ? S::RadiometricDomain::DisplayReferred : prep(root).domain;
  return c;
}

std::shared_ptr<const CardContent> Writer::card_content(const Scene& s0, std::uint32_t root) {
  // Node i's transform in the frame of `root`: the locals from just below the root down to i,
  // composed (the identity for the root), never an inverse.
  auto in_card_frame = [&](std::uint32_t i) {
    eval::Mat4 m = kIdentity;
    for (std::uint32_t j = i; j != root; j = std::uint32_t(prep(j).parent)) m = eval::multiply(node(s0, j).local, m);
    return m;
  };
  std::vector<Draw2> made;
  picture_scene_ = &s0;
  eval::GroupRuns runs(e_, beside_in_groups(s0));
  const std::uint32_t self[1] = {root};
  paint(s0, self, [&](std::uint32_t i) {
    if (!prep(i).draws_2d() || prep(i).card != std::int32_t(root)) return;
    const eval::Mat4 frame = in_card_frame(i);
    const std::size_t before = made.size();
    draws(at(s0, i), ctx_.opens, made, nullptr, kCard, &frame);  // s0 may be the resident scene, or the first step's
    if (!e_.grouped.empty()) runs.add(e_.group_of[i], std::uint32_t(made.size() - before));
  }, [](std::uint32_t) {});
  ctx_.counts->records_made += made.size();
  if (made.empty()) return nullptr;
  return make_card_content(std::move(made), e_.grouped.empty() ? std::vector<DrawGroup>{} : groups_of(runs, s0));
}

// -- the view (Realizer::view) ---------------------------------------------------------------------

std::shared_ptr<const View> Writer::view(const Scene3& scene3) const {
  const bool tier1_empty = !scene3.shows();
  auto v = std::make_shared<View>();
  if (shows_light(scene3) || scene3.develops()) v->look = e_.look;
  v->background = background_;
  v->frame_size = {f32(e_.frame_size[0]), f32(e_.frame_size[1])};
  if (tier1_empty) {
    // Nothing shows the camera or the exposure: the sentinel (snapshot.fbs header).
    CameraStep step;
    step.view_from_world = mat4f(kIdentity);
    v->steps.push_back(step);
    v->hash = view_hash(*v);
    return v;
  }
  v->exposure_ev100 = exposure_;
  v->steps = camera_steps_;  // one per shutter step (sections_at)
  auto equal = [](const CameraStep& a, const CameraStep& b) {
    return same_bits(a.view_from_world, b.view_from_world) && a.projection == b.projection &&
           same_bits(a.vertical_fov, b.vertical_fov) && same_bits(a.ortho_height, b.ortho_height) &&
           same_bits(a.near, b.near) && same_bits(a.far, b.far) && same_bits(a.shift, b.shift) &&
           same_bits(a.aperture, b.aperture) && same_bits(a.focus, b.focus);
  };
  if (std::all_of(v->steps.begin(), v->steps.end(), [&](const CameraStep& s) { return equal(s, v->steps[0]); }))
    v->steps.resize(1);
  v->hash = view_hash(*v);
  return v;
}

}  // namespace palladion::scene::detail
