// The picture of a video, made chunk by chunk (C7 D7 to D9, D11): the plan from the daemon, what the store has already,
// the rest encoded, everything in a directory of the caller's.
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "palladion/daemon/cli/client.h"
#include "palladion/media/video.h"

namespace palladion::daemon::cli {

struct PictureOptions {
  std::filesystem::path package;
  std::string package_hash;
  std::string preset, sink;  // the sink "hardware" or "readback"
  std::uint32_t width = 0, height = 0;
  bool cache = true, cache_write = false;  // the frame cache
  std::filesystem::path store;  // <cache root>/chunks; empty: neither looked in nor written
  std::filesystem::path out;    // where the chunks go, as entries (media/store.h)
};

struct Picture {
  struct Chunk {
    std::int64_t first = 0, count = 0;
    std::string key;
    std::string file;
    bool made = false;                  // by this call, at this place in the video
    std::vector<std::uint8_t> sources;  // of its frames when made (W::ChunkFrameSource)
  };
  std::vector<Chunk> chunks;  // in order, covering every frame once
  std::string render_epoch, preset_key, device;
  std::uint32_t width = 0, height = 0;
  media::Rate rate;
  std::vector<std::uint8_t> frame_keys;  // 32 bytes each
  std::uint64_t frames() const { return frame_keys.size() / 32; }

  // Over the chunk jobs this call ran.
  std::uint64_t rendered = 0, reused = 0, cached = 0, kept = 0;  // sum to frames(); kept: frames of chunks not made
  std::uint64_t bitstream_bytes = 0, frame_bytes_read_on_cpu = 0, host_barriers = 0, readbacks = 0,
                cache_readback_bytes = 0, typeset_calls = 0;
  std::uint32_t backend_errors = 0;
  std::vector<std::string> diagnostics;  // JSON objects
  double plan_seconds = 0, job_seconds = 0;
  int jobs = 0;  // chunk_encode jobs
};

/// Nothing, the reason printed on standard error, when the package is refused. DaemonError as Client::call throws it; the
/// chunks made until then stay in the store.
std::optional<Picture> make_picture(Client& client, const PictureOptions& options);

}  // namespace palladion::daemon::cli
