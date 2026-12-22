// A pixel's walk with levels (groups.h), in integers: what the reference and
// the replay of a record share, and what the kernels have to reproduce.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <optional>
#include <stdexcept>
#include <vector>

#include "palladion/render/coverage2d/groups.h"
#include "palladion/render/coverage2d/record.h"
#include "palladion/render/tier0/fixed.h"

namespace palladion::render::coverage2d {
namespace t0 = palladion::render::tier0;

inline C4 scale(const C4& c, uint32_t cov16) {  // c * cov, cov in 2^-16
  if (cov16 >= 65536) return c;
  C4 r;
  for (int k = 0; k < 4; ++k) r[size_t(k)] = t0::mul_fixed(c[size_t(k)], cov16 << 8);
  return r;
}
inline C4 times(const C4& c, uint32_t v) {  // v in 2^-24
  C4 r;
  for (size_t k = 0; k < 4; ++k) r[k] = t0::mul_fixed(c[k], v);
  return r;
}
inline uint32_t luminance(const C4& c) {  // the weights add up to one
  return t0::mul_fixed(c[0], 13933u << 8) + t0::mul_fixed(c[1], 46871u << 8) + t0::mul_fixed(c[2], 4732u << 8);
}

inline C4 put(uint32_t mode, const C4& below, const C4& c) {
  C4 r = blend(mode, below, c);
  for (uint32_t& v : r) v = std::min(v, t0::kFixedOne);
  return r;
}

// A complex pixel's fragments: production's resolve (resolve.cpp), integer throughout.
struct Frags {
  uint64_t fm[kFragments];
  C4 fc[kFragments];
  void reset(const C4& base) {
    for (int f = 0; f < kFragments; ++f) fm[f] = 0, fc[f] = kClear;
    fm[0] = ~0ull, fc[0] = base;
  }
  void opaque(uint64_t M, const C4& c) {
    int same = -1, free_slot = -1;
    for (int f = 0; f < kFragments; ++f) {
      fm[f] &= ~M;
      bool nz = fm[f] != 0;
      if (nz && same < 0 && fc[f] == c) same = f;
      if (!nz && free_slot < 0) free_slot = f;
    }
    int g = same >= 0 ? same : free_slot;
    if (g < 0) {
      uint32_t best = UINT32_MAX;
      for (int f = 0; f < kFragments; ++f) {
        uint32_t d = t0::distance_fixed(fc[f].data(), c.data());
        if (d < best) best = d, g = f;
      }
      t0::mean_fixed(fc[g].data(), uint32_t(std::popcount(fm[g])), c.data(), uint32_t(std::popcount(M)));
      fm[g] |= M;
      return;
    }
    if (g == free_slot) fc[g] = c;
    fm[g] |= M;
  }
  // `make` gives a fragment's colour under M; one that lies across M's border
  // splits, or takes the mean where no slot is free.
  template <class Make>
  void each(uint64_t M, Make&& make) {
    uint32_t occupied = 0;
    for (int f = 0; f < kFragments; ++f)
      if (fm[f]) occupied |= 1u << f;
    uint32_t taken = occupied;
    for (int f = 0; f < kFragments; ++f) {
      if (!((occupied >> f) & 1)) continue;
      uint64_t in = fm[f] & M, out = fm[f] & ~M;
      if (!in) continue;
      C4 nc = make(fc[f]);
      if (!out) {
        fc[f] = nc;
        continue;
      }
      int g = -1;
      for (int k = 0; k < kFragments; ++k)
        if (!((taken >> k) & 1)) {
          g = k;
          break;
        }
      if (g >= 0) {
        taken |= 1u << g;
        fm[g] = in, fc[g] = nc, fm[f] = out;
      } else {
        t0::mean_fixed(fc[f].data(), uint32_t(std::popcount(out)), nc.data(), uint32_t(std::popcount(in)));
      }
    }
  }
  void apply(uint64_t M, const C4& c, uint32_t mode) {
    if (!M) return;
    if (replaces(mode, c)) return opaque(M, c);
    each(M, [&](const C4& below) { return put(mode, below, c); });
  }
  C4 mean() const {
    uint64_t acc[4] = {0, 0, 0, 0};
    for (int f = 0; f < kFragments; ++f)
      for (int k = 0; k < 4; ++k) acc[k] += uint64_t(std::popcount(fm[f])) * fc[f][size_t(k)];
    C4 r;
    for (int k = 0; k < 4; ++k) r[size_t(k)] = uint32_t((acc[k] + 32) >> 6);
    return r;
  }
};

// A draw at a pixel.
struct WalkPaint {
  C4 color;
  float keep;
  uint32_t blend, entity;
  uint32_t level = kNoGroup;   // the innermost isolated group around the draw
  uint32_t handed = kNoGroup;  // the outermost that handed itself over
};

class PixelWalk {
 public:
  PixelWalk(const GroupTable* groups, const std::array<uint8_t, 4>& points) : groups_(groups), points_(points) {}

