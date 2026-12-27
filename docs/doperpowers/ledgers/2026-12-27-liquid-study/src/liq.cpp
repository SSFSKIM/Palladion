// The liquid study's program: one liquid on a dense grid, on the processor, to find out which rules hold before any of it goes to
// the card. c++ -O3 -march=native -fopenmp -std=c++20 liq.cpp -o liq
// ./liq SCENE OUTDIR key=value ...   writes numbers a frame to stdout and pictures to OUTDIR.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <map>
#include <string>
#include <vector>
#include <omp.h>
using std::vector;
struct V3 {
  double x = 0, y = 0, z = 0;
  double& operator[](int a) { return (&x)[a]; }
  double operator[](int a) const { return (&x)[a]; }
};
static V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V3 operator*(V3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
static V3 operator*(double s, V3 a) { return a * s; }
static V3& operator+=(V3& a, V3 b) { return a = a + b; }
static double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static double len(V3 a) { return std::sqrt(dot(a, a)); }
static V3 norm(V3 a) { const double l = len(a); return l > 1e-30 ? a * (1 / l) : V3{0, 0, 1}; }
static V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

std::map<std::string, double> o{{"h", .005}, {"cfl", 3}, {"T", 4}, {"fps", 24}, {"ppc", 8}, {"kept", 1}, {"sigma", 0}, {"nu", 0}, {"dens", 1}, {"pic", 1}, {"flip", 0}, {"slow", 0}, {"near", .35}, {"wide", 2},
                                {"tip", 20}, {"litres", 1}, {"img", 4}, {"W", 480}, {"tol", 1e-5}, {"maxit", 200}, {"cross", 1}, {"seed", 1}, {"tmax", .01}, {"fine", 2}, {"back", 1}, {"re", 1}, {"flat", 1}, {"wall", .003}};
static double O(const char* k) { return o.at(k); }

// ---- Things in the way -------------------------------------------------------------------------------------------------
struct Pose { V3 at; double tip = 0, c = 1, s = 0; Pose() {} Pose(V3 a, double t) : at(a), tip(t), c(std::cos(t)), s(std::sin(t)) {} };  // turned by `tip` about y, then moved
static V3 into(const Pose& p, V3 x) { x = x - p.at; const double c = p.c, s = p.s; return {c * x.x - s * x.z, x.y, s * x.x + c * x.z}; }
static V3 outof(const Pose& p, V3 x) { const double c = p.c, s = p.s; return {c * x.x + s * x.z + p.at.x, x.y + p.at.y, -s * x.x + c * x.z + p.at.z}; }
struct Thing {
  enum { Cup, Gutter, Ball, Block, Room } kind;
  double r = 0, H = 0, wall = 0;
  V3 size;
  Pose (*pose)(double) = nullptr;
  double lip = 0;
  double far(V3 y) const {  // in its own space
    switch (kind) {
      case Ball: return len(y) - r;
      case Block: { V3 q{std::abs(y.x) - size.x, std::abs(y.y) - size.y, std::abs(y.z) - size.z}; return len({std::max(q.x, 0.), std::max(q.y, 0.), std::max(q.z, 0.)}) + std::min(std::max({q.x, q.y, q.z}), 0.); }
      case Room: { V3 q{std::abs(y.x) - size.x, std::abs(y.y) - size.y, std::abs(y.z) - size.z}; return -(len({std::max(q.x, 0.), std::max(q.y, 0.), std::max(q.z, 0.)}) + std::min(std::max({q.x, q.y, q.z}), 0.)); }
      case Cup: {  // a round vessel: its floor's upper side at z = 0, its rim at H; a profile of two lines with a thickness
        const double R = std::hypot(y.x, y.y), z = y.z, w = wall / 2;
        const auto seg = [](double px, double py, double ax, double ay, double bx, double by) { const double dx = bx - ax, dy = by - ay, t = std::clamp(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy), 0., 1.); return std::hypot(px - ax - t * dx, py - ay - t * dy); };
        const double over = lip > 0 ? lip * std::pow(std::max(0., y.x / std::max(R, 1e-9)), 8) : 0;  // drawn out into a lip towards x
        const double top = r + w + over * std::clamp((z / H - .7) / .3, 0., 1.);
        return std::min(seg(R, z, 0, -w, r + w, -w), std::min(seg(R, z, r + w, -w, r + w, H * .7), seg(R, z, r + w, H * .7, r + w + over, H))) - w + 0 * top;
      }
      case Gutter: {  // half a pipe along x, open above
        const double R = std::hypot(y.y, y.z), w = wall / 2;
        double d;
        if (y.z <= 0) d = std::abs(R - (r + w)) - w;
        else d = std::hypot(std::abs(y.y) - (r + w), y.z) - w;
        const double e = std::abs(y.x) - size.x;
        return std::max(d, e);
      }
    }
    return 1;
  }
};
struct World {
  vector<Thing> things;
  double t = 0, dt = 0;
  vector<Pose> now, next;
  void at(double t0, double dt0) {
    t = t0, dt = dt0;
    now.clear(), next.clear();
    for (const Thing& q : things) now.push_back(q.pose ? q.pose(t) : Pose{}), next.push_back(q.pose ? q.pose(t + dt) : now.back());
  }
  double far(V3 x, int* which = nullptr) const {
    double d = 1e9;
    for (std::size_t i = 0; i < things.size(); ++i)
      if (const double e = things[i].far(into(next[i], x)); e < d) { d = e; if (which) *which = int(i); }
    return d;
  }
  V3 speed(V3 x, int i) const { return i < 0 || dt <= 0 ? V3{} : (x - outof(now[i], into(next[i], x))) * (1 / dt); }
  V3 slope(V3 x) const {
    const double e = 1e-5;
    return norm({far(x + V3{e, 0, 0}) - far(x - V3{e, 0, 0}), far(x + V3{0, e, 0}) - far(x - V3{0, e, 0}), far(x + V3{0, 0, e}) - far(x - V3{0, 0, e})});
  }
} world;

