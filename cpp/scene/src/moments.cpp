#include "palladion/eval/tables.h"
#include "palladion/scene/moments.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <type_traits>

#include <flatbuffers/flatbuffers.h>

#include "palladion/eval/tables.h"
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
  return !a == !b && (!a || (a->spread == b->spread && a->stops->hash == b->stops->hash && a->grain.hash == b->grain.hash));
}
bool alike(const PictureUse* a, const PictureUse* b) {
  return !a == !b && (!a || (!a->soft == !b->soft && (a->soft ? a->soft->hash == b->soft->hash : a->image == b->image) &&
                             a->tinted == b->tinted && a->inverse == b->inverse && a->pixelated == b->pixelated && !a->kept == !b->kept &&
                             a->wrap_u == b->wrap_u && a->wrap_v == b->wrap_v));
}
/// A field, a form under light, a soft edge, a drawing at rest and a shader: only one that holds still. One that changes has the frame described at each
/// of its steps.
template <class T>
bool same(const std::shared_ptr<const T>& a, const std::shared_ptr<const T>& b) {
  return a == b || (a && b && a->hash == b->hash);
}
/// Whether the two are one thing at two moments.
bool alike(const Draw2& a, const Draw2& b) {
  return a.entity == b.entity && a.place == b.place && !a.scene_map == !b.scene_map && a.fill_rule == b.fill_rule &&
         a.paint == b.paint && a.blend == b.blend && alike(a.geometry, b.geometry) && alike(a.stroke, b.stroke) &&
         alike(a.gradient.get(), b.gradient.get()) && alike(a.picture.get(), b.picture.get()) && same(a.field, b.field) &&
         same(a.form, b.form) && same(a.edge, b.edge) && same(a.rest, b.rest) && same(a.shader, b.shader);
}
bool alike(const DrawGroup& a, DrawGroup b) { return b.opacity = a.opacity, a == b; }

/// A flat place on its way: its origin goes straight and it turns and grows evenly about it, as a thing in space does.
struct Way {
  Affine2d a, b;
  std::optional<Between> turning;
  template <class T>
  Way(const std::array<T, 6>& from, const std::array<T, 6>& to) {
    std::ranges::copy(from, a.begin()), std::ranges::copy(to, b.begin());
    if (!std::equal(a.begin(), a.begin() + 4, b.begin())) turning.emplace(in_space(a), in_space(b));
  }
  Affine2d at(int sixteenths) const {
    Affine2d out = mix(a, b, (sixteenths - 4) / 8.);
    if (!turning) return out;
    const Between::Place p = turning->at(sixteenths);
    return {p[0], p[1], p[4], p[5], p[12], p[13]};
  }
  static Between::Place in_space(const Affine2d& m) {
    const double area = std::fabs(m[0] * m[3] - m[1] * m[2]);
    return {m[0], m[1], 0, 0, m[2], m[3], 0, 0, 0, 0, area > 0 ? std::sqrt(area) : 1, 0, m[4], m[5], 0, 1};
  }
};
/// A draw's two moments, and what of them is the same for every other.
struct Pair {
  const Draw2 *a, *b;
  Way transform, placement;
  Pair(const Draw2& x, const Draw2& y) : a(&x), b(&y), transform(x.transform, y.transform), placement(x.placement, y.placement) {}
};

Draw2 between(const Pair& pair, int sixteenths) {
  const Draw2 &a = *pair.a, &b = *pair.b;
  const double t = (sixteenths - 4) / 8.;
  Draw2 d = a;
  if (a.geometry.hash != b.geometry.hash) {
    const Path32 &from = *a.geometry.path, &to = *b.geometry.path;
    std::vector<Vec2> points(from.points.size());
    for (std::size_t k = 0; k < points.size(); ++k) points[k] = mix(from.points[k], to.points[k], t);
    std::vector<float> widths(from.widths.size());
    for (std::size_t k = 0; k < widths.size(); ++k) widths[k] = mix(from.widths[k], to.widths[k], t);
    d.geometry = GeometryRef::generated(make_path32({from.verbs.begin(), from.verbs.end()}, points, widths));
  }
  std::ranges::transform(pair.transform.at(sixteenths), d.transform.begin(), [](double x) { return float(x); });
  if (a.scene_map) d.scene_map = mix(*a.scene_map, *b.scene_map, t);
  d.placement = pair.placement.at(sixteenths);
  if (a.stroke) d.stroke->width = shown(a.stroke->width, b.stroke->width, t);
  d.width_in_view = shown(a.width_in_view, b.width_in_view, t);
  for (std::size_t k = 0; k < 4; ++k) d.color[k] = std::clamp(k == 3 ? shown(a.color[k], b.color[k], t) : mix(a.color[k], b.color[k], t), 0.f, 1.f);
  d.opacity = std::min(shown(a.opacity, b.opacity, t), 1.f);
  d.brightness = std::max(mix(a.brightness, b.brightness, t), 0.f);
  if (a.brightness <= 1 && b.brightness <= 1) d.brightness = std::min(d.brightness, 1.f);  // what stays below white doesn't pass it on the way
  if (a.gradient) {
    const Gradient &x = *a.gradient, &y = *b.gradient;
    d.gradient = std::make_shared<const Gradient>(Gradient{x.stops, x.spread, mix(x.place, y.place, t), mix(x.from, y.from, t), mix(x.to, y.to, t),
                                                           std::max(mix(x.from_radius, y.from_radius, t), 0.), std::max(mix(x.to_radius, y.to_radius, t), 0.), x.grain});
  }
  if (a.picture) {
    PictureUse use = *a.picture;
    use.place = mix(a.picture->place, b.picture->place, t);
    d.picture = std::make_shared<const PictureUse>(std::move(use));
  }
  return d;
}

