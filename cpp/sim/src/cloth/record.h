// shaders/sim/cloth_scene.slang's record and what it points at, as they lie in memory.
#pragma once
#include <array>
#include <cstdint>

#include "palladion/sim/cloth.h"

namespace palladion::sim::cloth {

using V3 = std::array<float, 3>;
struct PointState {
  V3 u, v;
};
struct Face {
  float inv[4], area;
};
struct Box {
  V3 lo0, hi0, lo1, hi1, axis;
  float cone, loose;
};
struct Lump {
  V3 n, c;
  float r;
};
struct Contact {
  std::uint32_t a, b, c, d;
  V3 rub;
};
constexpr std::uint32_t kTied = 1u << 31;
struct PinnedPoint {
  std::uint32_t point, hold;
  V3 at;
  std::uint32_t led = 0;  // one more than where its places stand among those that a step names; 0: it isn't led; kTied and a number: that stiff body holds it
  float far = 0;
};
static_assert(sizeof(PointState) == 24 && sizeof(Face) == 20 && sizeof(Box) == 68 && sizeof(Lump) == 28 && sizeof(Contact) == 28 && sizeof(PinnedPoint) == 28);
struct Rope {
  V3 at, v;
  float far;
};
static_assert(sizeof(ClothGust) == 68 && sizeof(ClothHold) == 204 && sizeof(ClothSpace) == 156 && sizeof(Rope) == 28);

struct Scene {
  std::uint64_t S0, S1, X, many, way, loose, hits0, hits1, stored, count;
  std::uint64_t F, push, w, from, room, pairs, table, boxes, lumps, rope, crowd, ride, swing, away, wound, span, among, wide, tied, eases;
  std::uint64_t free, tiles, rim, tri, hin, off, gat, otri, oedge, near, face, fold, faces, fgat, foff, pins;
  std::uint64_t holds, bodyP, bodyV, bodyP1, bodyV1, bodyOf, turns, out, stiff;
  std::uint32_t tableN, points, cloth, tileN, clothTiles, bodies, maxPairs, maxHits, base, subs, pinN, windN, ropes, bends, holdN, spare;
  float kWarp, kWeft, kShear, squeeze, damp, foldDamp;
  float dt;
  float gap, slack, mu, hard, soak;
  float airN, airT, lean, stand, crowded, even;
  float quantum, still, calm;
  float rub;
  std::uint32_t waits;
  float beat, mass;
  float home[12];
  ClothSpace space;
  ClothGust winds[4];
};
static_assert(sizeof(Scene) == 55 * 8 + 16 * 4 + 37 * 4 + 156 + 4 * 68 && sizeof(Scene) % 8 == 0);

struct Push {
  std::uint64_t scene = 0;
  std::uint32_t flip = 0, sub = 0, turn = 0, which = 0;
  std::uint32_t first = 0, end = 0;
  float a[4] = {}, b[4] = {}, c[4] = {};
};
static_assert(sizeof(Push) == 80);

}  // namespace palladion::sim::cloth