// ---- The grid ----------------------------------------------------------------------------------------------------------
static int nx, ny, nz;
static double h;
static V3 low;
struct Field {
  int nx = 0, ny = 0, nz = 0;
  V3 at0; double h = 0;
  vector<float> v;
  void make(int a, int b, int c, V3 o0, double hh, float x = 0) { nx = a, ny = b, nz = c, at0 = o0, h = hh, v.assign(std::size_t(a) * b * c, x); }
  std::size_t id(int i, int j, int k) const { return i + std::size_t(nx) * (j + std::size_t(ny) * k); }
  float& operator()(int i, int j, int k) { return v[id(i, j, k)]; }
  float operator()(int i, int j, int k) const { return v[id(i, j, k)]; }
  V3 place(int i, int j, int k) const { return at0 + V3{i * h, j * h, k * h}; }
  float held(int i, int j, int k) const { return v[id(std::clamp(i, 0, nx - 1), std::clamp(j, 0, ny - 1), std::clamp(k, 0, nz - 1))]; }
  double linear(V3 x) const {
    const V3 q = (x - at0) * (1 / h);
    const int i = int(std::floor(q.x)), j = int(std::floor(q.y)), k = int(std::floor(q.z));
    const double a = q.x - i, b = q.y - j, c = q.z - k;
    double s = 0;
    for (int n = 0; n < 8; ++n) s += held(i + (n & 1), j + (n >> 1 & 1), k + (n >> 2 & 1)) * ((n & 1) ? a : 1 - a) * ((n >> 1 & 1) ? b : 1 - b) * ((n >> 2 & 1) ? c : 1 - c);
    return s;
  }
  double cubic(V3 x) const {  // Catmull-Rom, held between the eight about it
    const V3 q = (x - at0) * (1 / h);
    const int i = int(std::floor(q.x)), j = int(std::floor(q.y)), k = int(std::floor(q.z));
    const auto w = [](double t, double* o) { o[0] = -.5 * t + t * t - .5 * t * t * t, o[1] = 1 - 2.5 * t * t + 1.5 * t * t * t, o[2] = .5 * t + 2 * t * t - 1.5 * t * t * t, o[3] = -.5 * t * t + .5 * t * t * t; };
    double a[4], b[4], c[4], s = 0;
    w(q.x - i, a), w(q.y - j, b), w(q.z - k, c);
    float lo = 1e30f, hi = -1e30f;
    for (int n = 0; n < 4; ++n)
      for (int m = 0; m < 4; ++m)
        for (int l = 0; l < 4; ++l) {
          const float f = held(i + l - 1, j + m - 1, k + n - 1);
          s += f * a[l] * b[m] * c[n];
          if ((l == 1 || l == 2) && (m == 1 || m == 2) && (n == 1 || n == 2)) lo = std::min(lo, f), hi = std::max(hi, f);
        }
    return std::clamp(s, double(lo) - .1 * h, double(hi) + .1 * h);
  }
};
struct Particle { V3 x, v; V3 c[3]; };
static vector<Particle> P;
static Field U[3], M[3], Old[3], A[3], W[3];  // speeds on faces, mass, speeds before the pressure, how open, the walls' speed there
static Field phi, phiP, solid;                // the surface on the finer grid: kept, and by the particles; how far the walls are, on it
static vector<char> known[3];

static void lay(V3 a, V3 b) {
  h = O("h"), low = a;
  nx = int(std::ceil((b.x - a.x) / h)), ny = int(std::ceil((b.y - a.y) / h)), nz = int(std::ceil((b.z - a.z) / h));
  for (int c = 0; c < 3; ++c) {
    V3 at = low + V3{.5 * h, .5 * h, .5 * h};
    at[c] -= .5 * h;
    for (Field* f : {&U[c], &M[c], &Old[c], &A[c], &W[c]}) f->make(nx + (c == 0), ny + (c == 1), nz + (c == 2), at, h);
    known[c].assign(U[c].v.size(), 0);
  }
  const int f = int(O("fine"));
  const double e = h / f;
  for (Field* g : {&phi, &phiP, &solid}) g->make(nx * f, ny * f, nz * f, low + V3{.5 * e, .5 * e, .5 * e}, e, float(3 * h));
}
static V3 speed_at(V3 x) { return {U[0].linear(x), U[1].linear(x), U[2].linear(x)}; }

// Particles by the grid's cells, for whoever looks for those about a place.
static vector<std::uint32_t> first;
static void order() {
  vector<std::uint32_t> of(P.size());
  first.assign(std::size_t(nx) * ny * nz + 1, 0);
  for (std::size_t p = 0; p < P.size(); ++p) {
    const V3 q = (P[p].x - low) * (1 / h);
    of[p] = std::uint32_t(std::clamp(int(q.x), 0, nx - 1) + std::size_t(nx) * (std::clamp(int(q.y), 0, ny - 1) + std::size_t(ny) * std::clamp(int(q.z), 0, nz - 1)));
    ++first[of[p] + 1];
  }
  for (std::size_t c = 1; c < first.size(); ++c) first[c] += first[c - 1];
  vector<Particle> to(P.size());
  vector<std::uint32_t> at(first.begin(), first.end() - 1);
  for (std::size_t p = 0; p < P.size(); ++p) to[at[of[p]]++] = P[p];
  P.swap(to);
}
template <class F> static void around(V3 x, int reach, F f) {
  const V3 q = (x - low) * (1 / h);
  const int i = int(std::floor(q.x)), j = int(std::floor(q.y)), k = int(std::floor(q.z));
  for (int c = std::max(k - reach, 0); c <= std::min(k + reach, nz - 1); ++c)
    for (int b = std::max(j - reach, 0); b <= std::min(j + reach, ny - 1); ++b) {
      const std::size_t row = std::size_t(nx) * (b + std::size_t(ny) * c);
      const int i0 = std::max(i - reach, 0), i1 = std::min(i + reach, nx - 1);
      if (i0 > i1) continue;
      for (std::uint32_t p = first[row + i0]; p < first[row + i1 + 1]; ++p) f(P[p]);
    }
}

static void to_faces() {
#pragma omp parallel for schedule(dynamic, 1) collapse(2)
  for (int c = 0; c < 3; ++c)
    for (int k = 0; k < nz + 1; ++k) {
      Field &u = U[c], &m = M[c];
      if (k >= u.nz) continue;
      for (int j = 0; j < u.ny; ++j)
        for (int i = 0; i < u.nx; ++i) {
          const V3 x = u.place(i, j, k);
          double w = 0, s = 0;
          around(x, 1, [&](const Particle& p) {
            const V3 d = (p.x - x) * (1 / h);
            const double q = std::max(0., 1 - std::abs(d.x)) * std::max(0., 1 - std::abs(d.y)) * std::max(0., 1 - std::abs(d.z));
            if (q <= 0) return;
            w += q, s += q * (p.v[c] + dot(p.c[c], x - p.x));
          });
          m(i, j, k) = float(w / O("ppc")), u(i, j, k) = w > 1e-6 ? float(s / w) : 0;
          known[c][u.id(i, j, k)] = w > 1e-6;
        }
    }
}
// Speeds go on beyond the liquid, layer by layer.
static void spread(int layers) {
#pragma omp parallel for
  for (int c = 0; c < 3; ++c) {
    Field& u = U[c];
    vector<char> k0 = known[c];
    vector<std::size_t> rim;
    for (int n = 0; n < layers; ++n) {
      vector<std::pair<std::size_t, float>> add;
      for (int k = 0; k < u.nz; ++k)
        for (int j = 0; j < u.ny; ++j)
          for (int i = 0; i < u.nx; ++i) {
            const std::size_t at = u.id(i, j, k);
            if (k0[at]) continue;
            double s = 0; int m = 0;
            const auto ask = [&](int a, int b, int e) { if (a < 0 || b < 0 || e < 0 || a >= u.nx || b >= u.ny || e >= u.nz) return; const std::size_t q = u.id(a, b, e); if (k0[q]) s += u.v[q], ++m; };
            ask(i - 1, j, k), ask(i + 1, j, k), ask(i, j - 1, k), ask(i, j + 1, k), ask(i, j, k - 1), ask(i, j, k + 1);
            if (m) add.push_back({at, float(s / m)});
          }
      for (auto& [at, x] : add) u.v[at] = x, k0[at] = 1;
    }
  }
}

