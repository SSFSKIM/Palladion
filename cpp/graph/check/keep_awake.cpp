#include "palladion/graph/check/keep_awake.h"
#include "frame_admit.h"
#include "take.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <vector>

#include "palladion/graph/check/dispatch_timing.h"
#include "palladion/shaders/pld_graph_awake_shaders.h"

namespace palladion::graph::check {

Preflight judge_preflight(std::span<const AwakeSample> samples) {
  if (samples.size() != kPreflightExecutions) return {"sample-count"};
  Preflight result;
  const auto [lo, hi] = std::ranges::minmax_element(samples, {}, &AwakeSample::work_ns);
  result.floor_ns = lo->work_ns;
  result.work_spread_ns = hi->work_ns - lo->work_ns;
  std::vector<std::uint64_t> empty;
  for (const auto& s : samples) {
    if (s.work_ns - result.floor_ns <= kAwakeBandNs) ++result.within;
    empty.push_back(s.empty_ns);
  }
  std::ranges::sort(empty);
  const auto mid = empty.size() / 2;
  result.empty_median_ns = 0.5 * double(empty[mid - 1]) + 0.5 * double(empty[mid]);
  result.verdict = result.within * 100 < 95 * samples.size() ? "work-spread"
                   : result.empty_median_ns >= 10'000 ? "empty-median" : "pass";
  return result;
}

namespace {

using Clock = std::chrono::steady_clock;
std::uint64_t elapsed_ns(Clock::time_point start) {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
}

constexpr std::uint32_t kGroups = 2048;
// On the mini, 640 rounds gave a 2.280 ms median end to end (20261216-182528-c12-n3-gate-preflight-34fbab6d0-34fbab6-45403).
// At about 3.56 µs a round, 980 targets 3.5 ms. Preflight measures the fixed size; a sitting never adjusts it.
constexpr std::uint32_t filler_rounds(gpu::DeviceClass cls) {
  return cls == gpu::DeviceClass::AppleTile ? 980 : 0;  // no Vulkan sitting yet
}

struct Push {
  std::uint64_t dst;
  std::uint32_t rounds;
  float seed;
};
static_assert(sizeof(Push) == awake_shaders::push::keep_awake::gAwake::size);

constexpr std::uint32_t kSegments = 2, kStamps = 6, kPasses = kStamps + 1;
static_assert(kSegments * kStamps <= kCalibrationMaxCommits);

// One unbracketed load or the diagnostic's tiny segments. Each segment has private storage, so grouping
// the segments changes no dependencies. In either mode the caller holds this until every submission settles.
struct Loaded {
  std::shared_ptr<gpu::Frame> frame;
  std::shared_ptr<gpu::Recording> rec;
  std::uint64_t waits = 0;  // the rounds its admission and record waited for room (frame_admit.h)
  ~Loaded() {
    rec.reset();
    if (frame) frame->release();
  }
  // `others`: the frames the caller holds in the root meanwhile (the measured frame, or the tiny one, while the
  // filler's admission or placement waits: frame_admit.h, HeldOthers).
  bool make(gpu::Device& d, gpu::Pipeline* pipe, std::uint32_t rounds, bool tiny, HeldOthers others,
              std::string& error) {
    if (!pipe || !rounds) {
      error = "keep-awake: no filler pipeline or size for this class";
      return false;
    }
    const std::uint32_t n = tiny ? kSegments : 1, groups = tiny ? 1 : kGroups;
    gpu::PassGraph g;
    for (std::uint32_t i = 0; i < n; ++i) {
      auto& slot = g.slots.emplace_back();
      slot.key = i;
      slot.bytes = std::uint64_t(groups) * 64 * sizeof(std::uint32_t);
      g.uses.push_back({i, gpu::Access::Write, gpu::kStageCompute});
      g.lists.push_back({std::uint32_t(g.passes.size()), tiny ? kPasses : 1u});
      g.segments.push_back({i, 1});
      if (tiny)
        for (unsigned j = 0; j < 5; ++j) g.passes.push_back({gpu::PassKind::Timestamp, i, 0});
      g.passes.push_back({gpu::PassKind::Compute, i, 1});
      if (tiny) g.passes.push_back({gpu::PassKind::Timestamp, i + 1, 0});
    }
    Admitted a = admitWaiting(d, d.frameBudget(), d.need(g), "keep-awake", others);
    waits += a.waits;
    if (!a.frame) {
      error = a.error;
      return false;
    }
    frame = a.frame;
    const Readmit again{&d.frameBudget(), d.need(g), nullptr, {}};
    Recorded r = recordWaiting(d, frame, g, {}, {}, "keep-awake", &again, others);
    waits += r.waits;
    if (!r.rec) {
      error = r.error;
      return false;
    }
    rec = std::move(r.rec);
    const auto fail = [&] {
      error = "keep-awake: recording: " + rec->refusal();
      return false;
    };
    for (std::uint32_t i = 0; i < n; ++i) {
      auto* list = rec->list(i);
      std::uint32_t p = g.lists[i].firstPass;
      if (tiny)
        for (unsigned j = 0; j < 5; ++j)
          if (!list->timestamp(p++)) return fail();
      auto* encoder = list->compute(p++);
      if (!encoder) return fail();
      const Push push{encoder->address(0), tiny ? 1u : rounds, 0.5f};
      encoder->dispatch(pipe, &push, sizeof push, groups);
      encoder->end();
      if (tiny && !list->timestamp(p)) return fail();
      if (!list->end()) return fail();
    }
    return true;
  }
};

}  // namespace

KeepAwake::KeepAwake(gpu::Device& device, std::function<void()> settle)
    : device_(device), settle_(std::move(settle)), rounds_(filler_rounds(device.deviceClass())) {
  if (rounds_) pipeline_ = device.computePipeline({awake_shaders::keep_awake(), "csKeepAwake", "calibration filler"});
}

gpu::Serial KeepAwake::launch(std::span<const gpu::SegmentRef> measured, bool separate, std::uint64_t* wall_ns,
                              HeldOthers held, std::string& error, std::uint64_t* waits) const {
  Loaded load;
  const bool made = load.make(device_, pipeline_.get(), rounds_, false, held, error);
  if (waits) *waits += load.waits;
  if (!made) return 0;
  const gpu::SegmentRef f{load.rec, 0};
  const auto first = separate ? measured.first(1) : measured;
  const auto start = Clock::now();
  const auto filler = device_.submit({&f, 1});
  const auto one = first.empty() ? filler : device_.submit(first);
  const auto last = separate ? device_.submit(measured.last(1)) : one;
  if (settle_) settle_();
  try {
    // A refused submission must still drain its predecessors, including the filler.
    device_.wait(last ? last : device_.mark());
    if (wall_ns) *wall_ns = elapsed_ns(start);
    if (!filler || !one || !last) {
      error = "keep-awake: submission refused: " + (!filler ? load.rec : first.front().recording)->refusal();
      return 0;
    }
    // Completion has already been delivered. Check the preceding outcomes too.
    if (!measured.empty()) device_.wait(filler);
    if (separate) device_.wait(one);
  } catch (const gpu::SubmissionFailed& e) {
    error = std::string("keep-awake: submission failed: ") + e.what();
    return 0;
  }
  return last;
}

gpu::Serial KeepAwake::execute(std::span<const gpu::SegmentRef> measured, HeldOthers held, std::string& error,
                               std::uint64_t* waits) const {
  if (measured.empty()) {
    error = "keep-awake: no measured segment";
    return 0;
  }
  return launch(measured, false, nullptr, held, error, waits);
}

std::uint64_t KeepAwake::filler_wall_ns(std::string& error, std::uint64_t* waits) const {
  const auto start = Clock::now();
  return launch({}, false, nullptr, {}, error, waits) ? elapsed_ns(start) : 0;
}

SubmissionArm KeepAwake::submission_arm(bool separate, std::string& error) const {
  SubmissionArm out;
  Loaded tiny;
  const bool made = tiny.make(device_, pipeline_.get(), rounds_, true, {}, error);
  out.waits += tiny.waits;
  if (!made) return out;
  const std::array<gpu::SegmentRef, kSegments> refs{{{tiny.rec, 0}, {tiny.rec, 1}}};
  if (!launch(refs, separate, &out.wall_ns, HeldOthers{1, tiny.frame->reserved()}, error, &out.waits)) return out;
  out.submissions = separate ? kSegments : 1;
  // Every bracket through the shared validator: the first invalid one is the arm's error, by name, and no sum is
  // kept (a reported sum never holds a zero standing for an invalid bracket).
  AwakeSample sums;
  for (std::uint32_t i = 0; i < kSegments; ++i) {
    const auto add = [&](std::uint32_t a, std::uint32_t b, const char* what, BracketKind kind, std::uint64_t& sum) {
      if (!error.empty()) return;
      const Measured<std::uint64_t> m =
          readBracket(std::string("keep-awake submission pair (") + (separate ? "separate" : "together") +
                          "): segment " + std::to_string(i) + "'s " + what + " bracket",
                      kind, *tiny.rec, i * kPasses + a, i * kPasses + b, gpu::kTimestampNotYet);
      if (!m.value) error = m.error;
      else sum += *m.value;
    };
    add(0, 1, "hand-over", BracketKind::Empty, sums.handover_ns);  // nothing between its stamps
    add(2, 3, "empty", BracketKind::Empty, sums.empty_ns);         // nothing between its stamps
    add(4, 6, "work", BracketKind::Work, sums.work_ns);            // the tiny dispatch
  }
  if (error.empty()) out.sums = sums;
  return out;
}

}  // namespace palladion::graph::check
