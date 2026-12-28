// The light that arrives on a flat sheet: scenes from scenes.txt, casters with formulas, visibility by many samples.
// Light as docs/doperpowers/specs/2026-12-24-3d-light-definition.md has it: rectangle, ball, sun, sky with half of its mean sent
// to the fill, fill with a reach of 1.2 m. Matte part alone. A place's samples are the same everywhere (Sobol's points), so that
// what differs between two places is light and not grain, unless a place is given a turn of its own.
#pragma once
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

struct V3 { double x = 0, y = 0, z = 0; };
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline double len(V3 a) { return std::sqrt(dot(a, a)); }
inline V3 unit(V3 a) { return a * (1 / len(a)); }

inline int kThreads = 16;
inline void each(int64_t n, int64_t grain, const std::function<void(int64_t)>& f) {
  std::atomic<int64_t> next{0};
  std::vector<std::thread> all;
  for (int t = 0; t < kThreads; ++t)
    all.emplace_back([&] { for (int64_t a; (a = next.fetch_add(grain)) < n;) for (int64_t i = a; i < std::min(n, a + grain); ++i) f(i); });
  for (auto& t : all) t.join();
}

constexpr int kMost = 1024;
struct Points { double a[kMost], b[kMost], c[kMost], d[kMost]; };
inline Points sobol() {
  uint32_t v[4][32];
  const int s[4] = {0, 1, 2, 3}, poly[4] = {0, 0, 1, 1};
  const uint32_t m[4][3] = {{1, 1, 1}, {1, 0, 0}, {1, 3, 0}, {1, 3, 1}};
  for (int i = 0; i < 32; ++i) v[0][i] = 1u << (31 - i);
  for (int k = 1; k < 4; ++k) {
    for (int i = 0; i < 32; ++i) {
      if (i < s[k]) { v[k][i] = m[k][i] << (31 - i); continue; }
      v[k][i] = v[k][i - s[k]] ^ (v[k][i - s[k]] >> s[k]);
      for (int j = 1; j < s[k]; ++j) if (poly[k] >> (s[k] - 1 - j) & 1) v[k][i] ^= v[k][i - j];
    }
  }
  Points p;
  const uint32_t shift[4] = {0x5bd1e995u, 0x9e3779b9u, 0x7f4a7c15u, 0x3c6ef372u};
  for (int n = 0; n < kMost; ++n) {
    uint32_t x[4] = {};
    for (int k = 0; k < 4; ++k) for (int i = 0; i < 32; ++i) if (n >> i & 1) x[k] ^= v[k][i];
    double* o[4] = {p.a, p.b, p.c, p.d};
    for (int k = 0; k < 4; ++k) o[k][n] = ((x[k] ^ shift[k]) + .5) / 4294967296.0;
  }
  return p;
}
inline const Points kPoints = sobol();
inline uint64_t mixed(uint64_t x) { x ^= x >> 30; x *= 0xbf58476d1ce4e5b9ull; x ^= x >> 27; x *= 0x94d049bb133111ebull; return x ^ x >> 31; }
inline double part(uint64_t x) { return double(x >> 11) / 9007199254740992.0; }

struct Rays { double ox[kMost], oy[kMost], oz[kMost], dx[kMost], dy[kMost], dz[kMost], most[kMost], t[kMost], w[kMost], lx[kMost], ly[kMost], lz[kMost]; };
constexpr double kFar = 1e30;

