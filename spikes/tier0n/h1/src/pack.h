// H1's upload format: the frame's geometry as the row pass reads it (shaders/h1_common.glsl). Packed in
// parallel per item straight into the destination (a mapped staging buffer).
#pragma once
#include <cstdint>
#include <vector>

#include "geom.h"

namespace tier0n::h1 {

struct PackSizes {
  uint32_t rows = 0, pieces = 0, far = 0, paints = 0, slots = 0;  // counts
  uint64_t rows_bytes() const { return uint64_t(rows) * 32; }
  uint64_t pieces_bytes() const { return uint64_t(pieces) * 32; }
  uint64_t far_bytes() const { return uint64_t(far) * 16; }
  uint64_t paints_bytes() const { return uint64_t(paints) * 48; }
};

struct Packer {
  // per item: rows and far pieces, and their prefix offsets
  std::vector<uint32_t> item_rows, item_far;
  std::vector<uint32_t> tile_slot;  // per strip row x 4x4 column: complex slot or ~0
  PackSizes sizes;
  // Sizes and offsets (parallel over items).
  void plan(const FrameGeom& g, t0::ThreadPool* pool);
  // Writes rows, pieces, far, paints into the given destinations (parallel over items).
  void write(const FrameGeom& g, uint32_t* rows, uint32_t* pieces, double* far, uint32_t* paints, t0::ThreadPool* pool) const;
  void write_paints(const FrameGeom& g, uint32_t* paints) const;
};

}  // namespace tier0n::h1
