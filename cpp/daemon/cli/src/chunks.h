// The picture of a video, made chunk by chunk (C7 D7 to D9, D11): the plan from the daemon, what the store has already,
// the rest encoded, everything in a directory of the caller's.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "palladion/daemon/cli/client.h"
#include "palladion/daemon/cli/film.h"
#include "palladion/media/video.h"

namespace palladion::daemon::cli {

struct PictureOptions {
  std::filesystem::path package;
  std::string package_hash;
  std::int64_t first = 0, end = 0;  // the package's frames that are the video, [first, end); 0 and 0: all
  std::string preset, sink;  // the sink "hardware" or "readback"
  std::uint32_t width = 0, height = 0;
  std::string look;  // --look; empty: the package's own
  std::string output_transform;  // --output-transform; empty: sRGB
  std::uint32_t bits = 0;  // of the video's samples: 8, 10 (drawn so, by the frame loop alone), or 0 for the daemon's choice
  std::uint32_t shutter_angle = 0, shutter_steps = 0;  // as given; 0: not
  bool cache = true, cache_write = false;  // the frame cache, which is the present renderer's
  std::filesystem::path store;  // <cache root>/chunks; empty: neither looked in nor written
  std::filesystem::path out;    // where the chunks go, as entries (media/store.h): a directory that is there
  // Each render epoch's chunks go into a directory of its own beneath `out`: a film's shots may be drawn by two
  // renderers, and a key is one entry to a directory.
  bool by_epoch = false;
  // The chunks that start in frames [first, end): ranges that meet cover each chunk once, wherever they are cut.
  std::optional<std::pair<std::int64_t, std::int64_t>> range;
  // Directories of chunks other machines made (`palladion chunks`), looked in first. One made on another backend, with
  // another shader pack or colour configuration, or by an engine build that is neither this daemon's nor named here, is
  // refused by name: its frames would be another renderer's. The shaders are compiled into the engine, and nothing but
  // its build id tells two sets of them apart: who names a build says its shaders are these.
  std::vector<std::filesystem::path> from;
  std::vector<std::string> builds;
  // Told how many frames the encode job about to be asked for makes, and 0 when it has ended. The frame loop's shots are
  // one job; the present renderer has one for each.
  std::function<void(std::int64_t)> drawing;
};

struct Picture {
  struct Chunk {
    std::int64_t first = 0, count = 0;  // the video's frames
    std::string key;
    std::string file;
    std::string render_epoch;           // its maker's: this daemon's unless taken from `from`
    bool made = false;                  // by this call, at this place in the video
    std::vector<std::uint8_t> sources;  // of its frames when made (W::ChunkFrameSource)
  };
  std::vector<Chunk> chunks;  // in order, covering every frame once (or those of the range)
  std::string render_epoch, preset_key, device;
  std::string renderer;      // who drew it: "loop" or "present" (ipc/frame_path.h)
  std::string loop_refused;  // why the frame loop did not, where it was asked first
  std::uint32_t bits = 8;    // of its samples; the present renderer's pictures have 8 in a stream of 10 too
  std::string bits_refused;  // why they are not the 10 that the daemon chose first
  std::uint32_t width = 0, height = 0;
  media::Rate rate;
  std::vector<std::uint8_t> frame_keys;  // 32 bytes each
  std::uint64_t frames() const { return frame_keys.size() / 32; }

  // Over the chunk jobs this call ran.
  std::uint64_t rendered = 0, reused = 0, cached = 0, kept = 0;  // kept: of the chunks not made
  std::uint64_t taken = 0;    // chunks from `from`
  std::uint64_t bitstream_bytes = 0, frame_bytes_read_on_cpu = 0, host_barriers = 0, readbacks = 0,
                cache_readback_bytes = 0, typeset_calls = 0;
  std::uint32_t backend_errors = 0;
  std::vector<std::string> diagnostics;  // JSON objects
  double plan_seconds = 0, job_seconds = 0;
  int jobs = 0;  // chunk_encode jobs
};

/// The pictures of a film's shots, in order, with `options` but for the package and its frames. `options.range` is the
/// film's: a shot outside it has a picture of no chunks. A package that is the whole video may be a shot from 0 to 0.
/// All shots are planned first, and what is missing of those that the frame loop draws is one job; the present renderer
/// has one for each of its shots. Nothing, the reason printed on standard error, when a package is refused, or two
/// shots' pictures are not of one size and rate. DaemonError as Client::call throws it; the chunks made until then stay
/// in the store.
std::optional<std::vector<Picture>> make_pictures(Client& client, const PictureOptions& options,
                                                  const std::vector<Film::Shot>& shots);

/// What the run did over all shots: the sums, every chunk (counted from its own shot's first frame), and what the shots
/// share. Its keys and epoch are empty, since each shot has its own; `renderer` is "both" where the shots' differ.
Picture together(const std::vector<Picture>& pictures);

}  // namespace palladion::daemon::cli
