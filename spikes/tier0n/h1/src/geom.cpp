#include "geom.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

#include "coverage.h"  // production's private primitives (cpp/render/tier0/src), linked from pld_render_tier0
#include "palladion/curve/flatten.h"

namespace tier0n::h1 {
namespace curve = palladion::curve;
namespace {

using t0::detail::range_mask;
using t0::detail::Samples;

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

int floor_clamped(float v, int lo, int hi) {
  if (!(v >= float(lo))) return lo;
  if (!(v <= float(hi))) return hi;
  return int(std::floor(v));
}

struct Pat {
  Samples pat;
  Pat() {
    const t0::SamplePattern& sp = t0::standard_pattern();
    pat.n = t0::kSamples;
    for (int k = 0; k < t0::kSamples; ++k) {
      pat.sx[k] = sp.x[size_t(k)];
      pat.sy[k] = sp.y[size_t(k)];
    }
  }
};
const Pat& P() {
  static const Pat p;
  return p;
}

struct ItemOut {
  std::vector<Piece> pieces;
  std::vector<int> right;
  std::vector<curve::Segment> segs;
  std::vector<uint32_t> contours;
  std::vector<int> row_right, row_count;
  uint64_t segments = 0, horizontal = 0, empty_range = 0;
  int max_row_pieces = 0;
};

// One item: production's flatten and make_pieces (strips.cpp), its touched tiles marked in `owner`.
void do_item(Item& it, const t0::Draw& d, float tolerance, int WA, int HA, std::atomic<uint32_t>* owner,
             uint8_t* complex4, ItemOut& o) {
  const Samples& pat = P().pat;
  const int nrows = HA / 4, nt4 = WA / 4;
  o.pieces.clear();
  o.right.clear();
  o.segs.clear();
  o.contours.clear();
  o.segments = o.horizontal = o.empty_range = 0;
  o.max_row_pieces = 0;
  const curve::Bounds view{-1.f, -1.f, float(WA + 1), float(HA + 1)};
  curve::Bounds bb;
  curve::flatten(*d.path, d.transform, tolerance, o.segs, {&bb, &view, &o.contours});
  o.segments = o.segs.size();
  if (o.segs.empty()) return;
  int r0 = floor_clamped(bb.y0, -1, HA) >> 2, r1 = floor_clamped(bb.y1, -1, HA) >> 2;
  r0 = std::max(r0, 0);
  r1 = std::min(r1, nrows - 1);
  if (r1 < r0) return;
  it.row0 = r0;
  it.row1 = r1;
  o.row_right.assign(size_t(4 * (r1 - r0 + 1)), -2);
  o.row_count.assign(size_t(4 * (r1 - r0 + 1)), 0);
  auto touch = [&](int R, int j0, int j1) {
    int a = std::max(j0 >> 2, 0), b = std::min(j1 >> 2, nt4 - 1);
    for (int t = a; t <= b; ++t) {
      size_t k = size_t(R) * size_t(nt4) + size_t(t);
      uint32_t expect = ~0u;
      if (!owner[k].compare_exchange_strong(expect, it.paint, std::memory_order_relaxed) && expect != it.paint)
        complex4[k] = 1;  // benign race: every writer writes 1
    }
  };
  for (uint32_t si = 0; si < o.segs.size(); ++si) {
    const curve::Segment& s = o.segs[si];
    int a = std::max(floor_clamped(std::min(s.y0, s.y1), -1, HA) >> 2, r0);
    int b = std::min(floor_clamped(std::max(s.y0, s.y1), -1, HA) >> 2, r1);
    for (int R = a; R <= b; ++R) {
      const int y0 = 4 * R;
      if (s.y0 == s.y1) {  // horizontal: no winding, but its tiles count (make_pieces, touched_tiles)
        int r = floor_clamped(s.y0, y0 - 1, y0 + 4) - y0;
        if (r < 0 || r > 3) continue;
        int j0 = floor_clamped(std::min(s.x0, s.x1), -1, WA + 1), j1 = floor_clamped(std::max(s.x0, s.x1), -1, WA + 1);
        touch(R, j0, j1);
        ++o.horizontal;
        continue;
      }
      bool down = s.y1 > s.y0;
      float xt = down ? s.x0 : s.x1, yt = down ? s.y0 : s.y1;
      float xb = down ? s.x1 : s.x0, yb = down ? s.y1 : s.y0;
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
        p.item = it.paint;
        p.y = y0 + r;
        p.dir = down ? 1 : -1;
        p.la = ya - py;
        float lb = yb2 - py;
        p.x0 = x_at(ya);
        p.slope = dslope;
        p.x0f = float(p.x0);
        p.slopef = float(dslope);
        p.near = std::abs(p.x0) <= 8192.0 && std::abs(dslope) <= 1024.0;
        float xa = float(p.x0), xbb = float(x_at(yb2));
        float mn = std::min(xa, xbb), mx = std::max(xa, xbb);
        p.j0 = floor_clamped(mn - 1e-2f, -1, WA + 1);
        p.j1 = floor_clamped(mx + 1e-2f, -1, WA + 1);
        p.k0 = pat.first_at_or_above(p.la);
        p.k1 = pat.first_at_or_above(lb);
        touch(R, p.j0, p.j1);
        size_t rr = size_t(p.y - 4 * r0);
        ++o.row_count[rr];
        if (p.k0 >= p.k1) {  // no sample in its rows: no winding anywhere
          ++o.empty_range;
          continue;
        }
        // Beyond the largest j1 of the row's pieces every piece adds its full range and the closed contours
        // cancel; a piece right of the frame (j0 >= WA) adds nothing inside it but keeps the row's spans
        // running to the frame's edge.
        o.row_right[rr] = std::max(o.row_right[rr], p.j1);
        if (p.j0 >= WA) continue;
        o.pieces.push_back(p);
      }
    }
  }
  for (int c : o.row_count) o.max_row_pieces = std::max(o.max_row_pieces, c);
  std::stable_sort(o.pieces.begin(), o.pieces.end(), [](const Piece& a, const Piece& b) { return a.y < b.y; });
  o.right.reserve(o.pieces.size());
  for (const Piece& p : o.pieces) o.right.push_back(std::min(WA - 1, o.row_right[size_t(p.y - 4 * r0)]));
}

}  // namespace