std::size_t points_of(schema::PathVerb v) {
  switch (v) {
    case schema::PathVerb::MoveTo:
    case schema::PathVerb::LineTo: return 1;
    case schema::PathVerb::QuadTo: return 2;
    case schema::PathVerb::CubicTo: return 3;
    default: return 0;
  }
}
std::optional<Affine2d> inverse(const Affine2d& m) {
  const double by = 1 / (m[0] * m[3] - m[1] * m[2]);
  if (!std::isfinite(by)) return std::nullopt;
  const double a = m[3] * by, b = -m[1] * by, c = -m[2] * by, d = m[0] * by;
  return Affine2d{a, b, c, d, -(a * m[4] + c * m[5]), -(b * m[4] + d * m[5])};
}

struct Reach {
  static constexpr double kLeast = 4;  // px that a stretch of an outline may change by, however short it is
  double pixels_per_unit;
  const PathExtent& extent;

  /// How far a draw's farthest point goes between the two moments, in pixels, or that of what it is painted with; nothing
  /// where the points of the two outlines are not each other's: a dash that stands where the one before it stood, a corner
  /// that a trimmed end has passed.
  std::optional<double> operator()(const Draw2& a, const std::optional<OverlayHeader>& at_a, const Draw2& b, const std::optional<OverlayHeader>& at_b) const {
    const auto affine = [](const Draw2& d, const std::optional<OverlayHeader>& h) {
      if (d.place == Place::InView && h) return composed_affine(h->transform, d.placement);
      Affine2d out;
      std::ranges::copy(d.transform, out.begin());
      return out;
    };
    const Affine2d from = affine(a, at_a), to = affine(b, at_b);
    using V = std::array<double, 2>;
    const auto on = [](const Affine2d& m, const V& v) { return V{m[0] * v[0] + m[2] * v[1] + m[4], m[1] * v[0] + m[3] * v[1] + m[5]}; };
    const auto apart = [](const V& p, const V& q) { return std::hypot(q[0] - p[0], q[1] - p[1]); };
    // What takes the paint's own places to the frame, at each moment.
    std::optional<std::array<Affine2d, 2>> paint;
    if (a.picture && (a.picture->place != b.picture->place || from != to)) paint = {composed_affine(from, a.picture->place), composed_affine(to, b.picture->place)};
    if (a.gradient && (a.gradient->place != b.gradient->place || from != to)) paint = {composed_affine(from, a.gradient->place), composed_affine(to, b.gradient->place)};
    std::optional<Affine2d> under;  // a place in the frame at the first moment, to the paint's own there
    if (paint && !(under = inverse(paint->front()))) return HUGE_VAL;
    double most = 0;
    const auto point = [&](const V& p, const V& q) {
      const V at = on(from, p);
      most = std::max(most, apart(at, on(to, q)));
      if (paint) most = std::max(most, apart(at, on(paint->back(), on(*under, at))));
    };
    if (a.gradient) {
      const Gradient &x = *a.gradient, &y = *b.gradient;
      const Affine2d here = composed_affine(from, x.place), there = composed_affine(to, y.place);
      const double wide = std::hypot(there[0], there[1]) + std::hypot(there[2], there[3]);
      most = std::max({apart(on(here, x.from), on(there, y.from)), apart(on(here, x.to), on(there, y.to)),
                       std::fabs(x.from_radius - y.from_radius) * wide, std::fabs(x.to_radius - y.to_radius) * wide});
    }
    const GeometryRef& g = a.geometry;
    if (g.kind == GeometryRef::Kind::Generated && g.hash != b.geometry.hash) {
      const Path32 &x = *g.path, &y = *b.geometry.path;
      std::size_t k = 0;
      std::optional<std::size_t> before;  // where the piece before this one starts
      for (std::size_t v = 0, n = 0; v < x.verbs.size(); ++v, k += n) {
        const auto verb = schema::PathVerb(x.verbs[v]);
        n = points_of(verb);
        const auto was = [&](std::size_t i) { return on(from, {x.points[i][0], x.points[i][1]}); };
        const auto is = [&](std::size_t i) { return on(to, {y.points[i][0], y.points[i][1]}); };
        if (verb == schema::PathVerb::MoveTo) {
          const double own = apart(was(k), is(k));
          if (before && (apart(was(*before), is(k)) < own || apart(was(k), is(*before)) < apart(was(*before), is(*before)))) return std::nullopt;
          before = k;
          continue;
        }
        for (std::size_t i = std::max<std::size_t>(k, 1); i < k + n; ++i) {
          const V p = was(i - 1), q = was(i), r = is(i - 1), s = is(i);
          const double changes = std::hypot((s[0] - r[0]) - (q[0] - p[0]), (s[1] - r[1]) - (q[1] - p[1]));
          if (changes * pixels_per_unit > kLeast && changes > (apart(p, q) + apart(r, s)) / 2) return std::nullopt;
        }
      }
    }
    if (g.kind == GeometryRef::Kind::Generated) {
      const auto wide = [](const Vec2& v) { return V{v[0], v[1]}; };
      if (from != to || paint || g.hash != b.geometry.hash)
        for (std::size_t k = 0; k < g.path->points.size(); ++k) point(wide(g.path->points[k]), wide(b.geometry.path->points[k]));
    } else if (from != to || paint) {
      const auto box = g.kind == GeometryRef::Kind::Resource ? extent(g.hash) : std::nullopt;
      if (!box) return HUGE_VAL;
      for (const std::size_t x : {0, 2})
        for (const std::size_t y : {1, 3}) point({(*box)[x], (*box)[y]}, {(*box)[x], (*box)[y]});
    }
    if (a.stroke) most += std::fabs(composed_width_d(b, at_b) - composed_width_d(a, at_a)) / 2;
    return most * pixels_per_unit;
  }
};

