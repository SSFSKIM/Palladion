// S1 prototype: CPU sparse-strip stage (see strips.h, format.h).
//
// Per frame:
//  A. (parallel over items) transform + flatten every draw/clip path into line segments in
//     device pixels, bucket the segments by 4-pixel strip row.
//  B. (parallel over strip rows) for every target and every item crossing the row, in paint
//     order: cut segments into per-pixel-row pieces, sweep the row's 4x4 tiles left to right
//     computing per-pixel coverage (sample masks via bit-sliced winding counters, or analytic
//     area), and append commands to the row's 64x4 wide tiles.
//  C. concatenate rows into the strip buffer.
//
// Exactness of abutting edges: a sample's side of an edge is decided only from the edge's
// canonical form (top endpoint, slope, both from the segment's own endpoints) and from the
// half-open y-span of the pixel row, never from clipped endpoints, and curves are flattened
// in a canonical orientation. Two paths that share an edge (same endpoints, either direction)
// therefore classify every sample identically, so each sample belongs to exactly one of them.
#include "strips.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

#include "../../common/samples.h"

#if defined(__aarch64__)
#include <arm_neon.h>
#elif defined(__AVX2__)
#include <immintrin.h>
#endif

namespace s1 {

const char* mode_name(Mode m) { return m == Mode::Mask ? "mask" : m == Mode::Hybrid ? "hybrid" : "analytic"; }

static double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// ---------------------------------------------------------------- thread pool
ThreadPool::ThreadPool(int n) {
  if (n <= 0) n = int(std::thread::hardware_concurrency());
  for (int i = 1; i < n; i++) workers_.push_back(new std::thread([this, i] { loop(i); }));
}
ThreadPool::~ThreadPool() {
  { std::lock_guard<std::mutex> l(m_); stop_ = true; gen_++; }
  cv_.notify_all();
  for (auto* t : workers_) { t->join(); delete t; }
}
void ThreadPool::loop(int id) {
  int seen = 0;
  for (;;) {
    const std::function<void(int, int)>* job; int n;
    {
      std::unique_lock<std::mutex> l(m_);
      cv_.wait(l, [&] { return gen_ != seen; });
      seen = gen_;
      if (stop_) return;
      job = job_; n = n_;
    }
    for (int i; (i = next_.fetch_add(1)) < n;) (*job)(i, id);
    { std::lock_guard<std::mutex> l(m_); if (--active_ == 0) done_cv_.notify_all(); }
  }
}
void ThreadPool::parallel_for(int n, const std::function<void(int, int)>& f) {
  if (workers_.empty() || n <= 1) { for (int i = 0; i < n; i++) f(i, 0); return; }
  // every worker takes part in every generation and checks out before we return
  { std::lock_guard<std::mutex> l(m_); job_ = &f; n_ = n; next_ = 0; active_ = int(workers_.size()); gen_++; }
  cv_.notify_all();
  for (int i; (i = next_.fetch_add(1)) < n;) f(i, 0);
  std::unique_lock<std::mutex> l(m_);
  done_cv_.wait(l, [&] { return active_ == 0; });
}

// ---------------------------------------------------------------- geometry
struct Seg { float x0, y0, x1, y1; };

static inline void eval_quad(const float* p, float t, float& x, float& y) {
  float mt = 1 - t, a = mt * mt, b = 2 * mt * t, c = t * t;
  x = a * p[0] + b * p[2] + c * p[4];
  y = a * p[1] + b * p[3] + c * p[5];
}
static inline void eval_cubic(const float* p, float t, float& x, float& y) {
  float mt = 1 - t, a = mt * mt * mt, b = 3 * mt * mt * t, c = 3 * mt * t * t, d = t * t * t;
  x = a * p[0] + b * p[2] + c * p[4] + d * p[6];
  y = a * p[1] + b * p[3] + c * p[5] + d * p[7];
}

// Flatten a curve given device-space control points (2*npts floats) in canonical
// orientation, appending segments in the curve's own direction.
static void flatten_curve(const float* cp, int npts, float tol, std::vector<Seg>& out, float& bx0, float& by0, float& bx1, float& by1) {
  float q[8];
  const float* e0 = cp; const float* e1 = cp + 2 * (npts - 1);
  bool rev = (e1[0] < e0[0]) || (e1[0] == e0[0] && e1[1] < e0[1]);
  for (int i = 0; i < npts; i++) {
    int s = rev ? (npts - 1 - i) : i;
    q[2 * i] = cp[2 * s]; q[2 * i + 1] = cp[2 * s + 1];
  }
  int n;
  if (npts == 3) {
    float dx = q[0] - 2 * q[2] + q[4], dy = q[1] - 2 * q[3] + q[5];
    n = int(std::ceil(std::sqrt(std::sqrt(dx * dx + dy * dy) * 0.25f / tol)));
  } else {
    float ax = q[0] - 2 * q[2] + q[4], ay = q[1] - 2 * q[3] + q[5];
    float bx = q[2] - 2 * q[4] + q[6], by = q[3] - 2 * q[5] + q[7];
    float m = std::sqrt(std::max(ax * ax + ay * ay, bx * bx + by * by));
    n = int(std::ceil(std::sqrt(m * 0.75f / tol)));
  }
  n = std::max(1, std::min(n, 4096));
  float pts[2 * 4097];
  pts[0] = q[0]; pts[1] = q[1];
  for (int i = 1; i < n; i++) {
    float t = float(i) / float(n);
    if (npts == 3) eval_quad(q, t, pts[2 * i], pts[2 * i + 1]); else eval_cubic(q, t, pts[2 * i], pts[2 * i + 1]);
  }
  pts[2 * n] = q[2 * (npts - 1)]; pts[2 * n + 1] = q[2 * (npts - 1) + 1];
  for (int i = 0; i <= n; i++) {
    bx0 = std::min(bx0, pts[2 * i]); bx1 = std::max(bx1, pts[2 * i]);
    by0 = std::min(by0, pts[2 * i + 1]); by1 = std::max(by1, pts[2 * i + 1]);
  }
  if (!rev) for (int i = 0; i < n; i++) out.push_back({pts[2 * i], pts[2 * i + 1], pts[2 * i + 2], pts[2 * i + 3]});
  else for (int i = n; i > 0; i--) out.push_back({pts[2 * i], pts[2 * i + 1], pts[2 * i - 2], pts[2 * i - 1]});
}

static void flatten_path(const pdl::DisplayList& dl, uint32_t path_idx, const pdl::Affine& m, float tol,
                         std::vector<Seg>& out, float bb[4]) {
  const pdl::Path& p = dl.paths[path_idx];
  const uint8_t* verbs = dl.verbs.data() + p.verb_start;
  const float* pts = dl.points.data() + 2 * size_t(p.point_start);
  float sx = 0, sy = 0, cx = 0, cy = 0; bool open = false;
  float bx0 = 1e30f, by0 = 1e30f, bx1 = -1e30f, by1 = -1e30f;
  auto xf = [&](const float* q, float& x, float& y) { x = m.a * q[0] + m.c * q[1] + m.e; y = m.b * q[0] + m.d * q[1] + m.f; };
  auto line = [&](float x, float y) {
    if (x != cx || y != cy) out.push_back({cx, cy, x, y});
    bx0 = std::min(bx0, x); bx1 = std::max(bx1, x); by0 = std::min(by0, y); by1 = std::max(by1, y);
    cx = x; cy = y;
  };
  for (uint32_t i = 0; i < p.verb_count; i++) {
    switch (verbs[i]) {
      case pdl::MoveTo:
        if (open) line(sx, sy);
        xf(pts, sx, sy); pts += 2; cx = sx; cy = sy; open = true;
        bx0 = std::min(bx0, sx); bx1 = std::max(bx1, sx); by0 = std::min(by0, sy); by1 = std::max(by1, sy);
        break;
      case pdl::LineTo: { float x, y; xf(pts, x, y); pts += 2; line(x, y); break; }
      case pdl::QuadTo: case pdl::CubicTo: {
        int np = verbs[i] == pdl::QuadTo ? 3 : 4;
        float cp[8]; cp[0] = cx; cp[1] = cy;
        for (int k = 1; k < np; k++) xf(pts + 2 * (k - 1), cp[2 * k], cp[2 * k + 1]);
        pts += 2 * (np - 1);
        flatten_curve(cp, np, tol, out, bx0, by0, bx1, by1);
        cx = cp[2 * (np - 1)]; cy = cp[2 * (np - 1) + 1];
        break;
      }
      case pdl::Close: if (open) line(sx, sy); open = false; break;
    }
  }
  if (open) line(sx, sy);
  bb[0] = bx0; bb[1] = by0; bb[2] = bx1; bb[3] = by1;
}

// ---------------------------------------------------------------- sample patterns
struct Pattern { int n; const float* sx; const float* sy; };
static const float kSX4[4] = {0.375f, 0.875f, 0.125f, 0.625f};
static const float kSY4[4] = {0.125f, 0.375f, 0.625f, 0.875f};
static Pattern pattern_for(int n) {
  if (n == 64) return {64, S1_SX_64, S1_SY_64};
  if (n == 256) return {256, S1_SX_256, S1_SY_256};
  return {4, kSX4, kSY4};
}
// First sample index k with sy[k] >= v (sy sorted, sy[k] in [k/n, (k+1)/n)): k = floor(v n) or the next.
static inline int first_at_or_above(const Pattern& p, float v) {
  int k = std::min(p.n, std::max(0, int(v * float(p.n))));
  if (k < p.n && p.sy[k] < v) k++;
  return k;
}

// bits[w] |= (t[k] < j) << (k % 64), k in [64w, 64w+64), for nwords words.
static inline void lt_bits(const float* t, int nwords, float j, uint64_t* bits) {
  for (int w = 0; w < nwords; w++) {
    const float* tw = t + 64 * w;
    uint64_t b = 0;
#if defined(__aarch64__)
    float32x4_t vj = vdupq_n_f32(j);
    static const uint8_t kw[16] = {1, 2, 4, 8, 16, 32, 64, 128, 1, 2, 4, 8, 16, 32, 64, 128};
    uint8x16_t weights = vld1q_u8(kw);
    for (int g = 0; g < 4; g++) {
      const float* q = tw + 16 * g;
      uint32x4_t c0 = vcltq_f32(vld1q_f32(q), vj), c1 = vcltq_f32(vld1q_f32(q + 4), vj);
      uint32x4_t c2 = vcltq_f32(vld1q_f32(q + 8), vj), c3 = vcltq_f32(vld1q_f32(q + 12), vj);
      uint16x8_t h0 = vcombine_u16(vmovn_u32(c0), vmovn_u32(c1));
      uint16x8_t h1 = vcombine_u16(vmovn_u32(c2), vmovn_u32(c3));
      uint8x16_t bytes = vcombine_u8(vmovn_u16(h0), vmovn_u16(h1));
      uint8x16_t m = vandq_u8(bytes, weights);
      uint64_t lo = vaddv_u8(vget_low_u8(m)), hi = vaddv_u8(vget_high_u8(m));
      b |= (lo | (hi << 8)) << (16 * g);
    }
#elif defined(__AVX2__)
    __m256 vj = _mm256_set1_ps(j);
    for (int g = 0; g < 8; g++) {
      __m256 c = _mm256_cmp_ps(_mm256_loadu_ps(tw + 8 * g), vj, _CMP_LT_OQ);
      b |= uint64_t(uint32_t(_mm256_movemask_ps(c))) << (8 * g);
    }
#else
    for (int k = 0; k < 64; k++) b |= uint64_t(tw[k] < j) << k;
#endif
    bits[w] = b;
  }
}

static inline void range_mask(int k0, int k1, int nwords, uint64_t* m) {
  for (int w = 0; w < nwords; w++) {
    int a = std::max(k0 - 64 * w, 0), b = std::min(k1 - 64 * w, 64);
    if (a >= b) { m[w] = 0; continue; }
    uint64_t hi = b == 64 ? ~0ull : ((1ull << b) - 1);
    uint64_t lo = (1ull << a) - 1;
    m[w] = hi & ~lo;
  }
}

// Bit-sliced signed winding counters, 4 planes (two's complement mod 16), NW words per plane.
template <int NW> struct BS {
  uint64_t p[4][NW];
  void zero() { memset(p, 0, sizeof p); }
  void add(const uint64_t* m, int dir) {
    for (int w = 0; w < NW; w++) {
      uint64_t c = m[w];
      if (!c) continue;
      if (dir > 0) for (int k = 0; k < 4; k++) { uint64_t t = p[k][w] & c; p[k][w] ^= c; c = t; }
      else for (int k = 0; k < 4; k++) { uint64_t t = ~p[k][w] & c; p[k][w] ^= c; c = t; }
    }
  }
  void cover(int rule, uint64_t* out) const {
    for (int w = 0; w < NW; w++) out[w] = rule ? p[0][w] : (p[0][w] | p[1][w] | p[2][w] | p[3][w]);
  }
};

// Exact area of the pixel column [j, j+1] to the right of a line piece x(t), t in [0,1],
// times 1 per unit height: integral of clamp(j + 1 - x, 0, 1) dt.
static inline float area_right(float xa, float xb, float j) {
  auto F = [](float u) { return u <= 0 ? 0.f : (u >= 1 ? u - 0.5f : 0.5f * u * u); };
  float u0 = j + 1 - xa, u1 = j + 1 - xb;
  float du = u1 - u0;
  if (std::fabs(du) < 1e-6f) { float u = 0.5f * (u0 + u1); return u <= 0 ? 0.f : (u >= 1 ? 1.f : u); }
  return (F(u1) - F(u0)) / du;
}

// ---------------------------------------------------------------- frame model
enum ItemKind : uint8_t { IK_DRAW = 0, IK_IMAGE = 1, IK_CLIP = 2 };
struct Item {
  uint8_t kind = 0, rule = 0;
  int target = 0, paint = 0, clip = -1, child = -1;  // child: image items -> layer target
  uint32_t node = 0;
  pdl::Affine xf;
  uint32_t path = 0;
  float bb[4] = {0, 0, 0, 0};
  int row0 = 0, row1 = -1;
  std::vector<Seg> segs;
  std::vector<uint32_t> bucket_off, bucket;  // per row (row0..row1): offsets into bucket (segment indices)
};

struct Piece {
  int16_t r, dir;
  int j0, j1;
  int k0, k1, k40, k41;
  float la, lb, xa, xb;
  float xt, base, slope;
};
struct Delta { int col; int r; int dir; int k0, k1, k40, k41; float h; };

struct RowOut {
  std::vector<uint32_t> cmds, data;
  struct Entry { int target, wt; uint32_t start, count; uint8_t complex; };
  std::vector<Entry> entries;
  uint64_t n_mask_px = 0, n_alpha_px = 0, n_fill_px = 0, n_gap_violations = 0;
  uint32_t cmd_base = 0, data_base = 0;
  void clear() { cmds.clear(); data.clear(); entries.clear(); n_mask_px = n_alpha_px = n_fill_px = n_gap_violations = 0; }
};

struct Span { int x0, x1; uint32_t op; uint32_t off; };  // op: OP_FILL / OP_MASK / OP_ALPHA; off: row data offset

struct Scratch {
  std::vector<Piece> pieces;
  std::vector<std::pair<int, int>> ranges;  // per item in the target row: [piece begin, end)
  std::vector<Delta> deltas;
  std::vector<std::pair<int, int>> pt;      // (tile, piece)
  std::vector<int> tiles;
  std::vector<Span> spans;
  std::vector<uint8_t> counts;
  std::vector<std::vector<uint32_t>> wt_cmds, clip_cmds;
  std::vector<uint8_t> pushed;
  std::vector<float> t;                     // per-sample crossing abscissae
  std::vector<int> items;
};

struct StripBuilder::Impl {
  const pdl::DisplayList& dl;
  Config cfg;
  Pattern pat, pat4;
  int nw = 1;  // u64 words per mask
  int ww = kWideW;  // GPU wide-tile width (pixels): 8, 16, 32 or 64
  std::vector<Target> targets;
  std::vector<std::vector<int>> row_items;
  std::vector<RowOut> rows;
  std::vector<Scratch> scratch;
  std::vector<int32_t> ramp_of_paint;  // pdl paint -> ramp offset (-1 none)
  std::vector<uint32_t> ramps;
  int W = 0, H = 0, WA = 0, HA = 0;
  float scale = 1;
  int frame = 0;
  FrameBuffers* out = nullptr;

