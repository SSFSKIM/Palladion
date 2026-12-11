// G2 on the GPU: model.h's function as six compute passes (shaders/g2_geom.slang, g2_fine.slang), from resident
// paths to the final RGBA8 frame (and b_s as halves when asked). The kernels equal the CPU model byte for byte.
//
// A frame packs its visible draws (alpha != 0, a non-empty path) in paint order, with the constants, into its slot's
// upload buffers; record() appends the passes to an encoder; finish() reads its counters after it completed: an
// overflow grows the regions and asks for the frame (and every frame recorded after it) to run again.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "palladion/curve/path.h"
#include "palladion/render/tier0/display_list.h"
#include "tier0n/gpu.h"

namespace tier0n::g2 {

namespace t0 = palladion::render::tier0;

struct GpuOptions {
  bool bs = false;       // write b_s (four halves a pixel)
  uint32_t slots = 2;    // frames in flight
  bool capture = false;  // copy each frame's output to its slot's readback buffer, for read()
  int debug_x = -1, debug_y = -1;  // a pixel whose entries the fine pass records (GpuCounts::debug)
  bool lite = false;     // the fine kernel in about half the threadgroup memory (128 entries a tile)
  bool profile = false;  // the fine kernel with cycle counters (Vulkan with a shader clock; the counts in debug)
  uint32_t knob = 0;     // timing probes (C_KNOB): parts of the fine pass left out; the output is then wrong
  bool reuse = true;     // keep a tile's pixels when its key equals the key of what OUT holds (the previous frame)
};

struct GpuCounts {
  uint32_t error = 0, verbs = 0, path_tiles = 0, rows = 0, seg_slots = 0, entries = 0;
  uint32_t culled = 0, complex = 0, max_entries = 0, frag_overflows = 0, kept_tiles = 0;
  uint32_t debug[64] = {};  // with GpuOptions::debug_x: per sorted entry draw, kind | complex << 3 | bits << 4, cov, A
};

struct GpuFrame {
  uint32_t slot = 0;
  int width = 0, height = 0;
  uint32_t draws = 0;          // visible draws
  uint64_t upload_bytes = 0;   // written into GPU-visible memory for this frame
  double pack_ms = 0;          // the CPU's part: records and constants packed and written
};

class Gpu {
 public:
  Gpu(gpu::Device& dev, const std::vector<palladion::curve::Path>& paths, const GpuOptions& o = {});
  ~Gpu();
  // The slot's previous frame must have completed.
  GpuFrame set_frame(const t0::DisplayList& dl, const std::array<float, 4>& background);
  // `stamps` receives (pass, timestamp index) pairs: "begin", then each pass after it ends.
  void record(gpu::Encoder* e, const GpuFrame& f, std::vector<std::pair<std::string, uint32_t>>* stamps = nullptr);
  // After the frame completed: its counts; true when it overflowed (regions grown: run it again).
  bool finish(const GpuFrame& f, GpuCounts& c);
  // The frame's output (capture), rows top to bottom: RGBA8 bytes and, with b_s, 4 halves a pixel.
  void read(const GpuFrame& f, std::vector<uint8_t>& rgba8, std::vector<uint16_t>* bs);
  uint32_t slots() const;
  uint64_t device_bytes() const;
  static std::string error_text(uint32_t e);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace tier0n::g2
