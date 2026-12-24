#include "palladion/scene/moments.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "palladion/scene/compose.h"
#include "palladion/scene/hashes.h"

namespace palladion::scene {
namespace {

double mix(double a, double b, double t) { return a + (b - a) * t; }
float mix(float a, float b, double t) { return float(mix(double(a), double(b), t)); }
/// Of a width or an opacity, which would not be there at 0.
template <class T>
T shown(T a, T b, double t) {
  return std::max(mix(a, b, t), std::min(a, b) / 4);
}
template <class T, std::size_t N>
std::array<T, N> mix(const std::array<T, N>& a, const std::array<T, N>& b, double t) {
  std::array<T, N> out;
  for (std::size_t k = 0; k < N; ++k) out[k] = mix(a[k], b[k], t);
  return out;
}

bool alike(const GeometryRef& a, const GeometryRef& b) {
  if (a.kind != b.kind) return false;
  if (a.hash == b.hash) return true;
  return a.kind == GeometryRef::Kind::Generated && a.path->points.size() == b.path->points.size() &&
         a.path->widths.size() == b.path->widths.size() &&
         std::ranges::equal(a.path->verbs, b.path->verbs);
}
bool alike(const std::optional<Stroke>& a, const std::optional<Stroke>& b) {
  return !a == !b && (!a || (a->join == b->join && a->cap == b->cap && a->miter_limit == b->miter_limit));
}
bool alike(const Gradient* a, const Gradient* b) {
  return !a == !b && (!a || (a->spread == b->spread && a->stops->hash == b->stops->hash));
}
bool alike(const PictureUse* a, const PictureUse* b) {
  return !a == !b && (!a || (!a->soft == !b->soft && (a->soft ? a->soft->hash == b->soft->hash : a->image == b->image) &&
                             a->tinted == b->tinted && a->inverse == b->inverse && a->pixelated == b->pixelated && !a->kept == !b->kept &&
                             a->wrap_u == b->wrap_u && a->wrap_v == b->wrap_v));
}
/// Whether the two are one thing at two moments.
bool alike(const Draw2& a, const Draw2& b) {
  return a.entity == b.entity && a.place == b.place && !a.scene_map == !b.scene_map && a.fill_rule == b.fill_rule &&
         a.paint == b.paint && a.blend == b.blend && alike(a.geometry, b.geometry) && alike(a.stroke, b.stroke) &&
         alike(a.gradient.get(), b.gradient.get()) && alike(a.picture.get(), b.picture.get());
}
bool alike(const DrawGroup& a, DrawGroup b) { return b.opacity = a.opacity, a == b; }

Draw2 between(const Draw2& a, const Draw2& b, double t) {
  Draw2 d = a;
  if (a.geometry.hash != b.geometry.hash) {
    const Path32 &from = *a.geometry.path, &to = *b.geometry.path;
    std::vector<Vec2> points(from.points.size());
    for (std::size_t k = 0; k < points.size(); ++k) points[k] = mix(from.points[k], to.points[k], t);
    std::vector<float> widths(from.widths.size());
    for (std::size_t k = 0; k < widths.size(); ++k) widths[k] = mix(from.widths[k], to.widths[k], t);
    d.geometry = GeometryRef::generated(make_path32({from.verbs.begin(), from.verbs.end()}, points, widths));
  }
  d.transform = mix(a.transform, b.transform, t);
  if (a.scene_map) d.scene_map = mix(*a.scene_map, *b.scene_map, t);
  d.placement = mix(a.placement, b.placement, t);
  if (a.stroke) d.stroke->width = shown(a.stroke->width, b.stroke->width, t);
  d.width_in_view = shown(a.width_in_view, b.width_in_view, t);
  for (std::size_t k = 0; k < 4; ++k) d.color[k] = std::clamp(k == 3 ? shown(a.color[k], b.color[k], t) : mix(a.color[k], b.color[k], t), 0.f, 1.f);
  d.opacity = std::min(shown(a.opacity, b.opacity, t), 1.f);
  if (a.gradient) {
    const Gradient &x = *a.gradient, &y = *b.gradient;
    d.gradient = std::make_shared<const Gradient>(Gradient{x.stops, x.spread, mix(x.place, y.place, t), mix(x.from, y.from, t), mix(x.to, y.to, t),
                                                           std::max(mix(x.from_radius, y.from_radius, t), 0.), std::max(mix(x.to_radius, y.to_radius, t), 0.)});
  }
  if (a.picture) {
    PictureUse use = *a.picture;
    use.place = mix(a.picture->place, b.picture->place, t);
    d.picture = std::make_shared<const PictureUse>(std::move(use));
  }
  return d;
}

struct Reach {
  double pixels_per_unit;
  const PathExtent& extent;

