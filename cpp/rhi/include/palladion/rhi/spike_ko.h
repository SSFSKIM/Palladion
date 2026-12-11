// Spike B's knock-out runs of the encode job (branch spike/gpu-layer-ko only; never on main).
// spikes/gpulayer/notes/knockouts.md says what each knock-out skips and how the runs are made.
//
// PALLADION_SPIKE_KO, read once (palladiond reads it at start):
//   unset, "" or "none"  today's code, unchanged;
//   "null"               the hardware sink converts into the encoder's surface as today and hands it
//                        to no encoder: the surface is released once the conversion's submission
//                        completed (the render ceiling);
//   "nodispatch"         "null", and no dispatch or draw reaches the GPU's command stream (passes are
//                        still begun and ended, uploads, copies and clears still made, submissions
//                        still made and completed): the CPU ceiling;
//   "replay"             "null", and the encode job's first frame is rendered as today, then every
//                        later frame re-records that frame's GPU work (uploads, passes, composite;
//                        the sink's conversion) with no CPU frame work: the GPU ceiling.
// PALLADION_SPIKE_STAGES=1 times the frame path's stages on per-thread CPU clocks (Stage below).
// PALLADION_SPIKE_WORKERS=N gives renderers the daemon makes N strip-builder threads, the caller
// included (1: the strip build runs on the job's thread alone), in place of the preset's.
// PALLADION_SPIKE_STATS names a file the encode job appends one JSON line to per job.
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

namespace palladion::spike {

enum class Ko : std::uint8_t { None, Null, NoDispatch, Replay };

inline Ko ko() {
  static const Ko k = [] {
    const char* v = std::getenv("PALLADION_SPIKE_KO");
    if (!v || !*v || !std::strcmp(v, "none")) return Ko::None;
    if (!std::strcmp(v, "null")) return Ko::Null;
    if (!std::strcmp(v, "nodispatch")) return Ko::NoDispatch;
    if (!std::strcmp(v, "replay")) return Ko::Replay;
    std::fprintf(stderr, "PALLADION_SPIKE_KO=%s: not none, null, nodispatch or replay\n", v);
    std::abort();
  }();
  return k;
}
inline const char* ko_name() {
  switch (ko()) {
    case Ko::None: return "none";
    case Ko::Null: return "null";
    case Ko::NoDispatch: return "nodispatch";
    case Ko::Replay: return "replay";
  }
  return "?";
}
inline bool null_sink() { return ko() != Ko::None; }
inline bool skip_dispatch() { return ko() == Ko::NoDispatch; }
inline bool replay() { return ko() == Ko::Replay; }

inline bool stages_on() {
  static const bool on = [] {
    const char* v = std::getenv("PALLADION_SPIKE_STAGES");
    return v && !std::strcmp(v, "1");
  }();
  return on;
}

// The strip builder's thread count PALLADION_SPIKE_WORKERS asks for; -1 when unset (the preset's).
inline int workers() {
  static const int n = [] {
    const char* v = std::getenv("PALLADION_SPIKE_WORKERS");
    return v && *v ? std::atoi(v) : -1;
  }();
  return n;
}

inline std::uint64_t thread_cpu_ns() {
  timespec ts{};
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
  return std::uint64_t(ts.tv_sec) * 1000000000ull + std::uint64_t(ts.tv_nsec);
}
inline std::uint64_t wall_ns() {
  return std::uint64_t(
      std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
}

// The frame path's stages, each timed on the thread that runs it (the job's worker, but kPool).
enum Stage : std::uint8_t {
  kEval,          // PackageFrames::snapshot: evaluation, realisation, serialisation, the producer's check
  kKey,           // frame key and render key
  kCache,         // the frame cache's lookup (a frame neither reused nor repeated, with the cache on)
  kValidate,      // FrameRenderer::submit's validate_snapshot
  kTier1Prepare,  // Tier1Pass::prepare (frames with Tier-1 content), the pass made on the first
  kTier0Lists,    // tier0::overlay_lists
  kTier0Strips,   // the strip build on the calling thread (its pool's workers: kPool)
  kTier0Check,    // GpuResolve::check
  kAcquire,       // FrameSlots::acquire (blocks while every slot is in flight)
  kRecord,        // beginCommands to the frame's submit: pre-pass, Tier 0's uploads and pass, uniforms,
                  // the 3D steps and composites
  kSubmit,        // Device::submit of the frame's encoder
  kFinish,        // FrameRenderer::finish: the wait, Tier 1's counter check, failedBetween
  kDeliver,       // the encode job's per-frame callback: the sink's record, submit and submitted
  kSinkFinish,    // the sink's finish at the end of the job (the encoder's drain)
  kPool,          // the strip builder's worker threads (thread 0 is the caller, in kTier0Strips)
  kStageCount
};
inline const char* stage_name(Stage s) {
  static const char* const names[] = {"eval",   "key",    "cache",  "validate", "tier1_prepare",
                                      "tier0_lists", "tier0_strips", "tier0_check", "acquire", "record",
                                      "submit", "finish", "deliver", "sink_finish", "pool"};
  return names[s];
}

struct Stages {
  std::atomic<std::uint64_t> cpu[kStageCount] = {};
  std::atomic<std::uint64_t> wall[kStageCount] = {};
  std::atomic<std::uint64_t> count[kStageCount] = {};
  void reset() {
    for (int i = 0; i < kStageCount; ++i) cpu[i] = 0, wall[i] = 0, count[i] = 0;
  }
  void add(Stage s, std::uint64_t c, std::uint64_t w) {
    cpu[s].fetch_add(c, std::memory_order_relaxed);
    wall[s].fetch_add(w, std::memory_order_relaxed);
    count[s].fetch_add(1, std::memory_order_relaxed);
  }
};
inline Stages& stages() {
  static Stages s;
  return s;
}

// Times its scope as stage `s` when PALLADION_SPIKE_STAGES=1; costs one branch otherwise.
class StageTimer {
 public:
  explicit StageTimer(Stage s) : s_(s), on_(stages_on()) {
    if (on_) c0_ = thread_cpu_ns(), w0_ = wall_ns();
  }
  ~StageTimer() { stop(); }
  void stop() {
    if (!on_) return;
    on_ = false;
    stages().add(s_, thread_cpu_ns() - c0_, wall_ns() - w0_);
  }
  StageTimer(const StageTimer&) = delete;
  StageTimer& operator=(const StageTimer&) = delete;

 private:
  Stage s_;
  bool on_;
  std::uint64_t c0_ = 0, w0_ = 0;
};

}  // namespace palladion::spike
