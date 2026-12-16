// The test filter's fits (calibrate_filter.h's sweep), apart from its kernels: the sitting on the GPU and the CPU refit
// from its artifact (calibrate_io.h; graph-calibrate-refit) both build their specs through calibrate_filter_specs, so
// they cannot drift, and print the same lines.
#pragma once
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "palladion/graph/check/calibrate.h"
#include "palladion/graph/check/calibrate_io.h"

namespace palladion::graph::check {

/// The one candidate row: only {fixed, taps, texels, depth} can become the filter's Cost (the coordinator's ruling,
/// 2026-12-15: a form without texels loses depth, and depth is what prices a small chunk's serial loop).
inline constexpr std::string_view kFilterRowFit = "fixed+taps+texels+depth";
/// Printed beside the row as "comparison, not a Cost", so a sitting shows what depth bought. An older artifact
/// recording fixed+taps+texels refits it as this comparison (the same name and spec); its fixed+taps is refused by
/// name as a fit this build does not fit, and the row, not recorded there, is refused by name.
inline constexpr std::string_view kFilterComparisonFit = "fixed+taps+texels";

/// The tight-point overcharge bound and, when available, the exact charge of the lowered plan.
/// Returns a named failure or the empty string; `line` receives the factors on either outcome.
std::string check_filter_charge(const std::string& name, const TightCharge& charge,
                                std::optional<unsigned __int128> plan_fs, std::string& line);

/// A failed chain is evidence against the row, not against the measurements. Preserve it as a one-line note
/// for the CPU refit without rejecting or suppressing the sweep. The pending marker precedes the seal;
/// a completed verdict is appended only after both checks.
inline constexpr std::string_view kFilterFailureNote = "calibrate-filter row failed: ";
inline constexpr char kFilterPending[] = "calibrate-filter row verdict: pending";
inline constexpr char kFilterPassed[] = "calibrate-filter row verdict: passed";
inline constexpr char kFilterFailed[] = "calibrate-filter row verdict: failed";
using FilterPlanCharges = std::map<std::size_t, unsigned __int128>;  // sweep input index -> K x PassCut::at_fs
/// Check every tight point; only the timed job supplies plan charges. A failure leaves the fit and all its numbers
/// visible but withdraws its Calibrated claim. Returns the charge failures, separate from the chain verdicts.
std::vector<std::string> check_filter_row(CostCalibration& row, std::span<const std::string> failures,
                                          const FilterPlanCharges* planned = nullptr);

/// A fit as the filter reports it: the row as calibrate_cost made it; any other (the comparison) with the same numbers
/// but no Cost (an empty envelope, never Calibrated, no term calibrated), its refusal "a comparison, not a Cost" where
/// it had none, and its lines naming no Cost.
CostCalibration as_filter_fit(const std::string& name, CostCalibration c);

/// Every fit of the filter's sweep, by name: the row, then the comparison, for the run and the class.
std::vector<NamedSpec> calibrate_filter_specs(const std::string& run_id, std::optional<gpu::DeviceClass> device_class);

/// One fit's lines and its summary, to stdout (`calibrate-filter fit=<name> (<role>) ...`, the role "row",
/// "comparison, not a Cost", or "not one this build fits").
void print_filter_fit(const std::string& name, const CostCalibration& c);

/// The sitting's fits. The timed job defers checking and printing until it can supply the lowered charges.
std::vector<std::pair<std::string, CostCalibration>> fit_filter_points(std::span<const SweepPoint> points,
                                                                       const std::string& run_id,
                                                                       std::optional<gpu::DeviceClass> device_class,
                                                                       bool defer_checks = false);

/// The refit: every calibrate_filter_specs spec for the artifact's run and class, through refit_calibration (refused by
/// name where it is not the recorded one, or is recorded twice), each printed as the sitting prints it; then each
/// recorded fit this build does not fit, refused by name. An artifact naming no class is refused whole.
std::vector<std::pair<std::string, CostCalibration>> refit_filter_artifact(const CalibrationArtifact& a);

}  // namespace palladion::graph::check
