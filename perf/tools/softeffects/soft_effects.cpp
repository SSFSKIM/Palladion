// C2, child B: what a blur costs in accuracy when its picture is drawn on a coarse grid of the object's own and read
// through the frame's map, and what to do where the blur is narrow on screen. The content is drawn by N5's scalar
// definition (coverage2d::Model), on whatever grid an arm asks for. README.md has the method and the results.
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <numbers>
#include <sstream>
#include <string>
#include <vector>

#include "palladion/render/coverage2d/oracle.h"

namespace curve = palladion::curve;
namespace cov = palladion::render::coverage2d;
namespace t0 = palladion::render::tier0;

// ------------------------------------------------------------------ maps, light
struct M {  // x' = a x + c y + e, y' = b x + d y + f
  double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
  M operator*(const M& o) const { return {a*o.a + c*o.b, b*o.a + d*o.b, a*o.c + c*o.d, b*o.c + d*o.d, a*o.e + c*o.f + e, b*o.e + d*o.f + f}; }
  void apply(double x, double y, double& X, double& Y) const { X = a*x + c*y + e, Y = b*x + d*y + f; }
  M inverse() const {
    const double D = a*d - b*c;
    return {d/D, -b/D, -c/D, a/D, (c*f - d*e)/D, (b*e - a*f)/D};
  }
};
M shift(double x, double y) { return {1, 0, 0, 1, x, y}; }
M scaling(double x, double y) { return {x, 0, 0, y, 0, 0}; }
M turning(double deg) { const double t = deg * std::numbers::pi / 180; return {std::cos(t), std::sin(t), -std::sin(t), std::cos(t), 0, 0}; }

float decode(float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
float encode(float v) { return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1 / 2.4f) - 0.055f; }
using V = std::array<float, 4>;
template <class F> V straight(const V& c, F f) {  // f on the colour itself, not on colour times alpha
  if (c[3] <= 0) return {0, 0, 0, 0};
  V r; r[3] = c[3];
  for (int k = 0; k < 3; ++k) r[k] = f(std::clamp(c[k] / c[3], 0.f, 1.f)) * c[3];
  return r;
}

// ------------------------------------------------------------------ the blurs of a file (blurs.py export)
struct Stop { float t; V c; };  // the colour straight, encoded
struct Paint {
  int kind = 0;  // solid, linear, radial
  double g[11] = {};
  std::vector<Stop> stops;
  bool opaque = true;
  V at(double x, double y) const {  // premultiplied, encoded
    V c = stops[0].c;
    if (kind) {
      double t;
      if (kind == 1) t = g[0]*x + g[1]*y + g[2];
      else {
        const double X = g[0]*x + g[1]*y + g[2], Y = g[3]*x + g[4]*y + g[5], cx = g[6], cy = g[7], r = g[8], fx = g[9], fy = g[10];
        const double dx = X - fx, dy = Y - fy, ex = fx - cx, ey = fy - cy, A = dx*dx + dy*dy, B = dx*ex + dy*ey, C = ex*ex + ey*ey - r*r;
        const double s = A > 0 ? (-B + std::sqrt(std::max(0., B*B - A*C))) / A : 0;  // the focal ray meets the circle at focus + s (p - focus)
        t = A > 0 && s > 0 ? 1 / s : 0;
      }
      if (t <= stops.front().t) c = stops.front().c;
      else if (t >= stops.back().t) c = stops.back().c;
      else for (size_t i = 1; i < stops.size(); ++i) if (t <= stops[i].t) {
        const float w = stops[i].t > stops[i-1].t ? float((t - stops[i-1].t) / (stops[i].t - stops[i-1].t)) : 1;
        for (int k = 0; k < 4; ++k) c[k] = stops[i-1].c[k] + (stops[i].c[k] - stops[i-1].c[k]) * w;
        break;
      }
    }
    for (int k = 0; k < 3; ++k) c[k] *= c[3];
    return c;
  }
};
struct Shape { int rule; Paint paint; curve::Path path; };
struct Blur {
  std::string name; double sx, sy; M place; bool linear, colour; std::vector<Shape> shapes;
  double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30;
  double width() const { const M& m = place; return std::sqrt(std::fabs(m.a*m.d - m.b*m.c) * sx * sy); }  // px on a 1080p frame
};
std::vector<Blur> load(const std::string& file) {
  std::ifstream in(file);
  if (!in) { std::fprintf(stderr, "cannot read %s\n", file.c_str()); std::exit(2); }
  std::vector<Blur> out; std::string w, light, kind;
  while (in >> w) {
    Blur b; int n; M& m = b.place;
    in >> b.name >> b.sx >> b.sy >> m.a >> m.b >> m.c >> m.d >> m.e >> m.f >> light >> kind >> n;
    b.linear = light == "linear", b.colour = kind == "colour";
    for (int i = 0; i < n; ++i) {
      Shape s; int verbs; in >> w >> s.rule >> w; Paint& p = s.paint;
      p.kind = w == "solid" ? 0 : w == "linear" ? 1 : 2;
      int ns = 1;
      if (p.kind) { for (int k = 0; k < (p.kind == 1 ? 3 : 11); ++k) in >> p.g[k]; in >> ns; }
      for (int k = 0; k < ns; ++k) { Stop q{0, {}}; if (p.kind) in >> q.t; for (float& v : q.c) in >> v; p.opaque &= q.c[3] >= 1; p.stops.push_back(q); }
      in >> verbs;
      auto pt = [&] { curve::Point q; in >> q.x >> q.y; b.x0 = std::min<double>(b.x0, q.x), b.x1 = std::max<double>(b.x1, q.x), b.y0 = std::min<double>(b.y0, q.y), b.y1 = std::max<double>(b.y1, q.y); return q; };
      bool open = false; curve::Point start{};
      for (int k = 0; k < verbs; ++k) {
        in >> w;
        if (w != "M" && w != "Z" && !open) s.path.move_to(start), open = true;
        if (w == "M") s.path.move_to(start = pt()), open = true;
        else if (w == "L") s.path.line_to(pt());
        else if (w == "Q") { auto c = pt(); s.path.quad_to(c, pt()); }
        else if (w == "C") { auto c = pt(), d = pt(); s.path.cubic_to(c, d, pt()); }
        else s.path.close(), open = false;
      }
      b.shapes.push_back(std::move(s));
    }
    if (!in) { std::fprintf(stderr, "%s: cut short\n", file.c_str()); std::exit(2); }
    out.push_back(std::move(b));
  }
  return out;
}

// ------------------------------------------------------------------ a picture, and N5's content on a grid
struct Pic {
  int w = 0, h = 0, n = 1;  // channels: alpha, or four premultiplied in the blur's light
  std::vector<float> v;
  Pic() = default;
  Pic(int w_, int h_, int n_) : w(w_), h(h_), n(n_), v(size_t(w_) * h_ * n_) {}
  float* at(int x, int y) { return v.data() + (size_t(y) * w + x) * n; }
  const float* at(int x, int y) const { return v.data() + (size_t(y) * w + x) * n; }
};
t0::ThreadPool* pool;
// The average in a cell, for a blur in linear light: 0 is N5's own mean of encoded values, converted after it; 1 converts
// each fragment before the mean; between them a mixture of the two.
using Mean = float;
long overflows = 0, complexes = 0;       // of the last content drawn: pixels where six fragments were not enough