struct Caster {
  enum Kind { Capsule, Box, Plate } kind;
  V3 p, q;            // capsule's ends, a box's corners, a plate's middle in p
  double r = 0;
  V3 a, b;            // a plate's sides, unit
  double w = 0, h = 0, k[3] = {};
  std::string pattern;
  void hit(Rays& R, int n) const {
    if (kind == Capsule) {
      const V3 ba = q - p;
      const double baba = dot(ba, ba), rr = r * r;
      for (int i = 0; i < n; ++i) {
        const double oax = R.ox[i] - p.x, oay = R.oy[i] - p.y, oaz = R.oz[i] - p.z;
        const double bard = ba.x * R.dx[i] + ba.y * R.dy[i] + ba.z * R.dz[i], baoa = ba.x * oax + ba.y * oay + ba.z * oaz;
        const double rdoa = oax * R.dx[i] + oay * R.dy[i] + oaz * R.dz[i], oaoa = oax * oax + oay * oay + oaz * oaz;
        const double A = baba - bard * bard, B = baba * rdoa - baoa * bard, C = baba * oaoa - baoa * baoa - rr * baba, H = B * B - A * C;
        const double t0 = (-B - std::sqrt(std::max(H, 0.0))) / std::max(A, 1e-300), y = baoa + t0 * bard;
        const bool body = H >= 0 && y > 0 && y < baba;
        const double over = y <= 0 ? 0.0 : 1.0;
        const double cx = oax - over * ba.x, cy = oay - over * ba.y, cz = oaz - over * ba.z;
        const double b2 = cx * R.dx[i] + cy * R.dy[i] + cz * R.dz[i], c2 = cx * cx + cy * cy + cz * cz - rr, h2 = b2 * b2 - c2;
        const double t1 = -b2 - std::sqrt(std::max(h2, 0.0));
        const double f = std::min(std::max(baoa / std::max(baba, 1e-300), 0.0), 1.0);
        const double ix = oax - f * ba.x, iy = oay - f * ba.y, iz = oaz - f * ba.z;
        const bool in = ix * ix + iy * iy + iz * iz < rr;
        double t = body ? t0 : h2 > 0 ? t1 : kFar;
        t = in ? 0.0 : t > 0 ? t : kFar;
        t = t < R.most[i] ? t : kFar;
        R.t[i] = std::min(R.t[i], t);
      }
    } else if (kind == Box) {
      for (int i = 0; i < n; ++i) {
        const double ix = 1 / (R.dx[i] + 1e-300), iy = 1 / (R.dy[i] + 1e-300), iz = 1 / (R.dz[i] + 1e-300);
        const double x0 = (p.x - R.ox[i]) * ix, x1 = (q.x - R.ox[i]) * ix, y0 = (p.y - R.oy[i]) * iy, y1 = (q.y - R.oy[i]) * iy;
        const double z0 = (p.z - R.oz[i]) * iz, z1 = (q.z - R.oz[i]) * iz;
        const double lo = std::max(std::max(std::min(x0, x1), std::min(y0, y1)), std::min(z0, z1));
        const double hi = std::min(std::min(std::max(x0, x1), std::max(y0, y1)), std::max(z0, z1));
        const double t = hi > std::max(lo, 0.0) ? std::max(lo, 0.0) : kFar;
        R.t[i] = std::min(R.t[i], t < R.most[i] ? t : kFar);
      }
    } else {
      const V3 n0 = cross(a, b);
      for (int i = 0; i < n; ++i) {
        const V3 o{R.ox[i], R.oy[i], R.oz[i]}, d{R.dx[i], R.dy[i], R.dz[i]};
        const double t = dot(p - o, n0) / dot(d, n0);
        if (!(t > 0) || t >= R.most[i] || t >= R.t[i]) continue;
        const V3 at = o + d * t - p;
        if (stands(dot(at, a), dot(at, b))) R.t[i] = t;
      }
    }
  }
  bool stands(double x, double y) const {
    if (std::abs(x) > w / 2 || std::abs(y) > h / 2) return false;
    const auto fract = [](double v) { return v - std::floor(v); };
    if (pattern == "net") {
      const double c = std::cos(k[2] * M_PI / 180), s = std::sin(k[2] * M_PI / 180);
      return fract((c * x + s * y) / k[0]) * k[0] < k[1] || fract((c * y - s * x) / k[0]) * k[0] < k[1];
    }
    if (pattern == "slats") return fract(y / k[0]) * k[0] < k[1];
    if (pattern == "holes") {
      const int64_t i = int64_t(std::floor(x / k[0])), j = int64_t(std::floor(y / k[0]));
      const uint64_t m = mixed(uint64_t(i * 73856093 ^ j * 19349663) + 11);
      const double cx = (i + .2 + .6 * part(m)) * k[0], cy = (j + .2 + .6 * part(mixed(m))) * k[0];
      return std::hypot(x - cx, y - cy) > k[1];
    }
    if (pattern == "star") {
      const double turn = fract(std::atan2(y, x) / (2 * M_PI) * k[0]);
      return std::hypot(x, y) < k[1] + (k[2] - k[1]) * (1 - std::abs(2 * turn - 1));
    }
    return true;
  }
};
inline double apart(V3 p1, V3 q1, V3 p2, V3 q2, double& s) {  // between two segments; s along the first
  const V3 d1 = q1 - p1, d2 = q2 - p2, r = p1 - p2;
  const double a = dot(d1, d1), e = dot(d2, d2), f = dot(d2, r), c = dot(d1, r), b = dot(d1, d2), D = a * e - b * b;
  if (e < 1e-10) return s = std::clamp(-c / a, 0., 1.), len(p1 + d1 * s - p2);  // a point
  s = D > 1e-12 ? std::clamp((b * f - c * e) / D, 0., 1.) : 0;
  double t = e > 1e-14 ? (b * s + f) / e : 0;
  if (t < 0) t = 0, s = std::clamp(-c / a, 0., 1.);
  else if (t > 1) t = 1, s = std::clamp((b - c) / a, 0., 1.);
  return len(p1 + d1 * s - (p2 + d2 * t));
}

