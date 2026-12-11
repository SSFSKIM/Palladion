// The strip builder (strips.h), ported from S1's prototype (spike/s1 at 5197ba0,
// spikes/s1/proto/src/strips.cpp) to Tier 0's C1 scope: one isolation group, solid paints,
// 64-sample masks. Per frame:
//  A. (parallel over draws) flatten each path to device-pixel segments; bucket them by strip row.
//  B. (parallel over strip rows) for every draw crossing the row, in paint order: cut segments
//     into per-pixel-row pieces, sweep the row's 4 x 4 tiles left to right computing coverage
//     (sample masks through bit-sliced winding counters, or analytic area), and append commands
//     to the row's wide tiles.
//  C. concatenate the rows.
// Rows and draws write disjoint outputs and are assembled in index order, so the buffer does not
// depend on the thread count. All arithmetic is IEEE float32 without contraction (root I3), and
// the SIMD paths compute the same comparisons as the scalar one, so AVX2, NEON and scalar builds
// write identical buffers.
#include "tier0n/cpu/builders.h"
#include "tier0n/cpu/fast.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "coverage.h"
#include "palladion/curve/flatten.h"

namespace tier0n::cpu {
using namespace palladion::render::tier0;
namespace curve = palladion::curve;


namespace {

using detail::area_right;
using detail::range_mask;
using detail::Samples;
using detail::Winding;

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// floor(v) clamped to [lo, hi], defined for any float (huge, infinite or NaN).
int floor_clamped(float v, int lo, int hi) {
  if (!(v >= float(lo))) return lo;
  if (!(v <= float(hi))) return hi;
  return int(std::floor(v));
}

// ---------------------------------------------------------------- frame model
struct Item {
  const Draw* draw = nullptr;
  uint32_t paint = 0;
  int rule = 0;
  curve::Bounds bb;
  int row0 = 0, row1 = -1;
  std::vector<curve::Segment> segs;
  std::vector<uint32_t> contours;  // index in segs of each contour's first segment
  std::vector<uint32_t> bucket_off, bucket;  // per row row0..row1: segment indices
};

struct Piece {  // one segment inside one pixel row
  int r, dir;   // dir 0: horizontal, sweeps its tiles but adds no winding
  uint32_t seg;  // its segment in the item
  int j0, j1;   // pixel columns it touches
  int k0, k1, k40, k41;  // samples (64-pattern, 3D positions) in its half-open row span [la, lb)
  float la, lb, xa, xb;
  // The canonical edge in double: its x at the piece's top (y = row top + la) and dx/dy. A
  // sample's x is x0 + (sy - la) * slope, evaluated in double and narrowed only then, unless the
  // edge is `near` (x0 and slope small enough that float loses under 1e-3 px: the same values for
  // every draw sharing the edge, since the test reads only the edge and the row).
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

struct RowOut {
  struct Entry {
    int wt;
    uint32_t start, count;  // in commands, within this row
    uint32_t complex;       // bit k: its k-th 4 x 4 tile holds edges of two or more draws
  };
  std::vector<uint32_t> cmds, data;
  std::vector<Entry> entries;
  uint64_t mask_px = 0, alpha_px = 0, fill_px = 0, gap_violations = 0, self_mask_px = 0, complex4 = 0;
  uint32_t cmd_base = 0, data_base = 0;
  void clear() {
    cmds.clear();
    data.clear();
    entries.clear();
    mask_px = alpha_px = fill_px = gap_violations = self_mask_px = complex4 = 0;
  }
};

struct Scratch {
  std::vector<Piece> pieces;
  std::vector<std::pair<int, int>> ranges;  // per item of the row: its pieces
  std::vector<Delta> deltas;
  std::vector<std::pair<int, int>> pt;  // (tile, piece)
  std::vector<int> tiles;
  std::vector<Span> spans;
  std::vector<uint8_t> counts;  // per 4 x 4 tile: draws with edges in it (saturating)
  std::vector<std::vector<uint32_t>> wt_cmds;
  alignas(32) float t[kSamples];
  double pieces_ms = 0, sort_ms = 0, tiles_ms = 0, emit_ms = 0, row_ms = 0, row_max = 0;
};

}  // namespace

struct FastBuilder::Impl {
  StageTimes* T = nullptr;
  StageTimes times_;
  std::map<std::string, double> stage;
  ThreadPool& pool;
  Config cfg;
  Samples pat, pat4;
  int order4[4] = {0, 1, 2, 3};  // pat4 is sorted by y: slot j holds 3D position order4[j]
  int ww = 64, W = 0, H = 0, WA = 0, HA = 0;
  std::vector<Item> items;
  size_t n_items = 0;
  std::vector<std::vector<int>> row_items;
  std::vector<RowOut> rows;
  std::vector<Scratch> scratch;