struct Frags {  // N5's rules (oracle.cpp), in float
  static constexpr int N = cov::kFragments;
  uint64_t m[N]; V c[N]; bool over = false;
  void reset() { for (int f = 0; f < N; ++f) m[f] = 0, c[f] = {}; m[0] = ~0ull; }
  static V blend(const V& d, const V& s) { V r; for (int k = 0; k < 4; ++k) r[k] = s[k] + d[k] * (1 - s[3]); return r; }
  static void mix(V& a, int na, const V& b, int nb) { for (int k = 0; k < 4; ++k) a[k] = (a[k] * na + b[k] * nb) / float(na + nb); }
  void all(const V& s, bool opaque) {
    if (opaque) { for (auto& x : m) x = 0; m[0] = ~0ull, c[0] = s; }
    else for (auto& x : c) x = blend(x, s);
  }
  void mask(uint64_t M, const V& s, bool opaque) {
    if (!M) return;
    if (opaque) {
      int same = -1, free = -1;
      for (int f = 0; f < N; ++f) { m[f] &= ~M; if (m[f] && same < 0 && c[f] == s) same = f; if (!m[f] && free < 0) free = f; }
      int g = same >= 0 ? same : free;
      if (g < 0) {
        float best = 1e30f; over = true;
        for (int f = 0; f < N; ++f) { float d = 0; for (int k = 0; k < 4; ++k) d += (c[f][k] - s[k]) * (c[f][k] - s[k]); if (d < best) best = d, g = f; }
        mix(c[g], std::popcount(m[g]), s, std::popcount(M));
      } else if (g == free && g != same) c[g] = s;
      m[g] |= M; return;
    }
    unsigned was = 0;
    for (int f = 0; f < N; ++f) if (m[f]) was |= 1u << f;
    for (int f = 0; f < N; ++f) if (was >> f & 1) {
      const uint64_t in = m[f] & M, out = m[f] & ~M;
      if (!in) continue;
      const V nc = blend(c[f], s);
      if (!out) { c[f] = nc; continue; }
      int g = -1;
      for (int k = 0; k < N && g < 0; ++k) if (!m[k]) g = k;
      if (g >= 0) m[g] = in, c[g] = nc, m[f] = out;
      else mix(c[f], std::popcount(out), nc, std::popcount(in)), over = true;
    }
  }
};

Pic content(const Blur& b, const M& to, int w, int h, bool alpha, Mean how) {
  if (!b.linear) how = 0;
  t0::DisplayList dl; dl.width = w, dl.height = h;
  for (const Shape& s : b.shapes) {
    const float a = s.paint.opaque ? 1.f : 0.5f;  // the record needs only whether a draw is opaque
    dl.draws.push_back({&s.path, {float(to.a), float(to.b), float(to.c), float(to.d), float(to.e), float(to.f)}, {0, 0, 0, a}, s.rule ? t0::FillRule::EvenOdd : t0::FillRule::NonZero, 0});
  }
  cov::Output out; static cov::Model model(*pool); model.render(dl, out);
  Pic r(w, h, alpha ? 1 : 4); const cov::Coverage cv = out.view(); const M back = to.inverse(); const int cols = (w + 15) / 16;
  std::vector<std::pair<long, long>> tally(size_t(pool->size()));
  pool->parallel_for(int(cv.index.size()), [&](int tile, int thread) {
    const auto words = cov::canonical(cv.tile(size_t(tile)));
    if (words.empty()) return;
    const uint32_t* cx = words[1] ? words.data() + 2 : nullptr; const uint32_t* entry = words.data() + (cx ? 10 : 2); const uint32_t* read = entry + words[0];
    struct Cursor { const uint32_t *rows = nullptr, *data = nullptr; const Paint* p; V solid; };
    std::vector<Cursor> list(words[0]);
    for (auto& c : list) {
      const uint32_t e = *entry++; c.p = &b.shapes[e & cov::kIndexMask].paint; c.solid = c.p->at(0, 0);
      if (e & cov::kEdged) {
        c.rows = read, c.data = read += 16;
        for (int y = 0; y < 16; ++y) { const uint32_t t = c.rows[y] >> 16, x = cx ? cx[y/2] >> (16 * (y % 2)) : 0; read += std::popcount(t) + std::popcount(t & x); }
      }
    }
    for (int q = 0; q < 256; ++q) {
      const int x = tile % cols * 16 + q % 16, y = tile / cols * 16 + q / 16; const bool complex = cx && (cx[q/32] >> (q % 32) & 1);
      V simple{}; Frags fr; if (complex) fr.reset();
      double gx, gy; back.apply(x + 0.5, y + 0.5, gx, gy);
      float part = 1; V under{}; bool cut = false;  // one draw's edge over what lies below: two fragments
      for (auto& c : list) {
        const uint32_t row = c.rows ? c.rows[q/16] : 0xffff; const bool touched = row >> (16 + q % 16) & 1;
        if (!touched && !(row >> (q % 16) & 1)) continue;
        const V s = c.p->kind ? c.p->at(gx, gy) : c.solid; const bool op = c.p->opaque;
        if (touched && complex) { const uint64_t mk = c.data[0] | uint64_t(c.data[1]) << 32; c.data += 2; fr.mask(mk, s, op); }
        else if (touched) {
          const float cv1 = float(*c.data++ & 0x1ffff) / 65536.f;
          under = simple, part = cv1, cut = true; simple = Frags::blend(simple, s);  // the part inside the edge
        } else if (complex) fr.all(s, op);
        else simple = Frags::blend(simple, s), under = Frags::blend(under, s);
      }
      if (x >= w || y >= h) continue;
      V sum{}, lit{};
      auto add = [&](const V& c, float k) {
        if (k <= 0) return;
        for (int i = 0; i < 4; ++i) sum[i] += c[i] * k;
        if (how > 0 && !alpha) { const V l = straight(c, decode); for (int i = 0; i < 4; ++i) lit[i] += l[i] * k; }
      };
      if (complex) for (int f = 0; f < Frags::N; ++f) add(fr.c[f], std::popcount(fr.m[f]) / 64.f);
      else if (cut) add(simple, part), add(under, 1 - part);
      else add(simple, 1);
      tally[size_t(thread)].first += complex, tally[size_t(thread)].second += complex && fr.over;
      float* o = r.at(x, y);
      if (alpha) o[0] = sum[3];
      else {
        if (b.linear) sum = straight(sum, decode);
        for (int i = 0; i < 4; ++i) o[i] = how > 0 ? sum[i] + (lit[i] - sum[i]) * how : sum[i];
      }
    }
  });
  overflows = complexes = 0;
  for (auto [c, o] : tally) complexes += c, overflows += o;
  return r;
}

// ------------------------------------------------------------------ taps and passes
// Weights exp(-n^2 / 2s^2) whose variance is exactly `var`: s is solved for, so they stay right where they are few.
std::vector<float> taps(double var, double reach) {
  if (var <= 1e-9) return {1.f};
  const int R = std::max(1, int(std::ceil(reach * std::sqrt(var))));
  auto sum = [&](double s, std::vector<float>* out) {
    double w0 = 0, w2 = 0;
    for (int n = -R; n <= R; ++n) { const double w = std::exp(-n * n / (2 * s * s)); w0 += w, w2 += w * n * n; }
    if (out) for (int n = 0; n <= R; ++n) out->push_back(float(std::exp(-n * n / (2 * s * s)) / w0));
    return w2 / w0;
  };
  double lo = 1e-3, hi = 10 * std::sqrt(var) + 1;
  for (int i = 0; i < 80; ++i) { const double s = (lo + hi) / 2; (sum(s, nullptr) < var ? lo : hi) = s; }
  std::vector<float> out; sum(hi, &out); return out;  // the centre and one side
}
bool store16 = true;
Pic pass(const Pic& p, const std::vector<float>& t, bool vertical) {
  Pic r(p.w, p.h, p.n); const int R = int(t.size()) - 1;
  if (!R) return p;
  pool->parallel_for((p.h + 15) / 16, [&](int band, int) {
    for (int y = band * 16; y < std::min(p.h, band * 16 + 16); ++y)
      for (int x = 0; x < p.w; ++x) {
        float* o = r.at(x, y); const int at = vertical ? y : x, end = vertical ? p.h : p.w;
        for (int n = std::max(-R, -at); n <= std::min(R, end - 1 - at); ++n) {
          const float* q = vertical ? p.at(x, y + n) : p.at(x + n, y); const float w = t[size_t(std::abs(n))];
          for (int k = 0; k < p.n; ++k) o[k] += w * q[k];
        }
        if (store16) for (int k = 0; k < p.n; ++k) o[k] = std::nearbyint(o[k] * 65535.f) / 65535.f;
      }
  });
  return r;
}

