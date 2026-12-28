// How fine the surface should be at a place (L), from a table that is itself as fine as the eye is near; where a point stands
// (slide); and which patches are drawn.
#pragma once
#include <atomic>
#include <cstring>
#include <mutex>
#include <omp.h>
#include <unordered_map>
#include "surfaces.h"

constexpr int kTop = 24, kUnit = kTop + 4;  // a point's (u, v) is a whole number of 2^-28; a cell of level n is 2^(24-n) of them
constexpr int kMaxK = 11;

struct Rule {
  std::string bend = "bounds";  // how a tile's bend is measured: see measure()
  bool curve = true;            // error against cell width kept at several widths, or one bend B (error = B h^2)
  bool around = true;           // a table point holds the most of the tiles around it, not its own place alone
  int places = 4;               // sampled measures: places in a tile
  std::vector<double> widths;   // sampled bends: the cells' widths tried, in tiles
  bool adaptive = true;         // the table is refined toward the eye until a tile is under `tile` of its distance
  double tile = .25; int step = 1, tiles = 64, deepest = 16;
  double busy = 4;              // and until a tile has under 2^busy cells across: a table point then costs little beside the points it decides

  double tau = .25, least = 1.;  // aim in pixels; smallest cell in pixels
  double grade = .25;            // a cell may be wider than another by this part of the way between them; 0: no such rule
  double steep = 16;
  double scale = 1;              // multiplies the measured error
  bool los = false;              // error along the line of sight doesn't count
  double outside = 0;            // outside the picture tolerance and smallest cell grow to 2^outside times
  double margin = 1e-3;
  int slide = 0;                 // 0: toward where the coarser point itself stands. 1: L read once (the page). 2: L read again at arrival (the advisor)
  int K() const { return step == 1 ? 11 : 6; }
};

struct Corner { V3 p, n; float alpha = 0, size = 0, small = 0, y[kMaxK]; };  // size: the longest way to a table point beside it. small: the same without a jump on one side, for the smallest cell

struct Field {
  const Surface& s; Rule r; double t = 0; std::vector<Cam> cams; int H = 1080; int q;  // 2^q tiles to a unit of (u, v)
  double halfdiag = .6;
  struct Shard { std::mutex m; std::unordered_map<uint64_t, std::unique_ptr<Corner>> c; std::unordered_map<uint64_t, std::array<float, kMaxK>> t, w; };
  mutable std::vector<Shard> shards = std::vector<Shard>(256); mutable std::atomic<long> evals{0}, bounds{0}, corners{0}; uint64_t stamp;
  mutable long asked[256][8] = {};  // by thread: how often L is asked, and how many table levels that reads
  long total(int k) const { long n = 0; for (auto& a : asked) n += a[k]; return n; }
  static uint64_t next() { static std::atomic<uint64_t> n{1}; return n++; }

  Field(const Surface& s_, Rule r_, double t_, std::vector<Cam> c, int H_) : s(s_), r(r_), t(t_), cams(std::move(c)), H(H_), stamp(next()) {
    q = int(std::lround(std::log2(r.tiles / std::max(s.ru, s.rv)))); if (!r.adaptive) r.deepest = 0; r.deepest = std::min(r.deepest, kUnit - q - 2);
    if (!s.cu) world_ = len(s.at(s.ru, s.rv / 2, 0, t) - s.at(0, s.rv / 2, 0, t)) / s.ru;
  }
  double tile_width(int j) const { return std::ldexp(1., -q - j); }
  int64_t across(int j) const { return int64_t(std::lround(std::ldexp(s.ru, q + j))); }
  int64_t down(int j) const { return int64_t(std::lround(std::ldexp(s.rv, q + j))); }
  double width(int k, int j) const { return 4 * tile_width(j) * std::pow(2., -k * r.step); }

