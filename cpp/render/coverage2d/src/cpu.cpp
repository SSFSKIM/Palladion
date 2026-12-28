// N5 P: spike A's CPUX, grid 10, 64 lanes. Draws bin independently;
// a stable scatter gives each tile paint order without sorting it.
// Rows test exact integer sides, vectorizing only when the products fit.
#include "palladion/render/coverage2d/paint_tiles.h"
#include "palladion/render/coverage2d/cpu.h"

#include <flatbuffers/flatbuffers.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <stdexcept>

#include "cpu_flat.h"
#include "fold.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/scene/hashes.h"
#include "path_input.h"
#include "cpu_lanes.h"
#include "palladion/render/coverage2d/grid.h"
#include "palladion/render/coverage2d/key.h"
#include "palladion/render/tier0/pattern.h"
#include "palladion/render/tier0/thread_pool.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d {
namespace {
using namespace cpu;
using Clock = std::chrono::steady_clock;
uint64_t nanos(Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

constexpr int kTileGrid = kTile * kGrid, kMaxShortcut = 8;
constexpr int kHalf = kGrid / 2;
constexpr int64_t kAreaUnit = 65536 / kGrid;
constexpr float kInvGrid = 1.f / float(kGrid);
constexpr int64_t kLaneSpan = int64_t(1) << (30 - kGridBits), kLaneDecide = int64_t(1) << 31;

uint32_t checked(size_t n) {
  if (n > UINT32_MAX) throw std::length_error("coverage2d: word or scratch index overflow");
  return uint32_t(n);
}

inline int64_t fdiv(int64_t a, int64_t b) {  // floor(a / b), b > 0
  int64_t q = a / b;
  return (a % b != 0 && a < 0) ? q - 1 : q;
}
inline int64_t cdiv(int64_t a, int64_t b) { return -fdiv(-a, b); }  // ceil(a / b), b > 0
// floor(a / b) with inv = 1 / b (double), b > 0, |a| < 2^52: the estimate, cut towards zero, is within one, which one exact
// product fixes. (std::floor is a call where the processor asked for has no instruction for it.)
inline int64_t fdivr(int64_t a, int64_t b, double inv) {
  int64_t q = int64_t(double(a) * inv);
  const int64_t r = a - q * b;
  if (r < 0) --q;
  else if (r >= b) ++q;
  return q;
}
// ------------------------------------------------------------------ the edge rule (G2's model, FXP's)
struct Edge {  // canonical: top (xt, yt), bottom - top (dx, dy >= 0), direction; start and end in contour order
  int64_t xt, yt, dx, dy;
  int dir;
  int64_t sx, sy, ex, ey;
};
inline Edge edge_of(const Seg& s) {
  Edge e;
  e.sx = s.x0, e.sy = s.y0, e.ex = s.x1, e.ey = s.y1;
  if (s.y0 < s.y1) {
    e.xt = s.x0, e.yt = s.y0, e.dx = int64_t(s.x1) - s.x0, e.dy = int64_t(s.y1) - s.y0, e.dir = 1;
  } else if (s.y0 > s.y1) {
    e.xt = s.x1, e.yt = s.y1, e.dx = int64_t(s.x0) - s.x1, e.dy = int64_t(s.y0) - s.y1, e.dir = -1;
  } else {
    e.xt = s.x0, e.yt = s.y0, e.dx = int64_t(s.x1) - s.x0, e.dy = 0, e.dir = 0;
  }
  return e;
}
inline bool in_rows(const Edge& e, int64_t Y) { return e.yt <= Y && Y < e.yt + e.dy; }
inline bool right_of(const Edge& e, int64_t X, int64_t Y) { return (X - e.xt) * e.dy - (Y - e.yt) * e.dx > 0; }
struct XRange {
  int64_t lo, hi, den;
};
inline bool x_in_band(const Edge& e, int64_t ylo, int64_t yhi, XRange& r) {
  if (e.dy == 0) {
    if (e.yt < ylo || e.yt > yhi) return false;
    r.lo = std::min(e.xt, e.xt + e.dx), r.hi = std::max(e.xt, e.xt + e.dx), r.den = 1;
    return true;
  }
  int64_t a = std::max(ylo, e.yt), b = std::min(yhi, e.yt + e.dy);
  if (a > b) return false;
  int64_t na = e.xt * e.dy + (a - e.yt) * e.dx, nb = e.xt * e.dy + (b - e.yt) * e.dx;
  r.lo = std::min(na, nb), r.hi = std::max(na, nb), r.den = e.dy;
  return true;
}

// ------------------------------------------------------------------ FXP's grid (the model's, unchanged)
struct Grid {
  curve::Bounds o, v;
};
inline void push_snapped(float x0, float y0, float x1, float y1, std::vector<Seg>& out) {
  const double s = double(kGrid);
  const double X0 = std::nearbyint(double(x0) * s), Y0 = std::nearbyint(double(y0) * s);
  const double X1 = std::nearbyint(double(x1) * s), Y1 = std::nearbyint(double(y1) * s);
  if (X0 == X1 && Y0 == Y1) return;
  out.push_back({int32_t(X0), int32_t(Y0), int32_t(X1), int32_t(Y1)});
}
void clip(const Grid& g, float x0, float y0, float x1, float y1, int depth, std::vector<Seg>& out) {
  const curve::Bounds& o = g.o;
  const curve::Bounds& v = g.v;
  auto in_o = [&](float x, float y) { return x >= o.x0 && x <= o.x1 && y >= o.y0 && y <= o.y1; };
  if (in_o(x0, y0) && in_o(x1, y1)) return push_snapped(x0, y0, x1, y1, out);
  const float ymn = std::min(y0, y1), ymx = std::max(y0, y1), xmn = std::min(x0, x1), xmx = std::max(x0, x1);
  if (!(ymx >= v.y0) || !(ymn <= v.y1)) return;
  if (!(xmn <= v.x1)) return;
  if (!(xmx >= v.x0)) {
    auto cl = [&](float y) { return std::min(std::max(y, o.y0), o.y1); };
    return push_snapped(-2.f, cl(y0), -2.f, cl(y1), out);
  }
  if (depth >= 400) return;
  const float mx = 0.5f * x0 + 0.5f * x1, my = 0.5f * y0 + 0.5f * y1;
  clip(g, x0, y0, mx, my, depth + 1, out);
  clip(g, mx, my, x1, y1, depth + 1, out);
}

// ------------------------------------------------------------------ coverage and compositing (the model's)
float area_right(float xa, float xb, float j) {
  auto F = [](float u) { return u <= 0 ? 0.f : (u >= 1 ? u - 0.5f : (0.5f * u) * u); };
  float u0 = (j + 1) - xa, u1 = (j + 1) - xb, du = u1 - u0;
  if (std::fabs(du) < 1e-6f) {
    float u = 0.5f * (u0 + u1);
    return u <= 0 ? 0.f : (u >= 1 ? 1.f : u);
  }
  return (F(u1) - F(u0)) / du;
}
inline bool cover(int64_t w, int rule) { return rule ? (w & 1) != 0 : w != 0; }
inline uint32_t cov_of(int64_t a, int rule) {
  if (a < 0) a = -a;
  if (rule) {
    a %= 2 * 65536;
    return uint32_t(a > 65536 ? 2 * 65536 - a : a);
  }
  return uint32_t(std::min<int64_t>(a, 65536));
}


// How many of the masks added have each bit, counted for all of them at
// once: one word a binary digit, low first.
class PixelCounts {
 public:
  void add(uint32_t mask) {
    for (size_t k = 0; mask; ++k) {
      const uint32_t carry = digits_[k] & mask;
      digits_[k] ^= mask;
      mask = carry;
    }
  }
  uint32_t greatest() const {
    uint32_t left = ~0u, n = 0;
    for (size_t k = digits_.size(); k-- > 0;)
      if (left & digits_[k]) left &= digits_[k], n |= 1u << k;
    return n;
  }

 private:
  std::array<uint32_t, 31> digits_{};  // an entry count fits
};

struct Input {
  const scene::Draw2* draw;
  const scene::Path32* path;  // null: clear, or its segments are held
};
// ------------------------------------------------------------------ per frame
// All that a draw's segments by tile depend on, but for the step's extent,
// scale, tolerance and header. Bits, so a zero's sign counts.
struct DrawName {
  std::array<uint64_t, 19> words{};
  uint64_t hash = 0;

  explicit DrawName(const scene::Draw2& d) {
    // Every field by name: one added to either struct stops the build here
    // until it is in the name or known not to matter.
    [[maybe_unused]] const auto& [geometry, place, transform, scene_map, placement, fill_rule, stroke, width_in_view,
                                  paint, color, opacity, brightness, gradient, picture, field, form, shader, edge, rest, blend, entity] = d;
    std::byte* at = reinterpret_cast<std::byte*>(words.data());
    auto put = [&](const auto& v) { std::memcpy(at, &v, sizeof v), at += sizeof v; };
    // The whole of a picture reaches as far as that does, and a soft edge past its shape.
    put(whole_pixels(d) ? scene::draw2_hash(d).bytes : geometry.hash.bytes);
    uint64_t bits = uint64_t(geometry.kind) | uint64_t(place) << 8 | uint64_t(fill_rule) << 16 |
                    uint64_t(scene_map.has_value()) << 24 | uint64_t(stroke.has_value()) << 25 | uint64_t(edge != nullptr) << 26;
    std::array<float, 2> own{};
    if (stroke) {
      const auto& [width, join, cap, miter_limit] = *stroke;
      bits |= uint64_t(join) << 32 | uint64_t(cap) << 40;
      own = {width, miter_limit};
    }
    put(bits);
    put(own);
    put(transform);
    put(scene_map.value_or(scene::Affine2{}));
    put(placement);
    put(width_in_view);
    hash = words[0];  // the path's hash: mixed already, and often shared
    for (size_t i = 4; i < words.size(); ++i) {
      hash = (hash ^ words[i]) * 0x9e3779b97f4a7c15u;
      hash ^= hash >> 32;
    }
  }
  bool operator==(const DrawName& o) const { return hash == o.hash && words == o.words; }
};

bool same_bits(const std::optional<scene::OverlayHeader>& a, const std::optional<scene::OverlayHeader>& b) {
  using Bits = std::array<uint64_t, 7>;
  static_assert(sizeof(Bits) == sizeof(scene::OverlayHeader));
  return a.has_value() == b.has_value() && (!a || std::bit_cast<Bits>(*a) == std::bit_cast<Bits>(*b));
}

struct DrawW {
  bool visible = false;
  bool opaque = false;
  int rule = 0;
  int tx0 = 0, tx1 = -1, ty0 = 0, ty1 = -1;
  std::vector<Seg> pseg;
  struct Ent {
    uint32_t col, cnt, first;  // tile column, in-list segments (0: solid), the first in pseg
    int32_t bd;                    // the backdrop at the tile's corner
  };
  std::vector<Ent> ents;           // its path tiles that make tile entries (edged, or solid where its winding covers)
  std::vector<uint32_t> ent_row;   // per tile row of its box: the first of them
};
// A finished draw's segments by tile, in one block of their own.
struct Binned {
  bool visible = false;
  int32_t ty0 = 0, ty1 = -1;
  uint32_t ent_count = 0, seg_count = 0;
  std::unique_ptr<std::byte[]> block;
  const Seg* pseg = nullptr;
  const DrawW::Ent* ents = nullptr;
  const uint32_t* ent_row = nullptr;

  explicit Binned(const DrawW& w) : visible(w.visible) {
    if (!visible) return;
    ty0 = w.ty0, ty1 = w.ty1;
    ent_count = checked(w.ents.size()), seg_count = checked(w.pseg.size());
    const auto segs = std::as_bytes(std::span(w.pseg)), entries = std::as_bytes(std::span(w.ents)),
               rows = std::as_bytes(std::span(w.ent_row));
    block = std::make_unique_for_overwrite<std::byte[]>(segs.size() + entries.size() + rows.size());
    auto put = [at = block.get()](auto from) mutable {
      if (!from.empty()) std::memcpy(at, from.data(), from.size());
      return std::exchange(at, at + from.size());
    };
    pseg = reinterpret_cast<const Seg*>(put(segs));  // all of 32-bit words
    ents = reinterpret_cast<const DrawW::Ent*>(put(entries));
    ent_row = reinterpret_cast<const uint32_t*>(put(rows));
  }
  size_t rows() const { return visible ? size_t(ty1 - ty0) + 2 : 0; }
  size_t bytes() const {
    return sizeof(Binned) + seg_count * sizeof(Seg) + ent_count * sizeof(DrawW::Ent) + rows() * sizeof(uint32_t);
  }
  bool same(const Binned& o) const {
    return visible == o.visible && ty0 == o.ty0 && ty1 == o.ty1 && ent_count == o.ent_count && seg_count == o.seg_count &&
           (!visible || (!std::memcmp(pseg, o.pseg, seg_count * sizeof(Seg)) &&
                         !std::memcmp(ents, o.ents, ent_count * sizeof(DrawW::Ent)) &&
                         !std::memcmp(ent_row, o.ent_row, rows() * sizeof(uint32_t))));
  }
};

struct DrawHead {  // what the list phase reads of a draw, dense by draw index (DrawW spans several cache lines)
  const DrawW::Ent* ents;
  const uint32_t* ent_row;
  const Seg* pseg;
  int32_t ty0;
  uint8_t rule;
  bool opaque;
  const PaintTiles* tiles = nullptr;  // null: of all of them it is what `opaque` says
  InTile in(int x, int y) const { return tiles ? tiles->at(x, y) : InTile::Some; }
};
inline uint32_t entry_flags(const Entry& e) { return e.edged ? kEdged : e.opaque ? kOpaqueSolid : 0; }

// What a tile's record lists. Without groups: its entries from the last opaque solid one. With them: what the fold
// leaves, in terms of all its entries.
struct Listed {
  std::span<const Entry> entries;
  const Fold* fold = nullptr;
  uint32_t flags = 0;  // the record's
  const GroupTable* groups = nullptr;

  uint32_t size() const { return uint32_t(fold ? fold->steps.size() : entries.size()); }
  uint32_t word(size_t j) const {
    if (!fold) return entries[j].draw | entry_flags(entries[j]);
    const auto& s = fold->steps[j];
    if (s.kind != Fold::Draw) return kBorder | s.kind << kBorderShift | (s.kind == Fold::End ? groups->end_of(s.at, s.taken) : 0);
    const Entry& e = entries[s.at];
    return groups->paint_of(e.draw, s.taken) | (e.edged || s.clip >= 0 ? kEdged : e.opaque && !s.taken ? kOpaqueSolid : 0);
  }
};

// Where an edge is on a line across a tile: the pixel, and what is left over in parts of what a pixel is there.
struct Place {
  int64_t whole, rest;
  void next(const Place& step, int64_t D) {
    whole += step.whole, rest += step.rest;
    if (rest >= D) rest -= D, ++whole;
  }
};
// a tile's edged entry being computed
struct EE {
  int rule;
  int64_t K;
  uint32_t e0, e1, v0, v1;  // its edges and corr vertices in the scratch
  uint32_t rowoff[16], rowend[16];  // its row edges per pixel row: [rowoff, rowend) in the scratch
  uint16_t touch[16];
};
struct CV {  // a corr vertex: left of the tile, below its top
  int64_t y;
  int sign;
};
struct RE {  // an edge in a pixel row
  uint32_t e;
  int16_t clo, chi;  // the pixels (tile-relative columns) whose closed box it meets, unclipped to [-1, 16]
  int8_t ka, kb;     // the sample rows (lanes) it spans in the pixel row
  int8_t cc;         // the first column whose centre sample is right of it (0..16), or 17: not in the centre row
};
// Tiles with groups. A source is an EE, of a clip in use (the first ones) or of a draw's own edges.
struct Source {
  uint16_t full[16];              // the pixels it covers of those it doesn't touch
  uint16_t area[16], mask[16];    // those it touches whose area, and whose samples, some layer takes
  uint32_t row[16];               // where a row's begin in the payload: a word for an area, two for a mask
  uint32_t at(const uint32_t* payload, int r, int c, uint32_t* high) const {
    const uint32_t below = (1u << c) - 1;
    const uint32_t* p = payload + row[r] + std::popcount(uint32_t(area[r] | mask[r]) & below) + std::popcount(uint32_t(mask[r]) & below);
    if (high) *high = p[1];
    return p[0];
  }
};
// An edged step: a draw with edges of its own, clips with some, or both.
struct Layer {
  uint32_t step;
  int32_t own;   // its EE, or -1
  int32_t clip;
  uint16_t full[16], one[16], many[16];  // no source touches the pixel; one does; more do
};
struct Scratch {
  std::vector<std::pair<int8_t, int8_t>> rr;  // per edge of an entry: its pixel rows in the tile
  std::vector<const RE*> ev, act, act_src;
  std::vector<Edge> edges;
  std::vector<CV> cv;
  std::vector<RE> re;
  std::vector<EE> ee;
  Fold fold;
  std::vector<Entry> kept;  // of a tile whose groups all fold away
  std::vector<Source> sources;
  std::vector<Layer> layers;
  std::vector<uint32_t> payload;  // of the sources
  // Per-worker staging of complete X2 records, no per-tile payload vectors.
  std::vector<uint32_t> region;
  size_t entries = 0;  // of the draws this worker binned
  size_t strokes = 0, built = 0;
  size_t copied = 0, held = 0;  // tiles and draws taken from an earlier step
  StrokePlan plan;
  std::vector<curve::Point> fb;
  std::vector<curve::Segment> raw;
  std::vector<Seg> segs;
  std::vector<uint32_t> cnt, first;
  std::vector<int32_t> backdrop;
  std::vector<std::pair<uint32_t, uint32_t>> pairs;
};

}  // namespace

struct CpuReuse::Held {
  struct Draw {
    DrawName name;
    bool clear;  // not drawn: no segments, not in the table
    bool again;  // the step before it also had this draw
    // Kept from the second sighting on. Most draws of a busy scene move in
    // every frame, and a copy of theirs would never be used.
    std::shared_ptr<const Binned> kept;
  };
  std::shared_ptr<const CpuStep> step;
  float frame_width = 0, tolerance = 0;
  scene::Vec2 middle{};
  std::optional<scene::OverlayHeader> header;
  std::vector<Draw> draws;      // by draw index
  std::vector<uint32_t> table;  // index + 1, open addressing by the name's hash