// ------------------------------------------------------------------ the kept picture: the object's grid, cells of sigma / ratio
struct Kept {
  Pic p; M cells;  // group space to cells
  long count = 0, over = 0, complex = 0;
};
struct How { double ratio = 3, reach = 3.4; int finer = 1; Mean mean = 1; };
bool fits(const Blur& b, const How& h) {
  const double m = 2 * (h.reach * h.ratio + 3); return ((b.x1 - b.x0) / b.sx * h.ratio + m) * h.finer < 16000 && ((b.y1 - b.y0) / b.sy * h.ratio + m) * h.finer < 16000;
}
Kept keep(const Blur& b, const How& h) {
  const double cx = b.sx / h.ratio, cy = b.sy / h.ratio, var = h.ratio * h.ratio - 1. / 3;  // a cell has 1/12, the spline 1/4
  const auto t = taps(var, h.reach); const int R = int(t.size()) + 2;
  const double ox = std::floor(b.x0 / cx) - R, oy = std::floor(b.y0 / cy) - R;
  const int w = int(std::ceil(b.x1 / cx) + R - ox), ht = int(std::ceil(b.y1 / cy) + R - oy), F = h.finer;
  Kept k; k.cells = shift(-ox, -oy) * scaling(1 / cx, 1 / cy);
  Pic c = content(b, scaling(F, F) * k.cells, w * F, ht * F, !b.colour, h.mean); k.over = overflows, k.complex = complexes;
  if (F > 1) {
    Pic r(w, ht, c.n);
    for (int y = 0; y < ht * F; ++y) for (int x = 0; x < w * F; ++x) for (int i = 0; i < c.n; ++i) r.at(x / F, y / F)[i] += c.at(x, y)[i] / float(F * F);
    c = std::move(r);
  }
  k.count = long(w) * ht; k.p = pass(pass(c, t, false), t, true); return k;
}
enum class Read { Point, Pixel, Bilinear };  // at the pixel's centre, or its mean over the pixel (from the spline's own second derivatives)
// Where the pixel is long in cells one read is not enough: one for every `cells_a_read` cells, along the long axis (Read::Pixel).
double cells_a_read = 4;
int reads_of(const Kept& k, const M& place, double* ux = nullptr, double* uy = nullptr) {
  const M t = k.cells * place.inverse(); const double A = t.a*t.a + t.c*t.c, B = t.a*t.b + t.c*t.d, C = t.b*t.b + t.d*t.d, big = (A + C) / 2 + std::hypot((A - C) / 2, B), at = 0.5 * std::atan2(2 * B, A - C);
  if (ux) *ux = std::cos(at) * std::sqrt(big), *uy = std::sin(at) * std::sqrt(big);
  return std::max(1, int(std::ceil(std::sqrt(big) / cells_a_read - 1e-6)));
}
Pic read(const Kept& k, const M& place, int w, int h, Read how, int along = 1, int across = 1, int reads = 1) {
  Pic r(w, h, k.p.n); const M to = k.cells * place.inverse(); double lx = 0, ly = 0; reads_of(k, place, &lx, &ly);
  // the pixel's footprint in cells; split into `along` x `across` parts, each read once
  const double sx = 1. / along, sy = 1. / across, less = (1 - 1. / (reads * reads)) / 24,
    cxx = (to.a*to.a*sx*sx + to.c*to.c*sy*sy) / 24 - less * lx * lx, cyy = (to.b*to.b*sx*sx + to.d*to.d*sy*sy) / 24 - less * ly * ly, cxy = (to.a*to.b*sx*sx + to.c*to.d*sy*sy) / 12 - 2 * less * lx * ly;
  pool->parallel_for((h + 7) / 8, [&](int band, int) {
    for (int y = band * 8; y < std::min(h, band * 8 + 8); ++y) for (int x = 0; x < w; ++x) for (int j = 0; j < across; ++j) for (int i = 0; i < along; ++i) for (int l = 0; l < reads; ++l) {
      double u, v; to.apply(x + (i + 0.5) * sx, y + (j + 0.5) * sy, u, v); const double o1 = (l + 0.5) / reads - 0.5; u += o1 * lx, v += o1 * ly;
      float wt[3][3]; int X, Y;
      if (how == Read::Bilinear) {
        X = int(std::floor(u - 0.5)) , Y = int(std::floor(v - 0.5)); const float a = float(u - 0.5 - X), c = float(v - 0.5 - Y);
        const float p[3] = {1 - a, a, 0}, q[3] = {1 - c, c, 0};
        for (int m = 0; m < 3; ++m) for (int n = 0; n < 3; ++n) wt[m][n] = q[m] * p[n];
      } else {
        X = int(std::floor(u)) - 1, Y = int(std::floor(v)) - 1; const float a = float(u - std::floor(u)), c = float(v - std::floor(v));
        const float p[3] = {0.5f*(1-a)*(1-a), 0.75f - (a-0.5f)*(a-0.5f), 0.5f*a*a}, q[3] = {0.5f*(1-c)*(1-c), 0.75f - (c-0.5f)*(c-0.5f), 0.5f*c*c};
        const float dp[3] = {a - 1, 1 - 2*a, a}, dq[3] = {c - 1, 1 - 2*c, c}, dd[3] = {1, -2, 1};
        for (int m = 0; m < 3; ++m) for (int n = 0; n < 3; ++n) {
          wt[m][n] = q[m] * p[n];
          if (how == Read::Pixel) wt[m][n] += float(cxx) * q[m] * dd[n] + float(cyy) * dd[m] * p[n] + float(cxy) * dq[m] * dp[n];
        }
      }
      float* o = r.at(x, y);
      for (int m = 0; m < 3; ++m) for (int n = 0; n < 3; ++n) if (X + n >= 0 && X + n < k.p.w && Y + m >= 0 && Y + m < k.p.h) {
        const float* c = k.p.at(X + n, Y + m); const float q = wt[m][n] * float(sx * sy / reads);
        for (int z = 0; z < k.p.n; ++z) o[z] += q * c[z];
      }
    }
  });
  return r;
}

