// The paint that a form gives under its lights (scene/description.h FormUse), placed.
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <tuple>

#include "form.h"
#include "reach.h"
#include "wide.h"
#include "reads.h"
#include "palladion/eval/scene.h"
#include "palladion/render/coverage2d/maps.h"
#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/rest.h"

namespace palladion::render::coverage2d {
namespace {
using namespace maps;
using Shape = scene::FormPiece::Shape;
constexpr double kWholeCell = 65536. / 65535;

struct Span {
  double lo, hi;
};

// ------------------------------------------------------------------ which pieces count in a cell
struct Bounds {
  const scene::FormPiece& p;
  std::array<double, 4> from, to;
  double ex, ey, l, round;  // the way from mark to mark, over its length squared; PIECE_ROUND
  explicit Bounds(const scene::FormPiece& of) : p(of), from(of.from), to(of.to), ex(0), ey(0), l(0), round(.5) {
    if (p.shape != Shape::Capsule) return;
    ex = to[0] - from[0], ey = to[1] - from[1];
    const double square = ex * ex + ey * ey;
    if (!(square > 1e-12 * std::max({1e-12, from[3] * from[3], to[3] * to[3]}))) {
      ex = ey = 0;  // seen from its end, where the nearer mark hides the other
      if (to[2] + p.flat * to[3] > from[2] + p.flat * from[3]) from = to;
      to = from;
      return;
    }
    l = 1 / square, round = std::clamp(std::max(from[3], to[3]) * std::sqrt(l), 1e-3, .5);
  }
  double rounded(double t) const {
    const auto up = [&](double x) {
      const double y = std::clamp((x + round) / (2 * round), 0., 1.);
      return round * y * y + std::max(x - round, 0.);
    };
    return up(t) - up(t - 1);
  }
  // What it is within `by` of (x, y): its height, or a swell's part of the height.
  Span within(double x, double y, double by) const {
    if (p.shape == Shape::Plane) return {0, 0};
    if (p.shape == Shape::Picture) return {p.from[2] + std::min(p.low, p.high), p.from[2] + std::max(p.low, p.high)};
    const double dx = x - from[0], dy = y - from[1], raw = (dx * ex + dy * ey) * l, t = std::clamp(raw, 0., 1.);
    const double d = std::hypot(dx - t * ex, dy - t * ey), near = std::max(d - by, 0.), far = d + by;
    if (p.shape == Shape::Swell) {
      if (near >= from[3]) return {0, 0};
      const double left = 1 - near * near / (from[3] * from[3]), most = from[2] * left * left * left;
      return {std::min(most, 0.), std::max(most, 0.)};
    }
    const double some = by * std::sqrt(l), s0 = rounded(raw - some), s1 = rounded(raw + some);
    const auto along = [&](size_t k) {
      const double a = from[k] + s0 * (to[k] - from[k]), b = from[k] + s1 * (to[k] - from[k]);
      return Span{std::min(a, b), std::max(a, b)};
    };
    const auto over = [&](double r, double at) {
      constexpr double k = FORM_STEEP;
      return (1 + k * k) * at * at <= k * k * r * r ? std::sqrt(r * r - at * at) : std::sqrt(1 + k * k) * r - k * at;
    };
    const Span z = along(2), r = along(3);
    return {z.lo + p.flat * over(r.lo, far), z.hi + p.flat * over(r.hi, near)};
  }
};

// How far apart two ways in the plane are.
double between(const std::array<double, 2>& a, const std::array<double, 2>& b, const std::array<double, 2>& c, const std::array<double, 2>& d) {
  const auto off = [](const auto& p, const auto& from, const auto& to) {
    const double x = to[0] - from[0], y = to[1] - from[1], l = x * x + y * y;
    const double t = l > 0 ? std::clamp(((p[0] - from[0]) * x + (p[1] - from[1]) * y) / l, 0., 1.) : 0;
    return std::hypot(p[0] - from[0] - t * x, p[1] - from[1] - t * y);
  };
  const auto side = [](const auto& p, const auto& from, const auto& to) { return (to[0] - from[0]) * (p[1] - from[1]) - (to[1] - from[1]) * (p[0] - from[0]); };
  if (side(a, c, d) * side(b, c, d) < 0 && side(c, a, b) * side(d, a, b) < 0) return 0;
  return std::min({off(a, c, d), off(b, c, d), off(c, a, b), off(d, a, b)});
}

// A cell seen on a plane: its corners suffice, since central projection maps segments to segments.
// A cell crossing the horizon keeps all its candidates. A stroke may lead anywhere in the enlarged cell.
struct OnPlane {
  std::array<double, 3> middle{};
  double radius = INFINITY;
  OnPlane(const scene::FormPiece& plane, const Affine2d& t, double x, double y, double by) {
    const auto& n = plane.from;
    const auto& e = plane.to;
    double r = 0;
    for (int j = -1; j < 4; ++j) {
      const double u = x + (j < 0 ? 0 : j & 1 ? by : -by), v = y + (j < 0 ? 0 : j & 2 ? by : -by);
      const double a = t[0] * u + t[2] * v + t[4], b = t[1] * u + t[3] * v + t[5];
      const double d = n[2] - e[2] * (n[0] * (a - e[0]) + n[1] * (b - e[1]));
      if (!(d > PLANE_HORIZON)) return;
      const double z = -(n[0] * a + n[1] * b + n[3]) / d;
      const std::array p{a - z * e[2] * (a - e[0]), b - z * e[2] * (b - e[1]), z};
      if (j < 0) middle = p;
      else r = std::max(r, std::hypot(p[0] - middle[0], p[1] - middle[1], p[2] - middle[2]));
    }
    radius = r * 1.001 + .0001 * (1 + std::hypot(middle[0], middle[1], middle[2]));
  }