// ---- The surface -------------------------------------------------------------------------------------------------------
// By the particles: how far from their mean place about it, less what one takes up.
static void by_particles() {
  const double R = 1.0 * h * 1.5, r0 = h * std::cbrt(3 / (4 * M_PI * O("ppc"))) * 1.15;
#pragma omp parallel for schedule(dynamic, 1)
  for (int k = 0; k < phiP.nz; ++k)
    for (int j = 0; j < phiP.ny; ++j)
      for (int i = 0; i < phiP.nx; ++i) {
        const V3 x = phiP.place(i, j, k);
        double w = 0; V3 s;
        around(x, 2, [&](const Particle& p) {
          const V3 d = p.x - x;
          const double q = dot(d, d) / (R * R);
          if (q >= 1) return;
          const double e = (1 - q) * (1 - q) * (1 - q);
          w += e, s += d * e;
        });
        phiP(i, j, k) = float(w > 0 ? std::min(len(s * (1 / w)) - r0, R) : R);
      }
}
static void walls_far() {
#pragma omp parallel for schedule(dynamic, 1)
  for (int k = 0; k < solid.nz; ++k)
    for (int j = 0; j < solid.ny; ++j)
      for (int i = 0; i < solid.nx; ++i) solid(i, j, k) = float(world.far(solid.place(i, j, k)));
}
// Distances anew, from where the surface lies between two places: exact for one that is flat.
static void distances(Field& f, double most) {
  const double e = f.h;
  Field g = f;
  vector<char> fixed(f.v.size(), 0);
#pragma omp parallel for
  for (int k = 0; k < f.nz; ++k)
    for (int j = 0; j < f.ny; ++j)
      for (int i = 0; i < f.nx; ++i) {
        const float a = f(i, j, k);
        const auto other = [&](int x, int y, int z) { return (f.held(x, y, z) < 0) != (a < 0); };
        if (other(i - 1, j, k) || other(i + 1, j, k) || other(i, j - 1, k) || other(i, j + 1, k) || other(i, j, k - 1) || other(i, j, k + 1)) {
          // the largest of the slopes on either side, so that a sheet's middle isn't taken for flat
          const auto s = [&](float l, float r) { return std::max({std::abs(r - l) / 2, std::abs(a - l) * ((l < 0) != (a < 0)), std::abs(r - a) * ((r < 0) != (a < 0)), 0.f}); };
          const double gx = s(f.held(i - 1, j, k), f.held(i + 1, j, k)), gy = s(f.held(i, j - 1, k), f.held(i, j + 1, k)), gz = s(f.held(i, j, k - 1), f.held(i, j, k + 1));
          const double l = std::sqrt(gx * gx + gy * gy + gz * gz) / e;
          g(i, j, k) = float(l > 1e-9 ? std::clamp(a / l, -1.8 * e, 1.8 * e) : a), fixed[f.id(i, j, k)] = 1;
        } else g(i, j, k) = float(a < 0 ? -most : most);
      }
  // Nearer and nearer from there on, each place by those about it as they were a round before, as the card would have it.
  vector<std::uint32_t> band;
  for (std::size_t i = 0; i < f.v.size(); ++i) if (!fixed[i] && std::abs(f.v[i]) < 6 * h) band.push_back(std::uint32_t(i));
  vector<float> now(band.size());
  for (int round = 0; round < int(3.2 * h / e) + 3; ++round) {
#pragma omp parallel for schedule(static, 2048)
    for (std::size_t n = 0; n < band.size(); ++n) {
      const std::size_t at = band[n];
      const int i = int(at % f.nx), j = int(at / f.nx % f.ny), k = int(at / f.nx / f.ny);
      const double sg = g.v[at] < 0 ? -1 : 1;
      double a[3] = {std::min(sg * g.held(i - 1, j, k), sg * g.held(i + 1, j, k)), std::min(sg * g.held(i, j - 1, k), sg * g.held(i, j + 1, k)), std::min(sg * g.held(i, j, k - 1), sg * g.held(i, j, k + 1))};
      std::sort(a, a + 3);
      double d = a[0] + e;
      if (d > a[1]) {
        d = .5 * (a[0] + a[1] + std::sqrt(std::max(0., 2 * e * e - (a[0] - a[1]) * (a[0] - a[1]))));
        if (d > a[2]) { const double b = a[0] + a[1] + a[2], c = a[0] * a[0] + a[1] * a[1] + a[2] * a[2] - e * e; d = (b + std::sqrt(std::max(0., b * b - 3 * c))) / 3; }
      }
      now[n] = float(sg * std::min(d, sg * g.v[at]));
    }
    for (std::size_t n = 0; n < band.size(); ++n) g.v[band[n]] = now[n];
  }
  f = g;
}
static void along(double dt) {  // the kept surface goes with the liquid
  Field g = phi;
#pragma omp parallel for schedule(dynamic, 1)
  for (int k = 0; k < phi.nz; ++k)
    for (int j = 0; j < phi.ny; ++j)
      for (int i = 0; i < phi.nx; ++i) {
        if (std::abs(phi(i, j, k)) > 2.9 * h * std::max(1., O("cfl"))) continue;
        const V3 x = phi.place(i, j, k), a = speed_at(x);
        if (dot(a, a) == 0) continue;
        const V3 b = speed_at(x - a * (dt / 2)), c = speed_at(x - b * (dt * .75));
        g(i, j, k) = float(phi.cubic(x - (a * (2. / 9) + b * (3. / 9) + c * (4. / 9)) * dt));
      }
  phi = g;
}
static Field softer(const Field& f, int n) {  // means of 2n + 1 along each axis, twice
  Field a = f, b = f;
  for (int round = 0; round < 2; ++round)
    for (int c = 0; c < 3; ++c) {
#pragma omp parallel for
      for (int k = 0; k < f.nz; ++k)
        for (int j = 0; j < f.ny; ++j)
          for (int i = 0; i < f.nx; ++i) {
            double s = 0;
            for (int q = -n; q <= n; ++q) s += a.held(i + (c == 0) * q, j + (c == 1) * q, k + (c == 2) * q);
            b(i, j, k) = float(s / (2 * n + 1));
          }
      std::swap(a, b);
    }
  return a;
}
static void correct(double dt) {
  // How far the particles' surface is from the kept one, near it; a wide mean of that is what may move it slowly.
  Field d = phi, w = phi;
#pragma omp parallel for
  for (std::size_t i = 0; i < phi.v.size(); ++i) {
    const float a = phi.v[i], b = phiP.v[i];
    const bool near = std::abs(a) < h && std::abs(b) < h * 1.2 && solid.v[i] > -.2 * h;
    d.v[i] = near ? b - a : 0, w.v[i] = near;
  }
  const int n = std::max(1, int(O("wide") * O("fine")));
  const Field ds = softer(d, n), ws = softer(w, n);
  const double slow = 1 - std::exp(-O("slow") * dt), tol = O("near") * h;
#pragma omp parallel for
  for (std::size_t i = 0; i < phi.v.size(); ++i) {
    float& a = phi.v[i];
    const float b = phiP.v[i];
    if (std::abs(a) > 3 * h && std::abs(b) > 1.4 * h) continue;
    const double off = b - a, mean = ws.v[i] > 1e-4 ? ds.v[i] / ws.v[i] : 0, own = off - mean;
    double by = slow * mean;
    if (std::min(std::abs(a), std::abs(b)) < 1.2 * h) { const double t = std::clamp(std::abs(own) / tol - 1, 0., 1.); by += own * t * t * (3 - 2 * t); }
    a = float(a + by);
  }
}
// Into the walls: what the surface is at the nearest place outside.
static void into_walls(Field& f) {
  Field g = f;
#pragma omp parallel for schedule(dynamic, 1)
  for (int k = 0; k < f.nz; ++k)
    for (int j = 0; j < f.ny; ++j)
      for (int i = 0; i < f.nx; ++i) {
        const double d = solid(i, j, k);
        if (d >= 0 || d < -2.5 * h) continue;
        const V3 x = f.place(i, j, k), n = world.slope(x);
        g(i, j, k) = float(f.linear(x + n * (-d + .5 * f.h)));
      }
  f = g;
}

