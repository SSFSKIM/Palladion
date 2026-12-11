// A NumberPlane's lines, generated for the view (C3 V7, M3): lattice_lines.h.
#include "palladion/eval/lattice_lines.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace palladion::eval {

namespace S = schema;

namespace {

constexpr double kExact = 0x1p53;              // a level exists while the ratios' product is at most this
constexpr std::int64_t kIndexLimit = kLatticeIndexLimit;
constexpr double inf = std::numeric_limits<double>::infinity();

std::int64_t floor_div(std::int64_t a, std::int64_t b) {  // b > 0
  std::int64_t q = a / b;
  if (a % b != 0 && a < 0) --q;
  return q;
}
std::int64_t ceil_div(std::int64_t a, std::int64_t b) { return -floor_div(-a, b); }

/// `v` as an index, clamped to the index limit (NaN: the empty side, by `lower`).
std::int64_t clamped(double v, bool lower) {
  if (std::isnan(v)) return lower ? kIndexLimit : -kIndexLimit;
  if (v >= double(kIndexLimit)) return kIndexLimit;
  if (v <= -double(kIndexLimit)) return -kIndexLimit;
  return std::int64_t(v);
}

/// One level of the ladder: lines num / den apart in q.
struct Spacing {
  double num = 1, den = 1;
};

/// How far from a family's stored domain end, in steps, a line still counts as on it: the
/// end is a difference of the authored numbers (origin + domain * step), so it carries an
/// error of about an ulp of their magnitude; 8 ulps of the larger end's magnitude, in local
/// units, over the step. A line is on the end or a whole finest step from it, so this need
/// only stay far below the finest level's spacing.
double end_tolerance(const LatticeSpec& s, std::size_t fi) {
  const double o = s.origin[fi], st = s.step[fi];
  const double m = std::max({std::fabs(o), std::fabs(o + s.domain_min[fi] * st), std::fabs(o + s.domain_max[fi] * st)});
  const double ulp = std::nextafter(m, std::numeric_limits<double>::infinity()) - m;
  return 8 * ulp / st;
}

/// Whether line `k` of a level exists (the schema's rule), q = k num / den.
bool exists(const LatticeSpec& s, int f, std::int64_t k, Spacing l) {
  if (s.follows_view) return true;
  const auto fi = std::size_t(f);
  if (l.den == 1) {  // q = k num, whole
    const __int128 q = __int128(k) * __int128(std::int64_t(l.num));
    return s.first[fi] <= q && q <= s.last[fi];
  }
  const std::int64_t den = std::int64_t(l.den);
  if (k % den == 0) {
    const std::int64_t q = k / den;
    return s.first[fi] <= q && q <= s.last[fi];
  }
  // inside the domain by more than the tolerance its stored ends carry, at each end
  // (a line nearer an end than that is not drawn at any level, so a level whose spacing
  // falls to the tolerance takes the closed side by this test alone)
  const double tol = end_tolerance(s, fi);
  return std::fma(-s.domain_min[fi], l.den, double(k)) > tol * l.den &&
         std::fma(s.domain_max[fi], l.den, -double(k)) > tol * l.den;
}

/// The indices of a level whose lines can exist, an envelope (unbounded with follows_view).
std::array<std::int64_t, 2> envelope(const LatticeSpec& s, int f, Spacing l) {
  if (s.follows_view) return {-kIndexLimit, kIndexLimit};
  const auto fi = std::size_t(f);
  const double lo = std::min(double(s.first[fi]), s.domain_min[fi]);
  const double hi = std::max(double(s.last[fi]), s.domain_max[fi]);
  // q = k num / den, so k = q den / num
  return {clamped(std::ceil(lo * l.den / l.num), true), clamped(std::floor(hi * l.den / l.num), false)};
}

/// A family's line at local position `a`, its run over [e0, e1] (the other coordinate),
/// cut Liang–Barsky's way to the box of half extents `h` about the frame's centre through
/// the world's 2D affine; appended as a two-point subpath in local units.
void cut_line(int f, double a, double e0, double e1, const Mat4& w, std::array<double, 2> h, EvaluatedPath& out) {
  const auto fi = std::size_t(f), oi = std::size_t(1 - f);
  const double A[2] = {w[4 * fi], w[4 * fi + 1]};  // the image of a unit along the position axis
  const double D[2] = {w[4 * oi], w[4 * oi + 1]};  // along the line
  const double p[2] = {A[0] * a + w[12], A[1] * a + w[13]};
  double t0 = e0, t1 = e1;
  for (int i = 0; i < 2; ++i) {
    if (D[i] == 0) {
      if (!(std::fabs(p[i]) <= h[std::size_t(i)])) return;
      continue;
    }
    double u0 = (-h[std::size_t(i)] - p[i]) / D[i], u1 = (h[std::size_t(i)] - p[i]) / D[i];
    if (u0 > u1) std::swap(u0, u1);
    t0 = std::max(t0, u0);
    t1 = std::min(t1, u1);
  }
  if (!(t0 < t1) || !std::isfinite(t0) || !std::isfinite(t1)) return;
  out.verbs.push_back(std::uint8_t(S::PathVerb::MoveTo));
  out.verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
  if (f == 0)
    out.points.insert(out.points.end(), {a, t0, a, t1});
  else
    out.points.insert(out.points.end(), {t0, a, t1, a});
}

/// The range of the other coordinate a family's lines run over.
std::array<double, 2> run(const LatticeSpec& s, int f) {
  if (s.follows_view) return {-inf, inf};
  const auto oi = std::size_t(1 - f);
  return {s.origin[oi] + s.domain_min[oi] * s.step[oi], s.origin[oi] + s.domain_max[oi] * s.step[oi]};
}

/// The draw of family `f` at level `l`, the lines whose index `skip` divides left out
/// (the main level's, for a finer draw; 0 for none); indices limited to [klo, khi].
EvaluatedPath family_draw(const LatticeSpec& s, int f, Spacing l, std::uint32_t skip, std::int64_t klo,
                          std::int64_t khi, const Mat4& w, std::array<double, 2> h) {
  EvaluatedPath out;
  const auto fi = std::size_t(f);
  const auto env = envelope(s, f, l);
  klo = std::max(klo, env[0]);
  khi = std::min(khi, env[1]);
  if (klo > khi) return out;
  const double sp = l.den == 1 ? s.step[fi] * l.num : s.step[fi] / l.den;
  const auto [e0, e1] = run(s, f);
  // rank among the draw's eligible indices: the index itself, or with a skip r the indices
  // r does not divide numbered 0, 1, 2, ... from 1 (k - floor(k / r) - 1)
  const std::int64_t r = skip;
  auto rank = [&](std::int64_t k) { return r ? k - floor_div(k, r) - 1 : k; };
  auto index = [&](std::int64_t rho) { return r ? rho + floor_div(rho, r - 1) + 1 : rho; };
  std::int64_t rlo = klo, rhi = khi;
  if (r) {  // the first and last eligible indices' ranks
    if (klo % r == 0) ++klo;
    if (khi % r == 0) --khi;
    if (klo > khi) return out;
    rlo = rank(klo);
    rhi = rank(khi);
  }
  const std::int64_t stride = lattice_stride(rlo, rhi);
  auto line = [&](std::int64_t rho) {
    const std::int64_t k = index(rho);
    if (!exists(s, f, k, l)) return;
    cut_line(f, s.origin[fi] + double(k) * sp, e0, e1, w, h, out);
  };
  // Manim's order: q = 0, 1, 2, ... then -1, -2, ...
  for (std::int64_t rho = std::max(ceil_div(rlo, stride), std::int64_t(0)) * stride; rho <= rhi; rho += stride)
    line(rho);
  for (std::int64_t rho = std::min(floor_div(rhi, stride), std::int64_t(-1)) * stride; rho >= rlo; rho -= stride)
    line(rho);
  return out;
}

}  // namespace