  explicit Impl(const pdl::DisplayList& d, Config c) : dl(d), cfg(c) {
    pat = pattern_for(cfg.samples);
    pat4 = pattern_for(4);
    nw = cfg.samples / 64;
    ww = cfg.wide_w;
    build_ramps();
  }

  // ------------------------------------------------ paints
  static void unpremul_lerp(const uint8_t a[4], const uint8_t b[4], float t, float o[4]) {
    // premultiplied interpolation in sRGB-encoded values
    float pa[4], pb[4];
    for (int i = 0; i < 3; i++) { pa[i] = a[i] / 255.f * (a[3] / 255.f); pb[i] = b[i] / 255.f * (b[3] / 255.f); }
    pa[3] = a[3] / 255.f; pb[3] = b[3] / 255.f;
    for (int i = 0; i < 4; i++) o[i] = pa[i] + (pb[i] - pa[i]) * t;
  }
  void build_ramps() {
    ramp_of_paint.assign(dl.paints.size(), -1);
    for (size_t i = 0; i < dl.paints.size(); i++) {
      const pdl::Paint& p = dl.paints[i];
      if (p.kind == pdl::Solid || p.stop_count == 0) continue;
      ramp_of_paint[i] = int32_t(ramps.size());
      const pdl::Stop* st = dl.stops.data() + p.stop_start;
      int n = int(p.stop_count);
      for (int e = 0; e < 256; e++) {
        float t = e / 255.f, c[4];
        if (t <= st[0].offset) unpremul_lerp(st[0].rgba, st[0].rgba, 0, c);
        else if (t >= st[n - 1].offset) unpremul_lerp(st[n - 1].rgba, st[n - 1].rgba, 0, c);
        else {
          int k = 0;
          while (k + 1 < n && st[k + 1].offset < t) k++;
          float d = st[k + 1].offset - st[k].offset;
          unpremul_lerp(st[k].rgba, st[k + 1].rgba, d > 0 ? (t - st[k].offset) / d : 0, c);
        }
        uint32_t v = 0;
        for (int ch = 0; ch < 4; ch++) v |= uint32_t(std::lround(std::min(1.f, std::max(0.f, c[ch])) * 255.f)) << (8 * ch);
        ramps.push_back(v);
      }
    }
  }
  static bool invert(const pdl::Affine& m, pdl::Affine& r) {
    float det = m.a * m.d - m.b * m.c;
    if (std::fabs(det) < 1e-20f) return false;
    float id = 1.f / det;
    r.a = m.d * id; r.b = -m.b * id; r.c = -m.c * id; r.d = m.a * id;
    r.e = -(r.a * m.e + r.c * m.f); r.f = -(r.b * m.e + r.d * m.f);
    return true;
  }
  GpuPaint make_paint(uint32_t pi, const pdl::Affine& dev, float opacity) {
    const pdl::Paint& p = dl.paints[pi];
    GpuPaint g; memset(&g, 0, sizeof g);
    g.opacity = opacity;
    if (p.kind == pdl::Solid || p.stop_count == 0) {
      const uint8_t* c = p.kind == pdl::Solid ? p.rgba : p.rgba;
      float a = c[3] / 255.f * opacity;
      g.kind = PK_SOLID | ((c[3] == 255 && opacity >= 1.f) ? PK_OPAQUE : 0);
      for (int i = 0; i < 3; i++) g.color[i] = c[i] / 255.f * a;
      g.color[3] = a;
      return g;
    }
    bool opaque = opacity >= 1.f;
    for (uint32_t s = 0; s < p.stop_count; s++) opaque &= dl.stops[p.stop_start + s].rgba[3] == 255;
    g.kind = (p.kind == pdl::Linear ? PK_LINEAR : PK_RADIAL) | (opaque ? PK_OPAQUE : 0) | (p.spread << 16);
    g.ramp = uint32_t(ramp_of_paint[pi]);
    pdl::Affine inv;  // device -> gradient space
    if (!invert(dev * p.xform, inv)) inv = pdl::Affine{0, 0, 0, 0, 0, 0};
    if (p.kind == pdl::Linear) {
      float x0 = p.geom[0], y0 = p.geom[1], dx = p.geom[2] - x0, dy = p.geom[3] - y0;
      float l2 = dx * dx + dy * dy; if (l2 <= 0) l2 = 1;
      // t = ((inv(p) - p0) . d) / |d|^2
      g.g0[0] = (inv.a * dx + inv.b * dy) / l2;
      g.g0[1] = (inv.c * dx + inv.d * dy) / l2;
      g.g0[2] = ((inv.e - x0) * dx + (inv.f - y0) * dy) / l2;
    } else {
      g.g0[0] = inv.a; g.g0[1] = inv.c; g.g0[2] = inv.e;
      g.g1[0] = inv.b; g.g1[1] = inv.d; g.g1[2] = inv.f;
      g.g2[0] = p.geom[0]; g.g2[1] = p.geom[1]; g.g2[2] = p.geom[2];
      g.g3[0] = p.geom[3]; g.g3[1] = p.geom[4]; g.g3[2] = p.geom[5];
    }
    return g;
  }