// ---- Pressure ----------------------------------------------------------------------------------------------------------
struct Level {
  int nx, ny, nz;
  vector<float> d, x, y, z, u, r, t;  // diagonal; what goes to the next cell along each axis; the unknown; what is asked; room
  std::size_t id(int i, int j, int k) const { return i + std::size_t(nx) * (j + std::size_t(ny) * k); }
  void make(int a, int b, int c) { nx = a, ny = b, nz = c; for (auto* v : {&d, &x, &y, &z, &u, &r, &t}) v->assign(std::size_t(a) * b * c, 0); }
  double rest(const vector<float>& q, int i, int j, int k) const {  // the others' part of a row
    const std::size_t at = id(i, j, k);
    double s = 0;
    if (i > 0) s += x[at - 1] * q[at - 1];
    if (i + 1 < nx) s += x[at] * q[at + 1];
    if (j > 0) s += y[at - nx] * q[at - nx];
    if (j + 1 < ny) s += y[at] * q[at + nx];
    const std::size_t p = std::size_t(nx) * ny;
    if (k > 0) s += z[at - p] * q[at - p];
    if (k + 1 < nz) s += z[at] * q[at + p];
    return s;
  }
  void times(const vector<float>& q, vector<float>& out) const {
#pragma omp parallel for
    for (int k = 0; k < nz; ++k) for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) { const std::size_t at = id(i, j, k); out[at] = d[at] > 0 ? float(double(d[at]) * q[at] - rest(q, i, j, k)) : 0; }
  }
  void smooth(vector<float>& q, const vector<float>& b, int colour) const {
#pragma omp parallel for
    for (int k = 0; k < nz; ++k) for (int j = 0; j < ny; ++j) for (int i = (j + k + colour) & 1; i < nx; i += 2) { const std::size_t at = id(i, j, k); if (d[at] > 0) q[at] = float((b[at] + rest(q, i, j, k)) / d[at]); }
  }
};
static std::deque<Level> L;
static void coarser_levels() {
  while (std::max({L.back().nx, L.back().ny, L.back().nz}) > 3) {
    const Level& f = L.back();
    Level c;
    c.make((f.nx + 1) / 2, (f.ny + 1) / 2, (f.nz + 1) / 2);
    for (int k = 0; k < f.nz; ++k) for (int j = 0; j < f.ny; ++j) for (int i = 0; i < f.nx; ++i) {
      const std::size_t a = f.id(i, j, k), b = c.id(i / 2, j / 2, k / 2);
      c.d[b] += f.d[a];
      if (i & 1) c.x[b] += f.x[a]; else c.d[b] -= 2 * f.x[a];
      if (j & 1) c.y[b] += f.y[a]; else c.d[b] -= 2 * f.y[a];
      if (k & 1) c.z[b] += f.z[a]; else c.d[b] -= 2 * f.z[a];
    }
    for (float& v : c.d) if (v < 1e-12f) v = 0;
    L.push_back(std::move(c));
  }
}
static void cycle(std::size_t l) {
  Level& f = L[l];
  std::fill(f.u.begin(), f.u.end(), 0.f);
  if (l + 1 == L.size()) { for (int n = 0; n < 20; ++n) f.smooth(f.u, f.r, n & 1); for (int n = 20; n-- > 0;) f.smooth(f.u, f.r, n & 1); return; }
  f.smooth(f.u, f.r, 0), f.smooth(f.u, f.r, 1);
  f.times(f.u, f.t);
  Level& c = L[l + 1];
  std::fill(c.r.begin(), c.r.end(), 0.f);
  for (int k = 0; k < f.nz; ++k) for (int j = 0; j < f.ny; ++j) for (int i = 0; i < f.nx; ++i) { const std::size_t a = f.id(i, j, k); if (f.d[a] > 0) c.r[c.id(i / 2, j / 2, k / 2)] += f.r[a] - f.t[a]; }
  cycle(l + 1);
  for (int k = 0; k < f.nz; ++k) for (int j = 0; j < f.ny; ++j) for (int i = 0; i < f.nx; ++i) { const std::size_t a = f.id(i, j, k); if (f.d[a] > 0) f.u[a] += 1.8f * c.u[c.id(i / 2, j / 2, k / 2)]; }
  f.smooth(f.u, f.r, 1), f.smooth(f.u, f.r, 0);
}
static double sum(const vector<float>& a, const vector<float>& b) {
  double s = 0;
#pragma omp parallel for reduction(+ : s)
  for (std::size_t i = 0; i < a.size(); ++i) s += double(a[i]) * b[i];
  return s;
}
static int solve(vector<float>& p, vector<float>& r, double tol) {  // L[0] holds the equations
  const std::size_t n = p.size();
  coarser_levels();
  vector<float> z(n), s(n), q(n);
  double most = 0;
  for (float v : r) most = std::max(most, double(std::abs(v)));
  if (most == 0) return 0;
  const double end = most * tol;
  double rz = 0;
  for (int it = 1; it <= int(O("maxit")); ++it) {
    L[0].r = r;
    cycle(0);
    z = L[0].u;
    const double now = sum(z, r), b = it == 1 ? 0 : now / rz;
    rz = now;
#pragma omp parallel for
    for (std::size_t i = 0; i < n; ++i) s[i] = float(z[i] + b * s[i]);
    L[0].times(s, q);
    const double a = rz / sum(s, q);
#pragma omp parallel for
    for (std::size_t i = 0; i < n; ++i) p[i] += float(a * s[i]), r[i] -= float(a * q[i]);
    most = 0;
    for (float v : r) most = std::max(most, double(std::abs(v)));
    if (!(most > end)) return it;
  }
  return int(O("maxit"));
}

// Where a cell stands for: its middle, or where that lies in a wall the nearest place outside. So a cell that a thin wall
// parts belongs to one side of it alone.
static vector<V3> stands;
static vector<char> none;  // it is all wall
static bool parted(V3 a, V3 b) {  // whether a wall is between
  const double l = len(b - a);
  if (l < 1e-9) return false;
  for (double s = 0; s < l;) { const double d = world.far(a + (b - a) * (s / l)); if (d < 0) return true; s += std::max(d, .02 * h); }
  return world.far(b) < 0;
}
static void openings() {
  stands.resize(std::size_t(nx) * ny * nz), none.assign(stands.size(), 0);
#pragma omp parallel for schedule(dynamic, 1)
  for (int k = 0; k < nz; ++k) for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
    const std::size_t at = i + std::size_t(nx) * (j + std::size_t(ny) * k);
    V3 x = low + V3{(i + .5) * h, (j + .5) * h, (k + .5) * h};
    const double d = world.far(x);
    if (d < .02 * h) x += world.slope(x) * (.02 * h - d), none[at] = d < -.7 * h || world.far(x) < 0;
    stands[at] = x;
  }
  const auto cell = [](int i, int j, int k) { return std::clamp(i, 0, nx - 1) + std::size_t(nx) * (std::clamp(j, 0, ny - 1) + std::size_t(ny) * std::clamp(k, 0, nz - 1)); };
  constexpr int n = 4;
