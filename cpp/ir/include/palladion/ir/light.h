// What a frame's light holds (snapshot.fbs Lamp, SkyLight, FillLight), as plain values: the evaluator makes them once
// for a FrameSnapshot and for a frame description.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <numbers>
#include <span>
#include <vector>

#include "palladion/ir/schema.h"

namespace palladion::ir {

/// The real sun's disc, radians across: Light.angular_size where none is stated.
inline constexpr double kSunAngularSize = 0.0093;
/// The most lamps that shine in one frame, whether they cast shadows or not.
inline constexpr std::uint32_t kMostLamps = 64;

/// A lamp's light at one shutter step (snapshot.fbs LampValue).
struct LampValue {
  std::array<float, 3> direction{};  // a Directional's: unit, towards the light
  std::array<float, 16> place{};     // a Rectangle's: local -> view-relative world, column-major
  std::array<float, 3> color{};      // linear
  float strength = 0;                // lux of a Directional, lumens of a Rectangle or a Ball
  std::array<float, 3> at{};         // a Ball's: its middle, view-relative; and in metres
  float radius = 0;
  float angle = 0, softness = 0;     // of the cone about -direction: radians, all of it, and the share of that at its rim
  float specular = 1, diffuse = 1;   // what the light in glints is times, and what of it lights the matte part (package.fbs LightSpecular)
};

/// Whether a kind is a lamp: light from somewhere, which can be in shadow; the other kinds come from all round.
constexpr bool is_lamp(schema::LightKind k) {
  return k == schema::LightKind::Directional || k == schema::LightKind::Rectangle || k == schema::LightKind::Ball;
}

/// The cone of a Ball (package.fbs ConeAngle): of its light, `at(cosine)` goes along a way that lies so far from its axis. It is
/// even up to `inner` and nothing past `outer`, and between them a smooth step over the cosine.
struct Cone {
  double inner = -1, outer = -1;  // cosines
  static Cone of(double angle, double softness) {
    const double half = std::clamp(angle, 0.0, 2 * std::numbers::pi) / 2;
    return {std::cos((1 - std::clamp(softness, 0.0, 1.0)) * half), half < std::numbers::pi ? std::cos(half) : -1};
  }
  double at(double cosine) const {
    if (std::max(cosine, -1.0) >= inner) return 1;
    const double t = std::max((cosine - outer) / (inner - outer), 0.0);
    return t * t * (3 - 2 * t);
  }
  /// Of all the light, how much leaves it.
  double share() const { return (2 - inner - outer) / 4; }
};

/// A sky's picture at one step (package.fbs Light.picture): its radiance is the picture's value times `color`, and `turn`,
/// column-major, takes a direction of the node's own space to the world's. A turn of 0: no picture is there at that step. One
/// that the camera sees and that gives no light is there, and black. The two are colours as the package states them: their
/// product is light once light_colour.h has turned it.
struct PictureValue {
  std::array<float, 3> color{};
  std::array<float, 9> turn{};
};
/// The most spots of a sky's picture that lamps stand for.
inline constexpr std::size_t kMostSkyCaps = 8;

/// The sky's radiances at one step; the same three for a constant environment.
struct SkyValue {
  std::array<float, 3> overhead{}, horizon{}, ground{};
  /// The three that a surface mirrors where they are others than its matte part gets (package.fbs LightSpecular), and `apart`
  /// is then 1; else all zeros.
  std::array<std::array<float, 3>, 3> mirrored{};
  float apart = 0;
};

/// A fill's light at one step: the same scene-linear radiance on all sides. `mirrored` and `apart` as the sky's.
struct FillValue {
  std::array<float, 3> color{}, mirrored{};
  float apart = 0;
};

/// The most places by which a scene says what its surfaces send on.
inline constexpr std::uint32_t kMostSentPlaces = 64;
inline constexpr float kSentFar = 4.5F;            // how many times its reach a place counts at most
inline constexpr float kSentDeep = 0.4F;           // less open than this, a surface gets of all that they say the less, and shut in nothing
inline constexpr std::uint32_t kSentSlabs = 64;    // across each axis, by which a point finds its places
/// The ways by which what comes to a place is told apart, for who mirrors it (package.fbs SentLight.ways): sixteen points of the
/// sphere that push each other apart; or the six axes, at three eighths of the memory.
inline constexpr std::size_t kSentWays = 16;
template <std::size_t N>
struct SentWays;
template <>
struct SentWays<6> {
  static constexpr std::array<std::array<float, 3>, 6> at{{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};
};
template <>
struct SentWays<16> {
  static constexpr std::array<std::array<float, 3>, 16> at{{
      {0.358396F, -0.000909F, 0.933569F}, {-0.413065F, 0.399558F, 0.818370F}, {0.008378F, -0.755188F, 0.655455F}, {0.340684F, 0.798887F, 0.495695F},
      {-0.763084F, -0.354721F, 0.540256F}, {0.811953F, -0.492381F, 0.313518F}, {-0.282522F, 0.957632F, -0.055882F}, {-0.442115F, -0.888023F, -0.126295F},
      {0.937476F, 0.324329F, 0.126295F}, {-0.913384F, 0.403245F, 0.055882F}, {0.383953F, -0.868497F, -0.313518F}, {0.449844F, 0.711171F, -0.540256F},
      {-0.836045F, -0.235194F, -0.495695F}, {0.747849F, -0.105358F, -0.655455F}, {-0.343162F, 0.460988F, -0.818370F}, {-0.045157F, -0.355541F, -0.933569F}}};
};
inline constexpr const auto& kSentWay = SentWays<kSentWays>::at;
/// From a way d each of them counts by max(exp(s (d . way - 1)) - least, 0), all of them together 1: a few that lie about d, and
/// none that lies far from it. `s` is this for one ray, and less for a wide lobe (sharp_of).
inline constexpr float kSentSharp = kSentWays / 2.F, kSentLeast = 0.02F;
inline void sent_shares(const std::array<float, 3>& d, float sharp, std::span<float, kSentWays> out) {
  float all = 0;
  for (std::size_t i = 0; i < kSentWays; ++i) {
    const auto& w = kSentWay[i];
    all += out[i] = std::max(std::exp(sharp * (w[0] * d[0] + w[1] * d[1] + w[2] * d[2] - 1)) - kSentLeast, 0.F);
  }
  for (float& x : out) x /= all;
}

/// What they send on at one step, scene-linear radiance (package.fbs SentLight): by place, then colour, what a surface gets that
/// faces nowhere, by the parts of its normal the slopes along x, y and z, and what a hollow lacks. And by place, then way, then
/// colour, what comes from about there, where `sides` is 1; else that was not measured. Zero past the places that there are.
struct SentValue {
  static constexpr std::size_t kNumbers = 5;
  std::array<std::array<std::array<float, kNumbers>, 3>, kMostSentPlaces> at{};
  std::array<std::array<std::array<float, 3>, kSentWays>, kMostSentPlaces> from{};
  float sides = 0;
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

/// Which of a frame's lamps light a thing and which have it in their way, a bit a lamp (snapshot.fbs DrawLamps).
struct DrawLamps {
  std::uint64_t lights = 0, casts = 0;
  friend bool operator==(const DrawLamps&, const DrawLamps&) = default;
};
inline constexpr std::size_t kMostLampBits = 64;
constexpr std::uint64_t all_lamps(std::size_t n) { return n < kMostLampBits ? (std::uint64_t(1) << n) - 1 : ~std::uint64_t(0); }

/// Why the rows and each thing's place among them (0: every lamp) are not in the one form of a frame with `lamps` lamps, of
/// which those of `shadowless` cast none; or null. `lit(k)` and `throws(k)`: whether light shows on thing k, whether it casts.
template <class Lit, class Throws>
const char* reach_problem(std::span<const DrawLamps> rows, std::span<const std::uint16_t> of, std::size_t lamps, std::uint64_t shadowless, Lit&& lit, Throws&& throws) {
  const std::uint64_t all = all_lamps(lamps);
  for (std::size_t r = 0; r < rows.size(); ++r) {
    if (rows[r] == DrawLamps{all, all}) return "a row of all lamps, which is none";
    if (((rows[r].lights | rows[r].casts) & ~all) != 0) return "a bit past the lamps";
    if ((rows[r].casts & shadowless) != shadowless) return "a lamp without shadows that something is told not to be in the way of";
    for (std::size_t k = 0; k < r; ++k)
      if (rows[k] == rows[r]) return "one row twice";
  }
  std::size_t taken = 0;
  for (std::size_t k = 0; k < of.size(); ++k) {
    if (of[k] > taken + 1 || of[k] > rows.size()) return "rows that are not in the order in which things first have them";
    taken += of[k] == taken + 1;
    if (!of[k]) continue;
    if (!lit(k) && rows[of[k] - 1u].lights != all) return "a lamp told not to light what no lamp shows on";
    if (!throws(k) && rows[of[k] - 1u].casts != all) return "a lamp told not to be blocked by what throws no shadow";
  }
  return taken == rows.size() ? nullptr : "a row that nothing has";
}

}  // namespace palladion::ir
