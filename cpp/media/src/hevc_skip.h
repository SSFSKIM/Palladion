// The slice that repeats a picture: every coding block skipped, zero motion, no residual (H.265 7.3.8, 9.3).
#pragma once

#include "hevc_syntax.h"

namespace palladion::media::hevc {

// The part of a picture a slice covers, in coding tree blocks: whole rows of the picture, or of a tile.
struct CtbRegion {
    uint32_t left = 0, top = 0, columns = 0, rows = 0;
    static CtbRegion whole(const Sps& s) { return {0, 0, s.ctbColumns(), s.ctbRows()}; }
};

// The slice of one configuration. Its data depends only on the parameter sets, so it is built once and every repeat
// refers to it; only the header differs from one repeat to the next.
class SkipSlice {
public:
    // `orderBits` is the width of the picture order field in the stream the slice goes into. A slice
    // narrower than the picture needs parameters whose tiles are cut there. A block has no neighbour in another slice, so
    // its data is that of a picture of the part's size. Over part of a picture whose parameters filter across slices,
    // deblocking stays on: it changes nothing inside, and the edges to what has changed around the part need it.
    bool build(const Sps&, const Pps&, CtbRegion, uint32_t orderBits, Failure&);

    // Appends the NAL unit up to its slice data: header byte to alignment, without a start code.
    void writeHeader(std::vector<uint8_t>& out, uint32_t orderLsb, const RefSet&, uint8_t temporalId) const;
    std::span<const uint8_t> data() const { return data_; }

private:
    std::vector<uint8_t> data_;    // the substreams, one after another, with their emulation prevention bytes
    std::vector<uint8_t> ending_;  // the header behind the reference set, one bit to a byte's end: read by copy()
    uint64_t endingBits_ = 0;
    uint32_t ppsId_ = 0, extraBits_ = 0, orderBits_ = 0, refSets_ = 0, address_ = 0, addressBits_ = 0;
    bool outputFlag_ = false, dependentSlices_ = false;
};

}  // namespace palladion::media::hevc