#pragma omp parallel for schedule(dynamic, 1) collapse(2)
  for (int c = 0; c < 3; ++c)
    for (int k = 0; k < nz + 1; ++k) {
      if (k >= A[c].nz) continue;
      for (int j = 0; j < A[c].ny; ++j)
        for (int i = 0; i < A[c].nx; ++i) {
          const V3 x = A[c].place(i, j, k);
          int which = -1;
          const double d = world.far(x, &which);
          W[c](i, j, k) = float(world.speed(x, which)[c]);
          if (d > 1.3 * h) { A[c](i, j, k) = 1; continue; }
          double open = 0;
          for (int b = 0; b < n; ++b)
            for (int a = 0; a < n; ++a) {
              V3 y = x;
              y[(c + 1) % 3] += ((a + .5) / n - .5) * h, y[(c + 2) % 3] += ((b + .5) / n - .5) * h;
              double e = world.far(y) ;
              double part = std::clamp(.5 + e * n / h, 0., 1.);
              if (O("cross") != 0 && part > 0) {  // a wall thinner than a cell, between what the two stand for
                if (e < .02 * h) y += world.slope(y) * (.02 * h - e);
                const std::size_t p = cell(i - (c == 0), j - (c == 1), k - (c == 2)), q = cell(i, j, k);
                if (none[p] || none[q] || parted(stands[p], y) || parted(y, stands[q])) part = 0;
              }
              open += part;
            }
          open /= n * n;
          if (i == 0 && c == 0 || j == 0 && c == 1 || k == 0 && c == 2 || i == nx && c == 0 || j == ny && c == 1 || k == nz && c == 2) open = 0;
          A[c](i, j, k) = float(open < .02 ? 0 : open);
        }
    }
}
static Field cellphi;
static double curvature(V3 x) {  // of the kept surface, a metre: div of its slope's way, over 1.5 cells
  const double e = h;
  const auto f = [&](double a, double b, double c) { return phi.linear(x + V3{a * e, b * e, c * e}); };
  const double c = f(0, 0, 0), px = f(1, 0, 0), mx = f(-1, 0, 0), py = f(0, 1, 0), my = f(0, -1, 0), pz = f(0, 0, 1), mz = f(0, 0, -1);
  const double gx = (px - mx) / 2, gy = (py - my) / 2, gz = (pz - mz) / 2, xx = px + mx - 2 * c, yy = py + my - 2 * c, zz = pz + mz - 2 * c;
  const double xy = (f(1, 1, 0) - f(1, -1, 0) - f(-1, 1, 0) + f(-1, -1, 0)) / 4, xz = (f(1, 0, 1) - f(1, 0, -1) - f(-1, 0, 1) + f(-1, 0, -1)) / 4, yz = (f(0, 1, 1) - f(0, 1, -1) - f(0, -1, 1) + f(0, -1, -1)) / 4;
  const double g = gx * gx + gy * gy + gz * gz;
  const double k = (xx * (gy * gy + gz * gz) + yy * (gx * gx + gz * gz) + zz * (gx * gx + gy * gy) - 2 * (xy * gx * gy + xz * gx * gz + yz * gy * gz)) / (std::pow(g, 1.5) + 1e-20);
  return std::clamp(k / 1., -2 / h * h * 1., 2 / h * h * 1.) / 1.;
}
static vector<float> Pr;
static double middle = 0;  // how high the liquid is, so that little is taken from little
// Of the pressure less that of the liquid's own weight under a level surface, in the solve's units: dt / (density cell).
static double at_surface(V3 q, double sigma, double dt) { return dt / h * ((sigma > 0 ? sigma * curvature(q) / h : 0) + 9.81 * (q.z - middle)); }
static int pressure(double dt) {
  L.resize(1);
  L[0].make(nx, ny, nz);
  vector<float> b(L[0].d.size(), 0);
  Pr.assign(b.size(), 0);
  Level& f = L[0];
  if (cellphi.v.empty()) cellphi.make(nx, ny, nz, low + V3{.5 * h, .5 * h, .5 * h}, h);
#pragma omp parallel for
  for (int k = 0; k < nz; ++k) for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) { const std::size_t at = i + std::size_t(nx) * (j + std::size_t(ny) * k); cellphi(i, j, k) = none[at] ? float(h) : float(phi.linear(stands[at])); }
  const double sigma = O("sigma") / 1000;
  const auto face = [&](int c, int i, int j, int k) -> float { return A[c](i, j, k); };
#pragma omp parallel for
  for (int k = 0; k < nz; ++k) for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
    const std::size_t at = f.id(i, j, k);
    if (!(cellphi(i, j, k) < 0)) continue;
    double diag = 0, rhs = 0;
    for (int s = 0; s < 6; ++s) {
      const int c = s / 2, up = s & 1;
      const int fi = i + (c == 0 && up), fj = j + (c == 1 && up), fk = k + (c == 2 && up);
      const int oi = i + (c == 0) * (up ? 1 : -1), oj = j + (c == 1) * (up ? 1 : -1), ok = k + (c == 2) * (up ? 1 : -1);
      const double open = face(c, fi, fj, fk), sg = up ? 1 : -1;
      rhs -= sg * (open * U[c](fi, fj, fk) + (1 - open) * W[c](fi, fj, fk));
      if (open <= 0) continue;
      const float other = cellphi.held(oi, oj, ok);
      if (other < 0) { diag += open; if (up) (c == 0 ? f.x : c == 1 ? f.y : f.z)[at] = float(open); }
      else {
        const double a = cellphi(i, j, k), th = std::clamp(a / (a - other), .05, 1.);
        diag += open / th;
        const V3 q = cellphi.place(i, j, k) + (cellphi.place(oi, oj, ok) - cellphi.place(i, j, k)) * std::clamp(a / (a - other), 0., 1.);
        rhs += open / th * at_surface(q, sigma, dt);
      }
    }
    f.d[at] = float(diag), b[at] = float(rhs);
  }
  const int it = solve(Pr, b, O("tol"));
  // p is dt over density and cell times the pressure
  for (int c = 0; c < 3; ++c) {
    Field& u = U[c];
#pragma omp parallel for
    for (int k = 0; k < u.nz; ++k) for (int j = 0; j < u.ny; ++j) for (int i = 0; i < u.nx; ++i) {
      const std::size_t at = u.id(i, j, k);
      const int li = i - (c == 0), lj = j - (c == 1), lk = k - (c == 2);
      const bool in = i < nx && j < ny && k < nz, below = li >= 0 && lj >= 0 && lk >= 0;
      const float a = below ? cellphi(li, lj, lk) : 1, e = in ? cellphi(i, j, k) : 1;
      if (A[c].v[at] <= 0 || (!(a < 0) && !(e < 0))) { known[c][at] = 0; if (A[c].v[at] <= 0 && (a < 0 || e < 0)) u.v[at] = W[c].v[at], known[c][at] = 1; continue; }
      double pa = below ? Pr[f.id(li, lj, lk)] : 0, pe = in ? Pr[f.id(i, j, k)] : 0;
      if (!(a < 0) || !(e < 0)) {
        const double th = a < 0 ? std::clamp(double(a) / (a - e), .05, 1.) : std::clamp(double(e) / (e - a), .05, 1.);
        const V3 from = a < 0 ? cellphi.place(li, lj, lk) : cellphi.place(i, j, k), to = a < 0 ? cellphi.place(i, j, k) : cellphi.place(li, lj, lk);
        const double ps = at_surface(from + (to - from) * std::clamp(a < 0 ? double(a) / (a - e) : double(e) / (e - a), 0., 1.), sigma, dt);
        if (a < 0) pe = pa + (ps - pa) / th; else pa = pe + (ps - pe) / th;
      }
      u.v[at] = float(u.v[at] - (pe - pa)), known[c][at] = 1;
    }
  }
  return it;
}
static void at_walls() {  // no flow into a wall where speeds were only carried on
  for (int c = 0; c < 3; ++c) {
    Field g = U[c];
#pragma omp parallel for
    for (int k = 0; k < g.nz; ++k) for (int j = 0; j < g.ny; ++j) for (int i = 0; i < g.nx; ++i) {
      if (A[c](i, j, k) > 0) continue;
      const V3 x = g.place(i, j, k);
      int which = -1;
      world.far(x, &which);
      if (which < 0) continue;
      const V3 n = world.slope(x), w = world.speed(x, which);
      V3 v = speed_at(x);
      v += n * (dot(w, n) - dot(v, n));
      g(i, j, k) = float(v[c]);
    }
    Old[c] = std::move(g);
  }
  for (int c = 0; c < 3; ++c) std::swap(U[c], Old[c]);
}

