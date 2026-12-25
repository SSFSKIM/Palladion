// What a frame's light holds (snapshot.fbs Lamp, SkyLight, FillLight), as plain values: the evaluator makes them once
// for a FrameSnapshot and for a frame description.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace palladion::ir {

/// The real sun's disc, radians across: Light.angular_size where none is stated.
inline constexpr double kSunAngularSize = 0.0093;
/// The most suns and rectangles that shine in one frame, whether they cast shadows or not.
inline constexpr std::uint32_t kMostLamps = 8;

/// A lamp's light at one shutter step (snapshot.fbs LampValue).
struct LampValue {
  std::array<float, 3> direction{};  // a Directional's: unit, towards the light
  std::array<float, 16> place{};     // a Rectangle's: local -> view-relative world, column-major
  std::array<float, 3> color{};      // linear
  float strength = 0;                // lux of a Directional, lumens of a Rectangle
};

/// The sky's radiances at one step; the same three for a constant environment.
struct SkyValue {
  std::array<float, 3> overhead{}, horizon{}, ground{};
};

/// A fill's light at one step: the same scene-linear radiance on all sides.
struct FillValue {
  std::array<float, 3> color{};
};

/// The most places by which a scene says what its surfaces send on.
inline constexpr std::uint32_t kMostSentPlaces = 64;
/// What they send on at one step, scene-linear radiance (package.fbs SentLight): by place, then colour, what a surface gets that
/// faces nowhere, and by the parts of its normal the slopes along x, y and z. Zero past the places that there are.
struct SentValue {
  std::array<std::array<std::array<float, 4>, 3>, kMostSentPlaces> at{};
};

/// What all the light from all round is at a surface where nothing stands in its way, for the renderers that darken nothing:
/// the level, and by the parts of the surface's normal the slopes along x, y and z. The sky's part is what a surface that faces straight up or straight
/// down gets, and a straight line between; a sky that is the same on all sides is the same for every surface.
struct OpenLight {
  std::array<double, 3> level{};
  std::array<std::array<double, 3>, 3> slope{};  // by axis, then colour
  /// Of what surfaces send on: the mean over its first `places`.
  static OpenLight of(const SkyValue& sky, const FillValue& fill, const SentValue& sent = {}, std::size_t places = 0) {
    OpenLight out;
    for (std::size_t c = 0; c < 3; ++c) {
      const double above = 2 / 3. * sky.overhead[c] + 1 / 3. * sky.horizon[c], below = sky.ground[c];
      const bool even = sky.overhead[c] == sky.ground[c] && sky.horizon[c] == sky.ground[c];
      out.level[c] = (even ? below : (above + below) / 2) + fill.color[c];
      for (std::size_t k = 0; k < places; ++k) {
        const auto& four = sent.at[k][c];
        out.level[c] += double(four[0]) / double(places);
        for (std::size_t axis = 0; axis < 3; ++axis) out.slope[axis][c] += double(four[axis + 1]) / double(places);
      }
      if (!even) out.slope[2][c] += (above - below) / 2;
    }
    return out;
  }
};

template <class V>
bool same_light(const V& a, const V& b) {
  static_assert(sizeof(V) % sizeof(float) == 0 && alignof(V) == alignof(float), "floats alone: no padding");
  return std::memcmp(&a, &b, sizeof(V)) == 0;
}

template <class V>
bool finite_light(const V& v) {
  static_assert(sizeof(V) % sizeof(float) == 0 && alignof(V) == alignof(float), "floats alone: no padding");
  std::array<float, sizeof(V) / sizeof(float)> x;
  std::memcpy(x.data(), &v, sizeof v);
  return std::all_of(x.begin(), x.end(), [](float f) { return std::isfinite(f); });
}

/// Whether a panel's sides are at right angles where `place` puts it. The build tests this at instants it samples; a
/// frame's own shows here.
inline bool square_panel(const std::array<float, 16>& place) {
  double along = 0, across = 0, up = 0;
  for (std::size_t k = 0; k < 3; ++k) {
    const double a = place[k], b = place[4 + k];
    along += a * b, across += a * a, up += b * b;
  }
  return !(along * along > 1e-9 * across * up);
}

/// What a light is within the shutter: its distinct values, in the order in which the steps first take them, and each
/// step's place among them, empty where there is one.
template <class V>
struct Within {
  std::vector<V> values{V{}};
  std::vector<std::uint16_t> steps;

  const V& at(std::size_t step) const { return values[steps.empty() ? 0 : steps[step]]; }
  /// It gives no light at any step.
  bool dark() const { return values.size() == 1 && same_light(values[0], V{}); }

  static Within of(std::span<const V> per_step) {
    Within out;
    out.values.clear();
    for (const V& v : per_step) {
      const auto it = std::find_if(out.values.begin(), out.values.end(), [&](const V& x) { return same_light(x, v); });
      out.steps.push_back(std::uint16_t(it - out.values.begin()));
      if (it == out.values.end()) out.values.push_back(v);
    }
    if (out.values.size() == 1) out.steps.clear();
    return out;
  }

  /// Why it is not in that one form for a shutter of `n` steps, or null.
  const char* problem(std::size_t n) const {
    if (values.empty()) return "no value";
    if (values.size() == 1) return steps.empty() ? nullptr : "steps beside one value, which holds for all of them";
    if (steps.size() != n) return "not one place a shutter step";
    std::size_t taken = 0;
    for (const std::uint16_t s : steps) {
      if (s > taken) return "values that are not in the order in which the steps first take them";
      taken += s == taken;
    }
    if (taken != values.size()) return "a value that no step takes";
    for (std::size_t i = 0; i < values.size(); ++i)
      for (std::size_t j = i + 1; j < values.size(); ++j)
        if (same_light(values[i], values[j])) return "one value twice";
    return nullptr;
  }
};

/// What a scene's surfaces send on at a frame.
struct SentAround {
  std::vector<std::array<float, 3>> places;  // view-relative; none: nothing is known of it
  std::vector<float> reaches;                // of each
  float near = 1.2f;
  Within<SentValue> light;
};

}  // namespace palladion::ir
