// shaders/sim/stiff_scene.slang's record and what it points at, as they lie in memory.
#pragma once
#include <array>
#include <cstdint>

#include "solid.h"

namespace palladion::sim::stiff {

struct Body {
  V3 i, ii;
  float m, im;
  std::uint32_t shape;
  float mu, bounce, roll, size;
};
struct Shape {
  std::uint32_t kind;
  float by;
  V3 size;
  float cell;
  V3 low;
  std::uint32_t across[3], coarse, table, fine, parts, part_n;
  float soft, reach;
  V3 from, till;
};
struct Motion {
  V3 X{};
  std::array<float, 4> Q{1, 0, 0, 0};
  V3 u{}, d{}, v{}, w{}, gain{}, twirl{};
  float S = 0, into = 0, step = 0, quiet = 0;
};
struct Pose {
  float r[9], go, fast;
  V3 low, high;
};
struct Touch {
  std::uint32_t a, b, part;
  float s, held, was, over, back, base;
  V3 rub;
};
struct Led {
  std::uint32_t how = 0;
  V3 x0{}, v0{}, x1{}, v1{};
  std::array<float, 4> q0{}, r0{}, q1{}, r1{};
  V3 push{}, twist{};
};
struct Joint {
  std::uint32_t a, b, from, n;
  float most, slack, slows, eases;
  V3 way;
  std::uint32_t low, high, next, meets;
};
struct Tie {
  V3 a, b;
  float K, Sa, Sb;
};
static_assert(sizeof(Joint) == 60 && sizeof(Tie) == 36);
static_assert(sizeof(Body) == 52 && sizeof(Shape) == 100 && sizeof(Motion) == 116 && sizeof(Pose) == 68 && sizeof(Touch) == 48 && sizeof(Led) == 140);

struct Scene {
  std::uint64_t bodies, hits0, hits1, count, before, poses, sums, stirred, near, among, strayed, pairs, table, placed, holds, held;
  std::uint64_t body, shapes, parts, grids, joints, ties, names, roles, led, turns;
  std::uint32_t bodyN, tableN, maxPairs, maxHits;
  V3 gravity;
  float dt, T, allow;
  std::uint32_t most, wake, trying, jointN, tieN, namesN, holdN;
  float straight;
};
static_assert(sizeof(Scene) == 26 * 8 + 4 * 4 + 14 * 4);

struct Push {
  std::uint64_t scene = 0;
  std::uint32_t turn = 0, which = 0, at = 1, last = 0;
  float a[4] = {};
};
static_assert(sizeof(Push) == 40);

}  // namespace palladion::sim::stiff
