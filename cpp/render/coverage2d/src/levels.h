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

// `above`: of colours that are held in units of kAboveWhite. A mask lets through all at most.
inline uint32_t luminance(const C4& c, bool above) { return above ? std::min(luminance(c) << ABOVE_BITS, t0::kFixedOne) : luminance(c); }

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
  std::array<float, 4> keep;
  uint32_t blend, entity;
};

class PixelWalk {
 public:
  explicit PixelWalk(const std::array<uint8_t, 4>& points) : points_(points) {}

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
    if (p.entity == kNobody) return;  // no colour: what lies below isn't even cut by it
    Level& at = levels_.back();
    if (cov) at.simple = put(p.blend, at.simple, scale(p.color, cov));
    points(p, bits);
  }
  void samples(const WalkPaint& p, uint64_t mask) {
    if (p.entity == kNobody) return;  // no colour: what lies below isn't even cut by it
    levels_.back().fr.apply(mask, p.color, p.blend);
    unsigned bits = 0;
    for (int j = 0; j < 4; ++j) bits |= unsigned((mask >> points_[size_t(j)]) & 1) << j;
    points(p, bits);
  }
  void begin() { push(kClear); }
  void mask() { push(kClear), levels_.back().mask = true; }
  void end(const LevelEnd& end) {
    std::array<float, 4> let{1, 1, 1, 1};
    const size_t masked = levels_.back().mask ? 1 : 0;  // folding may have taken it off
    if (levels_.size() < 2 + masked) throw std::invalid_argument("coverage2d: an end without its begin");
    Level& top = levels_[levels_.size() - 1 - masked];
    if (masked) {
      const Level& m = levels_.back();
      const auto read = [&](const C4& c) { return end.mask == MaskKind::Alpha ? c[3] : luminance(c, end.above); };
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
        if (end.mask == MaskKind::Alpha) {
          let[j] = 1.f - m.keep[j];
        } else if (!complex_) {
          let[j] = float(luminance(m.simple, end.above)) * 0x1p-24f;
        } else {
          for (int f = 0; f < kFragments; ++f)
            if ((m.fr.fm[f] >> points_[j]) & 1) let[j] = float(luminance(m.fr.fc[f], end.above)) * 0x1p-24f;
        }
      }
    }
    Level& below = levels_[levels_.size() - 2 - masked];
    const auto lay = [&](const C4& from, auto&& on) {
      const C4 c = times(from, end.fixed);
      if (c[0] | c[1] | c[2] | c[3]) on(c);
    };
    if (complex_) {
      for (int f = 0; f < kFragments; ++f)
        if (top.fr.fm[f]) lay(top.fr.fc[f], [&](const C4& c) { below.fr.apply(top.fr.fm[f], c, end.blend); });
    } else {
      lay(top.simple, [&](const C4& c) { below.simple = put(end.blend, below.simple, c); });
    }
    if (!BLEND_KEEPS(end.blend))
      for (size_t j = 0; j < 4; ++j) lets(below.keep[j], end.blend, 1.f - (1.f - top.keep[j]) * let[j] * end.opacity);
    if (top.entity != kNobody && std::ranges::any_of(let, [](float x) { return x != 0; })) below.entity = top.entity;
    levels_.resize(levels_.size() - 1 - masked);
  }

  C4 color() const {
    if (levels_.size() != 1) throw std::invalid_argument("coverage2d: a begin without its end");
    return complex_ ? levels_[0].fr.mean() : levels_[0].simple;
  }
  // Whether no further draw of this level changes an alpha, neither the pixel's nor its points'. Not of a complex pixel,
  // and not where a mask may read colours.
  bool full() const {
    const Level& at = levels_.back();
    return !complex_ && at.simple[3] == t0::kFixedOne && at.keep == std::array<float, 4>{} && std::ranges::none_of(levels_, &Level::mask);
  }
  const Frags* fragments() const { return complex_ ? &levels_[0].fr : nullptr; }
  const std::array<float, 4>& keep() const { return levels_[0].keep; }
  uint32_t entity() const { return levels_[0].entity; }

  static constexpr uint32_t kNobody = UINT32_MAX;  // the entity of what is not picked

 private:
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
  void points(const WalkPaint& p, unsigned bits) {
    Level& at = levels_.back();
    if (bits && p.entity != kNobody) at.entity = p.entity;
    for (size_t j = 0; j < 4; ++j) {
      if ((bits >> j) & 1) lets(at.keep[j], p.blend, p.keep[j]);
    }
  }
  // What a point still lets through once something is laid on it that itself lets `k` through.
  static void lets(float& keep, uint32_t mode, float k) {
    if (BLEND_SUMS(mode)) keep = std::max(keep - (1.f - k), 0.f);
    else keep *= k;
  }

  std::array<uint8_t, 4> points_;
  std::vector<Level> levels_;
  bool complex_ = false;
};

}  // namespace palladion::render::coverage2d