  void index() {
    table.assign(std::bit_ceil(draws.size() * 2 + 1), 0);
    for (size_t i = 0; i < draws.size(); ++i) {
      if (draws[i].clear) continue;
      size_t at = draws[i].name.hash & (table.size() - 1);
      while (table[at]) at = (at + 1) & (table.size() - 1);
      table[at] = uint32_t(i) + 1;
    }
  }
  // `next`: where the draw after the last one found would be; most draws
  // keep their order.
  const Draw* find(const DrawName& name, size_t& next) const {
    if (next < draws.size() && !draws[next].clear && draws[next].name == name) return &draws[next++];
    for (size_t at = name.hash & (table.size() - 1); table[at]; at = (at + 1) & (table.size() - 1))
      if (const size_t i = table[at] - 1; draws[i].name == name) return next = i + 1, &draws[i];
    return nullptr;
  }
  // The step's record of this tile if the same kept draws made it, by
  // identity: a record is a function of its entries.
  Record same_draws(const std::vector<Draw>& now, size_t tile, const Listed& list) const {
    if (list.fold) return {};  // its key decides
    const Record r = step->view().tile(tile);
    if (r.empty() || r[0] != list.size() || r[1] != list.flags || step->counts()[tile].grouped) return {};
    const uint32_t* w = r.data() + 2 + (r[1] & kHasComplex ? 8 : 0);
    for (const auto& e : list.entries) {
      const auto& kept = now[e.draw].kept;  // null proves nothing
      if (!kept || (*w & ~kIndexMask) != entry_flags(e) || draws[*w & kIndexMask].kept != kept) return {};
      ++w;
    }
    return r;
  }
  size_t bytes() const {
    size_t n = sizeof(Held) + step->kept_bytes() + draws.size() * sizeof(Draw) +
               table.size() * sizeof(uint32_t);
    for (const auto& d : draws) n += d.kept ? d.kept->bytes() : 0;
    return n;
  }
};

namespace {
// The earlier step's record of this tile if it is proven to be the one these
// entries give, but for the draw indices; else empty.
Record held(const CpuStep& from, size_t tile, const Key& key, const Listed& list) {
  const auto v = from.view();
  if (v.index[tile].key != key || key == Key{}) return {};
  const Record r = v.tile(tile);
  const uint32_t n = list.size();
  if (r.empty() || r[0] != n || r[1] != list.flags) return {};
  const uint32_t* e = r.data() + 2 + (r[1] & kHasComplex ? 8 : 0);
  for (uint32_t j = 0; j < n; ++j) {
    const uint32_t now = list.word(j);
    if ((e[j] ^ now) & ~(now >= kBorder ? kEndMask : kIndexMask)) return {};
  }
  return r;
}

void copy_held(Record from, const Listed& list, uint32_t* to) {
  std::memcpy(to, from.data(), from.size_bytes());
  const uint32_t n = list.size();
  to += 2 + (from[1] & kHasComplex ? 8 : 0);
  for (uint32_t j = 0; j < n; ++j) *to++ = list.word(j);
}

}  // namespace

struct CpuExecutor::Impl {
  tier0::ThreadPool pool;
  std::shared_ptr<OutlineStore> outlines;
  std::vector<DrawW> draws;
  std::vector<DrawHead> heads;
  std::vector<Scratch> scratch;
  std::vector<uint32_t> band_first, band_draws, band_cnt, tile_first, tile_cost, band_total, band_hist;
  std::vector<std::vector<Entry>> band_ents;
  std::vector<std::vector<uint32_t>> band_busy, band_at;
  std::vector<int> order, owner;
  std::vector<uint32_t> targets;
  // An empty tile's key less the frame's seed, which depends on its position
  // alone: X2's terms add. Kept for the last frame size.
  std::vector<Key> empty_keys;
  int empty_tx = 0;
  bool nonlinear = false;  // does the step hold a blend that is not linear, or a luminance mask?
  int32_t sxq[64], syq[64];
  int pos[4];
  int8_t lane_ge[kGrid + 2];
  const Lanes* lk = &lanes();