  /// How far a draw's farthest point goes between the two moments, in pixels.
  double operator()(const Draw2& a, const std::optional<OverlayHeader>& at_a, const Draw2& b, const std::optional<OverlayHeader>& at_b) const {
    const auto affine = [](const Draw2& d, const std::optional<OverlayHeader>& h) {
      if (d.place == Place::InView && h) return composed_affine(h->transform, d.placement);
      Affine2d out;
      std::ranges::copy(d.transform, out.begin());
      return out;
    };
    const Affine2d from = affine(a, at_a), to = affine(b, at_b);
    double most = 0;
    const auto point = [&](const Vec2& p, const Vec2& q) {
      const auto x = [](const Affine2d& m, const Vec2& v) { return m[0] * v[0] + m[2] * v[1] + m[4]; };
      const auto y = [](const Affine2d& m, const Vec2& v) { return m[1] * v[0] + m[3] * v[1] + m[5]; };
      most = std::max(most, std::hypot(x(to, q) - x(from, p), y(to, q) - y(from, p)));
    };
    const GeometryRef& g = a.geometry;
    if (g.kind == GeometryRef::Kind::Generated) {
      if (from != to || g.hash != b.geometry.hash)
        for (std::size_t k = 0; k < g.path->points.size(); ++k) point(g.path->points[k], b.geometry.path->points[k]);
    } else if (from != to) {
      const auto box = g.kind == GeometryRef::Kind::Resource ? extent(g.hash) : std::nullopt;
      if (!box) return HUGE_VAL;
      for (const std::size_t x : {0, 2})
        for (const std::size_t y : {1, 3}) point({(*box)[x], (*box)[y]}, {(*box)[x], (*box)[y]});
    }
    if (a.stroke) most += std::fabs(composed_width_d(b, at_b) - composed_width_d(a, at_a)) / 2;
    return most * pixels_per_unit;
  }
};

/// Whether the paint of a draw moves on it.
bool paint_moves(const Draw2& a, const Draw2& b) {
  if (a.picture) return a.picture->place != b.picture->place;
  if (!a.gradient) return false;
  const Gradient &x = *a.gradient, &y = *b.gradient;
  return x.place != y.place || x.from != y.from || x.to != y.to || x.from_radius != y.from_radius || x.to_radius != y.to_radius;
}
/// How much the light that a draw gives or takes changes.
double fades(const Draw2& a, const Draw2& b) {
  double most = std::fabs(a.opacity - b.opacity);
  for (std::size_t k = 0; k < 4; ++k) most = std::max<double>(most, std::fabs(a.color[k] - b.color[k]));
  return most;
}

using Three = std::array<double, 9>;  // three rows of three
Three mul(const Three& a, const Three& b) {
  Three out;
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c) out[3 * r + c] = a[3 * r] * b[c] + a[3 * r + 1] * b[3 + c] + a[3 * r + 2] * b[6 + c];
  return out;
}
Three inverse(const Three& m) {
  const double x = m[4] * m[8] - m[5] * m[7], y = m[5] * m[6] - m[3] * m[8], z = m[3] * m[7] - m[4] * m[6], by = 1 / (m[0] * x + m[1] * y + m[2] * z);
  return {x * by, (m[2] * m[7] - m[1] * m[8]) * by, (m[1] * m[5] - m[2] * m[4]) * by,
          y * by, (m[0] * m[8] - m[2] * m[6]) * by, (m[2] * m[3] - m[0] * m[5]) * by,
          z * by, (m[1] * m[6] - m[0] * m[7]) * by, (m[0] * m[4] - m[1] * m[3]) * by};
}
Three about_origin(const Between::Place& p) { return {p[0], p[4], p[8], p[1], p[5], p[9], p[2], p[6], p[10]}; }

/// The square root of `whole` and that root's inverse, by Denman and Beavers' iteration; false where it finds none.
bool root(const Three& whole, Three& on, Three& back) {
  on = whole, back = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  for (int turn = 0; turn < 12; ++turn) {
    const Three next = mix(on, inverse(back), .5);
    back = mix(back, inverse(on), .5);
    double most = 0;
    for (std::size_t k = 0; k < 9; ++k) {
      if (!std::isfinite(next[k])) return false;
      most = std::max(most, std::fabs(next[k] - on[k]));
    }
    on = next;
    if (most < 1e-10) return true;
  }
  return false;
}

}  // namespace