  static double off(V3 m, V3 a, V3 b) { V3 d = m - (a + b) * .5, c = unit(b - a); return len(d - c * dot(d, c)); }
  double missed(double u, double v, double h) const {  // by samples: the most that an edge of width h misses, along u, v and the diagonal
    double g = h / 2; if (!s.cu) u = std::clamp(u, std::min(g, s.ru / 2), std::max(s.ru - g, s.ru / 2)); if (!s.cv) v = std::clamp(v, std::min(g, s.rv / 2), std::max(s.rv - g, s.rv / 2));
    V3 m = s.at(u, v, 0, t); evals += 7;
    return std::max({off(m, s.at(u - g, v, 0, t), s.at(u + g, v, 0, t)), off(m, s.at(u, v - g, 0, t), s.at(u, v + g, 0, t)), off(m, s.at(u - g, v - g, 0, t), s.at(u + g, v + g, 0, t))});
  }
  // log2 of the error at each width, for the tile (or at the place alone)
  void measure(double u0, double u1, double v0, double v1, int j, uint32_t seed, double* y) const {
    const int K = r.K(); double E[kMaxK] = {0};
    if (r.bend == "author") { for (int k = 0; k < K; k++) { double h = width(k, j), W = world_; E[k] = h < s.finest / 8 ? s.rough * h * W * (h / (s.finest / 8)) : s.rough * h * W; } }
    else if (r.bend == "random") { std::mt19937 g(seed); double x = std::exp2(-r.steep * std::uniform_real_distribution<double>(0, 1)(g)); for (int k = 0; k < K; k++) E[k] = x * std::pow(4., -k * r.step); }  // for the crack check alone
    else if (r.bend == "bounds") for (int k = 0; k < K; k++) {
      double h = r.curve ? width(k, j) : tile_width(j) / 4096; V3 e[3]; s.dev(u0, u1, v0, v1, h, t, e); bounds++; double m = 0; for (auto& x : e) m = std::max(m, std::sqrt(x.x * x.x + x.y * x.y + x.z * x.z));
      if (!r.curve) { for (int i = 0; i < K; i++) { double g = width(i, j) / h; E[i] = m * g * g; } break; }
      E[k] = std::isfinite(m) ? m : 1e6;
    } else {
      std::mt19937 g(seed); std::uniform_real_distribution<double> U(0, 1); int n = u1 > u0 ? r.places : 1;
      for (int i = 0; i < n; i++) {
        double a = U(g), b = U(g), u = u0 + (u1 - u0) * (n > 1 ? (i % 2 + a) / 2 : .5), v = v0 + (v1 - v0) * (n > 1 ? ((i / 2) % ((n + 1) / 2) + b) / ((n + 1) / 2) : .5);
        if (r.curve) for (int k = 0; k < K; k++) E[k] = std::max(E[k], missed(u, v, std::min(width(k, j), .5 * std::min(s.ru, s.rv))));
        else { double B = 0; for (double w : r.widths) { double h = w * tile_width(j); B = std::max(B, missed(u, v, h) / (h * h)); } for (int k = 0; k < K; k++) E[k] = std::max(E[k], B * width(k, j) * width(k, j)); }
      }
    }
    for (int k = 0; k < K; k++) y[k] = std::log2(std::max(E[k] * r.scale, 1e-30));
  }
  double world_ = 1;  // for the author's words: world units to a unit of u