struct Lamp {
  enum Kind { Rect, Ball, Sun, Round } kind;
  V3 at, a, b;                      // middle; a rectangle's sides; a sun's direction in `at`
  double r = 0, level = 1, k = 1;   // k: what makes the white sheet show `level`
  double over = 0, horizon = 0, ground = 0, sent = 0, fill = 0;
  float colour[3] = {1, 1, 1};
};
struct Seen { double e = 0, v = 0; double narrow = kFar; int hits = 0, asked = 0; };  // light unshadowed and as it is; the narrowest edge met

struct Scene {
  std::string name;
  V3 eye, look;
  double fov = 25, roll = 0;
  V3 at, U, V, N;
  double w = 2, h = 1;
  std::string cover = "full";
  std::vector<Lamp> lamps;
  std::vector<Caster> casters;
  V3 moveCamera, moveCasters;
  std::map<int, V3> moveLamp;
  int W = 1920, H = 1080;
  V3 fwd, right, up;
  double focal = 1;

  void settle() {
    fwd = unit(look - eye);
    right = unit(cross(fwd, {0, 0, 1}));
    up = cross(right, fwd);
    const double c = std::cos(roll * M_PI / 180), s = std::sin(roll * M_PI / 180);
    const V3 r2 = right * c + up * s, u2 = up * c - right * s;
    right = r2, up = u2;
    focal = H / 2. / std::tan(fov * M_PI / 360);
    N = unit(cross(U, V));
    if (dot(N, eye - at) < 0) N = N * -1;
  }
  bool place(double px, double py, double& u, double& v) const {
    const V3 d = fwd * focal + right * (px - W / 2.) - up * (py - H / 2.);
    const double t = dot(at - eye, N) / dot(d, N);
    if (!(t > 0)) return false;
    const V3 p = eye + d * t - at;
    u = dot(p, U), v = dot(p, V);
    return true;
  }
  V3 world(double u, double v) const { return at + U * u + V * v; }
  bool drawn(double u, double v) const {
    if (std::abs(u) > w / 2 || std::abs(v) > h / 2) return false;
    if (cover == "full") return true;
    const auto seg = [](double x, double y, double ax, double ay, double bx, double by) {
      const double dx = bx - ax, dy = by - ay, t = std::clamp(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0., 1.);
      return std::hypot(x - ax - t * dx, y - ay - t * dy);
    };
    // Figures side by side, .56 apart; feet at the height -.55.
    const double x = u - .56 * std::round(u / .56), y = v;
    if (cover == "strokes") {
      const double e = std::abs(std::hypot(x, y - .3) - .14), g = std::abs(std::hypot(x / .16, y / .22) - 1) * .18;
      return e < .001 || g < .001 || seg(x, y, 0, .2, 0, -.5) < .001 || seg(x, y, -.2, -.1, .2, .1) < .001 || std::abs(x - .1 * std::sin(12 * y)) < .0008;
    }
    const bool body = std::hypot(x, y - .32) < .13 || std::hypot(x / .17, (y - .02) / .24) < 1 || seg(x, y, -.12, .12, -.24, -.12) < .03 || seg(x, y, .12, .12, .24, .3) < .03 ||
                      seg(x, y, -.08, -.1, -.1, -.52) < .045 || seg(x, y, .08, -.1, .1, -.52) < .045 || seg(x, y, 0, .4, .14, .52) < .0012 || seg(x, y, -.02, .4, -.12, .53) < .0012 ||
                      (y > -.55 && y < -.5 && std::abs(std::abs(x) - .1) < .07);
    const bool hole = std::hypot(x + .05, y - .34) < .02 || std::hypot(x - .05, y - .34) < .02 || seg(x, y, -.05, .26, .05, .26) < .006 ||
                      (std::hypot(x / .12, (y - .02) / .18) < 1 && std::hypot(std::remainder(x, .05), std::remainder(y, .05)) < .014);
    return body && !hole;
  }

