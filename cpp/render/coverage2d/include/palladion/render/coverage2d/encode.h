// The final encode on the CPU: a display-linear picture to the bytes an output takes, equal to the frame loop's output
// kinds (shaders/loop/outputs.slang) and written independently of them, with no GPU, RHI or loop dependency.
//
//   sRGB   floor(srgbEncode(saturate(x)) * 255 + 0.5), the encode in binary64, decided by comparing x with the 255
//          smallest binary32 values that reach each code. NaN and everything below 0 give 0; above 1 gives 255.
//   NV12   BT.709, limited range, of the sRGB codes read back as binary32 code / 255. Each binary32 operation rounds
//          once, in a fixed order, so the bytes hold only without contraction or fast-math (cmake/Palladion.cmake).
//          Chroma is the mean of a 2x2 block; an odd width or height is padded by repeating the last column or row.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace palladion::render::coverage2d {

/// Display-linear texels, row-major, exactly width * height of them (the encoders throw std::invalid_argument
/// otherwise). The fourth value is not read.
struct Picture {
  uint32_t width = 0, height = 0;
  std::vector<std::array<float, 4>> pixels;
};

/// The 8-bit sRGB code of one display-linear channel.
uint8_t srgb_code(float linear);

/// engine.out.rgba8: R, G, B, 255 a texel, rows 4 * width bytes apart.
std::vector<uint8_t> encode_rgba8(const Picture& p);

/// engine.out.nv12: luma rows of the even width, then interleaved CbCr rows, then zeros to a whole 4-byte word.
/// A block is summed by columns, (a0 + b0) + (a1 + b1), where a is its top row and b its bottom one.
std::vector<uint8_t> encode_nv12_packed(const Picture& p);

/// engine.out.surface: the two planes, tightly packed and without a tail. A block is summed by rows,
/// ((a0 + a1) + b0) + b1, so a chroma code can differ by one from encode_nv12_packed's.
struct Nv12Planes {
  uint32_t width = 0, height = 0;  // the even extent, the luma plane's
  std::vector<uint8_t> luma;       // width * height
  std::vector<uint8_t> chroma;     // (Cb, Cr) pairs, width / 2 by height / 2
};
Nv12Planes encode_nv12_planes(const Picture& p);

}  // namespace palladion::render::coverage2d