  static uint64_t key(int j, int64_t a, int64_t b) { return uint64_t(j) << 58 | uint64_t(a) << 29 | uint64_t(b); }
  std::array<float, kMaxK> tile(int j, int64_t a, int64_t b) const {
    uint64_t k = key(j, a, b); Shard& S = shards[(k * 0x9E3779B97F4A7C15ull) >> 56];
    { std::lock_guard<std::mutex> l(S.m); auto it = S.t.find(k); if (it != S.t.end()) return it->second; }
    double w = tile_width(j), y[kMaxK] = {0}; measure(a * w, (a + 1) * w, b * w, (b + 1) * w, j, uint32_t(k * 2654435761u ^ k >> 32), y);
    std::array<float, kMaxK> o{}; for (int i = 0; i < r.K(); i++) o[i] = float(y[i]);
    std::lock_guard<std::mutex> l(S.m); S.t[k] = o; return o;
  }
  // What a table point says before its neighbours are heard: the most of the four tiles around it.
  std::array<float, kMaxK> own(int j, int64_t a, int64_t b) const {
    int64_t na = across(j), nb = down(j); if (s.cu && a == na) a = 0; if (s.cv && b == nb) b = 0; uint64_t k0 = key(j, a, b); Shard& S = shards[(k0 * 0x9E3779B97F4A7C15ull) >> 56];
    { std::lock_guard<std::mutex> l(S.m); auto it = S.w.find(k0); if (it != S.w.end()) return it->second; }
    const int K = r.K(); std::array<float, kMaxK> y; y.fill(-1e9f);
    if (r.around) {
      for (int da = -1; da < 1; da++) for (int db = -1; db < 1; db++) {
        int64_t x = a + da, q2 = b + db; if (s.cu) x = (x + na) % na; else if (x < 0 || x >= na) continue; if (s.cv) q2 = (q2 + nb) % nb; else if (q2 < 0 || q2 >= nb) continue;
        auto m = tile(j, x, q2); for (int k = 0; k < K; k++) y[k] = std::max(y[k], m[k]);
      }
    } else { double z[kMaxK], u = a * tile_width(j), v = b * tile_width(j); measure(u, u, v, v, j, 1, z); for (int k = 0; k < K; k++) y[k] = float(z[k]); }
    std::lock_guard<std::mutex> l(S.m); S.w[k0] = y; return y;
  }
  std::unique_ptr<Corner> build(int j, int64_t a, int64_t b) const {
    auto c = std::make_unique<Corner>(); double w = tile_width(j), u = a * w, v = b * w; int64_t na = across(j), nb = down(j); corners++;
    c->p = s.at(u, v, 0, t); evals++; double z = 0, side[2] = {1e30, 1e30};
    for (auto [da, db] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) { double x = u + da * w, y = v + db * w; if (!s.cu && (x < 0 || x > s.ru)) continue; if (!s.cv && (y < 0 || y > s.rv)) continue; double l = len(s.at(x, y, 0, t) - c->p); z = std::max(z, l); side[da ? 0 : 1] = std::min(side[da ? 0 : 1], l); }
    c->size = float(z); c->small = float(std::min(z, std::max(side[0], side[1]))); double y[kMaxK]; const int K = r.K(); { auto m = own(j, a, b); for (int k = 0; k < K; k++) y[k] = m[k]; }
    if (r.grade > 0) {  // cells may widen only so fast with the way from a place that needs fine ones, or points between would have slid off it: h here <= h there + grade * way
      const int R = j ? 2 : 12; for (int db = -R; db <= R; db++) for (int da = -R; da <= R; da++) {
        int64_t x = a + da, q2 = b + db; if (!da && !db) continue; if (s.cu) x = (x + na) % na; else if (x < 0 || x > na) continue; if (s.cv) q2 = (q2 + nb) % nb; else if (q2 < 0 || q2 > nb) continue;
        double way = r.grade * std::max(std::abs(da), std::abs(db)) * w; if (way >= width(0, j)) continue; auto m = own(j, x, q2);
        for (int k = 0; k < K; k++) { double h = width(k, j) - way; if (h <= 0) break; double g = std::log2(width(0, j) / h) / r.step; int i = std::min(int(g), K - 1); double e = i < K - 1 ? m[i] + (m[i + 1] - m[i]) * (g - i) : m[K - 1] - (g - i) * r.step; y[k] = std::max(y[k], e); }
      }
    }
    double low = std::log2(1e-5 * z + 1e-12); y[K - 1] = std::max(y[K - 1], low); for (int k = K - 2; k >= 0; k--) y[k] = std::max(y[k], y[k + 1] + .5 * r.step);  // wider never misses less
    for (int k = 0; k < K; k++) c->y[k] = float(y[k]);
    if (r.los) {
      V3 p, n[9], m; for (int i = 0; i < 9; i++) { double x = std::clamp(u + (i % 3 - 1) * w * .5, 0., s.ru), yy = std::clamp(v + (i / 3 - 1) * w * .5, 0., s.rv); n[i] = s.normal(x, yy, 0, t, p); m = m + n[i]; }
      c->n = unit(m); for (auto& x : n) c->alpha = std::max(c->alpha, float(std::acos(std::clamp(dot(x, c->n), -1., 1.)) * 1.3)); evals += 27;
    }
    return c;
  }
  const Corner& corner(int j, int64_t a, int64_t b) const {
    if (s.cu && a == across(j)) a = 0;
    if (s.cv && b == down(j)) b = 0;
    uint64_t k = key(j, a, b), h = k * 0x9E3779B97F4A7C15ull; struct Line { uint64_t stamp = 0, key = 0; const Corner* c = nullptr; }; static thread_local std::vector<Line> near(1 << 14); Line& L = near[h >> 50];
    if (L.stamp == stamp && L.key == k) return *L.c;
    Shard& S = shards[h >> 56]; const Corner* c = nullptr; { std::lock_guard<std::mutex> l(S.m); auto it = S.c.find(k); if (it != S.c.end()) c = it->second.get(); }
    if (!c) { auto n = build(j, a, b); std::lock_guard<std::mutex> l(S.m); auto& x = S.c[k]; if (!x) x = std::move(n); c = x.get(); }
    L = {stamp, k, c}; return *c;
  }

