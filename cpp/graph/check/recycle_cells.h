// The recycling row's GPU cells (C12 N3, Fragment::recyclable): the shutter steps, lowering and tuning of each frame the
// recycled order is checked against the staged one on, and the step whose store overflows. One list for the CPU test
// (cpp/graph/tests/recycle_test.cpp: the trace device and its CPU model) and for graph-check's recycle arm (the real
// kernels, recycle_arm.h), so the GPU runs exactly the cells the model proved. Header-only: the CPU test links no part of
// graph-check.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"

namespace palladion::graph::recycle {

struct Cell {
  gpu::DeviceClass cls;
  std::uint32_t steps;
  bool banded;                // band_bytes (below)
  std::uint32_t lists;        // lists_per_frame
  bool stream;                // stream_steps
  bool accumulate;            // the fold accumulates on the Step axis (one pass a step), else regional (a pass a step)
  std::uint64_t dispatch_ns;  // 0: the class's default (none on vulkan_core)
  bool cut;                   // the view's render is heavy enough that the bound cuts it on its own axis
  bool ids = false;           // an ids root on the fold: view 0's ids read at step 0
  std::uint32_t batch = 1;    // the views a pass of the regional fold reads (the last pass: what is left)
  std::string name() const {
    return std::string(gpu::className(cls)) + " steps " + std::to_string(steps) + (banded ? " banded" : " whole") +
           " lists " + std::to_string(lists) + " stream_steps " + std::to_string(stream) +
           (accumulate ? " fold.acc" : " fold") + " dispatch_ns " + std::to_string(dispatch_ns) + (cut ? " cut" : "") +
           (ids ? " ids" : "") + (batch > 1 ? " batch " + std::to_string(batch) : "");
  }
};

/// The band_bytes a cell is lowered with: 1 << 14 banded (a run of the two regional posts after the fold); 0 whole, where
/// lowering builds no run of several stages. Never the preset's default, which joins the posts into one full-height band.
inline std::uint64_t band_bytes(bool banded) { return banded ? 1 << 14 : 0; }

struct GpuCase {
  Cell cell;
  int overflow;  // the step whose store overflows, or -1
};

/// The nine cells a GPU runs: banded and whole, a cut view, stream_steps 0 and 1, the accumulating fold, and an overflow
/// at the first and at the last step, on each class.
inline std::vector<GpuCase> gpu_subset() {
  using D = gpu::DeviceClass;
  return {
      {{D::AppleTile, 8, true, 4, false, false, 100'000, true}, -1},   // 8 steps, banded, cut view, stream_steps 0
      {{D::AppleTile, 8, true, 4, true, false, 100'000, true}, -1},    // the same with stream_steps 1
      {{D::AppleTile, 8, false, 2, true, true, 8'000'000, false}, -1}, // the accumulating fold, default bound
      {{D::VulkanCore, 8, true, 4, false, false, 0, false}, -1},       // vulkan_core, banded
      {{D::VulkanCore, 8, false, 1, true, false, 0, false}, -1},       // vulkan_core, one list, stream_steps 1
      {{D::AppleTile, 8, true, 2, false, false, 100'000, true}, 0},    // an overflow at the first step
      {{D::AppleTile, 8, true, 2, true, false, 1'000'000, false}, 7},  // an overflow at the last step
      {{D::VulkanCore, 8, false, 2, false, false, 0, false}, 0},
      {{D::VulkanCore, 8, false, 2, true, false, 0, false}, 7},
  };
}

/// The eight cells more whose fold reads several views a pass: 4, whose second batch takes the first one's storage, and 8,
/// one batch, recycled only where the fold states less than the whole of a view; each complete, and with an overflow in
/// the last batch.
inline std::vector<GpuCase> batch_cells() {
  using D = gpu::DeviceClass;
  std::vector<GpuCase> out;
  for (const std::uint32_t batch : {4u, 8u})
    for (GpuCase g : {GpuCase{{D::AppleTile, 8, true, 4, true, false, 100'000, true}, -1},
                      GpuCase{{D::AppleTile, 8, false, 2, false, false, 8'000'000, false}, 6},
                      GpuCase{{D::VulkanCore, 8, true, 4, true, false, 0, false}, -1},
                      GpuCase{{D::VulkanCore, 8, false, 2, false, false, 0, false}, 6}}) {
      g.cell.batch = batch;
      out.push_back(g);
    }
  return out;
}

}  // namespace palladion::graph::recycle
