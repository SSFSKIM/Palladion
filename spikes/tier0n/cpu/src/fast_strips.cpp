// C0+'s strip builder (fast.h): production's strips.cpp (cpp/render/tier0/src/strips.cpp) restructured;
// every piece of arithmetic below is production's, in production's order. Comments mark what differs.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <mutex>
#include <string>

#include "coverage.h"
#include "flat.h"
#include "tier0n/cpu/fast.h"
#include "tier0n/cpu/pool.h"
#include "tier0n/cpu/reuse.h"

#if defined(__x86_64__)
#include <immintrin.h>
#endif

namespace tier0n::cpu {
using namespace palladion::render::tier0;
namespace curve = palladion::curve;

#ifdef TIER0N_FAST_PROF
// Cycle counters per thread for the rows phase (a profiling build only).
enum ProfSlot { kPPieces, kPStamps, kPSweepPrep, kPSort, kPMask, kPMaskT, kPAlpha, kPExact, kPGap, kPEmit, kPEntries, kPSlots };
const char* const kProfNames[kPSlots] = {"pieces", "stamps", "sweep_prep", "sort", "mask", "mask_t", "alpha", "exact", "gap", "emit", "entries"};
thread_local uint64_t tl_prof[kPSlots];
inline uint64_t ticks() {
#if defined(__x86_64__)
  return __rdtsc();
#else
  uint64_t v;
  asm volatile("mrs %0, cntvct_el0" : "=r"(v));
  return v;
#endif
}
struct ProfScope {
  int slot;
  uint64_t t;
  explicit ProfScope(int s) : slot(s), t(ticks()) {}
  ~ProfScope() { tl_prof[slot] += ticks() - t; }
};
#define PROF(slot) ProfScope prof_scope_##slot(slot)
#else
#define PROF(slot)
#endif

namespace {

using detail::area_right;
using detail::range_mask;
using detail::Samples;
using detail::Winding;

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

int floor_clamped(float v, int lo, int hi) {
  if (!(v >= float(lo))) return lo;
  if (!(v <= float(hi))) return hi;
  return int(std::floor(v));
}

struct Item {
  const Draw* draw = nullptr;
  bool visible = false;
  uint32_t paint = 0;
  int rule = 0;
  curve::Bounds bb;
  int row0 = 0, row1 = -1;
  int span1 = -1;  // row1 as item_work left it (prepare resets row1 every build; a kept item restores it)
  std::vector<curve::Segment> segs;
  std::vector<uint32_t> contours;
  std::vector<uint32_t> bucket_off, bucket;
};

struct Piece {
  int r, dir;
  uint32_t seg;
  int j0, j1;
  int k0, k1, k40, k41;
  float la, lb, xa, xb;
  double x0, slope;
  float x0f, slopef;
  bool near;
};
struct Delta {
  int col, r, dir, k0, k1, k40, k41;
  float h;
};
struct Span {
  int x0, x1;
  uint32_t op, off;
};

struct alignas(64) RowOut {
  struct Entry {
    int wt;
    uint32_t start, count, complex;
  };
  std::vector<uint32_t> cmds, data;
  std::vector<Entry> entries;
  uint64_t mask_px = 0, alpha_px = 0, fill_px = 0, gap_violations = 0, self_mask_px = 0, complex4 = 0;
  uint32_t cmd_base = 0, data_base = 0, complex_wt = 0, complex_wt_base = 0;
  void clear() {
    cmds.clear();
    data.clear();
    entries.clear();
    mask_px = alpha_px = fill_px = gap_violations = self_mask_px = complex4 = 0;
    complex_wt = 0;
  }
};

struct Counters {  // a row's statistics, kept in registers and stored once (production's RowOut fields)
  uint64_t mask_px = 0, alpha_px = 0, fill_px = 0, gap_violations = 0, self_mask_px = 0;
};

struct alignas(64) Scratch {
  std::vector<Piece> pieces;
  std::vector<std::pair<int, int>> ranges;
  std::vector<Delta> deltas, deltas_tmp;
  std::vector<std::pair<int, int>> pt, pt_tmp;
  std::vector<int> cnt;  // counting sort
  std::vector<Span> spans;
  std::vector<uint8_t> counts;
  std::vector<uint32_t> stamp;
  uint32_t gen = 0;
  std::vector<std::vector<uint32_t>> wt_cmds;
  std::vector<curve::Point> fbuf;  // flattening
  std::vector<uint32_t> fill;      // bucketing
  alignas(32) float t[kSamples];
  char pad[64];
};

// t[k] = (x0f + (sy[k] - la) * slopef) - sx[k] for the 64 samples: production's expression, its operations
// in its order (no contraction anywhere in this build), eight lanes at a time where AVX2 is present.
#if defined(__x86_64__)
__attribute__((target("avx2"))) void near_t_avx2(float* t, const float* sx, const float* sy, float x0f, float la,
                                                 float slopef) {
  const __m256 vx = _mm256_set1_ps(x0f), vla = _mm256_set1_ps(la), vs = _mm256_set1_ps(slopef);
  for (int k = 0; k < kSamples; k += 8) {
    __m256 d = _mm256_mul_ps(_mm256_sub_ps(_mm256_loadu_ps(sy + k), vla), vs);
    _mm256_store_ps(t + k, _mm256_sub_ps(_mm256_add_ps(vx, d), _mm256_loadu_ps(sx + k)));
  }
}
const bool kAvx2 = (__builtin_cpu_init(), __builtin_cpu_supports("avx2"));
#endif
inline void near_t(float* t, const float* sx, const float* sy, float x0f, float la, float slopef) {
#if defined(__x86_64__)
  if (kAvx2) return near_t_avx2(t, sx, sy, x0f, la, slopef);
#endif
  for (int k = 0; k < kSamples; ++k) t[k] = (x0f + (sy[k] - la) * slopef) - sx[k];
}

// Stable orderings without allocation. Production sorts the deltas with std::stable_sort by column and
// the (tile, piece) pairs with std::sort lexicographically; the pairs are generated with ascending piece
// indices, so a stable sort by tile gives the lexicographic order. Both results are unique, so these
// sorts reproduce production's order element for element.
template <class T, class Key>
void stable_sort_small(std::vector<T>& v, std::vector<T>& tmp, std::vector<int>& cnt, Key key) {
  const size_t n = v.size();
  if (n < 2) return;
  if (n <= 24) {
    for (size_t i = 1; i < n; ++i) {
      T x = v[i];
      int kx = key(x);
      size_t j = i;
      while (j > 0 && key(v[j - 1]) > kx) {
        v[j] = v[j - 1];
        --j;
      }
      v[j] = x;
    }
    return;
  }
  int lo = key(v[0]), hi = lo;
  bool sorted = true;
  for (size_t i = 1; i < n; ++i) {
    int k = key(v[i]);
    sorted &= k >= key(v[i - 1]);
    lo = std::min(lo, k);
    hi = std::max(hi, k);
  }
  if (sorted) return;
  const size_t range = size_t(hi - lo) + 1;
  if (range > 4 * n + 1024) {  // sparse keys: a merge sort (stable) on the reused buffer
    tmp.resize(n);
    std::stable_sort(v.begin(), v.end(), [&](const T& a, const T& b) { return key(a) < key(b); });
    return;
  }
  cnt.assign(range + 1, 0);
  for (const T& x : v) ++cnt[size_t(key(x) - lo) + 1];
  for (size_t i = 1; i <= range; ++i) cnt[i] += cnt[i - 1];
  tmp.resize(n);
  for (const T& x : v) tmp[size_t(cnt[size_t(key(x) - lo)]++)] = x;
  v.swap(tmp);
}

}  // namespace

struct FastBuilder::Impl {
  SpinPool pool;
  Config cfg;
  Samples pat, pat4;
  int order4[4] = {0, 1, 2, 3};
  int ww = 64, W = 0, H = 0, WA = 0, HA = 0;
  std::vector<Item> items;
  size_t n_items = 0;
  std::vector<std::vector<int>> row_items;
  std::vector<std::pair<uint64_t, int>> row_order;  // (estimated cost, row), heaviest first
  std::vector<RowOut> rows;
  std::vector<Scratch> scratch;
  std::map<std::string, double> stage;
  UploadLayout lay;
  // per-row reuse: valid only under `hdr` and only after a build that completed with draw keys
  Key128 hdr;
  bool hdr_ok = false, rows_ok = false;
  std::vector<Key128> item_key, row_key, row_key_new;
  std::vector<uint8_t> item_ok;
  std::vector<int> rebuild;
  RowReuseStats rstats;

