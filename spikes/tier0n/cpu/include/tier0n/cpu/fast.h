// C0+'s faster strip builder (spike/tier0-native, spikes/tier0n/cpu/): production's function, restructured.
// Its output equals production's StripBuilder under tier0n::compare on every frame, and byte for byte
// (StripBuffer::same_content) when written into a StripBuffer.
//
// What changed against production (cpp/render/tier0/src/strips.cpp), none of it in the arithmetic:
//   - a spin-then-sleep pool (pool.h) instead of condition-variable wake-ups at every phase;
//   - flatten and bucket fused per item, with no allocation per path or per item; the per-row item lists
//     built in parallel; rows processed heaviest first;
//   - per (item, row): touched tiles counted with stamps instead of sort + unique, and the deltas and
//     (tile, piece) pairs ordered by insertion or counting sort (both stable, so the order is production's
//     to the element) instead of std::stable_sort / std::sort with their allocations;
//   - per-thread and per-row state on separate cache lines (production's adjacent rows share lines);
//   - validation builds no string unless it throws;
//   - output written once, in parallel, into its final layout: production's StripBuffer arrays, or a
//     caller's region laid out as GpuResolve packs one step (UploadSink: mapped GPU memory).
#pragma once
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "palladion/render/tier0/strips.h"

namespace tier0n::cpu {

namespace t0 = palladion::render::tier0;

// One step's words as production's GpuResolve packs them (gpu_resolve.cpp record()): tiles | commands |
// data | simple | complex, with the paints in a region of their own. reserve() is called once per build,
// from the calling thread, when the sizes are known; the build then writes both regions in parallel.
struct UploadLayout {
  uint64_t tile_base = 0, cmd_base = 0, data_base = 0, simple_base = 0, complex_base = 0, words = 0;
  uint64_t simple_n = 0, complex_n = 0, paints = 0;
};
struct UploadSink {
  virtual ~UploadSink() = default;
  virtual void reserve(const UploadLayout& layout, uint32_t** words, t0::Paint** paints) = 0;
};

class FastBuilder {
 public:
  explicit FastBuilder(int threads = 0);
  ~FastBuilder();
  int threads() const;
  // As StripBuilder::build. With a sink, the words and paints go to the sink, and `out` keeps the
  // header fields and the stats with its arrays emptied.
  void build(const t0::DisplayList& list, const t0::Config& config, t0::StripBuffer& out, UploadSink* sink = nullptr);
  // Wall ms of the last build's phases: prepare, items (flatten + bucket), lists, rows, write.
  const std::map<std::string, double>& stage_ms() const;
  const UploadLayout& layout() const;
  // Runs f(i, thread) for i in [0, n) on the builder's pool.
  void parallel(int n, const std::function<void(int, int)>& f);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace tier0n::cpu
