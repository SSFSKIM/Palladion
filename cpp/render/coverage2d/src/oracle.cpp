// X1: scalar coverage and independent direct / record walks. Ported
// from the verified G2 checkpoint; do not substitute host AA primitives.
#include "palladion/render/coverage2d/oracle.h"

#include "denorm.h"
#include "levels.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>

#include "palladion/curve/flatten.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/render/tier0/pattern.h"
#include "palladion/render/coverage2d/grid.h"
#include "palladion/render/coverage2d/key.h"
#include "palladion/render/coverage2d/layer_read.h"
#include "palladion/render/coverage2d/transfer.h"

namespace palladion::render::coverage2d {
namespace {

namespace curve = palladion::curve;

constexpr int kTileGrid = kTile * kGrid;
constexpr int kMaxShortcut = 8;
constexpr float kInvGrid = 1.f / kGrid;
constexpr int kAreaUnit = 65536 / kGrid;

struct Seg { int32_t x0, y0, x1, y1; };

uint32_t offset(size_t n) {
  if (n > UINT32_MAX) throw std::length_error("coverage2d: record region too large");
  return uint32_t(n);
}

// The two hardware-independent tiny-float rules apply even before culling.
namespace flat {
constexpr size_t kMaxCurveSegments = size_t(1) << 22;
constexpr int kMaxDepth = 160;
curve::Point eval(const curve::Point* q, int npts, float t) {
  float mt = 1 - t;
  if (npts == 3) {
    float a = mt * mt, b = 2 * mt * t, c = t * t;
    return {a * q[0].x + b * q[1].x + c * q[2].x, a * q[0].y + b * q[1].y + c * q[2].y};
  }
  float a = mt * mt * mt, b = 3 * mt * mt * t, c = 3 * mt * t * t, d = t * t * t;
  return {a * q[0].x + b * q[1].x + c * q[2].x + d * q[3].x, a * q[0].y + b * q[1].y + c * q[2].y + d * q[3].y};
}
// The end of chord i of k: moved off the curve, so that curve and chords take the same area (cpu_flat.cpp).
curve::Point chord_end(const curve::Point* q, int npts, int i, int k) {
  const float t = float(i) / float(k), n = float(k), over = k < 4 ? (4.f * n) * n : (6.f * n) * (n - 1.f), c = 1.f / over;
  curve::Point p = eval(q, npts, t);
  const auto second = [&](int j) {
    return curve::Point{(q[j].x - 2.f * q[j + 1].x) + q[j + 2].x, (q[j].y - 2.f * q[j + 1].y) + q[j + 2].y};
  };
  const curve::Point a = second(0);
  if (npts == 3) return {p.x - c * a.x, p.y - c * a.y};
  const curve::Point b = second(1);
  const float w = 3.f * c, s = 1.f - t;
  return {p.x - w * (s * a.x + t * b.x), p.y - w * (s * a.y + t * b.y)};
}
bool less(curve::Point a, curve::Point b) { return a.x < b.x || (a.x == b.x && a.y < b.y); }
curve::Point mid(curve::Point a, curve::Point b) { return {0.5f * a.x + 0.5f * b.x, 0.5f * a.y + 0.5f * b.y}; }
bool outside(const curve::Point* q, int npts, const curve::Bounds& v) {
  bool l = true, r = true, t = true, b = true;
  for (int i = 0; i < npts; ++i) {
    l &= q[i].x < v.x0;
    r &= q[i].x > v.x1;
    t &= q[i].y < v.y0;
    b &= q[i].y > v.y1;
  }
  return l || r || t || b;
}
void emit(const curve::Point* q, int npts, float tol, const curve::Bounds* view, int depth, std::vector<curve::Point>& out) {
  if (view && outside(q, npts, *view)) {
    out.push_back(q[npts - 1]);
    return;
  }
  double n = curve::curve_steps(q, npts, tol);
  if (!(n == n)) throw std::range_error("curve: non-finite control points");
  if (depth >= kMaxDepth) throw std::range_error("curve: subdivision deeper than 160 halvings");
  if (n <= curve::kMaxCurveSteps) {
    if (out.size() + size_t(n) > kMaxCurveSegments)
      throw std::length_error("curve: more than 2^22 segments within the tolerance");
    int k = int(n);
    for (int i = 1; i < k; ++i) out.push_back(chord_end(q, npts, i, k));
    out.push_back(q[npts - 1]);
    return;
  }
  curve::Point a[4], b[4];
  if (npts == 3) {
    curve::Point m01 = mid(q[0], q[1]), m12 = mid(q[1], q[2]), c = mid(m01, m12);
    a[0] = q[0], a[1] = m01, a[2] = c;
    b[0] = c, b[1] = m12, b[2] = q[2];
  } else {
    curve::Point m01 = mid(q[0], q[1]), m12 = mid(q[1], q[2]), m23 = mid(q[2], q[3]);
    curve::Point m012 = mid(m01, m12), m123 = mid(m12, m23), c = mid(m012, m123);
    a[0] = q[0], a[1] = m01, a[2] = m012, a[3] = c;
    b[0] = c, b[1] = m123, b[2] = m23, b[3] = q[3];
  }
  emit(a, npts, tol, view, depth + 1, out);
  emit(b, npts, tol, view, depth + 1, out);
}
void flatten_curve(const curve::Point* cp, int npts, float tolerance, const curve::Bounds* view,
                   std::vector<curve::Point>& out) {
  bool rev = false;
  for (int i = 0; i < npts; ++i) {
    curve::Point f = cp[i], r = cp[npts - 1 - i];
    {  // rule 2
      f = {tiny_to_zero(f.x), tiny_to_zero(f.y)};
      r = {tiny_to_zero(r.x), tiny_to_zero(r.y)};
    }
    if (less(r, f)) {
      rev = true;
      break;
    }
    if (less(f, r)) break;
  }
  curve::Point q[4];
  for (int i = 0; i < npts; ++i) q[i] = cp[rev ? npts - 1 - i : i];
  out.clear();
  out.push_back(q[0]);
  emit(q, npts, tolerance, view, 0, out);
  if (rev) std::reverse(out.begin(), out.end());
}
curve::Point flushed(curve::Point p) { return {flush_denormal(p.x), flush_denormal(p.y)}; }  // rule 1
LastMap flushed(const LastMap& m) {
  return {flush_denormal(m.a), flush_denormal(m.b), flush_denormal(m.c), flush_denormal(m.d),
          flushed(m.about), flushed(m.at)};
}
void flatten(const curve::Path& path, const LastMap& m0, float tolerance, std::vector<curve::Segment>& out,
             const curve::Bounds* view) {
  const LastMap m = flushed(m0);
  const curve::Point* pts = path.points().data();
  curve::Point start, cur;
  bool open = false;
  std::vector<curve::Point> buf;
  auto line = [&](curve::Point p) {
    if (!(p == cur)) out.push_back({cur.x, cur.y, p.x, p.y});
    cur = p;
  };
  auto begin = [&](curve::Point p) {
    start = cur = p;
    open = false;
  };
  for (curve::Verb v : path.verbs()) {
    switch (v) {
      case curve::Verb::Move:
        if (open) line(start);
        begin(m.apply(flushed(*pts++)));
        break;
      case curve::Verb::Line: {
        curve::Point p = m.apply(flushed(*pts++));
        line(p);
        open = true;
        break;
      }
      case curve::Verb::Quad:
      case curve::Verb::Cubic: {
        int np = v == curve::Verb::Quad ? 3 : 4;
        curve::Point cp[4];
        cp[0] = cur;
        for (int k = 1; k < np; ++k) cp[k] = m.apply(flushed(*pts++));
        flatten_curve(cp, np, tolerance, view, buf);
        for (size_t i = 1; i < buf.size(); ++i) line(buf[i]);
        cur = cp[np - 1];
        open = true;
        break;
      }
      case curve::Verb::Close:
        if (open) line(start);
        begin(start);
        break;
    }
  }
  if (open) line(start);
}
}  // namespace flat

int64_t fdiv(int64_t a, int64_t b) {  // floor(a / b), b > 0
  int64_t q = a / b;
  return (a % b != 0 && a < 0) ? q - 1 : q;
}

// ------------------------------------------------------------------ the edge rule (FXP's)
// A segment in canonical form: top (xt, yt), bottom - top (dx, dy >= 0), and its direction in its contour (+1 down,
// -1 up, 0 horizontal). A point on the grid (X, Y) is right of it exactly when (X - xt) dy - (Y - yt) dx > 0, and
// the edge spans the rows yt <= Y < yt + dy: a sample exactly on an edge counts for neither side, so two draws that
// share an edge partition its samples.
struct Edge {
  int64_t xt, yt, dx, dy;
  int dir;
  int64_t sx, sy, ex, ey;  // start and end in contour order
};
Edge edge_of(const Seg& s) {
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
bool in_rows(const Edge& e, int64_t Y) { return e.yt <= Y && Y < e.yt + e.dy; }
bool right_of(const Edge& e, int64_t X, int64_t Y) { return (X - e.xt) * e.dy - (Y - e.yt) * e.dx > 0; }

// The segment's x extent where it meets the closed band ylo <= y <= yhi, as numerators over e.dy (x * dy; for a
// horizontal segment over 1). False when it does not meet the band.
struct XRange {
  int64_t lo, hi, den;
};
bool x_in_band(const Edge& e, int64_t ylo, int64_t yhi, XRange& r) {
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
// Does the segment meet the closed box [x0, x1] x [y0, y1]?
bool meets(const Edge& e, int64_t x0, int64_t x1, int64_t y0, int64_t y1) {
  XRange r;
  if (!x_in_band(e, y0, y1, r)) return false;
  return r.lo <= x1 * r.den && r.hi >= x0 * r.den;
}

// ------------------------------------------------------------------ FXP's grid (strips_fxp.cpp, float setup)
struct Grid {
  curve::Bounds o, v;  // the band O (cut beyond it) and the frame grown by 1 px
};
void push_snapped(float x0, float y0, float x1, float y1, std::vector<Seg>& out) {
  const double s = double(kGrid);
  const double X0 = std::nearbyint(double(x0) * s), Y0 = std::nearbyint(double(y0) * s);
  const double X1 = std::nearbyint(double(x1) * s), Y1 = std::nearbyint(double(y1) * s);
  if (X0 == X1 && Y0 == Y1) return;  // zero length on the grid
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

// ------------------------------------------------------------------ coverage helpers
float area_right(float xa, float xb, float j) {  // coverage.h's: the mean of clamp(j + 1 - x, 0, 1) over the piece
  auto F = [](float u) { return u <= 0 ? 0.f : (u >= 1 ? u - 0.5f : (0.5f * u) * u); };
  float u0 = (j + 1) - xa, u1 = (j + 1) - xb, du = u1 - u0;
  if (std::fabs(du) < 1e-6f) {
    float u = 0.5f * (u0 + u1);
    return u <= 0 ? 0.f : (u >= 1 ? 1.f : u);
  }
  return (F(u1) - F(u0)) / du;
}
bool cover(int64_t w, int rule) { return rule ? (w & 1) != 0 : w != 0; }
// Coverage from the winding integral (2^16 a pixel): the fill rule on the mean winding, exact where the winding takes
// two adjacent values over the pixel (the analytic case).
uint32_t cov_of(int64_t a, int rule) {
  if (a < 0) a = -a;
  if (rule) {
    a %= 2 * 65536;
    return uint32_t(a > 65536 ? 2 * 65536 - a : a);
  }
  return uint32_t(std::min<int64_t>(a, 65536));
}

// ------------------------------------------------------------------ per frame
struct PreparedPaint {
  Paint paint;
  bool opaque;
  int rule;
};

struct DrawWork {
  bool visible = false;
  PreparedPaint paint;
  std::vector<Seg> segs;
  int tx0 = 0, tx1 = -1, ty0 = 0, ty1 = -1;  // its tiles (clamped to the frame)
  // path tiles over its bounding box, row-major: in-list segment count, backdrop (after the prefix)
  std::vector<uint32_t> count;
  std::vector<int32_t> backdrop;
  std::vector<std::pair<uint32_t, uint32_t>> inc;  // (path tile, segment), sorted by path tile
  std::vector<uint32_t> first;                      // per path tile: its first incidence (size + 1)
};

struct Entry {
  uint32_t draw, pt;  // draw, its path tile
  bool edged;
};

// What is left of a tile's entries: a draw, or a border of a level.
struct Step {
  enum Kind : uint32_t { Begin = 0, Mask = 1, End = 2, Draw = 3 } kind;
  uint32_t at;                 // a draw: its place among the tile's entries; else the group
  uint32_t taken = 0;          // how many groups handed themselves to this draw or level
  int clip = -1;               // a draw: the innermost clip with an edge in the tile
};
struct ClipNode {
  uint32_t at;  // its place among the tile's entries
  int parent;
};

// The fold rules of groups.h, by recursion, for one tile.
class Folder {
 public:
  Folder(std::span<const Entry> all, const std::vector<DrawWork>& work, const GroupTable& groups, Folding folding)
      : all_(all), work_(work), t_(groups), on_(folding == Folding::On) {}
  std::vector<Step> steps;
  std::vector<ClipNode> clips;
  void run() {
    size_t i = 0;
    for (auto& item : level(i, kNoGroup, UINT32_MAX, -1)) append(steps, item.steps);
  }

 private:
  struct Item {
    std::vector<Step> steps;
    uint32_t blend;
    bool solid = false;  // an opaque one, over the whole tile
    bool white = false;
    bool light = false;  // it adds light, or can have more colour than alpha
  };
  static void append(std::vector<Step>& to, const std::vector<Step>& from) { to.insert(to.end(), from.begin(), from.end()); }

  std::vector<Item> level(size_t& i, uint32_t around, uint32_t last, int clip) {
    std::vector<Item> out;
    inside(i, around, last, clip, out);
    if (on_ || around == kNoGroup)
      for (size_t k = out.size(); k-- > 1;)
        if (out[k].solid) {
          out.erase(out.begin(), out.begin() + std::ptrdiff_t(k));
          break;
        }
    return out;
  }
  void inside(size_t& i, uint32_t around, uint32_t last, int clip, std::vector<Item>& out) {
    while (i < all_.size() && all_[i].draw < last) {
      const uint32_t draw = all_[i].draw;
      uint32_t g = t_.group_of(draw);
      if (g == around) {
        const auto& paint = work_[draw].paint;
        const bool solid = !all_[i].edged && clip < 0 && paint.opaque;
        out.push_back({{{Step::Draw, uint32_t(i), 0, clip}}, paint.paint.blend(), solid,
                       solid && paint.paint.color == std::array{1.f, 1.f, 1.f, 1.f} && paint.paint.kind() == PAINT_SOLID,
                       paint.paint.blend() == BLEND_PLUS});
        ++i;
        continue;
      }
      while (t_.parent[g] != around) g = t_.parent[g];
      group(i, g, clip, out);
    }
  }
  void skip(size_t& i, uint32_t last) const {
    while (i < all_.size() && all_[i].draw < last) ++i;
  }
  void group(size_t& i, uint32_t index, int clip, std::vector<Item>& out) {
    const Group& g = t_.groups[index];
    if (g.clipped) {
      if (all_[i].draw != g.first) return skip(i, g.last);  // it misses the tile
      if (all_[i].edged) {
        clips.push_back({uint32_t(i), clip});
        clip = int(clips.size()) - 1;
      }
      ++i;
    }
    if (!g.isolated()) return inside(i, index, g.last, clip, out);
    auto content = level(i, index, g.content_last(), clip);
    // What is outside a clip around the group is transparent in it already.
    auto mask = level(i, index, g.last, -1);
    if (g.opacity == 0 || content.empty()) return;
    bool masked = g.mask != MaskKind::None;
    if (on_ && masked) {
      if (mask.empty()) return;
      if (mask.size() == 1 && mask[0].solid && (g.mask == MaskKind::Alpha || mask[0].white)) masked = false;
    }
    const bool light = (!content[0].solid && std::ranges::any_of(content, &Item::light)) || g.blend == BLEND_PLUS;
    if (on_ && !masked) {
      const bool normal = std::ranges::all_of(content, [](const Item& it) { return it.blend == BLEND_NORMAL; });
      if (g.opacity == 1 && g.blend == BLEND_NORMAL && ((normal && (!light || content.size() == 1)) || content[0].solid)) {
        for (auto& it : content) out.push_back(std::move(it));
        return;
      }
      if (normal && content.size() == 1) {
        Item& it = content[0];
        ++it.steps.back().taken;
        it.blend = g.blend, it.solid = it.white = false, it.light = light;
        out.push_back(std::move(it));
        return;
      }
    }
    Item it{{{Step::Begin, index}}, g.blend, false, false, light};
    for (const auto& c : content) append(it.steps, c.steps);
    if (masked) {
      it.steps.push_back({Step::Mask, index});
      for (const auto& c : mask) append(it.steps, c.steps);
    }
    it.steps.push_back({Step::End, index});
    out.push_back(std::move(it));
  }

  std::span<const Entry> all_;
  const std::vector<DrawWork>& work_;
  const GroupTable& t_;
  const bool on_;
};

WalkPaint walk_paint(const Paint& paint, const Paints& of, int x, int y) {
  const C4 color = colour_at(paint, of, x, y);
  return {color, keep_of(paint, of, color, x, y), paint.blend(),
          paint.kind() == PAINT_LAYER && color[3] == 0 ? PixelWalk::kNobody : paint.entity};  // where a layer shows nothing it is not picked
}

void step(PixelWalk& walk, uint32_t border, const GroupTable& groups) {
  const uint32_t at = border & kEndMask;
  switch ((border & ~kBorder) >> kBorderShift) {
    case Step::Begin: return walk.begin();
    case Step::Mask: return walk.mask();
    case Step::End:
      if (at >= groups.ends.size()) throw std::invalid_argument("coverage2d: an end that no group has");
      return walk.end(groups.ends[at]);
    default: throw std::invalid_argument("coverage2d: unknown border");
  }
}

Y5 pack(const C4& c, const std::array<float, 4>& t) {
  auto pair = [](float a, float b) { return uint32_t(half_bits(a)) | (uint32_t(half_bits(b)) << 16); };
  return {pair(float(c[0])*0x1p-24f, float(c[1])*0x1p-24f),
          pair(float(c[2])*0x1p-24f, float(c[3])*0x1p-24f),
          pair(1.f - t[0], 1.f - t[1]), pair(1.f - t[2], 1.f - t[3])};
}
}  // namespace

void Model::render(const t0::DisplayList& dl, Output& out, std::span<const uint8_t> demand, float tolerance,
                   std::span<const LastMap> maps, const Paints* paints, Folding folding) {
  run(dl, out, demand, tolerance, maps, paints, folding, nullptr);
}

OracleBins Model::bins(const t0::DisplayList& dl, std::span<const LastMap> maps, float tolerance) {
  OracleBins bins;
  Output unused;
  run(dl, unused, {}, tolerance, maps, nullptr, Folding::On, &bins);
  return bins;
}

void Model::run(const t0::DisplayList& dl, Output& out, std::span<const uint8_t> demand, float tolerance,
                std::span<const LastMap> maps, const Paints* paints, Folding folding, OracleBins* bins) {
  const GroupTable none;
  const GroupTable& groups = paints && paints->groups ? *paints->groups : none;
  if (dl.width > kGridLimit || dl.height > kGridLimit || dl.draws.size() > size_t(kIndexMask) + 1 ||
      !(tolerance > 0 && tolerance <= curve::kMaxDeviceTolerance))
    throw std::invalid_argument("coverage2d: invalid dimensions, draw index or tolerance");
  if (!maps.empty() && maps.size() != dl.draws.size()) throw std::invalid_argument("coverage2d: a map per draw");
  const int W = dl.width, H = dl.height;
  if (W <= 0 || H <= 0) throw std::invalid_argument("g2: empty frame");
  if (paints && paints->draws.size() != (groups.groups.empty() ? dl.draws.size() : groups.paints)) throw std::invalid_argument("coverage2d: a paint per draw");
  const Paints parts = paints ? *paints : Paints(std::span<const Paint>{});
  const std::optional<C4> based = paints ? paints->base : std::nullopt;
  if (!groups.groups.empty() && groups.of_draw.size() != dl.draws.size())
    throw std::invalid_argument("coverage2d: groups of another step");
  const int TX = (W + kTile - 1) / kTile, TY = (H + kTile - 1) / kTile;
  // FXP's frame alignment (production's wide tiles of 64 and rows of 4): the flatten view and the bands, so the
  // snapped geometry is FxpBuilder's.
  const int WA = (W + 63) / 64 * 64, HA = (H + 3) / 4 * 4;
  const curve::Bounds view{-1.f, -1.f, float(WA + 1), float(HA + 1)};
  Grid grid;
  {
    const float b = guard_band(WA, HA);
    grid.o = curve::Bounds{-b, -b, float(WA) + b, float(HA) + b};
    grid.v = curve::Bounds{-1.f, -1.f, float(WA + 1), float(HA + 1)};
  }
  // The sample pattern on the grid (floor: each sample keeps its row, column and cell), and the 3D positions'
  // samples in their order.
  const t0::SamplePattern& pat = t0::standard_pattern();
  int32_t sxq[64], syq[64];
  for (int k = 0; k < 64; ++k) {
    sxq[k] = int32_t(std::floor(double(pat.x[size_t(k)]) * kGrid));
    syq[k] = int32_t(std::floor(double(pat.y[size_t(k)]) * kGrid));
  }
  int pos[4];
  for (int j = 0; j < 4; ++j) pos[j] = pat.bits[size_t(j)];

  // ---- 1-3: per draw: flatten, the grid, bins, backdrop and classes
  const size_t ND = dl.draws.size();
  std::vector<DrawWork> work(ND);
  pool_.parallel_for(int(ND), [&](int di, int) {
    const t0::Draw& d = dl.draws[size_t(di)];
    DrawWork& w = work[size_t(di)];
    w.visible = false;
    if (d.color[3] == 0.f && !groups.is_clip(uint32_t(di))) return;  // its path is never read
    if (!d.path) throw std::invalid_argument("coverage2d: missing path");
    if (d.path->empty()) return;
    w.visible = true;
    if (paints) w.paint.paint = paints->draws[size_t(di)];
    else {
      w.paint.paint.entity = d.entity;
      for (size_t k = 0; k < 4; ++k) w.paint.paint.color[k] = d.color[k] == 0.f ? 0.f : d.color[k];  // one zero (production's prepare)
    }
    w.paint.opaque = w.paint.paint.opaque();
    w.paint.rule = d.rule == t0::FillRule::EvenOdd ? 1 : 0;
    const LastMap map = maps.empty() ? plain_map(d.transform) : maps[size_t(di)];
    // tiles: the path's local bounds through the draw's transform, grown by a margin covering the rounding of the
    // transform and the snap (the kernels compute the same before flattening)
    {
      float lx0 = 1e30f, ly0 = 1e30f, lx1 = -1e30f, ly1 = -1e30f;
      for (const auto& p0 : d.path->points()) {
        const curve::Point p = flat::flushed(p0);
        lx0 = std::min(lx0, p.x), lx1 = std::max(lx1, p.x), ly0 = std::min(ly0, p.y), ly1 = std::max(ly1, p.y);
      }
      const LastMap m = flat::flushed(map);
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
      // floor((v) / 16) clamped to the frame's tiles; finite by construction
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
      w.visible = false;  // nothing of it reaches the frame
      return;
    }
    std::vector<curve::Segment> raw;
    flat::flatten(*d.path, map, tolerance, raw, &view);
    for (const auto& s : raw) clip(grid, s.x0, s.y0, s.x1, s.y1, 0, w.segs);
    const int bw = w.tx1 - w.tx0 + 1, bh = w.ty1 - w.ty0 + 1;
    w.count.assign(size_t(bw) * size_t(bh), 0);
    std::vector<int32_t> delta(size_t(bw) * size_t(bh), 0);
    if (w.segs.size() > INT32_MAX) throw std::length_error("coverage2d: winding range");
    for (uint32_t si = 0; si < w.segs.size(); ++si) {
      const Edge e = edge_of(w.segs[si]);
      const int64_t ymin = e.yt, ymax = e.yt + e.dy;
      // in-list: every tile whose closed box the segment meets
      int r0 = int(std::max<int64_t>(first_closed_tile(ymin), w.ty0)), r1 = int(std::min<int64_t>(fdiv(ymax, kTileGrid), w.ty1));
      for (int r = r0; r <= r1; ++r) {
        XRange xr;
        if (!x_in_band(e, int64_t(r) * kTileGrid, int64_t(r + 1) * kTileGrid, xr)) continue;
        int c0 = int(std::max<int64_t>(first_closed_tile(xr.lo, xr.den), w.tx0));
        int c1 = int(std::min<int64_t>(fdiv(xr.hi, xr.den * kTileGrid), w.tx1));
        for (int c = c0; c <= c1; ++c) {
          uint32_t pt = uint32_t((r - w.ty0) * bw + (c - w.tx0));
          w.count[pt] += 1;
          w.inc.push_back({pt, si});
        }
      }
      // backdrop: at each tile row top line the segment crosses (yt <= top < yb), +dir at the first tile whose
      // top-left corner is right of it
      if (e.dy > 0) {
        int q0 = int(std::max<int64_t>(fdiv(ymin + kTileGrid - 1, kTileGrid), w.ty0));
        int q1 = int(std::min<int64_t>(fdiv(ymax - 1, kTileGrid), w.ty1));
        for (int r = q0; r <= q1; ++r) {
          int64_t top = int64_t(r) * kTileGrid;
          int64_t Q = e.xt * e.dy + (top - e.yt) * e.dx;
          int64_t t = fdiv(Q, e.dy * kTileGrid) + 1;
          if (t < w.tx0) t = w.tx0;
          if (t > w.tx1) continue;
          delta[size_t((r - w.ty0) * bw + (int(t) - w.tx0))] += e.dir;
        }
      }
    }
    w.backdrop.assign(delta.size(), 0);
    for (int r = 0; r < bh; ++r) {
      int32_t acc = 0;
      for (int c = 0; c < bw; ++c) {
        acc += delta[size_t(r * bw + c)];
        w.backdrop[size_t(r * bw + c)] = acc;
      }
    }
    std::sort(w.inc.begin(), w.inc.end());
    w.first.assign(w.count.size() + 1, 0);
    for (size_t pt = 0, k = 0; pt <= w.count.size(); ++pt) {
      while (k < w.inc.size() && w.inc[k].first < pt) ++k;
      w.first[pt] = offset(k);
    }
  });

  // ---- tile lists: per tile its draws in paint order (edged, or solid where the winding there covers)
  std::vector<std::vector<Entry>> tiles(size_t(TX) * size_t(TY));
  for (uint32_t di = 0; di < ND; ++di) {
    const DrawWork& w = work[di];
    if (!w.visible) continue;
    const int bw = w.tx1 - w.tx0 + 1;
    for (uint32_t pt = 0; pt < w.count.size(); ++pt) {
      bool edged = w.count[pt] > 0;
      if (!edged && !cover(w.backdrop[pt], w.paint.rule)) continue;
      int tx = w.tx0 + int(pt) % bw, ty = w.ty0 + int(pt) / bw;
      tiles[size_t(ty) * size_t(TX) + size_t(tx)].push_back({di, pt, edged});
    }
  }

  if (bins) {
    bins->resize(tiles.size());
    for (size_t i = 0; i < tiles.size(); ++i) {
      for (const auto& e : tiles[i]) {
        const auto& w = work[e.draw];
        OracleEntry entry{e.draw, w.backdrop[e.pt], bool(w.paint.rule), w.paint.opaque, {}};
        for (uint32_t k = w.first[e.pt]; k < w.first[e.pt + 1]; ++k) {
          const auto& s = w.segs[w.inc[k].second];
          entry.segments.push_back({s.x0, s.y0, s.x1, s.y1});
        }
        std::sort(entry.segments.begin(), entry.segments.end());
        bins->at(i).push_back(std::move(entry));
      }
    }
    return;
  }

  // ---- 4: per tile, per pixel
  out.width = W, out.height = H;
  if (!demand.empty() && demand.size() != tiles.size())
    throw std::invalid_argument("coverage2d: need one promotion flag per tile");
  const Key seed = frame_seed(W, H, tolerance, sxq, syq, pos);
  std::vector<std::vector<uint32_t>> recs(tiles.size());
  std::vector<int> side(demand.size(), -1);
  out.index.resize(tiles.size());
  out.masks.clear();
  for (size_t i = 0; i < demand.size(); ++i) if (demand[i]) {
    side[i] = int(out.masks.size());
    out.masks.push_back({uint32_t(i), {}, std::vector<uint32_t>(8)});
  }
  out.pixels.resize(size_t(W) * H);
  out.entity.resize(out.pixels.size());
  pool_.parallel_for(TX * TY, [&](int ti, int) {
    const int tx = ti % TX, ty = ti / TX;
    const int64_t L = int64_t(tx) * kTileGrid, top = int64_t(ty) * kTileGrid;
    const std::vector<Entry>& all = tiles[size_t(ti)];
    Folder fold(all, work, groups, folding);
    fold.run();
    const std::vector<Step>& steps = fold.steps;
    const size_t kn = steps.size();
    const auto entry = [&](const Step& st) -> const Entry& { return all[st.at]; };
    const auto edged = [&](const Step& st) { return st.kind == Step::Draw && (entry(st).edged || st.clip >= 0); };
    const auto opaque_solid = [&](const Step& st) {
      return st.kind == Step::Draw && !edged(st) && !st.taken && work[entry(st).draw].paint.opaque;
    };
    size_t ne = 0;
    for (const Step& st : steps) ne += edged(st);
    // One edge is enough for samples where the list reads something that isn't linear in colour.
    bool sampled = false;
    const auto paint_of = [&](const Step& st) -> const Paint& {
      return st.taken ? paints->draws[groups.paint_of(entry(st).draw, st.taken)] : work[entry(st).draw].paint.paint;
    };
    for (const Step& st : steps) {
      uint32_t mode = BLEND_NORMAL;
      if (st.kind == Step::Draw) mode = paint_of(st).blend();
      if (st.kind == Step::End) {
        mode = groups.ends[groups.end_of(st.at, st.taken)].blend;
        sampled |= groups.groups[st.at].mask == MaskKind::Luminance &&
                   std::ranges::any_of(steps, [&](const Step& m) { return m.kind == Step::Mask && m.at == st.at; });
      }
      sampled |= !linear_blend(mode);
    }
    Key& key = out.index[ti].key;
    key = tile_seed(seed, tx, ty, uint32_t(kn));
    if (sampled) key_sampled(key);
    Masks* extra = !side.empty() && side[ti] >= 0 ? &out.masks[side[ti]] : nullptr;
    // per edged entry: its edges and the constant K (the winding at the tile's top-left corner less what the
    // in-list edges give there)
    struct Ed {
      std::vector<Edge> edges;
      int64_t K = 0;
      bool trims = false;  // a clip whose edges here all run along pixel borders
    };
    std::vector<Ed> eds(all.size());
    const auto edges_of = [&](size_t i) {
      const Entry& en = all[i];
      const DrawWork& w = work[en.draw];
      Ed& ed = eds[i];
      if (!ed.edges.empty()) return;
      int64_t K = w.backdrop[en.pt];
      for (uint32_t k = w.first[en.pt]; k < w.first[en.pt + 1]; ++k) {
        Edge e = edge_of(w.segs[w.inc[k].second]);
        if (in_rows(e, top) && right_of(e, L, top)) K -= e.dir;
        ed.edges.push_back(e);
      }
      ed.K = K;
    };
    // The clips in use, in paint order, name themselves by their rank among these.
    std::vector<int> clip_rank(fold.clips.size(), -1);
    for (const Step& st : steps)
      for (int c = st.kind == Step::Draw ? st.clip : -1; c >= 0; c = fold.clips[size_t(c)].parent) clip_rank[size_t(c)] = 0;
    int ranks = 0;
    for (size_t c = 0; c < fold.clips.size(); ++c) {
      if (clip_rank[c] < 0) continue;
      clip_rank[c] = ranks++;
      const size_t i = fold.clips[c].at;
      const DrawWork& w = work[all[i].draw];
      edges_of(i);
      eds[i].trims = std::ranges::all_of(eds[i].edges, [](const Edge& e) {
        return (e.dx == 0 && e.xt % kGrid == 0) || (e.dy == 0 && e.yt % kGrid == 0);
      });
      const int parent = fold.clips[c].parent;
      key_clip(key, uint32_t(clip_rank[c]), parent < 0 ? 0 : uint32_t(clip_rank[size_t(parent)]) + 1, w.paint.rule,
               w.backdrop[all[i].pt], w.count[all[i].pt]);
      for (uint32_t k = w.first[all[i].pt]; k < w.first[all[i].pt + 1]; ++k) {
        const auto& seg = w.segs[w.inc[k].second];
        key_segment(key, kClipRank + uint32_t(clip_rank[c]), seg.x0, seg.y0, seg.x1, seg.y1);
      }
    }
    for (uint32_t rank = 0; rank < kn; ++rank) {
      const Step& st = steps[rank];
      if (st.kind != Step::Draw || st.clip >= 0)
        key_step(key, rank, st.kind, st.clip < 0 ? 0 : uint32_t(clip_rank[size_t(st.clip)]) + 1);
      if (st.kind != Step::Draw) continue;
      const Entry& en = entry(st);
      const DrawWork& w = work[en.draw];
      key_entry(key, rank, w.paint.rule, w.backdrop[en.pt], en.edged, opaque_solid(st), w.count[en.pt]);
      if (!en.edged) continue;
      edges_of(st.at);
      for (uint32_t k = w.first[en.pt]; k < w.first[en.pt + 1]; ++k) {
        const auto& seg = w.segs[w.inc[k].second];
        key_segment(key, rank, seg.x0, seg.y0, seg.x1, seg.y1);
      }
    }
    if (extra) extra->key = key;
    // what the record keeps per (step, pixel): 0 none, 1 full (no segment meets it), 2 met in a simple
    // pixel (val: cov | bits << 17), 3 met in a complex pixel (val: the mask)
    std::vector<uint8_t> kst(kn * 256, 0);
    std::vector<uint64_t> kval(kn * 256, 0);
    uint64_t kcx[4] = {0, 0, 0, 0};
    // the corner corrections: an edge's contour start or end left of the tile, strictly inside the band, steps the
    // winding along the tile's left side for the rows at or below it (start -1, end +1)
    auto corr = [&](const Edge& e, int64_t Y) {
      int c = 0;
      if (e.sx < L && e.sy > top && e.sy <= Y) c -= 1;
      if (e.ex < L && e.ey > top && e.ey <= Y) c += 1;
      return c;
    };
    auto corr_area = [&](const Edge& e, int64_t Yp1) {  // the same, integrated over a pixel row, 2^16 a pixel
      int64_t a = 0;
      if (e.sx < L && e.sy > top) a -= std::clamp<int64_t>(Yp1 - e.sy, 0, kGrid) * kAreaUnit;
      if (e.ex < L && e.ey > top) a += std::clamp<int64_t>(Yp1 - e.ey, 0, kGrid) * kAreaUnit;
      return a;
    };
    auto winding = [&](const Ed& ed, int64_t X, int64_t Y) {
      int64_t w = ed.K;
      for (const Edge& e : ed.edges) {
        if (e.dir != 0 && in_rows(e, Y) && right_of(e, X, Y)) w += e.dir;
        w += corr(e, Y);
      }
      return w;
    };
    std::vector<uint8_t> touches(all.size()), full(all.size());
    std::vector<const Edge*> in;
    PixelWalk walk({uint8_t(pos[0]), uint8_t(pos[1]), uint8_t(pos[2]), uint8_t(pos[3])});
    // a draw at a pixel, with its clips
    struct Cover {
      uint32_t cov = 0;  // 2^-16
      unsigned bits = 0;
      uint64_t M = 0;
      uint8_t touched = 0;  // by how many of its own edges and its clips'
    };
    std::vector<Cover> covers(kn);
    for (int ly = 0; ly < kTile; ++ly)
      for (int lx = 0; lx < kTile; ++lx) {
        const int px = tx * kTile + lx, py = ty * kTile + ly;
        if (px >= W || py >= H) continue;
        const int64_t Xp0 = int64_t(px) * kGrid, Yp0 = int64_t(py) * kGrid, Xp1 = Xp0 + kGrid, Yp1 = Yp0 + kGrid;
        // Which draws and clips touch this pixel (their edges meet the closed pixel), and what the others do.
        for (size_t i = 0; i < all.size(); ++i) {
          const Ed& ed = eds[i];
          touches[i] = 0, full[i] = 1;
          if (ed.edges.empty()) continue;
          touches[i] = !ed.trims && std::ranges::any_of(ed.edges, [&](const Edge& e) { return meets(e, Xp0, Xp1, Yp0, Yp1); });
          full[i] = cover(winding(ed, Xp0 + kGrid / 2, Yp0 + kGrid / 2), work[all[i].draw].paint.rule);
        }
        // A step's own place among the entries, then its clips'.
        const auto sources = [&](const Step& st, auto&& each) {
          each(size_t(st.at));
          for (int c = st.clip; c >= 0; c = fold.clips[size_t(c)].parent) each(size_t(fold.clips[size_t(c)].at));
        };
        int touching = 0;
        for (size_t j = 0; j < kn; ++j) {
          covers[j] = {};
          if (steps[j].kind != Step::Draw) continue;
          bool absent = false;
          int n = 0;
          sources(steps[j], [&](size_t i) { absent |= !touches[i] && !full[i], n += touches[i]; });
          if (absent) continue;
          covers[j].touched = uint8_t(std::min(n, 2));
          if (n) ++touching;
          else covers[j] = {65536, 15, ~0ull, 0};
        }
        const bool complex = touching >= (sampled ? 1 : 2);
        if (complex) kcx[(ly * 16 + lx) >> 6] |= 1ull << ((ly * 16 + lx) & 63);
        const auto samples = [&](size_t i) {
          uint64_t M = 0;
          for (int k = 0; k < 64; ++k)
            if (cover(winding(eds[i], Xp0 + sxq[k], Yp0 + syq[k]), work[all[i].draw].paint.rule)) M |= 1ull << k;
          return M;
        };
        // The area and the point bits of the only one that touches a simple pixel. False: take the samples.
        const auto exact = [&](size_t i, Cover& c) {
          const Ed& ed = eds[i];
          const int rule = work[all[i].draw].paint.rule;
          // analytic area is exact when the only toucher's edges in the pixel are one simple arc (production's single_arc,
          // stated on the snapped segments themselves and made cheap: one open chain linked end to start, joints
          // in the pixel, no fold back, monotone in x or y); otherwise, and in complex pixels, the 64-sample mask
          in.clear();
          for (const Edge& e : ed.edges)
            if (meets(e, Xp0, Xp1, Yp0, Yp1)) in.push_back(&e);
          bool analytic = in.size() <= size_t(kMaxShortcut);
          if (analytic && in.size() >= 2) {
            const int n = int(in.size());
            // successor of each: the one starting where it ends; unique both ways
            int next[kMaxShortcut], prevc[kMaxShortcut] = {};
            for (int a = 0; a < n && analytic; ++a) {
              next[a] = -1;
              for (int b = 0; b < n; ++b)
                if (b != a && in[b]->sx == in[a]->ex && in[b]->sy == in[a]->ey) {
                  if (next[a] >= 0) analytic = false;
                  next[a] = b;
                }
              if (next[a] >= 0) ++prevc[next[a]];
            }
            int heads = 0, head = 0;
            for (int a = 0; a < n && analytic; ++a) {
              if (prevc[a] > 1) analytic = false;
              if (prevc[a] == 0) ++heads, head = a;
            }
            if (analytic && heads > 1) analytic = false;
            // walk the chain from its head (or from 0 when it closes), n steps at most
            int order[kMaxShortcut], len = 0;
            if (analytic) {
              int a = heads == 1 ? head : 0;
              for (int k = 0; k < n && a >= 0; ++k) {
                order[len++] = a;
                a = next[a];
                if (a == order[0]) break;
              }
              if (len != n) analytic = false;
            }
            const bool closed = analytic && heads == 0;
            for (int k = 0; analytic && k + (closed ? 0 : 1) < n; ++k) {
              const Edge& a = *in[size_t(order[k])];
              const Edge& b = *in[size_t(order[(k + 1) % n])];
              // the joint in the closed pixel
              if (a.ex < Xp0 || a.ex > Xp1 || a.ey < Yp0 || a.ey > Yp1) analytic = false;
              // no fold back: not anti-parallel and collinear
              int64_t ux = a.ex - a.sx, uy = a.ey - a.sy, vx = b.ex - b.sx, vy = b.ey - b.sy;
              if (ux * vy - uy * vx == 0 && ux * vx + uy * vy < 0) analytic = false;
            }
            // no contact between segments not adjacent in it: an open chain weakly monotone in x or in y (with
            // no fold back) is simple; a closed one, or one turning both ways, takes the mask
            if (analytic && closed) analytic = false;
            bool xp = true, xn = true, yp = true, yn = true;
            for (int k = 0; analytic && k < n; ++k) {
              const Edge& a = *in[size_t(k)];
              xp = xp && a.ex >= a.sx, xn = xn && a.ex <= a.sx, yp = yp && a.ey >= a.sy, yn = yn && a.ey <= a.sy;
            }
            if (analytic && !(xp || xn || yp || yn)) analytic = false;
          }
          if (!analytic) return false;
          int64_t A = ed.K * 65536;
          for (const Edge& e : ed.edges) {
            A += corr_area(e, Yp1);
            if (e.dir == 0) continue;
            int64_t ya = std::max(e.yt, Yp0), yb = std::min(e.yt + e.dy, Yp1);
            if (ya >= yb) continue;
            int64_t na = e.xt * e.dy + (ya - e.yt) * e.dx, nb = e.xt * e.dy + (yb - e.yt) * e.dx;
            int64_t lo = std::min(na, nb), hi = std::max(na, nb);
            int64_t part;
            if (hi <= Xp0 * e.dy) {
              part = (yb - ya) * kAreaUnit;  // the pixel lies right of the edge over these rows
            } else if (lo >= Xp1 * e.dy) {
              part = 0;
            } else {
              // the crossings from the canonical endpoint nearer the rows, in float32 (FXP's float setup)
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
              part = int64_t(std::floor(v * 65536.f + 0.5f));
            }
            A += e.dir * part;
          }
          c.cov = cov_of(A, rule);
          c.bits = 0;
          for (int j = 0; j < 4; ++j)
            if (cover(winding(ed, Xp0 + sxq[pos[j]], Yp0 + syq[pos[j]]), rule)) c.bits |= 1u << j;
          return true;
        };
        for (size_t j = 0; j < kn; ++j) {
          Cover& c = covers[j];
          if (!c.touched) continue;
          bool area = false;
          if (!complex && c.touched == 1)
            sources(steps[j], [&](size_t i) { if (touches[i]) area = exact(i, c); });
          if (area && !extra) continue;
          c.M = ~0ull;
          sources(steps[j], [&](size_t i) { if (touches[i]) c.M &= samples(i); });
          if (area) continue;
          c.cov = uint32_t(std::popcount(c.M)) * 1024u;
          c.bits = 0;
          for (int k = 0; k < 4; ++k) c.bits |= unsigned((c.M >> pos[k]) & 1) << k;
        }
        walk.start(complex, based);
        for (size_t j = 0; j < kn; ++j) {
          const Step& st = steps[j];
          if (st.kind == Step::Begin) walk.begin();
          if (st.kind == Step::Mask) walk.mask();
          if (st.kind == Step::End) walk.end(groups.ends[groups.end_of(st.at, st.taken)]);
          if (st.kind != Step::Draw) continue;
          const Cover& c = covers[j];
          if (extra && !complex && c.touched) {
            const unsigned q = unsigned(ly * 16 + lx);
            extra->words[q >> 5] |= 1u << (q & 31);
            extra->words.push_back(uint32_t(c.M));
            extra->words.push_back(uint32_t(c.M >> 32));
          }
          if (edged(st)) {
            const size_t q = j * 256 + size_t(ly * 16 + lx);
            if (!c.touched) kst[q] = c.cov ? 1 : 0;
            else if (complex) kst[q] = 3, kval[q] = c.M;
            else kst[q] = 2, kval[q] = uint64_t(c.cov) | (uint64_t(c.bits) << 17);
          }
          if (!c.cov && !c.bits && !c.M) continue;
          const WalkPaint paint = walk_paint(paint_of(st), parts, px, py);
          if (complex) walk.samples(paint, c.M);
          else walk.area(paint, c.cov, c.bits);
        }
        const size_t pixel = size_t(py) * W + px;
        out.pixels[pixel] = pack(walk.color(), walk.keep());
        out.entity[pixel] = walk.entity();
      }
    if (kn > 0) {
      std::vector<uint32_t>& r = recs[size_t(ti)];
      const bool cxf = ne >= (sampled ? 1 : 2);
      r.push_back(uint32_t(kn));
      r.push_back((cxf ? kHasComplex : 0) | (sampled ? kSampled : 0));
      if (cxf)
        for (int k = 0; k < 4; ++k) r.push_back(uint32_t(kcx[k])), r.push_back(uint32_t(kcx[k] >> 32));
      for (const Step& st : steps)
        r.push_back(st.kind != Step::Draw ? kBorder | uint32_t(st.kind) << kBorderShift | (st.kind == Step::End ? groups.end_of(st.at, st.taken) : 0)
                                          : groups.paint_of(entry(st).draw, st.taken) | (edged(st) ? kEdged : 0u) | (opaque_solid(st) ? kOpaqueSolid : 0u));
      const size_t tab = r.size();
      r.resize(tab + 8 * ne, 0);
      for (size_t j = 0, e = 0; j < kn; ++j) {
        if (!edged(steps[j])) continue;
        for (int c = 0; c < 8; ++c) {
          uint32_t rw[2] = {0, 0};
          for (int h = 0; h < 2; ++h)
            for (int lx = 0; lx < 16; ++lx) {
              const uint8_t k = kst[j * 256 + size_t((2 * c + h) * 16 + lx)];
              if (k == 1) rw[h] |= 1u << lx;
              if (k >= 2) rw[h] |= 1u << (16 + lx);
            }
          if ((rw[0] | rw[1]) == 0) continue;
          r[tab + 8 * e + size_t(c)] = offset(r.size());
          r.push_back(rw[0]), r.push_back(rw[1]);
          for (int p = 32 * c; p < 32 * c + 32; ++p) {
            const uint8_t k = kst[j * 256 + size_t(p)];
            const uint64_t v = kval[j * 256 + size_t(p)];
            if (k == 2) r.push_back(uint32_t(v));
            if (k == 3) r.push_back(uint32_t(v)), r.push_back(uint32_t(v >> 32));
          }
        }
        ++e;
      }
    }
  });
  out.words.clear();
  for (size_t i = 0; i < recs.size(); ++i) {
    const auto& r = recs[i];
    offset(out.words.size() + r.size());
    out.index[i].offset = offset(out.words.size());
    out.index[i].length = offset(r.size());
    out.words.insert(out.words.end(), r.begin(), r.end());
  }
}

FlatValue composite_solids(Record entries, const Paints& paints) {
  const GroupTable none;
  PixelWalk walk({});
  walk.start(false, paints.base);
  for (const uint32_t e : entries) {
    if (e >= kBorder) {
      step(walk, e, paints.groups ? *paints.groups : none);
      continue;
    }
    const uint32_t at = e & kIndexMask;
    if (e & kEdged || at >= paints.size() || paints[at].kind() != PAINT_SOLID) throw std::invalid_argument("coverage2d: not a solid");
    walk.area(walk_paint(paints[at], paints, 0, 0), 65536, 15);
  }
  return {pack(walk.color(), walk.keep()), walk.entity()};
}

namespace {

// Walks a record's pixels in paint order and hands them to `sink(x, y, same, walk, split)`: the pixels x + k of the row
// y whose bit k is set in `same`, which all have the walk's value; an empty tile's only where the step lies on a base.
// Pixels of a row without an edge that the same draws of one colour each cover are walked once. This also checks that a stored record is sufficient: no flatten, winding, cut or classification
// here. With `split`, a pixel that one edge meets is walked as two fragments, the samples of kInside inside it and the
// others outside, which weigh by the edge's coverage (`split` of the sink, 2^-16) and not by their count; of any other
// pixel it is kByCount.
constexpr uint64_t kInside = 0xffffffffu;
constexpr uint32_t kByCount = UINT32_MAX;
template <class Sink>
void walk_record(Coverage coverage, const Paints& paints, bool split, Sink&& sink) {
  const GroupTable none;
  const GroupTable& groups = paints.groups ? *paints.groups : none;
  const int w = coverage.width, h = coverage.height;
  if (w <= 0 || h <= 0 || w > kGridLimit || h > kGridLimit)
    throw std::invalid_argument("coverage2d: invalid replay size");
  const int cols = (w + 15) / 16;
  if (coverage.index.size() != size_t(cols) * ((h + 15) / 16))
    throw std::invalid_argument("coverage2d: incomplete directory");
  const auto& pos = t0::standard_pattern().bits;
  PixelWalk walk({uint8_t(pos[0]), uint8_t(pos[1]), uint8_t(pos[2]), uint8_t(pos[3])});
  struct Cursor {
    const uint32_t* rows = nullptr;
    const uint32_t* data = nullptr;
    uint32_t entry = 0;
  };
  std::vector<Cursor> list;
  for (size_t tile = 0; tile < coverage.index.size(); ++tile) {
    auto words = canonical(coverage.tile(tile));
    const int left = int(tile % cols) * 16, top = int(tile / cols) * 16;
    const uint32_t in_frame = (1u << std::min(16, w - left)) - 1;
    if (words.empty()) {
      walk.start(false, paints.base);
      if (paints.base)
        for (int y = top; y < std::min(top + 16, h); ++y) sink(left, y, in_frame, walk, 65536u);
      continue;
    }
    const auto* cx = words[1] & kHasComplex ? words.data() + 2 : nullptr;
    const auto* entry = words.data() + (cx ? 10 : 2);
    const auto* read = entry + words[0];
    list.assign(words[0], {});
    bool even = true;  // each draw has one colour
    for (auto& cmd : list) {
      const uint32_t e = cmd.entry = *entry++;
      if (e >= kBorder) continue;
      if ((e & kIndexMask) >= paints.size()) throw std::invalid_argument("coverage2d: draw index");
      const Paint& paint = paints[e & kIndexMask];
      const bool opaque = paint.opaque();
      even &= paint.kind() == PAINT_SOLID;
      if ((paint.plain() && paint.color[3] == 0) || (!(e & kEdged) && bool(e & kOpaqueSolid) != opaque))
        throw std::invalid_argument("coverage2d: stale visibility or opaque cut");
      if (e & kEdged) {
        cmd.rows = read;
        cmd.data = read += 16;
        for (int y = 0; y < 16; ++y) {
          const uint32_t touched = cmd.rows[y] >> 16;
          const uint32_t complex = cx ? cx[y/2] >> (16*(y%2)) : 0;
          read += std::popcount(touched) + std::popcount(touched & complex);
        }
      }
    }
    uint32_t done = 0;  // of this row
    for (int q = 0; q < 256; ++q) {
      const int x = left + q%16, y = top + q/16;
      if (q%16 == 0) done = 0;
      if (done >> (q%16) & 1) continue;
      uint32_t same = 1u << (q%16);
      if (even) {
        uint32_t alike = 0xffff, met = 0;
        for (const Cursor& c : list) {
          if (!c.rows) continue;
          const uint32_t row = c.rows[q/16];
          alike &= row >> (q%16) & 1 ? row : ~row, met |= row >> 16;
        }
        if (!(met & same)) same = alike & ~met & 0xffff;
      }
      done |= same;
      const bool complex = cx && ((cx[q/32] >> (q%32)) & 1);
      const bool two = split && !complex && std::ranges::any_of(list, [&](const Cursor& c) { return c.rows && c.rows[q/16] >> (16 + q%16) & 1; });
      uint32_t inside = kByCount;
      walk.start(complex || two, paints.base);
      for (auto& cmd : list) {
        if (cmd.entry >= kBorder) {
          step(walk, cmd.entry, groups);
          continue;
        }
        const uint32_t row = cmd.rows ? cmd.rows[q/16] : 0xffff, draw = cmd.entry & kIndexMask;
        const bool touched = row & (1u << (16 + q%16));
        if (!touched && !(row & (1u << (q%16)))) continue;
        const WalkPaint paint = walk_paint(paints[draw], paints, x, y);
        if (touched && complex) {
          walk.samples(paint, cmd.data[0] | (uint64_t(cmd.data[1]) << 32));
          cmd.data += 2;
        } else if (touched) {
          const uint32_t v = *cmd.data++;
          if (two) inside = v & 0x1ffff, walk.samples(paint, kInside);
          else walk.area(paint, v & 0x1ffff, v >> 17);
        } else if (complex || two) walk.samples(paint, ~0ull);
        else walk.area(paint, 65536, 15);
      }
      if (y < h && (same &= in_frame)) sink(left, y, same, walk, inside);
    }
  }
}

}  // namespace

bool layers_alone(Record tile, const Paints& paints) {
  if (tile.empty() || !tile[0] || tile[1] & kHasComplex) return false;
  return std::ranges::all_of(tile.subspan(2, tile[0]), [&](uint32_t entry) {
    return entry < kBorder && !(entry & kEdged) && (paints[entry & kIndexMask].what & 255u) == PAINT_LAYER;
  });
}

namespace {
uint32_t fixed(float v) { return (std::bit_cast<uint32_t>(v + 1.f) - 0x3f800000u) << 1; }  // [0, 1] to 2^-24
// As coverage_layers composites such a tile (coverage2d_levels.slang): in binary32 from the front, up to the first that
// lets nothing through.
void lay_front_first(Coverage coverage, size_t t, const Paints& paints, Overlay& out) {
  const Record tile = coverage.tile(t);
  const size_t across = size_t(coverage.width + 15) / 16, W = size_t(coverage.width), H = size_t(coverage.height);
  for (size_t y = t / across * 16; y < std::min(t / across * 16 + 16, H); ++y)
    for (size_t x = t % across * 16; x < std::min(t % across * 16 + 16, W); ++x) {
      std::array<float, 3> color{};
      float left = 1;
      uint32_t entity = PixelWalk::kNobody;
      for (size_t j = tile[0]; j != 0 && left > 0;) {
        const Paint& p = paints[tile[2 + --j] & kIndexMask];
        const auto v = paints.pictures[p.gradient].layer->at(int(x), int(y));
        const float alpha = v[3] * p.color[3];
        if (alpha == 0) continue;
        if (entity == PixelWalk::kNobody) entity = p.entity;
        for (size_t k = 0; k < 3; ++k) color[k] += left * (v[p.what & PICTURE_COLOUR ? k : 3] * p.color[k]);
        left *= 1.f - alpha;
      }
      if (paints.base && left > 0) {
        for (size_t k = 0; k < 3; ++k) color[k] += left * (float((*paints.base)[k]) * 0x1p-24f);
        left = 0;
      }
      C4 c;
      for (size_t k = 0; k < 3; ++k) c[k] = fixed(std::clamp(color[k], 0.f, 1.f));
      c[3] = fixed(1.f - left);
      out.pixels[y * W + x] = pack(c, {left, left, left, left});
      out.entity[y * W + x] = entity == PixelWalk::kNobody ? 0 : entity;
    }
}
}  // namespace

Overlay replay(Coverage coverage, const Paints& paints) {
  Overlay out;
  if (coverage.width > 0 && coverage.height > 0) out.pixels.resize(size_t(coverage.width) * size_t(coverage.height));
  out.entity.resize(out.pixels.size());
  walk_record(coverage, paints, false, [&](int x, int y, uint32_t same, const PixelWalk& walk, uint32_t) {
    const Y5 value = pack(walk.color(), walk.keep());
    for (; same; same &= same - 1) {
      const size_t pixel = size_t(y) * size_t(coverage.width) + size_t(x + std::countr_zero(same));
      out.pixels[pixel] = value;
      out.entity[pixel] = walk.entity();
    }
  });
  for (size_t t = 0; t < coverage.index.size(); ++t)
    if (layers_alone(coverage.tile(t), paints)) lay_front_first(coverage, t, paints, out);
  return out;
}

Cells cells_of(Coverage coverage, const Paints& paints, const CellMean& how) {
  Cells out;
  out.width = uint32_t(coverage.width), out.height = uint32_t(coverage.height), out.colour = how.colour;
  out.words.resize(size_t(out.pitch()) * out.height);
  const auto sixteen = [](uint32_t v) { return uint32_t((uint64_t(v) * 65535 + (1u << 23)) >> 24); };
  const bool linear = how.colour && how.linear;
  walk_record(coverage, paints, linear, [&](int left, int y, uint32_t same, const PixelWalk& walk, uint32_t inside) {
    C4 c;
    if (how.points) {
      for (size_t k = 0; k < 4; ++k) c[k] = uint32_t((1 - double(walk.keep()[k])) * 65535 + .5);
    } else if (!linear) {
      c = walk.color();
      for (uint32_t& v : c) v = sixteen(v);
    } else {
      std::array<uint64_t, 4> lit{}, sum{};
      const auto add = [&](const C4& of, uint32_t weight) {
        const C4 l = to_linear(of);
        for (size_t k = 0; k < 4; ++k) lit[k] += uint64_t(sixteen(l[k])) * weight, sum[k] += uint64_t(of[k]) * weight;
      };
      if (const Frags* f = walk.fragments()) {
        for (int k = 0; k < kFragments; ++k)
          if (const uint64_t m = f->fm[k])
            add(f->fc[k], inside == kByCount ? uint32_t(std::popcount(m)) << 10 : (m & kInside ? inside : 0) + (m & ~kInside ? 65536 - inside : 0));
      } else add(walk.color(), 65536);
      for (size_t k = 0; k < 4; ++k) c[k] = uint32_t((lit[k] + 32768) >> 16);
      if (how.encoded) {
        C4 mean;
        for (size_t k = 0; k < 4; ++k) mean[k] = uint32_t((sum[k] + 32768) >> 16);
        mean = to_linear(mean);
        for (size_t k = 0; k < 4; ++k) c[k] = uint32_t((uint64_t(sixteen(mean[k])) * how.encoded + uint64_t(c[k]) * (65536 - how.encoded) + 32768) >> 16);
      }
    }
    uint32_t* row = out.words.data() + size_t(y) * out.pitch();
    if (!(c[0] | c[1] | c[2] | c[3])) return;
    for (; same; same &= same - 1) {
      const int x = left + std::countr_zero(same);
      if (!out.colour) row[x / 2] |= c[3] << (16 * (x & 1));
      else row[2 * x] = c[0] | c[1] << 16, row[2 * x + 1] = c[2] | c[3] << 16;
    }
  });
  return out;
}

}  // namespace palladion::render::coverage2d