std::int64_t lattice_stride(std::int64_t lo, std::int64_t hi) {
  // |lo|, |hi| <= kLatticeIndexLimit = 2^61: the count below is at most 2^62 + 1 (no
  // overflow), and the stride stops by 2^51, where at most 2^11 + 1 multiples remain
  std::int64_t stride = 1;
  while (floor_div(hi, stride) - ceil_div(lo, stride) + 1 > kLatticeMaxLines) stride *= 2;
  return stride;
}

LatticeSpec lattice_spec(const S::LatticeLines& src, std::string& why) {
  LatticeSpec s;
  auto vec = [](const S::Vec2* v, std::array<double, 2> d) {
    return v ? std::array<double, 2>{v->x(), v->y()} : d;
  };
  s.origin = vec(src.origin(), {0, 0});
  s.step = vec(src.step(), {0, 0});
  s.first = {src.x_first(), src.y_first()};
  s.last = {src.x_last(), src.y_last()};
  s.domain_min = vec(src.domain_min(), {0, 0});
  s.domain_max = vec(src.domain_max(), {0, 0});
  s.follows_view = src.follows_view();
  s.part = src.part();
  if (src.ratios()) s.ratios.assign(src.ratios()->begin(), src.ratios()->end());
  for (std::size_t f = 0; f < 2; ++f) {
    if (!(s.step[f] > 0) || !std::isfinite(s.step[f])) why = "a LatticeLines step is finite and above 0";
    else if (!std::isfinite(s.origin[f])) why = "a LatticeLines origin is finite";
    else if (!(s.first[f] <= 0 && 0 <= s.last[f])) why = "a LatticeLines span holds line 0 (first <= 0 <= last)";
    else if (!(std::isfinite(s.domain_min[f]) && std::isfinite(s.domain_max[f]) && s.domain_min[f] <= 0 &&
               0 <= s.domain_max[f]))
      why = "a LatticeLines domain is finite and holds 0 (min <= 0 <= max)";
    if (!why.empty()) return s;
  }
  if (std::size_t(s.part) > std::size_t(S::LatticePart::MAX)) why = "a LatticeLines part is Grid, XAxis or YAxis";
  for (std::uint32_t r : s.ratios)
    if (r < 2) why = "each of a LatticeLines' ratios is at least 2";
  return s;
}