  explicit Impl(int threads) : pool(threads) { scratch.resize(size_t(pool.size())); }

  void set_pattern(const SamplePattern& sp) {
    if (sp.bits.size() != 4) throw std::invalid_argument("tier 0 takes 4 3D sample positions");
    pat.n = kSamples;
    for (int k = 0; k < kSamples; ++k) {
      pat.sx[k] = sp.x[size_t(k)];
      pat.sy[k] = sp.y[size_t(k)];
    }
    int idx[4] = {0, 1, 2, 3};
    std::sort(idx, idx + 4, [&](int a, int b) { return sp.bits[size_t(a)] < sp.bits[size_t(b)]; });
    pat4.n = 4;
    for (int j = 0; j < 4; ++j) {
      order4[j] = idx[j];
      pat4.sx[j] = pat.sx[sp.bits[size_t(idx[j])]];
      pat4.sy[j] = pat.sy[sp.bits[size_t(idx[j])]];
    }
  }

  // ------------------------------------------------ items: flatten and bucket, fused (production's phase A
  // and bucket_all, per item, with the curve buffer and the bucket fill array from the thread's scratch)
  void item_work(Item& it, Scratch& s, const curve::Bounds& view) const {
    it.segs.clear();
    it.bb = curve::Bounds{};
    it.contours.clear();
    fl::flatten(*it.draw->path, it.draw->transform, cfg.tolerance, it.segs, {&it.bb, &view, &it.contours}, s.fbuf);
    it.bucket_off.clear();
    it.bucket.clear();
    it.row1 = -1;
    if (it.segs.empty()) return;
    const int nrows = HA / kTileRows;
    int r0 = floor_clamped(it.bb.y0, -1, HA) >> 2, r1 = floor_clamped(it.bb.y1, -1, HA) >> 2;
    r0 = std::max(r0, 0);
    r1 = std::min(r1, nrows - 1);
    if (r1 < r0) return;
    it.row0 = r0;
    it.row1 = r1;
    int nr = r1 - r0 + 1;
    it.bucket_off.assign(size_t(nr) + 1, 0);
    auto span = [&](const curve::Segment& g, int& a, int& b) {
      a = std::max(floor_clamped(std::min(g.y0, g.y1), -1, HA) >> 2, r0);
      b = std::min(floor_clamped(std::max(g.y0, g.y1), -1, HA) >> 2, r1);
    };
    for (const auto& g : it.segs) {
      int a, b;
      span(g, a, b);
      for (int r = a; r <= b; ++r) ++it.bucket_off[size_t(r - r0 + 1)];
    }
    for (int r = 0; r < nr; ++r) it.bucket_off[size_t(r + 1)] += it.bucket_off[size_t(r)];
    it.bucket.resize(it.bucket_off[size_t(nr)]);
    s.fill.assign(it.bucket_off.begin(), it.bucket_off.end() - 1);
    for (uint32_t si = 0; si < it.segs.size(); ++si) {
      int a, b;
      span(it.segs[si], a, b);
      for (int r = a; r <= b; ++r) it.bucket[s.fill[size_t(r - r0)]++] = si;
    }
  }

