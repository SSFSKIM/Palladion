// The surfaces of the trial, each written once as a formula of (u, v) and asked in three ways: its value, its value with first
// derivatives (Jet), and bounds over a box (Dev). Dev is what the trial recommends for measuring the bend; see below.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <random>
#include <string>
#include <vector>

struct V3 { double x = 0, y = 0, z = 0; };
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double len(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 unit(V3 a) { double l = len(a); return l > 0 ? a * (1 / l) : a; }

// Value and first derivatives.
struct Jet { double v = 0, a = 0, b = 0; Jet() = default; Jet(double x) : v(x) {} Jet(double x, double p, double q) : v(x), a(p), b(q) {} };
inline Jet operator+(Jet x, Jet y) { return {x.v + y.v, x.a + y.a, x.b + y.b}; }
inline Jet operator-(Jet x, Jet y) { return {x.v - y.v, x.a - y.a, x.b - y.b}; }
inline Jet operator*(Jet x, Jet y) { return {x.v * y.v, x.a * y.v + y.a * x.v, x.b * y.v + y.b * x.v}; }
inline Jet chain(Jet x, double f, double d) { return {f, d * x.a, d * x.b}; }
inline Jet inv(Jet x) { return chain(x, 1 / x.v, -1 / (x.v * x.v)); }
inline Jet sin(Jet x) { return chain(x, std::sin(x.v), std::cos(x.v)); }
inline Jet cos(Jet x) { return chain(x, std::cos(x.v), -std::sin(x.v)); }
inline Jet sqrt(Jet x) { double s = std::sqrt(x.v); return chain(x, s, .5 / s); }
inline Jet floor(Jet x) { return {std::floor(x.v)}; }
inline double inv(double x) { return 1 / x; }

// Bounds over a box of (u, v) for cells of one width h, in three directions (along u, along v, along the cell's diagonal):
//   [lo, hi]   what the expression can be, over the box widened by half a cell
//   [dl, dh]   what it can change from one end of a cell's edge to the other
//   e          how far its middle can be from the mean of its two ends: what a straight edge misses
// Every operation of a formula has a rule for these three, as an interval arithmetic has one for the first. A wave shorter than the
// cell adds twice its height and no more, a longer one its bend; so no separate "small waves" case is needed, and a linear part adds nothing.
struct Dev {
  double lo = 0, hi = 0, dl[3] = {0, 0, 0}, dh[3] = {0, 0, 0}, e[3] = {0, 0, 0};
  Dev() = default; Dev(double x) : lo(x), hi(x) {}
  double top() const { return std::max(std::fabs(lo), std::fabs(hi)); }
};
inline Dev tidy(Dev r) {
  double w = r.hi - r.lo; if (!(w >= 0)) w = INFINITY;
  for (int i = 0; i < 3; i++) { if (!(r.e[i] <= w)) r.e[i] = w; if (!(r.dl[i] >= -w)) r.dl[i] = -w; if (!(r.dh[i] <= w)) r.dh[i] = w; }
  return r;
}
inline Dev operator+(Dev a, const Dev& b) { a.lo += b.lo; a.hi += b.hi; for (int i = 0; i < 3; i++) a.dl[i] += b.dl[i], a.dh[i] += b.dh[i], a.e[i] += b.e[i]; return a; }
inline Dev neg(Dev a) { std::swap(a.lo, a.hi); a.lo = -a.lo; a.hi = -a.hi; for (int i = 0; i < 3; i++) { std::swap(a.dl[i], a.dh[i]); a.dl[i] = -a.dl[i]; a.dh[i] = -a.dh[i]; } return a; }
inline Dev operator-(const Dev& a, const Dev& b) { return a + neg(b); }
inline void range_mul(double al, double ah, double bl, double bh, double& lo, double& hi) {
  double p[4] = {al * bl, al * bh, ah * bl, ah * bh}; lo = INFINITY; hi = -INFINITY;
  for (double x : p) { if (std::isnan(x)) x = 0; lo = std::min(lo, x); hi = std::max(hi, x); }
}
inline Dev operator*(const Dev& a, const Dev& b) {
  Dev r; range_mul(a.lo, a.hi, b.lo, b.hi, r.lo, r.hi); double A = a.top(), B = b.top();
  for (int i = 0; i < 3; i++) {
    double l1, h1, l2, h2; range_mul(a.lo, a.hi, b.dl[i], b.dh[i], l1, h1); range_mul(b.lo, b.hi, a.dl[i], a.dh[i], l2, h2);
    r.dl[i] = l1 + l2; r.dh[i] = h1 + h2;
    r.e[i] = A * b.e[i] + B * a.e[i] + .25 * std::max(std::fabs(a.dl[i]), std::fabs(a.dh[i])) * std::max(std::fabs(b.dl[i]), std::fabs(b.dh[i]));
  }
  return tidy(r);
}
inline Dev smooth(const Dev& x, double lo, double hi, double d1lo, double d1hi, double d2) {  // f(x): its range, that of f', the most of |f''|
  Dev r; r.lo = lo; r.hi = hi; double d1 = std::max(std::fabs(d1lo), std::fabs(d1hi));
  for (int i = 0; i < 3; i++) {
    range_mul(d1lo, d1hi, x.dl[i], x.dh[i], r.dl[i], r.dh[i]); double D = std::max(std::fabs(x.dl[i]), std::fabs(x.dh[i]));
    r.e[i] = (x.e[i] > 0 ? d1 * x.e[i] : 0) + (D > 0 ? d2 * D * D / 8 : 0);
  }
  return tidy(r);
}
inline void sin_range(double a, double b, double& lo, double& hi) {
  const double P = M_PI, sa = std::sin(a), sb = std::sin(b); lo = std::min(sa, sb); hi = std::max(sa, sb);
  if (!(b - a < 2 * P)) { lo = -1; hi = 1; return; }
  if (std::floor((b - P / 2) / (2 * P)) != std::floor((a - P / 2) / (2 * P))) hi = 1;
  if (std::floor((b + P / 2) / (2 * P)) != std::floor((a + P / 2) / (2 * P))) lo = -1;
}
inline Dev sin(const Dev& x) {
  double lo, hi, cl, ch; sin_range(x.lo, x.hi, lo, hi); sin_range(x.lo + M_PI / 2, x.hi + M_PI / 2, cl, ch);
  return smooth(x, lo, hi, cl, ch, std::max(std::fabs(lo), std::fabs(hi)));
}
inline Dev cos(const Dev& x) { return sin(x + Dev(M_PI / 2)); }
inline Dev sqrt(const Dev& x) { double a = std::max(x.lo, 0.), b = std::max(x.hi, 0.); return smooth(x, std::sqrt(a), std::sqrt(b), .5 / std::sqrt(b), .5 / std::sqrt(a), .25 / (a * std::sqrt(a))); }
inline Dev inv(const Dev& x) {
  if (x.lo <= 0 && x.hi >= 0) { Dev r; r.lo = -INFINITY; r.hi = INFINITY; for (int i = 0; i < 3; i++) r.dl[i] = -INFINITY, r.dh[i] = r.e[i] = INFINITY; return r; }
  double m = std::min(std::fabs(x.lo), std::fabs(x.hi)), M = x.top(); return smooth(x, 1 / x.hi, 1 / x.lo, -1 / (m * m), -1 / (M * M), 2 / (m * m * m));
}
// The length of (x, y): as one operation, since taken apart into squares and a root its bounds are many times too wide near nought.
inline Dev norm(const Dev& x, const Dev& y) {
  Dev r; auto near = [](const Dev& a) { return a.lo <= 0 && a.hi >= 0 ? 0. : std::min(std::fabs(a.lo), std::fabs(a.hi)); }; r.lo = std::hypot(near(x), near(y)); r.hi = std::hypot(x.top(), y.top());
  for (int i = 0; i < 3; i++) { double D = std::hypot(std::max(-x.dl[i], x.dh[i]), std::max(-y.dl[i], y.dh[i])); r.dh[i] = D; r.dl[i] = -D; r.e[i] = std::hypot(x.e[i], y.e[i]) + (D > 0 ? std::min(D / 2, D * D / (8 * r.lo)) : 0); }  // it is convex and never steeper than 1
  return tidy(r);
}
inline Jet norm(Jet x, Jet y) { return sqrt(x * x + y * y); }
inline double norm(double x, double y) { return std::sqrt(x * x + y * y); }

inline Dev floor(const Dev& x) { Dev r; r.lo = std::floor(x.lo); r.hi = std::floor(x.hi); for (int i = 0; i < 3; i++) r.dl[i] = std::floor(x.dl[i]), r.dh[i] = std::ceil(x.dh[i]), r.e[i] = r.hi > r.lo ? 1 : 0; return tidy(r); }

// Gradient noise as one operation with stated bounds, as an engine has it.
inline double nhash(int64_t i, int64_t j) { uint64_t h = uint64_t(i) * 0x9E3779B97F4A7C15ull ^ uint64_t(j) * 0xC2B2AE3D27D4EB4Full; h ^= h >> 29; h *= 0xBF58476D1CE4E5B9ull; h ^= h >> 32; return double(h & 0xffffff) / 0xffffff * 2 * M_PI; }
template <class T> inline double val(T x);
template <> inline double val(double x) { return x; }
template <> inline double val(Jet x) { return x.v; }
template <class T> T noise(T x, T y) {
  double fx = std::floor(val(x)), fy = std::floor(val(y)); T p = x - T(fx), q = y - T(fy);
  auto ease = [](T s) { return s * s * s * (s * (s * T(6) - T(15)) + T(10)); }; T a = ease(p), b = ease(q);
  auto g = [&](int i, int j) { double h = nhash(int64_t(fx) + i, int64_t(fy) + j); return (p - T(i)) * T(std::cos(h)) + (q - T(j)) * T(std::sin(h)); };
  T l = g(0, 0) + (g(1, 0) - g(0, 0)) * a, m = g(0, 1) + (g(1, 1) - g(0, 1)) * a; return l + (m - l) * b;
}
template <> inline Dev noise(Dev x, Dev y) {
  Dev r; r.lo = -.71; r.hi = .71;
  for (int i = 0; i < 3; i++) { double D = std::hypot(std::max(-x.dl[i], x.dh[i]), std::max(-y.dl[i], y.dh[i])); r.dh[i] = 1.9 * D; r.dl[i] = -r.dh[i]; r.e[i] = 1.9 * std::hypot(x.e[i], y.e[i]) + 9 * D * D / 8; }
  return tidy(r);
}

struct Cam {
  V3 eye, f, r, u; double tan2 = .688;  // tan2: the picture's height at distance 1
  Cam() = default;
  Cam(V3 e, V3 at, double fov) : eye(e) { f = unit(at - e); r = unit(cross(f, {0, 0, 1})); u = cross(r, f); tan2 = 2 * std::tan(fov * M_PI / 360); }
};

struct Surface {
  std::string name; double ru = 1, rv = 1; bool cu = false, cv = false;  // the range in cells of level 0, by 16; whether it closes
  double finest = 0, rough = 0;                                          // the author's words, in units of (u, v) and in world units per world unit
  double au = 1000, av = 1000;                                           // the grid a careful author would state
  V3 lo{-1e9, -1e9, -1e9};
  virtual ~Surface() = default;
  virtual V3 at(double u, double v, double w, double t) const = 0;
  virtual V3 jet(double u, double v, double w, double t, V3& pu, V3& pv) const = 0;
  virtual void dev(double u0, double u1, double v0, double v1, double h, double t, V3 e[3]) const = 0;
  virtual Cam cam(int path, double s) const = 0;  // s in 0..1 along a path; path 0 a flight, path 1 a zoom
  virtual double time(int path, double s) const { return 0; }
  V3 normal(double u, double v, double w, double t, V3& p) const {
    V3 a, b; p = jet(u, v, w, t, a, b); V3 n = cross(a, b); double l = len(n);
    if (l < 1e-9 * (dot(a, a) + dot(b, b))) { double e = 1e-5; V3 q; jet(u + (u < ru / 2 ? e : -e), v + (v < rv / 2 ? e : -e), w, t, a, b); n = cross(a, b); l = len(n); (void)q; }
    return n * (1 / l);
  }
};

template <class F> struct Formula : Surface {
  V3 at(double u, double v, double w, double t) const override { double o[3]; self().f(u, v, w, t, o); return {o[0], o[1], o[2]}; }
  V3 jet(double u, double v, double w, double t, V3& pu, V3& pv) const override {
    Jet o[3]; self().f(Jet(u, 1, 0), Jet(v, 0, 1), w, t, o); pu = {o[0].a, o[1].a, o[2].a}; pv = {o[0].b, o[1].b, o[2].b}; return {o[0].v, o[1].v, o[2].v};
  }
  void dev(double u0, double u1, double v0, double v1, double h, double t, V3 e[3]) const override {
    Dev u, v, o[3]; u.lo = u0 - h / 2; u.hi = u1 + h / 2; v.lo = v0 - h / 2; v.hi = v1 + h / 2;
    u.dl[0] = u.dh[0] = u.dl[2] = u.dh[2] = h; v.dl[1] = v.dh[1] = v.dl[2] = v.dh[2] = h; self().f(u, v, 0., t, o);
    for (int i = 0; i < 3; i++) e[i] = {o[0].e[i], o[1].e[i], o[2].e[i]};
  }
  const F& self() const { return static_cast<const F&>(*this); }
};

// Sine and cosine that a compiler turns into lanes; good to about 1e-15 for the angles met here.
#pragma omp declare simd
inline void sincos_lanes(double q, double& s, double& c) {
  double n = std::floor(q * (2 / M_PI) + .5), r = (q - n * 1.5707963267341256) - n * 6.077100506506192e-11, z = r * r; int k = int(n);
  double a = r + r * z * (-1.6666666666666632e-1 + z * (8.333333333322118e-3 + z * (-1.984126982958954e-4 + z * (2.7557313621385722e-6 + z * (-2.5050747762857807e-8 + z * 1.5896230157654656e-10)))));
  double b = 1 - .5 * z + z * z * (4.16666666666666e-2 + z * (-1.388888888887411e-3 + z * (2.480158728885e-5 + z * (-2.7557314351390663e-7 + z * (2.087570084197473e-9 - z * 1.1358536521387682e-11)))));
  double x = k & 1 ? b : a, y = k & 1 ? a : b; s = k & 2 ? -x : x; c = (k + 1) & 2 ? -y : y;
}
// A sum of waves that move points sideways too. A wave fades as its length falls under about two cells of width w, if w is given.
struct Sea : Formula<Sea> {
  std::vector<double> a, k, om, ph, cx, cy; double Sx = 160, Sy = 130, ox = -80, oy = -10; int view = 0; double eyeh = 0;
  static double fade(double lam, double w) { double s = std::clamp((lam / w - 1.6) / 1.6, 0., 1.); return s * s * (3 - 2 * s); }
  template <class T> void f(T u, T v, double, double t, T* o) const {
    T x = u * T(Sx) + T(ox), y = v * T(Sy) + T(oy); o[0] = x; o[1] = y; o[2] = T(0.);
    for (size_t i = 0; i < a.size(); i++) {
      T q = x * T(k[i] * cx[i]) + y * T(k[i] * cy[i]) + T(ph[i] - om[i] * t), s = sin(q), c = cos(q);
      o[0] = o[0] - s * T(cx[i] * a[i]); o[1] = o[1] - s * T(cy[i] * a[i]); o[2] = o[2] + c * T(a[i]);
    }
  }
  V3 at(double u, double v, double w, double t) const override { V3 a, b; return jet(u, v, w, t, a, b); }
  V3 jet(double u, double v, double w, double t, V3& pu, V3& pv) const override {
    const double x = u * Sx + ox, y = v * Sy + oy, ww = w * Sx; double X = 0, Y = 0, Z = 0, xx = 0, xy = 0, yy = 0, zx = 0, zy = 0; const int n = int(a.size());
    const double *A = a.data(), *K = k.data(), *O = om.data(), *H = ph.data(), *CX = cx.data(), *CY = cy.data();
#pragma omp simd reduction(+ : X, Y, Z, xx, xy, yy, zx, zy)
    for (int i = 0; i < n; i++) {
      double q = K[i] * (CX[i] * x + CY[i] * y) - O[i] * t + H[i], s, c; sincos_lanes(q, s, c);
      double z = 2 * M_PI - 1.6 * K[i] * ww, z2 = 1.6 * K[i] * ww; z = z > z2 ? 1 : z < 0 ? 0 : z / (z2 + 1e-300); double g = A[i] * z * z * (3 - 2 * z), gk = g * K[i];
      X += CX[i] * g * s; Y += CY[i] * g * s; Z += g * c; xx += CX[i] * CX[i] * gk * c; xy += CX[i] * CY[i] * gk * c; yy += CY[i] * CY[i] * gk * c; zx += CX[i] * gk * s; zy += CY[i] * gk * s;
    }
    pu = V3{1 - xx, -xy, -zx} * Sx; pv = V3{-xy, 1 - yy, -zy} * Sy; return {x - X, y - Y, Z};
  }
  Cam cam(int path, double s) const override {
    if (view == 0) {  // the workload's own camera, moved sideways and forward at 2 m/s for two seconds, or zoomed
      double el = 11 * M_PI / 180; V3 at{0, 40, 0}, e = at + V3{0, -52 * std::cos(el), 52 * std::sin(el)}, m{3 * s, 2.5 * s, .4 * s};
      return path == 1 ? Cam(e, at, 38 * std::pow(.3, s)) : Cam(e + m, at + m, 38);
    }
    if (view == 2) return Cam({2 * s, 6 + 1.5 * s, 60}, {2 * s, 40 + 1.5 * s, 0}, path == 1 ? 38 * std::pow(.3, s) : 38);  // from above
    V3 e{1.5 * s, 4 * s, eyeh + .3 * s}; return Cam(e, e + V3{0, 1, -.06}, path == 1 ? 38 * std::pow(.3, s) : 38);  // to the horizon
  }
};
inline std::unique_ptr<Sea> storm() {
// numpy's default_rng(5), as perf/workloads/sea/scene.py draws them
  static const double way[24] = {-0.4009657126267237,-0.66217949781407248,-0.12418081104762427,0.21022261903276074,0.56802326624482136,0.054853199660904094,-0.27632366026811622,-0.39239017767213918,0.37437288536729557,0.81739152147928873,0.13638438792236088,-0.61666433201538584,-0.47913260271804436,0.80000954449955575,0.1014412202543042,-0.86606742121979241,-0.041848096408512905,-0.58161298672237427,-0.31464404703077725,-0.24400291163842872,-0.35665668581612181,0.27668923517664473,-0.031542985962644578,-0.29471562901630238},
                      phase[24] = {4.2652600273741719,5.4641557946167216,1.4275603380105031,5.6234149435207117,5.477387539192824,0.11628812696892352,4.4430721628774741,0.0075340129252839108,3.1611257036770128,2.7422690876630993,1.2764278107994669,2.0406398079348063,5.0630322788498336,1.9873191089001983,0.93596230459073049,4.386655299198992,2.8168569527751628,5.0173400032484814,1.4790433518827566,2.0082476291188378,5.0232434236251073,3.1843879124388974,3.1800978089274659,1.4832991263260229};
  auto s = std::make_unique<Sea>(); s->name = "storm";
  for (int i = 0; i < 24; i++) { double l = 60 * std::pow(.8, i), k = 2 * M_PI / l; s->k.push_back(k); s->a.push_back(.11 / k); s->om.push_back(std::sqrt(9.81 * k)); s->ph.push_back(phase[i]); s->cx.push_back(std::cos(way[i])); s->cy.push_back(std::sin(way[i])); }
  s->rv = 1; s->finest = .355 / 160; s->rough = .06; s->au = 1500; s->av = 1270; return s;
}
inline std::unique_ptr<Sea> wind_sea(int n = 96) {  // the same slope in every octave of lengths from 150 m to 8 cm: detail at all sizes
  auto s = std::make_unique<Sea>(); std::mt19937 g(9); std::uniform_real_distribution<double> p(0, 6.28); std::normal_distribution<double> w(0, .6); s->name = "wind";
  for (int i = 0; i < n; i++) { double l = 150 * std::pow(.08 / 150, i / (n - 1.)), k = 2 * M_PI / l, d = w(g); s->k.push_back(k); s->a.push_back(std::sqrt(2 * .04 / n) / k); s->om.push_back(std::sqrt(9.81 * k)); s->ph.push_back(p(g)); s->cx.push_back(std::cos(d)); s->cy.push_back(std::sin(d)); }
  s->rough = .03; s->finest = .08 / 160; return s;
}
inline void to_horizon(Sea& s) { double w = s.finest * s.Sx; s.name += "-horizon"; s.Sx = s.Sy = 40000; s.ox = s.oy = -20000; s.view = 1; s.finest = w / s.Sx; s.rv = 1; s.eyeh = s.at(.5, .5, 0, 0).z + 3; s.au = s.av = 0; }

struct Ripple : Formula<Ripple> {
  double R; Ripple(double r) : R(r) { name = "ripple"; finest = 2 * M_PI / (2 * R); au = av = 1000; }
  template <class T> void f(T u, T v, double, double, T* o) const { T x = u * T(2 * R) - T(R), y = v * T(2 * R) - T(R), r = norm(x, y) + T(1e-9); o[0] = x; o[1] = y; o[2] = T(6.) * sin(r) * inv(r); }
  Cam cam(int p, double s) const override { V3 m{4 * s, 3 * s, 0}; return Cam(V3{8, -45, 16} + m, m, p == 1 ? 38 * std::pow(.3, s) : 38); }
};
struct Crease : Formula<Crease> {
  Crease() { name = "crease"; finest = .004 / 20; au = av = 1000; }
  template <class T> void f(T u, T v, double, double, T* o) const { T x = u * T(20.) - T(10.), y = v * T(20.) - T(10.), d = x * T(.8) + y * T(.6) - T(.3); o[0] = x; o[1] = y; o[2] = T(.8) * norm(d, T(.004)) + T(.15) * sin(x * T(.7)); }
  Cam cam(int p, double s) const override { V3 m{.8 * s, .6 * s, 0}; return Cam(V3{2, -13, 6} + m, V3{0, 0, .8} + m, p == 1 ? 38 * std::pow(.3, s) : 38); }
};
struct Sphere : Formula<Sphere> {
  Sphere() { name = "sphere"; ru = 2; rv = 1; cu = true; finest = 0; au = 200; av = 100; }
  template <class T> void f(T u, T v, double, double, T* o) const { T p = u * T(M_PI), q = v * T(M_PI); o[0] = cos(p) * sin(q); o[1] = sin(p) * sin(q); o[2] = neg_(cos(q)); }
  static double neg_(double x) { return -x; } static Jet neg_(Jet x) { return Jet(0) - x; } static Dev neg_(Dev x) { return neg(x); }
  Cam cam(int p, double s) const override { double a = .5 * s; return Cam({3.6 * std::sin(a), -3.6 * std::cos(a), 1.4}, {0, 0, 0}, p == 1 ? 38 * std::pow(.3, s) : 38); }
};
struct Torus : Formula<Torus> {
  Torus() { name = "torus"; ru = 4; rv = 1; cu = cv = true; au = 200; av = 100; }
  template <class T> void f(T u, T v, double, double, T* o) const { T p = u * T(M_PI / 2), q = v * T(2 * M_PI), r = T(2.) + cos(q) * T(.7); o[0] = cos(p) * r; o[1] = sin(p) * r; o[2] = sin(q) * T(.7); }
  Cam cam(int p, double s) const override { double a = .5 * s; return Cam({7 * std::sin(a), -7 * std::cos(a), 4}, {0, 0, 0}, p == 1 ? 38 * std::pow(.3, s) : 38); }
};
struct Jump : Formula<Jump> {
  Jump() { name = "jump"; au = av = 1000; }
  template <class T> void f(T u, T v, double, double, T* o) const { T x = u * T(20.) - T(10.), y = v * T(20.) - T(10.); o[0] = x; o[1] = y; o[2] = floor(x * T(.31) + y * T(.17)) * T(.5) + sin(x * T(.9)) * T(.2); }
  Cam cam(int p, double s) const override { V3 m{.8 * s, .6 * s, 0}; return Cam(V3{2, -17, 9} + m, m, p == 1 ? 38 * std::pow(.3, s) : 38); }
};
struct Plane : Formula<Plane> {
  Plane() { name = "plane"; au = av = 1; }
  template <class T> void f(T u, T v, double, double, T* o) const { o[0] = u * T(20.) - T(10.); o[1] = v * T(20.) - T(10.); o[2] = u * T(3.) - v * T(1.5); }
  Cam cam(int p, double s) const override { V3 m{.8 * s, .6 * s, 0}; return Cam(V3{2, -17, 9} + m, m, p == 1 ? 38 * std::pow(.3, s) : 38); }
};
struct Morph : Formula<Morph> {  // a flat sheet with a ripple of growing height that bends into a tube
  Morph() { name = "morph"; ru = 2; rv = 1; au = 400; av = 200; }
  template <class T> void f(T u, T v, double, double t, T* o) const {
    double b = t * t * (3 - 2 * t), k = std::max(3.0 * b, 1e-4); T x = u * T(2.) - T(2.), y = v * T(4.) - T(2.), p = x * T(k), z = sin(y * T(7.) + x * T(3.)) * T(.12 * b);
    T r = T(1 / k) + z; o[0] = sin(p) * r; o[1] = y; o[2] = T(1 / k) - cos(p) * r;
  }
  Cam cam(int, double) const override { return Cam({3, -7, 4}, {0, 0, .3}, 38); }
  double time(int, double s) const override { return s; }
};
struct Rock : Formula<Rock> {  // noise in nine octaves, each half as high: detail at all sizes, and nowhere the same
  Rock() { name = "rock"; rough = .3; finest = 1 / 512. / 200 * 20; au = av = 2000; }
  template <class T> void f(T u, T v, double, double, T* o) const {
    T x = u * T(200.) - T(100.), y = v * T(200.) - T(100.), z = T(0.); double A = 9, F = 1 / 30.; for (int i = 0; i < 9; i++) { z = z + noise(x * T(F) + T(17. * i), y * T(F) + T(3. * i)) * T(A); A *= .5; F *= 2; }
    o[0] = x; o[1] = y; o[2] = z;
  }
  Cam cam(int p, double s) const override { V3 m{3 * s, 3 * s, 0}; return Cam(V3{0, -45, 14} + m, V3{0, 0, 0} + m, p == 1 ? 38 * std::pow(.3, s) : 38); }
};
inline std::unique_ptr<Surface> make(const std::string& n) {
  if (n == "storm") return storm();
  if (n == "storm-above") { auto s = storm(); s->view = 2; s->name = n; return s; }
  if (n == "storm-horizon") { auto s = storm(); to_horizon(*s); return s; }
  if (n == "wind") return wind_sea();
  if (n == "wind-horizon") { auto s = wind_sea(); to_horizon(*s); return s; }
  if (n == "ripple") return std::make_unique<Ripple>(200); if (n == "ripple-wide") { auto s = std::make_unique<Ripple>(2000); s->name = n; s->au = s->av = 10000; return s; }
  if (n == "crease") return std::make_unique<Crease>(); if (n == "sphere") return std::make_unique<Sphere>(); if (n == "torus") return std::make_unique<Torus>();
  if (n == "jump") return std::make_unique<Jump>(); if (n == "plane") return std::make_unique<Plane>(); if (n == "morph") return std::make_unique<Morph>(); if (n == "rock") return std::make_unique<Rock>();
  fprintf(stderr, "no surface %s\n", n.c_str()); exit(2);
}
