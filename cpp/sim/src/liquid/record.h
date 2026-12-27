// shaders/sim/liquid_scene.slang's record and what it points at, as they lie in memory.
#pragma once
#include <array>
#include <cstdint>

namespace palladion::sim::liquid {

using V3 = std::array<float, 3>;
struct Brick {
  std::int32_t at[3];
  std::uint32_t near, up, nb[27];
};
struct Particle {
  V3 x;
  float free;
  V3 v;
  float c[9];
};
struct Point {
  V3 x, n, v;
};
struct Said {
  std::int32_t full, parts, rim;
  std::uint32_t tied[3], none[2];
};
static_assert(sizeof(Brick) == 128 && sizeof(Particle) == 64 && sizeof(Said) == 32 && sizeof(Point) == 36);

inline constexpr std::uint32_t kLevels = 11;
struct Scene {
  std::uint64_t p0, p1, phi0, phi1, bricks0, bricks1, table0, table1, far0, far1;
  std::uint64_t u0, u1, known0, known1, push, mass, faces, cells, open, wall, solid, own, d, a[3], z, y, r, x, s, q, w;
  std::uint64_t work, first, tally, key, sums, tops, dots, num, count, said, give, shut, before, point, face, poses, shapes, grids, out;
  std::int32_t org0[3], org1[3];
  std::uint32_t dims[36], wide[3], half, level[12], start[12];
  std::uint32_t levels, particles, most, pool, flows, was, shape_n, solids, steps;
  float h, dt, sheet, ppc, to_int, to_speed, gravity, middle, sigma, wets, drag, dense, cfl;
  std::uint32_t turn;
  V3 low, high;
};
static_assert(sizeof(Scene) == 52 * 8 + 100 * 4);
struct Push {
  std::uint64_t scene = 0;
  std::uint32_t a = 0, b = 0, c = 0, d = 0;
};
static_assert(sizeof(Push) == 24);

}  // namespace palladion::sim::liquid