/// How much the light that a draw gives or takes changes.
double fades(const Draw2& a, const Draw2& b) {
  double most = std::max(std::fabs(a.opacity - b.opacity), std::fabs(a.brightness - b.brightness));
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

double size(const Three& m) {
  double most = 0;
  for (const double v : m) most = std::max(most, std::fabs(v));
  return most;
}
double volume(const Three& m) {
  return m[0] * (m[4] * m[8] - m[5] * m[7]) + m[1] * (m[5] * m[6] - m[3] * m[8]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
}

/// The turn in `m`, what is left of it without its stretch (the polar decomposition, by Newton's iteration); nothing for one
/// that mirrors or has no volume.
std::optional<Three> turn_of(Three m) {
  const double by = 1 / std::cbrt(volume(m));
  if (!(by > 0) || !std::isfinite(by)) return std::nullopt;
  for (double& v : m) v *= by;
  for (int k = 0; k < 40; ++k) {
    const Three i = inverse(m);
    Three next;
    for (std::size_t r = 0; r < 3; ++r)
      for (std::size_t c = 0; c < 3; ++c) next[3 * r + c] = (m[3 * r + c] + i[3 * c + r]) / 2;
    double most = 0;
    for (std::size_t n = 0; n < 9; ++n) most = std::max(most, std::fabs(next[n] - m[n]));
    m = next;
    if (most < 1e-7) return m;  // each step squares what is wrong
    if (!std::isfinite(most)) break;
  }
  return std::nullopt;
}

}  // namespace

std::optional<std::array<float, 4>> path_extent(std::span<const std::uint8_t> path) {
  flatbuffers::Verifier verifier(path.data(), path.size());
  if (path.empty() || !verifier.VerifyBuffer<schema::PathData>(nullptr)) return std::nullopt;
  const auto* points = flatbuffers::GetRoot<schema::PathData>(path.data())->points();
  if (!points || points->size() < 2) return std::nullopt;
  std::array<float, 4> box{INFINITY, INFINITY, -INFINITY, -INFINITY};
  for (std::uint32_t i = 0; i < points->size() / 2 * 2; ++i) {
    const float at = float(points->Get(i));
    box[i % 2] = std::min(box[i % 2], at), box[2 + i % 2] = std::max(box[2 + i % 2], at);
  }
  return box;
}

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

double largest_side(const std::array<double, 16>& m) {
  double most = 0;
  for (std::size_t c = 0; c < 3; ++c) {
    const double *a = &m[4 * c], *b = &m[4 * ((c + 1) % 3)];
    most = std::max(most, std::hypot(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]));
  }
  return most;
}

bool rows_come_or_go(const Lines& l) {
  // Of each value of a work's plan, whether it may be another at another step, and whether a row may have it at one and not at another.
  struct Changes { std::vector<char> values, rows; };
  const auto of = [](const eval::RowWork& w) {
    using Of = eval::RowPlan::Value::Of;
    const auto& values = w.ask->plan.values;
    Changes to{std::vector<char>(values.size()), std::vector<char>(values.size())};
    const std::size_t all = w.leaves.size() / std::max(w.steps, 1u);
    std::size_t from = 0;
    for (std::size_t i = 0; i < values.size(); ++i) {  // each after what it uses
      const eval::RowPlan::Value& v = values[i];
      const eval::RowTable* const t = v.of == Of::Row || v.of == Of::Stored ? w.tables->table(v.table) : nullptr;
      const auto first = t ? w.moment(0, v.table) : eval::RowTable::Moment{};
      for (std::uint32_t k = 1; k < w.steps; ++k) {
        if (t && t->samples() > 0) {
          const auto m = w.moment(k, v.table);
          if (!(t->rows_key(m) == t->rows_key(first))) to.rows[i] = to.values[i] = true;
          if (v.of == Of::Stored && t->sampled(v.column) && (m.k != first.k || m.share != first.share)) to.values[i] = true;
        }
        for (std::size_t n = from; n < from + v.leaves.size(); ++n)
          if (w.leaves[k * all + n] != w.leaves[n]) to.values[i] = true;
      }
      from += v.leaves.size();
      for (const auto& u : v.uses)
        if (to.values[u.value]) to.values[i] = true;
      if (v.itself != eval::kNone && to.values[v.itself]) to.values[i] = to.rows[i] = true;
    }
    return to;
  };
  const auto any = [](const std::vector<char>& in, std::uint32_t value) { return value != eval::kNone && in[value]; };
  if (l.places && l.places->steps > 1) {
    const Changes its = of(*l.places);
    const auto& wanted = l.places->ask->plan.wanted;
    if (any(its.rows, wanted[l.values[Lines::Place]]) || (l.values[Lines::Shown] != Lines::kNone && any(its.values, wanted[l.values[Lines::Shown]]))) return true;
  }
  if (!l.copied || !l.copied->places || l.copied->places->steps < 2 || !l.copied->places->ask->placing) return false;
  const Changes its = of(*l.copied->places);
  const eval::Placing& p = *l.copied->places->ask->placing;
  return any(its.values, p.shown) || any(its.values, p.which) || any(its.values, p.itself) || any(its.rows, p.place) || any(its.rows, p.turn) || any(its.rows, p.size);
}
bool comes_or_goes(const Scene3& s) {
  const auto one = [](const auto& places, const auto& turn) {
    double least = INFINITY, most = 0;
    for (const auto& p : places) {
      std::array<double, 16> m;
      std::ranges::copy(turn(p), m.begin());
      const double side = largest_side(m);
      least = std::min(least, side), most = std::max(most, side);
    }
    return most > 0 && least <= kNoSide * most;
  };
  return std::ranges::any_of(s.runs, [&](const Scene3::Placed& placed) {
           return placed.run->steps > 1 && std::ranges::any_of(placed.run->draws, [&](const Draw3& d) { return one(d.model, [](const Pose& p) -> const auto& { return p.turn; }); });
         }) || std::ranges::any_of(s.cards, [&](const Card& c) { return one(c.plane, [](const Mat4& m) -> const auto& { return m; }); }) ||
         std::ranges::any_of(s.lines, rows_come_or_go);
}

static Between::Place place_of(const Pose& p) {
  Between::Place out;
  std::ranges::copy(p.turn, out.begin());
  std::ranges::copy(p.at, out.begin() + 12);
  return out;
}
Between::Between(const Pose& a, const Pose& b) : Between(place_of(a), place_of(b)) {}
Pose Between::pose(double sixteenths) const {
  const Place p = at(sixteenths);
  Pose out;
  std::ranges::transform(p, out.turn.begin(), [](double x) { return float(x); });
  out.turn[12] = out.turn[13] = out.turn[14] = 0;
  std::copy_n(p.begin() + 12, 3, out.at.begin());
  return out;
}