LatticeLevel lattice_level(double z, std::span<const std::uint32_t> ratios) {
  LatticeLevel out;
  if (!(z > 0) || !std::isfinite(z)) return out;
  out.drawn = true;
  const std::int64_t n = std::int64_t(ratios.size());
  if (n == 0) return out;
  auto ratio_at = [&](std::int64_t l) { return double(ratios[std::size_t(((l % n) + n) % n)]); };
  if (z >= 1) {  // finer while the next level exists and z L(m + 1) >= 1, i.e. z >= its den (exact)
    while (out.den * ratio_at(out.index) <= kExact && z >= out.den * ratio_at(out.index)) {
      out.den *= ratio_at(out.index);
      ++out.index;
    }
  } else {  // coarser until z L(m) >= 1, its sign decided exactly (fma), or the coarsest
    while (!(std::fma(z, out.num, -1.0) >= 0) && out.num * ratio_at(out.index - 1) <= kExact) {
      out.num *= ratio_at(out.index - 1);
      --out.index;
    }
  }
  const double r = ratio_at(out.index);
  const bool finer = out.index < 0 || out.den * r <= kExact;  // the next finer level exists
  if (!finer) return out;
  out.ratio = std::uint32_t(r);
  const double x = out.num > 1 ? z * out.num : z / out.den;  // z L(m)
  if (!(x >= 1)) return out;  // past the coarsest level
  const double w = std::log(x) / std::log(r);
  out.weight = w > 0 ? (w < 1 ? w : 1) : 0;
  return out;
}

EvaluatedPath lattice_read_path(const LatticeSpec& s) {
  EvaluatedPath out;
  for (int f : {1, 0}) {
    if ((s.part == S::LatticePart::XAxis && f != 1) || (s.part == S::LatticePart::YAxis && f != 0)) continue;
    const auto fi = std::size_t(f), oi = std::size_t(1 - f);
    const double e0 = s.origin[oi] + s.domain_min[oi] * s.step[oi];
    const double e1 = s.origin[oi] + s.domain_max[oi] * s.step[oi];
    const bool one = s.part != S::LatticePart::Grid;
    auto line = [&](std::int64_t q) {
      const double a = s.origin[fi] + double(q) * s.step[fi];
      out.verbs.push_back(std::uint8_t(S::PathVerb::MoveTo));
      out.verbs.push_back(std::uint8_t(S::PathVerb::LineTo));
      if (f == 0)
        out.points.insert(out.points.end(), {a, e0, a, e1});
      else
        out.points.insert(out.points.end(), {e0, a, e1, a});
    };
    const std::int64_t last = one ? 0 : std::min(s.last[fi], kLatticeMaxLines);
    const std::int64_t first = one ? 0 : std::max(s.first[fi], -kLatticeMaxLines);
    for (std::int64_t q = 0; q <= last; ++q) line(q);
    for (std::int64_t q = -1; q >= first; --q) line(q);
  }
  return out;
}

