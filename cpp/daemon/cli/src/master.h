// The finished video of a built package (C7): `palladion master`. The daemon encodes the picture;
// everything after it is done here, with no device and no Python (cpp/media's assembly).
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

#include "palladion/daemon/cli/client.h"

namespace palladion::daemon::cli {

struct MasterOptions {
  std::filesystem::path package, out;  // absolute; `out` ends in .mp4 (hardware) or .mkv (readback)
  std::filesystem::path blobs;         // the blob store's root
  std::filesystem::path cache_root;    // chunks/ beneath it keeps what is encoded (media/store.h)
  std::string package_hash;            // refused unless the file holds this package; empty: whatever it holds
  std::string build_id;                // refused through a daemon of another build; empty: any
  std::string preset, sink;
  std::uint32_t width = 0, height = 0;
  bool cache = true;         // false: neither the frame cache nor the chunk store is read or written
  bool cache_write = false;  // frames too, as `encode` has it
  double loudness = -14;
  bool json = false;  // print the result as one JSON object, in place of the line for a reader
};

/// Writes `out`, `out`.json (the encode job's list of its frames' render keys) and, when the
/// package's narration has words, its captions beside it (scene.vtt for scene.mp4, scene.mkv.vtt
/// for scene.mkv); captions an earlier run left for it go. The package file is read once, and the encode is asked for the package read:
/// one replaced meanwhile is refused (PACKAGE_CHANGED). False when it could not, the reason printed
/// on standard error, and `out` as it was unless only the captions failed. DaemonError as
/// Client::call throws it.
bool master(Client& client, const MasterOptions& options);

}  // namespace palladion::daemon::cli