/// The turn that takes one of two matrices to the other, whatever else lies between them. A flat thing's thickness may lie
/// on either side of it.
static std::optional<std::array<double, 9>> turn_between(const Between::Place& a, const Between::Place& b) {
  const Three from = about_origin(thickened(a)), to = about_origin(thickened(b));
  const double least = 1e-10;
  if (!(std::fabs(volume(from)) > least * std::pow(size(from), 3)) || !(std::fabs(volume(to)) > least * std::pow(size(to), 3))) return std::nullopt;
  const Three back = inverse(from);
  const Three all = mul(to, back);
  if (volume(all) > 0) return turn_of(all);
  const Three flat = about_origin(b);
  Three other;
  for (std::size_t k = 0; k < 9; ++k) other[k] = 2 * flat[k] - to[k];
  return turn_of(mul(other, back));
}

Between::Between(const Place& a, const Place& b) : a_(a), b_(b) {
  const Three from = about_origin(a), to = about_origin(b);
  if (from == to) return;
  Three without = to;  // `b` turned back
  if (const auto turn = turn_between(a, b)) {
    const Three& r = *turn;
    const std::array<double, 3> twice{r[7] - r[5], r[2] - r[6], r[3] - r[1]};  // the axis, times two sines
    const double sine = std::hypot(twice[0], twice[1], twice[2]) / 2, cosine = (r[0] + r[4] + r[8] - 1) / 2;
    angle_ = std::atan2(sine, cosine);
    if (cosine > -.9) {
      for (std::size_t k = 0; k < 3 && sine > 0; ++k) axis_[k] = twice[k] / (2 * sine);
    } else {  // near half a turn the sines say little: the longest column of what the turn keeps
      std::size_t best = 0;
      for (std::size_t k = 1; k < 3; ++k)
        if (r[4 * k] > r[4 * best]) best = k;
      for (std::size_t k = 0; k < 3; ++k) axis_[k] = (r[3 * k + best] + r[3 * best + k]) / 2 - (k == best ? cosine : 0);
      const double by = (axis_[0] * twice[0] + axis_[1] * twice[1] + axis_[2] * twice[2] < 0 ? -1 : 1) / std::hypot(axis_[0], axis_[1], axis_[2]);
      for (double& v : axis_) v *= by;
    }
    without = mul(turned(-8), to);
  }
  for (std::size_t k = 0; k < 9; ++k) grows_[k] = without[k] - from[k];
  grows_at_all_ = size(grows_) > 1e-6 * size(from);
}

Between::Three Between::turned(double sixteenths) const {
  const double angle = angle_ * sixteenths / 8, c = std::cos(angle), s = std::sin(angle);
  const auto& n = axis_;
  Three out;
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t k = 0; k < 3; ++k) out[3 * r + k] = (1 - c) * n[r] * n[k] + (r == k ? c : 0);
  out[1] -= s * n[2], out[2] += s * n[1], out[3] += s * n[2], out[5] -= s * n[0], out[6] -= s * n[1], out[7] += s * n[0];
  return out;
}

Between::Three Between::shape(double sixteenths) const {
  Three out = about_origin(a_);
  for (std::size_t k = 0; k < 9; ++k) out[k] += grows_[k] * (sixteenths - 4) / 8;
  return angle_ == 0 ? out : mul(turned(sixteenths - 4), out);
}

static Between::Place put(Between::Place place, const std::array<double, 9>& about) {
  for (std::size_t r = 0; r < 3; ++r)
    for (std::size_t c = 0; c < 3; ++c) place[4 * c + r] = about[3 * r + c];
  return place;
}

Between::Place Between::at(double sixteenths) const { return put(mix(a_, b_, (sixteenths - 4) / 8.), shape(sixteenths)); }

Between::Place Between::way(double from, double to) const {
  Three about{1, 0, 0, 0, 1, 0, 0, 0, 1};
  if (!grows_at_all_) {
    if (angle_ != 0) about = turned(to - from);
  } else if (const Three goes = mul(shape(to), inverse(about_origin(thickened(put({}, shape(from))))));
             std::ranges::all_of(goes, [](double v) { return std::isfinite(v); })) {  // else it is a line or a point there
    about = goes;
  }
  Place out = put({}, about);
  for (std::size_t r = 0; r < 3; ++r) {
    const auto origin = [&](std::size_t k, double at) { return mix(a_[12 + k], b_[12 + k], (at - 4) / 8.); };
    out[12 + r] = origin(r, to) - (about[3 * r] * origin(0, from) + about[3 * r + 1] * origin(1, from) + about[3 * r + 2] * origin(2, from));
  }
  out[15] = 1;
  return out;
}

/// A camera's matrix the other way round.
static Between::Place reversed(const Between::Place& m) {
  const Three back = inverse(about_origin(m));
  Between::Place out = put({}, back);
  for (std::size_t r = 0; r < 3; ++r) out[12 + r] = -(back[3 * r] * m[12] + back[3 * r + 1] * m[13] + back[3 * r + 2] * m[14]);
  out[15] = 1;
  return out;
}
template <class T>
static Between::Place wide(const T& m) {
  Between::Place out;
  std::ranges::copy(m, out.begin());
  return out;
}
static Mat4 narrow(const Between::Place& m) {
  Mat4 out;
  std::ranges::transform(m, out.begin(), [](double x) { return float(x); });
  return out;
}

