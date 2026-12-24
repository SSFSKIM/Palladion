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
//   Light above white  (every kind, before its encoding, each channel's light in the output's primaries.) Where no channel is above
//           1 it stays as it is. Else, with `over` the most that a channel has past 1 (its light taken as at most 65504, a NaN's
//           as none), each gets 0.035 over e^(-over / 40) more (one below 0 from 0), and then what it has past 1, d, becomes room d / (room + d),
//           room = the output's peak less 1; an output whose peak is 1 stops there. In binary32, in this order: fade =
//           max(1 - over (1 / 10240), 0), squared eight times; more = (0.035 over) fade; 1 + (room d) inverse, inverse being
//           three steps r = r (2 - b r) from the float of bits 0x7EF311C3 less those of b = room + d.
//   NV12    ITU-R BT.709-6's matrix (item 3.2: Kr = 0.2126, Kb = 0.0722, so Kg = 1 - Kr - Kb; Cb = (B' - Y') /
//           (2 (1 - Kb)), Cr = (R' - Y') / (2 (1 - Kr))) with its limited-range quantization (item 4.6: 219 luma codes
//           from 16, 224 chroma codes about 128), applied to the sRGB-encoded codes as R'G'B' = code / 255, binary32
//           rounded to nearest: the present conversion's tags (cpp/media's videoTags, H.273 matrix 1, range "tv").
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
//           Chroma sums in Columns order in both of its forms, and is what the matrix makes. Luma is not: it is the value with
//           which the pixel is as bright as the picture has it once a player has spread the chroma over it. In binary32, in
//           the order written:
//             a colour c(v) is (r - y, b - y) of R'G'B' v, y = ((r Yr + g Yg) + b Yb) * (1 / 876), Yr.. the luma row; a
//             block has the colour of its mean, unrounded.
//             the spread colour s of a pixel: own + ((side * (wx (1 - wy)) + above * ((1 - wx) wy)) + both * (wx wy)), own its
//             block's colour and the others the colours, less own, of the next block across, down, and across and down on
//             the pixel's side; wx and wy 1/4, as a sample at the centre is spread bilinearly. side is 0 past the edge of
//             the picture's even extent. Past that of the pixel's square of 16x16 px it is guessed: of twice the change from
//             the block's other pixel in the row to this one, and own less the block before, the one nearer to 0 in each
//             component, or 0 where they differ in sign (or where there is no block before). above likewise in the
//             column; both is side + above where its block isn't in the square and the picture.
//             off = s - c(v); the pixel is then seen as v + (off.r, -(off.r Kr/Kg + off.b Kb/Kg), off.b), and with luma
//             raised by m, m more in each channel. brightness(x) is the encoding, by its chords, of ((R x.r + G x.g) + B x.b),
//             the light of each channel limited to [0, 1] by 256 chords of equal length of the encoding's inverse, a + (b -
//             a) f, and R G B the light of the display's primaries (BT.709's luma weights for sRGB).
//             m = 0, then twice m += brightness(v) - brightness(seen + m); luma is floor(((the row of v) + 876 m) + 0.5) limited
//             to 64..940. Where off is 0 so is m.
//   Beside sRGB  P010 of another output (ir::OutputTransform). A texel's display-linear value, each channel taken as at most
//           65504 of either sign (NaN 0), is brought to the output's primaries (H.273, table 2; D65 in each) by the matrix
//           through CIE XYZ, from binary64 rounded to binary32 and applied as ((r a + g b) + b c), then encoded by chords as
//           above of the output's curve from its own first power of two to the largest value it takes: a display of pure
//           gamma 2.4 for Rec.709 (BT.1886 at a black of 0; from 2^-35), sRGB's for Display P3 (from 2^-9), and for PQ
//           ST 2084 of light whose 1 is 203 cd/m2, up to 1,000 (from 2^-30). Rec.709 and Display P3 keep BT.709's rows and
//           its centred chroma; PQ has BT.2020's non-constant luminance (Kr = 0.2627, Kb = 0.0593) and chroma at the block's
//           top left sample (H.273 type 2): the values about that sample weighted 1 2 1 across, (left + right) + 2 middle,
//           then the three rows' likewise, over 16, the edges repeated. The spread of such a sample
//           is 0 or 1/2 (wx, wy) at an even or an odd column and row, from the blocks to the right and below.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/ir/output_transform.h"

namespace palladion::render::loop::reference {

/// A picture: RGBA32Float texels, row-major (alpha unread).
struct Picture {
  std::uint32_t width = 0, height = 0;
  std::vector<float> rgba;  // 4 * width * height
  const float* at(std::uint32_t x, std::uint32_t y) const { return &rgba[(std::size_t(y) * width + x) * 4]; }
};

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
/// engine.out.surface10's rows of the even width without padding: luma, then CbCr pairs. Of both its forms.
std::vector<std::uint16_t> p010(const Picture& p, ir::OutputTransform output = ir::OutputTransform::Srgb);
/// The brightness by which its luma is made: the output's encoding of the light of R'G'B'.
float brightness(ir::OutputTransform, const std::array<float, 3>& rgb);

/// What an output beside sRGB takes of a texel's display-linear value: R'G'B', by the chords and by the curve itself, both
/// from the same limited light.
std::array<float, 3> output_value(ir::OutputTransform, const float* linear);
/// The light that it encodes: in the output's primaries, what is above white bent towards its peak.
std::array<float, 3> output_light(ir::OutputTransform, const float* linear);
std::array<double, 3> exact_output_value(ir::OutputTransform, const float* linear);
/// Light above white, by its definition (exp, a division) in binary64.
std::array<double, 3> exact_shown(std::array<double, 3> light, double peak);
/// The transfer curve itself, of light in the output's primaries.
double curve(ir::OutputTransform, double light);

/// engine.out.surface's planes (in Rows order): luma, then CbCr pairs.
struct Planes {
  std::uint32_t width = 0, height = 0;  // the even extent
  std::vector<std::uint8_t> luma, chroma;
};
Planes planes(const Picture& p);

}  // namespace palladion::render::loop::reference
