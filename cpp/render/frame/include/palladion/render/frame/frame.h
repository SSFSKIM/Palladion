// The frame entry point (C1 FD6, FD10; gate K6.a): one FrameSnapshot becomes one output frame on
// either backend. Every frame of Phase 1 leaves through it, 2D-only frames included: K9's
// RenderDelegate wraps it and K7's sinks record from its target (Y11).
//
// Reads. Exactly what FD6 lets a delegate read: the snapshot (root FrameSnapshot), the resolved
// preset given at construction (output size, 3D samples, shutter steps n, view and output transform,
// Tier-0 mode, the resolved variant of `tier1.transparency`), the resources the snapshot names by
// hash (MeshData for Tier-1 draws, PathData for overlay paths) through FrameInput::resources, and the
// device. No package, timeline, frame index or clock; blobs are not read in K6.a.
//
// Does, per frame. Validates the snapshot (validate_snapshot with n); Tier 0 builds the overlay's
// strips on the CPU and resolves them on the GPU (Y5, one or n steps); when the Tier-1 section has
// content, Tier 1 runs its 3D pass once if every per-step vector of the view and the Tier-1 section
// has length 1, else once per step (Y10); the composite of root I4 runs per step by runs
// (shaders/frame/composite_*.slang) into the target. A frame whose Tier-1 section is empty runs no 3D pass and takes
// the same composite with the background as its backdrop, so its pixels equal those of the same
// overlay beside 3D content wherever the 3D does not reach. Entity fields reach only the entity
// buffer: colour never depends on them.
//
// Returns (FrameOutput). `target`: an RGBA8Unorm texture of the preset's output size holding
// sRGB-encoded values (alpha 255), usage sampled | storage | copy source (Y11: K7's sink records
// from it). `entity`, when FrameInput::entity asked for it: a storage buffer of width x height uint32
// (row-major from the top row), FD5's buffer: Tier 0's entity where it is non-zero, else the 3D
// pass's at sample 0, else 0, taken at the first shutter step. Both belong to the renderer, one set
// per frame slot, and hold the frame from finish() until the next submit() on the same slot (with
// frames in flight, `slots` submits later); read them with passes recorded after finish() returned,
// declaring them as usual (derived synchronisation orders them after the frame's writes, and the
// slot's next frame after those reads). `backdrop` (Y10) and `overlay` (Y5) are exposed for C4, C5
// and tests: Y10 is shared by all slots and holds the frame's last 3D step only until the next
// submit(); Y5 is the slot's, like the target.
//
// Threads and frame slots. One recording thread: construction, submit, finish, read and the
// destructor are not thread-safe among themselves, and no other encoder of the device may be open
// across a call (a device records one encoder at a time). submit records the whole frame into one
// submission and returns without waiting, except that it blocks while every slot is in flight
// (palladion/rhi/frames.h). finish(ticket) waits for that frame, checks that its pools held it, and
// returns its output; each ticket is finished once, in any order, before its slot comes round again
// (a submit that finds its slot's frame unfinished throws std::logic_error). A frame whose A-buffer
// node pool or unresolved-sample store overflowed is rendered again inside finish with larger pools,
// or more A-buffer bands, until it is exact (the larger pools carry over to later frames); it never
// returns a truncated frame. render() is submit then finish.
//
// Refusals. Every refusal is a Refused exception carrying registered diagnostics (SNAPSHOT_INVALID
// from K1's registry, the rest from cpp/ir/diagnostics/k6.toml); a frame refused by submit takes no
// slot and records nothing:
//   at construction  FRAME_OUTPUT_TRANSFORM_UNAVAILABLE (not "sRGB"), FRAME_SAMPLES_UNSUPPORTED (not 4)
//   at submit        SNAPSHOT_INVALID; FRAME_OVERLAY_INVALID; FRAME_OVERLAY_TOO_LARGE (Y5TooLarge);
//                    on a frame with Tier-1 content: FRAME_VARIANT_UNAVAILABLE (the resolved preset's
//                    `tier1.transparency` is not `abuf_px_cs`), TIER1_KERNEL_GEOMETRY_UNSUPPORTED,
//                    TIER1_CARD_UNSUPPORTED (a card with draws), TIER1_LIGHTS_EXCEEDED (more than 8),
//                    TIER1_DRAWS_EXCEEDED (more than 65535), TIER1_RESOURCE_INVALID (a mesh missing or
//                    malformed); on a frame with SceneReferred content (the only content whose pixels
//                    read it): FRAME_VIEW_TRANSFORM_UNAVAILABLE, naming the view transform. A frame of
//                    overlays, background and DisplayReferred draws renders under any view transform.
//   at finish        TIER1_POOL_EXHAUSTED: the frame cannot be made exact within one storage binding.
// Construction throws std::runtime_error when the device cannot run the passes.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

