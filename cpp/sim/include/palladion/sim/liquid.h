// A liquid by particles on a grid whose surface is kept from step to step (docs/doperpowers/specs/2026-12-27-liquids.md): what a run of one liquid
// is made of, as numbers alone. Metres, seconds, along the scene's axes; z is up.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "palladion/sim/gas.h"
#include "palladion/sim/solver.h"

namespace palladion::sim {

/// How much of it lies where, as it begins.
struct LiquidFill {
  std::int32_t shape = -1;      // all that lies in one of the shapes; else
  std::vector<std::uint32_t> vessel;  // in the largest hollow among some that would hold water as they stand; or else in the hollow round a place:
  std::array<float, 3> from{};  // it lies within that. The liquid stands level there, as high as so much of it stands,
  double litres = 0;            // or where this is 0,
  double level = 0;             // so high in the scene; of a vessel so high in its hollow, from 0 to 1
};

/// What it comes out of, as out of a tap: a round mouth across its own z.
struct LiquidTap {
  double radius = .005;  // metres, of its own space
  double unrest = 0;     // how much of its speed comes and goes, across its way
};

/// The open sea that it is a part of: a box of it is worked out, whose sides and bottom are the sea's, that goes as its waves go.
struct LiquidWave {
  float kx = 0, ky = 0;  // one by metres
  float turns = 0;       // radians a second
  float chop = 1;        // how much further to and fro than up and down it takes the water at the surface
  float re = 0, im = 0;  // metres: its height is re cos(p) - im sin(p), p = kx x + ky y - turns t, x being where the water is at rest
  std::uint32_t lot = 0;
};
struct LiquidSea {
  double level = 0, depth = 1e5;     // metres: where it stands at rest, and how deep it is
  double high = 0;                   // how far its waves go above that at most
  std::array<double, 3> wide{};      // of the box: along x and y, and from the level downwards; 0, 0, 0: there is no sea
  std::vector<LiquidWave> waves;     // in lots, 12 at most
};
struct LiquidSeaAt {                 // at a moment
  std::array<double, 2> at{};        // the box's middle
  std::array<double, 2> drift{}, drift_by{};  // how far the sea has gone as a whole, and how fast it does
  std::array<double, 12> amount{}, seconds{};  // of each lot how much there is of it, and its own time
  bool operator==(const LiquidSeaAt&) const = default;
};

/// What keeps its shape until too much is asked of it, and then flows: sand, snow, mud (docs/doperpowers/specs/2026-12-28-heaps.md). It bears shear up to
/// friction * (pressure + pull) + cohesion, tension up to pull, and pressure up to cap: pressed harder it gets smaller for good and stronger. Pascals.
struct LiquidHeap {
  bool is = false;
  double friction = .6;                    // the tangent of the angle in which it stands
  double cohesion = 0, pull = 0;
  double cap = 0;                          // 0: it can't be pressed together
  double hard = 0;                         // cohesion, pull and cap grow as exp(hard (1 - J)), J being how small it has got
  double brittle = 0;                      // cohesion and pull go as exp(-brittle strain), and come back where it is pressed
  double lump = 0;                         // metres: how large the pieces are that are stronger than what is about them; 0: it is the same all over
  double wall_friction = .6, clings = 0;   // on what it lies on; and how much of `pull` it holds on there with
};

struct Liquid {
  double cell = .005;    // metres: of the flow. The surface is kept twice as fine
  double tension = 0;    // newtons a metre
  double thick = 0;      // pascal seconds: how hard its parts drag on each other; water .001, oil .07, honey 8
  double wets = .7;      // the cosine of the angle in which its surface meets a wall: 1, it creeps over all; -1, it draws up into a ball
  double weight = 1000;  // kilograms a cubic metre
  std::uint32_t bricks = 200000;     // so many at most, of 64 cells
  std::uint32_t particles = 30000000;
  std::vector<GasShape> shapes;       // 32 at most
  std::vector<std::uint32_t> bodies;  // the shapes that it goes round
  std::vector<std::uint32_t> floats;  // of these the ones that it moves too: the last of all shapes, whose poses its partner knows (afloat.h)
  std::vector<LiquidFill> fills;  // none, where all of it comes out of taps
  std::vector<LiquidTap> taps;
  LiquidSea sea;
  LiquidHeap heap;                    // what it is of, where it is no liquid at all; `thick` drags on it above its yield
  double step = 1. / 24;  // seconds
  std::uint32_t steps = 1, settle = 0;
};
struct LiquidFlow {                 // out of a tap, at both ends of a step
  GasPose pose;                     // of its mouth
  std::array<float, 3> v0{}, v1{};  // in the scene, metres a second, beside the mouth's own way
  float out0 = 0, out1 = 0;         // and at the mouth's rim outwards
  float open0 = 0, open1 = 0;       // how much of its mouth it fills
};
struct LiquidGiven {
  double gravity = 9.81;        // downwards
  std::vector<GasPose> poses;   // of each shape
  std::vector<LiquidFlow> flows;  // of each tap
  std::vector<LiquidSeaAt> sea;   // at both ends of the step, or none
};

/// What is drawn of a part of a sea are its points and faces as below, but open where the sea's own sheet is to go on, and a third block: a ColumnData whose
/// singles are three for each cell of the box, as `lqSeaTop` has them in their order: how high above the level the water stands there, how much of the
/// cell foam covers, and how young that is.
/// What is drawn of it at a moment is a closed mesh, by two blocks: its points (ir/shape_block.h) and its faces (resources.fbs ShapeMesh). Here as
/// numbers, for tests and tools.
struct LiquidPoint {
  std::array<float, 3> x, n, v;
};
struct LiquidMesh {
  std::vector<LiquidPoint> points;
  std::vector<std::array<std::uint32_t, 3>> faces;
};
LiquidMesh liquid_mesh(std::span<const std::uint8_t> points, std::span<const std::uint8_t> faces);

/// What the tests and whoever looks at a run read of its state.
struct LiquidSeen {
  double litres = 0;     // by its surface
  double flying = 0;     // of its particles, those out of it
  std::vector<std::array<std::int32_t, 3>> bricks;  // of 8 places along each axis, half a cell apart, the first a quarter of a cell from the brick's corner
  std::vector<float> far;                           // 512 of each: how far the surface is, metres, below 0 inside; with a skin about each drop
  std::vector<std::array<float, 3>> particles, speeds;
};
class LiquidState {
 public:
  virtual ~LiquidState() = default;
  virtual LiquidSeen seen() = 0;
};

/// `given`: by step, from 1. Throws std::runtime_error where the numbers are none that can be worked out, and says why.
std::unique_ptr<Plan> liquid_plan(Liquid liquid, std::function<LiquidGiven(std::uint32_t)> given);

}  // namespace palladion::sim