  // The light of one lamp over the parallelogram du by dv about p, n samples; `turn` 0: everybody's own points.
  Seen light(const Lamp& L, V3 p, V3 du, V3 dv, int n, uint64_t turn = 0) const {
    static thread_local Rays R;
    const Points& Q = kPoints;
    double ta = 0, tb = 0, tc = 0, td = 0;
    if (turn) ta = part(mixed(turn)), tb = part(mixed(turn + 1)), tc = part(mixed(turn + 2)), td = part(mixed(turn + 3));
    const auto on = [](double x, double t) { x += t; return x >= 1 ? x - 1 : x; };
    double sum = 0;
    if (L.kind == Lamp::Rect) {
      const V3 z = unit(cross(L.a, L.b));
      for (int i = 0; i < n; ++i) {
        const double a = on(Q.a[i], ta) - .5, b = on(Q.b[i], tb) - .5, c = on(Q.c[i], tc) - .5, d = on(Q.d[i], td) - .5;
        const double ox = p.x + a * du.x + b * dv.x, oy = p.y + a * du.y + b * dv.y, oz = p.z + a * du.z + b * dv.z;
        const double lx = L.at.x + c * L.a.x + d * L.b.x - ox, ly = L.at.y + c * L.a.y + d * L.b.y - oy, lz = L.at.z + c * L.a.z + d * L.b.z - oz;
        const double r2 = lx * lx + ly * ly + lz * lz, r = std::sqrt(r2), q = 1 / r;
        R.ox[i] = ox, R.oy[i] = oy, R.oz[i] = oz, R.dx[i] = lx * q, R.dy[i] = ly * q, R.dz[i] = lz * q, R.most[i] = r;
        const double here = std::max(0., (lx * N.x + ly * N.y + lz * N.z) * q), there = std::max(0., -(lx * z.x + ly * z.y + lz * z.z) * q);
        R.w[i] = here * there / r2;
      }
    } else if (L.kind == Lamp::Ball || L.kind == Lamp::Sun) {
      const double wide = L.kind == Lamp::Sun ? std::sin(L.r) : 0;
      for (int i = 0; i < n; ++i) {
        const double a = on(Q.a[i], ta) - .5, b = on(Q.b[i], tb) - .5, c = on(Q.c[i], tc), d = on(Q.d[i], td) * 2 * M_PI;
        const double ox = p.x + a * du.x + b * dv.x, oy = p.y + a * du.y + b * dv.y, oz = p.z + a * du.z + b * dv.z;
        double x = L.at.x, y = L.at.y, z = L.at.z, r = 1, s = wide;
        if (L.kind == Lamp::Ball) x -= ox, y -= oy, z -= oz, r = std::sqrt(x * x + y * y + z * z), x /= r, y /= r, z /= r, s = L.r / r;
        const double sn = std::sqrt(c) * s, cs = std::sqrt(1 - sn * sn), ex = sn * std::cos(d), ey = sn * std::sin(d);
        // Two ways across the direction (Duff and others 2017).
        const double g = z >= 0 ? 1. : -1., A = -1 / (g + z), B = x * y * A;
        R.ox[i] = ox, R.oy[i] = oy, R.oz[i] = oz;
        R.dx[i] = x * cs + (1 + g * x * x * A) * ex + B * ey, R.dy[i] = y * cs + g * B * ex + (g + y * y * A) * ey, R.dz[i] = z * cs - g * x * ex - y * ey;
        R.most[i] = L.kind == Lamp::Sun ? kFar : r - L.r;
        R.w[i] = std::max(0., R.dx[i] * N.x + R.dy[i] * N.y + R.dz[i] * N.z) * (L.kind == Lamp::Sun ? 1 : s * s);
      }
    } else {
      for (int i = 0; i < n; ++i) {
        const double a = on(Q.a[i], ta) - .5, b = on(Q.b[i], tb) - .5, c = std::sqrt(on(Q.c[i], tc)), d = on(Q.d[i], td) * 2 * M_PI;
        const V3 o = p + du * a + dv * b, l = U * (c * std::cos(d)) + V * (c * std::sin(d)) + N * std::sqrt(1 - c * c);
        R.ox[i] = o.x, R.oy[i] = o.y, R.oz[i] = o.z, R.dx[i] = l.x, R.dy[i] = l.y, R.dz[i] = l.z, R.most[i] = kFar;
        const double g = l.z < 0 ? L.ground : L.horizon + (L.over - L.horizon) * l.z;
        R.w[i] = std::max(g - L.sent, 0.);
      }
    }
    for (int i = 0; i < n; ++i) sum += R.w[i], R.t[i] = kFar;
    Seen o;
    o.asked = n;
    const double most = len(du) + len(dv);
    bool any = false;
    V3 end = L.at;
    double radius = L.kind == Lamp::Rect ? .5 * std::hypot(len(L.a), len(L.b)) : L.r;
    if (L.kind == Lamp::Sun) end = p + L.at * 100, radius = 100 * std::tan(L.r);
    for (const Caster& c : casters) {
      if (L.kind != Lamp::Round && c.kind != Caster::Box) {
        double s;
        const V3 a = c.p, b = c.kind == Caster::Plate ? c.p : c.q;
        const double big = c.kind == Caster::Plate ? .5 * std::hypot(c.w, c.h) : c.r;
        const double way = apart(p, end, a, b, s);
        if (way > big + most + radius * std::min(1., s + (big + .02) / len(end - p))) continue;
      }
      c.hit(R, n), any = true;
    }
    if (L.kind == Lamp::Round) {
      double v = 0;
      for (int i = 0; i < n; ++i) v += (R.t[i] == kFar ? R.w[i] : 0) + L.fill * (R.t[i] < 1.2 ? R.t[i] / 2.4 : 1), o.hits += R.t[i] != kFar;
      o.e = sum / n + L.fill, o.v = v / n;
      return o;
    }
    o.e = o.v = sum / n;
    if (!any) return o;
    double v = 0;
    for (int i = 0; i < n; ++i) {
      if (R.t[i] == kFar) { v += R.w[i]; continue; }
      ++o.hits;
      // How wide the edge of what was met is on the sheet.
      const double wide = L.kind == Lamp::Sun ? 2 * std::tan(L.r) * R.t[i] : (L.kind == Lamp::Rect ? std::min(len(L.a), len(L.b)) : 2 * L.r) * R.t[i] / std::max(R.most[i] - R.t[i], 1e-9);
      o.narrow = std::min(o.narrow, wide);
    }
    o.v = v / n;
    return o;
  }