  // How far off the drawn surface may be at a place, in world units; dist is the nearest eye's distance.
  template <class R> R allowed(const V3& p, const V3& n, R alpha, R& px) const {
    R best = R(1e30); px = R(1e30);
    for (const Cam& c : cams) {
      V3 g = p - c.eye; R x = R(g.x), y = R(g.y), z = R(g.z), d = std::max(R(std::sqrt(x * x + y * y + z * z)), R(1e-3)); R size = d * R(c.tan2 / H), tol = R(r.tau) * size;
      if (r.outside > 0) { R co = (x * R(c.f.x) + y * R(c.f.y) + z * R(c.f.z)) / d, a = std::acos(std::clamp(co, R(-1), R(1))) - edge(c); a = std::exp2(R(r.outside) * std::clamp(a / R(.35), R(0), R(1))); tol *= a; size *= a; }
      if (r.los) { R co = std::fabs(x * R(n.x) + y * R(n.y) + z * R(n.z)) / d, a = std::asin(std::clamp(co, R(0), R(1))); a = std::max(a - alpha, R(0)); tol /= std::max(std::cos(a), R(.05)); }  // a: how far the line of sight is from lying in the surface
      best = std::min(best, tol); px = std::min(px, size);
    }
    return best;
  }
  double widest() const { double m = 0; for (auto& c : cams) m = std::max(m, c.tan2); return m; }
  float edge(const Cam& c) const { return float(std::atan(c.tan2 / 2 * std::hypot(1., 16 / 9.)) + .02); }
  // The widest cell that misses no more than the tolerance; both as logarithms.
  template <class R> R solve(const R* y, R x, int j) const {
    const int K = r.K(); const R st = R(r.step), X0 = R(2 - q - j), hi = r.curve ? R(1) : R(2), lo = r.curve ? R(1) : R(2);
    if (x >= y[0]) return X0 + (x - y[0]) / hi;
    for (int k = 1; k < K; k++) if (x >= y[k]) return X0 - st * R(k) + st * (x - y[k]) / (y[k - 1] - y[k]);
    return X0 - st * R(K - 1) - (y[K - 1] - x) / lo;
  }
  template <class R> R from(const R* y, R tol, R px, R size, int j) const {
    R h = solve(y, std::log2(tol), j), least = std::log2(R(r.least) * px / std::max(size, R(1e-20))) - R(q + j); return -R(4) - std::max(h, least);
  }
  template <class R> void mix(int j, int64_t i, int64_t k, V3& p, V3& n, R& alpha, R& size, R& small, R* y) const {
    int sh = kUnit - q - j; int64_t a = std::min(i >> sh, across(j) - 1), b = std::min(k >> sh, down(j) - 1); R f = R(i - (a << sh)) / R(int64_t(1) << sh), g = R(k - (b << sh)) / R(int64_t(1) << sh);
    const Corner* c[4] = {&corner(j, a, b), &corner(j, a + 1, b), &corner(j, a, b + 1), &corner(j, a + 1, b + 1)}; R w[4] = {(1 - f) * (1 - g), f * (1 - g), (1 - f) * g, f * g};
    p = n = {}; alpha = size = small = 0; const int K = r.K(); for (int x = 0; x < K; x++) y[x] = 0;
    for (int m = 0; m < 4; m++) { p = p + c[m]->p * double(w[m]); if (r.los) n = n + c[m]->n * double(w[m]); alpha += w[m] * R(c[m]->alpha); size += w[m] * R(c[m]->size); small += w[m] * R(c[m]->small); for (int x = 0; x < K; x++) y[x] += w[m] * R(c[m]->y[x]); }
  }
  template <class R> R dist(const V3& p) const { R d = R(1e30); for (auto& c : cams) { V3 g = p - c.eye; R x = R(g.x), y = R(g.y), z = R(g.z); d = std::min(d, std::sqrt(x * x + y * y + z * z)); } return std::max(d, R(1e-3)); }
  template <class R> R level(int64_t i, int64_t k) const {
    R sum = 0, rest = 1; long* count = asked[omp_get_thread_num() & 255]; count[0]++;
    for (int j = 0;; j++) {
      count[1]++;
      V3 p, n; R alpha, size, small, y[kMaxK], px; mix<R>(j, i, k, p, n, alpha, size, small, y); R W = j < r.deepest ? std::clamp(size / (R(r.tile) * dist<R>(p)) - R(1), R(0), R(1)) : R(0);
      if (W < 1) { R tol = allowed<R>(p, n, alpha, px), l = std::clamp(from<R>(y, tol, px, small, j), R(0), R(kTop)); if (j < r.deepest) W = std::max(W, std::clamp(l + R(4 - q - j - r.busy), R(0), R(1))); sum += rest * (1 - W) * l; }
      rest *= W; if (!(rest > 0)) break;
    }
    return std::clamp(sum, R(0), R(kTop));
  }
  // Whether L may be above n anywhere in a rectangle: never no when it is.
  bool above(int n, int j, int64_t i0, int64_t i1, int64_t k0, int64_t k1) const {
    int sh = kUnit - q - j; int64_t a0 = i0 >> sh, a1 = std::min((i1 - 1) >> sh, across(j) - 1), b0 = k0 >> sh, b1 = std::min((k1 - 1) >> sh, down(j) - 1);
    for (int64_t b = b0; b <= b1; b++) for (int64_t a = a0; a <= a1; a++) {
      int64_t x0 = std::max(i0, a << sh), x1 = std::min(i1, (a + 1) << sh), y0 = std::max(k0, b << sh), y1 = std::min(k1, (b + 1) << sh);
      const Corner* c[4] = {&corner(j, a, b), &corner(j, a + 1, b), &corner(j, a, b + 1), &corner(j, a + 1, b + 1)}; double y[kMaxK], yl[kMaxK], S = 0, s0 = 1e30, T = 0, t0 = 1e30, al = 0; V3 P[4], N[4], m; for (double& z : y) z = -1e9; for (double& z : yl) z = 1e9;
      for (int e = 0; e < 4; e++) {
        double f = double((e & 1 ? x1 : x0) - (a << sh)) / double(int64_t(1) << sh), g = double((e & 2 ? y1 : y0) - (b << sh)) / double(int64_t(1) << sh), w[4] = {(1 - f) * (1 - g), f * (1 - g), (1 - f) * g, f * g}, z[kMaxK] = {0}, si = 0, sm = 0, aa = 0;
        for (int o = 0; o < 4; o++) { P[e] = P[e] + c[o]->p * w[o]; if (r.los) N[e] = N[e] + c[o]->n * w[o]; si += w[o] * c[o]->size; sm += w[o] * c[o]->small; aa += w[o] * c[o]->alpha; for (int x = 0; x < r.K(); x++) z[x] += w[o] * c[o]->y[x]; }
        for (int x = 0; x < r.K(); x++) y[x] = std::max(y[x], z[x] + 1e-9), yl[x] = std::min(yl[x], z[x] - 1e-9);
        S = std::max(S, si); s0 = std::min(s0, si); T = std::max(T, sm); t0 = std::min(t0, sm); al = std::max(al, aa); m = m + P[e] * .25;
      }
      double rad = 0; for (auto& x : P) rad = std::max(rad, len(x - m)); double tol = 1e30, px = 1e30, dn = 1e30, df = 1e30;
      for (const Cam& cam : cams) {
        double d = len(m - cam.eye), dm = std::max(d - rad, 1e-3), z = r.tau * dm * cam.tan2 / H; dn = std::min(dn, dm); df = std::min(df, d + rad); double wide = 1;
        double ang = d > rad ? std::asin(std::min(1., rad / d)) : M_PI;
        if (r.outside > 0) wide = std::exp2(r.outside * std::clamp((std::acos(std::clamp(dot(m - cam.eye, cam.f) / std::max(d, 1e-9), -1., 1.)) - ang - edge(cam)) / .35, 0., 1.)); z *= wide; px = std::min(px, dm * cam.tan2 / H * wide);
        if (r.los) { V3 nn = unit(N[0] + N[1] + N[2] + N[3]); double spread = 0, l = 1; for (auto& x : N) spread = std::max(spread, std::acos(std::clamp(dot(unit(x), nn), -1., 1.))), l = std::min(l, len(x)); double co = std::fabs(dot(m - cam.eye, nn)) / std::max(d, 1e-9) * l, A = std::max(std::asin(std::clamp(co, 0., 1.)) - al - (ang + spread), 0.); z /= std::max(std::cos(A), .05); }
        tol = std::min(tol, z);
      }
      double Whi = j < r.deepest ? std::clamp(S / (r.tile * dn) - 1, 0., 1.) : 0, Wlo = j < r.deepest ? std::clamp(s0 / (r.tile * df) - 1, 0., 1.) : 0;
      double hi = from<double>(y, tol, px, T, j);
      if (j < r.deepest) {
        double far = r.tau * df * std::exp2(std::max(r.outside, 0.)) * (r.los ? 20 : 1) * widest() / H, lo = std::max(from<double>(yl, far, df * widest() / H * std::exp2(std::max(r.outside, 0.)), t0, j), 0.), c0 = 4 - q - j - r.busy;
        Whi = std::max(Whi, std::clamp(hi + c0, 0., 1.)); Wlo = std::max(Wlo, std::clamp(lo + c0, 0., 1.));
      }
      if (Wlo < 1 && hi > n) return true;
      if (Whi > 0 && above(n, j + 1, x0, x1, y0, y1)) return true;
    }
    return false;
  }

