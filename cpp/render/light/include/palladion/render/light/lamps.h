// Lamps as shaders/light/lamps.slang reads them, made from what a scene states: lux, lumens, radians and metres become
// pre-exposed light and places relative to the view. Colours are scene-linear and multiply the stated amount.
#pragma once

#include <array>
#include <cstdint>
#include <span>

namespace palladion::render::light {

using Vec3 = std::array<float, 3>;
using Matrix = std::array<float, 16>;  // columns, as scene::Mat4

// lamps.slang's Lamp, field for field.
struct LampRecord {
  Vec3 at{};
  std::uint32_t kind = 0;
  Vec3 x{};
  float size = 0;
  Vec3 y{};
  std::uint32_t flags = 0;
  Vec3 light{};
  float less = 0;
  friend bool operator==(const LampRecord&, const LampRecord&) = default;
};
static_assert(sizeof(LampRecord) == 64);

enum Kind : std::uint32_t { kDirectional, kSun, kRectangle, kSky, kEven, kSphere };
inline constexpr std::uint32_t kTwoSided = 1, kCone = 2, kLessMatte = 4, kLessMirrored = 8;
// Over those: one more than the number of the see-through draw that a rectangle or a sphere stands in.
inline constexpr std::uint32_t kWithinFrom = 8;

// What luminance is multiplied by before anything is stored: 1 / (1.2 2^ev100).
double exposure(double ev100);

// `lux` on a surface that faces it. `angle` is the whole width of its disc in radians; 0 is a direction without a
// width.
LampRecord directional(Vec3 toward, Vec3 colour, double lux, double angle, double exposure);

// A window far off in the direction `toward`, unit, which looks `wide` by `high` radians and stands upright: with `lux` on a
// surface that faces it. A rectangle kFarOff away: near enough for a half, and so far that what is about the camera sees it one way.
inline constexpr double kFarOff = 5e4;
struct Window {
  std::array<double, 3> x{}, y{};  // unit, across it: cross(x, y) is `toward`
  double half_x = 0, half_y = 0;   // of its sides, where it stands
  double gives = 0;                // the lux of one whose luminance is 1
};
Window window_of(Vec3 toward, double wide, double high);
LampRecord window(Vec3 toward, double wide, double high, Vec3 colour, double lux, double exposure);

// Shines along its local -Z, evenly bright, with `lumens` in all (over both sides when two-sided). `place` takes its
// local space to view-relative world; its scale counts towards the size. Without an area it gives no light.
LampRecord rectangle(const Matrix& place, double width, double height, bool two_sided, Vec3 colour, double lumens,
                     double exposure);

// A ball at `middle` giving `lumens` in all, or of these what leaves a cone about `way`, unit: `angle` radians from rim to rim,
// falling off over the share `softness` of that. From 2 pi on without softness it shines every way.
LampRecord ball(Vec3 middle, double radius, Vec3 way, double angle, double softness, Vec3 colour, double lumens, double exposure);
LampRecord sphere(Vec3 middle, double radius, Vec3 colour, double lumens, double exposure);

// The same lamp with its light times `matte` for what surfaces scatter of it and times `mirrored` for what they mirror, each
// 0 or more.
LampRecord with_parts(LampRecord, float matte, float mirrored);

// Luminances overhead, at the horizon and below it.
LampRecord sky(Vec3 overhead, Vec3 horizon, Vec3 below, double exposure);
// One luminance from every side: the environment, a fill.
LampRecord even(Vec3 luminance, double exposure);

// The table a shader's ILobeTable reads: kLobeCells x kLobeCells cells of 16 bytes, 16 KiB.
inline constexpr std::uint32_t kLobeCells = 32;
std::span<const std::uint16_t> lobe_table();
/// And of gloss that is drawn out one way (shaders/light/fit_drawn_lobes.py), which layers.slang reads.
std::span<const std::uint16_t> drawn_table();

}  // namespace palladion::render::light