  Impl(int threads, std::shared_ptr<OutlineStore> store)
      : pool(threads), outlines(std::move(store)), scratch(pool.size()) {
    const auto& pat = tier0::standard_pattern();
    for (int k = 0; k < kLanes; ++k) {
      sxq[k] = int32_t(pat.x[k] * kGrid);
      syq[k] = int32_t(pat.y[k] * kGrid);
    }
    for (int j = 0; j < 4; ++j) pos[j] = pat.bits[j];
    for (int v = 0; v <= kGrid + 1; ++v) {
      int k = 0;
      while (k < kLanes && syq[k] < v) ++k;
      lane_ge[v] = int8_t(k);
    }
  }
  void stroke_geometry(const Outline& stroke, const LastMap& map, DrawW& w, const Grid& grid, int TX, int TY, float tolerance, Scratch& s) {
    geometry(stroke.path, map, w, grid, TX, TY, tolerance, s, &stroke);
  }
  void geometry(const scene::Path32& path, const LastMap& map, DrawW& w, const Grid& grid,
                int TX, int TY, float tolerance, Scratch& s, const Outline* stroke = nullptr) {
    w.visible = !path.verbs.empty();
    if (!w.visible) return;
    s.segs.clear();
    {
      float lx0 = 1e30f, ly0 = 1e30f, lx1 = -1e30f, ly1 = -1e30f;
      for (const auto& p0 : path.points) {  // G2's rule 1: denormal inputs flushed as read
        const curve::Point p = fl::flushed(curve::Point{p0[0], p0[1]});
        lx0 = std::min(lx0, p.x), lx1 = std::max(lx1, p.x), ly0 = std::min(ly0, p.y), ly1 = std::max(ly1, p.y);
      }
      if (stroke)  // a side lies within half the width of the hull of its curve, and an inner end a tolerance outside that
        for (const auto& c : stroke->curves) {
          std::array<float, 4> box{1e30f, 1e30f, -1e30f, -1e30f};
          for (const curve::Point& p0 : c.p) {
            const curve::Point p = fl::flushed(p0);
            box = {std::min(box[0], p.x), std::min(box[1], p.y), std::max(box[2], p.x), std::max(box[3], p.y)};
          }
          box = sides_box(box, stroke->half);
          lx0 = std::min(lx0, box[0]), ly0 = std::min(ly0, box[1]), lx1 = std::max(lx1, box[2]), ly1 = std::max(ly1, box[3]);
        }
      const LastMap m = fl::flushed(map);
      float xs[4], ys[4];
      const curve::Point cs[4] = {{lx0, ly0}, {lx1, ly0}, {lx0, ly1}, {lx1, ly1}};
      for (int k = 0; k < 4; ++k) {
        curve::Point q = m.apply(cs[k]);
        xs[k] = q.x, ys[k] = q.y;
      }
      float x0 = std::min(std::min(xs[0], xs[1]), std::min(xs[2], xs[3]));
      float x1 = std::max(std::max(xs[0], xs[1]), std::max(xs[2], xs[3]));
      float y0 = std::min(std::min(ys[0], ys[1]), std::min(ys[2], ys[3]));
      float y1 = std::max(std::max(ys[0], ys[1]), std::max(ys[2], ys[3]));
      float mag = std::max(std::max(std::max(std::fabs(x0), std::fabs(x1)), std::max(std::fabs(y0), std::fabs(y1))),
                           std::max(std::fabs(m.at.x), std::fabs(m.at.y)));
      float margin = 1.f + mag * 0x1p-16f;
      auto tile_of = [](float v, int n) {
        float t = std::floor(v * 0.0625f);
        if (!(t >= 0.f)) return -1;
        if (t >= float(n)) return n;
        return int(t);
      };
      int a = tile_of(x0 - margin, TX), b = tile_of(x1 + margin, TX), c = tile_of(y0 - margin, TY), e = tile_of(y1 + margin, TY);
      w.tx0 = std::max(a, 0), w.tx1 = std::min(b, TX - 1), w.ty0 = std::max(c, 0), w.ty1 = std::min(e, TY - 1);
    }
    if (w.tx0 > w.tx1 || w.ty0 > w.ty1) {
      w.visible = false;
      return;
    }
    s.raw.clear();
    if (stroke) fl::flatten(*stroke, map, tolerance, s.raw, grid.v, s.fb);
    else fl::flatten(path, map, tolerance, s.raw, grid.v, s.fb);
    for (const auto& line : s.raw) clip(grid, line.x0, line.y0, line.x1, line.y1, 0, s.segs);
    // A winding can include the corner, both endpoint corrections and a side per segment.
    if (s.segs.size() > INT32_MAX / 4) throw std::length_error("coverage2d: winding overflow");
    const int bw = w.tx1 - w.tx0 + 1, bh = w.ty1 - w.ty0 + 1;
    const size_t npt = size_t(bw) * size_t(bh);
    s.cnt.assign(npt, 0);
    s.backdrop.assign(npt, 0);
    s.pairs.clear();
    const int64_t X0 = int64_t(w.tx0) * kTileGrid, X1 = X0 + kTileGrid;  // the one column's sides, when bw is 1
    for (uint32_t si = 0; si < s.segs.size(); ++si) {
      const Edge e = edge_of(s.segs[si]);
      const int64_t ymin = e.yt, ymax = e.yt + e.dy;
      int r0 = int(std::max<int64_t>(first_closed_tile(ymin), w.ty0));
      int r1 = int(std::min<int64_t>(fdiv(ymax, kTileGrid), w.ty1));
      for (int r = r0; r <= r1; ++r) {
        XRange xr;
        if (!x_in_band(e, int64_t(r) * kTileGrid, int64_t(r + 1) * kTileGrid, xr)) continue;
        if (bw == 1) {  // one column: closed intersection, no divisions
          if (xr.lo <= X1 * xr.den && xr.hi >= X0 * xr.den) {
            const uint32_t pt = uint32_t(r - w.ty0);
            s.cnt[pt] += 1;
            s.pairs.push_back({pt, si});
          }
          continue;
        }
        int c0 = int(std::max<int64_t>(first_closed_tile(xr.lo, xr.den), w.tx0));
        int c1 = int(std::min<int64_t>(fdiv(xr.hi, xr.den * kTileGrid), w.tx1));
        for (int c = c0; c <= c1; ++c) {
          uint32_t pt = uint32_t((r - w.ty0) * bw + (c - w.tx0));
          s.cnt[pt] += 1;
          s.pairs.push_back({pt, si});
        }
      }
      if (e.dy > 0) {
        int q0 = int(std::max<int64_t>(fdiv(ymin + kTileGrid - 1, kTileGrid), w.ty0));
        int q1 = int(std::min<int64_t>(fdiv(ymax - 1, kTileGrid), w.ty1));
        for (int r = q0; r <= q1; ++r) {
          int64_t top = int64_t(r) * kTileGrid;
          int64_t Q = e.xt * e.dy + (top - e.yt) * e.dx;
          int64_t t = fdiv(Q, e.dy * kTileGrid) + 1;
          if (t < w.tx0) t = w.tx0;
          if (t > w.tx1) continue;
          s.backdrop[size_t((r - w.ty0) * bw + (int(t) - w.tx0))] += e.dir;
        }
      }
    }
    for (int r = 0; r < bh; ++r) {
      int32_t acc = 0;
      for (int c = 0; c < bw; ++c) {
        acc += s.backdrop[size_t(r * bw + c)];
        s.backdrop[size_t(r * bw + c)] = acc;
      }
    }
    checked(s.pairs.size());
    // incidences by path tile, each tile's in segment order (a stable counting sort of the pairs)
    s.first.assign(npt + 1, 0);
    for (size_t pt = 0; pt < npt; ++pt) s.first[pt + 1] = s.first[pt] + s.cnt[pt];
    w.pseg.resize(s.pairs.size());
    if (npt == 1) {  // one path tile: the pairs are already in segment order
      for (size_t k = 0; k < s.pairs.size(); ++k) w.pseg[k] = s.segs[s.pairs[k].second];
    } else {
      std::vector<uint32_t>& at = s.cnt;  // reused as cursors, then restored
      for (size_t pt = 0; pt < npt; ++pt) at[pt] = s.first[pt];
      for (const auto& [pt, si] : s.pairs) w.pseg[at[pt]++] = s.segs[si];
      for (size_t pt = 0; pt < npt; ++pt) at[pt] -= s.first[pt];
    }
    // the path tiles that make entries, row by row
    w.ents.clear();
    w.ent_row.assign(size_t(bh) + 1, 0);
    for (int r = 0; r < bh; ++r) {
      for (int cc = 0; cc < bw; ++cc) {
        const uint32_t pt = uint32_t(r * bw + cc);
        if (s.cnt[pt] > 0 || cover(s.backdrop[pt], w.rule))
          w.ents.push_back({uint32_t(w.tx0 + cc), s.cnt[pt], s.first[pt], s.backdrop[pt]});
      }
      w.ent_row[size_t(r) + 1] = uint32_t(w.ents.size());
    }
  }

  // A tile's list; `s` holds what it refers to.
  Listed list(int ti, int TX, const CpuStep& step, Scratch& s) const {
    const int tx = ti % TX;
    const size_t ty = size_t(ti / TX), first = tile_first[size_t(ti)];
    const size_t end = tx + 1 < TX ? tile_first[size_t(ti) + 1] : band_total[ty];
    Listed out{{band_ents[ty].data() + first, end - first}};
    uint32_t edged = 0;
    bool sampled = false;
    if (!step.groups_.groups.empty()) {
      s.fold.run(out.entries, step.groups_, step.paints_);
      if (!s.fold.plain) {
        out.fold = &s.fold, out.groups = &step.groups_;
        for (size_t j = 0; j < s.fold.steps.size(); ++j) {
          const auto& st = s.fold.steps[j];
          edged += st.kind == Fold::Draw && (st.clip >= 0 || out.entries[st.at].edged);
          if (!nonlinear || st.kind == Fold::Begin) continue;
          const uint32_t at = out.word(j) & (st.kind == Fold::Draw ? kIndexMask : kEndMask);
          sampled |= st.kind == Fold::Mask ? step.groups_.groups[st.at].mask == MaskKind::Luminance
                                           : !linear_blend(st.kind == Fold::Draw ? step.paints_[at].blend() : step.groups_.ends[at].blend);
        }
      } else {
        s.kept.clear();
        for (const auto& st : s.fold.steps) s.kept.push_back(out.entries[st.at]);
        out.entries = s.kept;
      }
    }
    if (!out.fold) {
      for (size_t i = out.entries.size(); i-- > 0;)
        if (!out.entries[i].edged && out.entries[i].opaque) {
          out.entries = out.entries.subspan(i);
          break;
        }
      for (const auto& e : out.entries) {
        edged += e.edged;
        if (nonlinear) sampled |= !linear_blend(step.paints_[e.draw].blend());
      }
    }
    if (sampled) out.flags |= kSampled;
    if (edged >= (sampled ? 1u : 2u)) out.flags |= kHasComplex;
    return out;
  }

  void size_empty_keys(int TX, int TY) {
    if (empty_tx == TX && empty_keys.size() == size_t(TX) * size_t(TY)) return;
    empty_keys.clear();
    empty_keys.reserve(size_t(TX) * size_t(TY));
    for (int ty = 0; ty < TY; ++ty)
      for (int tx = 0; tx < TX; ++tx) empty_keys.push_back(tile_seed(Key{}, uint32_t(tx), uint32_t(ty), 0));
    empty_tx = TX;
  }

  static Key tile_key(const Key& seed, int tx, int ty, const Listed& list) {
    Key key = tile_seed(seed, uint32_t(tx), uint32_t(ty), list.size());
    if (list.flags & kSampled) key_sampled(key);
    const auto segments = [&](uint32_t rank, const Entry& e) {
      for (const auto& g : std::span(e.seg, e.cnt)) key_segment(key, rank, g.x0, g.y0, g.x1, g.y1);
    };
    if (!list.fold) {
      for (uint32_t rank = 0; rank < list.entries.size(); ++rank) {
        const auto& e = list.entries[rank];
        key_entry(key, rank, e.rule, e.K0, e.edged, !e.edged && e.opaque, e.cnt);
        segments(rank, e);
      }
      return key;
    }
    const Fold& fold = *list.fold;
    for (uint32_t c = 0; c < fold.clips.size(); ++c) {
      const Entry& e = list.entries[fold.clips[c].at];
      key_clip(key, c, uint32_t(fold.clips[c].parent + 1), e.rule, e.K0, e.cnt);
      segments(kClipRank + c, e);
    }
    for (uint32_t rank = 0; rank < fold.steps.size(); ++rank) {
      const auto& st = fold.steps[rank];
      if (st.kind != Fold::Draw || st.clip >= 0) key_step(key, rank, st.kind, uint32_t(st.clip + 1));
      if (st.kind != Fold::Draw) continue;
      const Entry& e = list.entries[st.at];
      key_entry(key, rank, e.rule, e.K0, e.edged, !e.edged && e.opaque && st.clip < 0 && !st.taken, e.cnt);
      segments(rank, e);
    }
    return key;
  }

