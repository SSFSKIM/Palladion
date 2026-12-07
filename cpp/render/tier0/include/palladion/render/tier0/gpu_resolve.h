// Tier 0's GPU resolve through the RHI, and Tier 0's output: contract Y5 (C1 FD9), read by K6's
// composite and later by C2 and C4.
//
// Y5, per frame of `width` x `height` pixels and `steps` overlay steps (one per entry of the
// snapshot's OverlaySection.steps: 1 when the steps are equal, else the preset's shutter steps):
//
//   overlay  a storage buffer of `steps * width * height` records of 16 bytes (uint4), step-major,
//            then rows top to bottom, then pixels left to right: record (s * height + y) * width + x.
//            Words 0-1: premultiplied colour and alpha in sRGB-encoded values as four IEEE halves,
//            r | g << 16 and b | a << 16, rounded to nearest even. Words 2-3: b_s, the overlay's
//            alpha at the four 3D sample positions in the order the sample pattern was given
//            (the standard 4x positions of pattern.h), as halves, b0 | b1 << 16 and b2 | b3 << 16.
//            Over a transparent base: a pixel no draw reaches is all zero.
//   entity   when requested, a storage buffer of `width * height` uint32 in the same pixel order:
//            FD5's index, the frontmost draw covering 3D sample position 0 with non-zero alpha at
//            the first step, 0 for none.
//
// Every record is written by each frame (no clear is needed). Two consecutive steps of a pixel
// with equal words 0-3 have equal overlay state (ô, a, b_s), which K6's runs compare. b_s is
// exactly the CPU mirror's (resolve.h) converted to half, and the entity equal; colour is within
// one 8-bit code of it (FD15). The output does not depend on the wide-tile width.
#pragma once
#include <cstdint>
#include <memory>
#include <span>

#include "palladion/render/tier0/strips.h"
#include "palladion/rhi/rhi.h"

namespace palladion::render::tier0 {

inline constexpr uint32_t kY5RecordBytes = 16;

// IEEE binary16 of `f`, rounded to nearest even: what the GPU writes for a float (half.slang).
uint16_t to_half(float f);
float from_half(uint16_t h);

// A GPU frame (Y5 records of one step and the entity buffer, read back) against the CPU mirror's,
// by FD15's rule: colour within one 8-bit code (each side quantised as floor(clamp(v) * 255 +
// 0.5)), b_s and entity identical (b_s as the mirror's float converted to half).
struct MirrorDiff {
  uint64_t pixels = 0;
  int max_code = 0;              // the largest colour difference in codes, over r, g, b, a
  uint64_t over_one_code = 0;    // pixels with a channel more than one code apart
  uint64_t bs_mismatch = 0;      // pixels whose b_s differ in any bit
  uint64_t entity_mismatch = 0;  // pixels whose entity differs (when compared)
  bool within_fd15() const { return max_code <= 1 && bs_mismatch == 0 && entity_mismatch == 0; }
};
struct Overlay;  // resolve.h
// `records`: width * height Y5 records of one step; `entity`: width * height indices, or null to
// leave entities uncompared (a step other than the first).
MirrorDiff compare_with_mirror(const Overlay& mirror, const uint32_t* records, const uint32_t* entity);

struct GpuOutput {
  rhi::Buffer* overlay = nullptr;  // Y5 records, every step
  rhi::Buffer* entity = nullptr;   // Y5 entity indices, the first step; null unless requested
  uint32_t width = 0, height = 0, steps = 0;
};

// Uploads strip buffers and records their resolve. Resources are kept per slot (frames in flight,
// palladion/rhi/frames.h) and grow as frames need. Used from the device's recording thread.
class GpuResolve {
 public:
  // Creates the pipelines; throws std::runtime_error if the device refuses them.
  GpuResolve(rhi::Device& device, uint32_t slots = 1);
  ~GpuResolve();
  GpuResolve(const GpuResolve&) = delete;
  GpuResolve& operator=(const GpuResolve&) = delete;

  // Uploads `steps` (one strip buffer per overlay step, all of one frame size) into the slot's
  // buffers and records their resolve into the open encoder `enc`, one compute pass. The output
  // is the slot's and holds this frame until the slot's next record; record once per slot per
  // encoder (the uploads land before the encoder's submission runs). Throws std::invalid_argument
  // for no steps, steps of different sizes or a slot out of range, and std::length_error for a
  // frame larger than the device's storage bindings.
  // `entity`: also write the entity buffer (FD5 renders it on request; without it, GpuOutput::entity
  // is null and the resolve writes 16 bytes a pixel instead of 20).
  GpuOutput record(rhi::CommandEncoder& enc, uint32_t slot, std::span<const StripBuffer* const> steps,
                   bool entity = true);

  uint32_t slots() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::render::tier0
