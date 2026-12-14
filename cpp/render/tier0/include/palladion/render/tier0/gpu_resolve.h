// Tier 0's GPU resolve through the RHI, and Tier 0's output: contract Y5 (C1 FD9), read by K6's
// composite and later by C2 and C4.
//
// Y5. GpuResolve::record takes one strip buffer per step of the snapshot's OverlaySection, in step
// order (1 when every step is equal, FD6, else the preset's n shutter steps), all of one output
// size `width` x `height`, and returns GpuOutput:
//
//   Empty. When no step draws anything in the frame (no strip buffer has a command: no draws, no
//   visible draw, or every draw outside the frame; an empty overlay section is one step with no
//   draws), record records nothing and returns `steps` = 0 with both buffers null: the frame has no
//   overlay, and the composite takes its a = 0 branch everywhere. When any step draws, every step
//   keeps its place, and a step that draws nothing is all zero words.
//
//   Sample order. Every strip buffer must have been built for the standard 4x positions in their
//   standard order (below); record refuses any other (std::invalid_argument), so b_i is always the
//   device's sample index i.
//
//   Size. When Y5's overlay bytes (`steps * width * height * 16`), or the entity buffer's when
//   requested, or the uploaded strips, exceed what the device binds as one storage buffer (or the
//   binding limit given to GpuResolve), record refuses the frame with Y5TooLarge, naming the
//   buffer, the bytes it needs and the limit; nothing is recorded or truncated.
//
//   overlay  Otherwise one storage buffer holding every step: `steps * width * height` records of
//            16 bytes (four uint32 words), so Y5's bytes are the first `steps * width * height * 16`
//            from offset 0, with no padding. The buffer itself may be longer (the slot keeps its
//            capacity across frames, Memory below): bytes past Y5's are unspecified. Record (s * height + y) * width + x is step s, pixel (x, y): x left to
//            right, y top to bottom (row 0 at the top), at output size. Step s of the n given is
//            at byte offset s * width * height * 16.
//              word 0: r | g << 16   premultiplied colour, sRGB-encoded (FD9)
//              word 1: b | a << 16   a: the overlay's alpha
//              word 2: b_0 | b_1 << 16
//              word 3: b_2 | b_3 << 16
//            each an IEEE binary16 in the low (bits 0-15) or high (bits 16-31) half of its word.
//            b_i is the overlay's alpha at the device's 3D sample index i: with t = 1 and, for each
//            visible draw covering that sample position in paint order, t = t * (1 - a) in float32
//            (a: the draw's alpha with its opacity folded in), b_i = 1 - t, exactly in that form on
//            the GPU and in the CPU mirror. The positions in the
//            pixel (x right, y down, in pixels) are the standard 4x positions of pattern.h:
//            i = 0 (0.375, 0.125), 1 (0.875, 0.375), 2 (0.125, 0.625), 3 (0.625, 0.875).
//            A pixel no draw touches is four zero words.
//   entity   Only when requested (`entity` = true; FD5 renders it on request), one storage buffer
//            of `width * height` uint32 (Y5's bytes the first `width * height * 4`) in the same pixel
//            order, from step 0: the entity index of the frontmost draw whose alpha is non-zero at
//            sample position 0 (i = 0 above), 0 for none. Null when not requested, and then no pass
//            declares it.
//
// Rounding. A float becomes a half by one rule, to_half below: IEEE binary16 rounded to nearest,
// ties to even, with subnormals. The GPU encodes by the device's cast (half.slang's f2h), which must
// equal it (C1 FD10, Rounding); the comparisons below are the gate that it does.
// The shader and the CPU mirror (resolve.h) compute b_s as 1 - prod(1 - a) with no sum of
// products, so the GPU's b_s halves equal to_half of the mirror's floats exactly, and so do the
// entity indices (FD15); colour is within one 8-bit code of the mirror, and in a complex 4 x 4
// tile (strips.h), whose fragments are integer on both sides, equal to it exactly. Nothing here
// depends on the wide-tile width.
//
// Ownership. GpuResolve allocates the buffers, per slot, and owns them. The output of a record on
// slot k holds that frame until the next record on slot k: with frames in flight
// (palladion/rhi/frames.h) a frame reads its slot's output in its own submissions, declaring the
// buffers as it binds them, and keeps nothing after it releases the slot.
//
// Memory. Y5 is 16 bytes per pixel per step (about 133 MB a step at 3840 x 2160, 33 MB at 1920 x
// 1080) and 4 bytes per pixel for the entity buffer when requested. Each slot retains its buffers
// (and the uploaded strips) at the largest size its frames needed, rounded up to a power of two
// and capped at the device's storage binding limit.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>

