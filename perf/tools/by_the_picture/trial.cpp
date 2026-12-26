// Triangles by the picture: the trial of docs/doperpowers/specs/2026-12-25-triangles-by-the-picture.md, outside the engine.
//   g++ -std=c++20 -O3 -march=native -ffast-math -fno-finite-math-only -fopenmp trial.cpp -lz -o trial
//   ./trial still surface=storm H=1080 bend=bounds tau=.25     errors and counts of one picture (grid=NxM: a uniform grid)
//   ./trial cracks surface=storm | ./trial slides surface=storm | ./trial motion surface=storm frames=48 out=DIR | ./trial moved surface=storm
//   cost.cpp beside it times the table
// Results: docs/doperpowers/ledgers/2026-12-25-triangles-by-the-picture-trial.md
#include <chrono>
#include <map>
#include <unordered_set>
#include <zlib.h>
#include "field.h"
using Clock = std::chrono::steady_clock;
static double since(Clock::time_point a) { return std::chrono::duration<double, std::milli>(Clock::now() - a).count(); }

struct Patch { float u[289], v[289], w[289], p[289][3], n[289][3]; };  // places relative to the eye
struct Mesh { std::vector<Patch> patches; V3 eye; };

struct Opt {
  std::map<std::string, std::string> m;
  double num(const char* k, double d) const { auto i = m.find(k); return i == m.end() ? d : atof(i->second.c_str()); }
  std::string str(const char* k, const char* d) const { auto i = m.find(k); return i == m.end() ? d : i->second; }
};

static void place(const Surface& s, Patch& P, V3 eye, double t, bool wide) {
  for (int i = 0; i < 289; i++) {
    double u = P.u[i], v = P.v[i]; if (s.cu && u >= s.ru) u = 0; if (s.cv && v >= s.rv) v = 0;
    V3 p, n = s.normal(u, v, wide ? std::exp2(double(P.w[i])) : 0, t, p), q = p - eye; P.p[i][0] = float(q.x); P.p[i][1] = float(q.y); P.p[i][2] = float(q.z); P.n[i][0] = float(n.x); P.n[i][1] = float(n.y); P.n[i][2] = float(n.z);
  }
}
static Mesh mesh(const Field& f, const std::vector<Field::Id>& ids, V3 eye, bool wide) {
  Mesh m; m.eye = eye; m.patches.resize(ids.size());
#pragma omp parallel for schedule(dynamic, 16)
  for (size_t x = 0; x < ids.size(); x++) {
    auto [n, a, b] = ids[x]; Patch& P = m.patches[x];
    for (int r = 0; r < 17; r++) for (int c = 0; c < 17; c++) { auto q = f.slide<float>((a * 16 + c) << (kTop - n), (b * 16 + r) << (kTop - n)); int i = r * 17 + c; P.u[i] = q.u; P.v[i] = q.v; P.w[i] = q.w; }
    place(f.s, P, eye, f.t, wide);
  }
  return m;
}
template <class G> static Mesh sheet(const Surface& s, int nu, int nv, V3 eye, double t, G at) {  // a grid of nu x nv cells; at gives (u, v)
  int pu = (nu + 15) / 16, pv = (nv + 15) / 16; Mesh m; m.eye = eye; m.patches.resize(size_t(pu) * pv);
#pragma omp parallel for schedule(dynamic, 16)
  for (size_t x = 0; x < m.patches.size(); x++) {
    Patch& P = m.patches[x]; int a = int(x % pu) * 16, b = int(x / pu) * 16;
    for (int r = 0; r < 17; r++) for (int c = 0; c < 17; c++) { int i = r * 17 + c; double u, v; at(std::min(a + c, nu) / double(nu), std::min(b + r, nv) / double(nv), u, v); P.u[i] = float(u); P.v[i] = float(v); P.w[i] = -30; }
    place(s, P, eye, t, false);
  }
  return m;
}
static Mesh uniform(const Surface& s, int nu, int nv, V3 eye, double t) { return sheet(s, nu, nv, eye, t, [&](double a, double b, double& u, double& v) { u = a * s.ru; v = b * s.rv; }); }

inline void corners3(int t, int c[3]) { int q = t >> 1, r = q >> 4, x = q & 15, i = r * 17 + x; if (t & 1) c[0] = i, c[1] = i + 18, c[2] = i + 17; else c[0] = i, c[1] = i + 1, c[2] = i + 18; }  // the diagonal runs with rising u and v
inline bool nothing(const Patch& P, const int c[3]) { auto same = [&](int a, int b) { return P.u[a] == P.u[b] && P.v[a] == P.v[b]; }; return same(c[0], c[1]) || same(c[1], c[2]) || same(c[0], c[2]); }