// ---- Density: where particles crowd they are moved apart -----------------------------------------------------------------
static Field Sh[3];
static int densities(double) {
  Field rho;
  rho.make(nx, ny, nz, low + V3{.5 * h, .5 * h, .5 * h}, h);
  L.resize(1);
  L[0].make(nx, ny, nz);
  Level& f = L[0];
  vector<float> b(f.d.size(), 0), q(f.d.size(), 0);
#pragma omp parallel for schedule(dynamic, 1)
  for (int k = 0; k < nz; ++k) for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
    const V3 x = rho.place(i, j, k);
    double w = 0;
    around(x, 1, [&](const Particle& p) { const V3 d = (p.x - x) * (1 / h); w += std::max(0., 1 - std::abs(d.x)) * std::max(0., 1 - std::abs(d.y)) * std::max(0., 1 - std::abs(d.z)); });
    double full = 0;  // what of its reach no wall takes
    if (world.far(x) < 1.8 * h) {
      double all = 0;
      for (int n = 0; n < 64; ++n) { const V3 e{((n & 3) + .5) / 2 - 1, ((n >> 2 & 3) + .5) / 2 - 1, ((n >> 4 & 3) + .5) / 2 - 1}; const double k0 = (1 - std::abs(e.x)) * (1 - std::abs(e.y)) * (1 - std::abs(e.z)); all += k0, full += k0 * std::clamp(.5 + world.far(x + e * h) / (.5 * h), 0., 1.); }
      full /= all;
    } else full = 1;
    rho(i, j, k) = float(w / O("ppc") + (1 - full));
  }
  bool any = false;
#pragma omp parallel for reduction(|| : any)
  for (int k = 0; k < nz; ++k) for (int j = 0; j < ny; ++j) for (int i = 0; i < nx; ++i) {
    const std::size_t at = f.id(i, j, k);
    if (!(cellphi(i, j, k) < 0)) continue;
    double diag = 0; bool rim = cellphi(i, j, k) > -1.1 * h;
    for (int s = 0; s < 6; ++s) {
      const int c = s / 2, up = s & 1;
      const double open = A[c](i + (c == 0 && up), j + (c == 1 && up), k + (c == 2 && up));
      if (open <= 0) continue;
      const float other = cellphi.held(i + (c == 0) * (up ? 1 : -1), j + (c == 1) * (up ? 1 : -1), k + (c == 2) * (up ? 1 : -1));
      diag += open;
      if (other < 0 && up) (c == 0 ? f.x : c == 1 ? f.y : f.z)[at] = float(open);
      if (!(other < 0)) rim = true;
    }
    double off = std::clamp(rho(i, j, k) - 1., -.5, .5);
    if (rim) off = std::max(off, 0.);
    f.d[at] = float(diag), b[at] = float(off * O("dens"));
    any = any || off != 0;
  }
  for (int c = 0; c < 3; ++c) { Sh[c] = U[c]; std::fill(Sh[c].v.begin(), Sh[c].v.end(), 0.f); }
  if (!any) return 0;
  const int it = solve(q, b, 1e-3);
  for (int c = 0; c < 3; ++c)
#pragma omp parallel for
    for (int k = 0; k < Sh[c].nz; ++k) for (int j = 0; j < Sh[c].ny; ++j) for (int i = 0; i < Sh[c].nx; ++i) {
      const int li = i - (c == 0), lj = j - (c == 1), lk = k - (c == 2);
      if (A[c](i, j, k) <= 0 || i >= nx || j >= ny || k >= nz || li < 0 || lj < 0 || lk < 0) continue;
      Sh[c](i, j, k) = float(-(q[f.id(i, j, k)] - q[f.id(li, lj, lk)]) * h);
    }
  return it;
}

static double fastest = 0;
static void apart() {
  const double skin = .1 * h;
#pragma omp parallel for schedule(static, 4096)
  for (std::size_t n = 0; n < P.size(); ++n) {
    V3& x = P[n].x;
    V3 by{Sh[0].linear(x), Sh[1].linear(x), Sh[2].linear(x)};
    if (const double l = len(by); l > .4 * h) by = by * (.4 * h / l);
    x += by;
    for (int e = 0; e < 3; ++e) { const double d = world.far(x); if (d >= skin) break; x += world.slope(x) * (skin - d); }
  }
}
static void go(double dt) {
  const double keep = O("pic"), skin = .1 * h;
  double most = 0;
#pragma omp parallel for reduction(max : most) schedule(static, 4096)
  for (std::size_t n = 0; n < P.size(); ++n) {
    Particle& p = P[n];
    const double flip = O("flip");
    V3 old;
    if (flip > 0) for (int c = 0; c < 3; ++c) old[c] = p.v[c] - Old[c].linear(p.x);
    for (int c = 0; c < 3; ++c) {
      const Field& u = U[c];
      const V3 q = (p.x - u.at0) * (1 / h);
      const int i = int(std::floor(q.x)), j = int(std::floor(q.y)), k = int(std::floor(q.z));
      const double f[3] = {q.x - i, q.y - j, q.z - k};
      double v = 0; V3 g;
      for (int e = 0; e < 8; ++e) {
        const int b[3] = {e & 1, e >> 1 & 1, e >> 2 & 1};
        double w[3], d[3];
        for (int a = 0; a < 3; ++a) w[a] = b[a] ? f[a] : 1 - f[a], d[a] = (b[a] ? 1 : -1) / h;
        const double s = u.held(i + b[0], j + b[1], k + b[2]);
        v += s * w[0] * w[1] * w[2], g += V3{d[0] * w[1] * w[2], w[0] * d[1] * w[2], w[0] * w[1] * d[2]} * s;
      }
      p.v[c] = v + flip * old[c], p.c[c] = g * keep;
    }
    double left = dt;
    for (int n2 = 0; left > 0 && n2 < 64; ++n2) {
      const V3 a = speed_at(p.x);
      const double fast = len(a), s = std::min(left, .5 * h / std::max(fast, 1e-9));
      const V3 b = speed_at(p.x + a * (s / 2)), c = speed_at(p.x + b * (s * .75));
      V3 to = p.x + (a * (2. / 9) + b * (3. / 9) + c * (4. / 9)) * s;
      const double part = (dt - left + s) / dt;
      (void)part;
      for (int e = 0; e < 3; ++e) {
        const double d = world.far(to);
        if (d >= skin) break;
        to += world.slope(to) * (skin - d);
      }
      p.x = to, left -= s;
    }
    for (int a = 0; a < 3; ++a) p.x[a] = std::clamp(p.x[a], low[a] + .01 * h, low[a] + (a == 0 ? nx : a == 1 ? ny : nz) * h - .01 * h);
    most = std::max(most, len(p.v));
  }
  fastest = most;
}