std::array<double, 16> thickened(const std::array<double, 16>& m) {
  using V3 = std::array<double, 3>;
  const V3 c[3] = {{m[0], m[1], m[2]}, {m[4], m[5], m[6]}, {m[8], m[9], m[10]}};
  const auto cross = [](const V3& x, const V3& y) { return V3{x[1] * y[2] - x[2] * y[1], x[2] * y[0] - x[0] * y[2], x[0] * y[1] - x[1] * y[0]}; };
  double most = 0;
  for (const V3& v : c) most = std::max(most, std::hypot(v[0], v[1], v[2]));
  const V3 n = cross(c[1], c[2]);
  if (std::fabs(c[0][0] * n[0] + c[0][1] * n[1] + c[0][2] * n[2]) > 1e-9 * most * most * most) return m;
  // The directions that the matrix loses, and that no point of the surface has: the longest of the cross products.
  const auto lost = [&](const V3 (&v)[3]) {
    V3 best{};
    double longest = 0;
    for (int i = 0; i < 3; ++i) {
      const V3 x = cross(v[i], v[(i + 1) % 3]);
      if (const double l = std::hypot(x[0], x[1], x[2]); l > longest) longest = l, best = {x[0] / l, x[1] / l, x[2] / l};
    }
    return best;
  };
  const V3 rows[3] = {{m[0], m[4], m[8]}, {m[1], m[5], m[9]}, {m[2], m[6], m[10]}};
  const V3 normal = lost(c), given = lost(rows);
  std::array<double, 16> out = m;
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t k = 0; k < 3; ++k) out[4 * k + r] += most * normal[r] * given[k];
  return out;
}

static Between::Place place_of(const Pose& p) {
  Between::Place out;
  std::ranges::copy(p.turn, out.begin());
  std::ranges::copy(p.at, out.begin() + 12);
  return out;
}
Between::Between(const Pose& a, const Pose& b, int step) : Between(place_of(a), place_of(b), step) {}
Pose Between::pose(int sixteenths) const {
  const Place p = at(sixteenths);
  Pose out;
  std::ranges::transform(p, out.turn.begin(), [](double x) { return float(x); });
  out.turn[12] = out.turn[13] = out.turn[14] = 0;
  std::copy_n(p.begin() + 12, 3, out.at.begin());
  return out;
}

Between::Between(const Place& a, const Place& b, int step) : a_(a), b_(b) {
  on_[3] = mul(about_origin(thickened(b)), inverse(about_origin(thickened(a))));
  for (int k = 3; k-- > 0 && 1 << k >= step && !straight_;) straight_ = !root(on_[k + 1], on_[k], back_[k]);
}