struct View {
  Cam c; int W, H; double f, ox = 0, oy = 0; std::vector<std::atomic<uint64_t>> z;
  View(Cam c_, int W_, int H_) : c(c_), W(W_), H(H_), f(H_ / c_.tan2), z(size_t(W_) * H_) {}
  V3 homo(const float* p) const { V3 q{p[0], p[1], p[2]}; double w = dot(q, c.f); return {(W / 2. - ox) * w + f * dot(q, c.r), (H / 2. - oy) * w - f * dot(q, c.u), w}; }
  V3 ray(double x, double y) const { return c.f + c.r * ((x + ox - W / 2.) / f) + c.u * ((H / 2. - y - oy) / f); }
  bool edges(const Patch& P, const int k[3], V3 e[3], V3 h[3]) const {
    for (int i = 0; i < 3; i++) h[i] = homo(P.p[k[i]]);
    e[0] = cross(h[1], h[2]); e[1] = cross(h[2], h[0]); e[2] = cross(h[0], h[1]); double d = dot(h[0], e[0]); if (d == 0 || !std::isfinite(d)) return false; for (int i = 0; i < 3; i++) e[i] = e[i] * (1 / d); return true;
  }
  void draw(const Mesh& m) {
#pragma omp parallel for
    for (size_t i = 0; i < z.size(); i++) z[i].store(0, std::memory_order_relaxed);
#pragma omp parallel for schedule(dynamic, 64)
    for (size_t x = 0; x < m.patches.size(); x++) {
      const Patch& P = m.patches[x]; V3 g[289]; bool in = false; int left = 0, right = 0, up = 0, down = 0;
      for (int i = 0; i < 289; i++) { g[i] = homo(P.p[i]); in |= g[i].z > 1e-3; left += g[i].x < 0; right += g[i].x > W * g[i].z; up += g[i].y < 0; down += g[i].y > H * g[i].z; }
      if (!in || left == 289 || right == 289 || up == 289 || down == 289) continue;
      for (int t = 0; t < 512; t++) {
        int k[3]; corners3(t, k); V3 h[3] = {g[k[0]], g[k[1]], g[k[2]]}; double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30; int front = 0;
        for (auto& v : h) if (v.z > 1e-3) { front++; x0 = std::min(x0, v.x / v.z); x1 = std::max(x1, v.x / v.z); y0 = std::min(y0, v.y / v.z); y1 = std::max(y1, v.y / v.z); }
        if (!front) continue;
        if (front < 3) x0 = y0 = 0, x1 = W, y1 = H;
        int X0 = int(std::max(0., std::ceil(x0 - .5))), X1 = int(std::min(W - 1., std::floor(x1 - .5))), Y0 = int(std::max(0., std::ceil(y0 - .5))), Y1 = int(std::min(H - 1., std::floor(y1 - .5))); if (X0 > X1 || Y0 > Y1) continue;
        V3 e[3], hh[3]; if (!edges(P, k, e, hh)) continue;
        uint64_t id = x * 512 + t + 1;
        for (int Y = Y0; Y <= Y1; Y++) for (int X = X0; X <= X1; X++) {
          double a = e[0].x * (X + .5) + e[0].y * (Y + .5) + e[0].z, b = e[1].x * (X + .5) + e[1].y * (Y + .5) + e[1].z, d = e[2].x * (X + .5) + e[2].y * (Y + .5) + e[2].z; if (a < 0 || b < 0 || d < 0) continue;
          float iz = float(a + b + d); if (!(iz > 0) || iz > 50) continue; uint32_t bits; std::memcpy(&bits, &iz, 4); uint64_t val = uint64_t(bits) << 32 | id; auto& cell = z[size_t(Y) * W + X]; uint64_t old = cell.load(std::memory_order_relaxed); while (old < val && !cell.compare_exchange_weak(old, val, std::memory_order_relaxed)) {}
        }
      }
    }
  }
  struct Hit { double u, v, z; V3 p, n; };  // p relative to the eye
  bool hit(const Mesh& m, int X, int Y, Hit& o) const {
    uint64_t val = z[size_t(Y) * W + X].load(std::memory_order_relaxed); if (!val) return false; uint64_t id = (val & 0xffffffffu) - 1; const Patch& P = m.patches[id / 512]; int k[3]; corners3(int(id % 512), k); V3 e[3], h[3]; if (!edges(P, k, e, h)) return false;
    double b[3], s = 0; for (int i = 0; i < 3; i++) s += b[i] = e[i].x * (X + .5) + e[i].y * (Y + .5) + e[i].z; o = {0, 0, 1 / s, {}, {}};
    for (int i = 0; i < 3; i++) { double q = b[i] / s; o.u += q * P.u[k[i]]; o.v += q * P.v[k[i]]; o.p = o.p + V3{P.p[k[i]][0], P.p[k[i]][1], P.p[k[i]][2]} * q; o.n = o.n + V3{P.n[k[i]][0], P.n[k[i]][1], P.n[k[i]][2]} * q; }
    o.n = unit(o.n); return true;
  }
};

static void png(const std::string& file, int W, int H, const std::vector<uint8_t>& rgb) {
  FILE* f = fopen(file.c_str(), "wb"); if (!f) { perror(file.c_str()); exit(2); }
  auto be = [](uint8_t* p, uint32_t x) { p[0] = x >> 24; p[1] = x >> 16; p[2] = x >> 8; p[3] = x; };
  auto chunk = [&](const char* k, const uint8_t* d, size_t n) { uint8_t b[8]; be(b, uint32_t(n)); std::memcpy(b + 4, k, 4); fwrite(b, 1, 8, f); if (n) fwrite(d, 1, n, f); uLong c = crc32(0, (const Bytef*)k, 4); if (n) c = crc32(c, d, uInt(n)); be(b, uint32_t(c)); fwrite(b, 1, 4, f); };
  fwrite("\x89PNG\r\n\x1a\n", 1, 8, f); uint8_t h[13]; be(h, W); be(h + 4, H); h[8] = 8; h[9] = 2; h[10] = h[11] = h[12] = 0; chunk("IHDR", h, 13);
  std::vector<uint8_t> raw(size_t(W * 3 + 1) * H); for (int y = 0; y < H; y++) { raw[size_t(W * 3 + 1) * y] = 0; std::memcpy(&raw[size_t(W * 3 + 1) * y + 1], &rgb[size_t(W) * 3 * y], size_t(W) * 3); }
  uLongf n = compressBound(raw.size()); std::vector<uint8_t> z(n); compress2(z.data(), &n, raw.data(), raw.size(), 2); chunk("IDAT", z.data(), n); chunk("IEND", nullptr, 0); fclose(f);
}

// ---- light: a sky with a bright low sun, seen in a smooth water-like surface; the highlight is sharp so that a fold shows
static const V3 kSun = unit({.25, .9, .32});
static V3 light(V3 p, V3 n, double shadow) {
  V3 d = unit(p); double c = -dot(d, n); if (c < 0) n = n * -1, c = -c; V3 r = d + n * (2 * c); double up = std::max(r.z, 0.), F = .04 + .96 * std::pow(1 - c, 5.), s = std::max(dot(r, kSun), 0.);
  double q = std::pow(s, 700.) * 14 * shadow, g = std::max(dot(n, kSun), 0.) * shadow; V3 sky = V3{.75, .8, .85} * (1 - up) + V3{.12, .28, .6} * up; return sky * F + V3{1, .85, .6} * (q * (F + .05) * 4) + V3{.02, .075, .09} * (.5 + 1.5 * g);
}
static double code(double x) { x = std::clamp(x, 0., 1.); return 255 * (x <= .0031308 ? 12.92 * x : 1.055 * std::pow(x, 1 / 2.4) - .055); }