  // ------------------------------------------------ rows (production's phase B)
  void make_pieces(const Item& it, int R, Scratch& s) const {
    const uint32_t* b = it.bucket.data() + it.bucket_off[size_t(R - it.row0)];
    const uint32_t* e = it.bucket.data() + it.bucket_off[size_t(R - it.row0 + 1)];
    const int y0 = 4 * R;
    for (; b < e; ++b) {
      const curve::Segment& g = it.segs[*b];
      if (g.y0 == g.y1) {
        int r = floor_clamped(g.y0, y0 - 1, y0 + 4) - y0;
        if (r < 0 || r > 3) continue;
        Piece p{};
        p.r = r;
        p.seg = *b;
        p.j0 = floor_clamped(std::min(g.x0, g.x1), -1, WA + 1);
        p.j1 = floor_clamped(std::max(g.x0, g.x1), -1, WA + 1);
        s.pieces.push_back(p);
        continue;
      }
      bool down = g.y1 > g.y0;
      float xt = down ? g.x0 : g.x1, yt = down ? g.y0 : g.y1;
      float xb = down ? g.x1 : g.x0, yb = down ? g.y1 : g.y0;
      const double dslope = (double(xb) - double(xt)) / (double(yb) - double(yt));
      const double ymid = 0.5 * (double(yt) + double(yb));
      int rb = std::max(0, floor_clamped(yt, y0 - 1, y0 + 4) - y0);
      int re = std::min(3, -floor_clamped(-yb, -(y0 + 5), -(y0 - 1)) - 1 - y0);
      for (int r = rb; r <= re; ++r) {
        float py = float(y0 + r);
        float ya = std::max(yt, py), yb2 = std::min(yb, py + 1);
        if (!(ya < yb2)) continue;
        const bool from_top = double(py) <= ymid;
        const double ax = from_top ? xt : xb, ay = from_top ? yt : yb;
        auto x_at = [&](float y) { return ax + (double(y) - ay) * dslope; };
        Piece p;
        p.r = r;
        p.seg = *b;
        p.dir = down ? 1 : -1;
        p.la = ya - py;
        p.lb = yb2 - py;
        p.x0 = x_at(ya);
        p.slope = dslope;
        p.x0f = float(p.x0);
        p.slopef = float(dslope);
        p.near = std::abs(p.x0) <= 8192.0 && std::abs(dslope) <= 1024.0;
        p.xa = float(p.x0);
        p.xb = float(x_at(yb2));
        float mn = std::min(p.xa, p.xb), mx = std::max(p.xa, p.xb);
        p.j0 = floor_clamped(mn - 1e-2f, -1, WA + 1);
        p.j1 = floor_clamped(mx + 1e-2f, -1, WA + 1);
        p.k0 = pat.first_at_or_above(p.la);
        p.k1 = pat.first_at_or_above(p.lb);
        p.k40 = pat4.first_at_or_above(p.la);
        p.k41 = pat4.first_at_or_above(p.lb);
        s.pieces.push_back(p);
      }
    }
  }

  bool analytic_exact(const Item& it, size_t ti, size_t te, int xt, int y0, const Scratch& s) const {
    uint32_t seg[4][4][detail::kMaxShortcut];
    int n[4][4] = {};
    bool shared = false;
    for (size_t q = ti; q < te; ++q) {
      const Piece& p = s.pieces[size_t(s.pt[q].second)];
      int ja = std::max(p.j0, xt), jb = std::min(p.j1, xt + 3);
      for (int j = ja; j <= jb; ++j) {
        int& c = n[p.r][j - xt];
        if (c == detail::kMaxShortcut) return false;
        seg[p.r][j - xt][c++] = p.seg;
        shared |= c > 1;
      }
    }
    if (!shared) return true;
    for (int r = 0; r < 4; ++r)
      for (int jj = 0; jj < 4; ++jj)
        if (n[r][jj] > 1 && !detail::single_arc(it.segs, it.contours, seg[r][jj], n[r][jj], float(xt + jj), float(y0 + r)))
          return false;
    return true;
  }

