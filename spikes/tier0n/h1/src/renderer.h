// H1 on Vulkan: per frame, the packed rows/pieces/paints/complex slots are copied to the device, the row pass
// (one instanced quad per (item, pixel row), ordered pixel interlock) composites every item's coverage into
// per-pixel state, and the finish pass writes Y5 and resets the state. Inputs per slot (frames in flight);
// pixel state shared by the frames, which the queue serialises.
#pragma once
#include <array>
#include <vector>

#include "pack.h"
#include "vk.h"

namespace tier0n::h1 {

struct GpuTimes {
  double copy_ms = 0, row_ms = 0, finish_ms = 0, total_ms = 0;
};

class Renderer {
 public:
  Renderer(vk::Context& c, uint32_t slots);
  ~Renderer();
  // Plans the frame into slot `slot`'s staging memory (allocating as needed), writing the packed inputs.
  // Waits for nothing: the caller owns the slot (it waited for the slot's previous submission).
  void stage(uint32_t slot, const FrameGeom& g, Packer& pk, t0::ThreadPool* pool, double* pack_ms = nullptr);
  // Records slot `slot`'s frame into a command buffer and submits it; returns its fence (signalled on completion).
  // `upload`: which of the five inputs (bit 0 rows, 1 pieces, 2 far, 3 paints, 4 tile slots) are copied from
  // staging; the others keep what the slot's device buffers hold from an earlier frame.
  void submit(uint32_t slot, bool debug, uint32_t upload = 31u);
  // For a frame whose geometry key equals the slot's last staged frame: only the paints are rewritten.
  void stage_paints(uint32_t slot, const FrameGeom& g, const Packer& pk);
  uint64_t paint_bytes(uint32_t slot) const { return slots_[slot].bytes[3]; }
  void wait(uint32_t slot);
  GpuTimes times(uint32_t slot);
  // After wait(): debug floats (9 words a pixel), Y5 records, overflow count.
  void read_debug(std::vector<uint32_t>& dbg);
  void read_y5(std::vector<uint32_t>& y5);
  uint32_t read_overflows();
  uint64_t upload_bytes(uint32_t slot) const;

 private:
  struct Slot {
    vk::Buffer staging;
    vk::Buffer in[5];  // rows, pieces, far, paints, tile slots
    VkDescriptorSet ds = VK_NULL_HANDLE;
    VkCommandBuffer cmd = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkQueryPool qp = VK_NULL_HANDLE;
    uint64_t off[5] = {}, bytes[5] = {};
    uint32_t nrows = 0, W = 0, H = 0, nt4 = 0, sample_bits = 0;
    bool pending = false;
  };
  void ensure_state(uint32_t W, uint32_t H, uint32_t slots_needed);
  void write_ds(Slot& s);
  vk::Context& c_;
  std::vector<Slot> slots_;
  VkDescriptorSetLayout dsl_ = VK_NULL_HANDLE;
  VkPipelineLayout pl_ = VK_NULL_HANDLE;
  VkPipeline row_ = VK_NULL_HANDLE, finish_ = VK_NULL_HANDLE, init_ = VK_NULL_HANDLE;
  VkDescriptorPool dp_ = VK_NULL_HANDLE;
  // shared: pattern, dirty, sc, t, entity, frags, out, dbg, stats
  vk::Buffer pattern_, dirty_, ssc_, stt_, ent_, frags_, out_, dbg_, stats_, readback_;
  uint32_t W_ = 0, H_ = 0, frag_slots_ = 0;
  bool init_pending_ = false;
};

}  // namespace tier0n::h1