struct Shadow {  // the sun's view of a sheet: greatest height along the sun in a grid of n x n
  int n; V3 a, b, eye, mid; double half; std::vector<std::atomic<float>> h;
  Shadow(const Mesh& m, V3 centre, double half_, int n_) : n(n_), eye(m.eye), mid(centre), half(half_), h(size_t(n_) * n_) {
    a = unit(cross(kSun, {0, 0, 1})); b = cross(a, kSun);
#pragma omp parallel for
    for (size_t i = 0; i < h.size(); i++) h[i].store(-1e9f, std::memory_order_relaxed);
#pragma omp parallel for schedule(dynamic, 64)
    for (size_t x = 0; x < m.patches.size(); x++) for (int t = 0; t < 512; t++) {
      int k[3]; corners3(t, k); const Patch& P = m.patches[x]; V3 q[3]; for (int i = 0; i < 3; i++) q[i] = map(V3{P.p[k[i]][0], P.p[k[i]][1], P.p[k[i]][2]}); double A = (q[1].x - q[0].x) * (q[2].y - q[0].y) - (q[2].x - q[0].x) * (q[1].y - q[0].y); if (A == 0) continue;
      int X0 = int(std::max(0., std::ceil(std::min({q[0].x, q[1].x, q[2].x})))), X1 = int(std::min(n - 1., std::max({q[0].x, q[1].x, q[2].x}))), Y0 = int(std::max(0., std::ceil(std::min({q[0].y, q[1].y, q[2].y})))), Y1 = int(std::min(n - 1., std::max({q[0].y, q[1].y, q[2].y})));
      for (int Y = Y0; Y <= Y1; Y++) for (int X = X0; X <= X1; X++) {
        double v = ((X - q[0].x) * (q[2].y - q[0].y) - (q[2].x - q[0].x) * (Y - q[0].y)) / A, w = ((q[1].x - q[0].x) * (Y - q[0].y) - (X - q[0].x) * (q[1].y - q[0].y)) / A; if (v < 0 || w < 0 || v + w > 1) continue;
        float z = float(q[0].z + v * (q[1].z - q[0].z) + w * (q[2].z - q[0].z)); auto& c = h[size_t(Y) * n + X]; float o = c.load(std::memory_order_relaxed); while (o < z && !c.compare_exchange_weak(o, z, std::memory_order_relaxed)) {}
      }
    }
  }
  V3 map(V3 p) const { V3 q = p + eye - mid; return {(dot(q, a) / half + 1) * n / 2, (dot(q, b) / half + 1) * n / 2, dot(q, kSun)}; }
  double at(V3 p, double bias) const { V3 q = map(p); int x = int(q.x), y = int(q.y); if (x < 1 || y < 1 || x >= n - 2 || y >= n - 2) return 1; double s = 0; for (int i = -1; i < 2; i++) for (int j = -1; j < 2; j++) s += h[size_t(y + j) * n + x + i].load(std::memory_order_relaxed) > q.z + bias ? 0 : 1; return s / 9; }
};

// Moves a hit along its ray (eye + d * z) onto the formula by Newton's method, each step one evaluation with first derivatives.
// Says no, and leaves the hit alone, where the ray runs along the surface, the place leaves the range, or the hit would move by over a hundredth of its distance.
static bool onto(const Surface& s, V3 eye, V3 d, double t, int steps, double& u, double& v, double& z) {
  double U = u, V = v, Z = z; V3 a, b;
  for (int it = 0; it < steps; it++) {
    V3 e = s.jet(U, V, 0, t, a, b) - eye - d * Z, A = cross(a, b); double D = -dot(d, A); if (std::fabs(D) < 1e-6 * len(A)) return false;
    double dz = -dot(e, A) / D; V3 g = d * dz - e; double aa = dot(a, a), bb = dot(b, b), ab = dot(a, b), de = aa * bb - ab * ab; if (!(de > 0)) return false;
    double ga = dot(g, a), gb = dot(g, b); U += (ga * bb - gb * ab) / de; V += (gb * aa - ga * ab) / de; Z += dz;
  }
  if (!(std::fabs(Z - z) < .01 * z)) return false; if (!s.cu && !(U >= 0 && U <= s.ru)) return false; if (!s.cv && !(V >= 0 && V <= s.rv)) return false; u = U; v = V; z = Z; return true;
}

struct Image { int W, H; std::vector<float> c; };  // light, three numbers a pixel
enum class Normal { corners, pixel, exact };
// Draws with ss x ss places a pixel. exact: the hit is moved along its ray onto the formula itself, by steps of Newton's method, and its normal is the formula's there.
static Image paint(const Surface& s, const Mesh& m, const Cam& c, int W, int H, int ss, Normal how, double t, double footprint, const Shadow* sh, double bias, double ox = 0, double oy = 0, int steps = 3) {
  static std::unique_ptr<View> v; if (!v || v->W != W * ss || v->H != H * ss) v = std::make_unique<View>(c, W * ss, H * ss); v->c = c; v->f = H * ss / c.tan2; v->ox = ox; v->oy = oy; v->draw(m); Image o{W, H, std::vector<float>(size_t(W) * H * 3)};
#pragma omp parallel for schedule(dynamic, 4)
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    V3 sum;
    for (int j = 0; j < ss; j++) for (int i = 0; i < ss; i++) {
      View::Hit h; int X = x * ss + i, Y = y * ss + j; if (!v->hit(m, X, Y, h)) { V3 r = unit(v->ray(X + .5, Y + .5)); double up = std::max(r.z, 0.); sum = sum + V3{.75, .8, .85} * (1 - up) + V3{.12, .28, .6} * up; continue; }
      V3 p = h.p, n = h.n;
      if (how != Normal::corners) {
        double u = h.u, w = h.v; V3 a, b;
        if (how == Normal::exact) {
          V3 d = v->ray(X + .5, Y + .5); double z = h.z; if (onto(s, m.eye, d, t, steps, u, w, z)) p = d * z;
        }
        V3 q; double fw = 0; if (footprint > 0) { s.jet(u, w, 0, t, a, b); fw = footprint * h.z * c.tan2 / H / len(a); } n = s.normal(u, w, fw, t, q);
      }
      sum = sum + light(p, n, sh ? sh->at(p, bias) : 1);
    }
    float* q = &o.c[(size_t(y) * W + x) * 3]; q[0] = float(sum.x / (ss * ss)); q[1] = float(sum.y / (ss * ss)); q[2] = float(sum.z / (ss * ss));
  }
  return o;
}
static std::vector<uint8_t> bytes(const Image& i) { std::vector<uint8_t> o(i.c.size());
#pragma omp parallel for
  for (size_t x = 0; x < o.size(); x++) o[x] = uint8_t(code(i.c[x]) + .5);
  return o; }

