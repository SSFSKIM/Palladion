// The sink interface on the layer (C12 N4, the frame loop plan, "Output: the kinds, the fused form, the sinks"; S7's
// commit; the contract C7 builds on). The ported raw and ffmpeg (FFV1) readback sinks implement it in cpp/media
// (palladion/media/loop_sinks.h, target pld_loop_sinks, which links pld_media_io and never pld_media: R7); the
// VideoToolbox and NVENC sinks follow there (M4).
//
// A sink records no GPU work. Its contract:
//   1. It hands out the surfaces of its ring without blocking, with a wake when one is released; or it says it reads
//      bytes (ring() == 0), and in which layout.
//   2. It receives each committed position, in order, on its stream's thread (commit). The loop calls commit only after
//      the position's commit check passed under the job's lock (S7): the position is committed from then, and commit's
//      return is its I/O done (the position is delivered).
//      On a surface sink the position's surface is the consumer's by then: its frame completed, the loop judged it and
//      gave it (gpu.h, Surface::give). A surface given and never committed comes back by the loop's released().
//   3. It proves a consumer's release before reporting it (the wake): on VideoToolbox, the picture's output and then the
//      IOSurface in nobody's use (IOSurfaceIsInUse; the ring's IOSurfaces are the sink's own, so no pool recycles them);
//      on NVENC, the encoder having returned that frame's bitstream and unmapped its input (N2-3:
//      the layer never calls Surface::released(); the sink does, on the consumer's evidence).
//   4. It answers drain(): it forces the consumer to release what it can (VTCompressionSessionCompleteFrames; NVENC's
//      flush), and answers false when nothing is released within its bound (the stream then fails by name).
//      A position can stand for a run of equal frames (JobSource::frames). A sink gets each of them, one commit after
//      another with the same output, unless it takes counts (takesCounts), when it gets the run once with its length and
//      puts out that many pictures. A sink with a ring always takes counts: the consumer may let go of the surface after
//      the first commit, and it can't be given again.
//   5. It ends with finish(), reporting the frames committed, a run counted by its length. A frame recorded and never
//      submitted means one thing on every sink: it is dropped, and finish() reports the frames committed. The loop
//      compares that with what it gave, and a difference fails the job by name (Failure::Sink).
//   6. It never sees a frame after its job's stop: the loop's commit check refuses a position, and the loop reads the
//      stop again before each later frame of a run. A run given with its count is one commit, whole.
//   7. A failed I/O fails the stream by name: failure() says why from then (empty while it holds), and the loop stops
//      the job with that text (Failure::Sink). The position whose I/O failed is committed and never delivered. What
//      commit, drain or finish throws ends the job the same way. The other calls and the destructor throw nothing: they
//      run on the loop's own threads, the destructor also after a finish that threw.
//
// A bytes sink receives the readback hold (Recording::holdReadback, R1) the loop took in the hook of the segment holding
// the output root's last write (S2), as `Output::bytes`; the hold is dropped once commit returns (or, for a position
// never committed, by the core's DiscardHold). Nothing is built on a copy taken inside a hook.
#pragma once

#include <cstddef>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/render/loop/core.h"

namespace palladion::gpu {
class Surface;
}

namespace palladion::render::loop {

// The bytes of a completed output, held until its commit's I/O ends or it is discarded (dropping it is the discard).
// The engine's is a gpu::ReadbackHold (Recording::holdReadback, R1).
class OutputHold {
 public:
  virtual ~OutputHold() = default;
  virtual std::span<const std::byte> bytes() const = 0;
};

// The layouts of an output in bytes: engine.out.rgba8's and engine.out.nv12's (outputs.h).
enum class BytesLayout : std::uint8_t { Rgba8, Nv12 };

// What a picture's rows show: one hash for each band of kRowBand rows, from the top, of everything its pixels depend on
// (the shutter's steps and the output's conversion included). Two pictures of one stream with the same hash in a band
// have the same pixels there; two hashes may differ over equal pixels.
constexpr std::uint32_t kRowBand = 16;
using RowHashes = std::vector<std::array<std::uint64_t, 2>>;

// What the loop hands a sink for one committed position.
struct Output {
  std::uint32_t position = 0;  // the frame's place in what the stream puts out, from 0; the first one's for a count
  std::uint32_t count = 1;     // how many equal frames in a row this is (over 1 only for a sink that takes counts)
  AttemptId attempt = 0;
  std::int32_t surface = -1;          // the ring's surface given to the consumer (-1: bytes)
  std::shared_ptr<OutputHold> bytes;  // a bytes sink's output (null on a surface sink)
  std::uint64_t frameKey = 0;         // the record's join key beside the position (never the render key alone)
  std::shared_ptr<const RowHashes> rows;  // null: not known, so nothing is said about which rows changed
};

class Sink {
 public:
  virtual ~Sink() = default;
  // (1) Surfaces in its ring; 0: it reads bytes, or nothing.
  virtual std::uint32_t ring() const = 0;
  // (1) Whether it reads each position's output bytes (Output::bytes): only then does the loop take the readback hold.
  virtual bool readsBytes() const { return false; }
  // (1) ... and in which layout. A frame can have an output in each; a job whose plan has none in this one fails by name
  // before it renders.
  virtual BytesLayout bytesLayout() const { return BytesLayout::Rgba8; }
  // (2) Whether it takes a run of equal frames as one commit with a count. A sink with a ring always does.
  virtual bool takesCounts() const { return ring() != 0; }
  virtual std::shared_ptr<gpu::Surface> surface(std::uint32_t index) = 0;
  // (1) The picture its consumer reads in each surface; 0 x 0: not said. A job of another size fails by name before it
  // renders: a plane's bytes alone don't tell two widths apart whose padded rows are equally long.
  virtual std::array<std::uint32_t, 2> pictureSize() const { return {0, 0}; }
  // (1, 3) Called, from any thread, once the consumer's release of a surface is proved; short and non-blocking.
  virtual void onRelease(std::function<void(std::uint32_t index)> wake) = 0;
  // (2) One committed position, in order, on the stream's thread. Its return is the I/O done (delivered).
  virtual void commit(const Output& output) = 0;
  // (4) Forces the consumer to release what it can; false when nothing was released within the sink's bound.
  virtual bool drain() = 0;
  // (5) The frames committed.
  virtual std::uint32_t finish() = 0;
  // (7) Empty while the stream holds; once an I/O failed (in commit or finish), why, by name.
  virtual std::string failure() const { return {}; }
};

}  // namespace palladion::render::loop
