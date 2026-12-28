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
struct Grain {
  float s[6], pressed, whole, own;
  std::uint32_t name;
  float push[3], from[3];
};
struct Point {
  V3 x, n, v, from;
};
struct Afloat {
  V3 at, v, w, dv, dw;
  float share, rest, turns[9], own[9];
  V3 mid;
};
struct Skin {
  V3 x, n;
  std::uint32_t whose;
};
struct Said {
  std::int32_t full, parts, rim;
  std::uint32_t tied[3], none[2];
};
static_assert(sizeof(Brick) == 128 && sizeof(Particle) == 64 && sizeof(Said) == 32 && sizeof(Point) == 48 && sizeof(Afloat) == 152 && sizeof(Skin) == 28 && sizeof(Grain) == 64);

inline constexpr std::uint32_t kLevels = 11;
struct Scene {
  std::uint64_t p0, p1, phi0, phi1, bricks0, bricks1, table0, table1, far0, far1;
  std::uint64_t u0, u1, known0, known1, push, mass, faces, cells, open, wall, solid, own, d, a[3], z, y, r, x, s, q, w;
  std::uint64_t work, first, tally, key, sums, tops, dots, num, count, said, give, shut, before, point, face, whose, floats, pulls, tied, turns, poses, sea, foam, grains0, grains1, stress, moment, touch, shapes, grids, skin, waves, out;
  std::int32_t org0[3], org1[3];
  std::uint32_t dims[36], wide[3], half, level[12], start[12];
  std::uint32_t levels, particles, most, pool, flows, was, shape_n, solids, steps;
  float h, dt, sheet, ppc, to_int, to_speed, gravity, middle, sigma, wets, drag, dense, cfl;
  std::uint32_t turn;
  V3 low, high;
  std::uint32_t float_n, floating, skin_n, which[32];
  std::uint32_t seas;
  std::int32_t box0[3], box1[3], seen0[2], seen1[2], sea_org[2];
  std::uint32_t sea_wide[2], wave_n, ring, ring_low;
  float stands, sea_deep, reach_down, ease, ease_low, back, amount[12], seconds[12], drift[2], drift_by[2];
  std::uint32_t heap;
  float friction, cohesion, pull, cap, hard, brittle, wall_friction, clings, close, crowd, lies, none;
};
static_assert(sizeof(Scene) == 66 * 8 + 200 * 4);
struct Push {
  std::uint64_t scene = 0;
  std::uint32_t a = 0, b = 0, c = 0, d = 0;
};
static_assert(sizeof(Push) == 24);

}  // namespace palladion::sim::liquid