static Rule rule(const Opt& o) {
  Rule r; std::string b = o.str("bend", "bounds"); r.tau = o.num("tau", .25); r.adaptive = o.num("adaptive", 1); r.tiles = int(o.num("tiles", 64)); r.tile = o.num("tile", .25); r.busy = o.num("busy", 4); r.steep = o.num("steep", 16); r.grade = o.num("grade", .25); r.los = o.num("los", 0); r.outside = o.num("outside", 0); r.margin = o.num("margin", 1e-3); r.slide = int(o.num("slide", 0)); r.scale = o.num("scale", 1); r.least = o.num("least", 1); r.step = int(o.num("step", 1)); r.places = int(o.num("places", 4)); r.bend = b;
  if (b == "page") r = [&] { r.curve = false; r.around = false; r.widths = {1}; return r; }();             // the tile's own second difference, at the table's points
  if (b == "two") { r.curve = false; r.around = false; r.widths = {1, 1 / 64.}; }                          // and a small one
  if (b == "two-around") { r.curve = false; r.places = 1; r.widths = {1, 1 / 64.}; }                       // the most of the tiles around
  if (b == "two-places") { r.curve = false; r.widths = {1, 1 / 64.}; }                                     // four places in each tile
  if (b == "derivative") { r.curve = false; r.around = false; r.widths = {1 / 4096.}; }                    // the formula's second derivative at the table's points
  if (b == "derivative-places") { r.curve = false; r.widths = {1 / 4096.}; }
  if (b == "bounds-derivative") { r.bend = "bounds"; r.curve = false; }                                    // its bound over the tile
  if (b == "curve") {}                                                                                     // error at six widths, four places in each tile
  return r;
}
static bool seen(const Patch& P, const Cam& c, double aspect) { int out[5] = {0}; for (int i = 0; i < 289; i++) { V3 q{P.p[i][0], P.p[i][1], P.p[i][2]}; double z = dot(q, c.f), x = dot(q, c.r), y = dot(q, c.u), h = c.tan2 / 2 * z; out[0] += z < 1e-3; out[1] += x < -h * aspect; out[2] += x > h * aspect; out[3] += y < -h; out[4] += y > h; } for (int x : out) if (x == 289) return false; return true; }
struct Count { long patches = 0, points = 0, tris = 0, slots = 0, inview = 0, folded = 0; };
static Count count(const Mesh& m, const Cam& c) {
  Count o; o.patches = long(m.patches.size()); o.slots = o.patches * 512; long tr = 0, iv = 0, fo = 0; std::vector<uint64_t> all(m.patches.size() * 289);
#pragma omp parallel for reduction(+ : tr, iv, fo)
  for (size_t x = 0; x < m.patches.size(); x++) { const Patch& P = m.patches[x]; long n = 0; for (int t = 0; t < 512; t++) { int k[3]; corners3(t, k); if (nothing(P, k)) continue; n++; fo += (double(P.u[k[1]]) - P.u[k[0]]) * (double(P.v[k[2]]) - P.v[k[0]]) - (double(P.u[k[2]]) - P.u[k[0]]) * (double(P.v[k[1]]) - P.v[k[0]]) < 0; } tr += n; if (seen(P, c, 16 / 9.)) iv += n; for (int i = 0; i < 289; i++) { uint32_t a, b; std::memcpy(&a, &P.u[i], 4); std::memcpy(&b, &P.v[i], 4); all[x * 289 + i] = uint64_t(a) << 32 | b; } }
  std::sort(all.begin(), all.end()); o.points = long(std::unique(all.begin(), all.end()) - all.begin()); o.tris = tr; o.inview = iv; o.folded = fo; return o;
}
struct Err { double over = 0, max = 0, p999 = 0, p50 = 0, across = 0, across999 = 0, nmax = 0, n999 = 0, n50 = 0; long px = 0; double mu = 0, mv = 0; };
static Err errors(const Surface& s, const Mesh& m, const Cam& c, int W, int H, double t) {
  View v(c, W, H); v.draw(m); std::vector<float> a(size_t(W) * H, -1), b(a), n(a);
#pragma omp parallel for schedule(dynamic, 4)
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
    View::Hit h; if (!v.hit(m, x, y, h)) continue; V3 p, N = s.normal(h.u, h.v, 0, t, p); double e = std::fabs(dot(h.p + m.eye - p, N)) / (h.z * c.tan2 / H), co = std::fabs(dot(unit(h.p), N)); size_t i = size_t(y) * W + x;
    a[i] = float(e); b[i] = float(e * std::sqrt(std::max(0., 1 - co * co))); n[i] = float(std::acos(std::clamp(std::fabs(dot(h.n, N)), 0., 1.)) * 180 / M_PI);
  }
  size_t wm = size_t(std::max_element(a.begin(), a.end()) - a.begin()); Err o; { View::Hit h; if (v.hit(m, int(wm % W), int(wm / W), h)) o.mu = h.u, o.mv = h.v; }
  auto q = [](std::vector<float>& z, double f) { std::vector<float> g; for (float x : z) if (x >= 0) g.push_back(x); if (g.empty()) return 0.; size_t k = std::min(g.size() - 1, size_t(f * g.size())); std::nth_element(g.begin(), g.begin() + k, g.end()); return double(g[k]); };
  for (float x : a) o.px += x >= 0, o.over += x > .25; o.over *= 100. / std::max(1l, o.px); o.max = q(a, 1); o.p999 = q(a, .999); o.p50 = q(a, .5); o.across = q(b, 1); o.across999 = q(b, .999); o.nmax = q(n, 1); o.n999 = q(n, .999); o.n50 = q(n, .5); return o;
}
static std::vector<Cam> shot(const Surface& s, int path, double at, int n) { std::vector<Cam> c; if (n <= 1) c.push_back(s.cam(path, at)); else for (int i = 0; i < n; i++) c.push_back(s.cam(path, i / (n - 1.))); return c; }