const t0::SamplePattern& pattern() { return t0::standard_pattern(); }

uint64_t piece_mask(const Piece& p, int j) {
  const Samples& pat = P().pat;
  uint64_t rm = range_mask(p.k0, p.k1);
  if (j > p.j1) return rm;
  alignas(32) float t[t0::kSamples];
  if (p.near)
    for (int k = 0; k < t0::kSamples; ++k) t[k] = (p.x0f + (pat.sy[k] - p.la) * p.slopef) - pat.sx[k];
  else
    for (int k = 0; k < t0::kSamples; ++k) t[k] = float(p.x0 + (double(pat.sy[k]) - double(p.la)) * p.slope) - pat.sx[k];
  return t0::detail::lt_bits(t, float(j)) & rm;
}

GeomKey geom_key(const t0::DisplayList& list) {
  GeomKey k;
  k.W = list.width;
  k.H = list.height;
  k.words.reserve(list.draws.size() * 5);
  for (const t0::Draw& d : list.draws) {
    uint32_t t[6];
    std::memcpy(t, &d.transform, sizeof t);
    k.words.push_back(uint64_t(reinterpret_cast<uintptr_t>(d.path)));
    k.words.push_back(uint64_t(t[0]) | (uint64_t(t[1]) << 32));
    k.words.push_back(uint64_t(t[2]) | (uint64_t(t[3]) << 32));
    k.words.push_back(uint64_t(t[4]) | (uint64_t(t[5]) << 32));
    const bool shows = d.path && !(d.color[3] == 0 || d.path->empty());
    k.words.push_back(uint64_t(d.rule) | (uint64_t(shows) << 8));
  }
  return k;
}

void refresh_paints(const t0::DisplayList& list, FrameGeom& g) {
  size_t n = 0;
  for (const t0::Draw& d : list.draws) {
    const auto& c = d.color;
    if (c[3] == 0 || d.path->empty()) continue;
    if (n >= g.paints.size()) throw std::logic_error("refresh_paints: the visible set grew");
    t0::Paint p;
    p.flags = c[3] == 1.f ? t0::kPaintOpaque : 0;
    p.entity = d.entity;
    for (int k = 0; k < 4; ++k) p.color[k] = c[size_t(k)] == 0.f ? 0.f : c[size_t(k)];
    for (int k = 0; k < 4; ++k) p.fixed[k] = t0::to_fixed(p.color[k]);
    g.paints[n] = p;
    g.items[n].p = p;
    ++n;
  }
  if (n != g.paints.size()) throw std::logic_error("refresh_paints: the visible set shrank");
}