// ------------------------------------------------------------------ on the output's own pixels, and the ideal
Pic window(const Pic& p, int m, int w, int h, int S) {  // cut the margin off, average S x S
  Pic r(w, h, p.n); const float k = 1.f / float(S * S);
  pool->parallel_for(h, [&](int y, int) { for (int j = 0; j < S; ++j) for (int x = 0; x < w * S; ++x) for (int c = 0; c < p.n; ++c) r.at(x / S, y)[c] += p.at(x + m, y * S + j + m)[c] * k; });
  return r;
}
// Widths on the screen's axes; the map must keep them there (an even scale and any turn of a round blur, or no turn).
void widths(const Blur& b, const M& m, double& vx, double& vy) {
  const double a = m.a*b.sx, c = m.c*b.sy, e = m.b*b.sx, f = m.d*b.sy; vx = a*a + c*c, vy = e*e + f*f;
  if (std::fabs(a*e + c*f) > 1e-4 * (vx + vy)) { std::fprintf(stderr, "%s: a slanted blur has no width on the screen's axes\n", b.name.c_str()); std::exit(3); }
}
enum class Few { Plain, Match };  // the taps' variance: the blur's own, or less what a pixel read at its centre leaves out
Pic narrow(const Blur& b, const M& place, int w, int h, Few few, Mean mean = 1, double reach = 3) {
  double vx, vy; widths(b, place, vx, vy);
  if (few == Few::Match) vx = vx * vx / (vx + 1. / 12), vy = vy * vy / (vy + 1. / 12);
  const auto tx = taps(vx, reach), ty = taps(vy, reach); const int m = int(std::max(tx.size(), ty.size()));
  Pic c = content(b, shift(m, m) * place, w + 2 * m, h + 2 * m, !b.colour, mean); return window(pass(pass(c, tx, false), ty, true), m, w, h, 1);
}
Pic ideal(const Blur& b, const M& place, int w, int h) {  // the mean over each pixel of the exact Gaussian
  double vx, vy; widths(b, place, vx, vy); const double s = std::sqrt(std::min(vx, vy)); const int S = std::clamp(int(std::ceil(6 / std::max(s, 1e-3))), 2, 8);
  const auto tx = taps(std::max(0., vx * S * S - 1. / 12), 5), ty = taps(std::max(0., vy * S * S - 1. / 12), 5); const int m = int(std::max(tx.size(), ty.size()));
  Pic c = content(b, shift(m, m) * scaling(S, S) * place, w * S + 2 * m, h * S + 2 * m, !b.colour, 1);
  const bool q = store16; store16 = false; Pic r = window(pass(pass(c, tx, false), ty, true), m, w, h, S); store16 = q; return r;
}

// The same for any map, slanted ones too: a kept picture with cells of a tenth, read many times a pixel.
bool exact_fits(const Blur& b) { return fits(b, {.ratio = 10, .reach = 5}); }
Kept exact_kept(const Blur& b) { const bool q = store16; store16 = false; Kept k = keep(b, {.ratio = 10, .reach = 5}); store16 = q; return k; }
Pic exact(const Kept& k, const M& place, int w, int h) {
  const M to = k.cells * place.inverse(); const double f = std::max(std::hypot(to.a, to.b), std::hypot(to.c, to.d)); const int n = std::clamp(int(std::ceil(f / 1.5)), 1, 40); return read(k, place, w, h, Read::Pixel, n, n);
}
// On the output's pixels for any map: a pass along the rows, then one along a slanted line, a step of one row (or, where
// the blur is wider along x, columns first). A tap between two pixels takes both, and the first pass gives back that widening.
Pic slanted(const Blur& b, const M& place, int w, int h, Mean mean = 1, double reach = 3) {
  const double a = place.a*b.sx, c = place.c*b.sy, e = place.b*b.sx, f = place.d*b.sy; double A = a*a + c*c, C = e*e + f*f; const double B = a*e + c*f;
  const bool swap = A > C; if (swap) std::swap(A, C);  // the slanted line steps along the wider axis
  const double slope = C > 0 ? B / C : 0; const auto tl = taps(C, reach); const int R = int(tl.size()) - 1;
  double lost = 0; for (int n = -R; n <= R; ++n) { const double x = n * slope, q = x - std::floor(x); lost += tl[size_t(std::abs(n))] * q * (1 - q); }
  const auto ts = taps(std::max(0., A - B * slope - lost), reach); const int m = R + int(ts.size()) + 2;
  const Pic p = pass(content(b, shift(m, m) * place, w + 2 * m, h + 2 * m, !b.colour, mean), ts, swap); Pic r(w, h, p.n);
  pool->parallel_for((h + 7) / 8, [&](int band, int) {
    for (int y = band * 8; y < std::min(h, band * 8 + 8); ++y) for (int x = 0; x < w; ++x) {
      float* o = r.at(x, y);
      for (int n = -R; n <= R; ++n) {
        const double s = n * slope, fl = std::floor(s); const float q = float(s - fl), t = tl[size_t(std::abs(n))]; const int i = int(fl);
        const float* u = swap ? p.at(x + m + n, y + m + i) : p.at(x + m + i, y + m + n); const float* v = swap ? p.at(x + m + n, y + m + i + 1) : p.at(x + m + i + 1, y + m + n);
        for (int k = 0; k < p.n; ++k) o[k] += t * ((1 - q) * u[k] + q * v[k]);
      }
    }
  });
  return r;
}

// ------------------------------------------------------------------ scores, in codes of 255
struct Score { double worst = 0, sum = 0; long n = 0; double rms() const { return n ? std::sqrt(sum / double(n)) : 0; }
  void add(const Score& s) { worst = std::max(worst, s.worst), sum += s.sum, n += s.n; } };
Pic shown(const Blur& b, const Pic& p) {  // as the frame blends it: encoded, times alpha
  if (p.n == 1 || !b.linear) return p;
  Pic r = p;
  for (size_t i = 0; i < r.v.size(); i += 4) { const V c = straight({p.v[i], p.v[i+1], p.v[i+2], p.v[i+3]}, encode); std::copy(c.begin(), c.end(), &r.v[i]); }
  return r;
}
Pic minus(const Pic& a, const Pic& b) { Pic r = a; for (size_t i = 0; i < r.v.size(); ++i) r.v[i] = (a.v[i] - b.v[i]) * 255; return r; }
Score score(const Pic& d) {
  Score s; s.n = long(d.v.size() / size_t(d.n));
  for (size_t i = 0; i < d.v.size(); i += size_t(d.n)) { double m = 0; for (int k = 0; k < d.n; ++k) m = std::max(m, std::fabs(double(d.v[i+k]))); s.worst = std::max(s.worst, m), s.sum += m * m; }
  return s;
}
double percentile(std::vector<double> v, double q) { if (v.empty()) return 0; std::sort(v.begin(), v.end()); return v[size_t(q * double(v.size() - 1))]; }

struct Window { M place; int w, h; };
// The blur where the file puts it, at `k` times 1080p, cut to the part of the frame it can reach.
bool in_place(const Blur& b, double k, int limit, Window& o) {
  const M m = scaling(k, k) * b.place; double x0 = 1e30, y0 = 1e30, x1 = -1e30, y1 = -1e30; const double r = 3.5;
  for (int i = 0; i < 4; ++i) { double x, y; m.apply(i & 1 ? b.x1 + r*b.sx : b.x0 - r*b.sx, i & 2 ? b.y1 + r*b.sy : b.y0 - r*b.sy, x, y); x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y); }
  x0 = std::floor(std::max(x0, 0.)), y0 = std::floor(std::max(y0, 0.)), x1 = std::ceil(std::min(x1, 1920 * k)), y1 = std::ceil(std::min(y1, 1080 * k));
  if (x1 <= x0 || y1 <= y0) return false;
  o.w = int(std::min<double>(x1 - x0, limit)), o.h = int(std::min<double>(y1 - y0, limit)); o.place = shift(-x0, -y0) * m; return true;
}
double wide_of(const Blur& b, const M& m, double* narrow_ = nullptr) {
  const double a = m.a*b.sx, c = m.c*b.sy, e = m.b*b.sx, f = m.d*b.sy, A = a*a + c*c, C = e*e + f*f, B = a*e + c*f, h = std::hypot((A - C) / 2, B); if (narrow_) *narrow_ = std::sqrt(std::max(0., (A + C) / 2 - h)); return std::sqrt((A + C) / 2 + h);
}
bool even(const Blur& b, const M& m) { const double a = m.a*b.sx, c = m.c*b.sy, e = m.b*b.sx, f = m.d*b.sy; return std::fabs(a*e + c*f) <= 1e-4 * (a*a + c*c + e*e + f*f); }

