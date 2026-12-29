// The rows of a picture from a decoder's planes to a renderer's bytes (toRgba in conform.h), internal to cpp/media: the
// same arithmetic in as many lanes as the processor has, so every machine makes the same bytes.
#pragma once

#include "palladion/media/conform.h"

#include <cstddef>
#include <cstdint>

namespace palladion::media::lanes {

// Every row of floats has room for its length rounded up to a multiple of this.
inline constexpr size_t kWidest = 16;
inline constexpr size_t roomOf(size_t n) { return (n + kWidest - 1) / kWidest * kWidest; }

// From a row of the planes to encoded colours, 0 to 1.
struct Matrix {
    float black, luma, middle, chroma;  // of a code value: (y - black) * luma, (c - middle) * chroma
    float r, gr, gb, b;                 // what Cr gives red and takes from green, Cb takes from green and gives blue
};
// Encoded colours in their own primaries and transfer to an SDR screen's (`shown` in conform.cpp).
struct Light {
    enum class Curve { Sdr, Hlg, Pq } curve;
    float screen;  // an HDR screen's peak, where 1 is paper
    float gamut[9];
};

struct Kernels {
    void (*widen)(const uint8_t* row, bool wide, size_t n, float* out);  // code values, of two bytes each where `wide`
    // Colour of half the luma's width at each luma sample: `centred` between two of them, else on every other one.
    void (*spread)(const float* narrow, size_t of, bool centred, size_t n, float* out);
    // `cb` and `cr`: the chroma rows above and below, `share` of the way between them.
    void (*colours)(const Matrix&, const float* y, const float* const cb[2], const float* const cr[2], float share, size_t n, float* r, float* g, float* b);
    void (*light)(const Light&, size_t n, float* r, float* g, float* b);
    // Four bytes a pixel. `match`: rows of (r, g, b, 1), null for none. `up`: what is added before the fraction goes, by x & 7.
    void (*bytes)(const float* r, const float* g, const float* b, const float* alpha, const float* match, const float up[8], size_t n, uint8_t* out);
};
const Kernels& kernels();
const Kernels* kernelsNamed(const char* name);  // "base", "avx2" or "avx512"; null where this processor has it not

}  // namespace palladion::media::lanes

namespace palladion::media {
void toRgba(const ClipPlanes&, const ClipColour&, const ColourMatch&, uint8_t* out, const lanes::Kernels&);
}