  // ------------------------------------------------ scene walk (per frame)
  void walk() {
    targets.clear();
    out->paints.clear();
    Target root; root.x0 = 0; root.y0 = 0; root.x1 = WA; root.y1 = HA; root.has_content = true;
    targets.push_back(root);
    struct Frame { int target; int clip; int clip_in_parent; uint32_t node; };
    std::vector<Frame> stack;
    int cur = 0, cur_clip = -1;
    size_t item_count = 0;
    auto new_item = [&]() -> Item& {
      if (item_count >= items_cap.size()) items_cap.emplace_back();
      Item& it = items_cap[item_count++];
      it.kind = 0; it.rule = 0; it.clip = -1; it.child = -1; it.row0 = 0; it.row1 = -1;
      return it;
    };
    int skip = 0;  // inside a layer whose effective opacity is 0
    for (uint32_t ni = 0; ni < dl.nodes.size(); ni++) {
      const pdl::Node& n = dl.nodes[ni];
      if (skip) { if (n.type == pdl::PushLayer) skip++; else if (n.type == pdl::PopLayer) skip--; continue; }
      if (n.type == pdl::PushLayer && n.layer_opacity * dl.group(frame, n.group).opacity <= 0.f) { skip = 1; continue; }
      if (n.type == pdl::Draw && n.opacity * dl.group(frame, n.group).opacity <= 0.f) continue;
      if (n.type == pdl::Draw) {
        Item& it = new_item();
        it.kind = IK_DRAW; it.rule = uint8_t(n.fill_rule); it.target = cur; it.clip = cur_clip; it.node = ni;
        it.xf = dl.device(frame, scale, n.group, n.local); it.path = n.path;
        float op = n.opacity * dl.group(frame, n.group).opacity;
        it.paint = int(out->paints.size());
        out->paints.push_back(make_paint(n.paint, it.xf, op));
      } else if (n.type == pdl::PushLayer) {
        float op = n.layer_opacity * dl.group(frame, n.group).opacity;
        bool offscreen = n.filter != pdl::None || op < 1.f;
        Frame f{cur, cur_clip, -1, ni};
        int clip_item = -1;
        if (n.clip_path != pdl::kNoClip) {
          if (cur_clip >= 0 && !(offscreen && n.filter == pdl::None)) {
            fprintf(stderr, "s1: nested clip in one target (node %u) unsupported\n", ni); abort();
          }
          Item& c = new_item();
          c.kind = IK_CLIP; c.rule = uint8_t(n.clip_rule); c.node = ni;
          c.xf = dl.device(frame, scale, n.group, n.clip_local); c.path = n.clip_path;
          clip_item = int(item_count - 1);
        }
        if (offscreen) {
          Target t; t.parent = cur; t.depth = targets[cur].depth + 1;
          if (t.depth > 2) { fprintf(stderr, "s1: layer nesting > 2 unsupported\n"); abort(); }
          t.filter = n.filter; t.sigma_px = n.sigma * scale; t.dx_px = n.dx * scale; t.dy_px = n.dy * scale;
          float sa = n.shadow_rgba[3] / 255.f;
          for (int i = 0; i < 3; i++) t.shadow[i] = n.shadow_rgba[i] / 255.f * sa;
          t.shadow[3] = sa;
          int ti = int(targets.size());
          targets.push_back(t);
          // the image paint (filled in when the rect is known)
          GpuPaint gp; memset(&gp, 0, sizeof gp);
          gp.kind = PK_IMAGE; gp.opacity = op; gp.image_b4 = n.filter == pdl::None ? 1 : 0;
          int paint = int(out->paints.size());
          out->paints.push_back(gp);
          f.clip_in_parent = -1;
          if (clip_item >= 0) {
            if (n.filter != pdl::None) { items_cap[clip_item].target = cur; f.clip_in_parent = clip_item; }
            else items_cap[clip_item].target = ti;
          }
          stack.push_back(f);
          stack.back().clip = cur_clip;
          // remember paint/child in the frame via node index mapping
          pending_image.push_back({ti, paint});
          cur = ti;
          cur_clip = (clip_item >= 0 && n.filter == pdl::None) ? clip_item : -1;
        } else {
          if (clip_item >= 0) items_cap[clip_item].target = cur;
          stack.push_back(f);
          pending_image.push_back({-1, -1});
          if (clip_item >= 0) cur_clip = clip_item;
        }
      } else {  // pop
        Frame f = stack.back(); stack.pop_back();
        auto pi = pending_image.back(); pending_image.pop_back();
        if (pi.first >= 0) {
          Item& it = new_item();
          it.kind = IK_IMAGE; it.target = f.target; it.child = pi.first; it.paint = pi.second;
          it.clip = f.clip_in_parent >= 0 ? f.clip_in_parent : f.clip;
          if (f.clip_in_parent >= 0 && f.clip >= 0) { fprintf(stderr, "s1: nested clip around filtered layer unsupported\n"); abort(); }
        }
        cur = f.target; cur_clip = f.clip;
      }
    }
    n_items = item_count;
  }
  std::vector<Item> items_cap;
  size_t n_items = 0;
  std::vector<std::pair<int, int>> pending_image;

