// The finished video of a built package, or of a film of them (C7): `palladion master`. The daemon encodes the picture;
// everything after it is done here, with no device and no Python (cpp/media's assembly).
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "palladion/daemon/cli/client.h"

namespace palladion::daemon::cli {

struct MasterOptions {
  std::filesystem::path package, out;  // absolute; `package` a built package or a film (film.h); `out` ends in .mp4 (hardware) or .mkv (readback)
  std::filesystem::path blobs;         // the blob store's root
  std::filesystem::path cache_root;    // chunks/ beneath it keeps what is encoded (media/store.h)
  std::string package_hash;            // refused unless the file holds this package; empty: whatever it holds
  std::string build_id;                // refused through a daemon of another build; empty: any
  std::string preset, look, sink;
  std::string moving_places;  // empty: the preset's
  std::string edges;          // empty: by samples (jobs.fbs)
  std::string light;  // "full", as when empty, or "quick"
  std::string blur_views;  // empty: two
  std::uint32_t width = 0, height = 0;
  std::uint32_t bits = 0;    // of the picture's samples (PictureOptions::bits)
  std::string output_transform;  // of the video; empty: sRGB
  std::uint32_t shutter_angle = 0, shutter_steps = 0;  // as given; 0: not
  bool cache = true;         // false: neither the frame cache nor the chunk store is read or written
  bool cache_write = false;  // the present renderer's frames too, read back for its frame cache
  double loudness = -14;
  std::vector<std::filesystem::path> chunk_dirs;  // of chunks made elsewhere (PictureOptions::from)
  std::vector<std::string> accepted_builds;       // and the engine builds they may be of
  bool json = false;  // print the result as one JSON object, in place of the line for a reader
  // Everything is made, but the finished files get their names only at the line "publish" on standard input, which stays
  // open after it. Any other line, or its end before they have them, is a refusal: the run stops, and `out` stays as it was.
  bool hold = false;
};

/// Writes `out`, `out`.json (its frames' render keys and its chunks)
/// and, when the package's narration has words, its captions beside it (scene.vtt for scene.mp4,
/// scene.mkv.vtt for scene.mkv); captions an earlier run left for it go. What the chunk store has
/// is joined as it is, and what this run makes is kept there, so a run that was killed is gone on
/// with by the next. The package file is read once, and every job is asked for the package read: one
/// replaced meanwhile is refused (PACKAGE_CHANGED). False when it could not, the reason printed on
/// standard error, and `out` as it was. DaemonError as Client::call throws it.
bool master(Client& client, const MasterOptions& options);

}  // namespace palladion::daemon::cli