static void still(const Opt& o) {
  auto s = make(o.str("surface", "storm")); int H = int(o.num("H", 1080)), W = H * 16 / 9, path = int(o.num("path", 0)); double at = o.num("at", 0), t = s->time(path, at); Cam c = s->cam(path, at); Mesh m; double tp = 0, tm = 0, asks = 0, reads = 0; long ev = 0, bo = 0, co = 0; int deep = 0;
  std::string g = o.str("grid", ""), label;
  if (!g.empty()) { int a = 0, b = 0; sscanf(g.c_str(), "%dx%d", &a, &b); m = uniform(*s, a, b, c.eye, t); label = "grid " + g; }
  else {
    Field f(*s, rule(o), t, shot(*s, path, at, int(o.num("shot", 1))), H); auto z = Clock::now(); auto ids = f.patches(); tp = since(z); z = Clock::now(); m = mesh(f, ids, c.eye, o.num("wide", 0)); tm = since(z); asks = double(f.total(0)) / (289. * ids.size()); reads = double(f.total(1)) / (289. * ids.size()); ev = f.evals; bo = f.bounds; co = f.corners; for (auto& i : ids) deep = std::max(deep, i.n); label = o.str("bend", "bounds");
  }
  Count n = count(m, c); Err e = errors(*s, m, c, W, H, t);
  printf("%-14s %4d %-18s tau %.3g | error px max %7.3f 99.9%% %6.3f mid %6.4f | across the sight max %7.3f 99.9%% %6.3f | normal deg max %6.2f 99.9%% %6.2f mid %5.2f | points %8ld triangles %8ld (in the picture %8ld) patches %6ld slots %8ld deepest %2d | table %ld points, %ld values, %ld bounds; choosing %.0f ms, points %.0f ms | worst at %.6f %.6f | over a quarter: %.4f%% | folded %ld | a point asks L %.2f times, reads %.2f table levels\n",
         s->name.c_str(), H, label.c_str(), o.num("tau", .25), e.max, e.p999, e.p50, e.across, e.across999, e.nmax, e.n999, e.n50, n.points, n.tris, n.inview, n.patches, n.slots, deep, co, ev, bo, tp, tm, e.mu, e.mv, e.over, n.folded, asks, reads);
  if (o.num("find", 0)) {  // the uniform grid with the same 99.9% (find=1) or largest (find=2) error
    double aim = o.num("find", 0) == 2 ? e.max : e.p999, lo = 8, hi = 16384; double r = s->av / std::max(1., s->au); if (s->au == 0) return;
    for (int i = 0; i < 9 && hi / lo > 1.03; i++) { double a = std::sqrt(lo * hi); Mesh u = uniform(*s, int(a), std::max(1, int(a * r)), c.eye, t); Err x = errors(*s, u, c, W, H, t); ((o.num("find", 0) == 2 ? x.max : x.p999) > aim ? lo : hi) = a; }
    printf("%-14s %4d same error by a uniform grid: %d x %d = %.0f points, %.0f triangles\n", s->name.c_str(), H, int(hi), int(hi * r), hi * hi * r, 2 * hi * hi * r);
  }
  if (!o.str("out", "").empty()) { Image i = paint(*s, m, c, W, H, 2, o.str("normal", "pixel") == "corners" ? Normal::corners : Normal::pixel, t, o.num("footprint", 0), nullptr, 0); png(o.str("out", ""), W, H, bytes(i)); }
}

static void cracks(const Opt& o) {
  auto s = make(o.str("surface", "storm")); int H = int(o.num("H", 1080)), path = int(o.num("path", 0)), frames = int(o.num("frames", 8)); long edges = 0, points = 0, bad = 0, gaps = 0; std::map<int, long> diff, wrong; double widest = 0;
  for (int fr = 0; fr < frames; fr++) {
    double at = frames > 1 ? fr / (frames - 1.) : 0; Field f(*s, rule(o), s->time(path, at), {s->cam(path, at)}, H); auto ids = f.patches(); std::unordered_set<uint64_t> have; auto key = [](int n, int64_t a, int64_t b) { return uint64_t(n) << 58 | uint64_t(a) << 29 | uint64_t(b); }; for (auto& i : ids) have.insert(key(i.n, i.a, i.b));
    std::mutex mu;
#pragma omp parallel for schedule(dynamic, 16)
    for (size_t x = 0; x < ids.size(); x++) for (int side = 0; side < 4; side++) {
      auto [n, a, b] = ids[x]; int64_t na = int64_t(s->ru) << n, nb = int64_t(s->rv) << n, A = a + (side == 0 ? -1 : side == 1 ? 1 : 0), B = b + (side == 2 ? -1 : side == 3 ? 1 : 0), su = 0, sv = 0;  // su, sv: across the seam of a closed range
      if (A < 0 || A >= na) { if (!s->cu) continue; su = A < 0 ? 1 : -1; A = (A + na) % na; } if (B < 0 || B >= nb) { if (!s->cv) continue; sv = B < 0 ? 1 : -1; B = (B + nb) % nb; }
      int d = 0; while (d <= n && !have.count(key(n - d, A >> d, B >> d))) d++; if (d > n) continue;  // the finer side does the asking
      int C = n - d, st = kTop - n, ST = kTop - C; bool alongv = side < 2; int64_t line = (alongv ? (a + (side == 1)) : (b + (side == 3))) * 16 << st, start = (alongv ? b : a) * 16, cs = (alongv ? (B >> d) : (A >> d)) * 16; long nbad = 0, ngap = 0; float U[17], V[17], cu[17], cv[17]; double wide = 0;
      const float ru = float(s->ru), rv = float(s->rv);
      for (int i = 0; i < 17; i++) { int64_t q = (start + i) << st, Q = (cs + i) << ST; auto p = alongv ? f.slide<float>(line, q) : f.slide<float>(q, line); U[i] = p.u; V[i] = p.v; int64_t L2 = line + (alongv ? su * (int64_t(s->ru) << kUnit) : sv * (int64_t(s->rv) << kUnit)); auto c = alongv ? f.slide<float>(L2, Q) : f.slide<float>(Q, L2); cu[i] = c.u - float(su) * ru; cv[i] = c.v - float(sv) * rv; }
      // The line through the finer side's points, left out what stands on the point before, must be the neighbour's line over the same stretch.
      auto same = [&](int i, int j) { return U[i] == cu[j] && V[i] == cv[j]; }; int64_t from = start - (cs << d);  // where this edge begins on the neighbour's, in this patch's cells
      for (int i = 0; i < 17; i++) { bool on = false; double best = 1e30; for (int j = 0; j < 17; j++) { on |= same(i, j); best = std::min(best, double(std::hypot(cu[j] - U[i], cv[j] - V[i]))); } if (!on) nbad++, wide = std::max(wide, best * std::exp2(n + 4)); }
      if (d <= 4) {
        std::vector<std::pair<float, float>> x, y; auto put = [](auto& l, float p, float q) { if (l.empty() || l.back() != std::pair{p, q}) l.push_back({p, q}); };
        for (int i = 0; i < 17; i++) put(x, U[i], V[i]); for (int64_t j = from >> d; j <= (from + 16) >> d; j++) put(y, cu[j], cv[j]); ngap += x != y;
      } else { int64_t j = from >> d; bool past = false; for (int i = 0; i < 17; i++) { if (same(i, int(j)) && !past) continue; if (same(i, int(j + 1))) past = true; else ngap++; } }
      std::lock_guard<std::mutex> l(mu); edges++; points += 17; bad += nbad; gaps += ngap; diff[d]++; if (nbad) wrong[d]++; widest = std::max(widest, wide);
    }
  }
  printf("%-14s bend %s slide %d margin %g: %ld edges, %ld points, %ld off the neighbour's points, %ld stretches of line that differ, widest %.3g cells | edges by difference of level (with a crack):", s->name.c_str(), o.str("bend", "bounds").c_str(), int(o.num("slide", 0)), o.num("margin", 1e-3), edges, points, bad, gaps, widest); for (auto [d, n] : diff) printf(" %d:%ld(%ld)", d, n, wrong[d]); printf("\n");
}