void build_geom(const t0::DisplayList& list, float tolerance, int ww, FrameGeom& g, t0::ThreadPool* pool) {
  double ta = now_ms();
  g.W = list.width;
  g.H = list.height;
  g.WA = (g.W + ww - 1) / ww * ww;
  g.HA = (g.H + 3) / 4 * 4;
  g.items.clear();
  g.paints.clear();
  g.pieces.clear();
  g.right.clear();
  g.segments = g.horizontal = g.empty_range = 0;
  g.max_row_pieces = 0;
  g.sample_bits = 0;
  const t0::SamplePattern& sp = t0::standard_pattern();
  for (int i = 0; i < 4; ++i) g.sample_bits |= uint32_t(sp.bits[size_t(i)]) << (8 * i);
  const int WA = g.WA, HA = g.HA, nrows = HA / 4, nt4 = WA / 4;
  std::vector<const t0::Draw*> draws;
  for (size_t i = 0; i < list.draws.size(); ++i) {  // StripBuilder::Impl::prepare
    const t0::Draw& d = list.draws[i];
    const auto& c = d.color;
    std::string at = "draw " + std::to_string(i);
    if (!d.path) throw std::invalid_argument(at + " has no path");
    if (!(c[3] >= 0 && c[3] <= 1) || !(c[0] >= 0 && c[0] <= c[3]) || !(c[1] >= 0 && c[1] <= c[3]) || !(c[2] >= 0 && c[2] <= c[3]))
      throw std::invalid_argument(at + " has a colour that is not premultiplied in [0, 1]");
    if (c[3] == 0 || d.path->empty()) continue;
    t0::Paint p;
    p.flags = c[3] == 1.f ? t0::kPaintOpaque : 0;
    p.entity = d.entity;
    for (int k = 0; k < 4; ++k) p.color[k] = c[size_t(k)] == 0.f ? 0.f : c[size_t(k)];
    for (int k = 0; k < 4; ++k) p.fixed[k] = t0::to_fixed(p.color[k]);
    Item it;
    it.paint = uint32_t(g.paints.size());
    it.rule = d.rule == t0::FillRule::EvenOdd ? 1 : 0;
    it.p = p;
    g.items.push_back(it);
    g.paints.push_back(p);
    draws.push_back(&d);
  }
  if (g.paints.size() > t0::kMaxPaints) throw std::length_error("more than 65536 visible draws");
  g.complex4.assign(size_t(nrows) * size_t(nt4), 0);
  // Scratch of the calling thread, kept between frames. Named through references: a lambda run on the pool's
  // threads would otherwise see those threads' own (empty) thread_local instances.
  static thread_local std::vector<std::atomic<uint32_t>> owner_tls;
  static thread_local std::vector<ItemOut> outs_tls;
  std::vector<std::atomic<uint32_t>>& owner_store = owner_tls;
  std::vector<ItemOut>& outs = outs_tls;
  if (owner_store.size() < g.complex4.size()) owner_store = std::vector<std::atomic<uint32_t>>(g.complex4.size());
  for (size_t k = 0; k < g.complex4.size(); ++k) owner_store[k].store(~0u, std::memory_order_relaxed);
  double tb = now_ms();
  const size_t n = g.items.size();
  if (outs.size() < n) outs.resize(n);
  std::atomic<uint32_t>* owners = owner_store.data();
  ItemOut* out_items = outs.data();
  auto run = [&](int i, int) { do_item(g.items[size_t(i)], *draws[size_t(i)], tolerance, WA, HA, owners, g.complex4.data(), out_items[size_t(i)]); };
  if (pool) pool->parallel_for(int(n), run);
  else
    for (size_t i = 0; i < n; ++i) run(int(i), 0);
  double tc = now_ms();
  size_t total = 0;
  for (size_t i = 0; i < n; ++i) {
    total += outs[i].pieces.size();
    g.segments += outs[i].segments;
    g.horizontal += outs[i].horizontal;
    g.empty_range += outs[i].empty_range;
    g.max_row_pieces = std::max(g.max_row_pieces, outs[i].max_row_pieces);
  }
  g.pieces.reserve(total);
  g.right.reserve(total);
  g.item_begin.assign(n + 1, 0);
  g.item_planes.assign(n, 4);
  for (size_t i = 0; i < n; ++i) {
    g.item_begin[i + 1] = g.item_begin[i] + uint32_t(outs[i].pieces.size());
    // |winding| at a sample is at most the item's pieces in that pixel row (production's plane rule, strips.cpp)
    int m = outs[i].max_row_pieces;
    if (m >= 32768) throw std::length_error("an item with 32768 or more pieces in one pixel row");
    g.item_planes[i] = uint8_t(m < 16 ? 4 : (m < 128 ? 8 : 16));
  }
  for (size_t i = 0; i < n; ++i) {
    g.pieces.insert(g.pieces.end(), outs[i].pieces.begin(), outs[i].pieces.end());
    g.right.insert(g.right.end(), outs[i].right.begin(), outs[i].right.end());
  }
  double td = now_ms();
  g.prepare_ms = tb - ta;
  g.items_ms = tc - tb;
  g.concat_ms = td - tc;
}

}  // namespace tier0n::h1