// ---- Pictures: what is mirrored are stripes, so that a ripple is seen ------------------------------------------------------
static void picture(const std::string& name, V3 look, double dist, double az, double el, double fov) {
  const int w = int(O("W")), hh = w * 3 / 4;
  vector<unsigned char> img(std::size_t(w) * hh * 3);
  const V3 f = V3{-std::cos(el) * std::sin(az), std::cos(el) * std::cos(az), -std::sin(el)}, eye = look - f * dist, r = norm(cross(f, {0, 0, 1})), u = cross(r, f);
  const V3 hi = low + V3{nx * h, ny * h, nz * h};
#pragma omp parallel for schedule(dynamic, 2)
  for (int y = 0; y < hh; ++y)
    for (int x = 0; x < w; ++x) {
      const V3 d = norm(f + r * ((x + .5 - w / 2.) / w * 2 * std::tan(fov / 2)) + u * (-(y + .5 - hh / 2.) / w * 2 * std::tan(fov / 2)));
      V3 col = V3{.16, .17, .2} * (1 + .3 * d.z);
      double a = 0, b = 1e9;
      for (int c = 0; c < 3; ++c) { double p = (low[c] - eye[c]) / d[c], q = (hi[c] - eye[c]) / d[c]; if (p > q) std::swap(p, q); a = std::max(a, p), b = std::min(b, q); }
      double glass = 0;
      const V3 sun = norm({-.4, -.6, .8});
      for (double t = a; t < b;) {
        const V3 q = eye + d * t;
        const double e = phi.linear(q);
        int which = -1;
        double s = world.far(q, &which);
        const bool clear = which >= 0 && (world.things[which].kind == Thing::Cup || world.things[which].kind == Thing::Gutter || world.things[which].kind == Thing::Room);
        if (e < 0 && s > -.3 * h) {
          double t0 = t - .4 * h, t1 = t;
          for (int n = 0; n < 12; ++n) { const double m = (t0 + t1) / 2; (phi.linear(eye + d * m) < 0 ? t1 : t0) = m; }
          const V3 g = eye + d * t1;
          const double k = .7 * phi.h;
          const V3 n = norm({phi.cubic(g + V3{k, 0, 0}) - phi.cubic(g - V3{k, 0, 0}), phi.cubic(g + V3{0, k, 0}) - phi.cubic(g - V3{0, k, 0}), phi.cubic(g + V3{0, 0, k}) - phi.cubic(g - V3{0, 0, k})});
          const V3 m = d - n * (2 * dot(d, n));
          const double fr = .04 + .96 * std::pow(1 - std::max(0., -dot(d, n)), 5.);
          const double stripe = m.z > 0 ? (std::sin(m.x / (m.z + .1) * 9) * std::sin(m.y / (m.z + .1) * 9) > 0 ? 1. : .35) : .1;
          col = V3{.05, .22, .33} * (.45 + .55 * std::max(0., dot(n, sun))) + V3{1, 1, 1} * (stripe * (fr + .12)) + V3{1, 1, 1} * (.8 * std::pow(std::max(0., dot(m, sun)), 200.));
          break;
        }
        if (s < .02 * h && !clear) { const V3 n = world.slope(q); col = V3{.6, .35, .2} * (.3 + .7 * std::max(0., dot(n, sun))); break; }
        if (s < .02 * h && clear) { const V3 n = world.slope(q); glass += .15 * std::pow(1 - std::abs(dot(n, d)), 2.) * (world.things[which].kind != Thing::Room); t += .5 * h; continue; }
        t += std::max(.25 * h, std::min(e > .9 * h ? .5 * e : .25 * h, std::max(s, .1 * h)));
      }
      col = col * std::max(0., 1 - glass) + V3{.8, .85, .9} * std::min(glass, 1.);
      for (int c = 0; c < 3; ++c) img[3 * (x + std::size_t(w) * y) + c] = (unsigned char)(255 * std::pow(std::clamp(col[c], 0., 1.), 1 / 2.2));
    }
  FILE* o2 = std::fopen(name.c_str(), "wb");
  std::fprintf(o2, "P6\n%d %d\n255\n", w, hh), std::fwrite(img.data(), 1, img.size(), o2), std::fclose(o2);
}

// ---- Scenes ------------------------------------------------------------------------------------------------------------
static double ease(double t) { t = std::clamp(t, 0., 1.); return t * t * (3 - 2 * t); }
static Pose p_none(double) { return {}; }
static Pose p_still(double t) { return {{0, 0, .03}, O("tip") * M_PI / 180 * (ease((t - .5) / 1.) - (O("back") ? ease((t - 2.5) / 1.) : 0))}; }
static Pose p_jug(double t) { const double a = O("tip") * M_PI / 180 * ease(t - 1); const V3 hinge{-.02, 0, .40}; Pose p({0, 0, 0}, a); const V3 e = outof(p, {.055, 0, .15}); p.at = hinge - e; return p; }
static Pose p_gutter(double) { return {{.13, 0, .335}, .22}; }
static Pose p_glass(double) { return {{.285, 0, .01}, 0}; }
static Pose p_ball(double) { return {{.285, 0, .01 + .032}, 0}; }
static Pose p_block(double) { return {{.9, 0, .25}, 0}; }
static Pose p_room(double) { return {{0, 0, .75}, 0}; }