EyeBetween::EyeBetween(const std::vector<CameraStep>& steps) : a_(steps.front()), b_(steps.back()), still_(reversed(wide(a_.view_from_world))) {
  zooms_ = a_.vertical_fov != b_.vertical_fov || a_.ortho_height != b_.ortho_height || a_.near != b_.near || a_.far != b_.far ||
           a_.shift != b_.shift || a_.aperture != b_.aperture || a_.focus != b_.focus;
  if (steps.size() < 2 || (!zooms_ && a_.view_from_world == b_.view_from_world)) return;
  way_.emplace(still_, reversed(wide(b_.view_from_world)));
}
CameraStep EyeBetween::lens(double sixteenths) const {
  CameraStep out = a_;
  if (!zooms_) return out;
  const double t = (sixteenths - 4) / 8;
  const auto between = [&](float a, float b) { return a == b ? a : float(shown<double>(a, b, t)); };
  out.vertical_fov = between(a_.vertical_fov, b_.vertical_fov), out.ortho_height = between(a_.ortho_height, b_.ortho_height);
  out.near = between(a_.near, b_.near), out.far = between(a_.far, b_.far);
  for (std::size_t k = 0; k < 2; ++k) out.shift[k] = mix(a_.shift[k], b_.shift[k], t);
  out.aperture = between(a_.aperture, b_.aperture);
  // A step without a lens has no focus: that of the other then.
  out.focus = out.aperture == 0 ? 0 : a_.aperture == 0 ? b_.focus : b_.aperture == 0 ? a_.focus : between(a_.focus, b_.focus);
  return out;
}
Between::Place EyeBetween::world_from_view(double sixteenths) const { return way_ ? way_->at(sixteenths) : still_; }
CameraStep EyeBetween::at(double sixteenths) const {
  CameraStep out = lens(sixteenths);
  if (way_) out.view_from_world = narrow(reversed(way_->at(sixteenths)));
  return out;
}

// What lies between two follows from them, and so does its name.
static Hash named(const Hash& of) { return list_root("palladion.scene.middle.v1", 1, {&of, 1}); }

// ---- light that changes while the shutter is open ----
namespace {
template <class A>
A mean_of(const A& a, const A& b, double of_a = .5) {
  A out = a;
  for (std::size_t k = 0; k < out.size(); ++k) out[k] = float(of_a * a[k] + (1 - of_a) * b[k]);
  return out;
}
// What is mirrored is what the matte part gets where it isn't stated apart.
SkyValue mean_of(const SkyValue& a, const SkyValue& b) {
  SkyValue out{mean_of(a.overhead, b.overhead), mean_of(a.horizon, b.horizon), mean_of(a.ground, b.ground)};
  if (a.apart == 0 && b.apart == 0) return out;
  const auto shown = [](const SkyValue& v) { return v.apart != 0 ? v.mirrored : std::array{v.overhead, v.horizon, v.ground}; };
  const auto x = shown(a), y = shown(b);
  for (std::size_t k = 0; k < x.size(); ++k) out.mirrored[k] = mean_of(x[k], y[k]);
  out.apart = 1;
  return out;
}
FillValue mean_of(const FillValue& a, const FillValue& b) {
  if (a.apart == 0 && b.apart == 0) return {mean_of(a.color, b.color)};
  return {mean_of(a.color, b.color), mean_of(a.apart != 0 ? a.mirrored : a.color, b.apart != 0 ? b.mirrored : b.color), 1};
}
ir::SentValue mean_of(const ir::SentValue& a, const ir::SentValue& b) {
  ir::SentValue out;
  for (std::size_t k = 0; k < out.at.size(); ++k)
    for (std::size_t c = 0; c < 3; ++c) out.at[k][c] = mean_of(a.at[k][c], b.at[k][c]);
  return out;
}
PictureValue mean_of(const PictureValue& a, const PictureValue& b) {
  const auto there = [](const PictureValue& v) { return std::ranges::any_of(v.turn, [](float x) { return x != 0; }); };
  PictureValue out{mean_of(a.color, b.color), there(a) ? a.turn : b.turn};
  if (!there(a) || !there(b) || a.turn == b.turn) return out;
  const auto whole = [](const PictureValue& v) {
    Between::Place m{};
    for (std::size_t k = 0; k < 9; ++k) m[k / 3 * 4 + k % 3] = v.turn[k];
    m[15] = 1;
    return m;
  };
  const Between::Place at = Between(whole(a), whole(b)).at(8);
  for (std::size_t k = 0; k < 9; ++k) out.turn[k] = float(at[k / 3 * 4 + k % 3]);
  return out;
}
template <class V>
void hold(Within<V>& of) {
  if (!of.steps.empty()) of = {{mean_of(of.at(0), of.at(1))}, {}};
}
// What a lamp gives is its mean at all three steps, and it stands where it does at each: for the rays that ask how much of it arrives. One
// that is out at one of the two is where it was, or will be.
void hold(Within<LampValue>& of) {
  if (of.steps.empty()) return;
  const LampValue &a = of.at(0), &b = of.at(1);
  const auto dark = [](const LampValue& v) { return ir::same_light(v, LampValue{}); };
  const double all = double(a.strength) + b.strength;
  const LampValue &first = dark(a) ? b : a, &last = dark(b) ? a : b;
  std::array<LampValue, 3> at{first, first, last};
  for (LampValue& v : at) v.color = all > 0 ? mean_of(a.color, b.color, a.strength / all) : a.color, v.strength = float(all / 2);
  at[1].at = mean_of(first.at, last.at);
  for (float LampValue::*size : {&LampValue::radius, &LampValue::angle, &LampValue::softness}) at[1].*size = (first.*size + last.*size) / 2;
  Vec3 way = mean_of(at[0].direction, at[2].direction);
  const double length = std::hypot(way[0], way[1], way[2]);
  for (float& x : way) x = length > 0 ? float(x / length) : 0.f;
  at[1].direction = at[0].direction == at[2].direction ? at[0].direction : way;
  at[1].place = at[0].place == at[2].place ? at[0].place : narrow(Between(wide(at[0].place), wide(at[2].place)).at(8));
  of = Within<LampValue>::of(at);
}
void hold_light(Scene3& s) {
  hold(s.sky), hold(s.fill), hold(s.sent.light);
  if (s.picture) hold(s.picture->value);
  for (Lamp& l : s.lamps) hold(l.value);
}
}  // namespace