Between::Place Between::at(int sixteenths) const {
  const int from_a = sixteenths - 4;
  Place out = mix(a_, b_, from_a / 8.);
  if (straight_) return out;
  Three about = about_origin(a_);
  for (int k = 0; k < 4; ++k)
    if (std::abs(from_a) >> k & 1) about = mul(from_a < 0 ? back_[k] : on_[k], about);
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 3; ++c) out[4 * c + r] = about[3 * r + c];
  return out;
}

std::vector<std::shared_ptr<const OverlayStep>> overlay_moments(const FrameDescription& two, double pixels_per_unit, const PathExtent& extent) {
  if (two.overlay.size() < 2) return two.overlay;
  if (two.overlay.size() != 2) return {};
  const std::shared_ptr<const OverlayStep>&a = two.overlay[0], &b = two.overlay[1];
  if (a->draws.size() != b->draws.size() || !a->header != !b->header || a->base != b->base || a->over_scene != b->over_scene ||
      !std::ranges::equal(a->groups, b->groups, [](const DrawGroup& x, const DrawGroup& y) { return alike(x, y); }))
    return {};
  // From one of the two moments to the other is half the shutter.
  const Reach reach{2 * pixels_per_unit, extent};
  double most = 0, fade = 0;
  bool paint = false;
  const bool camera = a->header != b->header;
  for (std::size_t k = 0; k < a->draws.size(); ++k) {
    const Draw2 &x = *a->draws[k], &y = *b->draws[k];
    if (&x == &y && !(camera && x.place == Place::InView)) continue;
    if (&x != &y && !alike(x, y)) return {};
    most = std::max(most, reach(x, a->header, y, b->header));
    paint = paint || paint_moves(x, y);
    fade = std::max(fade, 2 * fades(x, y));
  }
  for (std::size_t k = 0; k < a->groups.size(); ++k) fade = std::max(fade, 2. * std::fabs(a->groups[k].opacity - b->groups[k].opacity));
  // Light is averaged after it is decoded, so a fade is not its middle; at an eighth of the whole range it is by under a code.
  std::size_t n = paint ? 4 : 1;
  while (n < kMostMoments && (most > kMomentReach * double(n) || fade > 0.125 * double(n))) n *= 2;
  if (n == 2) return two.overlay;

  std::vector<std::shared_ptr<const OverlayStep>> out;
  for (std::size_t m = 0; m < n; ++m) {
    const double t = ((double(m) + 0.5) / double(n) - 0.25) * 2;
    std::optional<OverlayHeader> header = a->header;
    if (header) *header = {mix(a->header->transform, b->header->transform, t), shown(a->header->stroke_scale, b->header->stroke_scale, t)};
    std::shared_ptr<const OverlayStep> step;
    if (a->list == b->list) {
      step = with_header(a, header);
    } else {
      auto made = std::make_shared<std::vector<Draw2>>();
      made->reserve(a->draws.size());  // `order` points into it
      std::vector<const Draw2*> order(a->draws.begin(), a->draws.end());
      for (std::size_t k = 0; k < order.size(); ++k)
        if (order[k] != b->draws[k]) order[k] = &made->emplace_back(between(*order[k], *b->draws[k], t));
      step = make_overlay_step(std::move(order), {std::shared_ptr<const void>(std::move(made)), a}, header);
      if (a->base) step = with_base(std::move(step), *a->base);
      if (a->over_scene) step = with_over_scene(std::move(step));
    }
    if (!a->groups.empty()) {
      std::vector<DrawGroup> groups = a->groups;
      for (std::size_t k = 0; k < groups.size(); ++k) groups[k].opacity = std::clamp(shown(groups[k].opacity, b->groups[k].opacity, t), 0.f, 1.f);
      if (groups != a->groups || step->groups.empty()) step = with_groups(std::move(step), std::move(groups));
    }
    out.push_back(std::move(step));
  }
  return out;
}

}  // namespace palladion::scene