  void strengths(bool say) {
    for (auto& L : lamps) {
      const Seen s = [&] { Scene bare = *this; bare.casters.clear(); return bare.light(L, at, {}, {}, 1024); }();
      if (L.kind == Lamp::Round) { L.k = 1; continue; }
      L.k = L.level / s.e;
      const double E = L.level * M_PI / .9, cs = L.kind == Lamp::Sun ? dot(L.at, N) : dot(unit(L.at - at), N), d = len(L.at - at);
      if (say) printf("#   %s: %s %.4g\n", name.c_str(), L.kind == Lamp::Rect ? "rect Power" : L.kind == Lamp::Ball ? "ball Power" : "sun Illuminance",
                      L.kind == Lamp::Rect ? E * M_PI / s.e : L.kind == Lamp::Ball ? E * 4 * M_PI * d * d / cs : E / cs);
    }
  }
  // Frame f of what moves: "camera", "back" (the camera goes back over the distance where the ladder of cells takes its next
  // step, on a sheet that faces it everywhere in one frame) or "light" (lamps and casters).
  Scene moved(const std::string& what, double f) const {
    Scene s = *this;
    if (what == "camera") s.eye = s.eye + moveCamera * f, s.look = s.look + V3{moveCamera.x, 0, moveCamera.z} * f;
    if (what == "back") s.eye = s.look + (s.eye - s.look) * (1.36 + .003 * f);
    if (what == "light") {
      for (const auto& [i, d] : moveLamp) {
        Lamp& L = s.lamps[i];
        L.at = L.kind == Lamp::Sun ? unit(L.at + d * f) : L.at + d * f;
      }
      for (auto& c : s.casters) if (c.kind != Caster::Box) c.p = c.p + moveCasters * f, c.q = c.q + moveCasters * f;
    }
    s.settle();
    return s;
  }
};