std::shared_ptr<const FrameDescription> under_mean_light(const FrameDescription& two) {
  if (moving_steps(two) != 1 || !two.scene3 || light_steps(*two.scene3).value_or(0) != 2) throw std::invalid_argument("scene: a mean light is that of two moments, of what else holds still");
  auto out = std::make_shared<FrameDescription>(two);
  auto scene = std::make_shared<Scene3>(*two.scene3);
  hold_light(*scene);
  for (Lamp& l : scene->lamps) l.value = {{l.value.at(l.value.steps.empty() ? 0 : 1)}, {}};
  scene->hash = named(two.scene3->hash);
  out->scene3 = std::move(scene);
  seal(*out);
  return out;
}

std::shared_ptr<const FrameDescription> middle_of_still(const FrameDescription& one) {
  if (scene3_steps(one) != 1 || !one.view) throw std::invalid_argument("scene: a frame that moves has its middle between two steps");
  auto out = std::make_shared<FrameDescription>(one);
  auto view = std::make_shared<View>(*one.view);
  view->steps.resize(3, view->steps.front());
  view->hash = named(one.view->hash);
  out->view = std::move(view);
  if (one.scene3) {
    auto scene = std::make_shared<Scene3>(*one.scene3);
    scene->middle = true;
    scene->hash = named(one.scene3->hash);
    out->scene3 = std::move(scene);
  }
  seal(*out);
  return out;
}

std::shared_ptr<const FrameDescription> with_middle(const FrameDescription& two, const FrameDescription* three) {
  if (moving_steps(two) != 2) throw std::invalid_argument("scene: a middle lies between two steps");
  std::vector<const Draw3*> rows;  // what is copied, at all three
  if (three && three->scene3)
    for (const Scene3::Placed& placed : three->scene3->runs)
      for (const Draw3& d : placed.run->draws)
        if (placed.run->copied && d.copied) rows.push_back(&d);
  std::size_t copied = 0;
  auto out = std::make_shared<FrameDescription>(two);
  if (two.view->steps.size() == 2) {
    auto view = std::make_shared<View>(*two.view);
    const EyeBetween eye(view->steps);
    view->steps.insert(view->steps.begin() + 1, eye.at(8));
    view->hash = named(two.view->hash);
    out->view = std::move(view);
  }
  if (two.scene3) {
    auto scene = std::make_shared<Scene3>(*two.scene3);
    for (Scene3::Placed& placed : scene->runs) {
      const Run3& from = *placed.run;
      if (from.steps < 2) {
        if (from.copied) copied += std::size_t(std::ranges::count_if(from.draws, [](const Draw3& d) { return d.copied != nullptr; }));
        continue;
      }
      const std::size_t before = copied;
      Run3 run = from;
      run.draws = {};
      run.draws.reserve(from.draws.size());
      for (const Draw3& d : from.draws) {
        Draw3& to = run.draws.emplace_back(d);
        if (d.model.size() == 2) to.model.insert(to.model.begin() + 1, Between(d.model[0], d.model[1]).pose(8));
        if (d.copied) {
          if (copied >= rows.size() || rows[copied]->entity != d.entity || rows[copied]->copied->child != d.copied->child) return nullptr;
          to.copied = rows[copied++]->copied;
        }
        if (d.shape && d.shape->at.size() == 2) {
          auto shape = std::make_shared<Shape>(*d.shape);
          shape->at.insert(shape->at.begin() + 1, shape->middle);
          to.shape = std::move(shape);
        }
        const std::size_t n = d.kernel.leaf_count;
        if (d.kind == Draw3::Kind::Kernel && d.kernel.params.size() == 2 * n) {
          std::vector<float> mean(n);
          for (std::size_t k = 0; k < n; ++k) mean[k] = mix(d.kernel.params[k], d.kernel.params[n + k], .5);
          to.kernel.params.insert(to.kernel.params.begin() + std::ptrdiff_t(n), mean.begin(), mean.end());
        }
      }
      run.steps = 3, run.serial = 0;
      std::vector<Hash> of{from.hash};
      if (copied > before) of.push_back(three->scene3->hash);  // the copies' rows and what they stand in, at the middle too
      run.hash = list_root("palladion.scene.middle.v1", std::uint32_t(of.size()), of);
      placed.run = std::make_shared<const Run3>(std::move(run));
    }
    hold_light(*scene);
    for (Card& c : scene->cards) {
      if (c.plane.size() != 2) continue;
      Mat4 between;
      if (c.layer)  // which may be no body that moves: its numbers in their own scale
        for (std::size_t k = 0; k < between.size(); ++k) between[k] = float((double(c.plane[0][k]) + double(c.plane[1][k])) / 2);
      else
        between = narrow(Between(wide(c.plane[0]), wide(c.plane[1])).at(8));
      c.plane.insert(c.plane.begin() + 1, between), c.leaf = named(c.leaf);
    }
    for (Density& a : scene->densities)
      if (a.pose.size() == 2) a.pose.insert(a.pose.begin() + 1, Between(a.pose[0], a.pose[1]).pose(8));
    // Where a row of theirs is at the middle no one works out: who draws them takes the other two (view3d's lines.cpp), and goes on evenly. One whose rows alone
    // move is placed at three steps too, by which the frame is known to have so many.
    for (Lines& l : scene->lines) {
      const bool moves = l.pose.size() == 2 || l.part.size() == 2 || (l.places && l.places->steps == 2) || (l.copied && (l.copied->below.size() == 2 || (l.copied->places && l.copied->places->steps == 2)));
      if (l.pose.size() == 2) l.pose.insert(l.pose.begin() + 1, Between(l.pose[0], l.pose[1]).pose(8));
      else if (moves && l.pose.size() == 1) l.pose.resize(3, l.pose[0]);
      if (l.part.size() == 2) l.part.insert(l.part.begin() + 1, mix(l.part[0], l.part[1], .5));
    }
    for (Cutter& c : scene->cutters) {
      if (c.place.size() == 2) c.place.insert(c.place.begin() + 1, Between(c.place[0], c.place[1]).pose(8));
      c.exact.clear();  // so that a body's are not asked for either: they have no middle
    }
    scene->middle = true;
    const std::array<Hash, 2> of{two.scene3->hash, three && three->scene3 ? three->scene3->hash : Hash{}};
    scene->hash = three ? list_root("palladion.scene.middle.v1", 2, of) : named(of[0]);
    out->scene3 = std::move(scene);
  }
  seal(*out);
  return out;
}