  template <int P>
  void sweep(const Item& it, int pb, int pe, int y0, Scratch& s, RowOut& ro, Counters& C) const {
    const int rule = it.rule;
    const bool any_mask = cfg.mode != Mode::Analytic, any_alpha = cfg.mode != Mode::Mask64;
    s.deltas.clear();
    s.pt.clear();
    s.spans.clear();
    const int thi = WA / 4 - 1;
    {
      PROF(kPSweepPrep);
      for (int i = pb; i < pe; ++i) {
        const Piece& p = s.pieces[size_t(i)];
        if (p.j0 >= WA) continue;
        if (p.dir) s.deltas.push_back({p.j1 + 1, p.r, p.dir, p.k0, p.k1, p.k40, p.k41, p.lb - p.la});
        int a = std::max(p.j0 >> 2, 0), b = std::min(p.j1 >> 2, thi);
        for (int t = a; t <= b; ++t) s.pt.push_back({t, i});
      }
    }
    // differs: allocation-free stable sorts (see stable_sort_small)
    {
      PROF(kPSort);
      stable_sort_small(s.deltas, s.deltas_tmp, s.cnt, [](const Delta& d) { return d.col; });
      stable_sort_small(s.pt, s.pt_tmp, s.cnt, [](const std::pair<int, int>& q) { return q.first; });
    }
    Winding<P> Wm[4], W4[4];
    float Wa[4] = {0, 0, 0, 0};
    size_t di = 0;
    auto apply_deltas = [&](int upto) {
      while (di < s.deltas.size() && s.deltas[di].col <= upto) {
        const Delta& d = s.deltas[di++];
        if (any_mask) Wm[d.r].add(range_mask(d.k0, d.k1), d.dir);
        if (any_alpha) {
          Wa[d.r] += float(d.dir) * d.h;
          W4[d.r].add(range_mask(d.k40, d.k41), d.dir);
        }
      }
    };
    auto gap_filled = [&]() -> bool {
      if (any_mask) {
        bool v = Wm[0].cover(rule) & 1;
        for (int r = 0; r < 4; ++r)
          if (Wm[r].cover(rule) != (v ? ~0ull : 0ull)) {
            ++C.gap_violations;
            break;
          }
        return v;
      }
      if (rule) return (std::lround(Wa[0]) & 1) != 0;
      return std::fabs(Wa[0]) >= 0.5f;
    };
    auto push_span = [&](int x0, int x1, uint32_t op, uint32_t off) {
      if (!s.spans.empty()) {
        Span& b = s.spans.back();
        uint32_t words = uint32_t(b.x1 - b.x0) * (op == kOpMask ? 8u : 2u);
        if (b.x1 == x0 && b.op == op && (op == kOpFill || b.off + words == off)) {
          b.x1 = x1;
          return;
        }
      }
      s.spans.push_back({x0, x1, op, off});
    };
    int cur = 0;
    for (size_t ti = 0; ti < s.pt.size();) {
      int tile = s.pt[ti].first;
      size_t te = ti;
      while (te < s.pt.size() && s.pt[te].first == tile) ++te;
      int xt = tile * 4;
      {
        PROF(kPGap);
        apply_deltas(cur);
        if (xt > cur && gap_filled()) {
          push_span(cur, xt, kOpFill, 0);
          C.fill_px += uint64_t(4 * (xt - cur));
        }
      }
      bool tmask;
      {
        PROF(kPExact);
        tmask = cfg.mode == Mode::Mask64 ||
                (cfg.mode == Mode::Hybrid64 && (s.counts[size_t(tile)] >= 2 || !analytic_exact(it, ti, te, xt, y0, s)));
      }
      if (tmask) {
        PROF(kPMask);
        Winding<P> acc[4][4];
        for (int jj = 0; jj < 4; ++jj) {
          apply_deltas(xt + jj);
          for (int r = 0; r < 4; ++r) acc[r][jj] = Wm[r];
        }
        for (size_t q = ti; q < te; ++q) {
          const Piece& p = s.pieces[size_t(s.pt[q].second)];
          if (p.k0 >= p.k1) continue;
#ifdef TIER0N_FAST_PROF
          uint64_t tt0 = ticks();
#endif
          if (p.near)
            near_t(s.t, pat.sx, pat.sy, p.x0f, p.la, p.slopef);  // differs: eight lanes where AVX2 is present
          else
            for (int k = 0; k < kSamples; ++k)
              s.t[k] = float(p.x0 + (double(pat.sy[k]) - double(p.la)) * p.slope) - pat.sx[k];
#ifdef TIER0N_FAST_PROF
          tl_prof[kPMaskT] += ticks() - tt0;
#endif
          uint64_t rm = range_mask(p.k0, p.k1);
          int ja = std::max(p.j0, xt), jb = std::min(p.j1, xt + 3);
          for (int j = ja; j <= jb; ++j) acc[p.r][j - xt].add(detail::lt_bits(s.t, float(j)) & rm, p.dir);
        }
        uint64_t cov[4][4];
        bool full = true, empty = true;
        for (int r = 0; r < 4; ++r)
          for (int jj = 0; jj < 4; ++jj) {
            cov[r][jj] = acc[r][jj].cover(rule);
            full &= cov[r][jj] == ~0ull;
            empty &= cov[r][jj] == 0;
          }
        if (full) {
          push_span(xt, xt + 4, kOpFill, 0);
          C.fill_px += 16;
        } else if (!empty) {
          uint32_t off = uint32_t(ro.data.size());
          size_t at = ro.data.size();
          ro.data.resize(at + 32);
          uint32_t* d = ro.data.data() + at;
          for (int jj = 0; jj < 4; ++jj)
            for (int r = 0; r < 4; ++r) {
              *d++ = uint32_t(cov[r][jj]);
              *d++ = uint32_t(cov[r][jj] >> 32);
            }
          push_span(xt, xt + 4, kOpMask, off);
          C.mask_px += 16;
          if (cfg.mode == Mode::Hybrid64 && s.counts[size_t(tile)] < 2) C.self_mask_px += 16;
        }
      } else {
        PROF(kPAlpha);
        float acc[4][4];
        Winding<P> acc4[4][4];
        for (int jj = 0; jj < 4; ++jj) {
          apply_deltas(xt + jj);
          for (int r = 0; r < 4; ++r) {
            acc[r][jj] = Wa[r];
            acc4[r][jj] = W4[r];
          }
        }
        for (size_t q = ti; q < te; ++q) {
          const Piece& p = s.pieces[size_t(s.pt[q].second)];
          float h = p.lb - p.la;
          int ja = std::max(p.j0, xt), jb = std::min(p.j1, xt + 3);
          float t4[4];
          bool has4 = p.k40 < p.k41;
          if (has4)
            for (int k = 0; k < 4; ++k)
              t4[k] = p.near ? (p.x0f + (pat4.sy[k] - p.la) * p.slopef) - pat4.sx[k]
                             : float(p.x0 + (double(pat4.sy[k]) - double(p.la)) * p.slope) - pat4.sx[k];
          uint64_t rm4 = range_mask(p.k40, p.k41);
          for (int j = ja; j <= jb; ++j) {
            acc[p.r][j - xt] += float(p.dir) * h * area_right(p.xa, p.xb, float(j));
            if (has4) {
              uint64_t m = 0;
              for (int k = 0; k < 4; ++k) m |= uint64_t(t4[k] < float(j)) << k;
              acc4[p.r][j - xt].add(m & rm4, p.dir);
            }
          }
        }
        uint32_t aw[4] = {0, 0, 0, 0}, bw[4] = {0, 0, 0, 0};
        bool full = true, empty = true;
        for (int jj = 0; jj < 4; ++jj)
          for (int r = 0; r < 4; ++r) {
            float a = acc[r][jj], c;
            if (rule) {
              a = std::fabs(a);
              a = a - 2.f * std::floor(a * 0.5f);
              c = a > 1.f ? 2.f - a : a;
            } else {
              c = std::min(1.f, std::fabs(a));
            }
            uint32_t q8 = uint32_t(std::lround(c * 255.f));
            uint64_t sorted = acc4[r][jj].cover(rule) & 15, bits = 0;
            for (int k = 0; k < 4; ++k) bits |= ((sorted >> k) & 1) << order4[k];
            aw[jj] |= q8 << (8 * r);
            bw[jj] |= uint32_t(bits) << (4 * r);
            full &= q8 == 255 && bits == 15;
            empty &= q8 == 0 && bits == 0;
          }
        if (full) {
          push_span(xt, xt + 4, kOpFill, 0);
          C.fill_px += 16;
        } else if (!empty) {
          uint32_t off = uint32_t(ro.data.size());
          for (int jj = 0; jj < 4; ++jj) {
            ro.data.push_back(aw[jj]);
            ro.data.push_back(bw[jj]);
          }
          push_span(xt, xt + 4, kOpAlpha, off);
          C.alpha_px += 16;
        }
      }
      cur = xt + 4;
      ti = te;
    }
    apply_deltas(cur);
    if (WA > cur && gap_filled()) {
      push_span(cur, WA, kOpFill, 0);
      C.fill_px += uint64_t(4 * (WA - cur));
    }
  }

