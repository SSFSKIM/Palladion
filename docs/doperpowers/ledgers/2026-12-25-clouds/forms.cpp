// Study: clouds as the GPU's walk would draw them (approx) against paths traced to the end (ref). One density function.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <vector>
using std::vector; using U = uint32_t;
struct V { float x = 0, y = 0, z = 0; float& operator[](int i) { return (&x)[i]; } float operator[](int i) const { return (&x)[i]; } };
static V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V operator*(V a, V b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
static V operator*(V a, float s) { return {a.x * s, a.y * s, a.z * s}; }
static V operator*(float s, V a) { return a * s; }
static V& operator+=(V& a, V b) { a = a + b; return a; }
static float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float length(V a) { return std::sqrt(dot(a, a)); }
static V norm(V a) { return a * (1 / length(a)); }
static V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static float sat(float x) { return std::clamp(x, 0.f, 1.f); }
static float mix(float a, float b, float t) { return a + (b - a) * t; }
static V mix(V a, V b, float t) { return a + (b - a) * t; }
static float smooth(float a, float b, float x) { x = sat((x - a) / (b - a)); return x * x * (3 - 2 * x); }
constexpr float PI = 3.14159265f;
static float opt(const char* name, float d) { const char* e = getenv(name); return e ? atof(e) : d; }
struct Rng { uint64_t s; explicit Rng(uint64_t k) : s(k * 0x9E3779B97F4A7C15ull + 0x1234567) { for (int i = 0; i < 4; ++i) u(); }
  float u() { s ^= s >> 12, s ^= s << 25, s ^= s >> 27; return float((s * 0x2545F4914F6CDD1Dull) >> 40) * (1.f / 16777216.f); } };
template <class F> void parallel(int n, F f) {
  std::atomic<int> next{0}; vector<std::thread> t;
  const int many = int(opt("J", std::thread::hardware_concurrency()));
  for (int k = 0; k < many; ++k) t.emplace_back([&] { for (int i; (i = next++) < n;) f(i); });
  for (auto& x : t) x.join();
}

// ---- noise: a tile of 128 a side, two numbers ----
constexpr int NN = 128;
static vector<std::array<float, 2>> noise_; static float kMeanB = .5f, kMeanW = .5f;
static U hash3(U x, U y, U z, U s) { U h = x * 0x8da6b343u ^ y * 0xd8163841u ^ z * 0xcb1ab31fu ^ s * 0x9e3779b9u; h ^= h >> 15, h *= 0x2c1b3c6du, h ^= h >> 12, h *= 0x297a2d39u, h ^= h >> 15; return h; }
static float h01(U h) { return float(h & 0xffffff) / 16777216.f; }
// 1 at a cell's point, falling as a parabola to where the next begins: round lumps with sharp furrows between them.
static float lumps(V p, int f, U seed) {  // p in 0..1, f cells a tile
  const V q = p * float(f);
  const int ix = int(std::floor(q.x)), iy = int(std::floor(q.y)), iz = int(std::floor(q.z));
  float least = 9;
  for (int k = -1; k <= 1; ++k) for (int j = -1; j <= 1; ++j) for (int i = -1; i <= 1; ++i) {
    const U x = U((ix + i + f) % f), y = U((iy + j + f) % f), z = U((iz + k + f) % f);
    const U a = hash3(x, y, z, seed), b = hash3(x, y, z, seed + 77), c = hash3(x, y, z, seed + 991);
    const V d = V{ix + i + h01(a), iy + j + h01(b), iz + k + h01(c)} - q;
    least = std::min(least, dot(d, d));
  }
  return sat(1 - least);
}
static float value(V p, int f, U seed) {
  const V q = p * float(f);
  const int ix = int(std::floor(q.x)), iy = int(std::floor(q.y)), iz = int(std::floor(q.z));
  const V t{q.x - ix, q.y - iy, q.z - iz};
  const auto s = [](float x) { return x * x * x * (x * (x * 6 - 15) + 10); };
  float r = 0;
  for (int c = 0; c < 8; ++c) {
    const int i = c & 1, j = c >> 1 & 1, k = c >> 2;
    const float v = h01(hash3(U((ix + i + f) % f), U((iy + j + f) % f), U((iz + k + f) % f), seed)) * 2 - 1;
    r += v * (i ? s(t.x) : 1 - s(t.x)) * (j ? s(t.y) : 1 - s(t.y)) * (k ? s(t.z) : 1 - s(t.z));
  }
  return r;
}
static V wrap(V p) { return {p.x - std::floor(p.x), p.y - std::floor(p.y), p.z - std::floor(p.z)}; }
static V curl(V p, int f, U seed) {
  const float e = .5f / NN;
  const auto pot = [&](V q, int k) { q = wrap(q); return value(q, f, seed + 13 * k) + .5f * value(q, 2 * f, seed + 13 * k + 5); };
  const auto d = [&](int k, int axis) { V a = p, b = p; a[axis] += e, b[axis] -= e; return (pot(a, k) - pot(b, k)) / (2 * e); };
  return V{d(2, 1) - d(1, 2), d(0, 2) - d(2, 0), d(1, 0) - d(0, 1)} * (1.f / (f * 3));
}
static void make_noise() {
  noise_.resize(NN * NN * NN);
  vector<std::array<float, 2>> raw(noise_.size());
  parallel(NN, [&](int z) {
    for (int y = 0; y < NN; ++y) for (int x = 0; x < NN; ++x) {
      const V p{(x + .5f) / NN, (y + .5f) / NN, (z + .5f) / NN};
      static const float k = opt("KEEP", .65f); const float b = (lumps(p, 4, 1) + k * lumps(p, 8, 2) + k * k * lumps(p, 16, 3)) / (1 + k + k * k);
      const V q = wrap(p + curl(p, 3, 40) * .035f);
      const float w = 1 - (lumps(q, 6, 7) + .5f * lumps(q, 12, 8) + .25f * lumps(q, 24, 9)) / 1.75f;
      raw[(z * NN + y) * NN + x] = {b, w};
    }
  });
  for (int n = 0; n < 2; ++n) {  // from the least to the most that comes about
    vector<float> all(raw.size()); for (size_t i = 0; i < raw.size(); ++i) all[i] = raw[i][n];
    std::sort(all.begin(), all.end()); const float lo = all[all.size() / 200], hi = all[all.size() - all.size() / 200]; double mean = 0;
    for (size_t i = 0; i < raw.size(); ++i) { noise_[i][n] = std::round(sat((raw[i][n] - lo) / (hi - lo)) * 255) / 255; mean += noise_[i][n]; }
    (n ? kMeanW : kMeanB) = float(n ? mean / raw.size() : 1 - mean / raw.size()); fprintf(stderr, "noise %d: %.3f to %.3f, mean %.3f\n", n, lo, hi, mean / raw.size());
  }
}
static std::array<float, 2> noise(V p) {  // p in tiles
  const V q = wrap(p) * float(NN) - V{.5f, .5f, .5f};
  const int x = int(std::floor(q.x)), y = int(std::floor(q.y)), z = int(std::floor(q.z));
  const float a = q.x - x, b = q.y - y, c = q.z - z;
  const auto at = [&](int i, int j, int k) -> const std::array<float, 2>& { return noise_[(((z + k) & (NN - 1)) * NN + ((y + j) & (NN - 1))) * NN + ((x + i) & (NN - 1))]; };
  std::array<float, 2> r;
  for (int n = 0; n < 2; ++n)
    r[n] = mix(mix(mix(at(0, 0, 0)[n], at(1, 0, 0)[n], a), mix(at(0, 1, 0)[n], at(1, 1, 0)[n], a), b),
               mix(mix(at(0, 0, 1)[n], at(1, 0, 1)[n], a), mix(at(0, 1, 1)[n], at(1, 1, 1)[n], a), b), c);
  return r;
}

// ---- the shape ----
struct Ball { V at; float r; float flat = 1, lump = 1, wisp = 0, thin = 1, sheet = 0; };  // flat: its height to its width; lump: how much the lumps eat it; wisp: torn; thin: how thick its mist is
struct Grid {
  int n[3]; V low; float cell;
  using C4 = std::array<float, 4>; vector<C4> v;  // depth, cells to where it begins, torn, thin
  C4 at(V p) const {
    V g = (p - low) * (1 / cell) - V{.5f, .5f, .5f};
    for (int k = 0; k < 3; ++k) g[k] = std::clamp(g[k], 0.f, n[k] - 1.001f);
    const int x = int(g.x), y = int(g.y), z = int(g.z);
    const float a = g.x - x, b = g.y - y, c = g.z - z;
    const auto* o = &v[(size_t(z) * n[1] + y) * n[0] + x];
    const size_t Y = n[0], Z = size_t(n[0]) * n[1];
    C4 r;
    for (int i = 0; i < 4; ++i)
      r[i] = mix(mix(mix(o[0][i], o[1][i], a), mix(o[Y][i], o[Y + 1][i], a), b), mix(mix(o[Z][i], o[Z + 1][i], a), mix(o[Y + Z][i], o[Y + Z + 1][i], a), b), c);
    return r;
  }
};
struct Scene {
  vector<Ball> balls;
  float floor = -1e30f, floor_soft = 1;
  float sigma = .06f;         // extinction a metre inside
  V place() const { V v = V{.13f, .57f, .31f} * float(seed); for (int k = 0; k < 3; ++k) v[k] -= std::floor(v[k]); return v; }
  float top = 1000, torn = .8f; float lumps = 200, blend = .1f; U seed = 1; V wind{1, 0, 0};  // the way the upper wind goes
   // the lumps the form itself has: the largest, metres
  float billow = 60;          // size of the largest billows, metres
  float eat = 1.4f, fray = .3f, soft = .08f, wisp = 0;
  V albedo{1, 1, 1};          // of a throw, what is left
  V sun_dir{0, 0, 1}, sun{1, .95f, .88f};  // toward it; irradiance
  V zenith{.10f, .18f, .42f}, horizon{.38f, .48f, .62f}, ground{.10f, .11f, .08f};  // radiance
  V eye, look, up{0, 0, 1}; float fov = 40;
  float exposure = 1;
  bool stars = false;
  Grid shape;
};
static float opt_coarse = 1.4f, opt_out = .12f, opt_small = 1;
static Grid grid_of(const Scene& s0, float longest_cells) {
  Scene s = s0; for (auto& b : s.balls) b.r += opt("GROW", .25f) * s.lumps * (1 - b.sheet);
  s.top = s.floor; for (auto& b : s.balls) s.top = std::max(s.top, b.at.z + b.r * b.flat);
  V lo{1e30f, 1e30f, 1e30f}, hi{-1e30f, -1e30f, -1e30f};
  for (auto& b : s.balls) { for (int k = 0; k < 3; ++k) { const float r = k == 2 ? b.r * b.flat : b.r; lo[k] = std::min(lo[k], b.at[k] - r), hi[k] = std::max(hi[k], b.at[k] + r); } }
  const float rim = .45f * s.lumps; for (int k = 0; k < 3; ++k) lo[k] -= rim, hi[k] += rim;
  lo.z = std::max(lo.z, s.floor - .15f * s.lumps);
  Grid g; const float longest = std::max({hi.x - lo.x, hi.y - lo.y, hi.z - lo.z});
  g.cell = longest / longest_cells;
  for (int k = 0; k < 3; ++k) g.n[k] = int(std::ceil((hi[k] - lo[k]) / g.cell)) + 2, g.low[k] = .5f * (lo[k] + hi[k]) - .5f * g.n[k] * g.cell;
  g.v.resize(size_t(g.n[0]) * g.n[1] * g.n[2]); const float tile = 4 * s.lumps;
  parallel(g.n[2], [&](int z) {
    for (int y = 0; y < g.n[1]; ++y) for (int x = 0; x < g.n[0]; ++x) {
      const V p = g.low + V{x + .5f, y + .5f, z + .5f} * g.cell;
      // About how far to each ball's surface; the nearest, rounded where balls meet; and what the balls near there say of the rest.
      const auto to = [&](const Ball& b, float* up) { V d = p - b.at; d.z /= b.flat; const float l = std::max(length(d), 1e-6f); V n = d * (1 / l); n.z /= b.flat; const float k = length(n); if (up) *up = n.z / k; return (l - b.r) / k; };
      float away = 1e30f, m = 0, lump = 0, wisp = 0, thin = 0, up = 0, sheet = 0, all = 0;
      for (auto& b : s.balls) away = std::min(away, to(b, nullptr));
      for (auto& b : s.balls) { float u; const float far = (to(b, &u) - away) / s.lumps; m += std::exp(-std::min(far / s.blend, 40.f));
        const float mine = std::exp(-std::min(far / .3f, 40.f)); all += mine, lump += mine * b.lump * std::min(1.f, opt_small * b.r / s.lumps), wisp += mine * b.wisp, thin += mine * b.thin, sheet += mine * b.sheet, up += mine * u; }
      float under = -away + s.blend * s.lumps * std::log(std::max(m, 1.f));
      lump /= all, wisp /= all, thin /= all, up /= all, sheet /= all;
      const V q = p * (1 / tile) + s.place();
      const float high = sat((p.z - s.floor) / (s.top - s.floor));
      const auto wide = noise(q * .21f + V{.3f, .6f, .1f});  // where it grows now, and where it has stopped: over several lumps
      const float lives = sat(wide[0] * 1.5f - .3f + .5f * (high - .5f) + .3f * up);
      wisp = sat(wisp + s.torn * smooth(.65f, .2f, lives) * smooth(.75f, .25f, high) * (1 - sheet));
      auto a = noise(q);
      if (sheet > .01f) { const float along = dot(p, s.wind); const auto b = noise((p - s.wind * (along * .85f)) * (1.6f / tile) + V{.4f, .2f, .9f} + s.place()); a[0] = mix(a[0], b[0], sheet), a[1] = mix(a[1], b[1], sheet); }
      const float amount = lump * mix(.35f, 1.f, smooth(-.6f, .2f, up)) * mix(.6f, 1.1f, lives);
      under += (opt_out - mix(1 - a[0], a[1], wisp)) * opt_coarse * s.lumps * amount;
      const float base = (p.z - s.floor) * 1.4f + (a[1] - .5f) * .5f * s.lumps + (wide[1] - .5f) * .5f * s.lumps, round = .35f * s.lumps;  // flat, a little ragged, its rim rounded
      { const float h = std::max(round - std::abs(under - base), 0.f) / round; under = std::min(under, base) - h * h * round * .25f; }
      g.v[(size_t(z) * g.n[1] + y) * g.n[0] + x] = {under, std::max(away - .45f * s.lumps, 0.f) / g.cell, sat(wisp), thin};
    }
  });
  return g;
}
static const Scene* S;
static const float kFine = 6.13f;
static float opt_wide = .13f;
// How thick it is at p, 0 to 1; `under`: how far below the balls' common surface; `fine` 0 to 1: how much of the finer layer is seen.
static float opt_far = .35f, opt_near = .35f, opt_deep = 1;
static float density_of(V p, const Grid::C4& form, float fine, float* free = nullptr) {
  const Scene& s = *S; const float under = form[0]; if (free) *free = 0;
  if (under <= 0) { if (free) *free = std::max(-under * opt_far, (form[1] - 1) * s.shape.cell); return 0; }
  const float q = under / s.billow, wisp = sat(form[2] + s.wisp), soft = s.soft * (1 + 7 * wisp * wisp);  // in billows
  if (q > s.eat + s.fray + soft) { if (free) *free = (q - s.eat - s.fray - soft) * s.billow * opt_far; return form[3]; }
  const float tile = s.billow * 4;
  p = p * (1 / tile) + s.place();
  const auto a = noise(p);
  float e = s.eat * mix(1 - a[0], a[1], wisp);
  if (q <= e - opt_wide * s.fray) { if (free) *free = (e - opt_wide * s.fray - q) * s.billow * opt_near; return 0; }
  if (fine > 0 && q < e + s.fray + soft + opt_wide * s.fray) {
    const V r{.36f * p.x + .48f * p.y - .8f * p.z, -.8f * p.x + .6f * p.y, .48f * p.x + .64f * p.y + .6f * p.z};
    const auto b = noise(r * kFine + V{.37f, .11f, .71f});
    const float n = mix(kMeanB, kMeanW, wisp);
    e += s.fray * mix(n, mix(1 - b[0], b[1], wisp), fine);
  } else e += s.fray * mix(kMeanB, kMeanW, wisp);
  const float wide = opt_wide * s.fray * (1 - fine);
  return form[3] * sat((q - e + wide) / (soft + 2 * wide));
}
static float density(V p, float fine = 1) { return density_of(p, S->shape.at(p), fine); }

// ---- the phase function: two lobes, by their moments ----
static float hg(float g, float c) { const float d = 1 + g * g - 2 * g * c; return (1 - g * g) / (4 * PI * d * std::sqrt(d)); }
static float draine(float g, float a, float c) { return hg(g, c) * (1 + a * c * c) / (1 + a * (1 + 2 * g * g) / 3); }
static float kG1 = .93f, kW1 = .5f, kG2 = .58f, kA2 = 25;
static float phase(float c) { return kW1 * hg(kG1, c) + (1 - kW1) * draine(kG2, kA2, c); }
constexpr int kL = 200;
static float moment[kL + 1];
static vector<float> cdf_;  // of the second lobe, for sampling
static void make_phase() {
  const int n = 200000;
  vector<double> m(kL + 1);
  for (int i = 0; i < n; ++i) {
    const double t = M_PI * (i + .5) / n, c = std::cos(t), w = 2 * M_PI * std::sin(t) * M_PI / n * phase(c);
    double p0 = 1, p1 = c; m[0] += w, m[1] += w * c;
    for (int l = 2; l <= kL; ++l) { const double p = ((2 * l - 1) * c * p1 - (l - 1) * p0) / l; p0 = p1, p1 = p, m[l] += w * p; }
  }
  for (int l = 0; l <= kL; ++l) moment[l] = float(m[l] / m[0]);
  const int k = 4096; cdf_.resize(k + 1);
  double sum = 0;
  for (int i = 0; i < k; ++i) { cdf_[i] = float(sum); const double c = -1 + 2 * (i + .5) / k; sum += draine(kG2, kA2, float(c)) * 2 * M_PI * 2 / k; }
  for (auto& v : cdf_) v = float(v / sum); cdf_[k] = 1;
  fprintf(stderr, "phase: g %.3f g2 %.3f (sum %.4f)\n", moment[1], moment[2], m[0]);
}
static float sample_phase(Rng& r) {
  if (r.u() < kW1) { const float g = kG1, u = r.u(), q = (1 - g * g) / (1 - g + 2 * g * u); return std::clamp((1 + g * g - q * q) / (2 * g), -1.f, 1.f); }
  const float u = r.u(); const int i = int(std::upper_bound(cdf_.begin(), cdf_.end(), u) - cdf_.begin()) - 1, k = int(cdf_.size()) - 1;
  const int j = std::clamp(i, 0, k - 1); const float a = cdf_[j], b = cdf_[j + 1];
  return std::clamp(-1 + 2 * (j + (b > a ? (u - a) / (b - a) : .5f)) / k, -1.f, 1.f);
}
static V turn(V d, float c, float phi) {
  const V a = std::abs(d.z) < .9f ? V{0, 0, 1} : V{1, 0, 0}, t = norm(cross(a, d)), b = cross(d, t);
  const float s = std::sqrt(std::max(0.f, 1 - c * c));
  return norm(d * c + t * (s * std::cos(phi)) + b * (s * std::sin(phi)));
}
static bool furnace = false;
static V sky(V d) {
  const Scene& s = *S; if (furnace) return {.5f, .5f, .5f};
  if (d.z < 0) return s.ground;
  return mix(s.horizon, s.zenith, d.z);
}
static bool inside(V p, V d, float& t0, float& t1) {
  const Grid& g = S->shape; t0 = 0, t1 = 1e30f;
  for (int k = 0; k < 3; ++k) {
    const float lo = g.low[k], hi = lo + g.n[k] * g.cell, e = std::abs(d[k]) < 1e-12f ? 1e-12f : d[k];
    const float a = (lo - p[k]) / e, b = (hi - p[k]) / e;
    t0 = std::max(t0, std::min(a, b)), t1 = std::min(t1, std::max(a, b));
  }
  return t0 < t1;
}
// The way to the next hit of a photon, or -1.
static float hit(V p, V d, Rng& r) {
  float t, end; if (!inside(p, d, t, end)) return -1;
  while (t < end) {
    const V q = p + d * t; const auto g = S->shape.at(q);
    if (g[0] <= 0) { t += std::max(g[1] - 1, .5f) * S->shape.cell; continue; }
    const float step = -std::log(1 - r.u()) / S->sigma;
    // within half a cell the grid says whether anything is there
    const float most = std::max(.5f, g[1] - 1) * S->shape.cell * 2;
    if (step > most) { t += most; continue; }  // memoryless
    t += step;
    if (t >= end) return -1;
    if (r.u() < density(p + d * t)) return t;
  }
  return -1;
}
static float through(V p, V d, Rng& r) {
  float t, end, left = 1; if (!inside(p, d, t, end)) return 1;
  while (t < end) {
    const V q = p + d * t; const auto g = S->shape.at(q);
    if (g[0] <= 0) { t += std::max(g[1] - 1, .5f) * S->shape.cell; continue; }
    const float step = -std::log(1 - r.u()) / S->sigma, most = std::max(.5f, g[1] - 1) * S->shape.cell * 2;
    if (step > most) { t += most; continue; }
    t += step;
    if (t >= end) break;
    left *= 1 - density(p + d * t);
    if (left < .1f) { if (r.u() > .25f) return 0; left *= 4; }
  }
  return left;
}
struct Px { V c; float a; };
struct Camera { V eye, x, y, z; int w, h;
  Camera(const Scene& s, int w, int h) : eye(s.eye), w(w), h(h) { z = norm(s.look - s.eye); x = norm(cross(z, s.up)); y = cross(x, z); const float k = std::tan(s.fov * PI / 360); y = y * k, x = x * (k * w / h); }
  V dir(float px, float py) const { return norm(z + x * (2 * px / w - 1) + y * (1 - 2 * py / h)); } };
static Px trace(V o, V d, Rng& r, int most) {
  float t = hit(o, d, r);
  if (t < 0) return {{}, 0};
  V l{}; V p = o + d * t, w = S->albedo;
  for (int n = 0; n < most; ++n) {
    l += S->sun * w * (phase(dot(d, S->sun_dir)) * through(p, S->sun_dir, r));  // d goes with the view; light comes from sun_dir and goes to -d: cos between -sun_dir and -d
    d = turn(d, sample_phase(r), 2 * PI * r.u());
    t = hit(p, d, r);
    if (t < 0) { l += sky(d) * w; return {l, 1}; }
    p = p + d * t, w = w * S->albedo;
    if (const float m = std::max({w.x, w.y, w.z}); m < .1f) { if (r.u() > .3f) return {l, 1}; w = w * (1 / .3f); }
  }
  return {l, 1};
}

// ---- the light, on a grid of its own ----
struct Lit {
  int n[3]; V low; float cell;
  vector<float> thick;          // mean density
  vector<std::array<float, 8>> v;    // rgb of the mean light (over 4 pi), depth toward the sun; the flow of light
  template <int C> std::array<float, C> at(V p) const {
    V g = (p - low) * (1 / cell) - V{.5f, .5f, .5f};
    for (int k = 0; k < 3; ++k) g[k] = std::clamp(g[k], 0.f, n[k] - 1.001f);
    const int x = int(g.x), y = int(g.y), z = int(g.z);
    const float a = g.x - x, b = g.y - y, c = g.z - z;
    const auto* o = &v[(size_t(z) * n[1] + y) * n[0] + x];
    const size_t Y = n[0], Z = size_t(n[0]) * n[1];
    std::array<float, C> r;
    for (int i = 0; i < C; ++i)
      r[i] = mix(mix(mix(o[0][i], o[1][i], a), mix(o[Y][i], o[Y + 1][i], a), b), mix(mix(o[Z][i], o[Z + 1][i], a), mix(o[Y + Z][i], o[Y + Z + 1][i], a), b), c);
    return r;
  }
  float mean(V p) const {
    V g = (p - low) * (1 / cell) - V{.5f, .5f, .5f};
    for (int k = 0; k < 3; ++k) { if (g[k] < -.5f || g[k] > n[k] - .5f) return 0; g[k] = std::clamp(g[k], 0.f, n[k] - 1.001f); }
    const int x = int(g.x), y = int(g.y), z = int(g.z);
    const float a = g.x - x, b = g.y - y, c = g.z - z;
    const float* o = &thick[(size_t(z) * n[1] + y) * n[0] + x];
    const size_t Y = n[0], Z = size_t(n[0]) * n[1];
    return mix(mix(mix(o[0], o[1], a), mix(o[Y], o[Y + 1], a), b), mix(mix(o[Z], o[Z + 1], a), mix(o[Y + Z], o[Y + Z + 1], a), b), c);
  }
  float depth(V p, V d) const {  // optical, to the edge
    float t = 0, sum = 0; const float step = cell * opt_step;
    const V hi{low.x + n[0] * cell, low.y + n[1] * cell, low.z + n[2] * cell};
    for (;;) {
      const V q = p + d * (t + .5f * step);
      if (q.x < low.x || q.y < low.y || q.z < low.z || q.x > hi.x || q.y > hi.y || q.z > hi.z) break;
      sum += mean(q), t += step;
    }
    return sum * step * S->sigma;
  }
  float opt_step = 1;
};
static vector<std::pair<V, float>> sky_dirs(int n) {
  vector<std::pair<V, float>> o;
  for (int i = 0; i < n; ++i) { const float z = 1 - 2 * (i + .5f) / n, a = 2.39996323f * i, s = std::sqrt(1 - z * z); o.push_back({{s * std::cos(a), s * std::sin(a), z}, 4 * PI / n}); }
  return o;
}
static Lit light(const Scene& s, float per_cell, int dirs, int rounds, bool verbose, int gathers, const Lit* first = nullptr) {
  Lit o; const Grid& g = s.shape;
  o.cell = g.cell * per_cell;
  for (int k = 0; k < 3; ++k) o.n[k] = std::max(4, int(std::ceil(g.n[k] / per_cell)) + 2), o.low[k] = g.low[k] + .5f * g.n[k] * g.cell - .5f * o.n[k] * o.cell;
  const size_t X = o.n[0], Y = o.n[1], Z = o.n[2], N = X * Y * Z, XY = X * Y;
  o.thick.resize(N), o.v.resize(N);
  const int sub = std::max(2, int(std::ceil(per_cell)));
  parallel(int(Z), [&](int z) { for (size_t y = 0; y < Y; ++y) for (size_t x = 0; x < X; ++x) {
    float t = 0;
    for (int c = 0; c < sub * sub * sub; ++c) t += density(o.low + V{x + (c % sub + .5f) / sub, y + (c / sub % sub + .5f) / sub, z + (c / sub / sub + .5f) / sub} * o.cell);
    t /= sub * sub * sub;
    // Mist that fills a part of a cell lets more through than the same spread evenly over all of it.
    if (const float k = opt("CLUMP", 0) * s.sigma * o.cell * (1 - moment[1]); k > 0 && t > 0) t = -std::log(1 - t * (1 - std::exp(-k))) / k;
    o.thick[z * XY + y * X + x] = t;
  } });
  // Light that is thrown about, as if every throw went anywhere, and as much rarer (similarity). Of all the light at a place,
  // `phi`, what is thrown there leaves the cloud at once by the share of the open directions, by the same sums that say how
  // much of the sky comes in; the rest wanders on from place to place.
  const float g1 = moment[1], h = o.cell;
  V K, W; for (int c = 0; c < 3; ++c) K[c] = 1 - s.albedo[c] * g1, W[c] = s.albedo[c] * (1 - g1) / K[c];  // what is taken from a line for each optical depth, and what of it is thrown
  vector<std::array<float, 3>> in(N), phi(N), beam(N), open(N), D(N);
  const auto ds = sky_dirs(dirs); const float air = opt("AIR", 1);
  parallel(int(Z), [&](int z) { for (size_t y = 0; y < Y; ++y) for (size_t x = 0; x < X; ++x) {
    const size_t i = z * XY + y * X + x; const V p = o.low + V{x + .5f, y + .5f, z + .5f} * o.cell;
    const float tau = o.depth(p, s.sun_dir); o.v[i][3] = tau;
    V sum{}, gone{};
    for (auto& [d, w] : ds) { const float t = o.depth(p, d); const V l = sky(d); for (int c = 0; c < 3; ++c) { const float left = std::exp(-t * K[c]) * w; sum[c] += l[c] * left, gone[c] += left; } }
    for (int c = 0; c < 3; ++c) {
      open[i][c] = gone[c] / (4 * PI), beam[i][c] = s.sun[c] * std::exp(-tau * K[c]), in[i][c] = beam[i][c] + sum[c], phi[i][c] = in[i][c];
      D[i][c] = 1 / (3 * s.sigma * K[c] * o.thick[i] + 3 / (air * h));
    }
  } });
  // Within the cloud light spreads from cell to cell; from one side of a furrow to the other it goes straight, and is told
  // apart from the first by the air it has crossed (`across`). Both together, a few times.
  const float relax = opt("RELAX", 1.7f), thin = opt("GAP", .1f);
  vector<std::array<float, 3>> skies(N), beam_ = beam, r(N), e(N), away(N), first_away(N), sky_away(N), x(N);
  const V hi{o.low.x + o.n[0] * o.cell, o.low.y + o.n[1] * o.cell, o.low.z + o.n[2] * o.cell};
  const auto gd = sky_dirs(int(opt("GDIRS", dirs))); const float step = o.cell * opt("GSTEP", 1);
  if (first == nullptr && opt("SUB", 1) > 1) parallel(int(Z), [&](int z) { for (size_t y = 0; y < Y; ++y) for (size_t x_ = 0; x_ < X; ++x_) { V b{}; for (int k = 0; k < 8; ++k) { const float tau = o.depth(o.low + V{x_ + .25f + .5f * (k & 1), y + .25f + .5f * (k >> 1 & 1), z + .25f + .5f * (k >> 2)} * o.cell, s.sun_dir); for (int c = 0; c < 3; ++c) b[c] += s.sun[c] * std::exp(-tau * K[c]) / 8; } for (int c = 0; c < 3; ++c) beam_[z * XY + y * X + x_][c] = b[c]; } });
  const auto spread = [&](int sweeps) {
    for (int round = 0; round < sweeps; ++round) for (int colour = 0; colour < 2; ++colour)
      parallel(int(Z), [&](int z) { for (size_t y = 0; y < Y; ++y) for (size_t x = (y + z + colour) & 1; x < X; x += 2) {
        const size_t i = z * XY + y * X + x;
        const bool edge[6] = {x == 0, x + 1 == X, y == 0, y + 1 == Y, z == 0, size_t(z) + 1 == Z};
        const size_t j[6] = {i - 1, i + 1, i - X, i + X, i - XY, i + XY};
        if (o.thick[i] <= 0) {  // air: what comes from afar, and from the mist beside it
          for (int c = 0; c < 3; ++c) { float sum = 0, many = 0; for (int n = 0; n < 6; ++n) if (!edge[n] && o.thick[j[n]] > 0) { const float w = o.thick[j[n]]; sum += w * e[j[n]][c], many += w; } e[i][c] = many > 0 ? r[i][c] + (1 - away[i][c]) * sum / many : r[i][c] / std::max(away[i][c], .3f); }
          continue;
        }
        for (int c = 0; c < 3; ++c) {
          const float k = s.sigma * K[c] * o.thick[i] * h * h; float a = k * (1 - W[c] * (1 - away[i][c])), b = k * r[i][c];
          for (int n = 0; n < 6; ++n) if (!edge[n] && o.thick[j[n]] > 0) { const float d = 2 * D[i][c] * D[j[n]][c] / (D[i][c] + D[j[n]][c]); a += d, b += d * e[j[n]][c]; }
          e[i][c] += relax * (b / a - e[i][c]);
        }
      } });
  };
  // what comes to each place on straight ways; only from across the air, or from everywhere
  const auto looked = [&](bool only, bool leaves) {
    parallel(int(Z), [&](int z) { for (size_t y = 0; y < Y; ++y) for (size_t xx = 0; xx < X; ++xx) {
      const size_t i = z * XY + y * X + xx; const V p0 = o.low + V{xx + .5f, y + .5f, z + .5f} * o.cell; V sum{}, gone{}, out{}, sky_sum{}; const int many = leaves || only ? int(opt("SUB", 1)) : 1; int turn_ = 0;
      for (int sub = 0; sub < many; ++sub) for (auto& [d_, w_] : gd) { if (many > 1 && opt("THIN", 0) > 0 && (turn_++ + sub) % int(opt("THIN", 0))) continue; const V d = d_; const float w = w_ / many * std::max(opt("THIN", 0) * (many > 1), 1.f); const V p = many > 1 ? p0 + V{(sub & 1) - .5f, (sub >> 1 & 1) - .5f, (sub >> 2) - .5f} * (.5f * o.cell) : p0; V left{1, 1, 1}, got{}, gap{0, 0, 0}; bool past = !only;
        for (float t = .5f * step;; t += step) {
          const V q = p + d * t; if (q.x < o.low.x || q.y < o.low.y || q.z < o.low.z || q.x > hi.x || q.y > hi.y || q.z > hi.z) break;
          const float m = o.mean(q); if (m <= thin && !past) past = true, gap = left; const float th = m * s.sigma * step; if (th <= 0) continue;
          const auto a = o.at<3>(q); for (int c = 0; c < 3; ++c) { const float took = 1 - std::exp(-th * K[c]); if (past) got[c] += left[c] * took * W[c] * a[c] / (4 * PI); left[c] *= 1 - took; }
          if (left.x + left.y + left.z < .01f) { left = {0, 0, 0}; break; }
        }
        if (!past) gap = left; sum += got * w, gone += gap * (w / (4 * PI)), out += left * (w / (4 * PI)); if (leaves) { V& k_ = sky_sum; k_ += left * sky(d) * w; } if (!only) sum += left * sky(d) * w;
      }
      for (int c = 0; c < 3; ++c) { x[i][c] = sum[c]; if (leaves) skies[i][c] = sky_sum[c], first_away[i][c] = gone[c], sky_away[i][c] = out[c]; }
    } });
  };
  const auto show = [&] { for (size_t i = 0; i < N; ++i) for (int c = 0; c < 3; ++c) o.v[i][c] = std::max(e[i][c], 0.f); };
  if (first) { for (size_t z = 0; z < Z; ++z) for (size_t y = 0; y < Y; ++y) for (size_t x = 0; x < X; ++x) {
    const auto a = first->at<8>(o.low + V{x + .5f, y + .5f, z + .5f} * o.cell); for (int c = 0; c < 3; ++c) e[z * XY + y * X + x][c] = a[4 + c]; } show(); }
  else { looked(true, true); if (opt("SUB", 1) > 1) for (size_t i = 0; i < N; ++i) for (int c = 0; c < 3; ++c) in[i][c] = beam_[i][c] + skies[i][c]; e = in; }
  for (int g = 0; !first; ++g) {
    for (size_t i = 0; i < N; ++i) for (int c = 0; c < 3; ++c) r[i][c] = in[i][c] + x[i][c];
    const bool even = g < int(opt("EVEN", 1)); away = even ? sky_away : first_away; if (even) for (size_t i = 0; i < N; ++i) r[i] = in[i];
    const auto old = e; spread(rounds); show();
    double much = 0, all = 0; for (size_t i = 0; i < N; ++i) if (o.thick[i] > 0) for (int c = 0; c < 3; ++c) much += std::abs(e[i][c] - old[i][c]), all += e[i][c];
    if (verbose) fprintf(stderr, "  look %d: change %.3f\n", g, much / all);
    if (g == int(opt("CROSS", 3))) break;
    looked(true, false);
  }
  for (int g = 0; g < gathers; ++g) { looked(false, false); for (size_t i = 0; i < N; ++i) for (int c = 0; c < 3; ++c) e[i][c] = x[i][c] + beam[i][c]; show(); }
  phi = e;
  if (furnace) { double m[4] = {}, n[4] = {}, res = 0; float lo = 9; for (size_t i = 0; i < N; ++i) { const float v = e[i][0] / (4 * PI * .5f), t = o.thick[i]; const int b = t <= 0 ? 0 : t < .1f ? 1 : t < .9f ? 2 : 3; m[b] += v, n[b]++, lo = std::min(lo, v); if (t > 0) res = std::max<double>(res, std::abs((in[i][0] + x[i][0]) / (4 * PI * .5f) - (gathers ? 1 : away[i][0]))); } fprintf(stderr, "walk furnace: air %.4f thin %.4f part %.4f full %.4f least %.4f, res %.4f\n", m[0] / n[0], m[1] / n[1], m[2] / n[2], m[3] / n[3], lo, res); }
  for (size_t i = 0; i < N; ++i) for (int c = 0; c < 3; ++c) o.v[i][c] = std::max(phi[i][c] - beam[i][c], 0.f), o.v[i][4 + c] = phi[i][c];
  return o;
}
// What the light of a lamp sends toward the eye from a place, for each unit of optical depth there: having come through so
// much cloud on both ways together, `tau`, and turned by an angle. All that is thrown forward again and again on either way is
// in it, by the phase function's moments: exp(-tau (1 - m)) of each is left after tau, of which exp(-tau) was never thrown.
// Each path is counted once, though any of its throws may be taken for the corner: hence the 1 / tau.
struct Beam {
  static constexpr int A = 256, B = 160; static constexpr float kMost = 150;
  vector<float> v;
  Beam() : v(A * B) {
    parallel(B, [&](int b) { const double tau = std::max(kMost * std::pow(b / double(B - 1), 3.), 1e-4), g = moment[1], reach = opt("H", .75f); for (int a = 0; a < A; ++a) {
      const float t = PI * std::pow(a / float(A - 1), 2.f); const double c = std::cos(t);
      double p0 = 1, p1 = c, sum = 0;
      for (int l = 0; l <= kL; ++l) {
        const double p = l == 0 ? 1 : l == 1 ? c : ((2 * l - 1) * c * p1 - (l - 1) * p0) / l;
        if (l >= 2) p0 = p1, p1 = p;
        const double m = moment[l];
        const double much = l == 0 ? std::exp(-tau * (1 - g)) * ((1 - g) + g * (1 - std::exp(-reach * tau)) / (reach * tau)) : (std::exp(-tau * (1 - m)) - std::exp(-tau)) / tau;
        sum += (2 * l + 1) / (4 * M_PI) * p * much;
      }
      v[b * A + a] = float(std::max(0., sum));
    } });
  }
  float at(float tau, float c) const {
    const float x = std::sqrt(std::acos(std::clamp(c, -1.f, 1.f)) / PI) * (A - 1), y = std::cbrt(std::min(tau, kMost * .999f) / kMost) * (B - 1);
    const int i = std::min(int(x), A - 2), j = std::min(int(y), B - 2); const float s = x - i, t = y - j;
    return mix(mix(v[j * A + i], v[j * A + i + 1], s), mix(v[j * A + A + i], v[j * A + A + i + 1], s), t);
  }
};
struct Quality { float step = .5f; int sun = 5; float reach = 1; bool flow = true, fine = true; float octaves = 0; };
static float opt_detail = 0, opt_most = 4.6f, opt_lamp = 1, opt_thrown = 1;
struct Stats { std::atomic<uint64_t> steps{0}, looks{0}; } stats;
static Px walk(V o, V d, const Lit& lit, const Beam& beam, const Quality& Q, float pixel) {
  float t, end; if (!inside(o, d, t, end)) return {{}, 0};
  const Grid& g = S->shape; const float tile = S->billow * 4, least = tile / kFine / 32;
  const float c = dot(d, S->sun_dir);
  // What is thrown forward is taken for not thrown, for light that has been thrown about: it is seen from deeper inside.
  const float g1 = moment[1]; const V A = S->albedo, K{1 - A.x * g1, 1 - A.y * g1, 1 - A.z * g1};
  V l{}; float gone = 0, before = 0; uint64_t steps = 0, looks = 0;
  const V sun = S->sun_dir; const float most = opt_most / std::min({K.x, K.y, K.z});
  const auto fall = [](V k, float t) { return V{std::exp(-k.x * t), std::exp(-k.y * t), std::exp(-k.z * t)}; };
  float near_sun = 0;  // the depth toward the sun as the last place had it
  const auto lamp = [&](V p, float fine, float gone) {
    float tau = 0;
    if (Q.sun > 0 && fine >= 0) {  // close by with every furrow, and from there on by the grid
      const float reach = lit.cell * Q.reach; float s0 = 0, sum = 0;
      for (int k = 0; k < Q.sun; ++k) {
        const float s1 = reach * std::pow((k + 1.f) / Q.sun, 2.f), m = .5f * (s0 + s1);
        const float far = std::max(s1 - s0, 1e-6f);
        sum += density(p + sun * m, sat(fine * smooth(4, 1, far / least))) * (s1 - s0), s0 = s1, ++looks;
      }
      tau = sum * S->sigma + lit.at<4>(p + sun * reach)[3];
    } else tau = lit.at<4>(p)[3];
    near_sun = tau;
    const float all = tau + gone;
    return opt_lamp * S->sun * A * fall(V{1 - A.x, 1 - A.y, 1 - A.z} * g1, all) * beam.at(all, c);
  };
  float last = t; bool gap = true;
  while (t < end && gone < most) {
    const V p = o + d * t; const auto a = g.at(p);
    const bool inner = gone > 4.6f;
    const float foot = t * pixel, want = inner ? std::max(lit.cell * .7f, foot) : std::max(least, foot) * Q.step;
    const float fine = Q.fine && !inner ? smooth(4, 1, foot / least) : 0; float free = 0;
    const float now = density_of(p, a, fine, &free); ++steps; if (a[0] > 0) ++looks;
    if (now <= 0 && before <= 0) { t += std::max(want, free); gap = true; continue; }
    // from the last place to this one the thickness goes in a straight line
    const float from = gap ? t - want : last, wide = t - from, mean = .5f * (now + before) * S->sigma * wide;
    if (mean > 0) {
      const V m = p - d * (.5f * wide); const auto r = lit.at<3>(m);
      l += lamp(m, inner ? -1.f : fine, gone + .5f * mean) * mean;
      const V left = fall(K, gone), took = fall(K, mean); V r_{r[0], r[1], r[2]};
      if (opt_detail > 0) { const V a_ = fall(K, near_sun), b_ = fall(K, lit.at<4>(m)[3]); for (int c = 0; c < 3; ++c) r_[c] = std::max(r_[c] + opt_detail * S->sun[c] * (a_[c] - b_[c]), 0.f); }
      for (int c = 0; c < 3; ++c) l[c] += opt_thrown * left[c] * (1 - took[c]) / K[c] * A[c] * (1 - g1) * r_[c] / (4 * PI);
      gone += mean;
    }
    gap = false, before = now, last = t; if (now <= 0) t += want; else t += std::max(want, std::min(free, std::max(opt_deep / S->sigma, want)));
  }
  const float left = std::exp(-gone); const V deep = fall(K, gone);
  l += sky(d) * V{deep.x - left, deep.y - left, deep.z - left};
  stats.steps += steps, stats.looks += looks;
  return {l, 1 - left};
}

// ---- scenes ----
static void heap(Scene& s, V at, float width, float height, U seed) {
  Rng r(seed);
  struct Up { V at; float r; int level; };
  vector<Up> todo;
  const int n = 7;
  for (int i = 0; i < n; ++i) {
    const float a = 2 * PI * r.u(), q = std::sqrt(r.u()) * .34f * width, rad = width * (.17f + .08f * r.u());
    todo.push_back({at + V{q * std::cos(a), q * std::sin(a) * .8f, rad * .35f}, rad, 0});
  }
  // towers
  for (int i = 0; i < 3; ++i) {
    V p = at + V{(r.u() - .5f) * .4f * width, (r.u() - .5f) * .3f * width, .1f * height}; float rad = width * .2f; const float top = height * (.65f + .35f * r.u());
    while (p.z + rad < at.z + top) { todo.push_back({p, rad, 0}); p += V{(r.u() - .5f) * rad * .8f, (r.u() - .5f) * rad * .8f, rad * (.55f + .3f * r.u())}, rad *= .9f; }
  }
  for (size_t i = 0; i < todo.size(); ++i) {
    const Up u = todo[i]; s.balls.push_back({u.at, u.r});
    if (u.level == int(opt("LEVELS", 1))) continue;
    const int kids = u.level == 0 ? 9 : 5;
    for (int k = 0; k < kids; ++k) {
      const float z = -.1f + 1.1f * r.u(), a = 2 * PI * r.u(), q = std::sqrt(std::max(0.f, 1 - z * z)), rad = u.r * (.34f + .2f * r.u());
      todo.push_back({u.at + V{q * std::cos(a), q * std::sin(a), z} * (u.r * .82f), rad, u.level + 1});
    }
  }
  s.floor = at.z, s.floor_soft = height * .06f;
}
static V toward(float az, float el) { az *= PI / 180, el *= PI / 180; return {std::cos(el) * std::sin(az), std::cos(el) * std::cos(az), std::sin(el)}; }
static std::map<std::string, std::function<void(Scene&)>> scenes = {
  {"heap", [](Scene& s) {  // a heap cloud 1 km wide, the sun behind it to the right
    heap(s, {0, 0, 0}, 1000, 750, 4); s.billow = 110; s.sigma = .2f;
    s.eye = {0, -2600, -500}, s.look = {0, 0, 330}, s.fov = 23; s.sun_dir = toward(25, 40), s.sun = V{1, .96f, .9f} * 6.f; s.exposure = .5f; } },
  {"side", [](Scene& s) { scenes.at("heap")(s); s.sun_dir = toward(110, 35); } },
  {"front", [](Scene& s) { scenes.at("heap")(s); s.sun_dir = toward(200, 45); } },
  {"dusk", [](Scene& s) { scenes.at("heap")(s); s.sun_dir = toward(75, 4), s.sun = V{1, .5f, .2f} * 4.f; s.zenith = {.05f, .08f, .2f}, s.horizon = {.5f, .3f, .2f}, s.ground = {.03f, .03f, .03f}; s.exposure = 1.6f; } },
};

#include "kinds.h"
struct Pic { int w, h; vector<V> v; vector<float> a; vector<V> raw; };
static float film(float x) { x = std::max(x, 0.f) * .8f; float y = sat(x * (2.51f * x + .03f) / (x * (2.43f * x + .59f) + .14f)); return y <= .0031308f ? 12.92f * y : 1.055f * std::pow(y, 1 / 2.4f) - .055f; }
static Pic pic(const std::string& name) {  // as shown, 0 to 1
  FILE* f = fopen(name.c_str(), "rb"); if (!f) { fprintf(stderr, "no %s\n", name.c_str()); exit(1); }
  Pic p; int head[2]; float e; if (fread(head, 4, 2, f) != 2 || fread(&e, 4, 1, f) != 1) exit(1);
  const size_t n = size_t(head[0]) * head[1]; vector<float> a(4 * n), g(3 * n); if (fread(a.data(), 4, 4 * n, f) != 4 * n || fread(g.data(), 4, 3 * n, f) != 3 * n) exit(1); fclose(f);
  p.w = head[0], p.h = head[1], p.v.resize(n), p.a.resize(n);
  p.raw.resize(n);
  for (size_t i = 0; i < n; ++i) { const float o = a[4 * i + 3]; p.a[i] = o; for (int c = 0; c < 3; ++c) p.raw[i][c] = (a[4 * i + c] + g[3 * i + c] * (1 - o)) * e, p.v[i][c] = film(p.raw[i][c]); }
  return p;
}
static void put(const std::string& name, const vector<Pic>& all, bool across) {
  int w = 0, h = 0; for (auto& p : all) across ? (w += p.w, h = std::max(h, p.h)) : (h += p.h, w = std::max(w, p.w));
  vector<unsigned char> b(size_t(w) * h * 3); int at = 0;
  for (auto& p : all) { for (int y = 0; y < p.h; ++y) for (int x = 0; x < p.w; ++x) for (int c = 0; c < 3; ++c) b[3 * (size_t(across ? y : y + at) * w + (across ? x + at : x)) + c] = (unsigned char)(sat(p.v[size_t(y) * p.w + x][c]) * 255 + .5f); at += across ? p.w : p.h; }
  FILE* f = fopen(name.c_str(), "wb"); fprintf(f, "P6 %d %d 255\n", w, h), fwrite(b.data(), 1, b.size(), f), fclose(f);
}
static Pic error(const Pic& r, const Pic& q, const char* name) {  // around grey, over 3 x 3 px, 4 times as strong; and in numbers, by blocks of 4
  Pic d = r; for (int y = 0; y < r.h; ++y) for (int x = 0; x < r.w; ++x) { V s{}, t{}; int n = 0; for (int j = std::max(y - 2, 0); j <= std::min(y + 2, r.h - 1); ++j) for (int i = std::max(x - 2, 0); i <= std::min(x + 2, r.w - 1); ++i) s += q.raw[size_t(j) * r.w + i], t += r.raw[size_t(j) * r.w + i], ++n; for (int c = 0; c < 3; ++c) d.v[size_t(y) * r.w + x][c] = .5f + 4 * (film(s[c] / n) - film(t[c] / n)); }
  double sum = 0; V mean{}; int many = 0; vector<float> all;
  for (int y = 0; y + 4 <= r.h; y += 4) for (int x = 0; x + 4 <= r.w; x += 4) { V s{}, t{}; float a = 0; for (int k = 0; k < 16; ++k) { const size_t i = size_t(y + k / 4) * r.w + x + k % 4; s += q.raw[i], t += r.raw[i], a += r.a[i]; }
    if (a < 1) continue; for (int c = 0; c < 3; ++c) s[c] = 255 * (film(s[c] / 16) - film(t[c] / 16)); mean += s, sum += dot(s, s) / 3, ++many; for (int c = 0; c < 3; ++c) all.push_back(std::abs(s[c])); }
  std::nth_element(all.begin(), all.begin() + all.size() * 99 / 100, all.end());
  double ar = 0, aq = 0, ad = 0; for (size_t i = 0; i < r.a.size(); ++i) ar += r.a[i], aq += q.a[i], ad += r.a[i] > .1f && r.a[i] < .9f ? q.a[i] - r.a[i] : 0; int edge = 0; for (float a : r.a) edge += a > .1f && a < .9f;
  printf("cover %.0f, %.0f px, at edges %.3f; ", ar, aq, ad / std::max(edge, 1));
  printf("%s: rms %.1f, mean %.1f %.1f %.1f, 99 of 100 %.1f\n", name, std::sqrt(sum / many), mean.x / many, mean.y / many, mean.z / many, all[all.size() * 99 / 100]);
  return d;
}
static void more_scenes() {
  scenes["storm"] = [](Scene& s) {  // 40 km across, from 60 km away and above it, the sun 4 degrees up
    Rng r(11);
    for (int i = 0; i < 26; ++i) { const float a = 2 * PI * r.u(), q = std::sqrt(r.u()) * 7000; s.balls.push_back({{q * std::cos(a), q * std::sin(a), 1500 + 1800 * r.u()}, 1500 + 1200 * r.u()}); }
    for (int i = 0; i < 9; ++i) s.balls.push_back({{(r.u() - .5f) * 2500, (r.u() - .5f) * 2500, 3000 + i * 1000.f}, 2600 + 700 * r.u()});
    for (int i = 0; i < 90; ++i) { const float a = 2 * PI * r.u(), q = std::sqrt(r.u()); s.balls.push_back({{q * 15000 * std::cos(a) + 5000 * q, q * 12000 * std::sin(a), 11800 + 300 * r.u()}, 1700 - 800 * q}); }
    for (int i = 0; i < 6; ++i) s.balls.push_back({{(r.u() - .5f) * 3500, (r.u() - .5f) * 3500, 12900 + 500 * r.u()}, 1000 + 500 * r.u()});
    s.floor = 600, s.floor_soft = 300; s.billow = 1500; s.sigma = .012f;
    s.eye = {-16000, -62000, 34000}, s.look = {1000, 0, 7000}, s.fov = 34; s.sun_dir = toward(-60, 5), s.sun = V{1, .62f, .34f} * 5.f;
    s.zenith = {.03f, .05f, .12f}, s.horizon = {.12f, .12f, .16f}, s.ground = {.012f, .016f, .03f}; s.exposure = 1.2f; };
  scenes["layer"] = [](Scene& s) {  // a deck of clouds, the camera a little above it, low sun ahead
    Rng r(5);
    for (int j = 0; j < 22; ++j) for (int i = 0; i < 22; ++i) if (r.u() < .85f) s.balls.push_back({{(i - 10.5f + r.u()) * 150, (j - 2 + r.u()) * 150, 20 * r.u()}, 85 + 60 * r.u()});
    s.floor = -60, s.floor_soft = 20; s.billow = 80; s.sigma = .12f;
    s.eye = {0, -420, 210}, s.look = {60, 800, 60}, s.fov = 55; s.sun_dir = toward(20, 18), s.sun = V{1, .85f, .66f} * 5.f; s.exposure = .7f; };
  scenes["puff"] = [](Scene& s) {  // a little cloud of four balls, as a cartoon has it, in units of its own
    s.balls = {{{0, 0, .1f}, 1.f}, {{-1.15f, .1f, -.1f}, .75f}, {{1.1f, -.1f, -.05f}, .8f}, {{.35f, -.3f, .75f}, .7f}};
    s.floor = -.55f, s.floor_soft = .05f; s.billow = .45f; s.sigma = 40;
    s.eye = {0, -9, .3f}, s.look = {0, 0, .2f}, s.fov = 26; s.sun_dir = toward(150, 50), s.sun = V{1, .97f, .92f} * 5.f; s.exposure = .8f; };
  scenes["plume"] = [](Scene& s) {  // dark smoke that rises and leans
    Rng r(8);
    for (int i = 0; i < 34; ++i) { const float t = i / 33.f; s.balls.push_back({{60 * t * t + 9 * t * (r.u() - .5f) * 2, 9 * t * (r.u() - .5f) * 2, 3 + 90 * t}, 3 + 15 * t * (.75f + .5f * r.u())}); }
    s.billow = 9; s.sigma = .5f; s.albedo = {.72f, .68f, .62f}; s.wisp = .35f;
    s.eye = {30, -230, 30}, s.look = {30, 0, 55}, s.fov = 32; s.sun_dir = toward(130, 35), s.sun = V{1, .95f, .85f} * 6.f; s.exposure = .9f; };
}
int main(int argc, char** argv) {
  more_scenes(), kinds(); opt_coarse = opt("COARSEN", opt_coarse), opt_small = opt("SMALL", opt_small), opt_detail = opt("DETAIL", 0), opt_lamp = opt("LAMP", 1), opt_far = opt("FAR", opt_far), opt_near = opt("NEAR", opt_near), opt_deep = opt("DEEP", opt_deep), opt_thrown = opt("THROWN", 1), opt_out = opt("OUT", opt_out); opt_wide = opt("WIDE", opt_wide);
  if (std::string(argv[1]) == "pic") { vector<Pic> p; for (int k = 3; k < argc; ++k) p.push_back(pic(argv[k])); const int c = int(opt("COLS", 2)); vector<Pic> rows; for (size_t k = 0; k < p.size(); k += c) { Pic row{p[k].w * c, p[k].h}; row.v.resize(size_t(row.w) * row.h); for (int i = 0; i < c && k + i < p.size(); ++i) for (int y = 0; y < row.h; ++y) for (int x = 0; x < p[k].w; ++x) row.v[size_t(y) * row.w + i * p[k].w + x] = p[k + i].v[size_t(y) * p[k].w + x]; rows.push_back(row); } put(argv[2], rows, false); return 0; }  // pic out.ppm a.bin ...
  if (std::string(argv[1]) == "cmp") {  // cmp out.ppm ref.bin a.bin ...: a row for each pair
    vector<Pic> rows; for (int k = 3; k + 1 < argc; k += 2) { const Pic r = pic(argv[k]), q = pic(argv[k + 1]); const Pic e = error(r, q, argv[k + 1]); put("row.ppm", {r, q, e}, true); Pic row{3 * r.w, r.h}; row.v.resize(size_t(row.w) * row.h); for (int y = 0; y < r.h; ++y) for (int x = 0; x < row.w; ++x) row.v[size_t(y) * row.w + x] = (x < r.w ? r : x < 2 * r.w ? q : e).v[size_t(y) * r.w + x % r.w]; rows.push_back(row); }
    put(argv[2], rows, false); return 0;
  }
  const std::string mode = argv[1], name = argv[2], out = argv[3];
  const int w = argc > 4 ? atoi(argv[4]) : 480, h = w * 9 / 16; const int spp = argc > 5 ? atoi(argv[5]) : 64;
  kG1 = opt("G1", kG1), kW1 = opt("W1", kW1);
  make_noise(), make_phase();
  Scene s; s.lumps = 0, scenes.at(name)(s);
  if (!s.lumps) s.lumps = 1.5f * s.billow, s.billow = s.lumps / 5;  // the first study's
  s.exposure *= opt("EXPOSE", 1), s.sigma *= opt("SIGMA", 1), s.eat = opt("EAT", s.eat), s.fray = opt("FRAY", s.fray), s.soft = opt("SOFT", s.soft), s.wisp = opt("WISP", s.wisp), s.billow *= opt("BILLOW", 1), s.lumps *= opt("LUMPS", 1), s.blend = opt("BLEND", s.blend), s.torn = opt("TORN", s.torn);
  s.top = s.floor; for (auto& b : s.balls) (void)b; for (auto& b : s.balls) s.top = std::max(s.top, b.at.z + b.r * b.flat);
  furnace = opt("FURNACE", 0) > 0; s.fov /= opt("ZOOM", 1); s.look.z += opt("LOOKZ", 0), s.look.x += opt("LOOKX", 0);
  s.sun = s.sun * opt("SUNK", 1), s.zenith = s.zenith * opt("SKYK", 1), s.horizon = s.horizon * opt("SKYK", 1), s.ground = s.ground * opt("SKYK", 1);
  S = &s; s.shape = grid_of(s, opt("CELLS", 160));
  fprintf(stderr, "%zu balls, grid %d %d %d of %.1f m\n", s.balls.size(), s.shape.n[0], s.shape.n[1], s.shape.n[2], s.shape.cell);
  if (mode == "dress") {  // dress <scene> engine.gpu out.bin: the engine's light and cover, with this scene's sky behind
    FILE* f = fopen(argv[3], "rb"); int head[2]; if (!f || fread(head, 4, 2, f) != 2) return 1; const size_t n = size_t(head[0]) * head[1];
    vector<float> a(4 * n); if (fread(a.data(), 16, n, f) != n) return 1; fclose(f); const Camera cam(s, head[0], head[1]);
    f = fopen(argv[4], "wb"); fwrite(head, 4, 2, f), fwrite(&s.exposure, 4, 1, f), fwrite(a.data(), 16, n, f);
    for (int y = 0; y < head[1]; ++y) for (int x = 0; x < head[0]; ++x) { const V b = sky(cam.dir(x + .5f, y + .5f)); fwrite(&b, 12, 1, f); } fclose(f); return 0;
  }
  if (mode == "scene") {  // as text, for the engine's own test: what it is, and its balls
    FILE* f = fopen(out.c_str(), "w"); const auto v3 = [&](V v) { fprintf(f, "%.9g %.9g %.9g\n", v.x, v.y, v.z); };
    fprintf(f, "%.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", s.fov * PI / 180, s.sigma, s.billow, s.lumps, s.torn, s.floor, s.wind.x, s.wind.y); v3(s.place()); v3(s.eye), v3(s.look), v3(s.albedo), v3(s.sun_dir), v3(s.sun), v3(s.zenith), v3(s.horizon), v3(s.ground);
    fprintf(f, "%zu\n", s.balls.size()); for (auto& b : s.balls) fprintf(f, "%.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g %.9g\n", b.at.x, b.at.y, b.at.z, b.r, b.flat, b.lump, std::min(b.wisp + s.wisp, 1.f), b.thin, b.sheet); fclose(f); return 0;
  }
  const Camera cam(s, w, h); vector<std::array<float, 4>> px(w * h); vector<std::array<float, 3>> behind(w * h);
  const auto t0 = std::chrono::steady_clock::now(); const auto since = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); };
  if (mode == "probe") {  // along the line of sight of the pixel PX PY: all light at each place, by the grid and traced
    const int how = int(opt("COARSE", 0)), rounds = int(opt("ROUNDS", 60));
    Lit first; if (how) first = light(s, opt("LIT", 2) * how, 14, rounds, false, 0);
    const Lit lit = light(s, opt("LIT", 2), 14, how ? 0 : rounds, false, int(opt("GATHER", 1)), how ? &first : nullptr);
    const V d = cam.dir(opt("PX", 0) + .5f, opt("PY", 0) + .5f); const float K = 1 - moment[1];
    float t, end; if (!inside(cam.eye, d, t, end)) return 0; float gone = 0, step = .25f * s.shape.cell; int n = 0;
    float last = -1;
    for (; t < end && gone < 20; t += step) { const float m = density(cam.eye + d * t); gone += m * s.sigma * step; if (m <= 0 || gone < last + 1.5f) continue; last = gone; ++n;
      const V p = cam.eye + d * t; const auto g = lit.at<8>(p); std::array<V, 64> got{}; const int per = int(opt("PATHS", 400));
      parallel(64, [&](int j) { Rng r(j * 911 + 17 + n * 7919); for (int k = 0; k < per; ++k) { const float z = 2 * r.u() - 1, a = 2 * PI * r.u(), q = std::sqrt(1 - z * z); const V w{q * std::cos(a), q * std::sin(a), z}; const Px x = trace(p, w, r, 20000); got[j] += (x.c + sky(w) * (1 - x.a)) * (4 * PI / per / 64) + s.sun * (through(p, s.sun_dir, r) / per / 64); } });
      V all{}; for (auto& v : got) all += v; const float direct = s.sun.x * std::exp(-K * g[3]);
      printf("t %.0f gone %.1f thick %.2f, cell %.2f, sun depth %.0f | grid %.2f + sun %.2f = %.2f %.2f | coarse %.2f | traced %.2f %.2f\n", t, gone, m, lit.mean(p), g[3], g[0], direct, g[0] + direct, g[2] + s.sun.z * std::exp(-K * g[3]), how ? first.at<8>(p)[4] : 0.f, all.x, all.z); }
    return 0;
  }
  if (mode == "ref") {
    const int most = int(opt("ORDERS", 20000));
    parallel(h, [&](int y) { for (int x = 0; x < w; ++x) { Rng r(uint64_t(y) * w + x + 7777777ull * uint64_t(opt("SEED", 0))); V c{}; float a = 0;
      for (int k = 0; k < spp; ++k) { const Px p = trace(cam.eye, cam.dir(x + r.u(), y + r.u()), r, most); c += p.c, a += p.a; }
      px[y * w + x] = {c.x / spp, c.y / spp, c.z / spp, a / spp}; } });
  } else {
    const int how = int(opt("COARSE", 0)), gathers = int(opt("GATHER", 1)), dirs = int(opt("DIRS", 14)), rounds = int(opt("ROUNDS", 60));
    Lit first; if (how) first = light(s, opt("LIT", 2) * how, dirs, rounds, true, int(opt("FIRSTLOOK", 0)));
    const Lit lit = light(s, opt("LIT", 2), dirs, how ? int(opt("AFTER", 0)) : rounds, true, gathers, how ? &first : nullptr);
    fprintf(stderr, "light %d %d %d in %.1f s\n", lit.n[0], lit.n[1], lit.n[2], since());
    const Beam beam; Quality q; q.step = opt("STEP", 3), q.sun = int(opt("SUN", 1)), q.reach = opt("REACH", .5f), q.flow = opt("FLOW", 1) > 0;
    const float pixel = 2 * std::tan(s.fov * PI / 360) / h * opt("FOOT", 1); const int k = std::max(1, int(std::sqrt(spp)));
    parallel(h, [&](int y) { for (int x = 0; x < w; ++x) { V c{}; float a = 0;
      for (int j = 0; j < k * k; ++j) { const Px p = walk(cam.eye, cam.dir(x + (j % k + .5f) / k, y + (j / k + .5f) / k), lit, beam, q, pixel); c += p.c, a += p.a; }
      px[y * w + x] = {c.x / (k * k), c.y / (k * k), c.z / (k * k), a / (k * k)}; } });
    fprintf(stderr, "steps a line %.1f, looks %.1f\n", double(stats.steps) / (double(w) * h * k * k), double(stats.looks) / (double(w) * h * k * k));
  }
  for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) { const V b = sky(cam.dir(x + .5f, y + .5f)); behind[y * w + x] = {b.x, b.y, b.z}; }
  FILE* f = fopen(out.c_str(), "wb"); const int head[2] = {w, h}; const float e = s.exposure;
  fwrite(head, 4, 2, f), fwrite(&e, 4, 1, f), fwrite(px.data(), 16, px.size(), f), fwrite(behind.data(), 12, behind.size(), f), fclose(f);
  fprintf(stderr, "%s %s %.1f s\n", mode.c_str(), name.c_str(), since());
}