/// The mean of a light's colour, each step's by how much light it is of.
struct Coloured {
  std::array<double, 3> sum{};
  double light = 0;
  void add(const Vec3& color, double of) {
    for (std::size_t k = 0; k < 3; ++k) sum[k] += color[k] * of;
    light += of;
  }
  Vec3 mean(const Vec3& otherwise) const {
    if (!(light > 0)) return otherwise;
    return {float(sum[0] / light), float(sum[1] / light), float(sum[2] / light)};
  }
};
template <class V, class F>
static void hold(Within<V>& light, std::size_t steps, const F& mean) {
  if (steps > 1) light.values = {mean()}, light.steps.clear();
}

bool same_lights(const FrameDescription& a, const FrameDescription& b) {
  if (!a.scene3 || !b.scene3) return !a.scene3 && !b.scene3;
  const auto same = [](const Lamp& x, const Lamp& y) {
    return x.kind == y.kind && x.angular_size == y.angular_size && x.width == y.width && x.height == y.height && x.two_sided == y.two_sided &&
           x.casts_shadows == y.casts_shadows && x.named == y.named;
  };
  return std::ranges::equal(a.scene3->lamps, b.scene3->lamps, same) && !a.around == !b.around && !a.scene3->picture == !b.scene3->picture;
}

std::shared_ptr<const FrameDescription> with_still_light(const FrameDescription& two, const FrameDescription& every) {
  const auto given = two.scene3 ? light_steps(*two.scene3) : std::nullopt, all = every.scene3 ? light_steps(*every.scene3) : std::nullopt;
  if (!given || *given > 2 || !all || !same_lights(two, every)) throw std::invalid_argument("scene: a light's mean is that of the same lights at a frame's two moments and at all its steps");
  auto out = std::make_shared<FrameDescription>(two);
  if (*given == 1 && *all == 1) return out;
  auto scene = std::make_shared<Scene3>(*two.scene3);
  const Scene3& from = *every.scene3;
  const auto dark = [](const LampValue& v) { return ir::same_light(v, LampValue{}); };
  for (std::size_t i = 0; i < scene->lamps.size(); ++i) {
    Lamp& lamp = scene->lamps[i];
    const Within<LampValue>& value = from.lamps[i].value;
    if (lamp.value.values.size() == 1 && value.values.size() == 1) continue;
    // Where it stands in the middle of the shutter, or at the one moment that it shines at.
    const LampValue a = lamp.value.at(0), b = lamp.value.at(*given - 1);
    LampValue is = dark(a) ? b : a;
    if (!dark(a) && !dark(b)) {
      if (a.place != b.place) is.place = narrow(Between(wide(a.place), wide(b.place)).at(8));
      if (a.direction != b.direction) {
        const Vec3 sum = mix(a.direction, b.direction, .5);
        if (const double length = std::hypot(sum[0], sum[1], sum[2]); length > 1e-3)
          for (std::size_t k = 0; k < 3; ++k) is.direction[k] = float(sum[k] / length);
      }
      is.at = mix(a.at, b.at, .5);
      is.radius = mix(a.radius, b.radius, .5), is.angle = mix(a.angle, b.angle, .5), is.softness = mix(a.softness, b.softness, .5);
    }
    Coloured light, parts;
    for (std::size_t k = 0; k < *all; ++k) light.add(value.at(k).color, value.at(k).strength), parts.add({value.at(k).specular, value.at(k).diffuse, 0}, value.at(k).strength);
    is.color = value.values.size() == 1 ? value.at(0).color : light.mean(is.color);
    if (value.values.size() > 1) {
      const Vec3 part = parts.mean({is.specular, is.diffuse, 0});
      is.specular = part[0], is.diffuse = part[1];
    }
    is.strength = float(light.light / double(*all));
    lamp.value = {{is}, {}};
  }
  // Of all the numbers at each step. What a surface mirrors is another than its matte part gets at every step, or at none.
  const auto mean = [&]<class V>(const Within<V>& of, const auto& apart) {
    static_assert(std::is_trivially_copyable_v<V> && sizeof(V) % sizeof(float) == 0);
    std::vector<double> sum(sizeof(V) / sizeof(float));
    std::vector<float> one(sum.size());
    for (std::size_t k = 0; k < *all; ++k) {
      const V v = apart(of.at(k));
      std::memcpy(one.data(), &v, sizeof v);
      for (std::size_t n = 0; n < sum.size(); ++n) sum[n] += one[n];
    }
    std::ranges::transform(sum, one.begin(), [&](double x) { return float(x / double(*all)); });
    V is;
    std::memcpy(&is, one.data(), sizeof is);
    return is;
  };
  const auto as_said = [](const auto& v) { return v; };
  const bool sky_apart = std::ranges::any_of(from.sky.values, [](const SkyValue& v) { return v.apart != 0; }), fill_apart = std::ranges::any_of(from.fill.values, [](const FillValue& v) { return v.apart != 0; });
  hold(scene->sky, std::max(from.sky.values.size(), scene->sky.values.size()), [&] {
    return mean(from.sky, [&](SkyValue v) {
      if (sky_apart && v.apart == 0) v.mirrored = {v.overhead, v.horizon, v.ground}, v.apart = 1;
      return v;
    });
  });
  hold(scene->fill, std::max(from.fill.values.size(), scene->fill.values.size()), [&] {
    return mean(from.fill, [&](FillValue v) {
      if (fill_apart && v.apart == 0) v.mirrored = v.color, v.apart = 1;
      return v;
    });
  });
  hold(scene->sent.light, std::max(from.sent.light.values.size(), scene->sent.light.values.size()), [&] { return mean(from.sent.light, as_said); });
  if (from.picture && (from.picture->value.values.size() > 1 || scene->picture->value.values.size() > 1)) {
    const auto there = [](const PictureValue& v) { return v.turn != std::array<float, 9>{}; };
    const Within<PictureValue>& value = from.picture->value;
    Within<PictureValue>& own = scene->picture->value;
    const PictureValue a = own.at(0), b = own.at(own.steps.empty() ? 0 : *given - 1);
    PictureValue is = there(a) ? a : b;
    if (there(a) && there(b) && a.turn != b.turn) {
      const auto in_space = [](const std::array<float, 9>& t) { return Mat4{t[0], t[1], t[2], 0, t[3], t[4], t[5], 0, t[6], t[7], t[8], 0, 0, 0, 0, 1}; };
      const Mat4 m = narrow(Between(wide(in_space(a.turn)), wide(in_space(b.turn))).at(8));
      is.turn = {m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]};
    }
    is.color = mean(value, as_said).color;
    own = {{is}, {}};
  }
  scene->hash = scene3_hash(*scene);
  out->scene3 = std::move(scene);
  seal(*out);
  return out;
}

