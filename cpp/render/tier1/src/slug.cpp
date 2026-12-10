// The card data of a 2D path (slug.h). Band construction ported from S3's gen/slug_build.cpp.
#include "slug.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace palladion::render::tier1::detail {

namespace {

struct P2 {
  double x, y;
};
struct Quad {
  P2 p1, p2, p3;
};

constexpr int kMaxBands = 8;

double minx(const Quad& c) { return std::min({c.p1.x, c.p2.x, c.p3.x}); }
double maxx(const Quad& c) { return std::max({c.p1.x, c.p2.x, c.p3.x}); }
double miny(const Quad& c) { return std::min({c.p1.y, c.p2.y, c.p3.y}); }
double maxy(const Quad& c) { return std::max({c.p1.y, c.p2.y, c.p3.y}); }

P2 lerp(P2 a, P2 b, double t) { return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}; }

// A cubic as n quadratics over equal parameter steps: each piece's quadratic control point is
// (3 (c1 + c2) - (p0 + p3)) / 4, whose distance from the piece is at most sqrt(3) / 36 times
// |p3 - 3 c2 + 3 c1 - p0|, a quantity that shrinks by n^3 when the cubic is cut n ways.
// Each piece starts at the point where the one before ended, the first at p0 and the last ends at p3,
// so the contour stays closed bit for bit (tier1_card.slang's sum cancels at the joins exactly).
void cubic_to_quads(P2 p0, P2 c1, P2 c2, P2 p3, double tolerance, std::vector<Quad>& out) {
  const double dx = p3.x - 3 * c2.x + 3 * c1.x - p0.x, dy = p3.y - 3 * c2.y + 3 * c1.y - p0.y;
  const double err = std::sqrt(3.0) / 36.0 * std::hypot(dx, dy);
  const int n = std::clamp(int(std::ceil(std::cbrt(err / tolerance))), 1, 64);
  P2 from = p0;
  for (int i = 0; i < n; ++i) {
    // The piece [i/n, (i+1)/n] of the cubic, by de Casteljau twice.
    auto split = [](P2 a, P2 b, P2 c, P2 d, double t, P2 out[4], bool right) {
      const P2 ab = lerp(a, b, t), bc = lerp(b, c, t), cd = lerp(c, d, t);
      const P2 abc = lerp(ab, bc, t), bcd = lerp(bc, cd, t), m = lerp(abc, bcd, t);
      if (right) { out[0] = m; out[1] = bcd; out[2] = cd; out[3] = d; }
      else { out[0] = a; out[1] = ab; out[2] = abc; out[3] = m; }
    };
    P2 r[4], s[4];
    const double t0 = double(i) / n, t1 = double(i + 1) / n;
    split(p0, c1, c2, p3, t0, r, true);
    if (i + 1 < n) split(r[0], r[1], r[2], r[3], (t1 - t0) / (1.0 - t0), s, false);
    else std::copy(r, r + 4, s);
    const P2 q{(3 * (s[1].x + s[2].x) - (s[0].x + s[3].x)) / 4, (3 * (s[1].y + s[2].y) - (s[0].y + s[3].y)) / 4};
    const P2 to = i + 1 < n ? s[3] : p3;
    out.push_back({from, q, to});
    from = to;
  }
}

float f32(double v) { return float(v); }

}  // namespace

