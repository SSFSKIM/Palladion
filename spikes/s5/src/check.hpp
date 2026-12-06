// The registered CPU-match tolerance (see the findings, section "Registered tolerance").
#pragma once
#include "exprs.hpp"
#include <string>
#include <vector>

namespace s5 {

constexpr double POS_TOL = 1e-4;          // position error, fraction of the visible extent
constexpr double DIR_TOL = 1e-3;          // tangent / normal angle, radians
constexpr double NEAR_REL = 1.0 / 65536;  // decision margin counted as "at the threshold"
constexpr double ERR_K = 2.0;             // tolerance widens to ERR_K x the modeled f32 error bound where larger
constexpr double DEGEN_DIR = 0.5;         // direction bound above this (radians) = singular direction, excluded
constexpr double CLAMP_MARGIN = 0.01;     // plots: positions clamped to the window +- 1%

struct CheckResult {
  int samples = 0, pass = 0, fail = 0;
  int pos_checked = 0, dir_checked = 0;
  int excl_nan_pos = 0, excl_offscreen_dir = 0, excl_degenerate_dir = 0, excl_nonfinite_deriv = 0;
  int near_samples = 0, resolved_by_branch = 0, widened_pos = 0, widened_dir = 0;
  double max_pos_err = 0, max_dir_err = 0;   // pos in units of the extent, dir in radians
  double max_pos_err_strict = 0, max_dir_err_strict = 0;  // over samples whose tolerance was not widened
  std::string first_fail;
  bool ok() const { return fail == 0; }
};

// gpu: the mode-0 output buffer (header of 4 floats, then 12 floats per sample).
CheckResult check(const ExprDef& e, const std::vector<Sample>& s, const float* gpu);
std::string to_json(const CheckResult& r);

} // namespace s5
