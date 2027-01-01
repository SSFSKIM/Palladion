// What the chunk jobs (chunks.cpp) ask of a renderer: whose frames these are, and a run of chunks drawn into files.
// chunks.cpp has the rest for both paths: the cut, the frame keys and their check, the store, and what is published
// when. chunks_present.cpp is the present renderer, chunks_loop.cpp the frame loop.
#pragma once
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "frame_keys.h"
#include "palladion/render/source/package.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/hash.h"
#include "palladion/media/blur_steps.h"
#include "palladion/media/small.h"
#include "palladion/media/video.h"
#include "render_job.h"

namespace palladion::daemon::jobs::detail {

// Who makes the frames of a request, and their stream: what a chunk's key and its record are made of.
struct ChunkMaker {
  ir::Hash render_epoch, preset_key, shader_pack, colour_config;
  std::string backend, device;
  std::string stream;  // streamSettings: files of equal streams join
  media::VideoFormat format;
  render::source::Blur blur;  // as it is drawn
  std::uint32_t unasked = 0;  // of how many separate pictures a frame with 3D is made, where nobody asked for its blur; else 0
};

struct ChunkFile {
  std::int64_t first = 0, count = 0;  // frames of its package
  std::filesystem::path path;         // where it goes; its directory is there
  std::span<const ir::Hash> keys;     // of its frames: equal ones show the same picture
  std::vector<W::ChunkFrameSource> sources;  // where each frame came from: draw() writes it
  std::uint32_t package = 0;          // of the request's
  // Where not empty, `count` frames each made of two pictures (mixed.h), and `first` and `package` say nothing.
  std::span<const W::MixedFrame> mixed;
  // Its frames made small, where the pass that coded them said so: whoever keeps the file keeps them beside it.
  media::SmallFrames small{};
  // Those of its frames that were drawn as a picture for each step of the shutter, and why, counted from its first: known once it
  // is whole. Its record says it.
  std::vector<media::BlurSteps> in_steps{};
};

struct ChunkCounts {
  std::uint64_t frames = 0, rendered = 0, reused = 0, cached = 0;  // of the files made
  std::uint64_t bitstream_bytes = 0, frame_bytes_read_on_cpu = 0, host_barriers = 0, readbacks = 0, cache_readback_bytes = 0;
  std::uint64_t processor_frames = 0;  // as ChunkEncodeReply's
  std::uint32_t processor_draws = 0;
  std::string processor_why;
};

struct ChunkOrder {
  std::span<ChunkFile> files;  // at least one
  std::span<const PackagePlan> plans;  // by package; null for one that no file is of
  bool cache = true, cache_write = false;
  // Called on draw()'s thread for each file once it is whole, in any order, but the first before make_room is asked. The
  // backend had reported no error by then, and the file stays good whatever comes after it.
  std::function<void(std::size_t)> whole;
  // Asked after a whole file: whether to make room for another job, which ends the draw there. What is whole then may have
  // a gap before it; the same request again finds those files, and makes the rest.
  std::function<bool()> make_room;
};

// Files for a draw that goes on while they are being planned (plan_ahead.h). The draw's thread asks it, but for description().
class ChunkSupply {
 public:
  virtual ~ChunkSupply() = default;
  // All that is asked for, in its order, whether or not its files are there yet. As ChunkFile has its frames.
  struct Stretch {
    std::uint32_t package = 0;
    std::int64_t first = 0, count = 0;
    std::span<const W::MixedFrame> mixed;
  };
  virtual std::vector<Stretch> film() const = 0;
  // By package; empty for one that no file is of. It may wait until they are all open.
  virtual std::vector<render::source::Brought> brought() = 0;
  // Those that came since the last call, which stay where they are; waits for one where there is none, `most` at the
  // longest. None any more once over().
  virtual std::vector<ChunkFile*> take(std::chrono::milliseconds most) = 0;
  virtual bool over() const = 0;
  // Now and then: how many pictures of the files taken are still to be drawn.
  virtual void to_draw(std::size_t pictures) = 0;
  // A frame's description where it was planned by one and that is kept, once; else null. From any thread.
  virtual std::shared_ptr<const scene::FrameDescription> description(std::uint32_t package, std::int64_t frame) = 0;
  virtual void whole(ChunkFile&) = 0;  // as ChunkOrder's two
  virtual bool make_room() = 0;
};

// One request's.
class ChunkPath {
 public:
  virtual ~ChunkPath() = default;
  virtual const ChunkMaker& maker() const = 0;
  // Errors the backend has reported since this was made.
  virtual std::uint32_t errors() const = 0;
  // Makes the first file at least. JobError when a frame or a file fails, or the backend reports an error. LoopRefusal
  // may come after some files are whole.
  virtual ChunkCounts draw(const ChunkOrder&, ir::Diagnostics&) = 0;
  // The same of files that come meanwhile, by a sink that codes one stream (coded): the loop's alone. It makes none where none comes.
  virtual ChunkCounts draw_planned(ChunkSupply&, ir::Diagnostics&) { throw JobError("this renderer draws no video while it is planned"); }
};

struct ChunkPackage {
  PackageFile file;
  PackageFacts facts;
};

// Whether a sink codes its frames as one stream, whose parts the chunks are: "hardware", HEVC, or "x264", H.264. The other is
// "readback", each chunk a lossless file of its own.
inline bool coded(std::string_view sink) { return sink != "readback"; }
// The name of a chunk's file.
inline const char* chunk_file(std::string_view sink) { return !coded(sink) ? "stream.mkv" : sink == "x264" ? "stream.h264" : "stream.hevc"; }

struct ChunkAsk {
  const JobRequest& q;
  const char* job;  // which opens the messages
  std::span<const ChunkPackage> packages;  // at least one, all at one rate; the present renderer takes one
  const W::RenderSettings* settings;
  std::string sink;  // "hardware", "x264" (the loop's alone, on macOS) or "readback"
  std::uint32_t bits = 8;  // of the video's samples: 8, 10 for the loop's hardware sink alone, or 0 for path_of's choice
  bool mixed = false;      // some of its frames are made of two pictures: the loop's alone
  bool passages = false;   // it is a shot of a film that has such frames
};
// Whether the loop is the first asked for a request that names no renderer.
struct Usual {
  bool needed = false;             // it alone draws what a package holds, or the bits asked for
  bool cache_write = false;        // the frame cache is the present renderer's
  bool sooner_by_present = false;  // of every package
  // A passage takes both its pictures from the loop, and is refused beside a shot of the other's: time is no reason here.
  bool passages = false;
};
inline bool the_loops(const Usual& u) { return u.needed || !(u.cache_write || (u.sooner_by_present && !u.passages)); }
std::unique_ptr<ChunkPath> present_chunks(const ChunkAsk&);
std::unique_ptr<ChunkPath> loop_chunks(const ChunkAsk&);

}  // namespace palladion::daemon::jobs::detail
