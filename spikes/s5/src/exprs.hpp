// The 20 S5 expressions: the kinds real scenes use (plotted functions, parametric curves,
// parametric surfaces with derivative normals), with their sample domains and visible windows.
#pragma once
#include "exprir.hpp"
#include <string>
#include <vector>

namespace s5 {

enum class Kind { Plot, Curve, Surface };

struct ExprDef {
  std::string id, name, formula;
  Kind kind; bool is3d = false;
  double u0 = 0, u1 = 1, v0 = 0, v1 = 0, t = 0;
  double lo[3] = {-1e30, -1e30, -1e30}, hi[3] = {1e30, 1e30, 1e30};  // visible window per output
  double extent = 1;              // isotropic scale (curves/surfaces); plots use hi-lo per axis
  std::vector<std::pair<double,double>> specials;   // discontinuities, branch points, singular points
  std::vector<std::string> tags;
  Graph g;
};

// `nonce` is folded in as an exactly-neutral edit (`+ nonce*0` would be folded away, so the
// nonce instead enters as a distinct literal the kernel writes to its header): see emitters.
std::vector<ExprDef> make_exprs();
// Size probe: the epicycle curve of E15 with `terms` terms (a Fourier drawing scene uses hundreds).
ExprDef make_epicycle_expr(int terms);

struct Sample { float u, v; };
std::vector<Sample> make_samples(const ExprDef& e);

} // namespace s5
