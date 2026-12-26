// The primaries that light is worked out in, and the way into them and back: the one place in C++, as
// shaders/common/palladion/light_colour.slang is in Slang. What a scene states, and what is shown as written, is linear sRGB;
// all light is linear Rec. 2020, which has the same white. A colour that is stated passes to_light once, whole (after all
// that is multiplied or mixed into it as a colour), where it enters light. Every value that holds light holds it turned.
// docs/doperpowers/specs/2026-12-24-3d-light-definition.md, "In which primaries".
#pragma once
#include <algorithm>
#include <array>
#include <concepts>

namespace palladion::ir {

/// Written by what a colour's channels differ in, so that a grey is the same bits on both sides.
template <std::floating_point T>
constexpr std::array<T, 3> to_light(const std::array<T, 3>& c) {
  const double r = c[0], g = c[1], b = c[2];
  return {T(r + (0.3292830383778838 * (g - r) + 0.043313065687417183 * (b - r))), T(g + (0.069097289358232 * (r - g) + 0.011362315566309173 * (b - g))),
          T(b + (0.016391438875150224 * (r - b) + 0.08801330787722578 * (g - b)))};
}
/// Light as linear sRGB. A saturated light has a channel below 0 there.
template <std::floating_point T>
constexpr std::array<T, 3> from_light(const std::array<T, 3>& c) {
  const double r = c[0], g = c[1], b = c[2];
  return {T(r - (0.5876411387885497 * (g - r) + 0.0728498633198848 * (b - r))), T(g - (0.1245504745215906 * (r - g) + 0.0083494226043695 * (b - g))),
          T(b - (0.0181507633549052 * (r - b) + 0.1005788980080074 * (g - b)))};
}
/// The first three of a colour with an opacity or anything else after them.
template <class V>
constexpr void turn_to_light(V& v) {
  const auto c = to_light(std::array{v[0], v[1], v[2]});
  std::copy_n(c.data(), 3, &v[0]);
}

/// How bright each channel of light is.
inline constexpr std::array<double, 3> kLightWeights{0.2627, 0.6780, 0.0593};
constexpr double light_luminance(const std::array<double, 3>& light) { return kLightWeights[0] * light[0] + kLightWeights[1] * light[1] + kLightWeights[2] * light[2]; }

}  // namespace palladion::ir
