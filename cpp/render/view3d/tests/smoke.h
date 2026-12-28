// A ball of smoke that goes along, as samples of a run hold it (ir/field_block.h), and where a test keeps those.
#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

#include "palladion/ir/blobs.h"
#include "palladion/ir/field_block.h"
#include "palladion/ir/hash.h"

namespace palladion::render::view3d::smokes {
using Place = std::array<double, 3>;
// A moment of a ball of smoke round `middle`, thicker here and thinner there, that goes `way` a second: in cells of 5 cm about its middle, of 10 cm
// all over, which is how a bake writes what is smooth.
inline constexpr double kSmoke = 3;  // an optical depth a metre, about where it is thickest
inline double smoke_at(Place p, Place middle) {
  Place q;
  for (std::size_t k = 0; k < 3; ++k) q[k] = p[k] - middle[k];
  const double r2 = (q[0] * q[0] + q[1] * q[1] + q[2] * q[2]) / .64;
  return r2 < 1 ? kSmoke * (1 - r2) * (1 - r2) * (1 + .3 * std::sin(7 * q[0]) * std::sin(6 * q[2] + 1)) / 1.3 : 0;
}
inline std::vector<std::uint8_t> smoke(Place middle, Place way) {
  ir::FieldMoment m;
  m.cell = .05f, m.flows = true;
  for (std::uint32_t level = 0; level < 2; ++level) {
    const double cell = .05 * (1 << level), side = 8 * cell;
    const auto about_middle = [&](std::size_t k) { return int(std::floor(middle[k] / side)); };
    for (int z = about_middle(2) - 6; z < about_middle(2) + 6; ++z)
      for (int y = about_middle(1) - 6; y < about_middle(1) + 6; ++y)
        for (int x = about_middle(0) - 6; x < about_middle(0) + 6; ++x) {
          const Place corner{x * side, y * side, z * side};
          double about = 0;
          for (std::size_t k = 0; k < 3; ++k) about += std::pow(corner[k] + side / 2 - middle[k], 2);
          if (about > (level ? 1.6 : .16)) continue;
          ir::FieldBrick b;
          b.at = {x, y, z}, b.level = level;
          b.cells.resize(512), b.flow.fill({float(way[0]), float(way[1]), float(way[2])});
          for (int k = 0; k < 512; ++k) b.cells[std::size_t(k)] = float(smoke_at({corner[0] + cell * ((k & 7) + .5), corner[1] + cell * ((k >> 3 & 7) + .5), corner[2] + cell * ((k >> 6) + .5)}, middle));
          m.bricks.push_back(std::move(b));
        }
  }
  return ir::field_block(std::move(m));
}
struct Smokes final : ir::Blobs {
  std::map<ir::Hash, std::vector<std::uint8_t>> all;
  Held open(const ir::Hash& id, bool) const override { return {all.at(id), nullptr}; }
  ir::Hash add(std::vector<std::uint8_t> bytes) {
    const ir::Hash id = ir::blake3(bytes);
    all.emplace(id, std::move(bytes));
    return id;
  }
};
}  // namespace palladion::render::view3d::smokes
