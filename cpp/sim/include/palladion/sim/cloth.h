// Cloth by explicit small steps (docs/doperpowers/ledgers/2026-12-25-cloth-study.md): what a run of one cloth is made of, as
// numbers alone. Metres, kilograms, seconds, in the space of whatever the cloth lies in.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "palladion/sim/solver.h"

namespace palladion::sim {

/// What a fabric is by measure, along its warp (x of the pattern) and its weft (y).
struct Fabric {
  double weight = .12;                      // kg/m2
  double stretch_warp = 1500, stretch_weft = 1200, shear = 60;  // N/m
  double bend_warp = 8e-6, bend_weft = 6e-6;  // N m, what laboratories call B
  double friction = .35;
  double loss = .003;                       // seconds: how much of a bend's speed is rubbed away
};

struct ClothMesh {
  std::uint32_t points = 0;                            // in an order of which each 64 lie together
  std::vector<std::array<std::uint32_t, 3>> faces;     // all turning one way
  std::vector<std::array<double, 2>> pattern;          // of each face's three corners, in the plane of the cloth: a seam's two sides may lie apart
  std::vector<std::array<float, 3>> start;             // of each point
  std::vector<std::array<float, 2>> layers;            // of each face, how many lie there and how many times as stiff they bend; empty: 1, 1
};

/// Points that go along with something while it holds them.
struct ClothPin {
  std::vector<std::uint32_t> points;
  std::vector<std::array<float, 3>> at;  // of each, in the space of what holds it
};

/// What the cloth can't go through, and that it doesn't move: triangles that turn their fronts outward. Closed, it is outside of it
/// that the cloth lies; of an open skin on whichever side it comes from.
struct ClothBody {
  std::vector<std::array<float, 3>> points;            // in the body's own space, no place twice
  std::vector<std::array<std::uint32_t, 3>> faces;
  bool open = false;
};

// What a step is given. The kernels take these as they lie (shaders/sim/cloth_scene.slang).
struct ClothGust {
  std::array<float, 3> v0{}, v1{}, way0{}, way1{};  // a wind's velocity at both ends of the step, along the scene's axes, and how far its air has gone since the scene's time 0, less where the cloth's space stands
  float stir0 = 0, stir1 = 0, gust0 = 0, gust1 = 0, size = 1.5f;  // how far its lumps have changed; how much of its speed they are; metres of the largest
};
struct ClothHold {
  std::array<float, 12> at0{}, rate0{}, at1{}, rate1{};  // three rows of what takes a pin's space to the cloth's, at both ends, and their change a second
  float strength = 1;                                    // 0: it has let go
  float slack0 = 0, slack1 = 0;                          // metres of rope between it and its points at both ends; 0 at both: none
};
/// The space that the cloth lies in, as it goes through the scene: its speed and its turning along its own axes, at both ends of the
/// step and as the step before ended, and the rows of what takes its axes to the scene's. Gravity is along the scene's.
struct ClothSpace {
  std::array<float, 3> gravity{0, 0, -9.81f}, before{}, v0{}, v1{}, spun_before{}, spin0{}, spin1{};
  std::array<float, 9> turn0{1, 0, 0, 0, 1, 0, 0, 0, 1}, turn1{1, 0, 0, 0, 1, 0, 0, 0, 1};
};
struct ClothGiven {
  ClothSpace space;
  std::vector<ClothGust> winds;   // 4 at most
  std::vector<ClothHold> holds;   // one for each pin, then one for each body
};

struct Cloth {
  ClothMesh mesh;
  Fabric fabric;
  std::vector<ClothPin> pins;     // a point in two of them is the first one's
  std::vector<ClothBody> bodies;
  double step = 1. / 60;          // seconds
  std::uint32_t steps = 1, settle = 0;
  double unit = 1;                // metres in one of what the samples are drawn in
  double calm = 0;                // seconds from the start in which no point goes fast: for one that begins under strain
};

/// `given`: by step, from 1. Throws std::runtime_error where the mesh is none that can be worked out, and says why.
std::unique_ptr<Plan> cloth_plan(Cloth cloth, std::function<ClothGiven(std::uint32_t)> given);

}  // namespace palladion::sim