inline std::vector<Scene> read(const std::string& path) {
  std::vector<Scene> all;
  std::ifstream in(path);
  std::string line;
  const auto v3 = [](std::istream& i) { V3 v; i >> v.x >> v.y >> v.z; return v; };
  const auto put = [](std::istream& i, Lamp& L) { i >> L.level >> L.colour[0] >> L.colour[1] >> L.colour[2]; };
  std::map<std::string, std::pair<std::vector<double>, double>> round;
  while (std::getline(in, line)) {
    line = line.substr(0, line.find('#'));
    std::istringstream i(line);
    std::string word;
    if (!(i >> word)) continue;
    if (word == "scene") { all.emplace_back(); i >> all.back().name; continue; }
    Scene& s = all.back();
    const auto round_lamp = [&]() -> Lamp& {
      for (auto& L : s.lamps) if (L.kind == Lamp::Round) return L;
      s.lamps.emplace_back(), s.lamps.back().kind = Lamp::Round;
      return s.lamps.back();
    };
    if (word == "camera") s.eye = v3(i), s.look = v3(i), i >> s.fov >> s.roll;
    else if (word == "sheet") s.at = v3(i), s.U = v3(i), s.V = v3(i), i >> s.w >> s.h >> s.cover;
    else if (word == "rect") {
      Lamp L; L.kind = Lamp::Rect, L.at = v3(i), L.a = v3(i), L.b = v3(i), put(i, L), s.lamps.push_back(L);
      if (dot(cross(L.a, L.b), s.at - L.at) < 0) std::swap(s.lamps.back().a, s.lamps.back().b);
    } else if (word == "ball") { Lamp L; L.kind = Lamp::Ball, L.at = v3(i), i >> L.r, put(i, L), s.lamps.push_back(L); }
    else if (word == "sun") { Lamp L; L.kind = Lamp::Sun, L.at = unit(v3(i)), i >> L.r, L.r *= M_PI / 360, put(i, L), s.lamps.push_back(L); }
    else if (word == "sky") {
      Lamp& L = round_lamp();
      double o, h, g; i >> o >> h >> g; put(i, L);
      const double m = ((o + h) / 2 + g) / 2, mean = (h + g) / 2, f = L.level / mean;  // on a sheet that stands: about the mean of its half
      L.over = o * f, L.horizon = h * f, L.ground = g * f, L.sent = .5 * m * f, L.fill += L.sent;
    } else if (word == "fill") { Lamp& L = round_lamp(); double l; i >> l; L.fill += l; float c[3]; i >> c[0] >> c[1] >> c[2]; if (L.over == 0) std::copy(c, c + 3, L.colour); }
    else if (word == "capsule") { Caster c{}; c.kind = Caster::Capsule, c.p = v3(i), c.q = v3(i), i >> c.r, s.casters.push_back(c); }
    else if (word == "sphere") { Caster c{}; c.kind = Caster::Capsule, c.p = c.q = v3(i), c.q.z += 1e-6, i >> c.r, s.casters.push_back(c); }
    else if (word == "box") { Caster c{}; c.kind = Caster::Box, c.p = v3(i), c.q = v3(i), s.casters.push_back(c); }
    else if (word == "plate") { Caster c{}; c.kind = Caster::Plate, c.p = v3(i), c.a = v3(i), c.b = v3(i), i >> c.w >> c.h >> c.pattern >> c.k[0] >> c.k[1] >> c.k[2], s.casters.push_back(c); }
    else if (word == "hand") {
      const V3 o = v3(i); double k; i >> k;
      const double f[][5] = {{-.035, .0, -.045, .095, .008}, {-.012, .0, -.014, .115, .008}, {.012, .0, .016, .108, .008}, {.034, .0, .046, .085, .007}, {-.04, -.045, -.085, .01, .009},
                             {-.03, -.01, -.022, -.06, .008}, {-.01, .0, -.008, -.065, .008}, {.01, .0, .008, -.065, .008}, {.03, -.01, .022, -.06, .008}, {-.02, -.02, -.015, -.06, .008}, {.02, -.02, .015, -.06, .008},
                             {.0, -.06, .0, -.2, .022}};
      for (const auto& c : f) { Caster x{}; x.kind = Caster::Capsule, x.p = o + V3{c[0], 0, c[1]} * k, x.q = o + V3{c[2], 0, c[3]} * k, x.r = c[4] * k, s.casters.push_back(x); }
    } else if (word == "move") {
      std::string what; i >> what;
      if (what == "camera") s.moveCamera = v3(i);
      else if (what == "casters") s.moveCasters = v3(i);
      else { int n; i >> n; s.moveLamp[n] = v3(i); }
    } else { std::cerr << "unknown word " << word << "\n"; std::exit(2); }
  }
  return all;
}