  // The steps of a tile's coverage are inlined where tiles without groups are drawn: as calls they cost it 5%.
  // One entry's edges in the tile, its K, corr vertices, row edges and touch bitmaps, behind the others'.
  [[gnu::always_inline]] void gather(const Entry& entry, int64_t L, int64_t top, int hrows, uint16_t colmask, Scratch& s) const {
    EE ee{};
    ee.rule = entry.rule;
    ee.e0 = uint32_t(s.edges.size());
    ee.v0 = uint32_t(s.cv.size());
    int64_t K = entry.K0;
    for (const auto& seg : std::span(entry.seg, entry.cnt)) {
      const Edge e = edge_of(seg);
      if (in_rows(e, top) && right_of(e, L, top)) K -= e.dir;
      if (e.sx < L && e.sy > top) s.cv.push_back({e.sy, -1});
      if (e.ex < L && e.ey > top) s.cv.push_back({e.ey, +1});
      s.edges.push_back(e);
    }
    ee.K = K;
    ee.e1 = checked(s.edges.size());
    ee.v1 = checked(s.cv.size());
    // row edges, placed by row directly: per row a capacity from the edges' row spans, then the edges in order
    uint32_t cap[16] = {};

    s.rr.resize(ee.e1 - ee.e0);
    for (uint32_t ei = ee.e0; ei < ee.e1; ++ei) {
      const Edge& e = s.edges[ei];
      const int rlo = int(std::max<int64_t>(cdiv(e.yt - top, kGrid) - 1, 0));
      const int rhi = int(std::min<int64_t>(fdiv(e.yt + e.dy - top, kGrid), 15));
      s.rr[ei - ee.e0] = {int8_t(rlo), int8_t(rhi)};
      for (int r = rlo; r <= rhi; ++r) ++cap[r];
    }
    uint32_t tb[16] = {};
    {
      uint32_t a = uint32_t(s.re.size());
      for (int r = 0; r < 16; ++r) ee.rowoff[r] = ee.rowend[r] = a, a = checked(size_t(a) + cap[r]);
      s.re.resize(a);
    }
    for (uint32_t ei = ee.e0; ei < ee.e1; ++ei) {
      const Edge& e = s.edges[ei];
      const auto [rlo, rhi] = s.rr[ei - ee.e0];
      if (rlo > rhi) continue;
      const int64_t x0 = e.xt - L, y0 = e.yt - top, y1 = y0 + e.dy;
      // An edge's places along the lines that it crosses differ by one step, so one of many rows needs no division in each.
      const bool many = e.dy != 0 && rhi - rlo > 2;
      const int64_t D = int64_t(kGrid) * (e.dy == 0 ? 1 : e.dy), run = int64_t(kGrid) * e.dx;
      const double inv = 1.0 / double(D);
      const auto cross = [&](int64_t P) {
        const int64_t q = fdivr(P, D, inv);
        return Place{q, P - q * D};
      };
      const auto end_at = [](int64_t x) { return Place{x >> kGridBits, x & (kGrid - 1)}; };
      const Place end = end_at(x0 + e.dx);
      Place at = end_at(x0), centre{}, step{};  // at the row's top, or where it begins; and on its centre line
      if (const int64_t first = int64_t(rlo) * kGrid - y0; e.dy != 0 && first > 0) at = cross(x0 * e.dy + first * e.dx);
      const auto on_centre = [&](int r) { return cross((x0 - kHalf) * e.dy + (int64_t(r) * kGrid + kHalf - y0) * e.dx); };
      if (many) step = cross(run), centre = on_centre(rlo);
      for (int r = rlo; r <= rhi; ++r) {
        const int64_t Yp0 = int64_t(r) * kGrid, Yp1 = Yp0 + kGrid;
        Place to = end;  // at the row's bottom, or where it ends
        if (Yp1 < y1) {
          if (many && Yp0 > y0) to = at, to.next(step, D);
          else to = cross(x0 * e.dy + (Yp1 - y0) * e.dx);
        }
        const Place &lo = e.dx < 0 ? to : at, &hi = e.dx < 0 ? at : to;
        RE& re = s.re[ee.rowend[r]++];
        re.e = ei;
        re.clo = int16_t(std::clamp<int64_t>(lo.whole - (lo.rest == 0), -1, 16));
        re.chi = int16_t(std::clamp<int64_t>(hi.whole, -1, 16));
        if (e.dy != 0) at = to;  // one along the row's border lies in both rows, all of it
        {
          const int ca = std::max<int>(re.clo, 0), cb = std::min<int>(re.chi, 15);
          if (ca <= cb) tb[r] |= ((1u << (cb - ca + 1)) - 1) << ca;
        }
        re.ka = 0, re.kb = -1, re.cc = 17;
        if (e.dir != 0) {
          re.ka = lane_ge[std::clamp<int64_t>(y0 - Yp0, 0, kGrid + 1)];
          re.kb = int8_t(lane_ge[std::clamp<int64_t>(y1 - Yp0, 0, kGrid + 1)] - 1);
          if (y0 <= Yp0 + kHalf && Yp0 + kHalf < y1) re.cc = int8_t(std::clamp<int64_t>((many ? centre : on_centre(r)).whole + 1, 0, 16));
          if (many) centre.next(step, D);
        }
      }
    }
    for (int r = 0; r < 16; ++r) {
      uint32_t t = tb[r];
      ee.touch[r] = uint16_t(r < hrows ? (t & colmask) : 0);
    }
    s.ee.push_back(ee);
  }

  // The winding at each row's centre line left of the tile: K and the corr vertices at or above it, by prefix.
  [[gnu::always_inline]] static std::array<int64_t, 16> centre_lines(const EE& ee, int64_t top, const Scratch& s) {
    std::array<int64_t, 16> out;
    int32_t dk[17] = {};
    for (uint32_t v = ee.v0; v < ee.v1; ++v)
      dk[std::clamp<int64_t>(cdiv(s.cv[v].y - top - kHalf, kGrid), 0, 16)] += s.cv[v].sign;
    int64_t a = ee.K;
    for (size_t r = 0; r < 16; ++r) a += dk[r], out[r] = a;
    return out;
  }
  // The pixels of a row whose centres are covered: constant between the columns where an edge crosses the centre line.
  [[gnu::always_inline]] static uint32_t covered(const EE& ee, int r, int64_t wv, const Scratch& s) {
    int32_t delta[18];
    uint32_t dm = 0;
    for (const RE *p = s.re.data() + ee.rowoff[r], *end = s.re.data() + ee.rowend[r]; p < end; ++p)
      if (p->cc <= 16) {
        const int c = p->cc;
        if (!((dm >> c) & 1)) delta[c] = 0, dm |= 1u << c;
        delta[c] += s.edges[p->e].dir;
      }
    uint32_t out = 0;
    int c0 = 0;
    while (true) {
      const int c1 = dm ? std::countr_zero(dm) : 16;
      if (c1 > c0 && cover(wv, ee.rule)) out |= ((1u << std::min(c1, 16)) - 1) & ~((1u << c0) - 1);
      if (!dm || c1 >= 16) return out;
      wv += delta[c1];
      dm &= dm - 1;
      c0 = c1;
    }
  }

  // A tile's pixels by how many of its layers touch each. `touch`: a layer's rows.
  [[gnu::always_inline]] static void count(size_t layers, auto&& touch, const uint16_t* cx, TileCounts& counts) {
    uint32_t simple = 0, complex = 0;
    for (int r = 0; r < 16; r += 2) {
      const auto two = [&](const uint16_t* rows) { return uint32_t(rows[r]) | uint32_t(rows[r + 1]) << 16; };
      const uint32_t c = two(cx);
      complex += uint32_t(std::popcount(c));
      PixelCounts at;
      for (size_t k = 0; k < layers; ++k) {
        const uint32_t t = two(touch(k));
        simple += uint32_t(std::popcount(t & ~c));
        if (t & c) at.add(t & c), counts.masks += uint32_t(std::popcount(t & c));
      }
      if (c) counts.deepest = std::max(counts.deepest, at.greatest());
    }
    counts.simple = simple, counts.complex = complex;
  }
  // The head of a record, up to its table.
  static void head(const Listed& list, const uint16_t* cx, std::vector<uint32_t>& words) {
    const uint32_t n = list.size();
    words.push_back(n);
    words.push_back(list.flags);
    if (list.flags & kHasComplex)
      for (int r = 0; r < 16; r += 2) words.push_back(cx[r] | (uint32_t(cx[r + 1]) << 16));
    for (uint32_t j = 0; j < n; ++j) words.push_back(list.word(j));
  }

  void coverage(int ti, int TX, int W, int H, const Listed& list, Scratch& s, Index& index, TileCounts& counts) {
    const int tx = ti % TX, ty = ti / TX;
    const int64_t L = int64_t(tx) * kTileGrid, top = int64_t(ty) * kTileGrid;
    // the in-frame pixels of the tile, per row
    const int wcols = std::min(kTile, W - tx * kTile), hrows = std::min(kTile, H - ty * kTile);
    const uint16_t colmask = uint16_t((1u << wcols) - 1);
    // gather the edged entries: their edges, K, corr vertices, row edges, touch bitmaps
    s.edges.clear();
    s.cv.clear();
    s.re.clear();
    s.ee.clear();
    if (list.fold) return grouped_coverage(list, L, top, hrows, colmask, s, index, counts);
    for (const auto& entry : list.entries)
      if (entry.edged) gather(entry, L, top, hrows, colmask, s);
    // complex pixels: two or more edged entries touch them, or one in a tile that wants samples
    uint16_t twice[16] = {};
    {
      uint16_t once[16] = {};
      for (const EE& ee : s.ee)
        for (int r = 0; r < 16; ++r) {
          twice[r] |= once[r] & ee.touch[r];
          once[r] |= ee.touch[r];
        }
      if (list.flags & kSampled) std::ranges::copy(once, twice);
    }

    counts = {list.size(), !s.ee.empty(), 0, 0, 1, false, 0, 0};
    count(s.ee.size(), [&](size_t k) { return s.ee[k].touch; }, twice, counts);

    // Append in X2 order. Table entries are indices, not pointers:
    // vector growth cannot invalidate them. No separate raw payload pass.
    auto& words = s.region;
    const size_t start = words.size();
    index.offset = checked(start);
    head(list, twice, words);
    size_t tab = words.size();
    words.resize(checked(tab + s.ee.size() * 8));
    for (const EE& ee : s.ee) {
      size_t chunk = 0;
      const std::array<int64_t, 16> base = centre_lines(ee, top, s);
      for (int r = 0; r < 16; ++r) {
        if ((r & 1) == 0) {
          chunk = words.size();
          words.resize(chunk + 2);
        }
        const int64_t Yp0 = top + int64_t(r) * kGrid, Yp1 = Yp0 + kGrid;
        const RE* rb = s.re.data() + ee.rowoff[r];
        const RE* rendp = s.re.data() + ee.rowend[r];
        const uint16_t untouched = r < hrows ? uint16_t(~ee.touch[r] & colmask) : 0;
        uint32_t row = uint32_t(ee.touch[r]) << 16;
        if (untouched) {
          row |= covered(ee, r, base[size_t(r)], s) & untouched;
        }
        words[chunk + (r & 1)] = row;
        if (ee.touch[r]) row_records(ee, ee.touch[r], L, Yp0, Yp1, rb, rendp, twice[r], s, words);
        if (r & 1) {
          if (words[chunk] | row) words[tab] = checked(chunk - start);
          else words.resize(chunk);
          ++tab;
        }
      }
    }
    index.length = checked(words.size() - start);
  }

