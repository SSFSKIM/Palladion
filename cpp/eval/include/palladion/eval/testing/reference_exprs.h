// S5's 20 registered expressions (plots, parametric curves, surfaces), ported from
// spike/s5's exprs.cpp with FD4's change: the two sums (E09, E15) are loop nodes,
// not unrolled. For K1's tests and for K8's CPU-match test of the GPU evaluators,
// which judge them at the same sample points with S5's tolerance.
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "palladion/eval/expr_graph.h"

namespace palladion::eval::testing {

enum class Kind { Plot, Curve, Surface };

struct ReferenceExpr {
  std::string id, name, formula;
  Kind kind = Kind::Plot;
  bool is3d = false;
  double u0 = 0, u1 = 1, v0 = 0, v1 = 0;  // the parameter domain (v for surfaces)
  double time = 1.37;                     // the time S5 evaluated at
  std::array<double, 3> lo{}, hi{};       // plots: the visible window per component
  double extent = 0;                      // curves and surfaces: the visible size
  std::vector<std::pair<double, double>> specials;  // points where a decision or singularity sits
  std::vector<std::string> tags;          // "discontinuity", "conditional", "loop", "time", ...
  Graph graph;
  std::array<std::uint32_t, 3> outputs{};  // position (x, y, z); a plot is (x, f(x), 0)
  std::uint32_t params = 1;                // 1 for plots and curves, 2 for surfaces

  bool tagged(const std::string& tag) const;
};

/// E01-E20. With `loops` false, E09 and E15 are unrolled as S5 traced them.
std::vector<ReferenceExpr> reference_expressions(bool loops = true);
/// S5's epicycle size probe with `terms` terms, as one loop (K8: 200 terms).
ReferenceExpr epicycles(int terms, bool loop = true);

/// S5's sample points, f32-valued: 2048 evenly spaced (64 x 64 for surfaces), then
/// each special point and its neighbours at +-1 and +-2 ulp (at an exact zero, at
/// +-1e-6 and +-1e-5 of the domain width).
std::vector<std::array<double, 2>> sample_points(const ReferenceExpr& e);
/// The evenly spaced part of sample_points only.
std::vector<std::array<double, 2>> grid_points(const ReferenceExpr& e);

}  // namespace palladion::eval::testing