  void emit_spans(Scratch& s, uint32_t paint) const {
    for (const Span& sp : s.spans) {
      int x = std::max(sp.x0, 0), xe = std::min(sp.x1, WA);
      while (x < xe) {
        int wt = x / ww, wx0 = wt * ww, x1 = std::min(xe, wx0 + ww);
        uint32_t off = sp.off;
        if (sp.op == kOpMask) off += uint32_t(x - sp.x0) * 8;
        if (sp.op == kOpAlpha) off += uint32_t(x - sp.x0) * 2;
        auto& v = s.wt_cmds[size_t(wt)];
        v.push_back(command_word(sp.op, uint32_t(x - wx0), uint32_t(x1 - 1 - wx0), paint));
        v.push_back(sp.op != kOpFill ? off : 0u);
        x = x1;
      }
    }
  }

  void process_row(int R, Scratch& s, RowOut& ro) const {
    ro.clear();
    const auto& list = row_items[size_t(R)];
    if (list.empty()) return;
    const int ntw = WA / ww, nt4 = WA / 4, thi = nt4 - 1;
    if (int(s.wt_cmds.size()) < ntw) s.wt_cmds.resize(size_t(ntw));
    for (int w = 0; w < ntw; ++w) s.wt_cmds[size_t(w)].clear();
    s.counts.assign(size_t(nt4), 0);
    if (s.stamp.size() < size_t(nt4)) s.stamp.assign(size_t(nt4), 0), s.gen = 0;
    s.pieces.clear();
    s.ranges.clear();
    for (int i : list) {
      int b = int(s.pieces.size());
      {
        PROF(kPPieces);
        make_pieces(items[size_t(i)], R, s);
      }
      s.ranges.push_back({b, int(s.pieces.size())});
      PROF(kPStamps);
      // differs: production collects the item's tiles, sorts and dedupes them; a stamp per tile counts
      // each tile once per item, the same counts
      if (++s.gen == 0) {
        std::fill(s.stamp.begin(), s.stamp.end(), 0u);
        s.gen = 1;
      }
      for (int k = b; k < int(s.pieces.size()); ++k) {
        const Piece& p = s.pieces[size_t(k)];
        int a = std::max(p.j0 >> 2, 0), e = std::min(p.j1 >> 2, thi);
        for (int t = a; t <= e; ++t)
          if (s.stamp[size_t(t)] != s.gen) {
            s.stamp[size_t(t)] = s.gen;
            if (s.counts[size_t(t)] < 255) ++s.counts[size_t(t)];
          }
      }
    }
    Counters C;
    for (size_t k = 0; k < list.size(); ++k) {
      const Item& it = items[size_t(list[k])];
      auto [pb, pe] = s.ranges[k];
      int edges[4] = {0, 0, 0, 0};
      for (int i = pb; i < pe; ++i) edges[s.pieces[size_t(i)].r] += s.pieces[size_t(i)].dir != 0;
      if (*std::max_element(edges, edges + 4) < 16) sweep<4>(it, pb, pe, 4 * R, s, ro, C);
      else sweep<32>(it, pb, pe, 4 * R, s, ro, C);
      PROF(kPEmit);
      emit_spans(s, it.paint);
    }
    PROF(kPEntries);
    const int t4_per_wt = ww / 4;
    uint64_t complex4 = 0;
    if (cfg.mode != Mode::Analytic)
      for (uint8_t c : s.counts) complex4 += c >= 2;
    for (int w = 0; w < ntw; ++w) {
      auto& v = s.wt_cmds[size_t(w)];
      if (v.empty()) continue;
      uint32_t cx = 0;
      if (cfg.mode != Mode::Analytic)
        for (int k = 0; k < t4_per_wt; ++k) cx |= uint32_t(s.counts[size_t(t4_per_wt * w + k)] >= 2) << k;
      ro.entries.push_back({w, uint32_t(ro.cmds.size() / 2), uint32_t(v.size() / 2), cx});
      ro.complex_wt += cx != 0;
      ro.cmds.insert(ro.cmds.end(), v.begin(), v.end());
    }
    ro.mask_px = C.mask_px;
    ro.alpha_px = C.alpha_px;
    ro.fill_px = C.fill_px;
    ro.gap_violations = C.gap_violations;
    ro.self_mask_px = C.self_mask_px;
    ro.complex4 = complex4;
  }

