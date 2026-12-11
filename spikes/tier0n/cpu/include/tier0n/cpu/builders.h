// The C0+ workstream's strip builders (spike/tier0-native, spikes/tier0n/cpu/): production's builder
// with stage timers (ProfBuilder, the profile), and the faster builder (FastBuilder) that must compute
// production's function exactly (tier0n::compare equal on every frame).
#pragma once
#include <cstdint>
#include <memory>

#include "palladion/render/tier0/strips.h"

namespace tier0n::cpu {

namespace t0 = palladion::render::tier0;

// Wall-clock ms of each stage of one build; the *_thread_ms fields are summed over threads.
struct StageTimes {
  double prepare = 0, flatten = 0, bucket = 0, bucket_serial = 0, rows = 0, assemble = 0, total = 0;
  double pieces_thread_ms = 0, sort_thread_ms = 0, tiles_thread_ms = 0, emit_thread_ms = 0, row_thread_ms = 0;
  double row_max_ms = 0;  // the slowest single row
};

class ProfBuilder {
 public:
  explicit ProfBuilder(t0::ThreadPool& pool);
  ~ProfBuilder();
  void build(const t0::DisplayList& list, const t0::Config& config, t0::StripBuffer& out);
  StageTimes times;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace tier0n::cpu