static void covered(const Opt& o) {  // is L ever above the level of the patch that was chosen there?
  auto s = make(o.str("surface", "storm")); Cam c = s->cam(int(o.num("path", 0)), o.num("at", 0)); Field f(*s, rule(o), s->time(0, o.num("at", 0)), {c}, int(o.num("H", 1080))); auto ids = f.patches(); long over = 0; double most = 0, mu = 0, mv = 0; int mn = 0; double steep = 0;
#pragma omp parallel for schedule(dynamic, 16) reduction(+ : over)
  for (size_t x = 0; x < ids.size(); x++) { auto [n, a, b] = ids[x]; int st = kTop - n, half = st > 0 ? st - 1 : 0; double row[33][33]; int m = st > 0 ? 32 : 16; for (int r = 0; r <= m; r++) for (int q = 0; q <= m; q++) { double l = f.level<double>(((a * m + q) << (st > 0 ? half : st)), ((b * m + r) << (st > 0 ? half : st))); row[r][q] = l; if (l > n) { over++;
#pragma omp critical
      if (l - n > most) most = l - n, mn = n, mu = std::ldexp(double((a * m + q) << half), -kUnit), mv = std::ldexp(double((b * m + r) << half), -kUnit); } }
    double k = 0; for (int r = 0; r < m; r++) for (int q = 0; q < m; q++) k = std::max({k, std::fabs(row[r][q + 1] - row[r][q]), std::fabs(row[r + 1][q] - row[r][q])});
#pragma omp critical
    steep = std::max(steep, k * m / 16); }
  printf("%-14s %zu patches; L above the patch's level at %ld places, by %.3f at most (level %d at %.6f %.6f); steepest change of L: %.2f levels a cell\n", s->name.c_str(), ids.size(), over, most, mn, mu, mv, steep);
}

static void slides(const Opt& o) {  // does a point jump? the camera is moved by ever smaller steps, and the largest move of a point is told in cells
  auto s = make(o.str("surface", "storm")); int path = int(o.num("path", 0)); int H = int(o.num("H", 1080)); Field f0(*s, rule(o), 0, {s->cam(path, .3)}, H); auto ids = f0.patches();
  for (double step : {1e-2, 1e-3, 1e-4, 1e-5}) {
    double most = 0; long over = 0, n = 0; for (int rep = 0; rep < 8; rep++) { double a = .3 + rep * .08; double ta = s->time(path, a), tb = s->time(path, a + step); Field f(*s, rule(o), ta, {s->cam(path, a)}, H), g(*s, rule(o), tb, {s->cam(path, a + step)}, H);
#pragma omp parallel for reduction(max : most) reduction(+ : over, n) schedule(dynamic, 16)
    for (size_t x = 0; x < ids.size(); x += 3) for (int i = 0; i < 289; i += 2) { auto [l, pa, pb] = ids[x]; int64_t u = (pa * 16 + i % 17) << (kTop - l), v = (pb * 16 + i / 17) << (kTop - l); auto p = f.slide<double>(u, v), q = g.slide<double>(u, v); double d = std::hypot(p.u - q.u, p.v - q.v) / std::max(std::exp2(p.w), std::exp2(q.w)); most = std::max(most, d); over += d > .05; n++; } }
    printf("%-14s slide %d, camera step %.0e of the path: largest move of a point %.4f cells; over a twentieth of a cell: %ld of %ld\n", s->name.c_str(), int(o.num("slide", 0)), step, most, over, n);
  }
}