#include "palladion/render/tier0/strips.h"
#include "palladion/rhi/rhi.h"

namespace palladion::render::tier0 {

inline constexpr uint32_t kY5RecordBytes = 16;

// IEEE binary16 of `f`, rounded to nearest, ties to even, subnormals kept: Y5's one rounding rule,
// which the shader's encode, the device's cast (half.slang's f2h), must equal.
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
  uint64_t invalid = 0;          // pixels with a channel not finite or outside [0, 1], either side (not quantised)
  bool within_fd15() const { return max_code <= 1 && bs_mismatch == 0 && entity_mismatch == 0 && invalid == 0; }
};
struct Overlay;  // resolve.h
// `records`: width * height Y5 records of one step; `entity`: width * height indices, or null to
// leave entities uncompared (a step other than the first).
MirrorDiff compare_with_mirror(const Overlay& mirror, const uint32_t* records, const uint32_t* entity);

// record's refusal of a frame larger than one storage binding (Y5, Size): a std::length_error whose
// message names the buffer and both sizes, and whose fields let a caller build its own diagnostic.
struct Y5TooLarge : std::length_error {
  Y5TooLarge(const char* buffer, uint64_t needed, uint64_t limit);
  const char* buffer;  // "overlay", "entity", "strip words" or "paints"
  uint64_t needed, limit;  // bytes
};

struct GpuOutput {
  rhi::Buffer* overlay = nullptr;  // Y5 records, every step; null when the overlay is empty
  rhi::Buffer* entity = nullptr;   // Y5 entity indices, the first step; null unless requested and non-empty
  uint32_t width = 0, height = 0;
  uint32_t steps = 0, stride = 0;  // the steps given, or 0 when no step has a visible draw (nothing recorded)
};

// Uploads strip buffers and records their resolve. Resources are kept per slot (frames in flight,
// palladion/rhi/frames.h) and grow as frames need. Used from the device's recording thread.
class GpuResolve {
 public:
  // Creates the pipelines; throws std::runtime_error if the device refuses them. `binding_limit`:
  // the most bytes one buffer binding may hold, below the device's own limit (0: the device's).
  GpuResolve(rhi::Device& device, uint32_t slots = 1, uint64_t binding_limit = 0, bool sparse=false);
  ~GpuResolve();
  GpuResolve(const GpuResolve&) = delete;
  GpuResolve& operator=(const GpuResolve&) = delete;

  // Uploads `steps` (one strip buffer per overlay step, in step order, all of one frame size) into
  // the slot's buffers and records their resolve into the open encoder `enc`, one compute pass;
  // when no step draws, records nothing and returns steps = 0 and null buffers (Y5, above). The output is the slot's and holds this frame until the slot's next record; record
  // once per slot per encoder (the uploads land before the encoder's submission runs). Throws
  // std::invalid_argument for no steps, steps of different sizes, strips built for other sample
  // positions or a slot out of range, and Y5TooLarge for a frame larger than one binding.
  // `entity`: also write the entity buffer (FD5 renders it on request; without it the resolve
  // writes 16 bytes a pixel instead of 20).
  GpuOutput record(rhi::CommandEncoder& enc, uint32_t slot, std::span<const StripBuffer* const> steps,
                   bool entity = false);

  // Throws what record would throw for these steps (but a slot out of range), recording nothing,
  // so a caller can refuse a frame before it records any of it.
  void check(std::span<const StripBuffer* const> steps, bool entity = false) const;

  uint32_t slots() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::render::tier0
