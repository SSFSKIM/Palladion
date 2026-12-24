// A set of properties (package.fbs PropertyId), a bit for each: what the static path (static_path.cpp) and the scene
// workers (cpp/scene varies.cpp, worker.cpp) keep for a node of its properties.
#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

#include "palladion/eval/scene.h"

namespace palladion::eval {

struct PropertySet {
  // One bit beyond the last property is always there, for a flag of the holder's own (varies.cpp kShows).
  static constexpr std::size_t kWords = std::max<std::size_t>(2, kPropertyCount / 64 + 1);
  static_assert(kWords == 2, "PropertyId has outgrown two words. The set has grown with it and is right as it is: time "
                             "`pld-scene describe`, which asks it for each step of each frame, and raise this number");
  std::array<std::uint64_t, kWords> words{};

  constexpr PropertySet() = default;
  constexpr PropertySet(std::span<const schema::PropertyId> ids) {
    for (schema::PropertyId p : ids) add(p);
  }
  constexpr void add(schema::PropertyId p) { words[std::size_t(p) >> 6] |= std::uint64_t(1) << (std::size_t(p) & 63); }
  constexpr bool has(schema::PropertyId p) const { return words[std::size_t(p) >> 6] >> (std::size_t(p) & 63) & 1u; }
  /// Whether the two have a property in common.
  constexpr bool any(const PropertySet& o) const {
    std::uint64_t both = 0;
    for (std::size_t w = 0; w < kWords; ++w) both |= words[w] & o.words[w];
    return both != 0;
  }
};

}  // namespace palladion::eval