static void motion(const Opt& o) {
  auto s = make(o.str("surface", "storm")); int H = int(o.num("H", 1080)), W = H * 16 / 9, path = int(o.num("path", 0)), frames = int(o.num("frames", 48)), ss = int(o.num("ss", 4)); double tau = o.num("tau", .25), end = o.num("end", 1); std::string out = o.str("out", ""), g = o.str("grid", ""), nm = o.str("normal", "pixel"); Normal how = nm == "corners" ? Normal::corners : nm == "moved" ? Normal::exact : Normal::pixel; int steps = int(o.num("steps", 1)); bool ref = o.num("ref", 1);
  Rule rr = rule(o); rr.bend = "author"; rr.curve = true; rr.around = true; rr.tau = o.num("reftau", .03); rr.los = false; rr.least = o.num("refleast", 1); rr.slide = 0; if (s->rough == 0) rr = rule(o), rr.bend = "bounds", rr.curve = rr.around = true, rr.tau = .02, rr.los = false;
  std::vector<float> was, now(size_t(W) * H); std::vector<float> all; double sq = 0, sd = 0; long n = 0; double most = 0, block = 0; int mostf = 0, bf = 0, bx = 0, by = 0; long tris = 0; double sq2 = 0; Image last, lastR; double raw = 0;
  std::vector<Cam> whole; if (o.num("shot", 1) > 1) whole = shot(*s, path, 0, int(o.num("shot", 1)));
  for (int k = 0; k < frames; k++) {
    double at = frames > 1 ? end * k / (frames - 1.) : 0, t = s->time(path, at); Cam c = s->cam(path, at); Mesh m; int a = 0, b = 0; std::string kind = o.str("sheet", "");
    if (kind == "polar") { sscanf(g.c_str(), "%dx%d", &a, &b); double S = len(s->at(s->ru, .5, 0, t) - s->at(0, .5, 0, t)); m = sheet(*s, a, b, c.eye, t, [&](double x, double y, double& u, double& v) { double an = M_PI / 2 + (x - .5) * 1.4, r = 1.5 * std::pow(19000 / 1.5, y); u = .5 + (c.eye.x + r * std::cos(an)) / S; v = .5 + (c.eye.y + r * std::sin(an)) / S; }); }  // a fan that goes with the camera: a projected grid
    else if (!g.empty()) { sscanf(g.c_str(), "%dx%d", &a, &b); m = uniform(*s, a, b, c.eye, t); }
    else { Field f(*s, rule(o), t, whole.empty() ? std::vector<Cam>{c} : whole, H); m = mesh(f, f.patches(), c.eye, o.num("wide", 0)); }
    tris += count(m, c).tris; std::unique_ptr<Shadow> sh, shr; double half = o.num("shadow", 0), bias = o.num("bias", .03); int sn = int(o.num("texels", 8192)); V3 mid = c.eye + c.f * o.num("reach", 45); if (half > 0) sh = std::make_unique<Shadow>(m, mid, half, sn);
    Image A = paint(*s, m, c, W, H, ss, how, t, o.num("footprint", 0), sh.get(), bias, 0, 0, steps); if (!out.empty()) { char name[64]; snprintf(name, 64, "/%s-%03d.png", o.str("name", "a").c_str(), k); png(out + name, W, H, bytes(A)); }
    if (!ref) continue;
    Image R; { Field f(*s, rr, t, {c}, H); Mesh q = mesh(f, f.patches(), c.eye, false); if (k == 0) fprintf(stderr, "reference: %zu patches\n", q.patches.size()); if (half > 0) shr = std::make_unique<Shadow>(q, mid, half, sn); R = paint(*s, q, c, W, H, ss, Normal::exact, t, 0, shr.get(), bias); if (o.num("self", 0)) A = paint(*s, q, c, W, H, ss, Normal::exact, t, 0, shr.get(), bias, .5, .5); }
    if (!out.empty() && o.num("refout", 0)) { char name[64]; snprintf(name, 64, "/ref-%03d.png", k); png(out + name, W, H, bytes(R)); }
    auto lum = [&](const Image& i, size_t x) { return code(.2126 * i.c[3 * x] + .7152 * i.c[3 * x + 1] + .0722 * i.c[3 * x + 2]); }; std::vector<float> f(now.size(), 0);
#pragma omp parallel for reduction(+ : sd)
    for (size_t x = 0; x < now.size(); x++) { now[x] = float(lum(A, x) - lum(R, x)); sd += now[x] * now[x]; if (k) f[x] = now[x] - was[x]; }
    if (k) {
      for (size_t x = 0; x < f.size(); x++) { float z = std::fabs(f[x]); sq += z * z; all.push_back(z); if (z > most) most = z, mostf = k; } n += long(f.size());
      double rs = 0; for (size_t x = 0; x < f.size(); x++) { double d = lum(R, x) - lum(lastR, x); rs += d * d; } raw += rs;
      for (int y = 0; y + 8 <= H; y += 8) for (int x = 0; x + 8 <= W; x += 8) { double z = 0; for (int j = 0; j < 8; j++) for (int i = 0; i < 8; i++) z += std::fabs(f[size_t(y + j) * W + x + i]); if (z / 64 > block) block = z / 64, bf = k, bx = x, by = y; }
      if (!out.empty() && o.num("diffout", 0)) { std::vector<uint8_t> d(f.size() * 3); for (size_t x = 0; x < f.size(); x++) d[3 * x] = d[3 * x + 1] = d[3 * x + 2] = uint8_t(std::clamp(128 + 8 * f[x], 0.f, 255.f)); char name[64]; snprintf(name, 64, "/d-%s-%03d.png", o.str("name", "a").c_str(), k); png(out + name, W, H, d); }
    }
    was = now; lastR = R;
  }
  if (!ref) { printf("%s: %ld triangles a frame\n", s->name.c_str(), tris / frames); return; }
  std::nth_element(all.begin(), all.begin() + size_t(.999 * all.size()), all.end()); double p = all[size_t(.999 * all.size())];
  printf("%-14s %d path %d %-9s %-10s normal %-7s steps %d wide %g foot %g tau %.3g | triangles %8ld | off the exact picture %.3f codes rms | flicker rms %.3f 99.9%% %.2f max %.1f (frame %d) worst 8x8 %.2f (frame %d at %d,%d) | the exact picture's own change %.2f rms\n", s->name.c_str(), H, path, o.str("sheet", g.empty() ? "picture" : "grid").c_str(), g.empty() ? o.str("bend", "bounds").c_str() : g.c_str(), nm.c_str(), steps, o.num("wide", 0), o.num("footprint", 0), tau, tris / frames, std::sqrt(sd / (double(now.size()) * frames)), std::sqrt(sq / n), p, most, mostf, block, bf, bx, by, std::sqrt(raw / n));
}