  template <class R> struct Pt { R u, v, w; };
  static int low(int64_t i, int64_t k) { return std::min(i ? __builtin_ctzll(i) : 62, k ? __builtin_ctzll(k) : 62); }
  // Where the point (i, k) stands. It depends on the point alone, not on the patch that asks.
  template <class R> Pt<R> slide(int64_t i, int64_t k) const {
    const R unit = R(std::ldexp(1., -kUnit)); auto here = [&](int64_t a, int64_t b, R l) { return Pt<R>{R(a) * unit, R(b) * unit, -R(4) - l}; }; const R m = sizeof(R) == 4 ? R(r.margin) : R(0);
    if (r.slide == 0) {
      R l = level<R>(i, k) - m; int b = low(i, k), own = kTop - b; Pt<R> p = here(i, k, l); if (own <= 0) return p;
      R w = std::clamp(R(own) - l, R(0), R(1)); if (w <= 0) return p;
      Pt<R> o = slide<R>(i & ~(int64_t(1) << b), k & ~(int64_t(1) << b)); if (w >= 1) return o;
      return {p.u + (o.u - p.u) * w, p.v + (o.v - p.v) * w, p.w + (o.w - p.w) * w};
    }
    R l = level<R>(i, k) - m;
    for (;;) {
      int b = low(i, k), own = kTop - b; Pt<R> p = here(i, k, l); if (own <= 0) return p; R w = std::clamp(R(own) - l, R(0), R(1)); if (w <= 0) return p; int64_t a = i & ~(int64_t(1) << b), c = k & ~(int64_t(1) << b);
      if (w < 1) { Pt<R> o = here(a, c, l); return {p.u + (o.u - p.u) * w, p.v + (o.v - p.v) * w, p.w}; }
      i = a; k = c; if (r.slide == 2) l = level<R>(i, k) - m;
    }
  }
  struct Id { int n; int64_t a, b; };
  std::vector<Id> patches() const {
    std::vector<Id> all; std::mutex m; std::vector<Id> front; for (int64_t b = 0; b < int64_t(s.rv); b++) for (int64_t a = 0; a < int64_t(s.ru); a++) front.push_back({0, a, b});
    while (!front.empty()) {
      std::vector<Id> next;
#pragma omp parallel
      {
        std::vector<Id> done, more;
#pragma omp for schedule(dynamic, 4) nowait
        for (size_t x = 0; x < front.size(); x++) {
          Id p = front[x]; int64_t w = int64_t(1) << (kUnit - p.n);
          if (p.n < kTop && above(p.n, 0, p.a * w, (p.a + 1) * w, p.b * w, (p.b + 1) * w)) for (int c = 0; c < 4; c++) more.push_back({p.n + 1, 2 * p.a + (c & 1), 2 * p.b + (c >> 1)}); else done.push_back(p);
        }
        std::lock_guard<std::mutex> l(m); all.insert(all.end(), done.begin(), done.end()); next.insert(next.end(), more.begin(), more.end());
      }
      front.swap(next); if (all.size() + front.size() > 3000000) { fprintf(stderr, "over 3 million patches: given up\n"); exit(3); }
    }
    std::sort(all.begin(), all.end(), [](const Id& x, const Id& y) { return std::tie(x.n, x.b, x.a) < std::tie(y.n, y.b, y.a); }); return all;
  }
};
