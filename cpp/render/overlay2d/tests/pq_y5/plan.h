// Private single-step Hybrid64 trial, 64x4, fixed pattern and tolerance.
// The caller holds all path storage immutable through the last comparison.
// Bounds and strip remapping from the CPU study at 2c38c9eb6.
#pragma once
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <vector>

#include "palladion/render/tier0/resolve.h"

namespace palladion::pq {
using namespace render::tier0;
using curve::Affine;

inline void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

struct Box {
  int l, t, r, b;  // half open, in wide tiles
  bool hits(Box o) const {
    return std::max(l, o.l) < std::min(r, o.r) && std::max(t, o.t) < std::min(b, o.b);
  }
};

inline Box bounds(const Draw& d, Box limit, int width) {
  if (!d.color[3] || d.path->empty()) return {};
  curve::Bounds b;
  for (auto q : d.path->points()) {
    auto p = d.transform.apply(q);
    if (!(std::abs(p.x) <= 16384 && std::abs(p.y) <= 16384)) return limit;
    b.add(p.x, p.y);
  }
  // Bucket y range is the builder's own control bounds. In x, allow a
  // full pixel for rounded vertices, piece interpolation and j0/j1 guards.
  // See 2c38c9eb6 geometry.md for the range restriction and the closed-winding argument.
  auto edge = [](float v, int n, int last) {
    return std::clamp(int(std::floor(v / n)), 0, last);
  };
  return {edge(b.x0 - 1, width, limit.r), edge(b.y0, 4, limit.b),
          edge(b.x1 + 1 + width, width, limit.r), edge(b.y1 + 4, 4, limit.b)};
}

struct Frame {
  DisplayList list;
  Affine camera;  // composed into every draw already; invalidate as a unit
};


// Original wide tile -> position in the packed override, or read base.
// A zero-command clear has a set bit and a real packed output.
struct Rank {
  struct Block { unsigned mask = 0, before = 0; };
  static_assert(sizeof(Block) == 8);
  std::vector<Block> blocks;
  explicit Rank(size_t cells, const std::vector<unsigned>& ids) : blocks((cells + 31) / 32) {
    for (size_t k = 0; k < ids.size(); ++k) {
      unsigned i = ids[k];
      if (i >= cells || (k && ids[k-1] >= i)) throw std::runtime_error("unsorted rank");
      blocks[i/32].mask |= 1u << (i%32);
    }
    unsigned n = 0;
    for (auto& b : blocks) {
      b.before = n;
      n += std::popcount(b.mask);
    }
    require(n == ids.size(), "duplicate tile");
  }
  int find(unsigned i) const {
    auto b = blocks[i / 32];
    unsigned bit = 1u << (i % 32);
    if (!(b.mask & bit)) return -1;
    return int(b.before + std::popcount(b.mask & (bit - 1)));
  }
};

inline void append_tile(StripBuffer& b, std::vector<unsigned>& slots, const uint32_t* h,
                        const std::vector<uint32_t>& commands, const std::vector<uint32_t>& data,
                        const std::vector<Paint>& paints) {
  unsigned i = unsigned(b.tiles.size()/4);
  b.tiles.insert(b.tiles.end(), {unsigned(b.commands.size() / 2), h[1], 0, h[3]});
  (h[3] ? b.complex : b.simple).push_back(i);
  for (unsigned j = h[0]; j < h[0] + h[1]; ++j) {
    unsigned c = commands[2*j], p = c >> 16, op = c & 15u;
    auto& local = slots.at(p);
    if (local == ~0u) {
      local = unsigned(b.paints.size());
      b.paints.push_back(paints.at(p));
    }
    b.commands.push_back((local << 16) | (c & 65535u));
    b.commands.push_back(op == kOpFill ? 0 : unsigned(b.data.size()));
    if (op != kOpFill) {
      require(op == kOpAlpha || op == kOpMask, "unknown op");
      unsigned n = (1 + ((c >> 10) & 63u) - ((c >> 4) & 63u)) * (op == kOpMask ? 8 : 2);
      size_t off = h[2] + commands[2*j+1];
      require(off + n <= data.size(), "command data");
      b.data.insert(b.data.end(), data.begin() + off, data.begin() + off + n);
    }
  }
}

// Build a stand-alone, ordinary one-tile-wide strip. Preserve local x,
// masks, paint order, complex bits and samples. The shader need not know
// where these tiles will be read. No original address survives the copy.
inline StripBuffer compact(const StripBuffer& s, const std::vector<unsigned>& ids,
                           const std::vector<Paint>* rebound = nullptr) {
  StripBuffer b;
  b.width = b.wide_w = s.wide_w;
  b.height = kTileRows * int(ids.size());
  b.tiles_x = 1;
  b.tiles_y = int(ids.size());
  b.positions = s.positions;
  b.sample_bits = s.sample_bits;
  b.mode = s.mode;
  std::vector<unsigned> slots(s.paints.size(), ~0u);
  for (unsigned i = 0; i < ids.size(); ++i) {
    auto h = s.tiles.data() + kTileWords * ids[i];
    append_tile(b, slots, h, s.commands, s.data, rebound ? *rebound : s.paints);
  }
  return b;
}


enum class Route { Fresh, Same, Repaint, Local };
struct Plan {
  Route route = Route::Same;
  DisplayList selected;
  std::vector<unsigned> dirty;
  std::vector<uint64_t> columns;  // selected draw's conservative wide columns
};

inline bool same_path(const curve::Path* x, const curve::Path* y) {
  return x == y || (x->verbs() == y->verbs() && x->points().size() == y->points().size() &&
      (x->points().empty() || !std::memcmp(x->points().data(), y->points().data(),
                                          x->points().size() * sizeof(curve::Point))));
}

// Screen-space linear contours only. Mark every possible edge cell (even
// if no coverage command is emitted) and carry the Hybrid gap winding to
// the other cells. All four-pixel rows share one width-sized bit mask.
struct Outline {
  std::vector<int> delta;
  std::vector<uint64_t> edges;
  static uint64_t mask(int l, int r) { return (uint64_t(1)<<r) - (uint64_t(1)<<l); }
  enum Result { BoxOnly, Refine, Exhausted };

