// Frame descriptors resolved on a built package (C1 FD14, the interface ledger's render-key
// row): the one place both forms of a descriptor become a frame index, so the keys job (C6's
// staleness check) and the frame job (the render C6 conditions on) cannot disagree.
//
// A descriptor is `{"v": 1, "frame": N}`, an index on the package's frame grid, or
// `{"v": 1, "anchor": "<key>", "edge": "start"|"end", "offset": K}`, a frame relative to the
// generated clip (package.fbs GeneratedClip) whose key is `anchor`: that clip's interval's
// solved start or end plus K, a signed whole number of frames. Solved spans are half-open
// whole frames (timing.h), so (start, -1) is the frame before the clip, (end, -1) its last
// frame and (end, 0) the frame after it.
//
// An unknown anchor, or an index outside [0, frame count), is FRAME_UNRESOLVED, naming the
// anchor, the index reached and the frame count. The index is never clamped: a clamped frame
// would condition a video on the wrong frame without saying so.
#pragma once
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

enum class FrameEdge : std::uint8_t { Start, End };

/// The scene's frame count: its root interval's solved end (SceneEvaluator::duration);
/// 0 for a package without solved timing.
std::int64_t frame_count(const schema::ScenePackage& package);

/// The index form: `index` when it is a frame of `package`, else nothing with
/// FRAME_UNRESOLVED added.
std::optional<std::int64_t> frame_of(const schema::ScenePackage& package, std::int64_t index,
                                     ir::Diagnostics& diagnostics);

/// The anchor form: the solved `edge` of the generated clip keyed `anchor`, plus `offset`
/// frames, when that is a frame of `package`; else nothing with FRAME_UNRESOLVED added (an
/// unknown anchor, an index outside [0, frame count), or one past int64).
std::optional<std::int64_t> frame_of(const schema::ScenePackage& package, std::string_view anchor, FrameEdge edge,
                                     std::int64_t offset, ir::Diagnostics& diagnostics);

/// The keys of the generated clips whose solved span [start, end) holds `index`, in
/// declaration order (Composition.generated).
std::vector<std::string_view> clips_within(const schema::ScenePackage& package, std::int64_t index);

}  // namespace palladion::eval
