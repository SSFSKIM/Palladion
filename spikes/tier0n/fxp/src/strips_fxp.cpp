// The fixed-point canonical-edge rule (spike/tier0-native, workstream FXP): production's strip builder
// (cpp/render/tier0/src/strips.cpp at the spike's base, copied, its structure unchanged) with one decision
// re-derived. Production decides a sample's side of an edge from the canonical edge's crossing and slope in
// binary64; here every segment is snapped after flattening to a grid of 2^-F px (F = 8 by default, so every
// snapped coordinate below 65536 px is an exact float and production's float code reads it unchanged),
// the 64-sample pattern is snapped to the same grid (floor: rows, columns and 8 x 8 cells keep their samples;
// the 3D positions are multiples of 1/8 and do not move), and a sample (X, Y) is counted for the canonical
// edge (top T, bottom B) exactly when T.y <= Y < B.y and (X - T.x) (B.y - T.y) - (Y - T.y) (B.x - T.x) > 0,
// in int64 on the snapped integers. The decision reads only the canonical edge and the sample, uses no
// floating point, and is the same on every host and backend; two draws sharing an edge therefore partition
// its samples. Segments reaching beyond a guard band around the frame are first cut at float midpoints
// (exact halvings, one rounding each: the same on every IEEE device, no division, no binary64): pieces left
// of the frame become a vertical line at x = -2 over their rows, pieces right of, above or below it are
// dropped, so a path reaching 1e30 px draws as if clipped. Analytic area, spans, masks' layout and the strip
// format are production's.
#include "palladion/render/tier0/strips.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "coverage_fxp.h"
#include "tier0n/fxp.h"
#include "palladion/curve/flatten.h"

namespace tier0n::fxp {

using namespace palladion::render::tier0;

// Samples of MASK tiles that lie exactly on a snapped edge (the tie rule decides them: not counted), and all
// samples tested there; for the findings' explanation of where FXP and production differ. Not part of the output.
std::atomic<uint64_t> g_ties{0}, g_tested{0}, g_pieces{0};
std::atomic<bool> g_diag{false};  // counting costs time: off unless a tool asks
namespace curve = palladion::curve;

#if 0
const char* mode_name(Mode m) {
  switch (m) {
    case Mode::Hybrid64: return "hybrid64";
    case Mode::Analytic: return "analytic";
    case Mode::Mask64: return "mask64";
  }
  return "?";
}

bool StripBuffer::same_content(const StripBuffer& o) const {
  return width == o.width && height == o.height && wide_w == o.wide_w && tiles_x == o.tiles_x &&
         tiles_y == o.tiles_y && mode == o.mode && sample_bits == o.sample_bits && positions == o.positions && tiles == o.tiles &&
         commands == o.commands && data == o.data && paints == o.paints && simple == o.simple && complex == o.complex;
}
#endif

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
  int64_t Xt, Yt, DX, DY;  // the canonical edge on the grid (top, bottom - top), for the exact side test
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
  alignas(32) int64_t a[kSamples];
};

}  // namespace

