// The finish on the CPU (finish.h), in binary64, written from its definition and not from the engine's code.
//
//   glow        what bloom and halation add, two ways. `defined`: each pixel's light, of what glows, spread by the sums of
//               Gaussians themselves, cut at four and a half of their widths; past the frame's edge the light that the widest
//               spread has near it, as far as the narrower ones have that much. `gridded`: the same through the 4x4 cells and the coarse grids, step by step as finish.h and
//               glow_source.slang state them, which is what the GPU's glow is held to; the two are compared by the tests.
//   finished    a pixel through everything else: the light missing where it was spread, the grade, the bend, grain, dither, what
//               is fixed to the frame.
//
// Light is what the shader reads: halves.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/render/loop/finish.h"

namespace palladion::render::loop::reference {

using Rgb3 = std::array<double, 3>;
using Glowing = std::array<double, 4>;

struct Light {
  std::uint32_t width = 0, height = 0;
  std::vector<Rgb3> px;
  Light() = default;
  Light(std::uint32_t w, std::uint32_t h, Rgb3 all = {}) : width(w), height(h), px(std::size_t(w) * h, all) {}
  Rgb3& at(std::uint32_t x, std::uint32_t y) { return px[std::size_t(y) * width + x]; }
  const Rgb3& at(std::uint32_t x, std::uint32_t y) const { return px[std::size_t(y) * width + x]; }
};
/// Rounded to nearest even at 11 significant bits, as a half keeps it.
double half(double v);
std::uint32_t half_bits(double v);
double half_value(std::uint32_t bits);
/// The light in halves, two words a pixel, the fourth 1.
std::vector<std::uint32_t> halves_of(const Light& l);
void round_to_halves(Light& l);

/// What of a light glows above `level`: bloom's colour and halation's share. `lit`: of a lit thing (glowBegins).
Glowing glowing(const Rgb3& light, double level, bool lit = false);
/// The small picture's records of what glows in each pixel, row by row.
std::vector<std::uint32_t> records_of(std::uint32_t width, std::uint32_t height, const std::vector<Glowing>& px);
std::vector<Glowing> glowing(const Light& l, double level, bool lit = false);

Light glow_defined(std::uint32_t width, std::uint32_t height, const std::vector<Glowing>& px, double bloom, double halation);
/// What a veil of `glare` adds at every `every`-th pixel of every `every`-th row: finish.h's rule itself, light by light.
/// `half_height` as FinishFrame's.
Light veil_defined(const Light& l, double glare, double half_height, std::uint32_t every);
Light glow_gridded(std::uint32_t width, std::uint32_t height, const std::vector<std::uint32_t>& records, double bloom, double halation);

double encode(double light);
double decode(double code);
/// `glow` empty: nothing is spread. `fixed`: motion.overlay.v1's words, or empty.
Light finished(const Light& light, const Light& glow, const std::vector<std::uint32_t>& fixed, const Finish& f, const FinishFrame& frame);
/// The grain at a pixel, of standard deviation 1 or so.
Rgb3 grain(std::uint32_t x, std::uint32_t y, std::uint32_t height, std::uint64_t seed);

}  // namespace palladion::render::loop::reference
