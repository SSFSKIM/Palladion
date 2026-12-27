// Things with a distance to their skin, each in a space of its own, as the kernels have them (shaders/sim/shape_far.slang): what a smoke or a liquid
// comes out of, or goes round.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "distances.h"
#include "palladion/sim/gas.h"
#include "record.h"

namespace palladion::sim::gas {

struct Shapes {
  std::vector<Shape> shapes;
  std::vector<Distances> grids;          // of each shape, empty where it is no mesh
  std::vector<std::array<V3, 2>> boxes;  // round each shape, in its own space
  std::vector<float> flat;               // the meshes' distances, one behind the other
};
/// Throws std::runtime_error where one has no size; `of` says what they are to whom.
Shapes shapes_of(std::span<const GasShape> shapes, const std::string& of);

using D3 = std::array<double, 3>;
struct Where {
  std::array<double, 12> to{}, own{}, rate{};  // to the scene; to its own space; from a place in the scene the speed of its point there, metres a second
  double scale = 0;                            // 0: it has no size now
};
D3 rows(const std::array<double, 12>& r, const D3& x);
/// Where a shape is `t` of the way through a step of so many seconds.
Where where(const GasPose& p, double t, double step);
/// As the kernels' farFrom; `exact` as they, else a mesh's roughly.
double far_from(const Shapes& f, std::uint32_t k, const Where& w, const D3& x, bool exact = false);

}  // namespace palladion::sim::gas