  explicit Impl(ThreadPool& p) : pool(p) {}

  void set_pattern(const SamplePattern& sp) {
    if (sp.bits.size() != 4) throw std::invalid_argument("tier 0 takes 4 3D sample positions");
    pat.n = kSamples;
    for (int k = 0; k < kSamples; ++k) {
      pat.sx[k] = sp.x[size_t(k)];
      pat.sy[k] = sp.y[size_t(k)];
    }
    // The positions' own coordinates, taken from the pattern, so a point test in an ALPHA tile
    // equals the mask bit a MASK tile would hold at the same position.
    int idx[4] = {0, 1, 2, 3};
    std::sort(idx, idx + 4, [&](int a, int b) { return sp.bits[size_t(a)] < sp.bits[size_t(b)]; });
    pat4.n = 4;
    for (int j = 0; j < 4; ++j) {
      order4[j] = idx[j];
      pat4.sx[j] = pat.sx[sp.bits[size_t(idx[j])]];
      pat4.sy[j] = pat.sy[sp.bits[size_t(idx[j])]];
    }
  }

  // ------------------------------------------------ phase A
  void flatten_all() {
    const curve::Bounds view{-1.f, -1.f, float(WA + 1), float(HA + 1)};
    pool.parallel_for(int(n_items), [&](int i, int) {
      Item& it = items[size_t(i)];
      it.segs.clear();
      it.bb = curve::Bounds{};
      it.contours.clear();
      curve::flatten(*it.draw->path, it.draw->transform, cfg.tolerance, it.segs, {&it.bb, &view, &it.contours});
    });
  }

  void bucket_all() {
    const int nrows = HA / kTileRows;
    pool.parallel_for(int(n_items), [&](int i, int) {
      Item& it = items[size_t(i)];
      it.bucket_off.clear();
      it.bucket.clear();
      it.row1 = -1;
      if (it.segs.empty()) return;
      int r0 = floor_clamped(it.bb.y0, -1, HA) >> 2, r1 = floor_clamped(it.bb.y1, -1, HA) >> 2;
      r0 = std::max(r0, 0);
      r1 = std::min(r1, nrows - 1);
      if (r1 < r0) return;
      it.row0 = r0;
      it.row1 = r1;
      int nr = r1 - r0 + 1;
      it.bucket_off.assign(size_t(nr) + 1, 0);
      auto span = [&](const curve::Segment& s, int& a, int& b) {
        a = std::max(floor_clamped(std::min(s.y0, s.y1), -1, HA) >> 2, r0);
        b = std::min(floor_clamped(std::max(s.y0, s.y1), -1, HA) >> 2, r1);
      };
      for (const auto& s : it.segs) {
        int a, b;
        span(s, a, b);
        for (int r = a; r <= b; ++r) ++it.bucket_off[size_t(r - r0 + 1)];
      }
      for (int r = 0; r < nr; ++r) it.bucket_off[size_t(r + 1)] += it.bucket_off[size_t(r)];
      it.bucket.resize(it.bucket_off[size_t(nr)]);
      std::vector<uint32_t> fill(it.bucket_off.begin(), it.bucket_off.end() - 1);
      for (uint32_t si = 0; si < it.segs.size(); ++si) {
        int a, b;
        span(it.segs[si], a, b);
        for (int r = a; r <= b; ++r) it.bucket[fill[size_t(r - r0)]++] = si;
      }
    });
    double tb = now_ms();
    row_items.resize(size_t(nrows));
    for (auto& v : row_items) v.clear();
    for (size_t i = 0; i < n_items; ++i)
      for (int r = items[i].row0; r <= items[i].row1; ++r) row_items[size_t(r)].push_back(int(i));
    T->bucket_serial = now_ms() - tb;
  }

