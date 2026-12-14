#pragma once
#include <span>
#include <vector>

#include "palladion/render/regions/regions.h"

namespace palladion::render::regions {

// Relative to the original draw. Keep its draw ID; add first_primitive() to a command's
// local primitive ID. Neither the index buffer nor the order of its triangles changes.
struct IndexRange {
  U first_index, index_count;
  U first_primitive() const { return first_index / 3; }
  bool operator==(const IndexRange&) const = default;
};

// For many short runs, one vertex-pulling draw per mesh instead of one per run.
// Each block of 64 consecutive triangles names one first index in the original
// stream. Only the last block may be partial. See shaders/regions/mesh.slang.
struct PackedDraw {
  U vertices = 0;
  std::vector<U> blocks;
};
PackedDraw pack_draw(std::span<const IndexRange> ranges);

class MeshClusters {
 public:
  // Build once from the actual uploaded triangle list. XYZ starts each vertex; stride is
  // in floats. Malformed triangle/vertex streams throw invalid_argument. No spans retained.
  MeshClusters(std::span<const float> vertices, std::span<const U> indices, U stride = 3);

  // Local bounds for project(); empty if a float position isn't representable.
  std::span<const Box> bounds() const;

  // Replace out with ordered, disjoint, coalesced runs for this draw and pose. Dirty rects
  // are in full-view pixels, as in lower(). As for project(), use the exact column-major
  // float clip transform and no vertex displacement. Uncertain coverage retains work.
  void select(const scene::Mat4& clip, U width, U height, std::span<const Rect> dirty,
              std::vector<IndexRange>& out) const;

 private:
  // Preorder. The start of a node's range is the end of the last accepted or
  // rejected range, so traversal needs neither a stack nor a list of hits to sort.
  struct Node {
    Box box;
    U end_index, skip_to;
  };
  std::vector<Node> nodes_;
  std::vector<Box> bins_;  // tighter projection bounds, independent of index order
  U index_count_;
};

}  // namespace palladion::render::regions
