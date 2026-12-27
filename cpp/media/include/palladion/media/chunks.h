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
// drawn again where it starts inside a hold; an edit encodes again the chunks it touches. Where a frame takes seconds to
// draw (`dear`), half a second and one: the frames of a chunk that an edit or a stop costs are then far more than a key frame.
struct CutRule {
    int64_t window = 120;   // no two cuts are this near, nor a cut to either end
    int64_t longest = 480;  // a stretch without a cut is divided every so many frames; what is left may be half longer
    static CutRule at(Rate, bool dear = false);
};

// Cuts frames 0 .. frameKeys.size() - 1 into chunks, in order. `boundaries` are the frames where a beat starts or ends,
// in any order, repeats and frames outside the video allowed. One of them is a cut when no other within the window
// wins over it: one that follows another by a frame or two loses to one that does not, then the smaller frame key wins
// (of equal ones, the first of the frames after them that differ decides), then the earlier. The video's first frame and its end win over any. The rule reads what the frames are and never how
// far into the video they stand, so after an edit the same cuts are found again a window or two past it, whatever it
// inserted or removed.
std::vector<ChunkRange> chunkRanges(std::span<const ir::Hash> frameKeys, std::span<const int64_t> boundaries,
                                    const CutRule&);

// The first of those ranges, of a video of `frames` frames of which only the first `known.size()` keys are known: all
// that no later key can change, and whose own keys are known. With every key known they are chunkRanges'. A range that
// ends at a cut is certain about a window after it; one that divides a long stretch as soon as its own keys are there, or,
// where beats come soon after it, once none of them is a cut. `from`: only those after the end of one given before.
std::vector<ChunkRange> chunkRangesSoFar(std::span<const ir::Hash> known, int64_t frames,
                                         std::span<const int64_t> boundaries, const CutRule&, int64_t from = 0);

// A chunk's key: how it is encoded (`settings`: every option that shapes the stream, the frame rate among them), the
// preset its frames are drawn under, and their frame keys in order. The render epoch is not in it (D8): it names the
// store's directory.
ir::Hash chunkKey(std::string_view settings, const ir::Hash& presetKey, std::span<const ir::Hash> frameKeys);

}  // namespace palladion::media