  // ------------------------------------------------ phase B
  void make_pieces(const Item& it, int R, Scratch& s) const {
    const uint32_t* b = it.bucket.data() + it.bucket_off[size_t(R - it.row0)];
    const uint32_t* e = it.bucket.data() + it.bucket_off[size_t(R - it.row0 + 1)];
    const int y0 = 4 * R;
    for (; b < e; ++b) {
      const curve::Segment& g = it.segs[*b];
      if (g.y0 == g.y1) {
        // No winding, but the tiles it crosses must still be swept: the rows above and below it
        // differ, so the uniform-gap test would be wrong there.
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
      // The edge is evaluated in double, from its endpoint nearer the row, at points on the
      // segment itself (the piece's top and bottom, and each sample's y), and narrowed to float
      // only after: an edge whose endpoints lie far outside the frame (a plot next to a pole, 1e9
      // px out), or a nearly horizontal one, keeps its in-frame position, which float differences
      // against far points would cancel away. Exact for an edge with an endpoint in the frame at
      // any distance, and within 1e-3 px for one with both endpoints up to 1e13 px out.
      // Everything is computed from the canonical (top, bottom) order, the row and the sample,
      // never the direction, so an edge two draws share gives both the same values and still
      // partitions the samples.
      const double dslope = (double(xb) - double(xt)) / (double(yb) - double(yt));
      const double ymid = 0.5 * (double(yt) + double(yb));
      int rb = std::max(0, floor_clamped(yt, y0 - 1, y0 + 4) - y0);
      int re = std::min(3, -floor_clamped(-yb, -(y0 + 5), -(y0 - 1)) - 1 - y0);  // ceil(yb) - 1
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

  void touched_tiles(int pb, int pe, Scratch& s) const {
    s.tiles.clear();
    int thi = WA / 4 - 1;
    for (int i = pb; i < pe; ++i) {
      const Piece& p = s.pieces[size_t(i)];
      int a = std::max(p.j0 >> 2, 0), b = std::min(p.j1 >> 2, thi);
      for (int t = a; t <= b; ++t) s.tiles.push_back(t);
    }
    std::sort(s.tiles.begin(), s.tiles.end());
    s.tiles.erase(std::unique(s.tiles.begin(), s.tiles.end()), s.tiles.end());
  }

  // Whether analytic area is exact for the item in the 4 x 4 tile at column xt of the strip row
  // at y0: no pixel there is reached by more than one of its segments, unless by one simple arc
  // (detail::single_arc). The tile's pieces are s.pt[ti, te).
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

  // P: the winding counters' planes (detail::Winding).
  template <int P>
  void sweep(const Item& it, int pb, int pe, int y0, Scratch& s, RowOut& ro) const {
    const int rule = it.rule;
    const bool any_mask = cfg.mode != Mode::Analytic, any_alpha = cfg.mode != Mode::Mask64;
    s.deltas.clear();
    s.pt.clear();
    s.spans.clear();
    const int thi = WA / 4 - 1;
    for (int i = pb; i < pe; ++i) {
      const Piece& p = s.pieces[size_t(i)];
      if (p.j0 >= WA) continue;  // right of the frame: no effect inside it
      if (p.dir) s.deltas.push_back({p.j1 + 1, p.r, p.dir, p.k0, p.k1, p.k40, p.k41, p.lb - p.la});
      int a = std::max(p.j0 >> 2, 0), b = std::min(p.j1 >> 2, thi);
      for (int t = a; t <= b; ++t) s.pt.push_back({t, i});
    }
    double ts0 = now_ms();
    std::stable_sort(s.deltas.begin(), s.deltas.end(), [](const Delta& a, const Delta& b) { return a.col < b.col; });
    std::sort(s.pt.begin(), s.pt.end());
    double ts1 = now_ms();
    s.sort_ms += ts1 - ts0;
    struct TileTimer { Scratch& s; double t; ~TileTimer() { s.tiles_ms += now_ms() - t; } } tile_timer{s, ts1};
    Winding<P> Wm[4], W4[4];
    float Wa[4] = {0, 0, 0, 0};
    size_t di = 0;
    auto apply_deltas = [&](int upto) {  // every delta with col <= upto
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
            ++ro.gap_violations;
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
      apply_deltas(cur);
      if (xt > cur && gap_filled()) {
        push_span(cur, xt, kOpFill, 0);
        ro.fill_px += uint64_t(4 * (xt - cur));
      }
      // Masks where edges of two draws meet, and where one draw's own edges could make its
      // analytic area wrong; analytic area elsewhere (everywhere in the conflating preview).
      bool tmask = cfg.mode == Mode::Mask64 ||
                   (cfg.mode == Mode::Hybrid64 && (s.counts[size_t(tile)] >= 2 || !analytic_exact(it, ti, te, xt, y0, s)));
      if (tmask) {
        Winding<P> acc[4][4];
        for (int jj = 0; jj < 4; ++jj) {
          apply_deltas(xt + jj);
          for (int r = 0; r < 4; ++r) acc[r][jj] = Wm[r];
        }
        for (size_t q = ti; q < te; ++q) {
          const Piece& p = s.pieces[size_t(s.pt[q].second)];
          if (p.k0 >= p.k1) continue;
          if (p.near)
            for (int k = 0; k < kSamples; ++k) s.t[k] = (p.x0f + (pat.sy[k] - p.la) * p.slopef) - pat.sx[k];
          else
            for (int k = 0; k < kSamples; ++k)
              s.t[k] = float(p.x0 + (double(pat.sy[k]) - double(p.la)) * p.slope) - pat.sx[k];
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
          ro.fill_px += 16;
        } else if (!empty) {
          uint32_t off = uint32_t(ro.data.size());
          for (int jj = 0; jj < 4; ++jj)
            for (int r = 0; r < 4; ++r) {
              ro.data.push_back(uint32_t(cov[r][jj]));
              ro.data.push_back(uint32_t(cov[r][jj] >> 32));
            }
          push_span(xt, xt + 4, kOpMask, off);
          ro.mask_px += 16;
          if (cfg.mode == Mode::Hybrid64 && s.counts[size_t(tile)] < 2) ro.self_mask_px += 16;
        }
      } else {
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
          ro.fill_px += 16;
        } else if (!empty) {
          uint32_t off = uint32_t(ro.data.size());
          for (int jj = 0; jj < 4; ++jj) {
            ro.data.push_back(aw[jj]);
            ro.data.push_back(bw[jj]);
          }
          push_span(xt, xt + 4, kOpAlpha, off);
          ro.alpha_px += 16;
        }
      }
      cur = xt + 4;
      ti = te;
    }
    apply_deltas(cur);
    if (WA > cur && gap_filled()) {
      push_span(cur, WA, kOpFill, 0);
      ro.fill_px += uint64_t(4 * (WA - cur));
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
    double tr0 = now_ms();
    struct RowTimer { Scratch& s; double t; ~RowTimer() { double d = now_ms() - t; s.row_ms += d; s.row_max = std::max(s.row_max, d); } } row_timer{s, tr0};
    ro.clear();
    const auto& list = row_items[size_t(R)];
    if (list.empty()) return;
    const int ntw = WA / ww, nt4 = WA / 4;
    if (int(s.wt_cmds.size()) < ntw) s.wt_cmds.resize(size_t(ntw));
    for (int w = 0; w < ntw; ++w) s.wt_cmds[size_t(w)].clear();
    s.counts.assign(size_t(nt4), 0);
    // pass 1: pieces and, per 4 x 4 tile, how many draws have edges in it
    s.pieces.clear();
    s.ranges.clear();
    for (int i : list) {
      int b = int(s.pieces.size());
      make_pieces(items[size_t(i)], R, s);
      s.ranges.push_back({b, int(s.pieces.size())});
      touched_tiles(b, int(s.pieces.size()), s);
      for (int x : s.tiles)
        if (s.counts[size_t(x)] < 255) ++s.counts[size_t(x)];
    }
    s.pieces_ms += now_ms() - tr0;
    // pass 2: sweep and emit, in paint order
    for (size_t k = 0; k < list.size(); ++k) {
      const Item& it = items[size_t(list[k])];
      auto [pb, pe] = s.ranges[k];
      // The winding in a pixel row is bounded by the item's edges crossing it: 4-plane counters
      // hold it exactly below 16 edges, 32-plane ones beyond.
      int edges[4] = {0, 0, 0, 0};
      for (int i = pb; i < pe; ++i) edges[s.pieces[size_t(i)].r] += s.pieces[size_t(i)].dir != 0;
      if (*std::max_element(edges, edges + 4) < 16) sweep<4>(it, pb, pe, 4 * R, s, ro);
      else sweep<32>(it, pb, pe, 4 * R, s, ro);
      double te0 = now_ms();
      emit_spans(s, it.paint);
      s.emit_ms += now_ms() - te0;
    }
    const int t4_per_wt = ww / 4;
    if (cfg.mode != Mode::Analytic)
      for (uint8_t c : s.counts) ro.complex4 += c >= 2;
    for (int w = 0; w < ntw; ++w) {
      auto& v = s.wt_cmds[size_t(w)];
      if (v.empty()) continue;
      uint32_t cx = 0;
      if (cfg.mode != Mode::Analytic)
        for (int k = 0; k < t4_per_wt; ++k) cx |= uint32_t(s.counts[size_t(t4_per_wt * w + k)] >= 2) << k;
      ro.entries.push_back({w, uint32_t(ro.cmds.size() / 2), uint32_t(v.size() / 2), cx});
      ro.cmds.insert(ro.cmds.end(), v.begin(), v.end());
    }
  }

  // ------------------------------------------------ the frame
  void prepare(const DisplayList& list, StripBuffer& o) {
    if (list.width <= 0 || list.height <= 0 || list.width > (1 << 16) || list.height > (1 << 16))
      throw std::invalid_argument("display list size out of range");
    n_items = 0;
    o.paints.clear();
    for (size_t i = 0; i < list.draws.size(); ++i) {
      const Draw& d = list.draws[i];
      const auto& c = d.color;
      std::string at = "draw " + std::to_string(i);
      if (!d.path) throw std::invalid_argument(at + " has no path");
      const curve::Affine& m = d.transform;
      for (float v : {m.a, m.b, m.c, m.d, m.e, m.f})
        if (!std::isfinite(v)) throw std::invalid_argument(at + " has a non-finite transform");
      if (!(c[3] >= 0 && c[3] <= 1) || !(c[0] >= 0 && c[0] <= c[3]) || !(c[1] >= 0 && c[1] <= c[3]) ||
          !(c[2] >= 0 && c[2] <= c[3]))
        throw std::invalid_argument(at + " has a colour that is not premultiplied in [0, 1]");
      if (d.rule != FillRule::NonZero && d.rule != FillRule::EvenOdd) throw std::invalid_argument(at + " has an unknown fill rule");
      if (c[3] == 0 || d.path->empty()) continue;
      if (o.paints.size() >= kMaxPaints)
        throw std::length_error("more than 65536 visible draws in one frame (the strip format's paint index)");
      Paint p;
      p.flags = c[3] == 1.f ? kPaintOpaque : 0;
      p.entity = d.entity;
      // One zero (-0 becomes +0), so colour equality is one rule wherever a paint is compared.
      for (int k = 0; k < 4; ++k) p.color[k] = c[size_t(k)] == 0.f ? 0.f : c[size_t(k)];
      // Computed here once, so the GPU and the mirror read the same integers.
      for (int k = 0; k < 4; ++k) p.fixed[k] = to_fixed(p.color[k]);
      if (n_items >= items.size()) items.emplace_back();
      Item& it = items[n_items++];
      it.draw = &d;
      it.paint = uint32_t(o.paints.size());
      it.rule = d.rule == FillRule::EvenOdd ? 1 : 0;
      o.paints.push_back(p);
    }
  }

  void build(const DisplayList& list, const Config& c, StripBuffer& o) {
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
    T->prepare = now_ms() - t0;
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
    flatten_all();
    double t1 = now_ms();
    T->flatten = t1 - t0 - T->prepare;
    bucket_all();
    T->bucket = now_ms() - t1;
    const int nrows = HA / kTileRows;
    rows.resize(size_t(nrows));
    if (scratch.size() < size_t(pool.size())) scratch.resize(size_t(pool.size()));
    double tr = now_ms();
    pool.parallel_for(nrows, [&](int R, int tid) { process_row(R, scratch[size_t(tid)], rows[size_t(R)]); });
    T->rows = now_ms() - tr;
    double t2 = now_ms();
    for (Scratch& sc : scratch) {
      T->pieces_thread_ms += sc.pieces_ms; T->sort_thread_ms += sc.sort_ms; T->tiles_thread_ms += sc.tiles_ms;
      T->emit_thread_ms += sc.emit_ms; T->row_thread_ms += sc.row_ms; T->row_max_ms = std::max(T->row_max_ms, sc.row_max);
      sc.pieces_ms = sc.sort_ms = sc.tiles_ms = sc.emit_ms = sc.row_ms = sc.row_max = 0;
    }
    // assemble
    uint32_t cb = 0, db = 0;
    StripStats& st = o.stats;
    st = StripStats{};
    for (auto& r : rows) {
      r.cmd_base = cb;
      r.data_base = db;
      cb += uint32_t(r.cmds.size());
      db += uint32_t(r.data.size());
      st.mask_px += r.mask_px;
      st.alpha_px += r.alpha_px;
      st.fill_px += r.fill_px;
      st.gap_violations += r.gap_violations;
      st.self_mask_px += r.self_mask_px;
      st.complex_tiles4 += r.complex4;
    }
    o.commands.resize(cb);
    o.data.resize(db);
    o.tiles.assign(size_t(o.tiles_x) * size_t(o.tiles_y) * kTileWords, 0);
    std::vector<uint8_t> complex(size_t(o.tiles_x) * size_t(o.tiles_y), 0);
    pool.parallel_for(nrows, [&](int R, int) {
      const RowOut& r = rows[size_t(R)];
      std::copy(r.cmds.begin(), r.cmds.end(), o.commands.begin() + r.cmd_base);
      std::copy(r.data.begin(), r.data.end(), o.data.begin() + r.data_base);
      for (const auto& e : r.entries) {
        size_t tile = size_t(R) * size_t(o.tiles_x) + size_t(e.wt);
        o.tiles[kTileWords * tile] = r.cmd_base / 2 + e.start;
        o.tiles[kTileWords * tile + 1] = e.count;
        o.tiles[kTileWords * tile + 2] = r.data_base;
        o.tiles[kTileWords * tile + 3] = e.complex;
        complex[tile] = e.complex != 0;
      }
    });
    o.simple.clear();
    o.complex.clear();
    for (size_t i = 0; i < complex.size(); ++i) (complex[i] ? o.complex : o.simple).push_back(uint32_t(i));
    st.commands = cb / 2;
    st.complex_tiles = o.complex.size();
    for (size_t i = 0; i < n_items; ++i) st.segments += items[i].segs.size();
    double t3 = now_ms();
    st.flatten_ms = t1 - t0;
    st.rows_ms = t2 - t1;
    st.assemble_ms = t3 - t2;
    st.total_ms = t3 - t0;
    T->assemble = t3 - t2;
    T->total = t3 - t0;
  }
};

FastBuilder::FastBuilder(ThreadPool& pool) : impl_(new Impl(pool)) {}
FastBuilder::~FastBuilder() = default;
void FastBuilder::build(const DisplayList& list, const Config& config, StripBuffer& out, UploadSink*) {
  impl_->times_ = StageTimes{};
  impl_->T = &impl_->times_;
  impl_->build(list, config, out);
  const StageTimes& t = impl_->times_;
  impl_->stage = {{"prepare", t.prepare}, {"flatten", t.flatten}, {"bucket", t.bucket}, {"rows", t.rows},
                  {"assemble", t.assemble}};
}
const std::map<std::string, double>& FastBuilder::stage_ms() const { return impl_->stage; }

}  // namespace tier0n::cpu
