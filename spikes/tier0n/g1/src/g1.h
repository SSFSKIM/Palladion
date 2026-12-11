// G1: production Tier 0's strip builder (StripBuilder, hybrid64) on the GPU, computing the same strip buffer
// byte for byte (spikes/tier0n/notes/g1.md). Geometry is resident (uploaded once per file); a frame uploads its
// draw records (path id, device transform, colour, rule, entity) and the frame constants, runs the kernels, and
// leaves production's strip buffer (tiles, commands, data, paints, simple and complex lists) in GPU buffers, which
// production's resolve shader reads as they are.
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/strips.h"
#include "tier0n/gpu.h"

namespace tier0n::g1 {

namespace t0 = palladion::render::tier0;

struct Counts {  // per frame, read back after it completes
  uint32_t items = 0, seg_bound = 0, segs_actual = 0, pairs = 0, bucket = 0, pieces = 0, data = 0, cmds = 0,
           complex = 0, error = 0;
  uint32_t scratch = 0, data_ub = 0, span_ub = 0;
};

class Builder {
 public:
  // `paths`: the file's paths, uploaded once (resident geometry, path-local float32)
  Builder(gpu::Device& dev, const std::vector<palladion::curve::Path>& paths);
  ~Builder();

  // Uploads one frame's draws (a DisplayList whose draws borrow `paths`) and constants; grows buffers if needed.
  void set_frame(const t0::DisplayList& dl, const t0::Config& cfg);
  // Records the whole build into `e`; `stamps` receives timestamp indices between stages when non-null.
  void record(gpu::Encoder* e, std::vector<std::pair<std::string, uint32_t>>* stamps = nullptr);
  // After the frame's submission completed: its counts and error flags; true when it must be run again (an
  // overflow: the buffers were grown to the sizes it reported).
  bool finish(Counts& c);
  // Reads the frame's strip buffer back (a second submission of copies) into production's form.
  void read(t0::StripBuffer& out);

  uint64_t upload_bytes() const { return upload_bytes_; }
  std::string error_text(uint32_t error) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
  uint64_t upload_bytes_ = 0;
};

}  // namespace tier0n::g1