  // In the caster's round coordinates the capsule lies in a ball about its middle. Rays to a point
  // lamp converge, and parallel ones keep their distance: testing the middle ray enlarged by the
  // cell's radius retains every hit. The nearest point along any ray is no farther along it than
  // the distance to the ball centre, which bounds the spread too, even for an unlimited reach.
  bool may_meet(const auto& cast, const scene::FormLight& lamp, double lift, double soft, double spread) const {
    if (!std::isfinite(radius)) return true;
    const auto& c = cast.w;
    const auto turn = [&](double x, double y, double z) {
      return std::array{c[0] * x + c[2] * y, c[1] * x + c[3] * y, z * c[CAST_HIGH]};
    };
    const auto p = turn(middle[0], middle[1], middle[2] + lift);
    auto v = turn(lamp.lamp[0], lamp.lamp[1], lamp.lamp[2]);
    double vv = 0, dv = 0, dd = 0, axis = 0;
    for (size_t i = 0; i < 3; ++i) {
      if (!lamp.far) v[i] -= p[i];
      const double b = c[CAST_BY + i], d = c[CAST_FROM + i] + .5 * b - p[i];
      vv += v[i] * v[i], dv += d * v[i], dd += d * d, axis += b * b;
    }
    const double t = vv > 0 ? std::clamp(dv / vv, 0., lamp.far ? INFINITY : 1.) : 0;
    const double more = .5 * std::sqrt(axis) + radius * std::max(cast.stretch, c[CAST_HIGH]);
    const double far = std::sqrt(dd) + more;
    const double r = more + c[CAST_FROM + 3] + std::max(0., c[CAST_BY + 3]) + .5 * (soft + spread * far * cast.stretch) + .0001 * far;
    return !(dd - t * (2 * dv - t * vv) > r * r);
  }
};

// How low and how high a form lies in a box of pixels, that `t` takes to its places, in the order that form_read.cpp lays one piece on another.
Span heights_of(const scene::Form& form, const Affine2d& t, const Box& box, double lift) {
  if (form.pieces.empty() || form.pieces.front().shape == Shape::Plane) return {0, 0};
  const Box at = mapped(t, box);
  Span z{-INFINITY, -INFINITY};
  for (const auto& p : form.pieces) {
    const Span one = Bounds(p).within(.5 * (at[0] + at[2]), .5 * (at[1] + at[3]), .5 * std::hypot(at[2] - at[0], at[3] - at[1]));
    if (p.shape == Shape::Swell) z = {z.lo + one.lo, z.hi + one.hi};
    else z = {std::max(z.lo, one.lo), std::max(z.hi, one.hi) + .25 * form.melt};
  }
  return std::isfinite(z.lo) && std::isfinite(z.hi) ? Span{z.lo + lift, z.hi + lift} : Span{lift, lift};
}

// What a form's pixels in `box` read of the picture `c` in the way of its lamps, as form_read.cpp goes there: by some of them. `t`: a pixel's
// place to the form's. On a plane, and where the drawing `leans`, a pixel reads as much of it as it spans, so there its shorter side counts.
std::optional<Seen> seen_by(const scene::FormUse& f, const scene::FormCaster& c, const Span& heights, const Affine2d& t, const Box& box, bool leans,
                            const Affine2d& map, const Box& shows) {
  using P3 = std::array<double, 3>;
  const auto row = [](const double* r, const P3& p) { return r[0] * p[0] + r[1] * p[1] + r[2] * p[2]; };
  const scene::FormPiece* plane = !f.form->pieces.empty() && f.form->pieces.front().shape == Shape::Plane ? &f.form->pieces.front() : nullptr;
  struct Met {
    std::array<double, 2> at;
    bool light = true;  // else it only bounds where others read
  };
  using P = std::array<double, 3>;  // a pixel, and a height there
  const auto meets = [&](const P& of, const scene::FormLight& l) -> std::optional<Met> {
    P3 p{t[0] * of[0] + t[2] * of[1] + t[4], t[1] * of[0] + t[3] * of[1] + t[5], of[2]};
    if (plane) {
      const auto &n = plane->from, &e = plane->to;
      const double d = n[2] - e[2] * (n[0] * (p[0] - e[0]) + n[1] * (p[1] - e[1]));
      if (!(d > PLANE_HORIZON)) return std::nullopt;
      p[2] = -(n[0] * p[0] + n[1] * p[1] + n[3]) / d;
      p = {p[0] - p[2] * e[2] * (p[0] - e[0]), p[1] - p[2] * e[2] * (p[1] - e[1]), p[2]};
    }
    P3 v = l.lamp;
    if (!l.far) for (size_t k = 0; k < 3; ++k) v[k] -= p[k];
    Met out;
    if (c.stands) {
      const double* s = c.stands->data();
      const double off = -(row(s, p) + s[3]), along = row(s, v);
      const bool here = c.over_all && off * along <= 0;
      if (!here && !(off * along > 0 && (l.far || std::fabs(off) < std::fabs(along)))) return std::nullopt;
      const double by = here ? 0 : off / along;
      const P3 h{p[0] + by * v[0], p[1] + by * v[1], p[2] + by * v[2]};
      const double den = row(s + 12, h) + s[15];
      if (!(den > 1e-9)) return std::nullopt;
      out.at = {(row(s + 4, h) + s[7]) / den, (row(s + 8, h) + s[11]) / den};
    } else {
      // Higher than what stands there it is read nowhere, and lower ones between the place itself and the lamp.
      const double high = std::max(c.rise - (c.lies ? 0 : p[2]), c.over_all ? 0x1p-20 : 0.);
      const double way = std::hypot(std::max(v[2], 0.), high * (c.far > 0 ? std::hypot(v[0], v[1]) / c.far : 0));
      double by = high / way;
      if (!(high > 0)) by = 0, out.light = false;
      else if (!l.far && !(high <= way)) by = 1, out.light = false;
      else if (!(way > high * 0x1p-12)) return std::nullopt;
      out.at = {p[0] + by * v[0], p[1] + by * v[1]};
    }
    out.at = {map[0] * out.at[0] + map[2] * out.at[1] + map[4], map[1] * out.at[0] + map[3] * out.at[1] + map[5]};
    return out;
  };
  const int each = plane ? 8 : c.stands ? 4 : 1, side = each + 1;  // where nothing curves the corners tell all
  const bool spans = leans || c.stands;
  Box all{INFINITY, INFINITY, -INFINITY, -INFINITY};
  const auto take = [&](const std::array<double, 2>& at) { all = {std::min(all[0], at[0]), std::min(all[1], at[1]), std::max(all[2], at[0]), std::max(all[3], at[1])}; };
  std::array<std::array<double, 2>, 2> pixel{{{INFINITY, INFINITY}, {INFINITY, INFINITY}}};  // of those that read where it shows something, and of all
  const std::array<double, 4> near{shows[0] - .25 * (shows[2] - shows[0]), shows[1] - .25 * (shows[3] - shows[1]), shows[2] + .25 * (shows[2] - shows[0]), shows[3] + .25 * (shows[3] - shows[1])};
  const std::array<double, 3> levels{std::min(heights.lo, 0.), 0, std::max(heights.hi, 0.)};
  for (const scene::FormLight& l : f.lights) {
    if (c.lamp >= 0 ? int32_t(l.which) != c.lamp : !(l.shadowed > 0)) continue;
    std::array<std::optional<Met>, 3 * 81> met;
    const auto place = [&](int i, int j, int k) { return P{box[0] + (box[2] - box[0]) * i / each + .5, box[1] + (box[3] - box[1]) * j / each + .5, levels[size_t(k)]}; };
    // The farthest that is read between a place that reads it and one that doesn't: towards a horizon that is any way off.
    const auto between = [&](P reads, P none) {
      for (int n = 0; n < 12; ++n) {
        const P half{.5 * (reads[0] + none[0]), .5 * (reads[1] + none[1]), .5 * (reads[2] + none[2])};
        if (const auto at = meets(half, l)) take(at->at), reads = half;
        else none = half;
      }
    };
    for (int k = 0; k < 3; ++k) {
      if (k != 1 && (plane || levels[size_t(k)] == 0)) continue;
      for (int j = 0; j < side; ++j)
        for (int i = 0; i < side; ++i) {
          const P of = place(i, j, k);
          auto& at = met[size_t((k * side + j) * side + i)] = meets(of, l);
          const auto beside = [&](int x, int y, int z) {  // one that was asked before
            const auto& other = met[size_t((z * side + y) * side + x)];
            if (at && !other) between(of, place(x, y, z));
            if (!at && other) between(place(x, y, z), of);
          };
          if (i > 0) beside(i - 1, j, k);
          if (j > 0) beside(i, j - 1, k);
          if (k == 2) beside(i, j, 1);
          if (k == 1 && !plane && levels[0] != 0) beside(i, j, 0);
          if (!at) continue;
          take(at->at);
          const auto x = meets({of[0] + 1, of[1], of[2]}, l), y = meets({of[0], of[1] + 1, of[2]}, l);
          if (k == 0 || !at->light || !x || !y) continue;
          const double a = x->at[0] - at->at[0], b = x->at[1] - at->at[1], g = y->at[0] - at->at[0], h = y->at[1] - at->at[1];
          std::array<double, 2> one{std::hypot(a, g), std::hypot(b, h)};
          if (spans) {
            const auto [most, least] = widths(a, b, g, h);
            one[0] = one[1] = std::max(least, most / 8);  // as overPixel
          }
          const bool in = at->at[0] >= near[0] && at->at[1] >= near[1] && at->at[0] <= near[2] && at->at[1] <= near[3];
          for (size_t to = in ? 0 : 1; to < 2; ++to)
            for (size_t n = 0; n < 2; ++n) pixel[to][n] = std::min(pixel[to][n], one[n]);
        }
    }
  }
  const auto& one = pixel[std::isfinite(pixel[0][0]) ? 0 : 1];
  for (const double v : {one[0], one[1]})
    if (!(v > 0x1p-40 && v < 0x1p40)) return std::nullopt;
  if (!std::ranges::all_of(all, [](double v) { return std::isfinite(v); })) return std::nullopt;
  return Seen{all, one};
}

uint32_t word(double v) { return std::bit_cast<uint32_t>(float(v)); }
bool fits(uint32_t w) { return std::fabs(std::bit_cast<float>(w)) < 0x1p30f; }
// A far lamp on a plane has one normal and no change of direction over the whole drawing. Without strokes
// or a base paint the list gives it the same colour everywhere. Only its transmission varies (shadow, glass).
// Use the packed floats, including the small non-zero width that length(0,0) gives form_at.
bool daylight(PlacedForm& f) {
  auto& w = f.words;
  const auto at = [&](size_t i) { return std::bit_cast<float>(w[i]); };
  const auto plane = w[FORM_PLANE];
  if (!plane) return false;
  // Keep the general path for extreme projections: the dot products of the projected derivatives must be
  // finite before multiplication by zero. Even at the horizon (1/d < 2^20), these bounds keep them below 2^125.
  for (size_t k = 0; k < 4; ++k) if (std::abs(at(FORM_TURN + k)) > 256.f) return false;
  for (size_t k = 0; k < 3; ++k) if (std::abs(at(plane + k)) > 2.f) return false;
  if (std::abs(at(plane + PIECE_BY + 2)) > 2.f) return false;
  // The direction of a far lamp is still constant under wide light. Its
  // colour can be prepared, but the light under it varies across the plane.
  bool even = !f.wide;
  for (size_t i = 0; i < f.lists.size(); ++i) {
    const size_t l = w[FORM_LIGHTS] + i * LIGHT_WORDS;
    const auto v = [&](size_t k) { return at(l + k); };
    if (!(w[l + LIGHT_WHAT] & LIGHT_FAR) || std::max({std::abs(v(0)), std::abs(v(1)), std::abs(v(2))}) > 2.f) {
      even = false;
      continue;
    }
    if (w[l + LIGHT_WHAT] & LIGHT_SHADED) even = false;
    if (w[l + LIGHT_WHAT] & LIGHT_ON_BASE) continue;  // needs its original LIGHT_FACTOR
    const float q = (at(plane) * v(0) + at(plane + 1) * v(1)) + at(plane + 2) * v(2);
    const float slope = reads::length(0, 0), by = reads::inverse(std::max(v(LIGHT_SOFTNESS), 0x1p-20f));
    const float t = std::clamp((v(LIGHT_AT) - q) * by, -0x1p20f, 0x1p20f);
    const auto& colours = *f.lists[i];
    const reads::List list{colours.words.data(), colours.entries(), colours.bits};
    const auto one = reads::edge_colour(list, {v(LIGHT_PER), v(LIGHT_START), v(LIGHT_PLAIN)}, t, slope * by, 0.f);
    for (size_t k = 0; k < 4; ++k) w[l + LIGHT_FACTOR + k] = std::bit_cast<uint32_t>(one[k]);
    w[l + LIGHT_WHAT] |= LIGHT_PREPARED;
  }
  return even;
}
}  // namespace

Paint paint_form(const scene::Draw2& d, const Affine2d& px, int width, int height, const CpuResources& resources, SoftStore& store,
                 Placed& to, const PlacedNet* net, const std::function<Paint(scene::Draw2)>& lay) {
  if (!d.form || d.paint != scene::PaintKind::Form || !d.form->form) throw std::invalid_argument("coverage2d: a form's draw without one");
  if (!(d.color[3] >= 0 && d.color[3] <= 1 && d.opacity >= 0 && d.opacity <= 1)) throw std::invalid_argument("coverage2d: color or opacity outside [0, 1]");
  if (d.blend > schema::BlendMode::MAX) throw std::invalid_argument("coverage2d: an unknown blend mode");
  const scene::FormUse& f = *d.form;
  const float a = d.color[3] * d.opacity;
  Paint p{{a, a, a, a}, d.entity, PAINT_BLENDS(uint32_t(d.blend))};
  const auto nothing = [&] {  // it stays in the records, and paints nothing
    p.color = {}, p.what = BLEND_PLUS << 4;
    return p;
  };
  if (!(f.base[3] >= 0 && f.base[3] <= 1)) throw std::invalid_argument("coverage2d: a form's base with an alpha outside [0, 1]");
  if (a == 0 || (!f.surface && f.base[3] == 0 && f.lights.empty())) return nothing();
  const auto box = shown_box(d, px, width, height, resources);
  if (!box) return nothing();
  const Affine2d placed = after(px, f.place);
  const auto back = inverse(placed);
  if (!back) return nothing();
  if (f.lights.empty() && !f.surface) {
    for (size_t k = 0; k < 4; ++k) p.color[k] = (k < 3 ? f.base[k] * f.base[3] : f.base[3]) * a;
    return p;
  }

  PlacedForm out;
  auto& w = out.words;
  w.assign(FORM_HEADER, 0);
  bool fine = true;  // else its numbers are too large to be read with, as where it is almost edge-on
  const auto real = [&](size_t at, double v) { w[at] = word(v), fine = fine && fits(w[at]); };
  const Affine2d& t = *back;
  for (size_t k = 0; k < 4; ++k) real(FORM_TURN + k, t[k]), real(FORM_BACK + k, placed[k]);
  for (size_t k = 0; k < 2; ++k) real(FORM_FROM + k, .5 * (t[k] + t[k + 2]) + t[k + 4]);
  const double melt = f.form->melt;
  if (melt > 0 && fits(word(.5 / melt))) real(FORM_MELT, melt), real(FORM_MELT_PER, .5 / melt);  // else too narrow to see
  for (size_t k = 0; k < 4; ++k) real(FORM_BASE + k, k < 3 ? double(f.base[k]) * f.base[3] : f.base[3]);

  if (f.surface) {
    if (f.surface->at_rest && !(net && (!net->leans || net->within))) throw std::invalid_argument("coverage2d: a form's surface at rest without a net");
    const scene::Draw2 under = scene::surface_draw(*f.surface, d);
    if (under.shader) {  // it makes all that the draw shows, its soft edge too
      out.under = paint_shader(d, *under.shader, px, width, height, resources, to.pictures);
      for (float& c : out.under->color) c = under.color[3];
    } else {
      out.under = lay(under);
    }
    out.under->what &= ~PAINT_BLEND_BITS;
    w[FORM_UNDER] = 1;
    for (size_t k = 0; k < 3; ++k) real(FORM_SHADE + k, f.shade[k]);
    real(FORM_SHADE + 3, f.shade_sheen);
  }
  const size_t first = to.pictures.size();
  const auto fail = [&] {
    to.pictures.resize(first);
    return nothing();
  };
  double far = 0;  // the longest way to a stroke's middle, in pixels
  const double stroke_share = eval::EvaluatedPaint::share_of_way(f.stroke_share, f.torn);
  if (!f.strokes.is_zero() && f.stroke_reach > 0) {
    if (!store.images().extent({f.strokes, f.strokes_u, f.strokes_v}, resources).opaque) throw std::invalid_argument("coverage2d: strokes' numbers in an image with alpha");
    if (auto of = place_image({f.strokes, f.strokes_u, f.strokes_v, true}, false, after(net ? net->frame : px, f.strokes_place), resources, store.images(), net && net->leans, net && net->within)) {
      w[FORM_STROKES] = 1 + uint32_t(to.pictures.size() * (PICTURE_WORDS / 4));
      to.pictures.push_back(std::move(*of));
      const Affine2d& m = net ? net->frame : px;
      for (size_t k = 0; k < 4; ++k) real(FORM_WAY + k, m[k] * f.stroke_reach * 255 / 127);
      far = widths(m[0], m[1], m[2], m[3])[0] * f.stroke_reach * (net ? 1.5 : 1.01);
      real(FORM_SHARE, stroke_share);
      if (f.torn > 0) real(FORM_TORN, f.torn), real(FORM_TORN_PER, 1 / (1 - .9 * f.torn));
      real(FORM_WAY_WIDE, std::sqrt(std::fabs(m[0] * m[3] - m[1] * m[2])) * f.stroke_reach * 255 / 127);
    }
  }
  far = std::min(far, 4096.);
  real(FORM_FAR, far);

  // What shades it: each capsule where it is round, and in the form's plane its marks and how far its shadow's edge lies from them.
  struct Cast {
    std::array<double, 2> from, to;
    double wide;
    std::array<double, CAST_WORDS> w{};
    double stretch = 1;
  };
  std::vector<Cast> casts;
  struct Flat {
    std::array<double, FLAT_WORDS> w{};
    uint32_t picture = 0;  // FLAT_PICTURE
    int32_t lamp = -1;
    const scene::FormCaster* sheet = nullptr;
    Affine2d read{};                    // the form's coordinates to the caster's own space,
    std::vector<PictureShows> shows{};  // and where each of its pictures there has something
    std::vector<std::array<double, LEVEL_WORDS>> levels{};
  };
  std::vector<Flat> flats;  // and what is flat, in the order of the lamps that they take alone, those that take all of them first
  const bool shaded = (std::ranges::any_of(f.lights, [](const auto& l) { return l.shadowed > 0; }) || std::ranges::any_of(f.casters, [](const auto& c) { return c.lamp >= 0; })) && fits(word(f.shadow_lift)) && !(f.shadow_reach > 0 && !fits(word(1 / (.6 * f.shadow_reach))));
  const double unit = widths(t[0], t[1], t[2], t[3])[0], soft = std::max(f.shadow_softness, unit);
  const double softest = net && net->leans ? std::max(soft, std::sqrt(net->covers) * unit) : soft;  // of any pixel, as form_at has it
  real(FORM_CAST_PIXEL, std::sqrt(std::fabs(t[0] * t[3] - t[1] * t[2])) / soft);
  const Box reads = widened(*box, far, far);  // the pixels, and as far as a stroke leads
  const Span heights = shaded ? heights_of(*f.form, t, reads, f.shadow_lift) : Span{0, 0};
  const auto& pieces = f.form->pieces;
  const bool plane = !pieces.empty() && pieces.front().shape == Shape::Plane;
  // What stands in the light of a plane is read in the cells that its shadow can fall on, as blurred as it is there.
  std::optional<CastReach> reaching;
  if (shaded && !plain_shadows.everywhere && !(net && net->leans && !net->words.size()) && (plane || pieces.empty()) && std::ranges::any_of(f.casters, [](const auto& c) { return c.picture && c.stands; }))
    reaching.emplace(plane ? &pieces.front() : nullptr, t, f.shadow_lift, far * std::clamp(stroke_share, 0., 1.), net);
  // Of a sheet the pictures from the first on to before the second.
  const auto levels_read = [&](const scene::FormCaster& c, const Affine2d& read, const std::vector<PictureShows>& levels) -> std::array<size_t, 2> {
    const std::array<size_t, 2> all{0, levels.size()};
    const double side = std::max({(*box)[2] - (*box)[0], (*box)[3] - (*box)[1], 1.}) / 32;
    const ReachCells cells{(*box)[0], (*box)[1], side, int(std::ceil(((*box)[2] - (*box)[0]) / side)), int(std::ceil(((*box)[3] - (*box)[1]) / side))};
    CastReach::Blurs any{INFINITY, 0};
    for (const scene::FormLight& l : f.lights) {
      const auto takes = [&](const scene::FormCaster& o) { return o.lamp == int32_t(l.which); };
      if (c.lamp >= 0 ? !takes(c) : !(l.shadowed > 0) && std::ranges::none_of(f.casters, takes)) continue;
      const auto b = reaching ? reaching->blurs(c, l, read, levels, cells) : std::nullopt;
      if (!b) return all;
      any = {std::min(any.lo, b->lo), std::max(any.hi, b->hi)};
    }
    if (any.lo > any.hi) return {0, 0};
    std::array<size_t, 2> out = all;
    while (out[0] + 1 < all[1] && levels[out[0] + 1].width <= any.lo) ++out[0];
    while (out[1] - 1 > out[0] && levels[out[1] - 2].width > any.hi) --out[1];
    return out;
  };
  if (shaded)
    for (const scene::FormCaster& c : f.casters) {
      const auto q = inverse(c.place);
      if (q && c.picture) {
        std::optional<std::tuple<Affine2d, Box, std::optional<Seen>>> known;  // the same for all its blurs
        const SeenBy seen = [&](const Affine2d& map, const Box& shows) {
          if (!known || std::get<0>(*known) != map || std::get<1>(*known) != shows) known = {map, shows, seen_by(f, c, heights, t, reads, net && net->leans, map, shows)};
          return std::get<2>(*known);
        };
        auto of = place_coverage(*c.picture, *q, c.inverse, resources, store, seen);
        if (!of) continue;
        const double wide = 1 / std::sqrt(std::fabs((*q)[0] * (*q)[3] - (*q)[1] * (*q)[2]));
        Flat one{.picture = uint32_t(to.pictures.size() * (PICTURE_WORDS / 4)) | (c.picture->tinted ? 0 : FLAT_COLOUR) | (c.over_all ? FLAT_OVER_ALL : 0), .lamp = c.lamp};
        for (size_t k = 0; k < 6; ++k) one.w[FLAT_TURN + k] = of->to[k];
        one.w[FLAT_HIGH] = c.rise, one.w[FLAT_STANDS] = !c.lies, one.w[FLAT_ALPHA] = c.alpha, one.w[FLAT_FAR] = c.far > 0 ? 1 / c.far : 0, one.w[FLAT_INVERSE] = c.inverse;
        if (!std::ranges::all_of(one.w, [](double v) { return fits(word(v)); })) continue;
        // Of a plane that leans a pixel may span many cells of it: there it has softer ones too, as a sheet does.
        if (c.stands || (net && net->leans)) {
          if (c.stands) one.sheet = &c;
          one.picture |= c.stands ? FLAT_SHEET | (c.shadow ? FLAT_SHADOW : 0) : FLAT_LEVELS;
          struct Level {
            const scene::PictureUse* of;
            double coarser;
            PlacedCoverage placed;
          };
          std::vector<Level> levels;
          const auto fit = [&](const PlacedCoverage& p) {
            return std::ranges::all_of(p.to, [](double v) { return fits(word(v)); }) && fits(word(p.sigma * wide)) &&
                   (levels.empty() || p.sigma > levels.back().placed.sigma);
          };
          const auto add = [&](const scene::PictureUse& pic, double coarser, std::optional<PlacedCoverage> placed) {
            const bool is = placed && fit(*placed);
            if (is) levels.push_back({&pic, coarser, std::move(*placed)});
            return is;
          };
          add(*c.picture, 1, std::move(of));
          for (const auto& pic : c.softer) add(*pic, 1, place_coverage(*pic, *q, c.inverse, resources, store, seen));
          // The author supplies blurs for a light, not for a camera, and a low lamp over relief makes a pixel long. Continue the last
          // until its drawing fits in one cell: even a hard-edged window can be minified.
          if (!levels.empty())
            for (double factor = 2; levels.back().placed.more; factor *= 2)
              if (!add(*levels.back().of, factor, place_coverage(*levels.back().of, *q, c.inverse, resources, store, seen, factor))) break;
          if (levels.empty()) continue;
          for (const Level& l : levels) one.shows.push_back({l.placed.sigma * wide, l.placed.shows});
          const auto [least, end] = levels_read(c, *q, one.shows);
          if (least == end) continue;  // its shadow falls on nothing that is seen
          one.shows.clear();
          std::vector<PlacedCoverage> sharper;  // that softer ones can be made from
          for (size_t k = least; k < end; ++k) {
            Level& l = levels[k];
            if (!sharper.empty() && !plain_shadows.drawn)
              if (auto made = place_coverage(*l.of, *q, c.inverse, resources, store, seen, l.coarser, sharper); made && std::ranges::all_of(made->to, [](double v) { return fits(word(v)); })) l.placed = std::move(*made);
            one.read = *q, one.shows.push_back({l.placed.sigma * wide, l.placed.shows});
            auto& next = one.levels.emplace_back();
            std::ranges::copy(l.placed.to, next.begin());
            next[LEVEL_WIDTH] = l.placed.sigma * wide;
            next[LEVEL_PICTURE] = double(to.pictures.size() * (PICTURE_WORDS / 4));
            l.placed.keep(resources, store);
            l.placed.picture.reach = {0, 0, width, height};
            to.pictures.push_back(std::move(l.placed.picture));
            sharper.push_back(std::move(l.placed));
          }
        } else {
          of->keep(resources, store);
          of->picture.reach = {0, 0, width, height};
          to.pictures.push_back(std::move(of->picture));
        }
        flats.push_back(std::move(one));
      }
      if (!q || !c.form) continue;
      const double s = std::sqrt(std::fabs(c.place[0] * c.place[3] - c.place[1] * c.place[2])), stretch = widths(c.place[0], c.place[1], c.place[2], c.place[3])[0] / s;
      for (const scene::FormPiece& p : c.form->pieces) {
        if (p.shape != Shape::Capsule) continue;
        const auto on = [&](const auto& m) { return std::array{c.place[0] * m[0] + c.place[2] * m[1] + c.place[4], c.place[1] * m[0] + c.place[3] * m[1] + c.place[5]}; };
        const auto in = [&](const auto& m) { return std::array{s * (m[0] - (*q)[4]), s * (m[1] - (*q)[5]), (s * m[2] + c.rise) / p.flat, s * m[3]}; };
        const auto a = in(p.from), b = in(p.to);
        Cast one{on(p.from), on(p.to), (std::max(a[3], b[3]) + .5 * softest) * stretch};
        for (size_t k = 0; k < 4; ++k) one.w[CAST_TURN + k] = s * (*q)[k], one.w[CAST_FROM + k] = a[k], one.w[CAST_BY + k] = b[k] - a[k];
        const double square = one.w[CAST_BY] * one.w[CAST_BY] + one.w[CAST_BY + 1] * one.w[CAST_BY + 1] + one.w[CAST_BY + 2] * one.w[CAST_BY + 2];
        if (square > 1e-12 * std::max({1e-12, a[3] * a[3], b[3] * b[3]}) && fits(word(1 / std::sqrt(square)))) one.w[CAST_PER] = 1 / std::sqrt(square);
        one.w[CAST_HIGH] = 1 / p.flat, one.w[CAST_ALPHA] = c.alpha, one.w[CAST_SPREAD] = f.shadow_spread / soft, one.stretch = stretch;
        if (std::ranges::all_of(one.w, [](double v) { return fits(word(v)); })) casts.push_back(one);  // else almost edge-on
      }
    }

  std::ranges::stable_sort(flats, {}, &Flat::lamp);
  const auto taking = [&](int32_t lamp) { return std::ranges::equal_range(flats, lamp, {}, &Flat::lamp); };

  // The pieces that count, by cells over what the draw shows.
  std::vector<Bounds> all(pieces.begin(), pieces.end());
  // Pictures of heights are alike everywhere: one cell for all.
  const bool even = plane || std::ranges::all_of(pieces, [](const auto& p) { return p.shape == Shape::Picture; });
  // And where all that varies is which sheets shade it, some 64 along a side do.
  int shift = !even || !casts.empty() ? 4 : reaching && !flats.empty() ? std::max(4, int(std::bit_width(unsigned(std::max({(*box)[2] - (*box)[0], (*box)[3] - (*box)[1], 1.})))) - 6) : 16;
  const auto cells_over = [&](int s) {
    return std::array{int((*box)[0]) >> s, int((*box)[1]) >> s, int((*box)[2]) >> s, int((*box)[3]) >> s};
  };
  const auto reach_of = [&](int s) { return far > 0 ? (int(std::ceil(far)) >> s) + 1 : 0; };
  const auto many = [&](int s, int more) {
    const auto [x0, y0, x1, y1] = cells_over(s);
    return size_t(x1 - x0 + 1 + 2 * more) * size_t(y1 - y0 + 1 + 2 * more) * std::max<size_t>(pieces.size(), 1);
  };
  while (shift < (net && net->leans ? 16 : 8) && (many(shift, 0) > 16384 || many(shift, reach_of(shift)) > 1 << 17)) ++shift;
  const auto [x0, y0, x1, y1] = cells_over(shift);
  const int reach = reach_of(shift), cell = 1 << shift;
  const int columns = x1 - x0 + 1, rows = y1 - y0 + 1, wide = columns + 2 * reach, tall = rows + 2 * reach;
  const size_t groups = (pieces.size() + 63) / 64;
  std::vector<uint64_t> in(size_t(wide) * tall * groups);
  const double by = widths(t[0], t[1], t[2], t[3])[0] * (.7072 * cell + 1);
  for (int cy = 0; cy < tall; ++cy)
    for (int cx = 0; cx < wide; ++cx) {
      const double mx = (x0 - reach + cx + .5) * cell, my = (y0 - reach + cy + .5) * cell;
      const double x = t[0] * mx + t[2] * my + t[4], y = t[1] * mx + t[3] * my + t[5];
      uint64_t* bits = in.data() + (size_t(cy) * wide + cx) * groups;
      double lo = -INFINITY, hi = -INFINITY;  // of the height so far
      for (size_t i = 0; i < all.size(); ++i) {
        const Span v = all[i].within(x, y, by);
        const auto keep = [&] { bits[i / 64] |= uint64_t(1) << (i % 64); };
        if (pieces[i].shape == Shape::Swell) {
          if (v.lo == 0 && v.hi == 0) continue;
          keep();
          lo += v.lo, hi += v.hi;
          continue;
        }
        const double some = 1e-4 * (std::fabs(v.lo) + std::fabs(v.hi) + melt) + 1e-9;  // what binary32 may differ by
        if (v.hi + melt + some < lo) continue;            // under all there is
        if (v.lo > hi + melt + some) {                    // over all there is
          std::fill(bits, bits + groups, 0);
          keep();
          lo = v.lo, hi = v.hi;
          continue;
        }
        keep();
        lo = std::max(lo, v.lo), hi = std::max(hi, v.hi) + .25 * melt;
      }
    }
  if (reach) {  // a stroke's middle may lie in a cell near by
    const auto spread = [&](size_t step, int count, size_t other, int others) {
      std::vector<uint64_t> from(size_t(count) * groups);
      for (int o = 0; o < others; ++o) {
        const auto at = [&](int k) { return in.data() + (o * other + k * step) * groups; };
        for (int k = 0; k < count; ++k) std::copy_n(at(k), groups, from.data() + size_t(k) * groups);
        for (int k = 0; k < count; ++k)
          for (int n = std::max(k - reach, 0); n <= std::min(k + reach, count - 1); ++n)
            for (size_t g = 0; g < groups; ++g) at(k)[g] |= from[size_t(n) * groups + g];
      }
    };
    spread(1, wide, size_t(wide), tall);
    spread(size_t(wide), tall, 1, wide);
  }
  w[FORM_CORNER] = uint32_t(x0 * cell), w[FORM_CORNER + 1] = uint32_t(y0 * cell), w[FORM_COLUMNS] = uint32_t(columns), w[FORM_ROWS] = uint32_t(rows), w[FORM_SHIFT] = uint32_t(shift);
  // Two words a cell from w[at], by the bits it has in `of`, `groups` of them; `more` cells lie around the form's there.
  // `upto`: those from it on are numbered from 0 again, and counted in the upper half of the second word.
  const auto cells = [&](size_t at, const std::vector<uint64_t>& of, size_t groups, int more, std::vector<uint32_t>& list, uint32_t upto = UINT32_MAX) {
    const uint64_t* before = nullptr;
    for (int cy = 0; cy < rows; ++cy)
      for (int cx = 0; cx < columns; ++cx) {
        const uint64_t* bits = of.data() + (size_t(cy + more) * (columns + 2 * more) + cx + more) * groups;
        uint32_t* c = w.data() + at + 2 * (size_t(cy) * columns + cx);
        if (before && std::equal(bits, bits + groups, before)) c[0] = c[-2], c[1] = c[-1];  // often the same as the one before
        else {
          c[0] = uint32_t(list.size()), c[1] = 0;
          for (size_t g = 0; g < groups; ++g)
            for (uint64_t left = bits[g]; left; left &= left - 1) {
              const uint32_t i = uint32_t(64 * g) + uint32_t(std::countr_zero(left));
              list.push_back(i < upto ? i : i - upto), c[1] += i < upto ? 1u : 1u << 16;
            }
        }
        before = bits;
      }
  };
  const size_t in_cells = 2 * size_t(columns) * rows;
  w.resize(FORM_HEADER + in_cells);
  w[FORM_LIST] = uint32_t(w.size());
  std::vector<uint32_t> list;
  cells(FORM_HEADER, in, groups, reach, list);
  w.insert(w.end(), list.begin(), list.end());
  w.resize((w.size() + 3) / 4 * 4);

  w[FORM_PIECES] = uint32_t(w.size());
  for (const Bounds& b : all) {
    const scene::FormPiece& s = b.p;
    const size_t at = w.size();
    w.resize(at + PIECE_WORDS);
    w[at + PIECE_SHAPE] = uint32_t(s.shape);
    if (s.shape == Shape::Picture) {
      auto of = place_numbers(s.picture, s.channel, scene::FieldSet::kNone, s.width, s.height, after(net && (net->within || !net->leans) ? net->frame : placed, s.place), resources);
      if (!of) return fail();
      w[at + PIECE_FROM] = uint32_t(to.pictures.size() * (PICTURE_WORDS / 4));
      real(at + PIECE_FROM + 2, s.from[2] + s.low), real(at + PIECE_FROM + 3, (s.high - s.low) * kWholeCell);
      to.pictures.push_back(std::move(*of));
      continue;
    }
    for (size_t k = 0; k < 4; ++k) real(at + PIECE_FROM + k, b.from[k]);
    if (plane) {
      w[FORM_PLANE] = uint32_t(at);
      for (size_t k = 0; k < 4; ++k) real(at + PIECE_BY + k, b.to[k]);
      continue;
    }
    real(at + PIECE_FLAT, s.flat);
    if (s.shape == Shape::Swell) {
      const double per = 1 / (s.from[3] * s.from[3]);
      if (per < 0x1p30) real(at + PIECE_SWELL_PER, per);
      else real(at + PIECE_FROM + 2, 0);  // too small to see
      continue;
    }
    real(at + PIECE_BY, b.ex), real(at + PIECE_BY + 1, b.ey);
    if (b.l > 0) real(at + PIECE_BY + 2, b.to[2] - b.from[2]), real(at + PIECE_BY + 3, b.to[3] - b.from[3]);
    real(at + PIECE_ALONG, b.ex * b.l), real(at + PIECE_ALONG + 1, b.ey * b.l);
    real(at + PIECE_ROUND, b.round), real(at + PIECE_ROUND_PER, .5 / b.round);
  }

  // For each lamp whose light is shaded, by cells, the capsules that may stand between it and a place there, and the flat things.
  std::vector<uint32_t> casts_at(f.lights.size());
  if (!casts.empty() || !flats.empty()) {
    const double near = unit * (.7072 * cell + 1 + 1.4143 * far * std::clamp(stroke_share, 0., 1.)), many = widths(placed[0], placed[1], placed[2], placed[3])[0];
    const size_t of = (casts.size() + flats.size() + 63) / 64;
    if (std::max(casts.size(), flats.size()) > 0xFFFF) throw std::invalid_argument("coverage2d: a form in the shadow of more than 65535 things");
    std::vector<uint64_t> bits;
    std::vector<uint32_t> names;
    std::vector<OnPlane> projected;
    if (plane && !casts.empty())
      for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x)
          projected.emplace_back(pieces.front(), t, (x0 + x + .5) * cell, (y0 + y + .5) * cell, cell * .5 + 1 + far * stroke_share);
    for (size_t k = 0; k < f.lights.size(); ++k) {
      const scene::FormLight& l = f.lights[k];
      if (!(l.shadowed > 0) && taking(int32_t(l.which)).empty()) continue;
      size_t same = 0;
      while (same < k && !(casts_at[same] && f.lights[same].far == l.far && f.lights[same].lamp == l.lamp && f.lights[same].which == l.which)) ++same;
      if (same < k) {
        casts_at[k] = casts_at[same];
        continue;
      }
      bits.assign(size_t(columns) * rows * of, 0);
      for (size_t i = 0; i < casts.size(); ++i) {
        const Cast& c = casts[i];
        if (plane) {
          for (size_t j = 0; j < projected.size(); ++j)
            if (projected[j].may_meet(c, l, f.shadow_lift, softest, f.shadow_spread)) bits[j * of + i / 64] |= uint64_t(1) << (i % 64);
          continue;
        }
        const double most = f.shadow_reach > 0 ? f.shadow_reach * (1 + .5 * f.shadow_spread * c.stretch) + c.wide + near : INFINITY;  // how far off it is seen
        int cx0 = 0, cy0 = 0, cx1 = columns - 1, cy1 = rows - 1;
        if (std::isfinite(most)) {
          const auto px = [&](const std::array<double, 2>& m, size_t a) { return placed[a] * m[0] + placed[2 + a] * m[1] + placed[4 + a]; };
          const double more = (most + c.wide) * many + cell;  // farther off where the lamp is inside of it
          const auto range = [&](size_t a, int corner, int count) {
            const double lo = std::min(px(c.from, a), px(c.to, a)) - more, hi = std::max(px(c.from, a), px(c.to, a)) + more;
            return std::array{int(std::clamp(std::floor(lo / cell) - corner, 0., double(count))), int(std::clamp(std::floor(hi / cell) - corner, -1., double(count - 1)))};
          };
          const auto x = range(0, x0, columns), y = range(1, y0, rows);
          cx0 = x[0], cx1 = x[1], cy0 = y[0], cy1 = y[1];
        }
        for (int cy = cy0; cy <= cy1; ++cy)
          for (int cx = cx0; cx <= cx1; ++cx) {
            const double mx = (x0 + cx + .5) * cell, my = (y0 + cy + .5) * cell;
            const std::array at{t[0] * mx + t[2] * my + t[4], t[1] * mx + t[3] * my + t[5]};
            std::array way{l.lamp[0] - (l.far ? 0 : at[0]), l.lamp[1] - (l.far ? 0 : at[1])};
            const double length = std::hypot(way[0], way[1]);
            double upto = l.far ? INFINITY : length;
            if (std::isfinite(most)) upto = std::min(upto, most);
            else if (l.far) upto = std::hypot(c.from[0] - at[0], c.from[1] - at[1]) + std::hypot(c.to[0] - at[0], c.to[1] - at[1]) + c.wide + near;
            for (double& v : way) v = length > 0 ? v * (upto / length) : 0;
            if (between(at, {at[0] + way[0], at[1] + way[1]}, c.from, c.to) <= (c.wide + .5 * f.shadow_spread * upto * c.stretch + near) * 1.0001) bits[(size_t(cy) * columns + cx) * of + i / 64] |= uint64_t(1) << (i % 64);
          }
      }
      for (size_t i = 0; i < flats.size(); ++i) {
        const Flat& one = flats[i];
        if (one.lamp >= 0 && one.lamp != int32_t(l.which)) continue;
        const size_t bit = casts.size() + i;
        const auto at_cell = [&](size_t cell) { bits[cell * of + bit / 64] |= uint64_t(1) << (bit % 64); };
        if (reaching && one.sheet && reaching->sheet(*one.sheet, l, one.read, one.shows, {double(x0 * cell), double(y0 * cell), double(cell), columns, rows}, at_cell)) continue;
        for (size_t cell = 0; cell < size_t(columns) * rows; ++cell) at_cell(cell);
      }
      casts_at[k] = uint32_t(w.size());
      w.resize(w.size() + in_cells);
      cells(casts_at[k], bits, of, 0, names, uint32_t(casts.size()));
    }
    w[FORM_CAST_LIST] = uint32_t(w.size());
    w.insert(w.end(), names.begin(), names.end());
    w.resize((w.size() + 3) / 4 * 4);
    w[FORM_CASTERS] = uint32_t(w.size());
    w.resize(w.size() + CAST_WORDS * casts.size());
    for (size_t i = 0; i < casts.size(); ++i)
      for (size_t k = 0; k < CAST_WORDS; ++k) real(w[FORM_CASTERS] + CAST_WORDS * i + k, casts[i].w[k]);
    real(FORM_CAST, 1 / soft), real(FORM_CAST + 3, f.shadow_lift);
    const double per = f.shadow_reach > 0 ? 1 / (.6 * f.shadow_reach) : 0;
    real(FORM_CAST + 1, per > 0 ? 1 / .6 : 1), real(FORM_CAST + 2, per);
    w[FORM_FLATS] = uint32_t(w.size()), w[FORM_FLAT_COUNT] = uint32_t(taking(-1).size());
    w.resize(w.size() + FLAT_WORDS * flats.size());
    size_t at = w[FORM_FLATS];
    for (const Flat& one : flats) {
      for (size_t k = 0; k < FLAT_WORDS; ++k) real(at + k, one.w[k]);
      w[at + FLAT_PICTURE] = one.picture;
      if (!one.levels.empty()) {
        const size_t sheet = w.size(), marks = one.sheet ? FORM_SHEET_WORDS : 0;
        w[at] = uint32_t(sheet), w[at + 1] = uint32_t(one.levels.size());
        w.resize(sheet + marks + LEVEL_WORDS * one.levels.size());
        for (size_t i = 0; i < marks; ++i) real(sheet + i, (*one.sheet->stands)[i]);
        size_t next = sheet + marks;
        for (const auto& level : one.levels) {
          for (size_t j = 0; j < LEVEL_PICTURE; ++j) real(next + j, level[j]);
          w[next + LEVEL_PICTURE] = uint32_t(level[LEVEL_PICTURE]);
          next += LEVEL_WORDS;
        }
      }
      at += FLAT_WORDS;
    }
  }