// ------------------------------------------------------------------ the studies
using Args = std::vector<std::string>;
std::vector<Blur> all(const Args& files) { std::vector<Blur> r; for (auto& f : files) for (auto& b : load(f)) r.push_back(std::move(b)); return r; }

// Every blur where its file puts it, on a 1080p frame: arms of the kept picture against the ideal.
void in_files(const Args& files, const std::vector<std::pair<std::string, std::function<Pic(const Blur&, const Window&)>>>& arms, double least, bool several) {
  for (const auto& f : files) {
    std::map<std::string, std::vector<double>> worst, rms; int n = 0, slanted = 0, large = 0; std::map<std::string, std::string> who;
    for (Blur& b : load(f)) {
      Window w;
      if (several && !b.colour) continue;
      if (several) b.linear = true;  // as if every file asked for it
      if (!in_place(b, 1, 1920, w)) continue;
      double vx;
      const bool ev = even(b, w.place); wide_of(b, w.place, &vx);
      if (vx < least) continue;
      if (!ev) { if (!exact_fits(b)) { ++large; continue; } ++slanted; }
      if (!fits(b, {.ratio = 4, .finer = several ? 3 : 1})) { ++large; continue; }
      const Pic truth = shown(b, ev ? ideal(b, w.place, w.w, w.h) : exact(exact_kept(b), w.place, w.w, w.h)); ++n;
      for (auto& [name, arm] : arms) {
        const Score s = score(minus(shown(b, arm(b, w)), truth));
        if (worst[name].empty() || s.worst > *std::max_element(worst[name].begin(), worst[name].end())) who[name] = b.name;
        worst[name].push_back(s.worst), rms[name].push_back(s.rms());
      }
    }
    std::printf("%s: %d blurs, %d of them slanted (%d left out, too large for the scalar executor)\n", f.substr(f.rfind('/') + 1).c_str(), n, slanted, large);
    if (n) for (auto& [name, arm] : arms) std::printf("  %-34s worst pixel: median %5.2f  90th %5.2f  most %5.2f (%s)   rms: median %.3f most %.3f\n", name.c_str(), percentile(worst[name], .5), percentile(worst[name], .9), percentile(worst[name], 1), who[name].c_str(), percentile(rms[name], .5), percentile(rms[name], 1));
    std::fflush(stdout);
  }
}

// A push-in through the narrow width: `size` px of picture about a point of the outline, sigma from `from` to `to` px on
// screen, every frame scored; the step is an arm's error less its error in the frame before, so the zoom itself is out.
void push(const Args& files, int many, double from, double to, int frames) {
  std::vector<Blur> bs; for (auto& b : all(files)) if (!b.shapes.empty() && b.sx == b.sy) bs.push_back(std::move(b));
  const int size = 144; const double every = std::max(1., double(bs.size()) / many);
  const char* names[] = {"few", "few, matched", "kept", "kept, pixel"}; constexpr int A = 4;
  struct Row { Score e[A], step[A]; double jump[2] = {}; std::string who; }; std::vector<Row> rows(static_cast<size_t>(frames)); int used = 0;
  for (double q = 0; size_t(q) < bs.size(); q += every) {
    const Blur& b = bs[size_t(q)];
    if (!fits(b, {})) continue;
    ++used; const Kept k = keep(b, {}); Pic before[A];
    const auto& pts = b.shapes.back().path.points(); const curve::Point c = pts[pts.size() / 3];
    for (int f = 0; f < frames; ++f) {
      const double s = from * std::pow(to / from, double(f) / (frames - 1)), z = s / b.sx; const M place = shift(size / 2 + 0.31, size / 2 + 0.17) * scaling(z, z) * turning(0) * shift(-c.x, -c.y);
      const Pic truth = shown(b, ideal(b, place, size, size)); Row& r = rows[size_t(f)];
      Pic got[A] = {shown(b, narrow(b, place, size, size, Few::Plain)), shown(b, narrow(b, place, size, size, Few::Match)), shown(b, read(k, place, size, size, Read::Point)), shown(b, read(k, place, size, size, Read::Pixel))};
      const double j = score(minus(got[0], got[3])).worst; if (j > r.jump[0]) r.jump[0] = j, r.who = b.name;
      r.jump[1] = std::max(r.jump[1], score(minus(got[1], got[2])).worst);
      for (int a = 0; a < A; ++a) { Pic e = minus(got[a], truth); r.e[a].add(score(e)); if (f) { Score d = score(minus(e, before[a])); d.worst /= 255; r.step[a].add(d); }; before[a] = std::move(e); }
    }
    std::fprintf(stderr, "%s\n", b.name.c_str());
  }
  std::printf("%d blurs, %d frames, sigma %.2f to %.2f px\n sigma |", used, frames, from, to);
  for (auto n : names) std::printf(" %-22s|", n);
  std::printf(" swap: few/kept,pixel  matched/kept\n       |"); for (int a = 0; a < A; ++a) std::printf(" worst   rms    step   |"); std::printf("\n");
  for (int f = 0; f < frames; f += std::max(1, frames / 40)) {
    Row r; const int end = std::min(frames, f + std::max(1, frames / 40));
    for (int g = f; g < end; ++g) { const Row& o = rows[size_t(g)]; for (int a = 0; a < A; ++a) r.e[a].add(o.e[a]), r.step[a].add(o.step[a]); if (o.jump[0] > r.jump[0]) r.jump[0] = o.jump[0], r.who = o.who; r.jump[1] = std::max(r.jump[1], o.jump[1]); }
    std::printf("%6.2f |", from * std::pow(to / from, double(f) / (frames - 1)));
    for (int a = 0; a < A; ++a) std::printf(" %5.2f %5.3f  %6.3f  |", r.e[a].worst, r.e[a].rms(), r.step[a].worst);
    std::printf(" %6.2f %14.2f   %s\n", r.jump[0], r.jump[1], r.who.c_str());
  }
}

// Every blur put on the screen at a few widths, in four places against the pixels: the two methods against each other.
void swap(const Args& files, int size) {
  const double at[] = {1, 1.5, 2, 2.5, 3}; constexpr int N = 5;
  for (const auto& f : files) {
    std::vector<double> d[N], u[N]; double tenth[N] = {}; std::string who[N];
    for (const Blur& b : load(f)) {
      if (b.sx != b.sy || !fits(b, {})) continue;
      const Kept k = keep(b, {}); const auto& pts = b.shapes.back().path.points(); const curve::Point c = pts[pts.size() / 3];
      for (int i = 0; i < N; ++i) {
        double worst = 0, unread = 0;
        for (int q = 0; q < 4; ++q) {
          const M place = shift(size / 2 + 0.1 + 0.23 * q, size / 2 + 0.05 + 0.37 * q) * scaling(at[i] / b.sx, at[i] / b.sx) * shift(-c.x, -c.y);
          const Pic few = shown(b, narrow(b, place, size, size, Few::Plain));
          worst = std::max(worst, score(minus(few, shown(b, read(k, place, size, size, Read::Pixel)))).worst); unread = std::max(unread, score(minus(few, shown(b, read(k, place, size, size, Read::Point)))).worst);
        }
        if (d[i].empty() || worst > *std::max_element(d[i].begin(), d[i].end())) who[i] = b.name;
        d[i].push_back(worst), u[i].push_back(unread), tenth[i] += worst > 2;
      }
    }
    if (d[0].empty()) continue;
    std::printf("%s: %zu blurs\n", f.substr(f.rfind('/') + 1).c_str(), d[0].size());
    for (int i = 0; i < N; ++i) std::printf("  sigma %.1f px: read over the pixel: median %5.2f  90th %5.2f  most %5.2f, over 2 codes: %3.0f (%s)   read at its centre: median %5.2f  90th %5.2f  most %5.2f\n", at[i], percentile(d[i], .5), percentile(d[i], .9), percentile(d[i], 1), tenth[i], who[i].c_str(), percentile(u[i], .5), percentile(u[i], .9), percentile(u[i], 1));
    std::fflush(stdout);
  }
}