  // The same for a tile where groups are left. A draw touches a pixel where its own edge or one of its clips' does, and
  // neither it nor a clip is uniformly absent there.
  [[gnu::noinline]] void grouped_coverage(const Listed& list, int64_t L, int64_t top, int hrows, uint16_t colmask, Scratch& s, Index& index,
                        TileCounts& counts) const {
    const Fold& fold = *list.fold;
    s.layers.clear();
    for (const auto& clip : fold.clips) {
      gather(list.entries[clip.at], L, top, hrows, colmask, s);
      EE& ee = s.ee.back();
      // Along pixel borders it takes or leaves whole pixels, and touches none.
      const auto trims = [](const Edge& e) {
        return (e.dx == 0 && e.xt % kGrid == 0) || (e.dy == 0 && e.yt % kGrid == 0);
      };
      if (std::all_of(s.edges.begin() + ee.e0, s.edges.begin() + ee.e1, trims)) std::ranges::fill(ee.touch, uint16_t(0));
    }
    for (uint32_t j = 0; j < fold.steps.size(); ++j) {
      const auto& st = fold.steps[j];
      if (st.kind != Fold::Draw) continue;
      const Entry& e = list.entries[st.at];
      if (!e.edged && st.clip < 0) continue;
      s.layers.push_back({j, e.edged ? int32_t(s.ee.size()) : -1, st.clip, {}, {}, {}});
      if (e.edged) gather(e, L, top, hrows, colmask, s);
    }
    s.sources.assign(s.ee.size(), {});
    for (size_t k = 0; k < s.ee.size(); ++k) {
      const auto base = centre_lines(s.ee[k], top, s);
      for (int r = 0; r < hrows; ++r)
        s.sources[k].full[r] = uint16_t(covered(s.ee[k], r, base[size_t(r)], s) & ~s.ee[k].touch[r] & colmask);
    }
    const auto each = [&](const Layer& l, auto&& f) {
      if (l.own >= 0) f(size_t(l.own));
      for (int32_t c = l.clip; c >= 0; c = fold.clips[size_t(c)].parent) f(size_t(c));
    };
    uint16_t cx[16] = {}, once[16] = {};
    for (Layer& l : s.layers)
      for (int r = 0; r < hrows; ++r) {
        uint16_t there = colmask, any = 0, more = 0;
        each(l, [&](size_t k) {
          const uint16_t t = s.ee[k].touch[r];
          there &= t | s.sources[k].full[r], more |= any & t, any |= t;
        });
        l.full[r] = there & ~any, l.one[r] = there & any & ~more, l.many[r] = there & more;
        cx[r] |= once[r] & there & any, once[r] |= there & any;
      }
    if (list.flags & kSampled) std::ranges::copy(once, cx);
    // What each source has to give, once for all that take it: a clip's row serves every draw under it.
    for (const Layer& l : s.layers)
      for (int r = 0; r < hrows; ++r)
        each(l, [&](size_t k) {
          const uint16_t t = s.ee[k].touch[r];
          s.sources[k].area[r] |= t & l.one[r] & ~cx[r];
          s.sources[k].mask[r] |= t & (l.many[r] | (l.one[r] & cx[r]));
        });
    s.payload.clear();
    for (size_t k = 0; k < s.ee.size(); ++k) {
      const EE& ee = s.ee[k];
      Source& from = s.sources[k];
      for (int r = 0; r < hrows; ++r) {
        from.row[r] = uint32_t(s.payload.size());
        const uint16_t T = from.area[r] | from.mask[r];
        const int64_t Yp0 = top + int64_t(r) * kGrid;
        if (T)
          row_records(ee, T, L, Yp0, Yp0 + kGrid, s.re.data() + ee.rowoff[r], s.re.data() + ee.rowend[r], from.mask[r], s,
                      s.payload);
      }
    }

    counts = {list.size(), !s.layers.empty(), 0, 0, std::min(fold.levels, TileCounts::kLevels), true, 0, 0};
    uint16_t both[16];
    count(s.layers.size(), [&](size_t k) {
      for (int r = 0; r < 16; ++r) both[r] = s.layers[k].one[r] | s.layers[k].many[r];
      return both;
    }, cx, counts);

    auto& words = s.region;
    const size_t start = words.size();
    index.offset = checked(start);
    head(list, cx, words);
    size_t tab = words.size();
    words.resize(checked(tab + s.layers.size() * 8));
    for (const Layer& l : s.layers)
      for (int r = 0; r < 16; r += 2, ++tab) {
        const auto touched = [&](int q) { return uint16_t(l.one[q] | l.many[q]); };
        const uint32_t a = l.full[r] | uint32_t(touched(r)) << 16, b = l.full[r + 1] | uint32_t(touched(r + 1)) << 16;
        if (!(a | b)) continue;
        words[tab] = checked(words.size() - start);
        words.insert(words.end(), {a, b});
        for (int q = r; q < r + 2; ++q) {
          const uint16_t t = touched(q);
          if (!t) continue;
          if (l.clip < 0) {  // its own edges alone, and nobody else's: the source's row as it is
            const uint32_t* row = s.payload.data() + s.sources[size_t(l.own)].row[q];
            words.insert(words.end(), row, row + std::popcount(t) + std::popcount(uint32_t(t & cx[q])));
            continue;
          }
          for (uint32_t left = t; left; left &= left - 1) {
            const int c = std::countr_zero(left);
            const bool complex = (cx[q] >> c) & 1;
            if (!complex && ((l.one[q] >> c) & 1)) {
              each(l, [&](size_t k) {
                if ((s.ee[k].touch[q] >> c) & 1) words.push_back(s.sources[k].at(s.payload.data(), q, c, nullptr));
              });
              continue;
            }
            uint64_t mask = ~0ull;
            each(l, [&](size_t k) {
              if (!((s.ee[k].touch[q] >> c) & 1)) return;
              uint32_t high;
              const uint32_t low = s.sources[k].at(s.payload.data(), q, c, &high);
              mask &= low | uint64_t(high) << 32;
            });
            append_mask(words, complex, mask);
          }
        }
      }
    index.length = checked(words.size() - start);
  }

  // The chain test (the model's): the draw's edges meeting the pixel form one open chain, linked end to start, joints
  // in the closed pixel, no fold back, monotone in x or in y; at most kMaxShortcut of them.
  static bool chain(const Edge* const* in, int nn, int64_t Xp0, int64_t Xp1, int64_t Yp0, int64_t Yp1) {
    if (nn < 2) return true;
    bool analytic = true;
    int next[kMaxShortcut], prevc[kMaxShortcut] = {};
    for (int a = 0; a < nn && analytic; ++a) {
      next[a] = -1;
      for (int b = 0; b < nn; ++b)
        if (b != a && in[b]->sx == in[a]->ex && in[b]->sy == in[a]->ey) {
          if (next[a] >= 0) analytic = false;
          next[a] = b;
        }
      if (next[a] >= 0) ++prevc[next[a]];
    }
    int heads = 0, head = 0;
    for (int a = 0; a < nn && analytic; ++a) {
      if (prevc[a] > 1) analytic = false;
      if (prevc[a] == 0) ++heads, head = a;
    }
    if (analytic && heads > 1) analytic = false;
    int order[kMaxShortcut], len = 0;
    if (analytic) {
      int a = heads == 1 ? head : 0;
      for (int k = 0; k < nn && a >= 0; ++k) {
        order[len++] = a;
        a = next[a];
        if (a == order[0]) break;
      }
      if (len != nn) analytic = false;
    }
    const bool closed = analytic && heads == 0;
    for (int k = 0; analytic && k + (closed ? 0 : 1) < nn; ++k) {
      const Edge& a = *in[size_t(order[k])];
      const Edge& b = *in[size_t(order[(k + 1) % nn])];
      if (a.ex < Xp0 || a.ex > Xp1 || a.ey < Yp0 || a.ey > Yp1) analytic = false;
      int64_t ux = a.ex - a.sx, uy = a.ey - a.sy, vx = b.ex - b.sx, vy = b.ey - b.sy;
      if (ux * vy - uy * vx == 0 && ux * vx + uy * vy < 0) analytic = false;
    }
    if (analytic && closed) analytic = false;
    bool xp = true, xn = true, yp = true, yn = true;
    for (int k = 0; analytic && k < nn; ++k) {
      const Edge& a = *in[size_t(k)];
      xp = xp && a.ex >= a.sx, xn = xn && a.ex <= a.sx, yp = yp && a.ey >= a.sy, yn = yn && a.ey <= a.sy;
    }
    if (analytic && !(xp || xn || yp || yn)) analytic = false;
    return analytic;
  }

  [[gnu::always_inline]] void append_mask(std::vector<uint32_t>& rec, bool cx, uint64_t M) const {
    if (cx) {
      rec.push_back(uint32_t(M));
      rec.push_back(uint32_t(M >> 32));
    } else {
      unsigned bits = 0;
      for (int j = 0; j < 4; ++j) bits |= unsigned((M >> pos[j]) & 1) << j;
      rec.push_back((uint32_t(std::popcount(M)) * uint32_t(65536 / kLanes)) | (bits << 17));
    }
  }

  // The records of one edged entry's touched pixels in one pixel row, in column order.
  // The winding at a sample is K, the corr vertices at or above its row, the edges wholly left of its pixel over its
  // row (column > chi), and the side tests of the edges meeting its pixel (clo <= column <= chi); an edge right of
  // the pixel (column < clo) adds nothing. The winding integral over the pixel likewise: K, the corr vertices' areas,
  // the wholly-left edges' integer parts and the meeting edges' float parts, each rounded alone; integer sums, so the
  // order is free. The wholly-left parts are swept along the row as events at column chi + 1.
  // The side test f = (X - xt) dy - (Y - yt) dx splits as F (per edge and pixel, int64) + G_k (per sample:
  // sx_k dy - sy_k dx, |G_k| < 2^31 when |dx|, |dy| < 2^20), so a sample's test is an int32 comparison unless |F|
  // decides it alone.
  // `T`: the pixels wanted; `cxrow`: those of them wanted as samples.
  [[gnu::always_inline]] void row_records(const EE& ee, uint16_t T, int64_t L, int64_t Yp0, int64_t Yp1, const RE* rb,
                   const RE* rend, uint16_t cxrow, Scratch& s, std::vector<uint32_t>& rec) const {
    const int lastc = 31 - std::countl_zero(uint32_t(T));
    // per row: the four 3D lanes' bases and the area base (K and the corr vertices), which samples alone don't read
    int32_t w4[4];
    int64_t Abase = ee.K * 65536;
    for (int j = 0; j < 4; ++j) w4[j] = int32_t(ee.K);
    if (T & ~cxrow) for (uint32_t q = ee.v0; q < ee.v1; ++q) {
      const CV& v = s.cv[q];
      Abase += v.sign * std::clamp<int64_t>(Yp1 - v.y, 0, kGrid) * kAreaUnit;
      for (int j = 0; j < 4; ++j)
        if (v.y <= Yp0 + syq[pos[j]]) w4[j] += v.sign;
    }
    if (rend - rb <= 12) return row_direct(ee, T, cxrow, L, Yp0, Yp1, rb, rend, s, rec, w4, Abase);
    // events: the edges (dir != 0) that become wholly left at column chi + 1 (0..15)
    std::vector<const RE*>& ev = s.ev;
    uint32_t start[18] = {};
    for (const RE* p = rb; p < rend; ++p)
      if (s.edges[p->e].dir != 0 && p->chi + 1 <= lastc) ++start[std::max(p->chi + 1, 0) + 1];
    for (int b = 0; b < 17; ++b) start[b + 1] += start[b];
    ev.resize(start[17]);
    {
      uint32_t at[17];
      for (int b = 0; b < 17; ++b) at[b] = start[b];
      for (const RE* p = rb; p < rend; ++p)
        if (s.edges[p->e].dir != 0 && p->chi + 1 <= lastc) ev[at[std::max(p->chi + 1, 0)]++] = p;
    }
    std::optional<Windings> left;  // K, the corr vertices and the events so far
    int64_t Aleft = 0;
    // the edges meeting some pixel of the row, by first column (clo clamped to 0), for the active list
    uint32_t astart[18] = {};
    for (const RE* p = rb; p < rend; ++p)
      if (p->chi >= 0 && p->clo <= lastc) ++astart[std::max<int>(p->clo, 0) + 1];
    for (int b = 0; b < 17; ++b) astart[b + 1] += astart[b];
    s.act_src.resize(astart[17]);
    {
      uint32_t at[17];
      for (int b = 0; b < 17; ++b) at[b] = astart[b];
      for (const RE* p = rb; p < rend; ++p)
        if (p->chi >= 0 && p->clo <= lastc) s.act_src[at[std::max<int>(p->clo, 0)]++] = p;
    }
    std::vector<const RE*>& act = s.act;
    act.clear();
    for (int c = 0; c <= lastc; ++c) {
      // the events at column c
      for (uint32_t k = start[c]; k < start[c + 1]; ++k) {
        const RE& p = *ev[k];
        const Edge& e = s.edges[p.e];
        const int64_t ya = std::max(e.yt, Yp0), yb = std::min(e.yt + e.dy, Yp1);
        if (ya < yb) Aleft += e.dir * (yb - ya) * kAreaUnit;
        for (int j = 0; j < 4; ++j)
          if (pos[j] >= p.ka && pos[j] <= p.kb) w4[j] += e.dir;
        if (left && p.ka <= p.kb) left->add(lanes_of(p), e.dir);
      }
      // the edges meeting the pixel: the active list, kept along the row (added at clo, wanted or not, dropped after chi)
      for (uint32_t k = astart[c]; k < astart[c + 1]; ++k) act.push_back(s.act_src[k]);
      if (!((T >> c) & 1)) continue;
      const int64_t Xp0 = L + int64_t(c) * kGrid, Xp1 = Xp0 + kGrid;
      {
        size_t m = 0;
        for (size_t k = 0; k < act.size(); ++k)
          if (act[k]->chi >= c) act[m++] = act[k];
        act.resize(m);
      }
      const int nt = int(act.size());
      const bool cx = (cxrow >> c) & 1;
      bool an = false;
      if (!cx && nt <= kMaxShortcut) {
        const Edge* in[kMaxShortcut];
        for (int k = 0; k < nt; ++k) in[k] = &s.edges[act[k]->e];
        an = chain(in, nt, Xp0, Xp1, Yp0, Yp1);
      }
      if (an) {
        int64_t A = Abase + Aleft;
        int32_t wj[4] = {w4[0], w4[1], w4[2], w4[3]};
        for (int k = 0; k < nt; ++k) {
          const RE& p = *act[k];
          const Edge& e = s.edges[p.e];
          if (e.dir == 0) continue;
          for (int j = 0; j < 4; ++j)
            if (pos[j] >= p.ka && pos[j] <= p.kb && right_of(e, Xp0 + sxq[pos[j]], Yp0 + syq[pos[j]])) wj[j] += e.dir;
          A += e.dir * area_part(e, Xp0, Xp1, Yp0, Yp1);
        }
        unsigned bits = 0;
        for (int j = 0; j < 4; ++j)
          if (cover(wj[j], ee.rule)) bits |= 1u << j;
        rec.push_back(cov_of(A, ee.rule) | (bits << 17));
        continue;
      }
      // a mask: the lanes
      if (!left) {
        left = windings(ee, Yp0, size_t(rend - rb), s);
        for (uint32_t k = 0; k < start[c + 1]; ++k)  // the events up to this column
          if (const RE& p = *ev[k]; p.ka <= p.kb) left->add(lanes_of(p), s.edges[p.e].dir);
      }
      Windings here = *left;
      for (const RE* p : act) {
        const Edge& e = s.edges[p->e];
        if (e.dir == 0 || p->ka > p->kb) continue;
        uint64_t right[16];
        sides(e, *p, 1u << c, L, Yp0, right);
        here.add(right[c] & lanes_of(*p), e.dir);
      }
      append_mask(rec, cx, here.covered(ee.rule));
    }
  }

