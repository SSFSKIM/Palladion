// Ground that water has shaped (`P.Terrain`, python/palladion/three_d/terrain.py): rivers that cut themselves in while the land rises,
// slopes that slide, and rain that carries what is loose down to where it slows.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace palladion::eval {

/// Places in rows, `cell` apart; heights and distances in one unit. The outermost of them are the ends of all rivers: they keep their heights.
struct Lattice {
  std::size_t across, along;
  double cell;
};

struct Rising {
  int steps = 50;
  double time = 0.05;            // of a step
  double steepest = 1.0;         // of a slope of the softest ground, as its tangent; where it is steeper it slides
  double bed = 0.0;              // how thick a hard and a soft layer are together; 0: all of it is alike
  double hard = 0.0;             // how much less the hard ones give, 0 to 1
  std::uint32_t seed = 0;
};
/// Rivers cut in by how much runs in them and how steep they are, while the land rises by `rise` a unit of time (the implicit way of Braun and
/// Willett, "A very efficient O(n) ... method to solve the stream power equation", 2013; water finds its way out of every hollow by
/// Barnes and others, "Priority-Flood", 2014). `sunk` moves the layers up and down from place to place. `area`: how much land each place drains.
void rivers(const Lattice& on, const Rising& by, std::span<const double> rise, std::span<const double> sunk, std::span<double> height, std::span<double> area);

struct Rain {
  std::size_t drops = 0;
  int hops = 60;
  double cuts = 0.3, lays = 0.3;  // the share of what a drop could still carry, or carries too much, that it takes or lets go at a hop
  double holds = 1.0;             // how much a drop carries
  std::uint32_t seed = 0;
};
/// Drops that run down one after another, take ground where they gain speed and leave it where they lose it (Beyer, "Implementation of a method for
/// hydraulic erosion", 2015). `soil` gains what they leave and loses what they take.
void rain(const Lattice& on, const Rain& by, std::span<double> height, std::span<double> soil);

/// What stands steeper than `steepest`, one of each place, slides down in `times` passes; `soil` gains it.
void slides(const Lattice& on, std::span<const double> steepest, int times, std::span<double> height, std::span<double> soil);

/// How much land drains through each place when its water divides among all that lie lower (Freeman, 1991), in cells.
void drains(const Lattice& on, std::span<const double> height, std::span<double> area);

}  // namespace palladion::eval