  // ------------------------------------------------ phase A
  void flatten_all() {
    pool->parallel_for(int(n_items), [&](int i, int) {
      Item& it = items_cap[i];
      it.segs.clear();
      if (it.kind == IK_IMAGE) return;
      flatten_path(dl, it.path, it.xf, cfg.tolerance, it.segs, it.bb);
    });
  }

  static int align_down(int v, int a) { return v >= 0 ? (v / a) * a : -((-v + a - 1) / a) * a; }
  static int align_up(int v, int a) { return align_down(v + a - 1, a); }

  void layout_targets() {
    // content bbox per target, children before parents (children have larger indices)
    std::vector<float> tb(targets.size() * 4);
    for (size_t t = 0; t < targets.size(); t++) { tb[4 * t] = 1e30f; tb[4 * t + 1] = 1e30f; tb[4 * t + 2] = -1e30f; tb[4 * t + 3] = -1e30f; }
    auto grow = [&](int t, const float* b) {
      tb[4 * t] = std::min(tb[4 * t], b[0]); tb[4 * t + 1] = std::min(tb[4 * t + 1], b[1]);
      tb[4 * t + 2] = std::max(tb[4 * t + 2], b[2]); tb[4 * t + 3] = std::max(tb[4 * t + 3], b[3]);
    };
    auto clipped = [&](const Item& it, float* b) {
      b[0] = it.bb[0]; b[1] = it.bb[1]; b[2] = it.bb[2]; b[3] = it.bb[3];
      if (it.clip >= 0) {
        const Item& c = items_cap[it.clip];
        b[0] = std::max(b[0], c.bb[0]); b[1] = std::max(b[1], c.bb[1]);
        b[2] = std::min(b[2], c.bb[2]); b[3] = std::min(b[3], c.bb[3]);
      }
    };
    // image items reference children; process targets from last to first
    std::vector<std::vector<int>> by_target(targets.size());
    for (size_t i = 0; i < n_items; i++) if (items_cap[i].kind != IK_CLIP) by_target[items_cap[i].target].push_back(int(i));
    for (int t = int(targets.size()) - 1; t >= 0; t--) {
      for (int i : by_target[t]) {
        Item& it = items_cap[i];
        if (it.kind == IK_IMAGE) {
          Target& c = targets[it.child];
          if (!c.has_content) { it.row1 = -1; continue; }
          it.bb[0] = float(c.x0); it.bb[1] = float(c.y0); it.bb[2] = float(c.x1); it.bb[3] = float(c.y1);
        }
        if (it.kind == IK_DRAW && it.segs.empty()) continue;
        float b[4]; clipped(it, b);
        if (b[0] < b[2] && b[1] < b[3]) grow(t, b);
      }
      Target& T = targets[t];
      if (t == 0) break;
      float* b = &tb[4 * t];
      if (!(b[0] < b[2] && b[1] < b[3])) { T.has_content = false; continue; }
      float m = T.filter ? std::ceil(3 * T.sigma_px) + 1 : 1;
      float x0 = b[0] - m, y0 = b[1] - m, x1 = b[2] + m, y1 = b[3] + m;
      if (T.filter == pdl::DropShadow) {
        x0 = std::min(x0, b[0] - m + T.dx_px); y0 = std::min(y0, b[1] - m + T.dy_px);
        x1 = std::max(x1, b[2] + m + T.dx_px); y1 = std::max(y1, b[3] + m + T.dy_px);
      }
      T.x0 = std::max(0, align_down(int(std::floor(x0)), ww));
      T.y0 = std::max(0, align_down(int(std::floor(y0)), kWideH));
      T.x1 = std::min(WA, align_up(int(std::ceil(x1)), ww));
      T.y1 = std::min(HA, align_up(int(std::ceil(y1)), kWideH));
      T.has_content = T.x0 < T.x1 && T.y0 < T.y1;
    }
    for (auto& T : targets) { T.tiles_x = std::max(0, (T.x1 - T.x0) / ww); T.tiles_y = std::max(0, (T.y1 - T.y0) / kWideH); }
    // image paints now know their rects
    for (size_t i = 0; i < n_items; i++) {
      Item& it = items_cap[i];
      if (it.kind != IK_IMAGE) continue;
      Target& c = targets[it.child];
      GpuPaint& g = out->paints[it.paint];
      g.g0[0] = float(c.x0); g.g0[1] = float(c.y0); g.g0[2] = float(c.x1 - c.x0); g.g0[3] = float(c.y1 - c.y0);
    }
  }

