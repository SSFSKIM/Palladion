// The surfaces of the trial of triangles by the picture (docs/doperpowers/ledgers/2026-12-25-triangles-by-the-picture-trial.md),
// each as a formula of (u, v) with its range, the cameras that looked at it, and the grid that a careful author would state.
// Its rock isn't here: the noise that it was made of is no operation of a formula.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"

namespace palladion::eval::testing {

struct Look {
  std::array<double, 3> eye, at;
  double fov = 38;  // of the picture's height, in degrees
};

struct Shape {
  std::string name;
  Builder graph;
  std::vector<std::uint32_t> outputs;  // x, y, z
  double u0 = 0, u1 = 1, v0 = 0, v1 = 1;
  bool closed_u = false, closed_v = false;
  std::uint32_t bases_u = 1, bases_v = 1;  // coarsest patches of 16 cells
  double time = 0;                         // at which it is looked at as a still
  double tight = .8;                       // how much of its bound some edge misses at least
  std::uint32_t stated_u = 1000, stated_v = 1000;  // cells
  std::function<Look(double)> flight;      // from 0 to 1, over two seconds
  bool morphs = false;                     // its time goes from 0 to 1 with the flight
};

/// storm, wind, ripple, ripple-wide, crease, sphere, torus, sheet (which bends into a tube with time), jump and plane.
std::vector<Shape> shapes();

}  // namespace palladion::eval::testing