  // ------------------------------------------------ the frame
  // differs: production validates and compacts the draws in one serial loop, building a string per draw.
  // Here chunks of draws are validated in parallel (a string only for the draw that throws), each chunk
  // counting its visible draws; a prefix over the chunks gives every visible draw its paint index, which the
  // items phase uses. Items stay indexed by draw. (With invalid input, which draw's error is reported may
  // differ from production's first-in-order; valid input is unaffected.)
  static constexpr int kChunk = 64;
  std::vector<uint32_t> chunk_base;
  void prepare(const DisplayList& list, StripBuffer& o) {
    if (list.width <= 0 || list.height <= 0 || list.width > (1 << 16) || list.height > (1 << 16))
      throw std::invalid_argument("display list size out of range");
    const size_t nd = list.draws.size();
    if (items.size() < nd) items.resize(nd);
    n_items = nd;
    const int nchunks = int((nd + kChunk - 1) / kChunk);
    chunk_base.assign(size_t(nchunks) + 1, 0);
    pool.run(nchunks, [&](int ch, int) {
      const size_t b = size_t(ch) * kChunk, e = std::min(nd, b + kChunk);
      uint32_t visible = 0;
      for (size_t i = b; i < e; ++i) {
        const Draw& d = list.draws[i];
        const auto& c = d.color;
        auto at = [&] { return "draw " + std::to_string(i); };
        if (!d.path) throw std::invalid_argument(at() + " has no path");
        const curve::Affine& m = d.transform;
        if (!std::isfinite(m.a) || !std::isfinite(m.b) || !std::isfinite(m.c) || !std::isfinite(m.d) ||
            !std::isfinite(m.e) || !std::isfinite(m.f))
          throw std::invalid_argument(at() + " has a non-finite transform");
        if (!(c[3] >= 0 && c[3] <= 1) || !(c[0] >= 0 && c[0] <= c[3]) || !(c[1] >= 0 && c[1] <= c[3]) ||
            !(c[2] >= 0 && c[2] <= c[3]))
          throw std::invalid_argument(at() + " has a colour that is not premultiplied in [0, 1]");
        if (d.rule != FillRule::NonZero && d.rule != FillRule::EvenOdd) throw std::invalid_argument(at() + " has an unknown fill rule");
        Item& it = items[i];
        it.draw = &d;
        it.visible = !(c[3] == 0 || d.path->empty());
        it.row1 = -1;
        visible += it.visible;
      }
      chunk_base[size_t(ch) + 1] = visible;
    }, 4);
    for (int ch = 0; ch < nchunks; ++ch) chunk_base[size_t(ch) + 1] += chunk_base[size_t(ch)];
    const uint32_t total = chunk_base[size_t(nchunks)];
    if (total > kMaxPaints) throw std::length_error("more than 65536 visible draws in one frame (the strip format's paint index)");
    o.paints.resize(total);
  }

  // The paint of a visible draw (production's prepare, per draw).
  static void make_paint(const Draw& d, Paint& p) {
    const auto& c = d.color;
    p = Paint{};
    p.flags = c[3] == 1.f ? kPaintOpaque : 0;
    p.entity = d.entity;
    for (int k = 0; k < 4; ++k) p.color[k] = c[size_t(k)] == 0.f ? 0.f : c[size_t(k)];
    for (int k = 0; k < 4; ++k) p.fixed[k] = to_fixed(p.color[k]);
  }