Bounds lattice_local_bounds(const LatticeSpec& s) {
  Bounds b;
  const EvaluatedPath p = lattice_read_path(s);
  for (std::size_t i = 0; i + 1 < p.points.size(); i += 2) {
    b.min[0] = std::min(b.min[0], p.points[i]);
    b.max[0] = std::max(b.max[0], p.points[i]);
    b.min[1] = std::min(b.min[1], p.points[i + 1]);
    b.max[1] = std::max(b.max[1], p.points[i + 1]);
  }
  b.min[2] = b.max[2] = 0;
  if (s.follows_view) {
    b.min[0] = b.min[1] = -inf;
    b.max[0] = b.max[1] = inf;
  }
  return b;
}

std::vector<LatticeDraw> lattice_draws(const LatticeSpec& s, const Mat4& w, double z, std::array<double, 2> frame) {
  std::vector<LatticeDraw> out;
  const LatticeLevel lv = lattice_level(z, s.ratios);
  if (!lv.drawn) return out;
  for (double v : {w[0], w[1], w[4], w[5], w[12], w[13]})
    if (!std::isfinite(v)) return out;
  if (!(frame[0] > 0) || !(frame[1] > 0) || !std::isfinite(frame[0]) || !std::isfinite(frame[1])) return out;
  const double margin = kLatticeMargin * frame[1];
  const std::array<double, 2> h{frame[0] * 0.5 + margin, frame[1] * 0.5 + margin};
  const double det = w[0] * w[5] - w[1] * w[4];

  // The indices of family f at spacing sp (local units) whose lines can cross the box:
  // from the box's corners through the inverse 2D affine (no inverse matrix is formed).
  // A singular map (rank one or none): every index, thinned by the cap.
  auto crossing = [&](int f, double sp) -> std::array<std::int64_t, 2> {
    if (det == 0 || !std::isfinite(det)) return {-kIndexLimit, kIndexLimit};
    const auto fi = std::size_t(f);
    double lo = inf, hi = -inf;
    for (int c = 0; c < 4; ++c) {
      const double px = (c & 1 ? h[0] : -h[0]) - w[12], py = (c & 2 ? h[1] : -h[1]) - w[13];
      const double x = f == 0 ? (w[5] * px - w[4] * py) / det : (w[0] * py - w[1] * px) / det;
      lo = std::min(lo, x);
      hi = std::max(hi, x);
    }
    return {clamped(std::ceil((lo - s.origin[fi]) / sp), true), clamped(std::floor((hi - s.origin[fi]) / sp), false)};
  };
  auto draw = [&](int f, Spacing l, std::uint32_t skip, double weight) {
    const double sp = l.den == 1 ? s.step[std::size_t(f)] * l.num : s.step[std::size_t(f)] / l.den;
    if (!(sp > 0) || !std::isfinite(sp)) return;
    auto [klo, khi] = crossing(f, sp);
    if ((det == 0 || !std::isfinite(det)) && s.follows_view) {  // every line falls on line 0's image: that one
      if (skip) return;
      klo = khi = 0;
    }
    LatticeDraw d;
    d.weight = weight;
    d.path = family_draw(s, f, l, skip, klo, khi, w, h);
    if (!d.path.verbs.empty()) out.push_back(std::move(d));
  };
  if (s.part != S::LatticePart::Grid) {  // one line, line 0 of its family, at every magnification
    const int f = s.part == S::LatticePart::XAxis ? 1 : 0;
    LatticeDraw d;
    const auto [e0, e1] = run(s, f);
    cut_line(f, s.origin[std::size_t(f)], e0, e1, w, h, d.path);
    if (!d.path.verbs.empty()) out.push_back(std::move(d));
    return out;
  }
  const Spacing main{lv.num, lv.den};
  if (lv.ratio && lv.weight > 0) {
    const Spacing finer = lv.num > 1 ? Spacing{lv.num / lv.ratio, 1} : Spacing{1, lv.den * lv.ratio};
    draw(1, finer, lv.ratio, lv.weight);
    draw(0, finer, lv.ratio, lv.weight);
  }
  draw(1, main, 0, 1);
  draw(0, main, 0, 1);
  return out;
}

}  // namespace palladion::eval
