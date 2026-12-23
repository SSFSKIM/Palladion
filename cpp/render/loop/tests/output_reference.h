// The output kinds' independent CPU reference (C12 N4, the frame loop plan, S16; the coordinator's gate of 2026-12-22:
// each kind's bytes equal these exactly, on both GPUs). It derives every byte from the specification alone and never
// reads or calls the passes' code, parameter setup, coefficients or tables (cpp/render/loop/src/outputs.cpp,
// shaders/loop/): the threshold table of engine.out.rgba8 is derived from this reference, not the other way round.
//
// The specification it follows:
//   RGBA8   IEC 61966-2-1's sRGB encoding as writeFinal states it (shaders/frame/composite_common.slang: the input
//           saturated to [0, 1]; 12.92 x at or below 0.0031308, else 1.055 x^(1/2.4) - 0.055), evaluated in binary64
//           on the input's exact value, then floor(e * 255 + 0.5): round half up to an 8-bit code. NaN gives 0, as
//           saturate maps it; below 0 (and -0) 0; above 1 (and +inf) 255. Bytes R, G, B, then 255.
//   NV12    ITU-R BT.709-6's matrix (item 3.2: Kr = 0.2126, Kb = 0.0722, so Kg = 1 - Kr - Kb; Cb = (B' - Y') /
//           (2 (1 - Kb)), Cr = (R' - Y') / (2 (1 - Kr))) with its limited-range quantization (item 4.6: 219 luma codes
//           from 16, 224 chroma codes about 128), applied to the sRGB-encoded codes as R'G'B' = code / 255, binary32
//           rounded to nearest: the present conversion's tags (cpp/media's kVideoTags, H.273 matrix 1, range "tv").
//           Each coefficient is the binary64 product rounded to binary32, and a code is evaluated in binary32 as
//           ((r Kr' + g Kg') + b Kb') + offset, each operation rounded to nearest, then floor(v + 0.5) clamped to
//           0..255 (the rounding pinned identically on the GPU: contraction off, no dot). Chroma is the mean of each
//           2x2 block, sited at its centre (H.273 chroma location type 1): its four values summed in binary32 in the
//           destination's order, times 0.25. An odd width or height is padded to even by repeating the last column or
//           row (the coordinator's ruling, S16). Readback layout: luma rows `width` bytes apart (the even width), then
//           the interleaved CbCr rows, in whole 4-byte words, the tail zero. Surface: an R8 luma plane of the even
//           extent and an RG8 CbCr plane of half of it.
//   P010    The same matrix and layout in 10 bits (item 4.6: 876 luma codes from 64, 896 chroma codes about 512, clamped
//           to 0..1023), each sample at the top of 16 bits, on R'G'B' unrounded: the encoding by chords of it, 32 of
//           equal length between each power of two and the next from 2^-9 to 1, each one's slope and value at 0 from
//           binary64 rounded to binary32, evaluated in binary32 as x * slope + value on x limited to [0, 1] (NaN 0). The
//           encoding is linear below 0.0031308, and so are the chords there and what lies below them.
#pragma once
#include <cstdint>
#include <vector>

namespace palladion::render::loop::reference {

/// A picture: RGBA32Float texels, row-major (alpha unread).
struct Picture {
  std::uint32_t width = 0, height = 0;
  std::vector<float> rgba;  // 4 * width * height
  const float* at(std::uint32_t x, std::uint32_t y) const { return &rgba[(std::size_t(y) * width + x) * 4]; }
};

/// sRGB's encoding in binary64, carried on above 1 by its own formula and mirrored below 0, and its inverse.
double extended_srgb(double linear);
double extended_linear(double encoded);
/// engine.mix's picture (loop/mix.h): `first` and `second` encoded, the second weighing weight / of, decoded and rounded
/// to binary32. Null: `colour`, encoded, at every texel. Alpha 1.
Picture mix(const Picture* first, const Picture* second, std::uint32_t width, std::uint32_t height, const float colour[3],
            std::uint32_t weight, std::uint32_t of);

/// The 8-bit sRGB code of one display-linear channel.
std::uint8_t srgb_code(float linear);

/// engine.out.rgba8's bytes.
std::vector<std::uint8_t> rgba8(const Picture& p);

/// The order a 2x2 block's four values are summed in: the readback bytes' ((a0 + b0) + (a1 + b1)), a the top row and b
/// the bottom, 0 the left column (shaders/media/convert.slang's csBuffer); the planes' (((a0 + a1) + b0) + b1), row by
/// row (its csPlanes).
enum class SumOrder { Columns, Rows };

/// engine.out.nv12's bytes (in Columns order).
std::vector<std::uint8_t> nv12(const Picture& p);

/// The sRGB encoding engine.out.surface10 takes of a display-linear channel.
float srgb_value(float linear);
/// engine.out.surface10's rows of the even width without padding: luma, then CbCr pairs. Its linear plane's in Columns
/// order, its two planes' in Rows order.
std::vector<std::uint16_t> p010(const Picture& p, SumOrder order = SumOrder::Columns);

/// engine.out.surface's planes (in Rows order): luma, then CbCr pairs.
struct Planes {
  std::uint32_t width = 0, height = 0;  // the even extent
  std::vector<std::uint8_t> luma, chroma;
};
Planes planes(const Picture& p);

}  // namespace palladion::render::loop::reference
