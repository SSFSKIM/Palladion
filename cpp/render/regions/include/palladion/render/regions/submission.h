#pragma once
#include "palladion/render/regions/mesh.h"

namespace palladion::render::regions {

// The mesh port supplies exactly the transforms its vertex shader receives. Both
// callbacks are used only during preparation. A missing mesh bound means draw all.
using Lookup = std::function<const MeshClusters*(const ir::Hash&)>;
using Clip = std::function<scene::Mat4(std::size_t draw, U step)>;

struct Submission {
  bool all = true;  // otherwise submit only ranges, possibly none
  std::vector<IndexRange> ranges;
};

// For primary raster visibility only. Step zero writes the whole view. When preserving
// that view inside a recording, later steps must write exactly the given scissor. A
// separately published view must instead use the full-extent path. No previous frame.
class MeshSchedule {
 public:
  MeshSchedule(const scene::FrameDescription&, const schema::PresetSettingsT&, const Lookup&, const Clip&,
               bool preserve);
  Rect scissor(U step) const;
  const Submission& draw(std::size_t i, U step) const;

 private:
  struct Draw {
    std::size_t offset;
    U count;
  };
  Rect extent_, sweep_;
  U steps_;
  std::vector<Draw> draws_;
  std::vector<Submission> runs_;
};

}  // namespace palladion::render::regions