  void start(bool complex, const std::optional<C4>& base) {
    complex_ = complex;
    levels_.clear();
    push(base.value_or(kClear));
    if (base) levels_[0].keep = {};
    levels_[0].entity = 0;
  }
  // Coverage in 2^-16 and its four point bits, for a simple pixel; the samples
  // for a complex one.
  void area(const WalkPaint& p, uint32_t cov, unsigned bits) {
    Level& at = levels_.back();
    uint32_t mode = p.blend;
    if (cov) {
      const C4 c = handed(scale(p.color, cov), p.level, p.handed, mode);
      at.simple = put(mode, at.simple, c);
    }
    points(p, bits);
  }
  void samples(const WalkPaint& p, uint64_t mask) {
    uint32_t mode = p.blend;
    const C4 c = handed(p.color, p.level, p.handed, mode);
    levels_.back().fr.apply(mask, c, mode);
    unsigned bits = 0;
    for (int j = 0; j < 4; ++j) bits |= unsigned((mask >> points_[size_t(j)]) & 1) << j;
    points(p, bits);
  }
  void begin() { push(kClear); }
  void mask() { push(kClear), levels_.back().mask = true; }
  void end(uint32_t g, uint32_t to) {
    const Group& group = groups_->groups[g];
    std::array<float, 4> let{1, 1, 1, 1};
    const size_t masked = levels_.back().mask ? 1 : 0;  // folding may have taken it off
    if (levels_.size() < 2 + masked) throw std::invalid_argument("coverage2d: an end without its begin");
    Level& top = levels_[levels_.size() - 1 - masked];
    if (masked) {
      const Level& m = levels_.back();
      const auto read = [&](const C4& c) { return group.mask == MaskKind::Alpha ? c[3] : luminance(c); };
      if (complex_) {
        for (int f = 0; f < kFragments; ++f)
          if (m.fr.fm[f]) {
            const uint32_t v = read(m.fr.fc[f]);
            if (v != t0::kFixedOne) top.fr.each(m.fr.fm[f], [&](const C4& c) { return times(c, v); });
          }
      } else {
        top.simple = times(top.simple, read(m.simple));
      }
      for (size_t j = 0; j < 4; ++j) {
        if (group.mask == MaskKind::Alpha) {
          let[j] = 1.f - m.keep[j];
        } else if (!complex_) {
          let[j] = float(luminance(m.simple)) * 0x1p-24f;
        } else {
          for (int f = 0; f < kFragments; ++f)
            if ((m.fr.fm[f] >> points_[j]) & 1) let[j] = float(luminance(m.fr.fc[f])) * 0x1p-24f;
        }
      }
    }
    Level& below = levels_[levels_.size() - 2 - masked];
    uint32_t mode = group.blend;
    const uint32_t last = to == kNoGroup ? g : to;
    const auto shown = [](const C4& c) { return (c[0] | c[1] | c[2] | c[3]) != 0; };
    if (complex_) {
      for (int f = 0; f < kFragments; ++f) {
        if (!top.fr.fm[f]) continue;
        const C4 c = handed(top.fr.fc[f], g, last, mode);
        if (shown(c)) below.fr.apply(top.fr.fm[f], c, mode);
      }
      mode = groups_->groups[last].blend;
    } else {
      const C4 c = handed(top.simple, g, last, mode);
      if (shown(c)) below.simple = put(mode, below.simple, c);
    }
    for (size_t j = 0; j < 4; ++j) {
      float hidden = 1.f - top.keep[j];
      if (masked) hidden *= let[j];
      hide(below.keep[j], hidden, g, last, mode);
    }
    if (top.entity != kNobody && let[0] != 0) below.entity = top.entity;
    levels_.resize(levels_.size() - 1 - masked);
  }

  C4 color() const {
    if (levels_.size() != 1) throw std::invalid_argument("coverage2d: a begin without its end");
    return complex_ ? levels_[0].fr.mean() : levels_[0].simple;
  }
  const std::array<float, 4>& keep() const { return levels_[0].keep; }
  uint32_t entity() const { return levels_[0].entity; }

 private:
  static constexpr uint32_t kNobody = UINT32_MAX;
  struct Level {
    C4 simple;
    Frags fr;
    std::array<float, 4> keep;
    uint32_t entity;
    bool mask;
  };
  void push(const C4& base) {
    Level& l = levels_.emplace_back();
    l.simple = base, l.keep = {1, 1, 1, 1}, l.entity = kNobody, l.mask = false;
    if (complex_) l.fr.reset(base);
  }
  // Through the groups from `from` out to `to`, whose blend mode it takes.
  C4 handed(C4 c, uint32_t from, uint32_t to, uint32_t& mode) const {
    if (to == kNoGroup) return c;
    for (uint32_t g = from;; g = groups_->up[g]) {
      if (g == kNoGroup) throw std::invalid_argument("coverage2d: handed over by no group around it");
      c = times(c, groups_->fixed[g]);
      if (g == to) break;
    }
    mode = groups_->groups[to].blend;
    return c;
  }
  void hide(float& keep, float hidden, uint32_t from, uint32_t to, uint32_t mode) const {
    if (mode == BLEND_PLUS) return;  // it covers nothing
    for (uint32_t g = from;; g = groups_->up[g]) {
      hidden *= groups_->groups[g].opacity;
      if (g == to) break;
    }
    keep *= 1.f - hidden;
  }
  void points(const WalkPaint& p, unsigned bits) {
    Level& at = levels_.back();
    if (bits & 1) at.entity = p.entity;
    for (size_t j = 0; j < 4; ++j) {
      if (!((bits >> j) & 1)) continue;
      if (p.handed != kNoGroup) hide(at.keep[j], 1.f - p.keep, p.level, p.handed, groups_->groups[p.handed].blend);
      else at.keep[j] *= p.keep;
    }
  }

  const GroupTable* groups_;
  std::array<uint8_t, 4> points_;
  std::vector<Level> levels_;
  bool complex_ = false;
};

}  // namespace palladion::render::coverage2d