  Result scan(const Draw& d, Box box, Box view, size_t& work, size_t budget) {
    size_t cells = size_t(box.r-box.l)*(box.b-box.t);
    if (cells < size_t(view.r*view.b)/64) return BoxOnly;
    auto& path = *d.path;
    if (path.verbs().size() > budget-work) return Exhausted;
    work += path.verbs().size();
    for (auto v : path.verbs())
      if (v == curve::Verb::Cubic || v == curve::Verb::Quad) return BoxOnly;
    if (cells > budget-work) return Exhausted;
    work += cells;
    int stride = box.r-box.l;
    delta.assign(cells, 0);
    edges.assign(box.b-box.t, 0);
    auto valid = [](curve::Point p) {
      return std::abs(p.x) <= 16384 && std::abs(p.y) <= 16384;
    };
    auto segment = [&](curve::Point p, curve::Point q) {
      if (p == q) return true;
      int dir = p.y <= q.y ? 1 : -1;
      if (dir < 0) std::swap(p,q);
      int t = std::max(box.t, int(std::floor(p.y/4)));
      int b = std::min(box.b, int(std::floor(q.y/4))+1);
      auto col = [&](float x) { return std::clamp(int(std::floor(x/64)), 0, view.r); };
      int l = col(std::min(p.x,q.x)-1);
      int r = col(std::max(p.x,q.x)+1+64);
      for (int j=t; j<b; ++j) {
        if (work == budget) return false;
        ++work;
        edges[j-box.t] |= mask(l,r);
        // Same half-open k=0 test as make_pieces at the first pixel
        // of the row. The whole guarded x span is already marked.
        float sample = 4*j + standard_pattern().y[0];
        if (p.y <= sample && sample < q.y && r < box.r)
          delta[(j-box.t)*stride + r-box.l] += dir;
      }
      return true;
    };
    auto pts = path.points().data();
    curve::Point first{}, cur{};
    bool open = false;
    for (auto v : path.verbs()) {
      if (v != curve::Verb::Line) {
        if (open && !segment(cur,first)) return Exhausted;
        open = false;
        if (v == curve::Verb::Close) { cur = first; continue; }
      }
      auto p = d.transform.apply(*pts++);
      if (!valid(p)) return BoxOnly;
      if (v == curve::Verb::Move) first = p;
      else {
        if (!segment(cur,p)) return Exhausted;
        open = true;
      }
      cur = p;
    }
    if (open && !segment(cur,first)) return Exhausted;
    for (int y=0; y<box.b-box.t; ++y) {
      int winding = 0;
      for (int x=0; x<stride; ++x) {
        winding += delta[y*stride+x];
        if (d.rule == FillRule::EvenOdd ? (winding%2 != 0) : winding != 0)
          edges[y] |= uint64_t(1) << (x+box.l);
      }
    }
    return Refine;
  }
};

// Policy B. A matched draw cannot be moved across another match. Every
// other draw, even a disappearing or reordered one, dirties its own support.
struct Change {
  const char* reason = "none";
  size_t old_dirty = 0, new_dirty = 0, geom = 0, probes = 0, outline = 0;
};

inline bool active(const Draw& d) { return d.color[3] && !d.path->empty(); }
inline bool geometry(const Draw& x, const Draw& y) {
  return x.rule == y.rule && x.transform == y.transform && same_path(x.path, y.path);
}

inline std::optional<Plan> decide(const Frame& base, const StripBuffer& pinned, const Frame& next,
                                  unsigned max_extent, bool ids = false, Change* record = nullptr) {
  Change local;
  auto& log = record ? *record : local;
  auto decline = [&](const char* why) -> std::optional<Plan> {
    log.reason = why;
    return {};
  };
  const auto& a = base.list;
  const auto& b = next.list;
  if (ids || base.camera != next.camera || a.width != b.width || a.height != b.height)
    return decline("header");
  constexpr int width = 64;
  Box screen{0, 0, (a.width + width - 1) / width, (a.height + 3) / 4};
  if (screen.r > 63) return decline("width");
  size_t cells = size_t(screen.r)*screen.b;
  const size_t limit = std::min<size_t>(cells-1, max_extent/4);
  const auto &x = a.draws, &y = b.draws;
  Plan result;
  result.selected = {b.width, b.height, {}};
  std::vector<size_t> old, changed;
  std::vector<bool> repaint;
  if (x.size() == y.size()) {
    log.reason = "slots";
    for (size_t i = 0; i < x.size(); ++i) {
      bool ax = active(x[i]), ay = active(y[i]);
      // Keep the recipe-backed diagnostic's conservative refusal when
      // paint slots appear or disappear. The no-recipe arm rebuilds both supports.
      if (ax != ay && !pinned.tiles.empty()) return decline("activity");
      if (!ax && !ay) continue;
      bool moved = ax != ay || !geometry(x[i], y[i]);
      bool paint = x[i].color != y[i].color || x[i].entity != y[i].entity;
      log.geom += moved;
      if (ay) repaint.push_back(paint);
      if (moved || paint) {
        if (ax) old.push_back(i);
        if (ay) changed.push_back(i);
      }
    }
    if (!log.geom && old.empty()) return result;
  } else {
    log.reason = "splice";
    auto match = [](const Draw& d, const Draw& e) {
      return d.entity == e.entity && d.color == e.color && geometry(d,e);
    };
    size_t left = 0, u = x.size(), v = y.size();
    while (left < std::min(u,v) && match(x[left], y[left])) ++left;
    while (left < u && left < v && match(x[u-1], y[v-1])) { --u; --v; }
    for (auto i=left; i<u; ++i) if (active(x[i])) old.push_back(i);
    for (auto i=left; i<v; ++i) if (active(y[i])) changed.push_back(i);
  }
  log.old_dirty = old.size();
  log.new_dirty = changed.size();
  if (x.size() == y.size() && !log.geom) {
    // Without a complete incidence recipe an empty scan proves nothing.
    if (pinned.width != a.width || pinned.height != a.height ||
        pinned.wide_w != width || pinned.tiles.size() != cells*kTileWords)
      return decline("recipe");
    result.route = Route::Repaint;
    for (unsigned i = 0; i < pinned.tiles.size()/kTileWords; ++i) {
      auto h = pinned.tiles.data() + i*kTileWords;
      for (unsigned j = h[0]; j < h[0]+h[1]; ++j)
        if (repaint.at(pinned.commands[2*j] >> 16)) {
          if (result.dirty.size() == limit) return decline("paint_extent");
          result.dirty.push_back(i);
          break;
        }
    }
    if (result.dirty.empty()) result.route = Route::Same;
    return result;
  }
  if (log.geom && log.geom == y.size()) return decline("all_geometry");

  // One 64-bit occupancy word per strip row, independent of how many
  // changed objects overlap. Budget row probes, not pairwise box tests.
  std::vector<uint64_t> rows(screen.b);
  auto mask = [](Box box) { return (uint64_t(1) << box.r) - (uint64_t(1) << box.l); };
  size_t probes = 8*cells + x.size()+y.size();
  size_t n = 0;
  Outline outline;
  auto& work = log.outline;
  auto mark = [&](const Draw& d) {
    auto box = bounds(d, screen, width);
    auto kind = outline.scan(d, box, screen, work, 32*cells);
    if (kind == Outline::Exhausted) return false;
    for (int r=box.t; r<box.b; ++r) {
      if (++log.probes > probes) return false;
      auto bits = kind == Outline::Refine ? outline.edges[r-box.t] : mask(box);
      n += std::popcount(bits & ~rows[r]);
      if (n > limit) return false;
      rows[r] |= bits;
    }
    return true;
  };
  for (auto i : old) if (!mark(x[i])) return decline(n > limit ? "extent" : "mark");
  for (auto i : changed) if (!mark(y[i])) return decline(n > limit ? "extent" : "mark");
  if (!n) return result;
  size_t active_draws = 0;
  for (const auto& d : y) {
    if (!active(d)) continue;
    ++active_draws;
    auto box = bounds(d, screen, width);
    auto bits = mask(box);
    for (int r=box.t; r<box.b; ++r) {
      if (++log.probes > probes) return decline("intersect");
      if (rows[r] & bits) {
        result.selected.draws.push_back(d);
        result.columns.push_back(bits);
        break;
      }
    }
  }
  if (active_draws && result.selected.draws.size() == active_draws) {
    if (n > cells/4) return decline("all_selected");
    log.reason = "full_prep";
  }
  result.dirty.reserve(n);
  for (int r=0; r<screen.b; ++r)
    for (auto bits=rows[r]; bits; bits &= bits-1)
      result.dirty.push_back(r*screen.r + std::countr_zero(bits));
  result.route = Route::Local;
  return result;
}

inline StripBuffer fresh(StripBuilder& builder, const DisplayList& list) {
  StripBuffer out;
  builder.build(list, {}, out);
  return out;
}

inline StripBuffer override_tiles(StripBuilder& builder, const Plan& p, const StripBuffer& dense,
                                  const DisplayList& next) {
  if (p.route == Route::Local) return compact(fresh(builder, p.selected), p.dirty);
  require(p.route == Route::Repaint, "expected override");
  // Reference the immutable coverage and bind the current paints without
  // copying any of the old mask or command arrays.
  std::vector<Paint> paints;
  for (auto& d : next.draws) {
    if (d.path->empty() || d.color[3] == 0) continue;
    auto& q = paints.emplace_back();
    q.entity = d.entity;
    q.flags = d.color[3] == 1 ? kPaintOpaque : 0;
    for (int c = 0; c < 4; ++c) {
      q.color[c] = d.color[c] == 0 ? 0 : d.color[c];
      q.fixed[c] = to_fixed(q.color[c]);
    }
  }
  require(paints.size() == dense.paints.size(), "repaint slot mismatch");
  return compact(dense, p.dirty, &paints);
}
} // namespace palladion::pq