#include "palladion/render/tier0/gpu_resolve.h"
#include "palladion/render/tier1/tier1.h"
#include "palladion/rhi/preset.h"
#include "palladion/rhi/rhi.h"

namespace palladion::render::frame {

using Refused = tier1::Refused;
using ResourceFn = tier1::ResourceFn;

struct FrameInput {
  std::span<const std::uint8_t> snapshot;  // root FrameSnapshot; read during submit only
  ResourceFn resources;                    // read during submit only
  bool entity = false;                     // also write FD5's entity buffer
};

struct FrameStats {
  bool tier1 = false;              // the 3D pass ran (the Tier-1 section has content)
  std::uint32_t steps = 1;         // shutter steps composited (the preset's n)
  std::uint32_t steps_3d = 0;      // 3D steps rendered: 0, 1 or n
  std::uint32_t overlay_steps = 0; // Y5's steps: 0 (empty overlay), 1 or n
  std::uint32_t renders = 1;       // recordings of the frame: 1, plus one per pool overflow
  std::uint64_t nodes = 0;         // A-buffer nodes the busiest band asked for
  std::uint64_t unresolved = 0;    // unresolved pixels of the busiest step
  std::uint32_t max_layers = 0;    // most translucent layers at one sample
  std::uint32_t bands = 0;         // A-buffer bands of the last recording
};

struct FrameOutput {
  rhi::Texture* target = nullptr;
  rhi::Buffer* entity = nullptr;
  std::uint32_t width = 0, height = 0;
  FrameStats stats;
  const tier1::Resolved3D* backdrop = nullptr;  // Y10 of the last 3D step; null without a 3D pass
  tier0::GpuOutput overlay;                      // Y5
};

// A submitted frame, to be finished once.
struct Ticket {
  std::uint32_t slot = 0;
  std::uint64_t frame = 0;
};

struct FrameOptions {
  std::uint32_t slots = 0;          // frames in flight; 0: the preset's tuning.frames_in_flight (at least 1)
  int worker_threads = -1;          // Tier 0's strip builder; -1: the preset's tuning.worker_threads (0: one per core)
  tier1::Limits limits;             // Tier 1's pool sizes and binding limit (tests provoke overflow with small ones)
  std::uint64_t overlay_binding_limit = 0;  // Tier 0's binding limit (0: the device's)
};

// A frame read back to the CPU (tests, readback sinks).
struct CpuFrame {
  std::uint32_t width = 0, height = 0;
  std::vector<std::uint8_t> rgba8;     // row-major from the top row
  std::vector<std::uint32_t> entity;   // empty unless the frame has an entity buffer
};

class FrameRenderer {
 public:
  FrameRenderer(rhi::Device& device, const rhi::ResolvedPreset& preset, FrameOptions options = {});
  ~FrameRenderer();
  FrameRenderer(const FrameRenderer&) = delete;
  FrameRenderer& operator=(const FrameRenderer&) = delete;

  Ticket submit(const FrameInput&);
  FrameOutput finish(Ticket);
  FrameOutput render(const FrameInput& in) { return finish(submit(in)); }

  // Copies a finished frame's target (and entity buffer) to the CPU; blocks.
  CpuFrame read(const FrameOutput&);

  std::uint32_t slots() const;
  std::uint32_t width() const;
  std::uint32_t height() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::render::frame
