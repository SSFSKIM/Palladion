// Where a video is cut into chunks and what a chunk is called (C7 D7, D8; root I3): pure functions of the frames' keys,
// so any process that has the package and the preset makes the same plan.
#pragma once

#include "palladion/ir/hash.h"
#include "palladion/media/video.h"

#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace palladion::media {

struct ChunkRange {
    int64_t first = 0, count = 0;
    bool operator==(const ChunkRange&) const = default;
};

// In frames. Two seconds and eight: a chunk's costs beside a longer one's are one key frame, and at most one frame
// drawn again where it starts inside a hold; an edit encodes again the chunks it touches.
struct CutRule {
    int64_t window = 120;   // a cut has the smallest key of the boundaries this near, so no two cuts are nearer
    int64_t longest = 480;  // a stretch without a cut is divided every so many frames; what is left may be half longer
    static CutRule at(Rate);
};

// Cuts frames 0 .. frameKeys.size() - 1 into chunks, in order. `boundaries` are the frames where a beat starts or ends,
// in any order, repeats and frames outside the video allowed. One of them is a cut when no other within the window has a
// smaller frame key (of equal keys, the earliest counts as smaller). The rule reads what the frames are and never where
// they stand, so after an edit the same cuts are found again a window or two past it, whatever it inserted or removed.
std::vector<ChunkRange> chunkRanges(std::span<const ir::Hash> frameKeys, std::span<const int64_t> boundaries,
                                    const CutRule&);

// A chunk's key: how it is encoded (`settings`: every option that shapes the stream, the frame rate among them), the
// preset its frames are drawn under, and their frame keys in order. The render epoch is not in it (D8): it names the
// store's directory.
ir::Hash chunkKey(std::string_view settings, const ir::Hash& presetKey, std::span<const ir::Hash> frameKeys);

}  // namespace palladion::media
