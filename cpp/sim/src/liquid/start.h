// What a liquid is as it begins: where its particles are, and how far the surface is from the places about it.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

#include "../gas/shapes.h"
#include "palladion/sim/liquid.h"

namespace palladion::sim::liquid {

using Place = std::array<std::int32_t, 3>;
struct PlaceHash {
  std::size_t operator()(const Place& p) const { return std::size_t(std::uint32_t(p[0])) * 73856093u ^ std::size_t(std::uint32_t(p[1])) * 19349663u ^ std::size_t(std::uint32_t(p[2])) * 83492791u; }
};
struct Start {
  std::vector<std::array<float, 3>> particles;  // eight in a full cell
  std::unordered_map<Place, float, PlaceHash> far;  // by the number of a place, half a cell apart; what isn't there is far from it
};
/// Of a part of a sea: whether water stands at a place of `box`, from its first to before its last, both by the places' numbers. It doesn't in a hull that is open above, nor
/// anywhere that is only come to over the sea's level. `none`: every place is wet.
struct Dry {
  Place low{}, wide{};
  std::vector<char> dry;
  bool none() const { return dry.empty(); }
  bool at(const Place& p) const {
    std::size_t i = 0;
    for (std::size_t a = 3; a-- > 0;) {
      if (p[a] < low[a] || p[a] >= low[a] + wide[a]) return false;
      i = i * std::size_t(wide[a]) + std::size_t(p[a] - low[a]);
    }
    return dry[i] != 0;
  }
};
Dry dry_in(const Liquid& l, const gas::Shapes& shapes, std::span<const gas::Where> at, double sheet, const Place& low, const Place& high);

/// Of the shapes as they stand (`at`), those of `bodies` are in its way. Throws std::runtime_error where a hollow can't hold what is asked.
Start start_of(const Liquid& l, const gas::Shapes& shapes, std::span<const gas::Where> at, double sheet);

}  // namespace palladion::sim::liquid