  w[FORM_LIGHTS] = uint32_t(w.size()), w[FORM_COUNT] = uint32_t(f.lights.size());
  for (const scene::FormLight& l : f.lights) {
    if (!l.stops || !(l.from < l.to)) throw std::invalid_argument("coverage2d: a light without stops, or with ends out of order");
    const size_t at = w.size();
    w.resize(at + LIGHT_WORDS);
    const auto stops = colour_list(*l.stops, schema::Spread::Pad);
    for (size_t k = 0; k < 3; ++k) real(at + LIGHT_LAMP + k, l.lamp[k]);
    real(at + LIGHT_AT, l.at), real(at + LIGHT_SOFTNESS, l.softness), real(at + LIGHT_GRAIN, w[FORM_STROKES] ? l.grain : 0);
    real(at + LIGHT_GAIN, l.gain), real(at + LIGHT_CUT, l.cut);
    if (l.reach > 0 && !l.far) {
      if (const double per = 1 / (l.reach * l.reach); per < 0x1p30) real(at + LIGHT_REACH_PER, per);
      else real(at + LIGHT_GAIN, 0);  // it reaches nowhere
    }
    if (l.rim_from < l.rim_to) real(at + LIGHT_RIM, l.rim_from), real(at + LIGHT_RIM_PER, 1 / (l.rim_to - l.rim_from));
    const double per = 1 / (l.to - l.from);
    real(at + LIGHT_PER, per), real(at + LIGHT_START, -l.from * per);
    real(at + LIGHT_PLAIN, std::min(2. * double(stops->fine), std::ldexp(1, -int(stops->bits))));
    w[at + LIGHT_WHAT] = (l.far ? LIGHT_FAR : 0) | (l.add ? LIGHT_ADD : 0) | (l.on_base ? LIGHT_ON_BASE : 0) | (casts_at[out.lists.size()] ? LIGHT_SHADED : 0) | stops->bits << 8;
    if (l.on_base) {
      if (!f.surface) throw std::invalid_argument("coverage2d: a light on a surface that a form hasn't");
      for (size_t k = 0; k < 3; ++k) real(at + LIGHT_FACTOR + k, l.factor[k]);
      real(at + LIGHT_FACTOR + 3, l.sheen);
    }
    if (casts_at[out.lists.size()]) {
      const auto own = taking(int32_t(l.which));
      real(at + LIGHT_SHADOWED, l.shadowed), w[at + LIGHT_CAST] = casts_at[out.lists.size()];
      w[at + LIGHT_OWN] = uint32_t(own.begin() - flats.begin()), w[at + LIGHT_OWN_COUNT] = uint32_t(own.size());
    }
    out.lists.push_back(stops);
  }
  if (!fine) return fail();
  if (f.wide) {
    // shown_box includes a pixel beyond the contour. A probe past the foot of
    // a wall would see the floor from below. Extend the one-sided limit instead.
    // At the frame boundary, though, the outermost pixel is itself a receiver.
    auto interior = *box;
    for (size_t k = 0; k < 2; ++k) {
      if (interior[k] > 0) interior[k] += .51;
      if (interior[k+2] < (k ? height : width)-1) interior[k+2] -= 1.51;
    }
    out.wide = wide_field(f, t, interior, resources, store);
  }
  if (f.returning != scene::FormUse::Return::None) {
    out.returning = f.returning;
    out.gives = float(f.gives);
  }
  p.gradient = uint32_t(to.forms.size());
  p.what |= PAINT_FORM | PAINT_RARE | ((out.under ? out.under->opaque() : f.base[3] == 1) && a == 1 && p.blend() == BLEND_NORMAL ? PAINT_OPAQUE : 0);
  // In a lit tile the solid row travels with the form; there is no
  // second paint to evaluate before looking up the field.
  const bool direct = !out.under || (out.wide && out.under->plain());
  const bool alone = std::ranges::none_of(casts_at, [](uint32_t x) { return x != 0; });
  if ((!net || (net->leans && !net->within && !alone)) && direct && !w[FORM_STROKES]) {
    p.what |= FORM_SIMPLE;
    if (DIRECT_FORM(p.what) && daylight(out) && !net) p.what |= FORM_EVEN;
  } else if (direct && alone) p.what |= FORM_BRUSH;
  to.forms.push_back(std::move(out));
  return p;
}

}  // namespace palladion::render::coverage2d