int main(int argc, char** argv) {
  const std::string scene = argv[1], dir = argv[2];
  if (scene == "jug") o["tip"] = 105;
  for (int i = 3; i < argc; ++i) { const std::string a = argv[i]; const auto e = a.find('='); if (!o.contains(a.substr(0, e))) return std::fprintf(stderr, "what is %s?\n", argv[i]), 2; o[a.substr(0, e)] = std::atof(a.c_str() + e + 1); }
  V3 look; double dist = 1, az = .3, el = .3, fov = .6;
  if (scene == "still") {
    world.things = {{Thing::Cup, .06, .14, O("wall"), {}, p_still}};
    lay({-.12, -.1, -.02}, {.12, .1, .21}), look = {0, 0, .08}, dist = .42, el = .35;
  } else if (scene == "jug") {
    world.things = {{Thing::Cup, .055, .15, .003, {}, p_jug, .012}, {Thing::Gutter, .022, 0, .003, {.13, 0, 0}, p_gutter}, {Thing::Cup, .055, .15, .003, {}, p_glass}, {Thing::Ball, .03, 0, 0, {}, p_ball}};
    lay({-.17, -.085, 0}, {.36, .085, .56}), look = {.1, 0, .27}, dist = 1.1, az = .35, el = .12, fov = .55;
  } else if (scene == "dam") {
    world.things = {{Thing::Room, 0, 0, 0, {1.5, .5, .74}, p_room}, {Thing::Block, 0, 0, 0, {.1, .2, .25}, p_block}};
    lay({-1.55, -.55, -.05}, {1.55, .55, 1.55}), look = {0, 0, .4}, dist = 4, az = .5, el = .3;
  }
  // The liquid as it begins: a level pocket of the first vessel, or a block of it.
  world.at(0, 0);
  const auto inside = [&](V3 x, double top) {
    if (scene == "dam") return x.x < -.6 && x.z < 1.0 && world.far(x) > 0;
    const V3 y = into(world.now[0], x);
    return std::hypot(y.x, y.y) < world.things[0].r + .02 && y.z > 0 && x.z < top && world.far(x) > 0 && std::hypot(y.x, y.y) < world.things[0].r;
  };
  double top = 0;
  if (scene != "dam") top = world.now[0].at.z + O("litres") * 1e-3 / (M_PI * std::pow(world.things[0].r, 2));
  {
    const int n = int(std::lround(std::cbrt(O("ppc"))));
    std::uint32_t s = std::uint32_t(O("seed")) * 2654435761u + 1;
    const auto rnd = [&] { s ^= s << 13, s ^= s >> 17, s ^= s << 5; return s / 4294967296.; };
    for (int k = 0; k < nz * n; ++k) for (int j = 0; j < ny * n; ++j) for (int i = 0; i < nx * n; ++i) {
      const V3 x = low + V3{(i + .5 + .5 * (rnd() - .5)) * h / n, (j + .5 + .5 * (rnd() - .5)) * h / n, (k + .5 + .5 * (rnd() - .5)) * h / n};
      if (inside(x, top)) P.push_back({x, {}, {}});
    }
  }
  std::printf("%s: %d x %d x %d cells of %.4f, %zu particles, %.4f litres, top %.4f\n", scene.c_str(), nx, ny, nz, h, P.size(), P.size() / O("ppc") * h * h * h * 1e3, top);
  order(), walls_far(), by_particles();
  for (const Particle& p : P) middle += p.x.z / double(P.size());
  phi = phiP;
  if (O("flat") != 0) for (int k = 0; k < phi.nz; ++k) for (int j = 0; j < phi.ny; ++j) for (int i = 0; i < phi.nx; ++i) phi(i, j, k) = float(inside(phi.place(i, j, k), 1e9) || solid(i, j, k) < 0 ? phi.place(i, j, k).z - top : 3 * h);
  into_walls(phi), distances(phi, 6 * h);
  double t = 0;
  int frame = 0, steps = 0;
  double spent[6] = {};
  const auto clock = [] { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
  while (t < O("T") - 1e-9) {
    const double end = (frame + 1) / O("fps");
    int its = 0, itd = 0, n = 0;
    while (t < end - 1e-9) {
      const double left = end - t, want = std::min(O("tmax"), O("cfl") * h / std::max(fastest + 9.81 * .01, .05));
      const double dt = left / std::ceil(left / want - 1e-9);
      double c0 = clock();
      const auto lap = [&](int i) { const double c = clock(); spent[i] += c - c0, c0 = c; };
      world.at(t, dt);
      walls_far(), openings();
      lap(0);
      order(), to_faces();
      lap(1);
      by_particles();
      if (O("kept") != 0) correct(steps ? dt : 0); else phi = phiP;
      into_walls(phi);
      if (O("re") != 0) distances(phi, 6 * h);
      lap(2);
      for (int c = 0; c < 3; ++c) Old[c] = U[c];
      if (O("flip") > 0) spread(2);
      const Field before[3] = {Old[0], Old[1], Old[2]};
      its += pressure(dt);
      lap(3);
      spread(int(std::ceil(O("cfl"))) + 3), at_walls();
      lap(4);
      for (int c = 0; c < 3; ++c) Old[c] = before[c];
      if (O("kept") != 0) along(dt);
      go(dt);
      lap(5);
      if (O("dens") > 0 && steps % int(O("dens")) == 0) order(), itd += densities(dt), apart();
      lap(4);
      t += dt, ++n, ++steps;
    }
    ++frame;
    // How level, how still, how much.
    double lo = 1e9, hi = -1e9, mean = 0, slope = 0, ke = 0; int cols = 0;
    if (scene == "still" || scene == "jug") {
      const int c = scene == "still" ? 0 : 2;
      const V3 m = world.next[c].at;
      for (double a = -.7; a <= .701; a += .1) for (double b = -.7; b <= .701; b += .1) {
        if (a * a + b * b > .5) continue;
        const double R = world.things[c].r;
        for (double z = low.z + nz * h - h; z > m.z; z -= .5 * phi.h) if (V3 q{m.x + a * R + (c == 0 ? std::sin(world.next[0].tip) * .08 : 0), m.y + b * R, z}; phi.linear(q) < 0) {
          double z0 = z, z1 = z + .5 * phi.h;
          for (int e = 0; e < 14; ++e) { const double y = (z0 + z1) / 2; q.z = y; (phi.linear(q) < 0 ? z0 : z1) = y; }
          q.z = z0;
          const double k = .7 * phi.h;
          slope += std::pow((phi.cubic(q + V3{k, 0, 0}) - phi.cubic(q - V3{k, 0, 0})) / (2 * k), 2) + std::pow((phi.cubic(q + V3{0, k, 0}) - phi.cubic(q - V3{0, k, 0})) / (2 * k), 2);
          lo = std::min(lo, z0), hi = std::max(hi, z0), mean += z0, ++cols;
          break;
        }
      }
    }
    for (const Particle& p : P) ke += .5 * dot(p.v, p.v);
    double vol = 0; std::size_t lost = 0;
#pragma omp parallel for reduction(+ : vol)
    for (std::size_t i = 0; i < phi.v.size(); ++i) if (solid.v[i] > 0) vol += std::clamp(.5 - phi.v[i] / phi.h, 0., 1.);
    if (scene != "dam") for (const Particle& p : P) lost += p.x.z < .012 && scene == "still";
    std::printf("%5.2f s %3d steps, %5.1f + %4.1f rounds, fastest %.3f, ke %.2e J, volume %.4f l; level %.5f, from %.3f to %.3f mm off, slopes %.4f rad%s\n", t, n, double(its) / n, double(itd) / n, fastest, ke * 1000 * h * h * h / O("ppc"), vol * std::pow(phi.h, 3) * 1e3, cols ? mean / cols : 0, cols ? (lo - mean / cols) * 1e3 : 0, cols ? (hi - mean / cols) * 1e3 : 0, cols ? std::sqrt(slope / cols) : 0, lost ? (" LOST " + std::to_string(lost)).c_str() : "");
    std::fflush(stdout);
    if (frame % int(O("img")) == 0) { char name[300]; std::snprintf(name, sizeof name, "%s/%04d.ppm", dir.c_str(), frame); picture(name, look, dist, az, el, fov); }
  }
  std::printf("%d steps; seconds: walls %.1f, faces %.1f, surface %.1f, pressure %.1f, density %.1f, going %.1f\n", steps, spent[0], spent[1], spent[2], spent[3], spent[4], spent[5]);
}
