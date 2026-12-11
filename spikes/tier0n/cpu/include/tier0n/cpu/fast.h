// C0+'s faster strip builder (spike/tier0-native, spikes/tier0n/cpu/): production's function, restructured.
// Its output equals production's StripBuilder under tier0n::compare on every frame (and, with the
// default layout, byte for byte: same_content).
#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>

#include "palladion/render/tier0/strips.h"

namespace tier0n::cpu {

namespace t0 = palladion::render::tier0;

// Where the build writes its words: production's StripBuffer vectors, or one caller-provided region laid
// out as production's GpuResolve packs a step (tiles | commands | data | simple | complex, in words) with
// the paints in a second region. `reserve` is called once the sizes are known and returns the two regions.
struct UploadSink {
  virtual ~UploadSink() = default;
  virtual void reserve(uint64_t words, uint64_t paints, uint32_t** word_ptr, t0::Paint** paint_ptr) = 0;
};

class FastBuilder {
 public:
  explicit FastBuilder(t0::ThreadPool& pool);
  ~FastBuilder();
  // As StripBuilder::build. With a sink, the words go to the sink and `out` keeps the header fields,
  // the stats, and empty arrays.
  void build(const t0::DisplayList& list, const t0::Config& config, t0::StripBuffer& out, UploadSink* sink = nullptr);
  const std::map<std::string, double>& stage_ms() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace tier0n::cpu