// How the moved hit does, one place a pixel: how often it is refused, how often it is the point that a far finer surface shows; and what a shadow
// ray needs that starts at it but meets the coarse triangles. All sun rays are parallel, so the places are sorted into a grid across the sun and each triangle asked for those under it: exact, no shadow map.
struct Start { V3 p, n; double px; };
static std::vector<uint8_t> shaded(const Mesh& m, const std::vector<Start>& q, double lift) {  // lift: along the normal, in units of a pixel at the place
  const int G = 2048; V3 a = unit(cross(kSun, {0, 0, 1})), b = cross(a, kSun); std::vector<V3> o(q.size()); double x0 = 1e30, x1 = -1e30, y0 = 1e30, y1 = -1e30; std::vector<uint8_t> dark(q.size(), 0);
  for (size_t i = 0; i < q.size(); i++) { if (q[i].px <= 0) continue; V3 p = q[i].p + q[i].n * (lift * q[i].px); o[i] = {dot(p, a), dot(p, b), dot(p, kSun)}; x0 = std::min(x0, o[i].x); x1 = std::max(x1, o[i].x); y0 = std::min(y0, o[i].y); y1 = std::max(y1, o[i].y); }
  double k = (G - 1) / std::max(x1 - x0, y1 - y0); std::vector<uint32_t> first(size_t(G) * G + 1, 0), list(q.size()); auto cell = [&](const V3& p) { return size_t((p.y - y0) * k) * G + size_t((p.x - x0) * k); };
  for (size_t i = 0; i < q.size(); i++) if (q[i].px > 0) first[cell(o[i]) + 1]++;
  for (size_t i = 0; i < first.size() - 1; i++) first[i + 1] += first[i];
  auto at = first; for (size_t i = 0; i < q.size(); i++) if (q[i].px > 0) list[at[cell(o[i])]++] = uint32_t(i);
#pragma omp parallel for schedule(dynamic, 64)
  for (size_t x = 0; x < m.patches.size(); x++) for (int t = 0; t < 512; t++) {
    int c[3]; corners3(t, c); const Patch& P = m.patches[x]; V3 g[3]; for (int i = 0; i < 3; i++) { V3 p{P.p[c[i]][0], P.p[c[i]][1], P.p[c[i]][2]}; g[i] = {dot(p, a), dot(p, b), dot(p, kSun)}; } double A = (g[1].x - g[0].x) * (g[2].y - g[0].y) - (g[2].x - g[0].x) * (g[1].y - g[0].y); if (A == 0) continue;
    double lx = (std::min({g[0].x, g[1].x, g[2].x}) - x0) * k, hx = (std::max({g[0].x, g[1].x, g[2].x}) - x0) * k, ly = (std::min({g[0].y, g[1].y, g[2].y}) - y0) * k, hy = (std::max({g[0].y, g[1].y, g[2].y}) - y0) * k; if (hx < 0 || hy < 0 || lx >= G || ly >= G) continue;
    for (int Y = int(std::max(ly, 0.)); Y <= std::min(hy, G - 1.); Y++) for (int X = int(std::max(lx, 0.)); X <= std::min(hx, G - 1.); X++) for (uint32_t i = first[size_t(Y) * G + X]; i < first[size_t(Y) * G + X + 1]; i++) {
      const V3& p = o[list[i]]; double v = ((p.x - g[0].x) * (g[2].y - g[0].y) - (g[2].x - g[0].x) * (p.y - g[0].y)) / A, w = ((g[1].x - g[0].x) * (p.y - g[0].y) - (p.x - g[0].x) * (g[1].y - g[0].y)) / A; if (v < 0 || w < 0 || v + w > 1) continue;
      if (g[0].z + v * (g[1].z - g[0].z) + w * (g[2].z - g[0].z) > p.z) dark[list[i]] = 1;
    }
  }
  return dark;
}
static void moved(const Opt& o) {
  auto s = make(o.str("surface", "storm")); int H = int(o.num("H", 1080)), W = H * 16 / 9, path = int(o.num("path", 0)); double at = o.num("at", .3), t = s->time(path, at); Cam c = s->cam(path, at); Rule fine = rule(o); fine.bend = "author"; fine.tau = .05; fine.least = 1; fine.los = false; if (s->rough == 0) fine.bend = "bounds", fine.tau = .02;
  Field f(*s, rule(o), t, {c}, H), g(*s, fine, t, {c}, H); Mesh m = mesh(f, f.patches(), c.eye, false), q = mesh(g, g.patches(), c.eye, false); View v(c, W, H), r(c, W, H); v.draw(m); r.draw(q); Count n = count(m, c);
  size_t N = size_t(W) * H; std::vector<Start> truth(N), plain(N), mv(N), outer(N); long both = 0, only = 0, lost = 0;
#pragma omp parallel for schedule(dynamic, 8) reduction(+ : both, only, lost)
  for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { size_t i = size_t(y) * W + x; View::Hit h, e; bool a = v.hit(m, x, y, h), b = r.hit(q, x, y, e); truth[i].px = plain[i].px = mv[i].px = 0; only += a && !b; lost += b && !a; if (!a || !b) continue; both++;
    V3 d = v.ray(x + .5, y + .5), p; double Z = e.z, U = e.u, V = e.v; onto(*s, c.eye, d, t, 4, U, V, Z); truth[i] = {d * Z, s->normal(U, V, 0, t, p), Z * c.tan2 / H}; plain[i] = {h.p, h.n, h.z * c.tan2 / H}; }
  for (int steps : {0, 1, 3, 2}) {
    long no = 0, right = 0, fold = 0, off = 0;
#pragma omp parallel for schedule(dynamic, 8) reduction(+ : no, right, fold, off)
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) { size_t i = size_t(y) * W + x; if (truth[i].px <= 0) continue; View::Hit h; v.hit(m, x, y, h); V3 d = v.ray(x + .5, y + .5), p; double z = h.z, U = h.u, V = h.v; bool ok = steps == 0 || onto(*s, c.eye, d, t, steps, U, V, z); no += !ok; mv[i] = {d * z, s->normal(U, V, 0, t, p), z * c.tan2 / H};
      double turn = std::acos(std::clamp(dot(mv[i].n, truth[i].n), -1., 1.)) * 180 / M_PI, way = len(mv[i].p - truth[i].p) / truth[i].px; if (turn < 1) right++; else if (way > 20) fold++; else off++; }
    printf("%-14s tau %.3g, %ld triangles, %d steps: refused %.3f%%; normal within a degree of the exact one %.3f%%, on another fold %.3f%%, otherwise off %.3f%%; hit only on the coarse form %.4f%%, only on the exact %.4f%% of the picture\n", s->name.c_str(), f.r.tau, n.tris, steps, 100. * no / both, 100. * right / both, 100. * fold / both, 100. * off / both, 100. * only / N, 100. * lost / N);
  }
  auto T = shaded(q, truth, .3); auto tell = [&](const char* what, const std::vector<Start>& a, double lift) { auto D = shaded(m, a, lift); long k = 0, wrong = 0, miss = 0; for (size_t i = 0; i < N; i++) { if (truth[i].px <= 0 || dot(truth[i].n, kSun) <= 0) continue; k++; wrong += D[i] && !T[i]; miss += T[i] && !D[i]; } printf("%-14s   shadow rays from %s, lifted %.2f pixels (%.2f of the tolerance): dark where it is light %.3f%%, light where it is dark %.3f%% of the lit side\n", s->name.c_str(), what, lift, lift / f.r.tau, 100. * wrong / k, 100. * miss / k); };
  for (size_t i = 0; i < N; i++) { outer[i] = mv[i]; if (mv[i].px > 0) outer[i].p = mv[i].p + mv[i].n * std::max(0., dot(plain[i].p - mv[i].p, mv[i].n)); }  // the outer of the two
  std::string out = o.str("out", ""); if (!out.empty()) {  // sunlight alone, one place a pixel
    auto draw = [&](const char* name, const std::vector<Start>& a, const std::vector<uint8_t>& dark) { std::vector<uint8_t> im(N * 3, 90); for (size_t i = 0; i < N; i++) if (a[i].px > 0) { double g = dark[i] ? 0 : std::max(0., dot(a[i].n, kSun)); im[3 * i] = im[3 * i + 1] = im[3 * i + 2] = uint8_t(code(.02 + .9 * g)); } png(out + "/sun-" + name + ".png", W, H, im); };
    draw("exact", truth, T); draw("moved", mv, shaded(m, outer, .125 * f.r.tau)); draw("triangles", plain, shaded(m, plain, .02 * f.r.tau));
  }
  for (double l : {.02, .06, .125, .25}) tell("the outer of both", outer, l * f.r.tau);
  for (double l : {.02, .06, .125, .25, .5}) tell("the triangle", plain, l * f.r.tau); for (double l : {0., .125, .25, .5, 1., 2.}) tell("the moved hit", mv, l * f.r.tau);
}

int main(int c, char** v) {
  Opt o; for (int i = 2; i < c; i++) { std::string a = v[i]; size_t e = a.find('='); o.m[a.substr(0, e)] = e == std::string::npos ? "1" : a.substr(e + 1); } std::string m = c > 1 ? v[1] : "";
  if (m == "still") still(o); else if (m == "cracks") cracks(o); else if (m == "slides") slides(o); else if (m == "motion") motion(o); else if (m == "moved") moved(o); else if (m == "covered") covered(o); else { fprintf(stderr, "still, cracks, slides, moved or motion\n"); return 2; }
}
