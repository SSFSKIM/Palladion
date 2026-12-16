// The sink interface on the layer (C12 N4, the frame loop plan, "Output: the kinds, the fused form, the sinks"; S7's
// commit; the contract C7 builds on). Kept in cpp/render/loop until the media split (R7, pld_media_io) gives it its
// place beside the present sinks in cpp/media; the ported raw, ffmpeg, VideoToolbox and NVENC sinks implement it there.
//
// A sink records no GPU work. Its contract:
//   1. It hands out the surfaces of its ring without blocking, with a wake when one is released; or it says it reads
//      bytes (ring() == 0), and in which layout.
//   2. It receives each committed position, in order, on its stream's thread (commit). The loop calls commit only after
//      the position's commit check passed under the job's lock (S7): the position is committed from then, and commit's
//      return is its I/O done (the position is delivered).
//   3. It proves a consumer's release before reporting it (the wake): on VideoToolbox, the session's pool handing that
//      IOSurface out again; on NVENC, the encoder having returned that frame's bitstream and unmapped its input (N2-3:
//      the layer never calls Surface::released(); the sink does, on the consumer's evidence).
//   4. It answers drain(): it forces the consumer to release what it can (VTCompressionSessionCompleteFrames; NVENC's
//      flush), and answers false when nothing is released within its bound (the stream then fails by name).
//   5. It ends with finish(), reporting the positions committed. A frame recorded and never submitted means one thing on
//      every sink: it is dropped, and finish() reports the positions committed.
//   6. It never sees a position after its job's stop: the loop's commit check refuses one.
//
// Interim (the layer at N2's M3, before its delivery group): the readback hold (Recording::holdReadback, R1) is not on
// the base, so a sink that reads bytes receives them through `OutputHold`, a seam the loop fills; no production hold
// exists until R1 lands, and nothing is built on a copy taken inside a hook.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>

#include "palladion/render/loop/core.h"

namespace palladion::gpu {
class Surface;
}

namespace palladion::render::loop {

// The bytes of a completed output, held until its commit's I/O ends or it is discarded (dropping it is the discard).
// R1's Recording::holdReadback is its production form.
class OutputHold {
 public:
  virtual ~OutputHold() = default;
  virtual std::span<const std::byte> bytes() const = 0;
};

// What the loop hands a sink for one committed position.
struct Output {
  std::uint32_t position = 0;
  AttemptId attempt = 0;
  std::int32_t surface = -1;          // the ring's surface given to the consumer (-1: bytes)
  std::shared_ptr<OutputHold> bytes;  // a bytes sink's output (null on a surface sink)
  std::uint64_t frameKey = 0;         // the record's join key beside the position (never the render key alone)
};

class Sink {
 public:
  virtual ~Sink() = default;
  // (1) Surfaces in its ring; 0: it reads bytes.
  virtual std::uint32_t ring() const = 0;
  virtual std::shared_ptr<gpu::Surface> surface(std::uint32_t index) = 0;
  // (1, 3) Called, from any thread, once the consumer's release of a surface is proved; short and non-blocking.
  virtual void onRelease(std::function<void(std::uint32_t index)> wake) = 0;
  // (2) One committed position, in order, on the stream's thread. Its return is the I/O done (delivered).
  virtual void commit(const Output& output) = 0;
  // (4) Forces the consumer to release what it can; false when nothing was released within the sink's bound.
  virtual bool drain() = 0;
  // (5) The positions committed.
  virtual std::uint32_t finish() = 0;
};

}  // namespace palladion::render::loop
