// Images the harness reads and writes: 8-bit PNG and headerless raw buffers.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace palladion::reference {

// Row-major, `channels` interleaved samples per pixel.
template <class T>
struct Image {
  int width = 0, height = 0, channels = 0;
  std::vector<T> v;
  size_t pixels() const { return size_t(width) * size_t(height); }
  T* at(int x, int y) { return &v[(size_t(y) * size_t(width) + size_t(x)) * size_t(channels)]; }
  const T* at(int x, int y) const { return &v[(size_t(y) * size_t(width) + size_t(x)) * size_t(channels)]; }
};
using ImageU8 = Image<uint8_t>;    // display-encoded 8-bit codes
using ImageF32 = Image<float>;     // e.g. premultiplied RGBA in sRGB-encoded values, or one coverage channel
using ImageU32 = Image<uint32_t>;  // entity indices (r32uint)

// 8-bit code of a float in [0, 1]: floor(clamp(v, 0, 1) * 255 + 0.5), the rounding the
// renderer's 8-bit output and S1's comparison use.
uint8_t to_code(float v);
ImageU8 to_codes(const ImageF32& img);  // throws on a non-finite sample, naming the pixel

// PNG, 8 bits per sample, grey, grey+alpha, RGB or RGBA, not interlaced. Samples are read
// as stored (PNG alpha is straight); colour-key transparency (tRNS) is refused.
ImageU8 read_png(const std::string& path);
void write_png(const std::string& path, const ImageU8& img);  // 1-4 channels

// Headerless little-endian buffers; the size must match exactly.
ImageU8 read_raw_u8(const std::string& path, int width, int height, int channels);
ImageF32 read_raw_f32(const std::string& path, int width, int height, int channels);
ImageU32 read_raw_u32(const std::string& path, int width, int height, int channels);
void write_raw(const std::string& path, const void* data, size_t bytes);
std::vector<uint8_t> read_file(const std::string& path);

}  // namespace palladion::reference
