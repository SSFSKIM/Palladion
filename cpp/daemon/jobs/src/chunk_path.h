// What the chunk jobs (chunks.cpp) ask of a renderer: whose frames these are, and a run of chunks drawn into files.
// chunks.cpp has the rest for both paths: the cut, the frame keys and their check, the store, and what is published
// when. chunks_present.cpp is the present renderer, chunks_loop.cpp the frame loop.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/ir/hash.h"
#include "palladion/media/video.h"
#include "render_job.h"

namespace palladion::daemon::jobs::detail {

// Who makes the frames of a request, and their stream: what a chunk's key and its record are made of.
struct ChunkMaker {
  ir::Hash render_epoch, preset_key, shader_pack, colour_config;
  std::string backend, device;
  std::string stream;  // streamSettings: files of equal streams join
  media::VideoFormat format;
  std::uint32_t shutter_steps = 1;
};

struct ChunkFile {
  std::int64_t first = 0, count = 0;  // frames
  std::filesystem::path path;         // where it goes; its directory is there
  std::span<const ir::Hash> keys;     // of its frames: equal ones show the same picture
  std::vector<W::ChunkFrameSource> sources;  // where each frame came from: draw() writes it
};

struct ChunkCounts {
  std::uint64_t frames = 0, rendered = 0, reused = 0, cached = 0;  // of the files made
  std::uint64_t bitstream_bytes = 0, frame_bytes_read_on_cpu = 0, host_barriers = 0, readbacks = 0, cache_readback_bytes = 0;
};

struct ChunkOrder {
  std::span<ChunkFile> files;  // at least one
  bool cache = true, cache_write = false;
  // Called on draw()'s thread for each file, in order and once it is whole. The backend had reported no error by then.
  // The file stays good whatever comes after it.
  std::function<void(std::size_t)> whole;
  // Asked after a whole file: whether to make room for another job, which ends the draw there.
  std::function<bool()> make_room;
};

// What the frame loop does not draw, by its device, the preset, the sink or the scene: nothing failed, and the present
// renderer may draw it. Anything else that a loop's job throws is a failure, which no other renderer covers up.
struct LoopRefusal : JobError {
  using JobError::JobError;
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
};

struct ChunkAsk {
  const JobRequest& q;
  const char* job;  // which opens the messages
  const dl::PackageFrames& package;
  std::filesystem::path package_file;
  const W::RenderSettings* settings;
  std::string sink;  // "hardware" or "readback"
};
std::unique_ptr<ChunkPath> present_chunks(const ChunkAsk&);
std::unique_ptr<ChunkPath> loop_chunks(const ChunkAsk&);

}  // namespace palladion::daemon::jobs::detail