  void build(const DisplayList& list, const Config& c, StripBuffer& o, UploadSink* sink, const Key128* draw_keys) {
    if (c.wide_w != 8 && c.wide_w != 16 && c.wide_w != 32 && c.wide_w != 64)
      throw std::invalid_argument("wide-tile width must be 8, 16, 32 or 64");
    if (c.mode != Mode::Hybrid64 && c.mode != Mode::Analytic && c.mode != Mode::Mask64)
      throw std::invalid_argument("unknown strip mode");
    if (!(c.tolerance > 0 && c.tolerance <= curve::kMaxDeviceTolerance))
      throw std::invalid_argument("flattening tolerance must be in (0, 0.1] px");
    const SamplePattern& sp = c.pattern ? *c.pattern : standard_pattern();
    set_pattern(sp);
    double t0 = now_ms();
    cfg = c;
    ww = c.wide_w;
    prepare(list, o);
    W = list.width;
    H = list.height;
    WA = (W + ww - 1) / ww * ww;
    HA = (H + kTileRows - 1) / kTileRows * kTileRows;
    o.width = W;
    o.height = H;
    o.wide_w = ww;
    o.tiles_x = WA / ww;
    o.tiles_y = HA / kTileRows;
    o.mode = c.mode;
    o.sample_bits = 0;
    for (int i = 0; i < 4; ++i) o.sample_bits |= uint32_t(sp.bits[size_t(i)]) << (8 * i);
    o.positions = sp.positions;
    double t1 = now_ms();

    // per-row reuse: the frame header, and what the last build left that this one may keep
    Key128 h_now;
    {
      std::vector<uint64_t> hw = {uint64_t(uint32_t(W)) | (uint64_t(uint32_t(H)) << 32),
                                  uint64_t(c.mode) | (uint64_t(uint32_t(ww)) << 8)};
      uint32_t tol;
      std::memcpy(&tol, &c.tolerance, 4);
      hw.push_back(tol);
      for (size_t k = 0; k < sp.x.size(); ++k) {
        uint32_t a, b;
        std::memcpy(&a, &sp.x[k], 4);
        std::memcpy(&b, &sp.y[k], 4);
        hw.push_back(uint64_t(a) | (uint64_t(b) << 32));
      }
      for (int b : sp.bits) hw.push_back(uint64_t(uint32_t(b)));
      h_now = hash_bytes(hw.data(), hw.size() * 8, 0x726f7773);
    }
    const bool same_hdr = draw_keys && hdr_ok && h_now == hdr;
    const bool reuse_rows = same_hdr && rows_ok;
    rows_ok = false;
    if (!same_hdr) item_ok.assign(item_ok.size(), 0);
    if (draw_keys && item_key.size() < n_items) {
      item_key.resize(n_items);
      item_ok.resize(n_items, 0);
    }
    hdr = h_now;
    hdr_ok = draw_keys != nullptr;
    std::atomic<size_t> flattened{0};

    // items: flatten + bucket, fused, dynamic over items
    const curve::Bounds view{-1.f, -1.f, float(WA + 1), float(HA + 1)};
    pool.run(int(chunk_base.size()) - 1, [&](int ch, int tid) {
      const size_t b = size_t(ch) * kChunk, e = std::min(n_items, b + kChunk);
      uint32_t paint = chunk_base[size_t(ch)];
      for (size_t i = b; i < e; ++i) {
        Item& it = items[i];
        if (!it.visible) continue;
        it.paint = paint++;
        it.rule = it.draw->rule == FillRule::EvenOdd ? 1 : 0;
        make_paint(*it.draw, o.paints[it.paint]);
        if (draw_keys) {
          if (item_ok[i] && item_key[i] == draw_keys[i]) {  // its segments are this geometry's
            it.row1 = it.span1;
            continue;
          }
          item_ok[i] = 0;
          item_work(it, scratch[size_t(tid)], view);
          it.span1 = it.row1;
          item_key[i] = draw_keys[i];
          item_ok[i] = 1;
          flattened.fetch_add(1, std::memory_order_relaxed);
        } else {
          item_work(it, scratch[size_t(tid)], view);
        }
      }
    });
    if (!draw_keys) item_ok.assign(item_ok.size(), 0);
    double t2 = now_ms();

    // per-row item lists in paint order, built in parallel by row ranges (each range scans the items'
    // row spans), with each row's estimated cost (its bucketed segments) for a heaviest-first order
    const int nrows = HA / kTileRows;
    row_items.resize(size_t(nrows));
    row_order.resize(size_t(nrows));
    const int nranges = std::min(nrows, pool.size() * 2);
    pool.run(nranges, [&](int g, int) {
      const int ra = int(int64_t(nrows) * g / nranges), rb = int(int64_t(nrows) * (g + 1) / nranges);
      for (int r = ra; r < rb; ++r) {
        row_items[size_t(r)].clear();
        row_order[size_t(r)] = {0, r};
      }
      for (size_t i = 0; i < n_items; ++i) {
        const Item& it = items[i];
        if (it.row1 < ra || it.row0 >= rb) continue;
        const int a = std::max(it.row0, ra), b = std::min(it.row1, rb - 1);
        for (int r = a; r <= b; ++r) {
          row_items[size_t(r)].push_back(int(i));
          row_order[size_t(r)].first +=
              8 + it.bucket_off[size_t(r - it.row0 + 1)] - it.bucket_off[size_t(r - it.row0)];
        }
      }
    });
    std::sort(row_order.begin(), row_order.end(), [](auto& a, auto& b) { return a.first > b.first; });
    double t3 = now_ms();

    // per-row keys: the header, then each listed item's geometry key and paint index, in list order
    rebuild.clear();
    if (draw_keys) {
      row_key_new.resize(size_t(nrows));
      pool.run(nrows, [&](int R, int) {
        // the row's output is a function of the header and, per listed item with segments bucketed in this row,
        // its geometry key and paint index (an item with none makes no pieces here: it adds nothing to the row)
        thread_local std::vector<uint64_t> w;
        w.clear();
        w.push_back(h_now.a);
        w.push_back(h_now.b);
        for (int i : row_items[size_t(R)]) {
          const Item& it = items[size_t(i)];
          if (it.bucket_off[size_t(R - it.row0 + 1)] == it.bucket_off[size_t(R - it.row0)]) continue;
          w.push_back(draw_keys[i].a);
          w.push_back(draw_keys[i].b);
          w.push_back(it.paint);
        }
        row_key_new[size_t(R)] = hash_bytes(w.data(), w.size() * 8, 0x726f77);
      }, 8);
      const bool can = reuse_rows && rows.size() == size_t(nrows) && row_key.size() == size_t(nrows);
      for (auto& [cost, R] : row_order)
        if (!can || !(row_key[size_t(R)] == row_key_new[size_t(R)])) rebuild.push_back(R);
    } else {
      for (auto& [cost, R] : row_order) rebuild.push_back(R);
    }
    rows.resize(size_t(nrows));
    pool.run(int(rebuild.size()), [&](int k, int tid) {
      const int R = rebuild[size_t(k)];
      process_row(R, scratch[size_t(tid)], rows[size_t(R)]);
    });
    double t4 = now_ms();

    // write: offsets per row (serial, nrows entries), then every row copies its words into place
    uint32_t cb = 0, db = 0, cw = 0;
    StripStats& st = o.stats;
    st = StripStats{};
    for (auto& r : rows) {
      r.cmd_base = cb;
      r.data_base = db;
      r.complex_wt_base = cw;
      cb += uint32_t(r.cmds.size());
      db += uint32_t(r.data.size());
      cw += r.complex_wt;
      st.mask_px += r.mask_px;
      st.alpha_px += r.alpha_px;
      st.fill_px += r.fill_px;
      st.gap_violations += r.gap_violations;
      st.self_mask_px += r.self_mask_px;
      st.complex_tiles4 += r.complex4;
    }
    const uint64_t ntiles = uint64_t(o.tiles_x) * uint64_t(o.tiles_y);
    lay.tile_base = 0;
    lay.cmd_base = lay.tile_base + ntiles * kTileWords;
    lay.data_base = lay.cmd_base + cb;
    lay.simple_base = lay.data_base + db;
    lay.simple_n = ntiles - cw;
    lay.complex_base = lay.simple_base + lay.simple_n;
    lay.complex_n = cw;
    lay.words = lay.complex_base + cw;
    lay.paints = o.paints.size();
    uint32_t *tiles, *cmds, *data, *simple, *cplx;
    Paint* paints = nullptr;
    if (sink) {
      uint32_t* w = nullptr;
      sink->reserve(lay, &w, &paints);
      tiles = w + lay.tile_base;
      cmds = w + lay.cmd_base;
      data = w + lay.data_base;
      simple = w + lay.simple_base;
      cplx = w + lay.complex_base;
    } else {
      o.tiles.resize(ntiles * kTileWords);
      o.commands.resize(cb);
      o.data.resize(db);
      o.simple.resize(size_t(lay.simple_n));
      o.complex.resize(cw);
      tiles = o.tiles.data();
      cmds = o.commands.data();
      data = o.data.data();
      simple = o.simple.data();
      cplx = o.complex.data();
    }
    const uint32_t tx = uint32_t(o.tiles_x);
    pool.run(nrows + 1, [&](int R, int) {
      if (R == nrows) {  // the paints
        if (paints && !o.paints.empty()) std::memcpy(paints, o.paints.data(), o.paints.size() * sizeof(Paint));
        return;
      }
      const RowOut& r = rows[size_t(R)];
      if (!r.cmds.empty()) std::memcpy(cmds + r.cmd_base, r.cmds.data(), r.cmds.size() * 4);
      if (!r.data.empty()) std::memcpy(data + r.data_base, r.data.data(), r.data.size() * 4);
      // differs: the tile row and the row's simple and complex lists are made in cached memory and copied out
      // whole, so a target in write-combined memory (mapped GPU memory) sees only sequential full-line writes
      thread_local std::vector<uint32_t> trow, sl, cl;
      trow.assign(size_t(tx) * kTileWords, 0);
      sl.clear();
      cl.clear();
      size_t e = 0;
      for (uint32_t w = 0; w < tx; ++w) {
        const uint32_t tile = uint32_t(R) * tx + w;
        uint32_t cx = 0;
        if (e < r.entries.size() && r.entries[e].wt == int(w)) {
          const auto& en = r.entries[e++];
          trow[kTileWords * w] = r.cmd_base / 2 + en.start;
          trow[kTileWords * w + 1] = en.count;
          trow[kTileWords * w + 2] = r.data_base;
          trow[kTileWords * w + 3] = en.complex;
          cx = en.complex;
        }
        if (cx) cl.push_back(tile);
        else sl.push_back(tile);
      }
      std::memcpy(tiles + uint64_t(R) * tx * kTileWords, trow.data(), trow.size() * 4);
      if (!cl.empty()) std::memcpy(cplx + r.complex_wt_base, cl.data(), cl.size() * 4);
      if (!sl.empty()) std::memcpy(simple + (uint64_t(R) * tx - r.complex_wt_base), sl.data(), sl.size() * 4);
    });
    if (sink) {
      o.tiles.clear();
      o.commands.clear();
      o.data.clear();
      o.simple.clear();
      o.complex.clear();
    }
    rstats = RowReuseStats{};
    rstats.rows = nrows;
    rstats.rows_rebuilt = int(rebuild.size());
    rstats.items = n_items;
    rstats.items_flattened = draw_keys ? flattened.load() : n_items;
    for (int R : rebuild)
      rstats.rebuilt_bytes += (rows[size_t(R)].cmds.size() + rows[size_t(R)].data.size()) * 4 + uint64_t(tx) * kTileWords * 4;
    rstats.rebuilt_bytes += o.paints.size() * sizeof(Paint);
    if (draw_keys) {
      row_key.swap(row_key_new);
      rows_ok = true;
    }
    st.commands = cb / 2;
    st.complex_tiles = cw;
    for (size_t i = 0; i < n_items; ++i)
      if (items[i].visible) st.segments += items[i].segs.size();
    double t5 = now_ms();
    st.flatten_ms = t2 - t0;
    st.rows_ms = t4 - t2;
    st.assemble_ms = t5 - t4;
    st.total_ms = t5 - t0;
    stage = {{"prepare", t1 - t0}, {"items", t2 - t1}, {"lists", t3 - t2}, {"rows", t4 - t3}, {"write", t5 - t4}};
#ifdef TIER0N_FAST_PROF
    // cycles summed over threads, in millions
    std::vector<uint64_t> sum(kPSlots, 0);
    std::mutex m;
    pool.run(pool.size(), [&](int, int) {
      std::lock_guard<std::mutex> l(m);
      for (int k = 0; k < kPSlots; ++k) {
        sum[size_t(k)] += tl_prof[k];
        tl_prof[k] = 0;
      }
    });
    for (int k = 0; k < kPSlots; ++k) stage[std::string("Mcyc_") + kProfNames[k]] = double(sum[size_t(k)]) * 1e-6;
#endif
  }
};

FastBuilder::FastBuilder(int threads) : impl_(new Impl(threads)) {}
FastBuilder::~FastBuilder() = default;
int FastBuilder::threads() const { return impl_->pool.size(); }
void FastBuilder::build(const DisplayList& list, const Config& config, StripBuffer& out, UploadSink* sink,
                        const Key128* draw_keys) {
  impl_->build(list, config, out, sink, draw_keys);
}
const std::map<std::string, double>& FastBuilder::stage_ms() const { return impl_->stage; }
const UploadLayout& FastBuilder::layout() const { return impl_->lay; }
const RowReuseStats& FastBuilder::row_stats() const { return impl_->rstats; }
void FastBuilder::parallel(int n, const std::function<void(int, int)>& f) { impl_->pool.run(n, f); }

}  // namespace tier0n::cpu
