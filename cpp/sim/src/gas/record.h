// shaders/sim/gas_scene.slang's record and what it points at, as they lie in memory.
#pragma once
#include <array>
#include <cstdint>

namespace palladion::sim::gas {

using V3 = std::array<float, 3>;
struct Brick {
  std::int32_t at[3];
  std::uint32_t level, up, near, beside[27];
};
struct Shape {
  std::uint32_t kind, open;
  V3 size;
  float cell;
  V3 low;
  std::uint32_t across[3], coarse, table, fine;
};
struct Source {
  std::uint32_t shape;
  float grow, size, unrest, patches;
};
struct Pose {
  float own[12], rate[12], scale, none;
};
struct Flow {
  V3 v;
  float out, amount, heat, way, none;
};
struct Gust {
  V3 way;
  float far, size;
  std::uint32_t number;
};
struct Air {
  V3 wind;
  std::uint32_t gusts;
  Gust gust[4];
};
static_assert(sizeof(Brick) == 132 && sizeof(Shape) == 60 && sizeof(Source) == 20 && sizeof(Pose) == 104 && sizeof(Flow) == 32 && sizeof(Air) == 112);

struct Scene {
  std::uint64_t m0, m1, s0, s1, most, flow, bricks, list, count, air, poses, pours, shapes, sources, grids, out;
  std::uint32_t pool, flows, first, ground, shape_n, source_n, solids, steps;
  float cell, lift, weight, les, nu, rate, to_cells, soft;
  std::array<float, 4> up;
};
static_assert(sizeof(Scene) == 208);
struct Push {
  std::uint64_t scene = 0;
  std::uint32_t start = 0, flip = 0, up_old = 0, mix = 0, b = 0, c = 0, when = 0, none = 0;
  float cool = 1, thin = 1, dry = 0, none1 = 0;
};
static_assert(sizeof(Push) == 56);
inline constexpr std::uint32_t kPackedWords = 154;  // of a brick (gasPack)

}  // namespace palladion::sim::gas