  void bucket_all() {
    pool->parallel_for(int(n_items), [&](int i, int) {
      Item& it = items_cap[i];
      it.bucket_off.clear(); it.bucket.clear();
      const Target& T = targets[it.target];
      if (!T.has_content) { it.row1 = -1; return; }
      if (it.kind == IK_IMAGE) {
        if (!targets[it.child].has_content) { it.row1 = -1; return; }
        it.row0 = std::max(int(it.bb[1]), T.y0) / 4; it.row1 = (std::min(int(it.bb[3]), T.y1) - 1) / 4;
        return;
      }
      if (it.segs.empty()) { it.row1 = -1; return; }
      int r0 = std::max(int(std::floor(it.bb[1])) / 4, T.y0 / 4);
      int r1 = std::min(int(std::floor(it.bb[3])) / 4, T.y1 / 4 - 1);
      if (it.bb[1] < 0) r0 = std::max(0, T.y0 / 4);
      if (r1 < r0) { it.row1 = -1; return; }
      it.row0 = r0; it.row1 = r1;
      int nr = r1 - r0 + 1;
      it.bucket_off.assign(nr + 1, 0);
      for (const Seg& s : it.segs) {
        float ya = std::min(s.y0, s.y1), yb = std::max(s.y0, s.y1);
        int a = std::max(int(std::floor(ya)) >> 2, r0), b = std::min(int(std::floor(yb)) >> 2, r1);
        if (ya < 0) a = r0;
        for (int r = a; r <= b; r++) it.bucket_off[r - r0 + 1]++;
      }
      for (int r = 0; r < nr; r++) it.bucket_off[r + 1] += it.bucket_off[r];
      it.bucket.resize(it.bucket_off[nr]);
      std::vector<uint32_t> fill(it.bucket_off.begin(), it.bucket_off.end() - 1);
      for (uint32_t si = 0; si < it.segs.size(); si++) {
        const Seg& s = it.segs[si];
        float ya = std::min(s.y0, s.y1), yb = std::max(s.y0, s.y1);
        int a = std::max(int(std::floor(ya)) >> 2, r0), b = std::min(int(std::floor(yb)) >> 2, r1);
        if (ya < 0) a = r0;
        for (int r = a; r <= b; r++) it.bucket[fill[r - r0]++] = si;
      }
    });
    int nrows = HA / 4;
    row_items.resize(nrows);
    for (auto& v : row_items) v.clear();
    for (size_t i = 0; i < n_items; i++) {
      const Item& it = items_cap[i];
      if (it.kind == IK_CLIP) continue;
      for (int r = it.row0; r <= it.row1; r++) row_items[r].push_back(int(i));
    }
  }

  // ------------------------------------------------ phase B
  void make_pieces(const Item& it, int R, Scratch& s) {
    if (R < it.row0 || R > it.row1) return;
    const uint32_t* b = it.bucket.data() + it.bucket_off[R - it.row0];
    const uint32_t* e = it.bucket.data() + it.bucket_off[R - it.row0 + 1];
    for (; b < e; b++) {
      const Seg& g = it.segs[*b];
      if (g.y0 == g.y1) {
        // A horizontal segment adds no winding, but the tiles it crosses must still be swept:
        // the rows above and below it differ, so the gap fill test would be wrong there.
        int r = int(std::floor(g.y0)) - 4 * R;
        if (r < 0 || r > 3) continue;
        Piece p{};
        p.r = int16_t(r); p.dir = 0;
        p.j0 = int(std::floor(std::min(g.x0, g.x1))); p.j1 = int(std::floor(std::max(g.x0, g.x1)));
        s.pieces.push_back(p);
        continue;
      }
      bool down = g.y1 > g.y0;
      float xt = down ? g.x0 : g.x1, yt = down ? g.y0 : g.y1;
      float xb = down ? g.x1 : g.x0, yb = down ? g.y1 : g.y0;
      float slope = (xb - xt) / (yb - yt);
      int rb = std::max(0, int(std::floor(yt)) - 4 * R), re = std::min(3, int(std::ceil(yb)) - 1 - 4 * R);
      for (int r = rb; r <= re; r++) {
        float py = float(4 * R + r);
        float ya = std::max(yt, py), yb2 = std::min(yb, py + 1);
        if (!(ya < yb2)) continue;
        Piece p;
        p.r = int16_t(r); p.dir = int16_t(down ? 1 : -1);
        p.la = ya - py; p.lb = yb2 - py;
        p.xt = xt; p.base = py - yt; p.slope = slope;
        p.xa = xt + (ya - yt) * slope; p.xb = xt + (yb2 - yt) * slope;
        float mn = std::min(p.xa, p.xb), mx = std::max(p.xa, p.xb);
        p.j0 = int(std::floor(mn - 1e-2f)); p.j1 = int(std::floor(mx + 1e-2f));
        p.k0 = first_at_or_above(pat, p.la); p.k1 = first_at_or_above(pat, p.lb);
        p.k40 = first_at_or_above(pat4, p.la); p.k41 = first_at_or_above(pat4, p.lb);
        s.pieces.push_back(p);
      }
    }
  }

  // Touched 4x4 tile indices (absolute tile column) of a piece range, clamped to target.
  void touched_tiles(const Target& T, int pb, int pe, Scratch& s, std::vector<int>& tiles) {
    tiles.clear();
    int tlo = T.x0 / 4, thi = T.x1 / 4 - 1;
    for (int i = pb; i < pe; i++) {
      const Piece& p = s.pieces[i];
      int a = std::max(p.j0 >> 2, tlo), b = std::min(p.j1 >> 2, thi);
      for (int t = a; t <= b; t++) tiles.push_back(t);
    }
    std::sort(tiles.begin(), tiles.end());
    tiles.erase(std::unique(tiles.begin(), tiles.end()), tiles.end());
  }

