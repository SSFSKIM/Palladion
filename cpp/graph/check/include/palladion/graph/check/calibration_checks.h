// CPU and timed-device checks of a fitted row. Link pld_graph_calibrate_io; no lane's registry,
// harness, shaders or test framework are required.
#pragma once
#include "palladion/graph/check/calibrate.h"
#include "palladion/graph/check/keep_awake.h"
#include "palladion/graph/registry.h"

namespace palladion::graph::check {

/// The tight-point overcharge bound and, when available, the exact charge of the lowered plan.
/// Returns a named failure or the empty string; `line` receives the factors on either outcome.
std::string check_tight_charge(const std::string& name, const TightCharge& charge,
                               std::optional<unsigned __int128> plan_fs, std::string& line);

using PlanCharges = std::map<std::size_t, unsigned __int128>;  // sweep input index -> K x PassCut::at_fs
/// Only a measured check of every tight price can authorize a passing sweep verdict. A replay
/// prints the numerical factors but never yields this token. Errors withdraw the fit's claim.
class MeasuredRowCheck {
 public:
  const std::vector<std::string>& errors() const { return errors_; }

 private:
  friend class CalibrationArtifactWriter;
  friend MeasuredRowCheck check_calibration_row(CostCalibration&, const PlanCharges&);
  MeasuredRowCheck() = default;
  std::vector<std::string> errors_;
  std::string run_id_;
  std::size_t points_ = 0;
  Cost row_;
};

MeasuredRowCheck check_calibration_row(CostCalibration& fit, const PlanCharges& lowered);
void replay_calibration_row(CostCalibration& fit);

/// Raw bracket ceiling; a multi-dispatch run is not a single dispatch.
std::string single_dispatch_refusal(const RunTime& run, const std::string& kind,
                                    std::uint64_t ceiling_ns = kDispatchNsCeiling);

/// The lane selects the implementation and supplies its warmed filler on Apple. Configure the
/// instance before instantiation; check each unit before submission, then use awake->execute for it.
struct ChainMeasurement {
  std::string implementation;
  const KeepAwake* awake = nullptr;
  RunGranularity granularity = RunGranularity::Node;
  /// Optional narrower cohort (one occurrence at a time when the full set would exceed the cap).
  std::function<bool(const Work&)> select{};
  std::vector<std::uint64_t> handovers_ns{};
  std::uint32_t max_commits = 0;
  void configure(InstanceContext& ctx) const;
  std::string check_submission(const Unit& unit) const;
};
std::string chain_handover_line(const std::string& name, const ChainMeasurement& timing);

/// One call of execute makes one execution; invoke read for each unit after its wait and before
/// releasing the recording. A null measurement is the ordinary, all-stages arm.
using ChainObserver = std::function<void(const gpu::Device&, const Instance&, std::uint32_t, const gpu::Recording&)>;
RunJudgement judge_bracketed_chain(const gpu::Device& device, const std::string& name, const RunJudgeOptions& options,
                                   ChainMeasurement* measurement,
                                   const std::function<std::string(const ChainObserver& read)>& execute);

/// Require every expected run of the selected implementation to receive an envelope verdict.
struct ChainChecks {
  std::vector<std::string> failures;
  std::size_t judged = 0;
  void add(const std::string& name, const std::string& implementation, std::size_t expected, const RunJudgement& result);
};

}  // namespace palladion::graph::check
