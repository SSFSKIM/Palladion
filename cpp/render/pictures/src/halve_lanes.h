// A picture's rows by twos into one of half the width, internal to cpp/render/pictures: the same arithmetic in as many
// lanes as the processor has, so every machine makes the same bytes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace palladion::render::pictures::lanes {

/// `a` and `b`: two rows of 2 `n` texels of four channels, the picture's own bytes or what an earlier call `made`: 0 to 1, straight
/// alpha. `made` and `bytes`: a row of `n`, each texel the mean of four, in floats and as the picture's bytes are. With
/// `light` the first three channels are encoded colour, whose mean is of the light, each texel counted by its alpha (and
/// of four that are clear, each alike); they are light in `made`. Without, each channel by itself.
struct Halve {
  void (*first)(const std::uint8_t* a, const std::uint8_t* b, std::size_t n, bool light, float* made, std::uint8_t* bytes);
  void (*next)(const float* a, const float* b, std::size_t n, bool light, float* made, std::uint8_t* bytes);
};
const Halve& halve();
const Halve* halve_named(const char* name);  // "base", "avx2" or "avx512"; null where this processor has it not

}  // namespace palladion::render::pictures::lanes
