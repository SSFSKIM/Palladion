// Stiff bodies by explicit small steps (docs/doperpowers/ledgers/2026-12-27-stiff-study.md): what a run of things that move as
// wholes and push each other is made of, as numbers alone. Metres, kilograms, seconds, in one space for all of them.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "palladion/sim/solver.h"

namespace palladion::sim {

/// What bodies look like, in a space of its own; many may look alike.
struct StiffShape {
  enum class Kind : std::uint32_t { Ball, Can, Box, Mesh, Rod } kind = Kind::Ball;
  std::array<float, 3> size{};  // a ball's radius; a can's radius and half its height, along z; a box's half edges; a rod's radius
                                // and half the length between the middles of its round ends, along z
  // A mesh: triangles that turn their fronts outward, no place twice. It may be of several pieces, which may reach into each other
  std::vector<std::array<float, 3>> points;
  std::vector<std::array<std::uint32_t, 3>> faces;
  bool open = false;            // it has a rim: a sheet, that has no inside. It holds on the side on which the loose ones begin; nothing loose looks so
  std::uint32_t cells = 0;      // along its longest side, by which how far places are from a mesh is told; 0: 64, and more where it is thin
  float back = 0;               // metres that such a sheet's back lies behind it; 0: as a sheet of its size has it
};

struct StiffPose {
  std::array<float, 3> place{};
  std::array<float, 4> turn{1, 0, 0, 0};  // w x y z
  bool operator==(const StiffPose&) const = default;
};
/// How fast a pose goes: along the axes of the run's space, radians a second for the spin.
struct StiffSpeed {
  std::array<float, 3> speed{}, spin{};
  bool operator==(const StiffSpeed&) const = default;
};

struct StiffBody {
  std::uint32_t shape = 0;
  double mass = 0;       // kilograms; 0: nothing moves it but the scene
  float friction = .5f;  // of two that touch, the root of both's product holds
  float bounce = .2f;    // how much of its speed a knock gives back; of two that touch, the larger
  float roll = 0;        // metres: how far beside its middle a push has to be before it rolls or turns on the spot
  StiffPose start;
  StiffSpeed going;      // as it begins, where nothing leads it then
  float size = 1;        // how many times as large as its shape it is
};

/// Two bodies that hold together at some places: at one they turn against each other any way, by two they are a hinge, by several, spread
/// over a break, they are glued.
struct StiffTie {
  std::array<float, 3> a{}, b{};  // the place on each, in its shape's own space, as large as the shape is; of kNoBody in the run's
};
struct StiffJoint {
  static constexpr std::uint32_t kNoBody = 0xFFFFFFFF;
  std::uint32_t a = 0, b = kNoBody;  // kNoBody: the run's space itself
  std::vector<StiffTie> ties;  // none: they only don't touch each other
  float slack = 0;             // metres by which the places may part before they are held: a rope's length
  float most = 0;              // newtons that it bears; what takes more breaks it, once and for all. 0: nothing does
  std::array<float, 3> way{};  // in a's shape's space, square to a break: pressed together it bears more than pulled apart. 0 0 0: no matter which way
  float slows = 0;             // how much of the spin that they have against each other is lost, a second
  float eases = 0;             // 0 to below 1: by how much it gives way further when a pull lasts, within hundredths of a second, so that what bounces on it comes to rest
  bool meets = false;          // whether the two touch each other all the same
  float stiff = 1;             // above 0 to 1: how stiffly it holds, of the stiffest
};

/// Of one body in one step, where that is more than falling and being pushed.
struct StiffLed {
  std::uint32_t body = 0;
  enum class How : std::uint32_t { Loose, Led, Away, Thrown } how = How::Loose;  // Led: the scene says where it is; Away: it isn't there; Thrown: loose from at0, as fast as going0
  StiffPose at0, at1;    // at both ends of the step, and how fast it goes there; the turns' numbers lie on one side
  StiffSpeed going0, going1;
  std::array<float, 3> push{}, twist{};  // newtons and newton metres on one that is loose, through the whole step
  bool operator==(const StiffLed&) const = default;
};
struct StiffGiven {
  std::array<float, 3> gravity{0, 0, -9.81f};
  std::vector<StiffLed> led;  // in the order of their bodies. A body that isn't there is loose, or stands still where it has no mass
};

struct Stiff {
  std::vector<StiffShape> shapes;
  std::vector<StiffBody> bodies;
  std::vector<StiffJoint> joints;
  double step = 1. / 60;  // seconds
  std::uint32_t steps = 1;
  /// Steps before the first sample in which it is tried what stays where it is put: that rests there, to the bit, until something
  /// stirs it. 0: everything is taken to be on its way.
  std::uint32_t tries = 24;
  std::uint32_t room = 0;  // for so many places where they nearly touch at first; 0: by how many bodies there are. What runs over gets more, and nothing of what is given hangs on it
};

/// `given`: by step of the story, from 1; the steps before it are given what the first begins with. A sample is one block: of each
/// body the place, the turn (x y z w), the speed and the spin of its shape's own space, thirteen numbers. Throws std::runtime_error where
/// the numbers are none that can be worked out, and says why.
std::unique_ptr<Plan> stiff_plan(Stiff stiff, std::function<StiffGiven(std::uint32_t)> given, std::vector<struct StiffOverlap>* overlaps = nullptr);
/// Two bodies, one at least loose, that reach into each other where they begin, and how far, metres: they are parted slowly.
struct StiffOverlap {
  std::uint32_t a = 0, b = 0;
  double deep = 0;
};

/// Says how much joints bear (StiffJoint::most), each by the area of its break, so that what they hold together begins to break where it hits something
/// hard as fast as `speed`, metres a second. And how stiffly they hold, by that area too: a sliver that held as stiffly as a whole face
/// would take what the faces beside it should bear, and break of it.
struct StiffGlue {
  std::uint32_t joint = 0;
  double area = 0, speed = 0;
};
void stiff_glue(Stiff& stiff, const std::vector<StiffGlue>& glue);

/// What a shape is by itself: how large, where its middle is, and how it resists being turned, for one kilogram a cubic metre.
/// Throws std::runtime_error where it has no inside.
struct StiffWeight {
  double volume = 0;
  std::array<double, 3> middle{};
};
StiffWeight stiff_weight(const StiffShape& shape);
/// How far a place is from a shape's skin, both in its own space: below 0 inside, but of an open sheet never.
std::function<double(const std::array<double, 3>&)> stiff_far(const StiffShape& shape);

}  // namespace palladion::sim