// A turn through 90 degrees, every degree scored, at `sigma` px.
void turn(const Args& files, int many, double sigma) {
  std::vector<Blur> bs; for (auto& b : all(files)) if (b.sx == b.sy && fits(b, {})) bs.push_back(std::move(b));
  const int size = 192; std::vector<Score> pt(91), px(91), few(91); int used = 0;
  for (double q = 0; size_t(q) < bs.size(); q += std::max(1., double(bs.size()) / many)) {
    const Blur& b = bs[size_t(q)]; const Kept k = keep(b, {}); const auto& pts = b.shapes.back().path.points(); const curve::Point c = pts[pts.size() / 3]; ++used;
    for (int d = 0; d <= 90; ++d) {
      const M place = shift(size / 2 + 0.31, size / 2 + 0.17) * scaling(sigma / b.sx, sigma / b.sx) * turning(d) * shift(-c.x, -c.y); const Pic truth = shown(b, ideal(b, place, size, size));
      pt[size_t(d)].add(score(minus(shown(b, read(k, place, size, size, Read::Point)), truth))), px[size_t(d)].add(score(minus(shown(b, read(k, place, size, size, Read::Pixel)), truth)));
      few[size_t(d)].add(score(minus(shown(b, narrow(b, place, size, size, Few::Plain)), truth)));
    }
  }
  std::printf("%d blurs, sigma %.2f px, worst and rms over them\n degrees |  at the centre |  over the pixel |  few taps\n", used, sigma);
  for (int d = 0; d <= 90; d += 10) { Score a, b, c; for (int i = d; i < std::min(91, d + 10); ++i) a.add(pt[size_t(i)]), b.add(px[size_t(i)]), c.add(few[size_t(i)]); std::printf("  %2d-%2d  |  %5.2f %6.3f |  %5.2f %6.3f  |  %5.2f %6.3f\n", d, std::min(90, d + 9), a.worst, a.rms(), b.worst, b.rms(), c.worst, c.rms()); }
}

// An object squeezed until it is a line, while it turns: a round blur of 6 px in its own space becomes narrow one way.
void squeeze(const Args& files, int many, int frames) {
  std::vector<Blur> bs; for (auto& b : all(files)) if (b.sx == b.sy && exact_fits(b)) bs.push_back(std::move(b));
  const int size = 144; constexpr int A = 3; const char* names[A] = {"kept, one read", "kept, several reads", "pixels, slanted"};
  struct Row { Score e[A], step[A]; double swap = 0; }; std::vector<Row> rows(static_cast<size_t>(frames)); int used = 0;
  for (double q = 0; size_t(q) < bs.size(); q += std::max(1., double(bs.size()) / many)) {
    const Blur& b = bs[size_t(q)]; const Kept k = keep(b, {}), fine = exact_kept(b); const auto& pts = b.shapes.back().path.points(); const curve::Point c = pts[pts.size() / 3]; ++used; Pic before[A];
    for (int f = 0; f < frames; ++f) {
      const double t = double(f) / (frames - 1), n = 6 * std::pow(0.1 / 6, t);
      const M place = shift(size / 2 + 0.31, size / 2 + 0.17) * turning(10 + 70 * t) * scaling(6 / b.sx, n / b.sy) * turning(25) * shift(-c.x, -c.y);
      const Pic truth = shown(b, exact(fine, place, size, size));
      const Pic got[A] = {shown(b, read(k, place, size, size, Read::Pixel)), shown(b, read(k, place, size, size, Read::Pixel, 1, 1, reads_of(k, place))), shown(b, slanted(b, place, size, size))};
      Row& r = rows[size_t(f)]; r.swap = std::max(r.swap, score(minus(got[2], got[1])).worst);
      for (int a = 0; a < A; ++a) { Pic e = minus(got[a], truth); r.e[a].add(score(e)); if (f) { Score d = score(minus(e, before[a])); d.worst /= 255; r.step[a].add(d); } before[a] = std::move(e); }
    }
  }
  std::printf("%d blurs, %d frames, 6 px one way\n narrow |", used, frames); for (auto n : names) std::printf(" %-22s|", n); std::printf(" between the last two\n");
  const int by = std::max(1, frames / 20);
  for (int f = 0; f < frames; f += by) {
    Row r; for (int g = f; g < std::min(frames, f + by); ++g) { for (int a = 0; a < A; ++a) r.e[a].add(rows[size_t(g)].e[a]), r.step[a].add(rows[size_t(g)].step[a]); r.swap = std::max(r.swap, rows[size_t(g)].swap); }
    std::printf(" %5.2f  |", 6 * std::pow(0.1 / 6, double(f) / (frames - 1))); for (int a = 0; a < A; ++a) std::printf(" %5.2f %5.3f  %6.2f  |", r.e[a].worst, r.e[a].rms(), r.step[a].worst); std::printf(" %6.2f\n", r.swap);
  }
}

// The two methods against each other, and each against the exact one, by the blur's wide and narrow width on screen.
void uneven(const Args& files, int many) {
  std::vector<Blur> bs; for (auto& b : all(files)) if (b.sx == b.sy && exact_fits(b)) bs.push_back(std::move(b));
  const double ws[] = {8, 5.6, 4, 2.8, 2, 1.4}, ns[] = {2.8, 2, 1.4, 1, 0.7, 0.5, 0.35, 0.25, 0.12}; const int size = 128; double t[3][6][9] = {}; int used = 0;
  for (double q = 0; size_t(q) < bs.size(); q += std::max(1., double(bs.size()) / many)) {
    const Blur& b = bs[size_t(q)]; const Kept k = keep(b, {}), fine = exact_kept(b); const auto& pts = b.shapes.back().path.points(); const curve::Point c = pts[pts.size() / 3]; ++used;
    for (int i = 0; i < 6; ++i) for (int j = 0; j < 9; ++j) if (ns[j] <= ws[i]) for (int g = 0; g < 6; ++g) {
      const M place = shift(size / 2 + 0.31, size / 2 + 0.17) * turning(5 + 31 * g) * scaling(ws[i] / b.sx, ns[j] / b.sy) * turning(57 * g) * shift(-c.x, -c.y); const Pic truth = shown(b, exact(fine, place, size, size));
      const Pic x = shown(b, read(k, place, size, size, Read::Pixel, 1, 1, reads_of(k, place))), y = shown(b, slanted(b, place, size, size));
      const double v[3] = {score(minus(x, truth)).worst, score(minus(y, truth)).worst, score(minus(x, y)).worst}; for (int a = 0; a < 3; ++a) t[a][i][j] = std::max(t[a][i][j], v[a]);
    }
  }
  const char* names[3] = {"kept, against the exact", "the output's pixels, against the exact", "against each other"}; std::printf("%d blurs, 6 angles each; worst pixel\n", used);
  for (int a = 0; a < 3; ++a) { std::printf("%s\n wide \\ narrow", names[a]); for (double n : ns) std::printf(" %6.2f", n); std::printf("\n"); for (int i = 0; i < 6; ++i) { std::printf("  %5.1f       ", ws[i]); for (int j = 0; j < 9; ++j) if (ns[j] <= ws[i]) std::printf(" %6.2f", t[a][i][j]); else std::printf("      -"); std::printf("\n"); } }
}