  template <int NW>
  void sweep(const Item& it, const Target& T, int R, int pb, int pe, Scratch& s, RowOut& ro, bool clip) {
    const int rule = it.rule;
    const bool any_mask = cfg.mode != Mode::Analytic, any_alpha = cfg.mode != Mode::Mask;
    const int mw32 = 2 * NW;
    s.deltas.clear(); s.pt.clear(); s.spans.clear();
    int tlo = T.x0 / 4, thi = T.x1 / 4 - 1;
    for (int i = pb; i < pe; i++) {
      const Piece& p = s.pieces[i];
      if (p.j0 >= T.x1) continue;  // entirely right of the window: no effect inside
      if (p.dir) s.deltas.push_back({p.j1 + 1, p.r, p.dir, p.k0, p.k1, p.k40, p.k41, p.lb - p.la});
      int a = std::max(p.j0 >> 2, tlo), b = std::min(p.j1 >> 2, thi);
      for (int t = a; t <= b; t++) s.pt.push_back({t, i});
    }
    std::sort(s.deltas.begin(), s.deltas.end(), [](const Delta& a, const Delta& b) { return a.col < b.col; });
    std::sort(s.pt.begin(), s.pt.end());
    BS<NW> Wm[4]; BS<1> W4[4]; float Wa[4] = {0, 0, 0, 0};
    for (int r = 0; r < 4; r++) { Wm[r].zero(); W4[r].zero(); }
    size_t di = 0;
    auto apply_deltas = [&](int upto) {  // all deltas with col <= upto
      while (di < s.deltas.size() && s.deltas[di].col <= upto) {
        const Delta& d = s.deltas[di++];
        if (any_mask && d.k0 < d.k1) { uint64_t m[NW]; range_mask(d.k0, d.k1, NW, m); Wm[d.r].add(m, d.dir); }
        if (any_alpha) {
          Wa[d.r] += d.dir * d.h;
          if (d.k40 < d.k41) { uint64_t m[1]; range_mask(d.k40, d.k41, 1, m); W4[d.r].add(m, d.dir); }
        }
      }
    };
    auto gap_filled = [&]() -> bool {
      if (any_mask) {
        uint64_t c[NW]; Wm[0].cover(rule, c);
        bool v = c[0] & 1;
        for (int r = 0; r < 4; r++) {  // the gap must be uniform; count violations (a bug if ever nonzero)
          uint64_t d[NW]; Wm[r].cover(rule, d);
          for (int w = 0; w < NW; w++) if (d[w] != (v ? ~0ull : 0ull)) { ro.n_gap_violations++; r = 4; break; }
        }
        return v;
      }
      float a = Wa[0];
      if (rule) { long k = std::lround(a); return (k & 1) != 0; }
      return std::fabs(a) >= 0.5f;
    };
    auto push_span = [&](int x0, int x1, uint32_t op, uint32_t off) {
      if (!s.spans.empty()) {
        Span& b = s.spans.back();
        if (b.x1 == x0 && b.op == op && (op == OP_FILL || b.off + uint32_t((b.x1 - b.x0) * (op == OP_MASK ? 4 * mw32 : 2)) == off)) { b.x1 = x1; return; }
      }
      s.spans.push_back({x0, x1, op, off});
    };
    int cur = T.x0;
    size_t pi = 0;
    const int* counts_row = nullptr; (void)counts_row;
    for (size_t ti = 0; ti < s.pt.size();) {
      int tile = s.pt[ti].first;
      size_t te = ti;
      while (te < s.pt.size() && s.pt[te].first == tile) te++;
      int xt = tile * 4;
      apply_deltas(cur);
      if (xt > cur && gap_filled()) { push_span(cur, xt, OP_FILL, 0); ro.n_fill_px += 4 * (xt - cur); }
      bool tmask = cfg.mode == Mode::Mask || (cfg.mode == Mode::Hybrid && s.counts[tile - tlo] >= 2);
      if (tmask) {
        BS<NW> acc[4][4];
        for (int jj = 0; jj < 4; jj++) { apply_deltas(xt + jj); for (int r = 0; r < 4; r++) acc[r][jj] = Wm[r]; }
        for (size_t q = ti; q < te; q++) {
          const Piece& p = s.pieces[s.pt[q].second];
          if (p.k0 >= p.k1) continue;
          int wa = p.k0 >> 6, wb = (p.k1 - 1) >> 6;
          float* t = s.t.data();
          for (int k = wa * 64; k < (wb + 1) * 64; k++) t[k] = (p.xt + (p.base + pat.sy[k]) * p.slope) - pat.sx[k];
          uint64_t rm[NW]; range_mask(p.k0, p.k1, NW, rm);
          int ja = std::max(p.j0, xt), jb = std::min(p.j1, xt + 3);
          for (int j = ja; j <= jb; j++) {
            uint64_t m[NW];
            for (int w = 0; w < NW; w++) m[w] = 0;
            lt_bits(t + 64 * wa, wb - wa + 1, float(j), m + wa);
            for (int w = 0; w < NW; w++) m[w] &= rm[w];
            acc[p.r][j - xt].add(m, p.dir);
          }
        }
        // classify + emit
        uint64_t cov[4][4][NW];
        bool full = true, empty = true;
        for (int r = 0; r < 4; r++) for (int jj = 0; jj < 4; jj++) {
          acc[r][jj].cover(rule, cov[r][jj]);
          for (int w = 0; w < NW; w++) { full &= cov[r][jj][w] == ~0ull; empty &= cov[r][jj][w] == 0; }
        }
        if (full) { push_span(xt, xt + 4, OP_FILL, 0); ro.n_fill_px += 16; }
        else if (!empty) {
          uint32_t off = uint32_t(ro.data.size());
          for (int jj = 0; jj < 4; jj++) for (int r = 0; r < 4; r++)
            for (int w = 0; w < NW; w++) { ro.data.push_back(uint32_t(cov[r][jj][w])); ro.data.push_back(uint32_t(cov[r][jj][w] >> 32)); }
          push_span(xt, xt + 4, OP_MASK, off);
          ro.n_mask_px += 16;
        }
      } else {
        float acc[4][4]; BS<1> acc4[4][4];
        for (int jj = 0; jj < 4; jj++) {
          apply_deltas(xt + jj);
          for (int r = 0; r < 4; r++) { acc[r][jj] = Wa[r]; acc4[r][jj] = W4[r]; }
        }
        for (size_t q = ti; q < te; q++) {
          const Piece& p = s.pieces[s.pt[q].second];
          float h = p.lb - p.la;
          int ja = std::max(p.j0, xt), jb = std::min(p.j1, xt + 3);
          float t4[64];
          bool has4 = p.k40 < p.k41;
          if (has4) for (int k = 0; k < 4; k++) t4[k] = (p.xt + (p.base + pat4.sy[k]) * p.slope) - pat4.sx[k];
          uint64_t rm4; range_mask(p.k40, p.k41, 1, &rm4);
          for (int j = ja; j <= jb; j++) {
            acc[p.r][j - xt] += p.dir * h * area_right(p.xa, p.xb, float(j));
            if (has4) {
              uint64_t m = 0;
              for (int k = 0; k < 4; k++) m |= uint64_t(t4[k] < float(j)) << k;
              m &= rm4;
              acc4[p.r][j - xt].add(&m, p.dir);
            }
          }
        }
        uint32_t aw[4] = {0, 0, 0, 0}, bw[4] = {0, 0, 0, 0};
        bool full = true, empty = true;
        for (int jj = 0; jj < 4; jj++) for (int r = 0; r < 4; r++) {
          float a = acc[r][jj], c;
          if (rule) { a = std::fabs(a); a = a - 2.f * std::floor(a * 0.5f); c = a > 1.f ? 2.f - a : a; }
          else c = std::min(1.f, std::fabs(a));
          uint32_t q8 = uint32_t(std::lround(c * 255.f));
          uint64_t m4; acc4[r][jj].cover(rule, &m4);
          aw[jj] |= q8 << (8 * r);
          bw[jj] |= uint32_t(m4 & 15) << (4 * r);
          full &= q8 == 255 && (m4 & 15) == 15; empty &= q8 == 0 && (m4 & 15) == 0;
        }
        if (full) { push_span(xt, xt + 4, OP_FILL, 0); ro.n_fill_px += 16; }
        else if (!empty) {
          uint32_t off = uint32_t(ro.data.size());
          for (int jj = 0; jj < 4; jj++) { ro.data.push_back(aw[jj]); ro.data.push_back(bw[jj]); }
          push_span(xt, xt + 4, OP_ALPHA, off);
          ro.n_alpha_px += 16;
        }
      }
      cur = xt + 4;
      ti = te;
    }
    (void)pi;
    apply_deltas(cur);
    if (T.x1 > cur && gap_filled()) { push_span(cur, T.x1, OP_FILL, 0); ro.n_fill_px += 4 * (T.x1 - cur); }
    (void)clip;
  }

