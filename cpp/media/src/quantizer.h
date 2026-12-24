// What NVENC encodes at, of the loop's encoder and of the present renderer's. A stream of 10 bits has one for both: the
// chroma's part stands in the parameters that a video states once, and a film whose one shot the loop refuses is joined from
// the streams of the two.
#pragma once
#include <algorithm>
#include <cstdint>

#include "palladion/ir/output_transform.h"
#include "palladion/media/video.h"

namespace palladion::media {

// The constant QP of the pictures, and what is added to it for their chroma.
struct Quantizer {
    uint32_t qp;
    int8_t chroma;
};
// PQ has the range of a graphic's colours in about a third of the codes that sRGB gives it, so an error of one code is seen
// sooner. At these, patches of 4,160 colours come out as near as its codes can hold them, and a drawn scene's file is as
// large as sRGB's or up to twice that. Any larger, or with chroma's equal to luma's, some are past a CIEDE2000 of 1.
// In the other outputs with 10 bits, most of what is left of an error in colour is chroma's: with a little less for luma and
// more for chroma CIEDE2000 falls by 30% in as many bytes (docs/doperpowers/plans/2026-12-24-c12-n4-encoder-quality.md).
// With 8 bits the samples' own steps are most of the error, and chroma's bytes buy little.
inline Quantizer quantizer(uint32_t qp, const VideoFormat& f) {
    if (f.output == ir::OutputTransform::Pq) return {qp - std::min(qp, 6u), -3};
    if (f.bits == 10) return {std::min(qp + 1, 51u), -6};
    return {qp, 0};
}

}  // namespace palladion::media