// The whole rule, on moves: which width decides between the kept picture and the output's own pixels, where, and how.
// A jump is what the change of method alone does from one frame to the next: the change of the weight times the difference.
void rule(const Args& files, int many, double speed) {
  std::vector<Blur> bs; for (auto& b : all(files)) if (b.sx == b.sy && exact_fits(b)) bs.push_back(std::move(b));
  struct Move { const char* name; std::function<M(double)> at; double frames; };
  const auto out = [](double ratio) { return [=](double t) { const double w = 5 * std::pow(0.06, t); return turning(20) * scaling(w, w / ratio) * turning(35); }; };
  const auto flat = [](double w) { return [=](double t) { return turning(15 + 60 * t) * scaling(w, w * std::max(0.01, std::cos(t * std::numbers::pi / 2))) * turning(25); }; };
  const double n = std::log(1 / 0.06) / speed; const Move moves[] = {{"push out, round", out(1), n}, {"push out, twice as wide", out(2), n}, {"push out, 4 times as wide", out(4), n}, {"flip, 6 px", flat(6), 60}, {"flip, 3 px", flat(3), 60}, {"flip, 2.2 px", flat(2.2), 60}};
  const char* rules[] = {"narrow side decides at 2 px", "wide side, mixed from 2.5 to 2", "wide side, mixed from 1.25 to 1"}; const int size = 128;
  std::printf("%d blurs at most; a push of %.2f%% a frame, a flip in 60 frames\n%-28s", many, speed * 100, ""); for (auto r : rules) std::printf(" | %-32s", r); std::printf("\n%-28s", ""); for (int i = 0; i < 3; ++i) std::printf(" | jump, 2.5 px or wider    any    "); std::printf("\n");
  for (const Move& mv : moves) {
    Score e[3], wide[3]; double jump[3] = {};
    for (double q = 0; size_t(q) < bs.size(); q += std::max(1., double(bs.size()) / many)) {
      const Blur& b = bs[size_t(q)]; const Kept k = keep(b, {}), fine = exact_kept(b); const auto& pts = b.shapes.back().path.points(); const curve::Point c = pts[pts.size() / 3]; double was[3] = {};
      const int frames = int(mv.frames);
      for (int f = 0; f < frames; ++f) {
        const M place = shift(size / 2 + 0.31, size / 2 + 0.17) * mv.at(double(f) / frames) * scaling(1 / b.sx, 1 / b.sy) * shift(-c.x, -c.y); double nar; const double w = wide_of(b, place, &nar);
        const Pic x = shown(b, read(k, place, size, size, Read::Pixel, 1, 1, std::min(16, reads_of(k, place)))), y = shown(b, slanted(b, place, size, size)), truth = shown(b, exact(fine, place, size, size)); const double apart = score(minus(x, y)).worst;
        const double few[3] = {nar < 2 ? 1. : 0., std::clamp((2.5 - w) / 0.5, 0., 1.), std::clamp((1.25 - w) / 0.25, 0., 1.)};
        for (int i = 0; i < 3; ++i) {
          Pic m = x; for (size_t v = 0; v < m.v.size(); ++v) m.v[v] += float(few[i]) * (y.v[v] - x.v[v]);
          const Score s = score(minus(m, truth)); e[i].add(s); if (w >= 2.5) wide[i].add(s);
          if (f) jump[i] = std::max(jump[i], std::fabs(few[i] - was[i]) * apart);
          was[i] = few[i];
        }
      }
    }
    std::printf("%-28s", mv.name); for (int i = 0; i < 3; ++i) std::printf(" | %5.2f %5.2f %5.3f  %5.2f %5.3f", jump[i], wide[i].worst, wide[i].rms(), e[i].worst, e[i].rms()); std::printf("\n"); std::fflush(stdout);
  }
}

// Several colours in linear light as the blur goes to nothing: the narrow picture against the sharp one, with the mean's
// light all linear, or changing from the frame's encoded mean to linear while sigma grows to one pixel.
void vanish(const Args& files, int frames) {
  const int size = 144; std::vector<std::array<double, 5>> rows(static_cast<size_t>(frames)); int used = 0;
  for (Blur& b : all(files)) {
    if (!b.colour || b.sx != b.sy) continue;
    b.linear = true; ++used; const auto& pts = b.shapes.back().path.points(); const curve::Point c = pts[pts.size() / 3]; Pic before[2];
    for (int f = 0; f < frames; ++f) {
      // the object stays, its blur fades out: sigma from 2 px to 0
      const double s = 2 * (1 - double(f) / (frames - 1)), z = 3 / b.sx; Blur n = b; n.sx = n.sy = std::max(s, 1e-6) / z; const M place = shift(size / 2 + 0.31, size / 2 + 0.17) * scaling(z, z) * shift(-c.x, -c.y);
      const float w = float(std::min(1., s)); const Pic got[2] = {shown(n, narrow(n, place, size, size, Few::Plain, 1)), shown(n, narrow(n, place, size, size, Few::Plain, w * w * (3 - 2 * w)))};
      auto& r = rows[size_t(f)]; r[0] = s; for (int a = 0; a < 2; ++a) { if (f) r[size_t(1 + a)] = std::max(r[size_t(1 + a)], score(minus(got[a], before[a])).worst); before[a] = got[a]; }
      if (f == frames - 1) { const Pic sharp = shown(n, narrow(n, place, size, size, Few::Plain, 0)); for (int a = 0; a < 2; ++a) r[size_t(3 + a)] = std::max(r[size_t(3 + a)], score(minus(got[a], sharp)).worst); }
    }
  }
  std::printf("%d blurs fading from 2 px to nothing in %d frames; most a pixel changes in one frame\n sigma | linear mean | mean changing with sigma\n", used, frames);
  for (int f = 0; f < frames; f += std::max(1, frames / 12)) { double a = 0, c = 0; for (int g = f; g < std::min(frames, f + std::max(1, frames / 12)); ++g) a = std::max(a, rows[size_t(g)][1]), c = std::max(c, rows[size_t(g)][2]); std::printf(" %5.2f | %6.2f | %6.2f\n", rows[size_t(f)][0], a, c); }
  std::printf(" then, to the sharp picture without a blur: %.2f | %.2f\n", rows.back()[3], rows.back()[4]);
}

// A blur inside a blurred group: the inner picture is read on the outer one's cells. Two Gaussians in turn are one.
void nested(const Args& files, int many) {
  std::vector<Blur> bs; for (auto& b : all(files)) if (b.sx == b.sy && !b.colour && fits(b, {})) bs.push_back(std::move(b));
  std::printf("inner over outer sigma | cells of the outer grid the inner sigma spans | worst  rms, kept inner | few taps inner\n");
  for (double ratio : {0.05, 0.1, 0.2, 0.35, 0.5, 0.7, 1., 1.5, 3.}) {
    Score a, e;
    for (double q = 0; size_t(q) < bs.size(); q += std::max(1., double(bs.size()) / many)) {
      Blur in = bs[size_t(q)]; const double so = in.sx; in.sx = in.sy = so * ratio;
      if (!fits(in, {})) continue;
      Blur both = in; both.sx = both.sy = so * std::sqrt(1 + ratio * ratio); const int size = 192; const double z = 4 / so; const auto& pts = in.shapes.back().path.points(); const curve::Point c = pts[pts.size() / 3];
      const M place = shift(size / 2 + 0.31, size / 2 + 0.17) * scaling(z, z) * shift(-c.x, -c.y); const Pic truth = ideal(both, place, size, size);
      // the outer grid, over all that the inner blur reaches
      const double cell = so / 3; const auto t = taps(9 - 1. / 3, 3.4); const double pad = 4 * in.sx / cell + double(t.size()) + 3, ox = std::floor(in.x0 / cell - pad), oy = std::floor(in.y0 / cell - pad);
      const int w = int(std::ceil(in.x1 / cell + pad - ox)), h = int(std::ceil(in.y1 / cell + pad - oy));
      if (w > 12000 || h > 12000) continue;
      Kept k; k.cells = shift(-ox, -oy) * scaling(1 / cell, 1 / cell);
      for (int arm = 0; arm < 2; ++arm) {
        const Pic inner = arm ? narrow(in, k.cells, w, h, Few::Plain) : read(keep(in, {}), k.cells, w, h, Read::Pixel);
        k.p = pass(pass(inner, t, false), t, true); (arm ? e : a).add(score(minus(read(k, place, size, size, Read::Pixel), truth)));
      }
    }
    std::printf("  %5.2f | %5.2f | %6.2f %6.3f | %6.2f %6.3f\n", ratio, ratio * 3, a.worst, a.rms(), e.worst, e.rms());
  }
}

