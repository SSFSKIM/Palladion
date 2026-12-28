// The places of the lens and the shutter that engine.lens asks from (cpp/render/view3d/src/lens_places.inc, which table.py writes from what this
// finds): N for each of 4 x 4 pixels, so that what the mean over any window of 4 x 4 sees of an edge is as true as can be, at every disc and way.
// The error is that of the mean's transform against an even disc's, over the frequencies that a picture shows, with 1 for places at random.
//
//   c++ -std=c++20 -O3 -march=native -o anneal shaders/view3d/lens_places/anneal.cpp
//   anneal N FROM SECONDS SEED HEAT OUT KIND
//
// FROM: a file to go on from, or a name that isn't there for places at random. HEAT: .3 at first and .03 to go on. KIND: 0 where every pixel asks, 1
// one of 2 x 2, 2 one of 4 x 4. The table's were searched for 20 to 40 minutes each, from several seeds.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <numbers>
#include <random>
#include <vector>
#include <cstring>
using U = std::uint32_t;
constexpr double kPi = std::numbers::pi;
constexpr int kPhases = 16;
static int kind = 0, N = 8, M = 128;  // of a pixel, of all
struct Config { double r, vx, vy, weight; };
struct P { float x, y, t; };
// frequencies of all configs, flat
static std::vector<float> wx, wy, ox, oy, ot, gain;  // over the pixels; over the lens (r w); over the moment (w.v); weight
static std::vector<float> ideal, qr[16][16], qi[16][16];   // qr[phase][pixel]
static std::vector<int> begin_;
static std::vector<Config> configs;
static void setup() {
  using A = std::array<double, 3>;
  std::vector<A> still, moving;  // radius and weight; radius, way, its direction: in the class's own pixels
  if (kind == 0) still = {A{.8, .5}, A{1.3, 1}, A{2, 1}, A{2.8, 1}, A{3.8, 1}, A{5, 1}, A{6.6, 1}, A{9, .7}, A{14, .4}, A{24, .3}}, moving = {A{0, 5, .3}, A{0, 12, 1.9}, A{1.3, 3, 1.1}, A{1.3, 6, 2.7}, A{2.8, 4, .6}, A{2.8, 9, 2.1}, A{5, 6, 1.6}, A{5, 14, .1}, A{6.6, 9, 2.4}};
  if (kind == 1) still = {A{2.5, .7}, A{3.1, 1}, A{4, 1}, A{5.2, 1}, A{6.8, 1}, A{9, 1}, A{13, .6}, A{22, .4}}, moving = {A{3.1, 2, .3}, A{3.1, 5, 1.8}, A{4, 3, 1.1}, A{5.2, 4, 2.6}, A{5.2, 8, .7}, A{9, 6, 2.1}};
  if (kind == 2) still = {A{4, 1}, A{5.2, 1}, A{6.8, 1}, A{9, 1}, A{12, 1}, A{17, .7}, A{28, .5}}, moving = {A{4, 2, .3}, A{5.2, 3, 1.8}, A{6.8, 4, 1.1}, A{12, 4, 2.6}};
  if (kind == 3) still = {A{3, .7}, A{3.8, 1}, A{5, 1}, A{6.6, 1}, A{9, 1}, A{14, .5}, A{24, .3}}, moving = {A{3.8, 4, .3}, A{3.8, 10, 1.9}, A{5, 6, 1.1}, A{5, 14, 2.6}, A{6.6, 9, .7}, A{9, 12, 2.2}};
  for (auto [r, w, _] : still) configs.push_back({r, 0, 0, w});
  for (auto [r, v, a] : moving) configs.push_back({r, v * std::cos(a), v * std::sin(a), .35});
  double all = 0;
  for (auto& c : configs) all += c.weight;
  for (auto& c : configs) {
    begin_.push_back(int(wx.size()));
    const double step = kind == 1 ? 2 : kind == 2 ? 4 : 1, L = std::exp2(std::round(std::log2(std::max(std::sqrt(kPi / M) * c.r * step, 1.)))) / step;
    std::vector<double> g, id;
    double norm = 0;
    const int nm = 28, na = 14;
    const std::size_t first = wx.size();
    for (int m = 0; m < nm; ++m)
      for (int a = 0; a < na; ++a) {
        const double w = (m + .5) / nm * 2 * kPi / L, th = kPi * (a + (m % 2 ? .25 : .75) + .1) / na, x = w * std::cos(th), y = w * std::sin(th);
        const auto sinc = [](double u) { return std::abs(u) < 1e-6 ? 1. : std::sin(u) / u; };
        const double W = std::pow(sinc(x * L / 2) * sinc(y * L / 2), 2);
        const double I = sinc(2 * x) * sinc(2 * y) * sinc(x / 2) * sinc(y / 2) * (c.r > 0 ? 2 * j1(c.r * w) / (c.r * w) : 1) * sinc((x * c.vx + y * c.vy) / 2);
        wx.push_back(float(x)), wy.push_back(float(y)), ox.push_back(float(x * c.r)), oy.push_back(float(y * c.r)), ot.push_back(float(x * c.vx + y * c.vy));
        ideal.push_back(float(I)), g.push_back(W * W);
        norm += W * W * (1 - I * I) / M;
      }
    for (double v : g) gain.push_back(float(v / norm / kPhases * c.weight / all));
    (void)first;
  }
  // The mean over the pixels as lens.slang's softOf has it, from where one of the picture lies among those that ask.
  const int subs = kind == 1 ? 2 : kind == 2 ? 4 : 1;
  for (int f = 0; f < 16; ++f) {
    const double ux = f % 4 + (f / 4 % subs + .5) / subs, uy = f / 4 + ((f + f / 4) % subs + .5) / subs;
    for (int p = 0; p < 16; ++p) {
      qr[f][p].assign(wx.size(), 0), qi[f][p].assign(wx.size(), 0);
      for (int ty = -1; ty < 2; ++ty) for (int tx = -1; tx < 2; ++tx) {
        const double jx = p % 4 + 4 * tx, jy = p / 4 + 4 * ty;
        const auto has = [](double j, double u) { return std::max(std::min(j + 1, u + 2) - std::max(j, u - 2), 0.); };
        const double w = has(jx, ux) * has(jy, uy), x = jx + .5 - ux, y = jy + .5 - uy;
        if (w > 0) for (std::size_t k = 0; k < wx.size(); ++k) qr[f][p][k] += float(w * std::cos(wx[k] * x + wy[k] * y)), qi[f][p][k] += float(w * std::sin(wx[k] * x + wy[k] * y));
      }
    }
  }
}
static std::vector<float> sr[16], si[16];
static inline void phasor(const P& p, float* c, float* s) {
  const std::size_t n = wx.size();
  for (std::size_t k = 0; k < n; ++k) {
    const float a = ox[k] * p.x + oy[k] * p.y + ot[k] * (p.t - .5f);
    c[k] = std::cos(a), s[k] = std::sin(a);
  }
}
static double energy(std::vector<double>* each = nullptr) {
  double e = 0;
  const std::size_t n = wx.size();
  if (each) each->assign(configs.size(), 0);
  for (int f = 0; f < 16; ++f) {
    float sum = 0;
    const float *a = sr[f].data(), *b = si[f].data(), *g = gain.data(), *i = ideal.data();
    if (!each) { for (std::size_t k = 0; k < n; ++k) { const float x = a[k] / float(M) - i[k], y = b[k] / float(M); sum += g[k] * (x * x + y * y); } e += sum; }
    else for (std::size_t c = 0; c < configs.size(); ++c) for (std::size_t k = begin_[c]; k < (c + 1 < configs.size() ? std::size_t(begin_[c + 1]) : n); ++k) { const float x = a[k] / float(M) - i[k], y = b[k] / float(M); (*each)[c] += g[k] * (x * x + y * y); }
  }
  return e;
}
static void whole(const std::vector<P>& at) {
  const std::size_t n = wx.size();
  std::vector<float> c(n), s(n);
  for (int f = 0; f < 16; ++f) sr[f].assign(n, 0), si[f].assign(n, 0);
  for (int k = 0; k < M; ++k) {
    phasor(at[k], c.data(), s.data());
    for (int f = 0; f < 16; ++f) { const auto &a = qr[f][k / N], &b = qi[f][k / N]; for (std::size_t q = 0; q < n; ++q) sr[f][q] += a[q] * c[q] - b[q] * s[q], si[f][q] += a[q] * s[q] + b[q] * c[q]; }
  }
}
static double anew(const std::vector<P>& at, const int* which, int n_, const std::vector<float>* was, std::vector<float>* to, std::vector<float>* tr, std::vector<float>* ti) {
  // The sums with the places `which` changed; was/to: their phasors (cos, sin) before and after.
  const std::size_t n = wx.size();
  double e = 0;
  for (int f = 0; f < 16; ++f) {
    float* __restrict x = tr[f].data(); float* __restrict y = ti[f].data();
    std::memcpy(x, sr[f].data(), n * 4), std::memcpy(y, si[f].data(), n * 4);
    for (int j = 0; j < n_; ++j) {
      const float *a = qr[f][which[j] / N].data(), *b = qi[f][which[j] / N].data(), *c0 = was[2 * j].data(), *s0 = was[2 * j + 1].data(), *c1 = to[2 * j].data(), *s1 = to[2 * j + 1].data();
      for (std::size_t q = 0; q < n; ++q) { const float c = c1[q] - c0[q], s = s1[q] - s0[q]; x[q] += a[q] * c - b[q] * s, y[q] += a[q] * s + b[q] * c; }
    }
    float sum = 0;
    const float *g = gain.data(), *i = ideal.data(), m = 1.f / float(M);
    for (std::size_t k = 0; k < n; ++k) { const float u = x[k] * m - i[k], v = y[k] * m; sum += g[k] * (u * u + v * v); }
    e += sum;
  }
  (void)at;
  return e;
}
int main(int argc, char** argv) {
  N = std::atoi(argv[1]), M = 16 * N;
  const double seconds = std::atof(argv[3]);
  std::mt19937_64 rng(std::atoi(argv[4]));
  std::vector<P> at(M);  // by the pixel, y * 4 + x
  if (argc > 7) kind = std::atoi(argv[7]);
  const char* from = argv[2];  // "now": the table as it was; else a file
  if (FILE* in = std::fopen(from, "r")) { for (P& p : at) if (std::fscanf(in, "%f %f %f", &p.x, &p.y, &p.t) != 3) return 2; std::fclose(in); }
  else {
    std::vector<int> t(M);
    for (int k = 0; k < M; ++k) t[k] = k;
    std::shuffle(t.begin(), t.end(), rng);
    std::vector<int> o = t;
    std::shuffle(o.begin(), o.end(), rng);
    for (int k = 0; k < M; ++k) { const double r = std::sqrt((k + .5) / M), a = k * 2.399963229728653; at[o[k]] = {float(r * std::cos(a)), float(r * std::sin(a)), 0}; }
    for (int k = 0; k < M; ++k) at[k].t = (float(t[k]) + .5f) / float(M);
  }
  setup();
  whole(at);
  std::vector<double> each;
  double e = energy();
  energy(&each);
  const auto tell = [&](const char* what) {
    energy(&each);
    double all = 0;
    for (auto& c : configs) all += c.weight;
    std::printf("%s %.4f:", what, e);
    for (std::size_t c = 0; c < configs.size(); ++c) std::printf(" %.3f", each[c] * all / configs[c].weight);
    std::printf("\n"), std::fflush(stdout);
  };
  tell("before");
  if (seconds <= 0) return 0;
  const std::size_t n = wx.size();
  std::vector<float> was[4], to[4], tr[16], ti[16];
  for (auto& v : was) v.resize(n);
  for (auto& v : to) v.resize(n);
  for (int f = 0; f < 16; ++f) tr[f].resize(n), ti[f].resize(n);
  std::uniform_real_distribution<double> u(0, 1);
  const auto begin = std::chrono::steady_clock::now();
  const double hot = std::atof(argv[5]) * e / M, cold = hot * 1e-3;
  double part = 0, best = e;
  std::vector<P> kept = at;
  std::uint64_t turns = 0;
  for (;; ++turns) {
    if (turns % 64 == 0) { part = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count() / seconds; if (part >= 1) break; }
    const double heat = hot * std::pow(cold / hot, part);
    int which[2]; int count;
    P next[2];
    const double kind = u(rng);
    if (kind < .45) {  // one goes elsewhere
      which[0] = int(rng() % M), count = 1, next[0] = at[which[0]];
      const double far = std::pow(10., -2.6 + 2.4 * u(rng) * (1 - .6 * part)), a = 2 * kPi * u(rng);
      double x = next[0].x + far * std::cos(a), y = next[0].y + far * std::sin(a);
      if (const double r = std::hypot(x, y); r > .998) x *= .998 / r, y *= .998 / r;
      next[0].x = float(x), next[0].y = float(y);
    } else {
      which[0] = int(rng() % M), which[1] = int(rng() % M), count = 2;
      if (which[0] == which[1]) continue;
      next[0] = at[which[0]], next[1] = at[which[1]];
      if (kind < .7) std::swap(next[0].x, next[1].x), std::swap(next[0].y, next[1].y); else if (kind < .9) std::swap(next[0].t, next[1].t); else { if (which[0] / N == which[1] / N) continue; std::swap(next[0], next[1]); }
    }
    for (int j = 0; j < count; ++j) phasor(at[which[j]], was[2 * j].data(), was[2 * j + 1].data()), phasor(next[j], to[2 * j].data(), to[2 * j + 1].data());
    const double then = anew(at, which, count, was, to, tr, ti);
    if (then < e || u(rng) < std::exp((e - then) / heat)) {
      e = then;
      for (int j = 0; j < count; ++j) at[which[j]] = next[j];
      for (int f = 0; f < 16; ++f) std::swap(sr[f], tr[f]), std::swap(si[f], ti[f]);
      if (e < best) best = e, kept = at;
    }
    if (turns % 20000 == 0) whole(at);
  }
  at = kept, whole(at), e = energy();
  tell("after");
  std::printf("%llu turns\n", (unsigned long long)turns);
  if (FILE* out = std::fopen(argv[6], "w")) { for (const P& p : at) std::fprintf(out, "%.6f %.6f %.6f\n", p.x, p.y, p.t); std::fclose(out); }
}