  static uint64_t lanes_of(const RE& p) { return (~0ull << p.ka) & (~0ull >> (63 - p.kb)); }  // where any: ka <= kb
  // The 64 lanes' windings before the row's edges, of which `edges` may come: K, and each corner vertex's sign on the lanes
  // from its first sample row on (the vertex's lane_ge; 64: none).
  Windings windings(const EE& ee, int64_t Yp0, size_t edges, const Scratch& s) const {
    Windings out(ee.K, size_t(ee.v1 - ee.v0) + edges);
    for (uint32_t v = ee.v0; v < ee.v1; ++v) {
      const int k = lane_ge[std::clamp<int64_t>(s.cv[v].y - Yp0, 0, kGrid + 1)];
      if (k < kLanes) out.add(~0ull << k, s.cv[v].sign);
    }
    return out;
  }

  // A short row: per pixel, every edge of the row once (wholly left: its integer area and its lanes; meeting the
  // pixel: tested; right of it: nothing).
  [[gnu::always_inline]] void row_direct(const EE& ee, uint16_t T, uint16_t cxrow, int64_t L, int64_t Yp0, int64_t Yp1,
                  const RE* rb, const RE* rend, Scratch& s, std::vector<uint32_t>& rec, const int32_t* w4,
                  int64_t Abase) const {
    std::optional<Windings> left;  // K, the corr vertices and the edges wholly left of the pixel
    uint16_t left_in = 0;          // those edges (bit i: rb[i]) already
    // By edge and column, the samples right of the edge: an edge's for all pixels that want samples at once, for its slope's
    // products are the same in all of them.
    uint64_t right[12][16];
    uint16_t have[12] = {};
    // per column, the row edges meeting it (bit i: rb[i]), so a pixel gathers them in row order without a scan
    uint16_t cm[16] = {};
    for (int i = 0; i < int(rend - rb); ++i)
      for (int c = std::max<int>(rb[i].clo, 0), ce = std::min<int>(rb[i].chi, 15); c <= ce; ++c) cm[c] |= uint16_t(1u << i);
    uint16_t t = T;
    while (t) {
      const int c = std::countr_zero(t);
      t &= uint16_t(t - 1);
      const int64_t Xp0 = L + int64_t(c) * kGrid, Xp1 = Xp0 + kGrid;
      const bool cx = (cxrow >> c) & 1;
      bool an = false;
      if (!cx && std::popcount(cm[c]) <= kMaxShortcut) {
        const Edge* in[kMaxShortcut];
        int nt = 0;
        for (uint32_t m = cm[c]; m; m &= m - 1) in[nt++] = &s.edges[rb[std::countr_zero(m)].e];
        an = chain(in, nt, Xp0, Xp1, Yp0, Yp1);
      }
      if (an) {
        int64_t A = Abase;
        int32_t wj[4] = {w4[0], w4[1], w4[2], w4[3]};
        for (const RE* p = rb; p < rend; ++p) {
          const Edge& e = s.edges[p->e];
          if (e.dir == 0 || c < p->clo) continue;
          if (c > p->chi) {
            const int64_t ya = std::max(e.yt, Yp0), yb = std::min(e.yt + e.dy, Yp1);
            if (ya < yb) A += e.dir * (yb - ya) * kAreaUnit;
            for (int j = 0; j < 4; ++j)
              if (pos[j] >= p->ka && pos[j] <= p->kb) wj[j] += e.dir;
            continue;
          }
          for (int j = 0; j < 4; ++j)
            if (pos[j] >= p->ka && pos[j] <= p->kb && right_of(e, Xp0 + sxq[pos[j]], Yp0 + syq[pos[j]])) wj[j] += e.dir;
          A += e.dir * area_part(e, Xp0, Xp1, Yp0, Yp1);
        }
        unsigned bits = 0;
        for (int j = 0; j < 4; ++j)
          if (cover(wj[j], ee.rule)) bits |= 1u << j;
        rec.push_back(cov_of(A, ee.rule) | (bits << 17));
        continue;
      }
      if (!left) left = windings(ee, Yp0, size_t(rend - rb), s);
      // Add each wholly-left edge once as the sweep passes it.
      for (int i = 0; i < int(rend - rb); ++i) {
        const RE& p = rb[i];
        if (((left_in >> i) & 1) || c <= p.chi) continue;
        left_in |= uint16_t(1u << i);
        const Edge& e = s.edges[p.e];
        if (e.dir != 0 && p.ka <= p.kb) left->add(lanes_of(p), e.dir);
      }
      Windings here = *left;
      for (uint32_t m = cm[c]; m; m &= m - 1) {
        const int i = std::countr_zero(m);
        const RE& p = rb[i];
        const Edge& e = s.edges[p.e];
        if (e.dir == 0 || p.ka > p.kb) continue;
        if (!((have[i] >> c) & 1)) {
          const uint32_t those = (((1u << (std::min<int>(p.chi, 15) + 1)) - 1) & ~((1u << c) - 1) & T & cxrow) | 1u << c;
          sides(e, p, those, L, Yp0, right[i]);
          have[i] |= uint16_t(those);
        }
        here.add(right[i][c] & lanes_of(p), e.dir);
      }
      append_mask(rec, cx, here.covered(ee.rule));
    }
  }

  // The samples right of an edge in these pixels of a row, those of the rows that it spans.
  [[gnu::always_inline]] void sides(const Edge& e, const RE& p, uint32_t pixels, int64_t L, int64_t Yp0, uint64_t* right) const {
    int32_t nF[16];
    uint8_t at[16];
    int n = 0;
    const bool small = e.dy < kLaneSpan && e.dx < kLaneSpan && e.dx > -kLaneSpan;
    for (; pixels; pixels &= pixels - 1) {
      const int c = std::countr_zero(pixels);
      const int64_t Xp0 = L + int64_t(c) * kGrid;
      if (!small) {  // the int64 test, lane by lane
        right[c] = 0;
        for (int k = p.ka; k <= p.kb; ++k) right[c] |= uint64_t(right_of(e, Xp0 + sxq[k], Yp0 + syq[k])) << k;
        continue;
      }
      const int64_t F = (Xp0 - e.xt) * e.dy - (Yp0 - e.yt) * e.dx;
      if (F <= -kLaneDecide || F >= kLaneDecide) right[c] = F > 0 ? ~0ull : 0;  // every sample on one side of it
      else nF[n] = int32_t(-F), at[n++] = uint8_t(c);
    }
    if (!n) return;
    uint64_t out[16];
    lk->sides(int32_t(e.dy), int32_t(e.dx), nF, n, p.ka, p.kb, out);
    for (int j = 0; j < n; ++j) right[at[j]] = out[j];
  }

  // One edge's part of a pixel's winding integral (2^16 a pixel; the model's, for an edge meeting the pixel row).
  static int64_t area_part(const Edge& e, int64_t Xp0, int64_t Xp1, int64_t Yp0, int64_t Yp1) {
    const int64_t ya = std::max(e.yt, Yp0), yb = std::min(e.yt + e.dy, Yp1);
    if (ya >= yb) return 0;
    const int64_t na = e.xt * e.dy + (ya - e.yt) * e.dx, nb = e.xt * e.dy + (yb - e.yt) * e.dx;
    const int64_t lo = std::min(na, nb), hi = std::max(na, nb);
    if (hi <= Xp0 * e.dy) return (yb - ya) * kAreaUnit;
    if (lo >= Xp1 * e.dy) return 0;
    const float sl = float(e.dx) / float(e.dy);
    float xa, xb;
    if (ya - e.yt <= e.yt + e.dy - yb) {
      const float x0 = float(e.xt - Xp0);
      xa = x0 + float(ya - e.yt) * sl;
      xb = x0 + float(yb - e.yt) * sl;
    } else {
      const float x1 = float(e.xt + e.dx - Xp0);
      xa = x1 - float(e.yt + e.dy - ya) * sl;
      xb = x1 - float(e.yt + e.dy - yb) * sl;
    }
    const float h = float(yb - ya) * kInvGrid;
    const float v = h * area_right(xa * kInvGrid, xb * kInvGrid, 0.f);
    return int64_t(std::floor(v * 65536.f + 0.5f));
  }

