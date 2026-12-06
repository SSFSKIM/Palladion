// Shared support for the S1 baseline harnesses (pdl_vello, pdl_blend2d). C ABI so the Rust
// harness links the very same code: the exact Gaussian filters of PDL-FORMAT.md, the k x k box
// downsample, a persistent thread pool, PNG/f32 writers, peak RSS.
//
// Images are premultiplied 8-bit, 4 bytes per pixel, alpha in byte 3 (RGBA for vello_cpu,
// BGRA = little-endian PRGB32 for Blend2D; the filters never care which).
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void s1_pool_init(int nthreads);  // nthreads <= 0: hardware concurrency
int s1_pool_threads(void);

// In place: exact separable Gaussian of std-dev `sigma` px, radius ceil(3 sigma), weights
// normalised to 1, transparent outside the w x h image, accumulated in float.
void s1_blur(uint8_t* px, int w, int h, size_t stride, float sigma);

// In place: px := px over shadow, shadow(x) = gaussian(alpha)(x - d) * color, where `color` is
// the premultiplied shadow colour in the image's own channel order, 0..255. A fractional d is
// bilinear resampling of the blurred alpha, as PDL-FORMAT.md specifies.
void s1_drop_shadow(uint8_t* px, int w, int h, size_t stride, float sigma, float dx, float dy,
                    const float color[4]);

// k x k box downsample of a premultiplied 8-bit image into float RGBA in [0,1].
// bgra != 0 swaps channels 0 and 2 on the way out. dst is (sw/k) x (sh/k) x 4.
void s1_downsample(const uint8_t* src, int sw, int sh, size_t sstride, int k, int bgra, float* dst);

// Alpha at the four standard 4x MSAA positions (0.375,0.125) (0.875,0.375) (0.125,0.625)
// (0.625,0.875) of each output pixel, read from the k x k supersampled image: the supersample
// containing the position. dst is (sw/k) x (sh/k) x 4 floats in that order.
void s1_sample_alpha4(const uint8_t* src, int sw, int sh, size_t sstride, int k, float* dst);

// px := px * mask_alpha / 255 over the whole image (mask has the same layout; alpha byte 3).
void s1_mul_mask(uint8_t* px, const uint8_t* mask, int w, int h, size_t stride, size_t mstride);

// Writers for the float RGBA premultiplied output. PNG is 8-bit straight-alpha RGBA.
int s1_write_png(const char* path, const float* rgba, int w, int h);
int s1_write_f32(const char* path, const float* rgba, int w, int h);

double s1_now_ms(void);
double s1_peak_rss_mb(void);

#ifdef __cplusplus
}
#endif
