// The calibration queue form. A lane sets InstanceContext::empty_bracket and ::handover_bracket,
// records its measured unit, then calls KeepAwake::execute. run_times returns the hand-over separately;
// the unit's empty pair is still B. Nothing here depends on a particular lane's registry or shaders.
#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

#include "palladion/gpu/gpu.h"

namespace palladion::graph::check {

struct HeldOthers;  // frame_admit.h

inline constexpr std::size_t kPreflightExecutions = 50;
inline constexpr std::uint64_t kAwakeBandNs = 20'000;
struct AwakeSample {
  std::uint64_t handover_ns = 0, empty_ns = 0, work_ns = 0;
};

struct Preflight {
  std::string verdict;
  std::uint64_t floor_ns = 0;
  double empty_median_ns = 0;
  std::size_t within = 0;
  std::uint64_t work_spread_ns = 0;  // max - min over all work-bearing intervals, before the judge's cap
};

/// At least 95% within 20 us of this point's own floor; the median of its empty pairs strictly below 10 us.
Preflight judge_preflight(std::span<const AwakeSample> samples);

struct SubmissionArm {
  std::uint32_t submissions = 0;
  std::uint64_t wall_ns = 0;  // first submit (filler included) to measured completion, no recording or reading
  /// Sums over the same tiny segments, by bracket: set only when every one of the six brackets passed the shared
  /// validator (take.h, stampInterval); an invalid one is the arm's named error instead.
  AwakeSample sums;
  std::uint64_t waits = 0;    // the rounds its frames' admissions and records waited for room: nonzero fails its take
};

class KeepAwake {
 public:
  /// Warm once before starting the sitting. settle is for a trace device that needs its driver to advance it.
  explicit KeepAwake(gpu::Device& device, std::function<void()> settle = {});

  /// Records the unbracketed filler, submits both in immediate succession, waits on the measured one.
  /// Returns its serial, zero on failure. The caller owns the measured frame, recording and pipelines; `held` names
  /// what it holds in the frame root while the filler is admitted and recorded (the measured frame).
  /// `waits`, when set, gains the rounds the filler's admission and record waited for room (a timed figure that spans
  /// them is no measurement: take.h).
  gpu::Serial execute(std::span<const gpu::SegmentRef> measured, HeldOthers held, std::string& error,
                      std::uint64_t* waits = nullptr) const;

  /// The same filler alone: wall time including admission, recording, submission, wait and release.
  /// `waits` as execute's: a sample whose filler waited fails its take.
  std::uint64_t filler_wall_ns(std::string& error, std::uint64_t* waits = nullptr) const;
  std::uint32_t rounds() const { return rounds_; }

  /// Report only: two segments with six stamps each (the most that fit in a single submission), queued
  /// separately or together behind the same filler. No idle, recording or wait between segments. A bracket the shared
  /// validator refuses (take.h, stampInterval: a stamp missing or pending, the pair reversed, or the work bracket
  /// zero-length; the hand-over and empty brackets may read zero) is `error`, named by its segment and bracket.
  SubmissionArm submission_arm(bool separate, std::string& error) const;

 private:
  gpu::Serial launch(std::span<const gpu::SegmentRef> measured, bool separate, std::uint64_t* wall_ns,
                     HeldOthers held, std::string& error, std::uint64_t* waits) const;
  gpu::Device& device_;
  std::function<void()> settle_;
  std::shared_ptr<gpu::Pipeline> pipeline_;
  std::uint32_t rounds_;
};

}  // namespace palladion::graph::check
