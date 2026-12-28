// The place to stand from which a still drawing on a plane is drawn once, for frames that see it from nearby
// (docs/doperpowers/specs/2026-12-28-c4-kept-planes-design.md). Everything here follows from one frame alone, and is meant
// by the plane's own axes: right-handed, the third its normal, in units of the scene.
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace palladion::render::world2d {

/// How far apart places to stand are: their heights over the plane by this factor, and along it by so much of the lower end of the
/// step of height; the directions, in radians, or half as much as a long lens sees.
inline constexpr double kKeyHeights = 1.35, kKeyAlong = .35, kKeyTurns = .2617993877991494;
/// A key's picture is made and stored in parts of this many tiles each way, with a tile more all round.
inline constexpr std::int32_t kKeyPart = 126;

struct PlaneEye {
  std::array<double, 3> at{};
  std::array<std::array<double, 3>, 3> axes{};  // right, up, ahead
};
struct KeyAsk {
  std::array<double, 9> to_pixels{};  // from the plane's (x, y, 1) to the frame's pixels; the third number is how far ahead
  std::array<double, 4> window{};     // the pixels that the frame reads: x0, y0, x1, y1
  std::array<double, 4> box{};        // where the drawing lies on the plane
  double nearest = 0;                 // nothing nearer than this is read
  PlaneEye middle, opens, closes;     // over the shutter
  double focal = 0;                   // px to a unit a unit ahead
  double widest = 0;                  // the tangent of the widest angle from the axis at which the frame sees anything
  double cells = 2;                   // of the key's picture to a pixel, at least
  std::array<double, 4> stagger{};    // 0 to 1: where the grid of places begins, so that several planes don't change at once
};
struct PlaneKey {
  double focal = 0;                  // cells to a unit a unit ahead
  std::array<double, 9> to_cells{};  // from the plane's (x, y, 1); the third number is how far ahead of the key's eye. It says which key it is
  double nearest = 0;              // nothing nearer to that eye is drawn
  std::array<double, 9> read{};    // from the frame's pixels, (0, 0) the first one's middle, to cells
  std::array<std::int32_t, 4> cover{};  // the drawing's tiles in the key's picture: x0, y0, x1, y1
  std::array<double, 4> seen{};    // the frame's pixels where any of it may show
  std::vector<std::array<std::int32_t, 2>> parts;  // that the frame reads, by row
  double least = 0, most = 0;      // cells to a pixel
};
/// Nothing where no key serves: the frame's own drawing is as good, and costs less.
std::optional<PlaneKey> plane_key(const KeyAsk&);

/// How near the eye comes to what it sees of a box of the plane within the window; infinite where it sees none.
double nearest_seen(const std::array<double, 9>& to_pixels, const std::array<double, 4>& box, const std::array<double, 4>& window);

}  // namespace palladion::render::world2d