  void emit_spans(const Target& T, Scratch& s, uint32_t paint, bool clip, bool scoped) {
    const int wpc_mask = 4 * out->mw32;  // u32 words per column
    for (const Span& sp : s.spans) {
      int x = std::max(sp.x0, T.x0);
      int xe = std::min(sp.x1, T.x1);
      while (x < xe) {
        int wt = (x - T.x0) / ww;
        int wx0 = T.x0 + wt * ww;
        int x1 = std::min(xe, wx0 + ww);
        uint32_t op = sp.op;
        uint32_t off = sp.off;
        if (op == OP_MASK) off += uint32_t(x - sp.x0) * wpc_mask;
        if (op == OP_ALPHA) off += uint32_t(x - sp.x0) * 2;
        if (clip) {
          uint32_t cop = op == OP_FILL ? OP_CLIP_FILL : op == OP_MASK ? OP_CLIP_MASK : OP_CLIP_ALPHA;
          auto& v = s.clip_cmds[wt];
          v.push_back(cmd_word(cop, x - wx0, x1 - 1 - wx0, 0));
          v.push_back(cop != OP_CLIP_FILL ? off : 0u);
        } else {
          auto& v = s.wt_cmds[wt];
          bool ok = true;
          if (scoped) {
            if (s.clip_cmds[wt].empty()) ok = false;
            else if (!s.pushed[wt]) {
              v.push_back(cmd_word(OP_CLIP_PUSH, 0, ww - 1, 0)); v.push_back(0);
              v.insert(v.end(), s.clip_cmds[wt].begin(), s.clip_cmds[wt].end());
              s.pushed[wt] = 1;
            }
          }
          if (ok) {
            v.push_back(cmd_word(op, x - wx0, x1 - 1 - wx0, paint));
            v.push_back(op != OP_FILL ? off : 0u);
          }
        }
        x = x1;
      }
    }
  }

  template <int NW>
  void process_row(int R, Scratch& s, RowOut& ro) {
    ro.clear();
    const auto& list = row_items[R];
    if (list.empty()) return;
    // group by target, keeping paint order inside each target
    s.items.assign(list.begin(), list.end());
    std::stable_sort(s.items.begin(), s.items.end(), [&](int a, int b) { return items_cap[a].target < items_cap[b].target; });
    for (size_t gi = 0; gi < s.items.size();) {
      int t = items_cap[s.items[gi]].target;
      size_t ge = gi;
      while (ge < s.items.size() && items_cap[s.items[ge]].target == t) ge++;
      const Target& T = targets[t];
      int ntw = T.tiles_x, nt4 = (T.x1 - T.x0) / 4;
      if (int(s.wt_cmds.size()) < ntw) { s.wt_cmds.resize(ntw); s.clip_cmds.resize(ntw); }
      for (int w = 0; w < ntw; w++) { s.wt_cmds[w].clear(); s.clip_cmds[w].clear(); }
      s.pushed.assign(ntw, 0);
      s.counts.assign(nt4, 0);
      // pass 1: pieces and (hybrid) per-tile edge counts
      s.pieces.clear(); s.ranges.clear();
      std::vector<int>& tiles = s.tiles;
      int last_clip = -2;
      std::vector<std::pair<int, std::pair<int, int>>> clip_ranges;  // clip item -> piece range
      for (size_t k = gi; k < ge; k++) {
        const Item& it = items_cap[s.items[k]];
        if (it.clip != last_clip) {
          last_clip = it.clip;
          if (it.clip >= 0) {
            int b = int(s.pieces.size());
            make_pieces(items_cap[it.clip], R, s);
            clip_ranges.push_back({it.clip, {b, int(s.pieces.size())}});
            touched_tiles(T, b, int(s.pieces.size()), s, tiles); for (int x : tiles) if (s.counts[x - T.x0 / 4] < 255) s.counts[x - T.x0 / 4]++;
          }
        }
        int b = int(s.pieces.size());
        if (it.kind != IK_IMAGE) make_pieces(it, R, s);
        s.ranges.push_back({b, int(s.pieces.size())});
        if (it.kind != IK_IMAGE) {
          touched_tiles(T, b, int(s.pieces.size()), s, tiles);
          for (int x : tiles) if (s.counts[x - T.x0 / 4] < 255) s.counts[x - T.x0 / 4]++;
        }
      }
      // pass 2: sweep and emit
      int scope = -1;
      size_t cri = 0;
      auto close_scope = [&]() {
        if (scope < 0) return;
        for (int w = 0; w < ntw; w++) {
          if (s.pushed[w]) { s.wt_cmds[w].push_back(cmd_word(OP_CLIP_POP, 0, ww - 1, 0)); s.wt_cmds[w].push_back(0); }
          s.pushed[w] = 0; s.clip_cmds[w].clear();
        }
        scope = -1;
      };
      last_clip = -2;
      for (size_t k = gi; k < ge; k++) {
        const Item& it = items_cap[s.items[k]];
        if (it.clip != last_clip) {
          last_clip = it.clip;
          close_scope();
          if (it.clip >= 0) {
            scope = it.clip;
            auto cr = clip_ranges[cri++].second;
            sweep<NW>(items_cap[it.clip], T, R, cr.first, cr.second, s, ro, true);
            emit_spans(T, s, 0, true, false);
          }
        }
        if (it.kind == IK_IMAGE) {
          s.spans.clear();
          int y = 4 * R;
          if (y >= int(it.bb[1]) && y < int(it.bb[3])) s.spans.push_back({int(it.bb[0]), int(it.bb[2]), OP_FILL, 0});
        } else {
          sweep<NW>(it, T, R, s.ranges[k - gi].first, s.ranges[k - gi].second, s, ro, false);
        }
        emit_spans(T, s, uint32_t(it.paint), false, scope >= 0);
      }
      close_scope();
      // flush wide tiles of this target
      int trow = R - T.y0 / 4;
      (void)trow;
      for (int w = 0; w < ntw; w++) {
        auto& v = s.wt_cmds[w];
        if (v.empty()) continue;
        uint8_t cx = 0;
        for (int k = (ww / 4) * w; k < (ww / 4) * (w + 1) && k < nt4; k++) cx |= s.counts[k] >= 2;
        ro.entries.push_back({t, w, uint32_t(ro.cmds.size()), uint32_t(v.size()), cx});
        ro.cmds.insert(ro.cmds.end(), v.begin(), v.end());
      }
      gi = ge;
    }
  }