struct FxpBuilder::Impl {
  ThreadPool& pool;
  int F = 8;                // grid: 2^-F px
  int64_t S = 256;          // 2^F
  bool float_setup = false; // no binary64 anywhere (the piece's columns and area in float32)
  int64_t sxq[kSamples], syq[kSamples], sxq4[4], syq4[4];  // the snapped pattern on the grid
  int32_t sxq32[kSamples], syq32[kSamples];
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
    for (int k = 0; k < kSamples; ++k) {  // floor to the grid: a sample stays in its row, column and cell
      sxq[k] = int64_t(std::floor(double(sp.x[size_t(k)]) * double(S)));
      syq[k] = int64_t(std::floor(double(sp.y[size_t(k)]) * double(S)));
      sxq32[k] = int32_t(sxq[k]);
      syq32[k] = int32_t(syq[k]);
      pat.sx[k] = float(double(sxq[k]) / double(S));
      pat.sy[k] = float(double(syq[k]) / double(S));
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
      sxq4[j] = sxq[sp.bits[size_t(idx[j])]];
      syq4[j] = syq[sp.bits[size_t(idx[j])]];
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

  // ------------------------------------------------ the grid (FXP)
  // Every segment snapped to 2^-F px after flattening; segments reaching beyond the band O cut at float
  // midpoints first (see the file comment). Contours and bounds are recomputed on the snapped segments.
  curve::Bounds band_o, band_i;
  void push_snapped(float x0, float y0, float x1, float y1, std::vector<curve::Segment>& out) const {
    const double s = double(S);
    const double X0 = std::nearbyint(double(x0) * s), Y0 = std::nearbyint(double(y0) * s);
    const double X1 = std::nearbyint(double(x1) * s), Y1 = std::nearbyint(double(y1) * s);
    if (X0 == X1 && Y0 == Y1) return;  // zero length on the grid
    out.push_back({float(X0 / s), float(Y0 / s), float(X1 / s), float(Y1 / s)});  // exact: |x| 2^F < 2^24
  }
  void clip(float x0, float y0, float x1, float y1, int depth, std::vector<curve::Segment>& out) const {
    const curve::Bounds& o = band_o;
    const curve::Bounds& v = band_i;
    auto in_o = [&](float x, float y) { return x >= o.x0 && x <= o.x1 && y >= o.y0 && y <= o.y1; };
    if (in_o(x0, y0) && in_o(x1, y1)) return push_snapped(x0, y0, x1, y1, out);
    const float ymn = std::min(y0, y1), ymx = std::max(y0, y1), xmn = std::min(x0, x1), xmx = std::max(x0, x1);
    if (!(ymx >= v.y0) || !(ymn <= v.y1)) return;  // above or below every row of the frame
    if (!(xmn <= v.x1)) return;                      // right of every sample: crosses no leftward ray
    if (!(xmx >= v.x0)) {                            // left of every sample: a vertical line over its rows
      auto cl = [&](float y) { return std::min(std::max(y, o.y0), o.y1); };
      return push_snapped(-2.f, cl(y0), -2.f, cl(y1), out);
    }
    if (depth >= 400) return;  // only non-finite input gets here
    const float mx = 0.5f * x0 + 0.5f * x1, my = 0.5f * y0 + 0.5f * y1;
    clip(x0, y0, mx, my, depth + 1, out);
    clip(mx, my, x1, y1, depth + 1, out);
  }
  void snap_all() {
    pool.parallel_for(int(n_items), [&](int i, int) {
      Item& it = items[size_t(i)];
      std::vector<curve::Segment> out;
      std::vector<uint32_t> starts;
      out.reserve(it.segs.size());
      size_t ci = 0;
      bool pending = false;
      for (size_t si = 0; si < it.segs.size(); ++si) {
        if (ci < it.contours.size() && it.contours[ci] == si) {
          pending = true;
          ++ci;
        }
        const size_t before = out.size();
        const curve::Segment& g = it.segs[si];
        clip(g.x0, g.y0, g.x1, g.y1, 0, out);
        if (pending && out.size() > before) {
          starts.push_back(uint32_t(before));
          pending = false;
        }
      }
      it.segs.swap(out);
      it.contours.swap(starts);
      it.bb = curve::Bounds{};
      for (const auto& g : it.segs) {
        it.bb.add(g.x0, g.y0);
        it.bb.add(g.x1, g.y1);
      }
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
    row_items.resize(size_t(nrows));
    for (auto& v : row_items) v.clear();
    for (size_t i = 0; i < n_items; ++i)
      for (int r = items[i].row0; r <= items[i].row1; ++r) row_items[size_t(r)].push_back(int(i));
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
      const int64_t Xt = int64_t(std::llrint(double(xt) * double(S))), Yt = int64_t(std::llrint(double(yt) * double(S)));
      const int64_t DX = int64_t(std::llrint(double(xb) * double(S))) - Xt, DY = int64_t(std::llrint(double(yb) * double(S))) - Yt;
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
        p.Xt = Xt;
        p.Yt = Yt;
        p.DX = DX;
        p.DY = DY;
        p.xa = float(p.x0);
        p.xb = float(x_at(yb2));
        float pad = 1e-2f;
        if (float_setup) {
          // FXP without binary64 (the form a GPU runs): the crossings that place the piece's columns and feed
          // its analytic area in float32 from the canonical endpoint nearer the row. The side test above does
          // not read them; the pad covers their error (a few ulp of |x| + |dx|), so the columns outside
          // [j0, j1] are exactly those the side test would decide uniformly.
          const float dxf = xb - xt, sl = dxf / (yb - yt);
          const bool top = py <= 0.5f * yt + 0.5f * yb;
          const float axf = top ? xt : xb, ayf = top ? yt : yb;
          p.xa = axf + (ya - ayf) * sl;
          p.xb = axf + (yb2 - ayf) * sl;
          pad = 1e-2f + (std::fabs(xt) + std::fabs(dxf)) * 0x1p-20f;
        }
        float mn = std::min(p.xa, p.xb), mx = std::max(p.xa, p.xb);
        p.j0 = floor_clamped(mn - pad, -1, WA + 1);
        p.j1 = floor_clamped(mx + pad, -1, WA + 1);
        p.k0 = pat.first_at_or_above(p.la);
        p.k1 = pat.first_at_or_above(p.lb);
        p.k40 = pat4.first_at_or_above(p.la);
        p.k41 = pat4.first_at_or_above(p.lb);
        s.pieces.push_back(p);
        if (g_diag.load(std::memory_order_relaxed)) g_pieces.fetch_add(1, std::memory_order_relaxed);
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
    std::stable_sort(s.deltas.begin(), s.deltas.end(), [](const Delta& a, const Delta& b) { return a.col < b.col; });
    std::sort(s.pt.begin(), s.pt.end());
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
          // FXP: sample k of column j is right of the canonical edge exactly when
          // (X - Xt) DY - (Y - Yt) DX > 0 with X = j S + sxq[k], Y = PY + syq[k]: C(j) + A[k] > 0.
          {  // |sxq|, |syq| < 2^F and |DX|, |DY| < 2^25: 32 x 32 -> 64-bit products
            const int32_t dy = int32_t(p.DY), dx = int32_t(p.DX);
            for (int k = 0; k < kSamples; ++k) s.a[k] = int64_t(sxq32[k]) * dy - int64_t(syq32[k]) * dx;
          }
          const int64_t base = (int64_t(y0 + p.r) * S - p.Yt) * p.DX;
          uint64_t rm = range_mask(p.k0, p.k1);
          int ja = std::max(p.j0, xt), jb = std::min(p.j1, xt + 3);
          const bool diag = g_diag.load(std::memory_order_relaxed);
          uint64_t ties = 0, tested = 0;
          for (int j = ja; j <= jb; ++j) {
            const int64_t c = (int64_t(j) * S - p.Xt) * p.DY - base;
            acc[p.r][j - xt].add(detail::gt_bits(s.a, -c) & rm, p.dir);
            if (diag) {
              for (int k = p.k0; k < p.k1; ++k) ties += s.a[k] == -c;
              tested += uint64_t(p.k1 - p.k0);
            }
          }
          if (diag) {
            g_ties.fetch_add(ties, std::memory_order_relaxed);
            g_tested.fetch_add(tested, std::memory_order_relaxed);
          }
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
          int64_t a4[4];
          bool has4 = p.k40 < p.k41;
          if (has4)
            for (int k = 0; k < 4; ++k) a4[k] = sxq4[k] * p.DY - syq4[k] * p.DX;
          const int64_t base4 = (int64_t(y0 + p.r) * S - p.Yt) * p.DX;
          uint64_t rm4 = range_mask(p.k40, p.k41);
          for (int j = ja; j <= jb; ++j) {
            acc[p.r][j - xt] += float(p.dir) * h * area_right(p.xa, p.xb, float(j));
            if (has4) {
              uint64_t m = 0;
              const int64_t c = (int64_t(j) * S - p.Xt) * p.DY - base4;
              for (int k = 0; k < 4; ++k) m |= uint64_t(c + a4[k] > 0) << k;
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
      emit_spans(s, it.paint);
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

  void build(const DisplayList& list, const Config& c, StripBuffer& o, int frac_bits, bool fsetup) {
    float_setup = fsetup;
    if (frac_bits < 3 || frac_bits > 10) throw std::invalid_argument("fxp: grid bits must be in [3, 10]");
    F = frac_bits;
    S = int64_t(1) << F;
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
    flatten_all();
    {
      // The band O: snapped coordinates stay exact floats (|x| 2^F < 2^24) and the int64 products small.
      const float lim = float((int64_t(1) << (24 - F)) - 1);
      const float b = std::min(1024.f, lim - float(std::max(WA, HA)));
      if (!(b >= 4.f)) throw std::invalid_argument("fxp: frame too large for the grid");
      band_o = curve::Bounds{-b, -b, float(WA) + b, float(HA) + b};
      band_i = curve::Bounds{-1.f, -1.f, float(WA + 1), float(HA + 1)};
      snap_all();
    }
    double t1 = now_ms();
    bucket_all();
    const int nrows = HA / kTileRows;
    rows.resize(size_t(nrows));
    if (scratch.size() < size_t(pool.size())) scratch.resize(size_t(pool.size()));
    pool.parallel_for(nrows, [&](int R, int tid) { process_row(R, scratch[size_t(tid)], rows[size_t(R)]); });
    double t2 = now_ms();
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
  }
};

uint64_t ties_seen() { return g_ties.load(); }
uint64_t samples_tested() { return g_tested.load(); }
uint64_t pieces_made() { return g_pieces.load(); }
void set_diagnostics(bool on) { g_diag.store(on); }

FxpBuilder::FxpBuilder(ThreadPool& pool) : impl_(new Impl(pool)) {}
FxpBuilder::~FxpBuilder() { delete impl_; }
void FxpBuilder::build(const DisplayList& list, const Config& config, StripBuffer& out, int frac_bits, bool float_setup) {
  impl_->build(list, config, out, frac_bits, float_setup);
}

}  // namespace tier0n::fxp
