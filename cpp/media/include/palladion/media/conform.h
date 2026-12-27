// How a locked clip meets the video it is placed in (C7 D10): which of its frames each output frame shows, and what its
// decoded planes mean as colour. Values only: nothing here reads a file, so what a frame shows is known, and hashed,
// before anything is decoded.
#pragma once

#include "palladion/media/video.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace palladion::media {

struct ClipTiming {
    int64_t frames = 0;      // the clip's own
    Rate rate;               // and their rate
    int64_t slot = 0;        // output frames it is shown for
    Rate master;             // and theirs
    // Its first and last frames were given to the model that made it: both are shown, at the slot's ends.
    bool pinned = false;
};
// The clip's frame at output frame `k` of the slot (0 to slot - 1): the nearest in time to k / master, ties to the earlier,
// so 30 into 60 shows each twice; the last is held when the slot is longer. A pinned clip whose last frame would not come,
// that way, exactly in time for the slot's end is spread over the slot whole instead: its first frame at 0, its last at
// slot - 1, the nearest between, ties to the later. Exact in integers.
int64_t sourceFrame(const ClipTiming&, int64_t k);

// What a clip's code values are, as H.273 code points. The file's own tags or what was measured where it has none.
struct ClipColour {
    uint8_t primaries = 1, transfer = 13, matrix = 6;  // matrix 0: the planes are green, blue and red
    bool fullRange = false;
    uint8_t chromaLocation = 0;  // chroma_sample_loc_type: 0 left (H.264's when unstated), 1 centre, 2 top left
};
// An empty string if toRgb can read it; otherwise which tag it cannot.
std::string validate(const ClipColour&);

// One plane of a decoded frame: bytes, or with 10 bits 16-bit little-endian words that hold 0 to 1023.
struct ClipPlane {
    const uint8_t* at = nullptr;
    size_t pitch = 0;  // bytes
};
// A decoded frame: a plane of luma, and two of colour of half its width and height (rounded up), or as large where the file has
// its colour so. In RGB they are green, blue and red, all of one size.
struct ClipPlanes {
    uint32_t width = 0, height = 0;
    int bits = 8;
    ClipPlane luma, cb, cr;
    bool halfAcross = true, halfDown = true;  // the colour's planes
    // Its alpha, as large as the luma; none: it is opaque. It is the file's own, whose whole range counts, or a matte's luma.
    ClipPlane alpha;
    int alphaBits = 8;
    bool alphaFull = true;
    bool premultiplied = false;  // the colours are multiplied by it, as they are encoded
};

// Rows of (r, g, b, 1) -> r', g', b', on sRGB-encoded values.
using ColourMatch = std::array<float, 12>;
inline constexpr ColourMatch kNoMatch = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};

// The definition a GPU conversion is tested against: straight, sRGB-encoded R'G'B' in BT.709 primaries, three floats a
// pixel in rows from the top, clamped to 0 to 1. Chroma is interpolated bilinearly from where its samples sit, clamped at
// the edges; the matrix and range are the tags'; the encoded values of the SDR video transfers are taken as they are, as
// players show them; other primaries are converted in linear light; `match` comes last. HDR (PQ and HLG) becomes what an
// SDR screen shows of it: light under half of paper white as it is, paper at 0.79 and a screen's peak of 1,000 cd/m2 at 1
// (BT.2408's paper, BT.2390's curve by the brightest of the three). Premultiplied colours are divided by their alpha as soon as they
// are R'G'B', and where that is 0 they are black.
std::vector<float> toRgb(const ClipPlanes&, const ClipColour&, const ColourMatch& match = kNoMatch);

// The brightness of a picture in RGB, as a matte has it: BT.709's luma of its code values, in as many bits and of the same range, its
// rows one after another.
std::vector<uint8_t> brightness(const ClipPlanes&);

// The alpha at a pixel, 0 to 1.
double alphaAt(const ClipPlanes&, uint32_t x, uint32_t y);

// The same as a renderer's pictures hold it: four bytes a pixel, the last the alpha to the nearest, the others each the nearest to toRgb's value or, where
// that lies between two, either. Of a deeper file one of the two that toRgb's value lies between, by a pattern that keeps
// their mean over 8 by 8 pixels, or a sky would show its steps.
void toRgba(const ClipPlanes&, const ClipColour&, const ColourMatch& match, uint8_t* out);

// The one correction, over a whole clip, that brings `got` (its boundary frames, as toRgb gives them) nearest to `wanted`
// (the frames it was given there): the affine map with the least squared error, held to the identity by a hundredth of it
// per unit, so that pictures of few colours do not decide what happens to others. On S4's illustrated clips it gains 1.9 to
// 2.7 dB at the first frame, within 0.15 dB of the free fit, and turns no colour by more than about a hundredth.
ColourMatch fitColourMatch(std::span<const float> got, std::span<const float> wanted);

}  // namespace palladion::media