SlugShape build_slug(std::span<const std::uint8_t> verbs, std::span<const double> points, double tolerance) {
  std::vector<Quad> curves;
  size_t at = 0;
  auto point = [&]() {
    if (at + 2 > points.size()) throw std::invalid_argument("a path verb without its points");
    P2 p{points[at], points[at + 1]};
    at += 2;
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) throw std::invalid_argument("a path point that is not finite");
    return p;
  };
  P2 pen{0, 0}, start{0, 0};
  bool open = false;
  auto line = [&](P2 a, P2 b) {
    if (a.x != b.x || a.y != b.y) curves.push_back({a, lerp(a, b, 0.5), b});
  };
  auto close = [&]() {
    if (open) line(pen, start);
    pen = start;
    open = false;
  };
  for (std::uint8_t v : verbs) {
    switch (v) {
      case 0:  // MoveTo
        close();
        pen = start = point();
        open = true;
        break;
      case 1: {  // LineTo
        const P2 p = point();
        line(pen, p);
        pen = p;
        open = true;
        break;
      }
      case 2: {  // QuadTo
        const P2 c = point(), p = point();
        if (!(c.x == pen.x && c.y == pen.y && p.x == pen.x && p.y == pen.y)) curves.push_back({pen, c, p});
        pen = p;
        open = true;
        break;
      }
      case 3: {  // CubicTo
        const P2 c1 = point(), c2 = point(), p = point();
        cubic_to_quads(pen, c1, c2, p, tolerance, curves);
        pen = p;
        open = true;
        break;
      }
      case 4:  // Close
        close();
        break;
      default:
        throw std::invalid_argument("a path verb out of range");
    }
  }
  close();
  if (at != points.size()) throw std::invalid_argument("path points the verbs do not use");

  // Every curve monotone in y (tier1_card.slang integrates each over the heights it spans): a quadratic
  // whose y turns inside (0, 1) is cut there by de Casteljau, both halves' middle control point at the
  // turn's height, so each half's y is monotone exactly, whatever the rounding of the turn's x.
  {
    std::vector<Quad> mono;
    mono.reserve(curves.size());
    for (const Quad& c : curves) {
      const double den = c.p1.y - 2 * c.p2.y + c.p3.y;
      const double t = den != 0 ? (c.p1.y - c.p2.y) / den : -1;
      if (!(t > 0 && t < 1)) {
        mono.push_back(c);
        continue;
      }
      const P2 a = lerp(c.p1, c.p2, t), b = lerp(c.p2, c.p3, t), m = lerp(a, b, t);
      mono.push_back({c.p1, {a.x, m.y}, m});
      mono.push_back({m, {b.x, m.y}, c.p3});
    }
    curves.swap(mono);
  }

  SlugShape s;
  if (curves.empty()) return s;
  double b[4] = {minx(curves[0]), miny(curves[0]), maxx(curves[0]), maxy(curves[0])};
  for (const Quad& c : curves) {
    b[0] = std::min(b[0], minx(c));
    b[1] = std::min(b[1], miny(c));
    b[2] = std::max(b[2], maxx(c));
    b[3] = std::max(b[3], maxy(c));
  }
  for (int i = 0; i < 4; ++i) s.box[i] = f32(b[i]);
  for (const Quad& c : curves) {
    const float w[8] = {f32(c.p1.x), f32(c.p1.y), f32(c.p2.x), f32(c.p2.y), f32(c.p3.x), f32(c.p3.y), 0, 0};
    s.curves.insert(s.curves.end(), w, w + 8);
  }
  // Bands as the shader sees the curves: from the float32 control points.
  auto at_f = [&](uint32_t i, int k) { return double(s.curves[size_t(i) * 8 + size_t(k)]); };
  auto cmin = [&](uint32_t i, bool y) { return std::min({at_f(i, y), at_f(i, 2 + y), at_f(i, 4 + y)}); };
  auto cmax = [&](uint32_t i, bool y) { return std::max({at_f(i, y), at_f(i, 2 + y), at_f(i, 4 + y)}); };
  const double eps = std::max(b[2] - b[0], b[3] - b[1]) / 1024.0;  // bands overlap by this (Slug: 1/1024 em)
  // Horizontal bands split y and leave out horizontal lines, each list by descending largest x, ties in
  // curve order.
  const double lo0 = b[1], span = b[3] - b[1];
  auto lists_of = [&](int n) {
    std::vector<std::vector<uint32_t>> lists(static_cast<size_t>(n));
    for (int j = 0; j < n; ++j) {
      const double lo = lo0 + span * j / n - eps, hi = lo0 + span * (j + 1) / n + eps;
      for (uint32_t i = 0; i < s.curve_count(); ++i) {
        if (at_f(i, 1) == at_f(i, 3) && at_f(i, 3) == at_f(i, 5)) continue;
        if (cmax(i, true) >= lo && cmin(i, true) <= hi) lists[size_t(j)].push_back(i);
      }
      std::stable_sort(lists[size_t(j)].begin(), lists[size_t(j)].end(),
                       [&](uint32_t a, uint32_t c) { return cmax(a, false) > cmax(c, false); });
    }
    return lists;
  };
  // The band count: the fewest bands whose longest list is shortest.
  int nh = 1;
  size_t best_max = SIZE_MAX;
  for (int n = 1; n <= (span > 0 ? kMaxBands : 1); ++n) {
    size_t m = 0;
    for (const auto& l : lists_of(n)) m = std::max(m, l.size());
    if (m < best_max) {
      best_max = m;
      nh = n;
    }
  }
  const auto hl = lists_of(nh);
  s.bands = uint32_t(nh);
  s.words.assign(size_t(nh) * 2, 0);
  std::map<std::vector<uint32_t>, uint32_t> shared;
  for (int j = 0; j < nh; ++j) {
    const std::vector<uint32_t>& list = hl[size_t(j)];
    uint32_t offset = 0;
    if (!list.empty()) {
      auto it = shared.find(list);
      if (it != shared.end()) {
        offset = it->second;
      } else {
        offset = uint32_t(s.words.size());
        s.words.insert(s.words.end(), list.begin(), list.end());
        shared.emplace(list, offset);
      }
    }
    s.words[size_t(j) * 2] = uint32_t(list.size());
    s.words[size_t(j) * 2 + 1] = offset;
  }
  const double sy = span > 0 ? nh / span : 0.0;
  s.band[0] = f32(sy);
  s.band[1] = f32(-b[1] * sy);
  s.band[2] = f32(b[1]);
  s.band[3] = f32(span > 0 ? span / nh : 0.0);
  return s;
}

}  // namespace palladion::render::tier1::detail
