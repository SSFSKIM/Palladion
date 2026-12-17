// GraphCost.StampGaps (test-only; cost_runs.cpp): where a per-dispatch bracket's time goes on Metal, single samples.
// On Metal each Timestamp pass ends its commit, so a dispatch bracketed on its own (time_each_dispatch) spans a commit
// boundary: its bracket is the GPU's idle before its commit plus that commit's own GPU span. Three chains of K equal
// chunks (chunk_runs.h), interleaved, kTimingWarmups + kTimingRepeats executions each:
//   short      K short dispatches, each bracketed
//   control    K dispatches of about control_target_ns each (the extent calibrated from a stamp-free probe where the
//              device measures; the guess otherwise), each bracketed
//   stampfree  the short chain's K dispatches in one commit, one bracket: run/K
// One line per (chain, execution, dispatch), prefix "stampgaps", fields key=value; "na" where a figure is not known.
// No new GPU code path: register_runs' kernels, the instance's own Timestamp passes (time_each_dispatch, `timed`),
// dispatch_times (dispatch_timing.h) and the backend's per-commit feedback times (testkit::commitTimes, injected).
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "chunk_runs.h"

namespace palladion::graph::check {

/// A submission's commits, each its GPU start and end in host seconds (testkit::commitTimes; empty where the backend
/// keeps none: every backend but Metal).
using CommitTimes = std::function<std::vector<std::pair<double, double>>(gpu::Serial)>;

/// Metal's stamp-to-commit mapping (device_mtl.mm, MtlBackend::submit): a submission's i-th timestamp ends its commit i,
/// so S timestamps make S commits, or S + 1 when work follows the last. "" when `commits` agrees.
std::string commit_mapping_error(std::uint32_t stamps, std::size_t commits);

/// The commit a bracket opened by the submission's stamp `open` holds (commit open + 1, ended by the closing stamp):
/// its own GPU span, and the GPU's idle between the end of the commit before it (the one the opening stamp ended) and
/// its start. None where either commit is out of range or Metal reported no time for it.
struct CommitGap {
  std::optional<std::int64_t> idle_ns;
  std::optional<std::int64_t> commit_ns;
};
CommitGap commit_gap(const std::vector<std::pair<double, double>>& times, std::uint32_t open);

struct StampGapsConfig {
  RunStage stage{"g.run.filter", 4};
  /// 58 chunks with g.source and g.encode: 60 dispatches, 120 stamps, one recording and one submission a chain.
  std::uint32_t chunks = 58;
  std::uint32_t short_width = 1920, short_rows = 2;
  std::uint32_t control_width = 1920, control_rows = 96;  // the guess, calibrated where the device measures
  std::uint64_t control_target_ns = 150'000;
  std::uint64_t max_pixels = std::uint64_t(12) << 20;    // the control raster's most
  /// Every submission must carry its commits' times (Metal): their absence fails the arm.
  bool require_commit_times = false;
};

/// Runs the three chains and prints their lines. Every bracket must be answered and nonnegative, each chain's cut must
/// be K chunks, and, where commit times exist, every submission's commits must agree with its stamps: else it fails by
/// name. Under validation (read from the device) it runs and checks the same and prints that it is not a measurement.
void stamp_gaps_arm(const Exec& base, const StampGapsConfig& cfg, const CommitTimes& commit_times);

}  // namespace palladion::graph::check