// The references themselves: `ideal` against the closed form on a straight edge, and `exact` against `ideal`. With SHOW set
// it also writes each blur's ideal, kept and few-taps pictures side by side (PAM, premultiplied, encoded).
void check(const Args& files, int many) {
  Blur e{"edge", 6, 6, {}, false, false, {}}; Shape sh{0, {}, {}}; sh.paint.stops = {{0, {1, 1, 1, 1}}};
  sh.path.move_to({0, 0}); sh.path.line_to({4000, 0}); sh.path.line_to({4000, 4000}); sh.path.line_to({0, 4000}); sh.path.close(); e.x0 = e.y0 = 0, e.x1 = e.y1 = 4000; e.shapes.push_back(sh);
  for (double s : {0.3, 0.6, 1., 2., 6.}) {
    e.sx = e.sy = 6; const double z = s / 6; Blur f = e; const M place = shift(20.3, 20.2) * scaling(z, z) * turning(17) * shift(0, -2000); const Pic t = ideal(f, place, 40, 40), x = exact(exact_kept(f), place, 40, 40); double worst = 0;
    const M back = place.inverse();
    for (int y = 0; y < 40; ++y) for (int q = 0; q < 40; ++q) { double mean = 0, u, v; for (int i = 0; i < 256; ++i) { back.apply(q + (i % 16 + 0.5) / 16, y + (i / 16 + 0.5) / 16, u, v); mean += 0.5 * (1 + std::erf(u * z / s / std::numbers::sqrt2)) / 256; } worst = std::max(worst, std::fabs(mean - double(*t.at(q, y))) * 255); }
    std::printf("edge, sigma %.1f px: ideal against the closed form %.3f codes, exact against ideal %.3f\n", s, worst, score(minus(x, t)).worst);
  }
  std::vector<Blur> bs; for (auto& b : all(files)) if (b.sx == b.sy && exact_fits(b)) bs.push_back(std::move(b));
  Score d; const int size = 160;
  for (double q = 0; size_t(q) < bs.size(); q += std::max(1., double(bs.size()) / many)) {
    const Blur& b = bs[size_t(q)]; const auto& pts = b.shapes.back().path.points(); const curve::Point c = pts[pts.size() / 3]; const Kept fine = exact_kept(b);
    for (double s : {0.7, 1.6, 4.}) {
      const M place = shift(size / 2 + 0.31, size / 2 + 0.17) * scaling(s / b.sx, s / b.sx) * turning(30) * shift(-c.x, -c.y); const Pic t = shown(b, ideal(b, place, size, size)); d.add(score(minus(shown(b, exact(fine, place, size, size)), t)));
      if (const char* out = std::getenv("SHOW")) {
        const Pic p[3] = {t, shown(b, read(keep(b, {}), place, size, size, Read::Pixel)), shown(b, narrow(b, place, size, size, Few::Plain))}; std::ofstream o(std::string(out) + "/" + std::to_string(int(q)) + "-" + std::to_string(int(s * 10)) + ".pam", std::ios::binary);
        o << "P7\nWIDTH " << 3 * size << "\nHEIGHT " << size << "\nDEPTH 3\nMAXVAL 255\nTUPLTYPE RGB\nENDHDR\n";
        for (int y = 0; y < size; ++y) for (const Pic& i : p) for (int x = 0; x < size; ++x) for (int k = 0; k < 3; ++k) o.put(char(std::clamp(int(std::lround(i.at(x, y)[i.n == 1 ? 0 : k] * 255)), 0, 255)));
      }
    }
  }
  std::printf("%zu blurs of the files: exact against ideal, worst %.3f codes, rms %.4f\n", std::min(bs.size(), size_t(many)), d.worst, d.rms());
}

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "pld-soft-effects cells|colours|push|swap|turn|squeeze|uneven|rule|vanish|nested|check FILE.blurs...\n"); return 1; }
  t0::ThreadPool p(std::getenv("THREADS") ? std::atoi(std::getenv("THREADS")) : 0); pool = &p;
  const std::string mode = argv[1]; const Args files(argv + 2, argv + argc);
  auto env = [](const char* n, double d) { const char* v = std::getenv(n); return v ? std::atof(v) : d; };
  cells_a_read = env("CELLS", 4);
  if (mode == "cells") {
    auto arm = [](How h, Read r) { return [=](const Blur& b, const Window& w) { return read(keep(b, h), w.place, w.w, w.h, r); }; };
    in_files(files, {{"cells of a third, at the centre", arm({}, Read::Point)}, {"cells of a third, over the pixel", arm({}, Read::Pixel)}, {"  bilinear", arm({}, Read::Bilinear)}, {"  taps to 3 sigma", arm({.reach = 3}, Read::Pixel)},
      {"cells of a half", arm({.ratio = 2}, Read::Pixel)}, {"cells of two fifths", arm({.ratio = 2.5}, Read::Pixel)}, {"cells of a quarter", arm({.ratio = 4}, Read::Pixel)}}, env("LEAST", 2), false);
  } else if (mode == "colours") {  // several colours in linear light: how the cell's average is taken
    auto arm = [](How h) { return [=](const Blur& b, const Window& w) { return read(keep(b, h), w.place, w.w, w.h, Read::Pixel); }; };
    in_files(files, {{"N5's mean, converted after", arm({.mean = 0})}, {"  on a grid 2 times finer", arm({.finer = 2, .mean = 0})}, {"  3 times finer", arm({.finer = 3, .mean = 0})}, {"  4 times finer", arm({.finer = 4, .mean = 0})},
      {"fragments converted before", arm({.mean = 1})}, {"  both", arm({.finer = 2, .mean = 1})}}, env("LEAST", 1), true);
  } else if (mode == "swap") swap(files, int(env("SIZE", 256)));
  else if (mode == "turn") turn(files, int(env("MANY", 12)), env("SIGMA", 3));
  else if (mode == "squeeze") squeeze(files, int(env("MANY", 8)), int(env("FRAMES", 120)));
  else if (mode == "uneven") uneven(files, int(env("MANY", 10)));
  else if (mode == "rule") rule(files, int(env("MANY", 10)), env("SPEED", 0.01));
  else if (mode == "check") check(files, int(env("MANY", 12)));
  else if (mode == "vanish") vanish(files, int(env("FRAMES", 120)));
  else if (mode == "nested") nested(files, int(env("MANY", 12)));
  else if (mode == "push") push(files, int(env("MANY", 12)), env("FROM", 0.05), env("TO", 6), int(env("FRAMES", 240)));
  else return 1;
}
