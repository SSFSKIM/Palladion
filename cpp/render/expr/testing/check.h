// S5's registered CPU-match tolerance (docs/doperpowers/ledgers/2026-12-05-p1-s5-findings.md,
// "Registered tolerance", fixed in 1334d5a before any GPU run; FD15 keeps it unchanged),
// ported from spike/s5's check.cpp onto K1's evaluators: the authority is
// eval::Program in f64 at the f32 parameters the GPU received, the widening is its f32
// bound (Program::bound), and the decisions within 2^-16 of their threshold are forced
// both ways (Decisions).
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/testing/reference_exprs.h"

namespace palladion::render::expr::testing {

inline constexpr double kPosTol = 1e-4;           // position error, fraction of the visible extent
inline constexpr double kDirTol = 1e-3;           // tangent or normal angle, radians
inline constexpr double kNearRel = 1.0 / 65536;   // a decision margin counted as at the threshold
inline constexpr double kErrK = 2.0;              // the tolerance widens to 2x the f32 bound where larger
inline constexpr double kDegenerateDir = 0.5;     // a direction bound above this is a singular direction
inline constexpr double kClampMargin = 0.01;      // plots: positions clamped to the window +- 1%

/// What a GPU evaluator computed for one sample. `from_output` undoes the ABI's
/// substitutions: a flagged position, derivative or derivative normal reads as NaN, so
/// S5's rule holds as registered (a GPU NaN where the CPU value is compared fails).
struct GpuSample {
  std::array<float, 3> p{}, du{}, dv{}, n{};
  /// The position was not finite: the stream holds 0 for each non-finite component
  /// (abi.h), so neither which component nor its sign survives. The judge accepts it
  /// where S5's would accept a GPU infinity of either sign in some component.
  bool p_nonfinite = false;
  /// `a` and `b`: the sample's six words of streams A and B; `flags` its flag word.
  static GpuSample from_output(const float* a, const float* b, std::uint32_t flags);
};

struct CheckResult {
  int samples = 0, pass = 0, fail = 0;
  int pos_checked = 0, dir_checked = 0;
  int excl_nan_pos = 0, excl_offscreen_dir = 0, excl_degenerate_dir = 0, excl_nonfinite_deriv = 0;
  int near_samples = 0, resolved_by_branch = 0, widened_pos = 0, widened_dir = 0, unbounded = 0;
  double max_pos_err = 0, max_dir_err = 0;
  double max_pos_err_strict = 0, max_dir_err_strict = 0;  // over samples whose tolerance was not widened
  std::string first_fail;
  bool ok() const { return fail == 0; }
  std::string json() const;
};

/// Judges `gpu` (one entry per point of `points`, as (u, v)) against the CPU evaluator.
CheckResult check(const eval::testing::ReferenceExpr& e, const std::vector<std::array<double, 2>>& points,
                  std::span<const GpuSample> gpu);

}  // namespace palladion::render::expr::testing