// The look "vivid" (Khronos PBR Neutral), whose lower part shows what it is given: a grey step in light is a step of the picture.
inline void look(const double* in, double* out) {
  double c[3] = {std::max(in[0], 0.), std::max(in[1], 0.), std::max(in[2], 0.)};
  const double x = std::min({c[0], c[1], c[2]}), off = x < .08 ? x - 6.25 * x * x : .04;
  for (double& v : c) v -= off;
  const double peak = std::max({c[0], c[1], c[2]});
  if (peak >= .76) {
    const double shown = 1 - .24 * .24 / (peak + .24 - .76), f = 1 - 1 / (.15 * (peak - shown) + 1);
    for (double& v : c) v = v * shown / peak * (1 - f) + shown * f;
  }
  for (int k = 0; k < 3; ++k) { const double v = std::clamp(c[k], 0., 1.); out[k] = 255 * (v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - .055); }
}
// Study 10's step: of 255, on a matte surface of a half. `x` is what the white sheet of .9 shows.
inline double step(double x) { const double v = std::clamp(x * .5 / .9, 0., 1.); return 255 * (v <= .0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - .055); }
inline void oklab(const double* codes, double* o) {
  double l[3];
  for (int k = 0; k < 3; ++k) { const double v = codes[k] / 255; l[k] = v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); }
  const double a = std::cbrt(.4122214708 * l[0] + .5363325363 * l[1] + .0514459929 * l[2]), b = std::cbrt(.2119034982 * l[0] + .6806995451 * l[1] + .1073969566 * l[2]),
               c = std::cbrt(.0883024619 * l[0] + .2817188376 * l[1] + .6299787005 * l[2]);
  o[0] = .2104542553 * a + .7936177850 * b - .0040720468 * c, o[1] = 1.9779984951 * a - 2.4285922050 * b + .4505937099 * c, o[2] = .0259040371 * a + .7827717662 * b - .8086757660 * c;
}