  ThreadPool* pool = nullptr;

  void build(int f, float sc, FrameBuffers& o) {
    double t0 = now_ms();
    out = &o; frame = f; scale = sc;
    W = int(std::lround(dl.width * sc)); H = int(std::lround(dl.height * sc));
    WA = align_up(W, kWideW); HA = align_up(H, kWideH);
    o.width = W; o.height = H; o.mode = cfg.mode; o.samples = cfg.samples; o.wide_w = ww;
    o.mw32 = cfg.mode == Mode::Analytic ? 0 : cfg.samples / 32;
    const int* mb = cfg.samples == 256 ? S1_MSAA4_BITS_256 : S1_MSAA4_BITS_64;
    o.msaa_bits = uint32_t(mb[0]) | uint32_t(mb[1]) << 8 | uint32_t(mb[2]) << 16 | uint32_t(mb[3]) << 24;
    for (int i = 0; i < 3; i++) o.background[i] = dl.background[i] / 255.f;
    o.background[3] = 1.f;
    walk();
    flatten_all();
    double t1 = now_ms();
    layout_targets();
    bucket_all();
    // tile tables
    uint32_t tb = 0;
    for (auto& T : targets) { T.tile_base = tb; tb += uint32_t(3 * T.tiles_x * T.tiles_y); }
    int nrows = HA / 4;
    rows.resize(nrows);
    scratch.resize(pool->size());
    for (auto& s : scratch) s.t.resize(256 + 64);
    pool->parallel_for(nrows, [&](int R, int tid) {
      if (nw == 4) process_row<4>(R, scratch[tid], rows[R]); else process_row<1>(R, scratch[tid], rows[R]);
    });
    double t2 = now_ms();
    // assemble
    uint32_t cb = tb, dbase = 0;
    o.n_mask_px = o.n_alpha_px = o.n_fill_px = o.n_gap_violations = 0;
    for (auto& r : rows) {
      r.cmd_base = cb; r.data_base = dbase; cb += uint32_t(r.cmds.size()); dbase += uint32_t(r.data.size());
      o.n_mask_px += r.n_mask_px; o.n_alpha_px += r.n_alpha_px; o.n_fill_px += r.n_fill_px; o.n_gap_violations += r.n_gap_violations;
    }
    o.cmds.resize(cb);
    o.data.resize(std::max<uint32_t>(dbase, 4));
    memset(o.cmds.data(), 0, size_t(tb) * 4);
    pool->parallel_for(nrows, [&](int R, int) {
      RowOut& r = rows[R];
      if (!r.cmds.empty()) memcpy(o.cmds.data() + r.cmd_base, r.cmds.data(), r.cmds.size() * 4);
      if (!r.data.empty()) memcpy(o.data.data() + r.data_base, r.data.data(), r.data.size() * 4);
      for (const auto& e : r.entries) {
        const Target& T = targets[e.target];
        uint32_t idx = T.tile_base + 3 * uint32_t((R - T.y0 / 4) * T.tiles_x + e.wt);
        o.cmds[idx] = r.cmd_base + e.start; o.cmds[idx + 1] = e.count; o.cmds[idx + 2] = r.data_base;
      }
    });
    // wide-tile lists per target (appended to cmds)
    {
      std::vector<std::vector<uint8_t>> flags(targets.size());
      for (size_t t = 0; t < targets.size(); t++) flags[t].assign(size_t(targets[t].tiles_x) * targets[t].tiles_y, 0);
      for (int R = 0; R < nrows; R++) for (const auto& e : rows[R].entries)
        if (e.complex) flags[e.target][size_t(R - targets[e.target].y0 / 4) * targets[e.target].tiles_x + e.wt] = 1;
      o.n_complex_tiles = o.n_tiles = 0;
      for (size_t t = 0; t < targets.size(); t++) {
        Target& T = targets[t];
        if (!T.has_content && t) continue;
        T.simple_base = uint32_t(o.cmds.size());
        for (size_t i = 0; i < flags[t].size(); i++) if (!flags[t][i]) o.cmds.push_back(uint32_t(i));
        T.n_simple = uint32_t(o.cmds.size()) - T.simple_base;
        T.complex_base = uint32_t(o.cmds.size());
        for (size_t i = 0; i < flags[t].size(); i++) if (flags[t][i]) o.cmds.push_back(uint32_t(i));
        T.n_complex = uint32_t(o.cmds.size()) - T.complex_base;
        o.n_complex_tiles += T.n_complex; o.n_tiles += flags[t].size();
      }
    }
    // targets, order, pools
    o.targets = targets;
    o.order.clear();
    for (int d = 2; d >= 1; d--) for (size_t t = 1; t < targets.size(); t++) if (targets[t].depth == d && targets[t].has_content) o.order.push_back(int(t));
    o.order.push_back(0);
    o.pool_words[0] = o.pool_words[1] = o.pool_words[2] = 0;
    for (size_t t = 0; t < o.targets.size(); t++) {
      Target& T = o.targets[t];
      if (!T.has_content && t) continue;
      uint32_t words = uint32_t((T.x1 - T.x0) * (T.y1 - T.y0)) * 2;
      T.out_offset = o.pool_words[T.depth];
      o.pool_words[T.depth] += words;
    }
    for (size_t i = 0; i < n_items; i++) {
      const Item& it = items_cap[i];
      if (it.kind == IK_IMAGE) o.paints[it.paint].ramp = o.targets[it.child].out_offset;
    }
    o.ramps = ramps;
    if (o.paints.empty()) { GpuPaint z; memset(&z, 0, sizeof z); o.paints.push_back(z); }  // the GPU stages paint 0 for clip-only commands
    if (o.ramps.empty()) o.ramps.push_back(0);
    o.n_segments = 0;
    for (size_t i = 0; i < n_items; i++) o.n_segments += items_cap[i].segs.size();
    o.n_cmds = cb - tb;
    double t3 = now_ms();
    o.t_flatten_ms = t1 - t0; o.t_rows_ms = t2 - t1; o.t_assemble_ms = t3 - t2; o.t_total_ms = t3 - t0;
  }
};

StripBuilder::StripBuilder(const pdl::DisplayList& dl, Config cfg) : cfg_(cfg) {
  pool_ = new ThreadPool(cfg.threads);
  impl_ = new Impl(dl, cfg);
  impl_->pool = pool_;
}
StripBuilder::~StripBuilder() { delete impl_; delete pool_; }
void StripBuilder::build(int frame, float scale, FrameBuffers& out) { impl_->build(frame, scale, out); }

}  // namespace s1
