// Smoke by the moments of a lattice gas on bricks that come and go, in levels (docs/doperpowers/ledgers/2026-12-26-smoke-study.md):
// what a run of one smoke is made of, as numbers alone. Metres, seconds, kelvin, along the scene's axes; z is up.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "palladion/sim/solver.h"

namespace palladion::sim {

/// Something with a distance to its skin, in a space of its own: smoke comes out of it, or goes round it.
struct GasShape {
  enum class Kind : std::uint32_t { Ball, Disc, Box, Mesh } kind = Kind::Ball;
  std::array<float, 3> size{};  // a ball's radius; a disc's radius and half its height, along z; a box's half edges
  // A mesh: triangles that turn their fronts outward, no place twice.
  std::vector<std::array<float, 3>> points;
  std::vector<std::array<std::uint32_t, 3>> faces;
  bool open = false;            // it has a rim: a sheet, that has no inside
  float cell = 0;               // of the mesh's own lengths: how finely its distances are kept
};

/// Where smoke comes out.
struct GasSource {
  std::uint32_t shape = 0;
  float grow = 0;     // metres outside the skin up to which it is filled: for what the smoke can't go into, or that has no inside
  float size = 1;     // metres: how large it is, by which its unrest is measured
  float unrest = .25; // of its speed
  float patches = 0;  // how much of its mouth gives nothing for a while, 0 to 1
};

struct Gas {
  double cell = .05;            // metres: the finest that the smoke itself is kept on. The flow's are twice as long
  // The air that it is in.
  double warm = 300;            // kelvin
  double viscosity = 1.5e-5;    // m2/s
  // What it is, for one unit of stuff, which is what a source of amount 1 is full of.
  double dark = 5;              // the light it takes away, optical depth a metre
  double heavy = 0;             // of the air's own weight, how much heavier it makes it
  double lasts = 0;             // seconds until half of it is gone; 0: it stays
  double dries = 0;             // units a second that go wherever it is, as steam's thin rims do
  double cools = .8;            // how much of its heat is left after a second
  double rough = .05;           // units: how far the stuff may lie off a straight line between two cells before it needs finer ones
  std::uint32_t bricks = 60000;  // so many at most: `rough` grows for as long as there are more
  bool ground = false;          // nothing goes below z = 0
  std::vector<GasShape> shapes;  // 32 at most
  std::vector<GasSource> sources;
  std::vector<std::uint32_t> bodies;  // the shapes that it goes round
  double step = 1. / 24;        // seconds
  std::uint32_t steps = 1, settle = 0;
  double unit = 1;              // metres in one of what the samples are drawn in
};

// What a step is given.
struct GasPose {
  std::array<float, 12> at0{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, rate0{}, at1{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0}, rate1{};  // three rows of what takes a shape's space to the scene, at both ends, and their change a second. It may grow, as much along each axis
};
struct GasWind {
  std::array<float, 3> v0{}, v1{}, way0{}, way1{};  // as a cloth's (cloth.h ClothGust)
  float stir0 = 0, stir1 = 0, gust0 = 0, gust1 = 0, size = 1.5f;
};
struct GasFlow {                      // of a source, at both ends
  std::array<float, 3> v0{}, v1{};    // metres a second, beside the shape's own way
  float out0 = 0, out1 = 0;           // away from its middle, or its skin
  float amount0 = 0, amount1 = 0;     // units; 0: nothing comes out
  float heat0 = 0, heat1 = 0;         // kelvin above the air's
  float way0 = 0, way1 = 0;           // metres that have come out since the scene's time 0, by which its unrest changes
};
struct GasGiven {
  std::array<float, 3> gravity{0, 0, -9.81f};
  std::vector<GasWind> winds;   // 4 at most
  std::vector<GasPose> poses;   // of each shape
  std::vector<GasFlow> flows;   // of each source
};

/// `given`: by step, from 1. Its samples are palladion.field/1 (palladion/ir/field_block.h), with a flow. Throws std::runtime_error
/// where the numbers are none that can be worked out, and says why.
std::unique_ptr<Plan> gas_plan(Gas gas, std::function<GasGiven(std::uint32_t)> given);

}  // namespace palladion::sim
