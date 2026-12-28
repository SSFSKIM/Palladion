// Footage (package.fbs Footage): which frame of its file is shown when, and what that picture is called. Evaluation names
// pictures by it and whoever decodes them reads the names back (cpp/media/footage.h), so both take it from here. Values
// only: no file is opened, so what a frame shows is known, and hashed, before anything is decoded.
#pragma once

#include <cstdint>
#include <optional>

#include "palladion/ir/hash.h"

namespace palladion::schema {
struct ScenePackage;
struct Footage;
struct ClipFile;
struct GeneratedClip;
}  // namespace palladion::schema

namespace palladion::ir {

/// A clip in its slot of the timeline.
struct ClipCadence {
  std::int64_t frames = 0;                   // the clip's own
  std::uint32_t num = 0, den = 1;            // and their rate
  std::int64_t slot = 0;                     // output frames it is shown for
  std::uint32_t master_num = 0, master_den = 1;  // and theirs
  bool pinned = false;  // its first and last frames were given to the model that made it: both are shown, at the slot's ends
};
/// The clip's frame at output frame `k` of the slot (0 to slot - 1): the nearest in time to k / master, ties to the earlier,
/// so 30 into 60 shows each twice; the last is held when the slot is longer. A pinned clip whose last frame would not come,
/// that way, exactly in time for the slot's end is spread over the slot whole instead: its first frame at 0, its last at
/// slot - 1, the nearest between, ties to the later. Exact in integers.
std::int64_t source_frame(const ClipCadence&, std::int64_t k);

/// A Footage as the package says it is.
struct FootageClip {
  const schema::ClipFile* file = nullptr;       // what is shown: a generated clip's interpolated file where it has one
  const schema::GeneratedClip* clip = nullptr;  // of one that is a generated clip's
  ClipCadence cadence;                          // slot 0 without one
  std::int64_t first = 0;                       // the output frame its slot starts at
  Hash name;                                    // of its pictures together: the file, how it is read, what its colours are matched to

  /// The size of its pictures as they are shown, upright.
  std::uint32_t width() const;
  std::uint32_t height() const;
  /// The frame `seconds` along it: the nearest in time, ties to the earlier (two within a millionth of a frame count as one);
  /// before the start the first and after the end the last.
  std::int64_t frame_at(double seconds) const;
  /// The seconds along it that the slot's own clock stands at in output frame `frame`. Before the slot it is at its start and
  /// after it at its end.
  double slot_seconds(std::int64_t frame) const;
  /// The picture's name: what a frame's description and its key hold, in place of an image's resource.
  Hash picture(std::int64_t frame) const;
  /// The frame that `name` is of; none where it is no picture of this footage.
  std::optional<std::int64_t> frame_of(const Hash& name) const;
};
/// Nothing where it names no bound clip and no file, or its clip has no time yet (an unsolved package).
std::optional<FootageClip> footage_of(const schema::ScenePackage&, const schema::Footage&);
/// The same of entry `clip` of Composition.generated.
std::optional<FootageClip> footage_of(const schema::ScenePackage&, std::uint32_t clip);
/// The name of the pictures of a file so read. `opening` and `ending`: the pictures a generated clip's ends were
/// conditioned on, `matte`: the name of its matte's; zero for none.
Hash clip_name(const Hash& blob, const schema::ClipFile&, const Hash& opening, const Hash& ending, const Hash& matte = {});

}  // namespace palladion::ir