  void build(const scene::OverlayStep& step, int W, int H, const scene::View& view, float tolerance,
             const CpuResources& resources, const CpuReuse::Held* from, CpuReuse::Held* keep, bool check,
             OutlineStore* store, SoftStore* soft, const StepLayers* layers, bool above, CpuStep& out, CpuProfile* profile) {
    Clock::time_point start;
    if (profile) start = Clock::now();
    const float fw = view.frame_size[0];
    if (W <= 0 || H <= 0 || W > kGridLimit || H > kGridLimit ||
        !(tolerance > 0 && tolerance <= curve::kMaxDeviceTolerance) ||
        !(fw > 0 && std::isfinite(fw)) || step.draws.size() > size_t(kIndexMask) + 1)
      throw std::invalid_argument("coverage2d: invalid frame extent, draw index or tolerance");
    const int TX = (W + kTile - 1) / kTile, TY = (H + kTile - 1) / kTile;
    const int WA = (W + 63) / 64 * 64, HA = (H + 3) / 4 * 4;
    const float b = guard_band(WA, HA);
    const Grid grid{{-b, -b, float(WA) + b, float(HA) + b}, {-1, -1, float(WA + 1), float(HA + 1)}};
    const float scale = float(W) / fw;
    const auto aside = aside_of(view, scale);
    std::optional<OutlineStore::Reader> kept;
    if (store || outlines) kept = (store ? store : outlines.get())->read();
    out.width_ = W;
    out.height_ = H;

    if (from && !(from->step->width_ == W && from->step->height_ == H &&
                  std::bit_cast<uint32_t>(from->frame_width) == std::bit_cast<uint32_t>(fw) &&
                  from->tolerance == tolerance && from->middle == view.middle))
      from = nullptr;
    const bool still = from && same_bits(from->header, step.header);
    size_t next = 0;
    if (keep) {
      keep->frame_width = fw;
      keep->middle = view.middle;
      keep->tolerance = tolerance;
      keep->header = step.header;
      keep->draws.reserve(step.draws.size());
    }

    // Groups in the numbers of N1's composed draws.
    std::vector<Group> groups;
    std::vector<uint32_t> shown;  // by draw of the step: those before it
    if (!step.groups.empty()) {
      shown.reserve(step.draws.size() + 1);
      uint32_t n = 0;
      for (const auto* d : step.draws) shown.push_back(n), n += scene::composed_shows(*d, step.header);
      shown.push_back(n);
      const auto at = [&](uint32_t i) {
        if (i >= shown.size()) throw std::invalid_argument("coverage2d: a group past the draws");
        return shown[i];
      };
      for (const auto& g : step.groups) {
        if (g.clipped && (g.first >= step.draws.size() || step.draws[g.first]->stroke))
          throw std::invalid_argument("coverage2d: a group's clip is not a fill");
        groups.push_back({at(g.first), at(g.last), at(g.mask_first), g.mask, g.clipped, g.isolate, uint32_t(g.blend), g.opacity});
      }
    }
    size_t group = 0;
    std::map<ir::Hash, scene::Path32> decoded;
    std::vector<Input> inputs;
    inputs.reserve(step.draws.size());
    for (auto d : step.draws) {
      if (!scene::composed_shows(*d, step.header)) continue;  // N1's composed draw indices
      const auto& ref = d->geometry;
      const scene::Path32* path = ref.path.get();
      bool clip = false;
      for (; group < groups.size() && groups[group].first <= inputs.size(); ++group)
        clip = groups[group].clipped && groups[group].first == inputs.size();
      const bool clear = d->color[3] * d->opacity == 0 && !clip;  // values are checked below
      bool held = false;
      if (keep) {
        auto& now = keep->draws.emplace_back(DrawName(*d), clear, false, nullptr);
        if (!clear && from && (still || d->place != scene::Place::InView))
          if (const auto* was = from->find(now.name, next)) now.again = true, now.kept = was->kept;
        held = now.kept != nullptr;
      }
      const bool whole = whole_pixels(*d);  // its path comes with its paint
      if (clear || whole || (held && !check)) path = nullptr;
      else if (ref.kind == scene::GeometryRef::Kind::Resource) {
        auto [it, inserted] = decoded.try_emplace(ref.hash);
        if (inserted) it->second = resource_path(resources, ref.hash);
        path = &it->second;
      }
      if (!path && !clear && !whole && (!held || check)) throw std::invalid_argument("coverage2d: missing Path32");
      inputs.push_back({d, path});
    }
    const size_t ND = inputs.size();
    out.groups_ = group_table(groups, uint32_t(ND), above);  // checks how many paints there are
    if (draws.size() < ND) draws.resize(ND);
    if (heads.size() < ND) heads.resize(ND);
    out.paints_.resize(ND);
    out.above_ = above;
    out.base_ = step.base ? std::optional(base_colour(*step.base, above)) : std::nullopt;
    std::deque<scene::Path32> wholes;
    std::unique_ptr<SoftStore> own;
    size_t outer = 0, hidden = 0;  // draws before `hidden` lie in a group that lets nothing through
    for (size_t i = 0; i < ND; ++i) {  // few, and they grow a list
      for (; outer < groups.size() && groups[outer].first <= i; ++outer)
        if (groups[outer].opacity == 0) hidden = std::max<size_t>(hidden, groups[outer].last);
      const auto& d = *inputs[i].draw;
      if (d.paint == scene::PaintKind::Solid && !d.edge) continue;
      const auto px = to_pixels(d, step.header, scale, W, H, aside);
      if (!soft && !own) own = std::make_unique<SoftStore>();
      if (i < hidden && scene::needs_pictures(d)) out.paints_[i] = {{}, d.entity, BLEND_PLUS << 4};  // it paints nothing, and no picture is made for it
      else out.paints_[i] = paint_draw(d, px, W, H, resources, soft ? *soft : *own, out.placed_, step.over_scene, layers ? layers->of(d) : nullptr);
      light_paint(out.paints_[i], out.placed_.gradients, d.brightness, above);
      if (!whole_pixels(d)) continue;
      auto& path = wholes.emplace_back();  // whole pixels, so it has no edge that shows
      if (out.paints_[i].whole()) path = whole_path(out.paints_[i].reach(out.placed_));
      inputs[i].path = &path;
    }
    const int grain = ND >= size_t(pool.size()) * 64 ? 8 : 1;
    for (auto& s : scratch) s.entries = s.strokes = s.built = s.held = 0;
    pool.parallel_for(int((ND + grain - 1) / grain), [&](int ch, int tid) {
      const size_t begin = size_t(ch) * grain;
      for (size_t i = begin; i < std::min(ND, begin + grain); ++i) {
        auto& w = draws[i];
        const auto& d = *inputs[i].draw;
        const auto* p = inputs[i].path;
        if (d.paint == scene::PaintKind::Solid && !d.edge) out.paints_[i] = paint_of(d, {}, W, H, out.placed_.gradients), light_paint(out.paints_[i], out.placed_.gradients, d.brightness, above);
        w.visible = false;
        w.opaque = out.paints_[i].opaque();
        auto& s = scratch[tid];
        auto* const mine = keep ? &keep->draws[i] : nullptr;
        const auto take = [&] {
          const Binned& b = *mine->kept;
          w.visible = b.visible, w.ty0 = b.ty0, w.ty1 = b.ty1;
          heads[i] = {b.ents, b.ent_row, b.pseg, b.ty0,
                      uint8_t(!d.stroke && !d.edge && d.fill_rule == schema::FillRule::EvenOdd), w.opaque};
          s.entries += b.ent_count;
        };
        if (mine && mine->kept && !check) {
          ++s.held;
          take();
          continue;
        }
        if (!p) continue;
        // plan_stroke and build_sides check a stroke's path.
        if ((!d.stroke || p->verbs.empty()) && (d.edge || d.geometry.kind == scene::GeometryRef::Kind::Generated)) check_path(*p);
        if (p->verbs.empty()) {
          if (mine && mine->kept && mine->kept->visible) throw std::logic_error("coverage2d: a reused draw differs");
          continue;
        }
        w.rule = !d.stroke && !d.edge && d.fill_rule == schema::FillRule::EvenOdd;
        if (d.stroke) {
          plan_stroke(d, step.header, *p, scale, W, H, tolerance, s.plan, aside);
          ++s.strokes;
          if (kept) {
            const auto got = kept->get(s.plan.key, *p);
            s.built += got.built;
            stroke_geometry(*got.outline, s.plan.to_px, w, grid, TX, TY, tolerance, s);
          } else {
            ++s.built;
            stroke_geometry(build_sides(s.plan.key, *p), s.plan.to_px, w, grid, TX, TY, tolerance, s);
          }
        } else if (whole_pixels(d)) geometry(*p, LastMap{}, w, grid, TX, TY, tolerance, s);
        else geometry(*p, fill_map(d, step.header, scale, W, H, aside), w, grid, TX, TY, tolerance, s);
        if (mine && mine->again) {
          auto made = std::make_shared<const Binned>(w);
          if (!mine->kept) mine->kept = std::move(made);
          else if (!made->same(*mine->kept)) throw std::logic_error("coverage2d: a reused draw differs");
          else ++s.held;
          take();
          continue;
        }
        heads[i] = {w.ents.data(), w.ent_row.data(), w.pseg.data(), w.ty0, uint8_t(w.rule), w.opaque};
        s.entries += w.visible ? w.ents.size() : 0;
      }
    });
    std::deque<PaintTiles> told;
    {
      const Paints of = out.paints();
      size_t g = 0;
      for (size_t i = 0; i < ND; ++i) {
        bool clip = false;
        for (; g < groups.size() && groups[g].first <= i; ++g) clip = clip || (groups[g].first == i && groups[g].clipped);
        if (clip || !draws[i].visible) continue;
        if (soft || own) (soft ? *soft : *own).look(out.paints_[i], out.placed_.pictures);
        if (auto tiles = paint_tiles(out.paints_[i], of, {0, draws[i].ty0, TX, draws[i].ty1 + 1})) heads[i].tiles = &told.emplace_back(std::move(*tiles));
      }
    }
    add_paints(out.groups_, out.paints_);
    nonlinear = std::ranges::any_of(out.paints_, [](const Paint& p) { return !linear_blend(p.blend()); }) ||
                std::ranges::any_of(out.groups_.groups, [](const Group& g) { return g.mask == MaskKind::Luminance || !linear_blend(g.blend); });
    if (profile) {
      profile->geometry_ns = nanos(start);
      profile->strokes = profile->outlines_built = 0;
      for (const auto& s : scratch) profile->strokes += s.strokes, profile->outlines_built += s.built;
      start = Clock::now();
    }
    // per tile row the draws reaching it, in paint order (chunks of draws counted and scattered in parallel); per
    // tile its entries in paint order and its cost (in-list segments), built in parallel by tile row
    size_t entries = 0;
    for (const auto& s : scratch) entries += s.entries;
    // Waking the team four times costs more than listing a small frame.
    const bool wide = entries >= 4096;
    const auto spread = [&](int n, auto&& f) {
      if (wide) return pool.parallel_for(n, f);
      for (int i = 0; i < n; ++i) f(i, 0);
    };
    const int nch = wide ? std::max(1, std::min(int((ND + 255) / 256), pool.size() * 4)) : 1;
    band_cnt.assign(size_t(nch) * size_t(TY), 0);
    spread(nch, [&](int ch, int) {
      const size_t b = ND * size_t(ch) / size_t(nch), e = ND * size_t(ch + 1) / size_t(nch);
      uint32_t* cnt = band_cnt.data() + size_t(ch) * size_t(TY);
      for (size_t i = b; i < e; ++i)
        if (draws[i].visible)
          for (int r = draws[i].ty0; r <= draws[i].ty1; ++r) ++cnt[r];
    });
    band_first.assign(size_t(TY) + 1, 0);
    {
      uint32_t a = 0;
      for (int r = 0; r < TY; ++r) {
        band_first[size_t(r)] = a;
        for (int ch = 0; ch < nch; ++ch) {
          uint32_t& x = band_cnt[size_t(ch) * size_t(TY) + size_t(r)];
          const uint32_t v = x;
          x = a;  // the chunk's cursor in band r
          a = checked(size_t(a) + v);
        }
      }
      band_first[size_t(TY)] = a;
      band_draws.resize(a);
    }
    spread(nch, [&](int ch, int) {
      const size_t b = ND * size_t(ch) / size_t(nch), e = ND * size_t(ch + 1) / size_t(nch);
      uint32_t* at = band_cnt.data() + size_t(ch) * size_t(TY);
      for (size_t i = b; i < e; ++i)
        if (draws[i].visible)
          for (int r = draws[i].ty0; r <= draws[i].ty1; ++r) band_draws[at[r]++] = uint32_t(i);
    });
    const size_t NT = size_t(TX) * size_t(TY);
    // per tile row, in one pass of its own: its tiles' entries counted, placed (band-local offsets) and costed
    tile_first.resize(NT + 1);
    tile_cost.resize(NT);
    band_total.assign(size_t(TY), 0);
    if (band_ents.size() < size_t(TY)) band_ents.resize(size_t(TY));
    if (band_busy.size() < size_t(TY)) band_busy.resize(size_t(TY));
    if (band_at.size() < size_t(TY)) band_at.resize(size_t(TY));
    band_hist.resize(size_t(TY) * 34);
    spread(TY, [&](int r, int) {
      band_busy[size_t(r)].clear();
      std::fill_n(band_hist.data() + size_t(r) * 34, 34, 0u);
      if (band_first[size_t(r)] == band_first[size_t(r) + 1]) return;  // nothing reads its tiles
      uint32_t* first = tile_first.data() + size_t(r) * size_t(TX);
      std::fill(first, first + TX, 0u);
      for (uint32_t k = band_first[size_t(r)]; k < band_first[size_t(r) + 1]; ++k) {
        const DrawHead& h = heads[band_draws[k]];
        const uint32_t* er = h.ent_row + (r - h.ty0);
        for (uint32_t q = er[0]; q < er[1]; ++q) first[h.ents[q].col] += h.in(int(h.ents[q].col), r) != InTile::Nothing;
      }
      uint32_t a = 0;
      for (int cc = 0; cc < TX; ++cc) {
        const uint32_t v = first[cc];
        first[cc] = a;
        a = checked(size_t(a) + v);
      }
      std::vector<Entry>& be = band_ents[size_t(r)];
      be.resize(a);
      std::vector<uint32_t>& at = band_at[size_t(r)];
      at.assign(first, first + TX);
      uint32_t* cost = tile_cost.data() + size_t(r) * size_t(TX);
      std::fill(cost, cost + TX, 0u);
      for (uint32_t k = band_first[size_t(r)]; k < band_first[size_t(r) + 1]; ++k) {
        const uint32_t di = band_draws[k];
        const DrawHead& h = heads[di];
        const uint32_t* er = h.ent_row + (r - h.ty0);
        for (uint32_t q = er[0]; q < er[1]; ++q) {
          const DrawW::Ent& en = h.ents[q];
          const InTile is = h.in(int(en.col), r);
          if (is == InTile::Nothing) continue;
          be[at[en.col]++] = {di, en.cnt, h.pseg + en.first, en.bd, h.rule, h.opaque || is == InTile::Whole, en.cnt > 0};
          cost[en.col] = checked(size_t(cost[en.col]) + 4 + en.cnt);
        }
      }
      band_total[size_t(r)] = a;
      std::vector<uint32_t>& bb = band_busy[size_t(r)];
      uint32_t* hist = band_hist.data() + size_t(r) * 34;
      for (int cc = 0; cc < TX; ++cc)
        if (cost[cc]) bb.push_back(uint32_t(cc)), ++hist[33 - std::bit_width(cost[cc])];
    });
    // the busy tiles, heaviest first: a counting sort on the cost's bit width, descending, stable in tile order
    // (bucket, then tile row, then column); bucket offsets per row by one small serial prefix, placed per row
    size_t busy = 0;
    for (int k = 0; k < 34; ++k)
      for (int r = 0; r < TY; ++r) {
        uint32_t& h = band_hist[size_t(r) * 34 + size_t(k)];
        const uint32_t v = h;
        h = uint32_t(busy);
        busy += v;
      }
    order.resize(busy);
    spread(TY, [&](int r, int) {
      uint32_t* hist = band_hist.data() + size_t(r) * 34;
      const uint32_t* cost = tile_cost.data() + size_t(r) * size_t(TX);
      for (uint32_t cc : band_busy[size_t(r)]) {
        const int t = r * TX + int(cc);
        order[hist[33 - std::bit_width(cost[cc])]++] = t;
      }
    });

    if (profile) {
      profile->lists_ns = nanos(start);
      profile->tile_ns.assign(NT, 0);
      start = Clock::now();
    }
    const bool keyed = out.keyed_;
    const Key seed = keyed ? frame_seed(W, H, tolerance, sxq, syq, pos) : Key{};
    out.index_.resize(NT);
    out.counts_ = std::make_unique_for_overwrite<TileCounts[]>(NT);
    owner.resize(NT);
    for (auto& s : scratch) s.region.clear(), s.copied = 0;
    if (keyed) {
      size_empty_keys(TX, TY);
      for (size_t t = 0; t < NT; ++t)  // the busy tiles write their own
        for (size_t l = 0; l < seed.size(); ++l) out.index_[t].key[l] = seed[l] + empty_keys[t][l];
    }
    pool.parallel_for(int(busy), [&](int k, int tid) {
      int t = order[k];
      Clock::time_point tile;
      if (profile) tile = Clock::now();
      auto& s = scratch[tid];
      auto& ix = out.index_[t];
      const Listed entries = list(t, TX, out, s);
      if (!entries.size()) {  // its groups let nothing through: an empty tile, whose key is written already
        owner[t] = tid, ix.offset = ix.length = 0;
        if (profile) profile->tile_ns[t] = nanos(tile);
        return;
      }
      Record old = from ? from->same_draws(keep->draws, size_t(t), entries) : Record{};
      if (!old.empty()) ix.key = from->step->index_[size_t(t)].key;
      else if (keyed) {
        ix.key = tile_key(seed, t % TX, t / TX, entries);
        if (from) old = held(*from->step, size_t(t), ix.key, entries);
      }
      if (old.empty() || check) coverage(t, TX, W, H, entries, s, ix, out.counts_[size_t(t)]);
      if (old.empty()) owner[t] = tid;
      else {
        if (check) {
          if (ix.key != tile_key(seed, t % TX, t / TX, entries))
            throw std::logic_error("coverage2d: a reused tile's key differs");
          std::vector<uint32_t> copy(old.size());
          copy_held(old, entries, copy.data());
          if (!std::ranges::equal(copy, std::span(s.region).subspan(ix.offset)))
            throw std::logic_error("coverage2d: a reused tile differs");
          s.region.resize(ix.offset);
        }
        TileCounts counts = from->step->counts_[size_t(t)];
        counts.grouped = entries.fold != nullptr;  // the record can be one from before a group's fade began, or ended
        if (check && counts != out.counts_[size_t(t)]) throw std::logic_error("coverage2d: a reused tile's counts differ");
        out.counts_[size_t(t)] = counts;
        owner[t] = -1;  // pack copies it from the earlier step
        ix.length = uint32_t(old.size());
        ++s.copied;
      }
      if (profile) profile->tile_ns[t] = nanos(tile);
    });

    if (profile) {
      profile->tiles_ns = nanos(start);
      start = Clock::now();
    }
    // Pack once into the frame's own region, in stable tile order. The
    // worker's staging, paths and team are not part of the frame.
    targets.resize(NT);
    uint32_t at = 0;
    for (int r = 0; r < TY; ++r)
      for (uint32_t c : band_busy[size_t(r)]) {
        const size_t t = size_t(r) * size_t(TX) + c;
        targets[t] = at;
        at = checked(size_t(at) + out.index_[t].length);
      }
    out.word_count_ = at;
    out.words_ = std::make_unique_for_overwrite<uint32_t[]>(at);
    auto pack = [&](int r, int tid) {
      for (uint32_t c : band_busy[size_t(r)]) {  // an empty tile's offset stays zero
        const size_t t = size_t(r) * size_t(TX) + c;
        auto& ix = out.index_[t];
        if (!ix.length) continue;
        uint32_t* to = out.words_.get() + targets[t];
        if (owner[t] < 0) copy_held(from->step->view().tile(t), list(int(t), TX, out, scratch[size_t(tid)]), to);
        else std::memcpy(to, scratch[owner[t]].region.data() + ix.offset, size_t(ix.length) * 4);
        ix.offset = targets[t];
      }
    };
    if (at >= 65536) pool.parallel_for(TY, pack);
    else for (int r = 0; r < TY; ++r) pack(r, 0);
    for (const auto& s : scratch) out.reused_ += s.copied, out.reused_draws_ += s.held;
    if (profile) {
      profile->pack_ns = nanos(start);
      start = Clock::now();
      profile->key_replay_ns = 0;
      if (!keyed) return;
      pool.parallel_for(int(busy), [&](int k, int tid) {  // coverage's own schedule
        const int t = order[k];
        if (tile_key(seed, t % TX, t / TX, list(t, TX, out, scratch[size_t(tid)])) != out.index_[t].key)
          throw std::logic_error("coverage2d: key replay differs");
      });
      profile->key_replay_ns = nanos(start);
    }
  }
};

CpuExecutor::CpuExecutor(int threads, std::shared_ptr<OutlineStore> outlines)
    : impl_(std::make_unique<Impl>(threads, std::move(outlines))) {}
CpuExecutor::~CpuExecutor() = default;

CpuReuse::Turn CpuReuse::begin() {
  std::lock_guard lock(mutex_);
  return {++begun_, newest_};
}

void CpuReuse::finished(uint64_t number, std::shared_ptr<const Held> step) {
  std::lock_guard lock(mutex_);
  if (number < newest_number_) return;
  newest_number_ = number;
  newest_.swap(step);  // the old one is freed outside the lock
}

void CpuReuse::clear() {
  std::shared_ptr<const Held> old;
  std::lock_guard lock(mutex_);
  old = std::exchange(newest_, nullptr);
}

size_t CpuReuse::bytes() const {
  std::shared_ptr<const Held> held;
  {
    std::lock_guard lock(mutex_);
    held = newest_;
  }
  return held ? held->bytes() : 0;
}

struct CpuFrame::Impl {
  struct Slot {
    std::once_flag once;
    std::atomic<bool> ready{false};
    std::shared_ptr<const CpuStep> value;
  };
  std::shared_ptr<const scene::FrameDescription> frame;
  int width, height;
  float tolerance;
  Keys keys;
  bool above = false;
  CpuResources resources;
  std::shared_ptr<CpuReuse> reuse;
  std::shared_ptr<OutlineStore> outlines;
  SoftStore* soft = nullptr;
  std::shared_ptr<const std::vector<StepLayers>> layers;
  std::unique_ptr<Slot[]> steps;
  std::atomic<size_t> retained{0};
};

CpuFrame::CpuFrame(std::shared_ptr<const scene::FrameDescription> f, int width, int height,
                   CpuResources resources, float tolerance, Keys keys,
                   std::shared_ptr<CpuReuse> reuse, std::shared_ptr<OutlineStore> outlines, SoftStore* soft,
                   std::shared_ptr<const std::vector<StepLayers>> layers, bool above)
    : impl_(std::make_unique<Impl>()) {
  if (!f || !f->view) throw std::invalid_argument("coverage2d: missing frame or view");
  impl_->steps = std::make_unique<Impl::Slot[]>(f->overlay.size());
  impl_->frame = std::move(f);
  impl_->width = width;
  impl_->height = height;
  impl_->tolerance = tolerance;
  impl_->keys = keys;
  impl_->resources = std::move(resources);
  impl_->above = above;
  if (keys == Keys::Write && !above) impl_->reuse = std::move(reuse);
  impl_->outlines = std::move(outlines);
  impl_->soft = soft;
  impl_->layers = std::move(layers);
}

CpuFrame::~CpuFrame() = default;

const CpuStep& CpuFrame::sizes(size_t step, CpuExecutor& worker, CpuProfile* profile) const & {
  auto& f = *impl_;
  const auto& overlay = f.frame->overlay.at(step);
  if (!overlay) throw std::invalid_argument("coverage2d: missing overlay step");
  auto& slot = f.steps[step];
  std::call_once(slot.once, [&] {
    auto value = std::make_shared<CpuStep>();
    value->keyed_ = f.keys == Keys::Write;
    CpuReuse::Turn turn{};
    std::shared_ptr<CpuReuse::Held> keep;
    const bool above = f.above || overlay->above;
    CpuReuse* const reuse = above ? nullptr : f.reuse.get();
    if (reuse) turn = reuse->begin(), keep = std::make_shared<CpuReuse::Held>();
    worker.impl_->build(*overlay, f.width, f.height, *f.frame->view, f.tolerance, f.resources,
                        turn.from.get(), keep.get(), reuse && reuse->mode_ == CpuReuse::Mode::Check,
                        f.outlines.get(), f.soft, f.layers ? &f.layers->at(step) : nullptr, above, *value, profile);
    if (keep) {
      keep->step = value;
      keep->index();
    }
    f.retained += value->kept_bytes();
    slot.value = std::move(value);
    if (keep) reuse->finished(turn.number, std::move(keep));
    slot.ready.store(true, std::memory_order_release);
  });
  return *slot.value;
}

const CpuStep& CpuFrame::prepared(size_t step) const & {
  if (step >= impl_->frame->overlay.size()) throw std::out_of_range("coverage2d: no such step");
  const auto& slot = impl_->steps[step];
  if (!slot.ready.load(std::memory_order_acquire)) throw std::logic_error("coverage2d: step not prepared");
  return *slot.value;
}

size_t CpuFrame::retained_bytes() const {
  return sizeof(*this) + sizeof(Impl) + impl_->frame->overlay.size()*sizeof(Impl::Slot) + impl_->retained.load();
}

size_t CpuStep::kept_bytes() const {
  const auto n = bytes();
  return sizeof(CpuStep) + counts().size_bytes() + n.index + n.words + n.paint +
         groups_.groups.size() * (sizeof(Group) + 12) + groups_.of_draw.size() * 8 + groups_.ends.size() * sizeof(LevelEnd);
}

CpuBytes CpuStep::bytes() const {
  return {view().index.size_bytes(), view().words.size_bytes(), paints_.size() * sizeof(Paint)};
}

void CpuStep::copy_to(std::span<std::byte> index, std::span<std::byte> words, std::span<std::byte> paint) const {
  const auto n = bytes();
  if (index.size() < n.index || words.size() < n.words || paint.size() < n.paint)
    throw std::invalid_argument("coverage2d: short stream");
  if (n.index) std::memcpy(index.data(), index_.data(), n.index);
  if (n.words) std::memcpy(words.data(), words_.get(), n.words);
  if (n.paint) std::memcpy(paint.data(), paints_.data(), n.paint);
}

Overlay CpuStep::finish() const { return replay(view(), paints()); }

}  // namespace palladion::render::coverage2d