namespace {
using Step = std::shared_ptr<const OverlayStep>;
// How far two moments of an overlay are apart, in px and in what fades, over the whole shutter; nothing where they do not
// show the same things.
struct Apart { double most = 0, fade = 0; };
std::optional<Apart> apart(const Step& a, const Step& b, double pixels_per_unit, const PathExtent& extent) {
  if (a->draws.size() != b->draws.size() || !a->header != !b->header || a->base != b->base || a->over_scene != b->over_scene ||
      !std::ranges::equal(a->groups, b->groups, [](const DrawGroup& x, const DrawGroup& y) { return alike(x, y); }))
    return std::nullopt;
  // From one of the two moments to the other is half the shutter.
  const Reach reach{2 * pixels_per_unit, extent};
  Apart out;
  const bool camera = a->header != b->header;
  for (std::size_t k = 0; k < a->draws.size(); ++k) {
    const Draw2 &x = *a->draws[k], &y = *b->draws[k];
    if (&x == &y && !(camera && x.place == Place::InView)) continue;
    if (&x != &y && !alike(x, y)) return std::nullopt;
    const auto far = reach(x, a->header, y, b->header);
    if (!far) return std::nullopt;
    out.most = std::max(out.most, *far);
    out.fade = std::max(out.fade, 2 * fades(x, y));
  }
  for (std::size_t k = 0; k < a->groups.size(); ++k) out.fade = std::max(out.fade, 2. * std::fabs(a->groups[k].opacity - b->groups[k].opacity));
  return out;
}
// Two such at any other moment.
class Steps {
 public:
  Steps(Step a, Step b) : a_(std::move(a)), b_(std::move(b)) {
    if (a_->list != b_->list)
      for (std::size_t k = 0; k < a_->draws.size(); ++k)
        if (a_->draws[k] != b_->draws[k]) moving_.emplace_back(k, Pair(*a_->draws[k], *b_->draws[k]));
    if (a_->header) view_.emplace(a_->header->transform, b_->header->transform);
  }
  Step at(int sixteenths) const {
    const double t = (sixteenths - 4) / 8.;
    std::optional<OverlayHeader> header = a_->header;
    if (header) *header = {view_->at(sixteenths), shown(a_->header->stroke_scale, b_->header->stroke_scale, t)};
    Step step;
    if (a_->list == b_->list) {
      step = with_header(a_, header);
    } else {
      auto made = std::make_shared<std::vector<Draw2>>();
      made->reserve(moving_.size());  // `order` points into it
      std::vector<const Draw2*> order(a_->draws.begin(), a_->draws.end());
      for (const auto& [k, pair] : moving_) order[k] = &made->emplace_back(between(pair, sixteenths));
      step = make_overlay_step(std::move(order), {std::shared_ptr<const void>(std::move(made)), a_}, header);
      if (a_->base) step = with_base(std::move(step), *a_->base);
      if (a_->over_scene) step = with_over_scene(std::move(step));
      if (a_->above) step = with_above(std::move(step));
    }
    if (!a_->groups.empty()) {
      std::vector<DrawGroup> groups = a_->groups;
      for (std::size_t k = 0; k < groups.size(); ++k) groups[k].opacity = std::clamp(shown(groups[k].opacity, b_->groups[k].opacity, t), 0.f, 1.f);
      if (groups != a_->groups || step->groups.empty()) step = with_groups(std::move(step), std::move(groups));
    }
    return step;
  }

 private:
  Step a_, b_;
  std::vector<std::pair<std::size_t, Pair>> moving_;
  std::optional<Way> view_;
};
}  // namespace

std::vector<std::shared_ptr<const OverlayStep>> overlay_moments(const FrameDescription& two, double pixels_per_unit, const PathExtent& extent) {
  if (two.overlay.size() < 2) return two.overlay;
  if (two.overlay.size() != 2) return {};
  const auto far = apart(two.overlay[0], two.overlay[1], pixels_per_unit, extent);
  if (!far) return {};
  // Light is averaged after it is decoded, so a fade is not its middle; at an eighth of the whole range it is by under a code.
  std::size_t n = 1;
  while (n < kMostMoments && (far->most > kMomentReach * double(n) || far->fade > 0.125 * double(n))) n *= 2;
  if (n == 2) return two.overlay;
  const Steps steps(two.overlay[0], two.overlay[1]);
  std::vector<std::shared_ptr<const OverlayStep>> out;
  for (std::size_t m = 0; m < n; ++m) out.push_back(steps.at(int((2 * m + 1) * kMostMoments / n)));
  return out;
}

std::shared_ptr<const OverlayStep> overlay_middle(const std::shared_ptr<const OverlayStep>& first, const std::shared_ptr<const OverlayStep>& second,
                                                  const PathExtent& extent) {
  return apart(first, second, 1, extent) ? Steps(first, second).at(kMostMoments + 1) : nullptr;
}

}  // namespace palladion::scene
