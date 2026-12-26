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
  /// They are led by something that bends: a step names the places of each, and `at` are those they start with.
  bool led = false;
  std::int32_t stiff = -1;               // in a run with stiff bodies (together.h), which of them holds it: `at` are places of that one's shape, and what pulls at them pulls it
  std::vector<float> far;                // of each, how many metres it may be from there before it is held, beside the hold's slack; empty: 0
};

/// What the cloth can't go through, and that it doesn't move: triangles that turn their fronts outward. Closed, it is outside of it
/// that the cloth lies; of an open skin on whichever side it comes from. Where a closed one that bends has folded into itself, as an
/// armpit does, its skin is no obstacle.
struct ClothBody {
  std::vector<std::array<float, 3>> points;            // in the body's own space, no place twice
  std::vector<std::array<std::uint32_t, 3>> faces;
  bool open = false;
  std::int32_t stiff = -1;                             // in a run with stiff bodies (together.h), which of them it is: they go as that does, and `points` are told as its solver has them
  bool bends = false;                                  // its points move by themselves too: `points` are those it starts with
};
/// Where the points of a body that bends are at one moment, or those of a pin that is led, in its own space, and how fast each goes there.
struct ClothPoints {
  std::vector<std::array<float, 3>> at, speed;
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
  float rub = 0;                  // the share of all its speed that it loses in a second, beside what fabric and air take
  std::vector<ClothGust> winds;   // 4 at most
  std::vector<ClothHold> holds;   // one for each pin, then one for each body
  std::vector<std::array<ir::Hash, 2>> bends;  // of each body that bends, and then of each pin that is led, the names of its points as the step begins and as it ends
};

/// What is drawn of it, where that is another mesh than the one that is worked out: finer, or with a thickness. Of each of its points three of the
/// cloth's, and how much of the second and of the third it is and how high it stands over them, along the ways that the cloth faces there, in
/// what the samples are drawn in. None: the cloth's own points are.
struct ClothWorn {
  std::vector<std::array<std::uint32_t, 3>> among;
  std::vector<std::array<float, 3>> shares;
};
struct Cloth {
  ClothMesh mesh;
  ClothWorn worn;
  Fabric fabric;
  std::vector<ClothPin> pins;     // a point in two of them is the first one's
  std::vector<ClothBody> bodies;
  double step = 1. / 60;          // seconds
  std::uint32_t steps = 1, settle = 0;
  double unit = 1;                // metres in one of what the samples are drawn in
  std::array<float, 12> home{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};  // rows of what takes the space that it is worked out in to the one that they lie in, both in metres: a turn and a way
  double calm = 0;                // seconds from the start in which no point goes fast: for one that begins under strain
};

/// `given`: by step, from 1. `points`: those of the body `body`, or of a pin, by its place among them after the bodies, that go by a
/// name which a step was given, asked for when the solver first needs them; a name is made of all that they hang on. Throws std::runtime_error where the mesh is none that can be worked
/// out, and says why.
std::unique_ptr<Plan> cloth_plan(Cloth cloth, std::function<ClothGiven(std::uint32_t)> given,
                                 std::function<ClothPoints(std::uint32_t body, const ir::Hash& name)> points = {});
/// Of such a plan, where the points of what bends are, in the order of ClothGiven::bends, as step n begins and as it ends: for whoever looks at a run.
std::vector<std::array<ClothPoints, 2>> cloth_bends(const Plan& plan, std::uint32_t n);
/// And how long its small steps may be, in seconds: what a run costs goes by it.
double cloth_small_step(const Plan& plan);

}  // namespace palladion::sim
