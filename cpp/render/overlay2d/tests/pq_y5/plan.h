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
    for (unsigned i : ids) blocks.at(i / 32).mask |= 1u << (i % 32);
    unsigned n = 0;
    for (auto& b : blocks) {
      b.before = n;
      n += std::popcount(b.mask);
    }
    require(n == ids.size(), "duplicate tile");
    size_t k = 0;
    for (unsigned i = 0; i < cells; ++i) {
      bool set = k < ids.size() && ids[k] == i;
      require(find(i) == (set ? int(k) : -1), "bad rank");
      k += set;
    }
  }
  int find(unsigned i) const {
    auto b = blocks[i / 32];
    unsigned bit = 1u << (i % 32);
    if (!(b.mask & bit)) return -1;
    return int(b.before + std::popcount(b.mask & (bit - 1)));
  }
};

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
    b.tiles.insert(b.tiles.end(), {unsigned(b.commands.size() / 2), h[1], 0, h[3]});
    (h[3] ? b.complex : b.simple).push_back(i);
    for (unsigned j = h[0]; j < h[0] + h[1]; ++j) {
      unsigned c = s.commands[2*j], p = c >> 16, op = c & 15u;
      auto& local = slots.at(p);
      if (local == ~0u) {
        local = unsigned(b.paints.size());
        b.paints.push_back(rebound ? rebound->at(p) : s.paints[p]);
      }
      b.commands.push_back((local << 16) | (c & 65535u));
      b.commands.push_back(op == kOpFill ? 0 : unsigned(b.data.size()));
      if (op != kOpFill) {
        require(op == kOpAlpha || op == kOpMask, "unknown op");
        unsigned n = (1 + ((c >> 10) & 63u) - ((c >> 4) & 63u)) * (op == kOpMask ? 8 : 2);
        size_t off = h[2] + s.commands[2*j+1];
        require(off + n <= s.data.size(), "command data");
        b.data.insert(b.data.end(), s.data.begin() + off, s.data.begin() + off + n);
      }
    }
  }
  return b;
}


enum class Route { Fresh, Same, Repaint, Local };
struct Plan {
  Route route = Route::Same;
  DisplayList selected;
  std::vector<unsigned> dirty;
};

inline bool same_path(const curve::Path* x, const curve::Path* y) {
  return x == y || (x->verbs() == y->verbs() && x->points().size() == y->points().size() &&
      (x->points().empty() || !std::memcmp(x->points().data(), y->points().data(),
                                          x->points().size() * sizeof(curve::Point))));
}

// One decision for all routes. No admission by object count or visual
// similarity. The current request either proves its relation to the
// complete source or builds fresh. A changed camera refuses before a scan.
inline std::optional<Plan> decide(const Frame& base, const StripBuffer& pinned, const Frame& next,
                                  unsigned max_extent, bool ids = false) {
  const auto& a = base.list;
  const auto& b = next.list;
  if (ids || base.camera != next.camera || a.width != b.width || a.height != b.height ||
      a.draws.size() != b.draws.size()) return {};
  constexpr int width = 64;
  Box screen{0, 0, (a.width + width - 1) / width, (a.height + 3) / 4};
  std::vector<size_t> changed;
  std::vector<bool> repaint;
  bool moved = false;
  for (size_t i = 0; i < a.draws.size(); ++i) {
    const auto &x = a.draws[i], &y = b.draws[i];
    if (x.entity != y.entity || x.rule != y.rule || x.path->empty() != y.path->empty() ||
        (x.color[3] == 0) != (y.color[3] == 0)) return {};
    if (x.path->empty() || !x.color[3]) continue;
    repaint.push_back(x.color != y.color);
    bool diff = x.transform != y.transform || !same_path(x.path, y.path);
    moved |= diff;
    if (diff || repaint.back()) changed.push_back(i);
  }
  Plan result;
  result.selected = {a.width, a.height, {}};
  if (changed.empty()) return result;
  auto finish = [&]() -> std::optional<Plan> {
    if (result.dirty.size() > max_extent / 4 || result.dirty.size() >= size_t(screen.r) * screen.b)
      return {};
    if (result.dirty.empty()) result.route = Route::Same;
    return std::move(result);
  };
  if (!moved) {
    result.route = Route::Repaint;
    // CPU incidence scan only. No shared command recipe on the device.
    for (unsigned i = 0; i < pinned.tiles.size() / kTileWords; ++i) {
      auto h = pinned.tiles.data() + i * kTileWords;
      for (unsigned j = h[0]; j < h[0] + h[1]; ++j)
        if (repaint.at(pinned.commands[2*j] >> 16)) {
          result.dirty.push_back(i);
          break;
        }
    }
    return finish();
  }
  if (changed.size() == a.draws.size()) return {};
  result.route = Route::Local;
  std::vector<Box> saved;
  for (auto& d : a.draws) saved.push_back(bounds(d, screen, width));

  std::vector<Box> damage;
  auto current = saved;
  for (auto i : changed) {
    current[i] = bounds(b.draws[i], screen, width);
    damage.push_back(saved[i]);
    damage.push_back(current[i]);
  }
  // No quadratic tail under distributed edits. Spend at most one full
  // header grid plus one draw scan on overlap probes; only refuse on
  // exhaustion. This is a work budget, never an equivalence test.
  size_t cells = size_t(screen.r) * screen.b;
  size_t probes = cells + current.size();
  for (auto box : damage) {
    size_t area = size_t(box.r - box.l) * (box.b - box.t);
    if (area > cells) return {};
    cells -= area;
  }
  for (size_t i = 0; i < current.size(); ++i) {
    for (auto box : damage) {
      if (!probes) return {};
      --probes;
      if (current[i].hits(box)) {
        result.selected.draws.push_back(b.draws[i]);
        break;
      }
    }
  }
  if (result.selected.draws.size() == b.draws.size()) return {};
  for (auto box : damage)
    for (int y = box.t; y < box.b; ++y)
      for (int x = box.l; x < box.r; ++x) result.dirty.push_back(y * screen.r + x);
  auto& v = result.dirty;
  std::sort(v.begin(), v.end());
  v.erase(std::unique(v.begin(), v.end()), v.end());
  return finish();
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
