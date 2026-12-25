// Layers in the world: 2D pictures that stand before a camera, mixed as light over a frame's shutter, as the page has it
// (docs/doperpowers/specs/2026-12-24-c4-world-layers-engine-design.md, "How it mixes"). Each is its content's picture, the
// map that lays it on the frame, the disc that the lens makes of a point of it, and what acts on the finished picture.
//
// A sharp layer is drawn at each moment as overlay.h draws a picture, by exact area on the frame's pixels. Of a blurred one
// the light is worked out once on cells much smaller than the disc, by exact area too, and a pixel is the mean of cells over
// the disc about points of it. The time between moments, the cells and chords, and those points' distance are each halved on
// their own; what that changes in a pixel, added up, is its error, and where it is over the tolerance they stay halved and
// are halved again.
#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "palladion/reference/overlay.h"
#include "palladion/reference/picture.h"

namespace palladion::reference {

/// A plane fixed in the world, with a layer's picture on it
/// (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md). Maps by nine numbers, row by row, of (x, y, 1).
struct Plane {
  using Nine = std::array<double, 9>;
  static constexpr Nine kSame{1, 0, 0, 0, 1, 0, 0, 0, 1};
  /// At the three instants, the picture's coordinates to the plane's; not shown where the third number isn't above 0.
  std::array<Nine, 3> drawing{kSame, kSame, kSame};
  /// The plane's coordinates to the frame's pixels: the third number is the distance ahead of the eye.
  std::array<Nine, 3> seen{};
  // Between the instants each number of the picture's whole map to the frame, `seen` after `drawing`, goes along the
  // parabola through its three; and so does the third of `drawing`, by which that map's third is the distance.
  double lens = 0;                       // the disc's diameter in pixels at z: lens |1 / focus - 1 / z|
  double focus = 1;
  double most = INFINITY;                // that diameter's cap
  std::array<double, 2> fades{0, 0};     // the distance at which nothing is left of it, and that from which all is
};

struct WorldLayer {
  std::uint32_t node = 0;                  // of the package, for messages
  std::shared_ptr<const Picture> picture;  // its background isn't used; `above_white`
  /// The picture's coordinates to the frame's pixels, SVG order, when the shutter opens, in the middle and at its last
  /// instant; between them each number goes along the parabola through its three.
  std::array<std::array<double, 6>, 3> seen{};
  double blur = 0;                         // the disc's diameter, in the frame's pixels
  /// On a plane: neither `seen` nor `blur` counts.
  std::optional<Plane> plane;
  /// With a plane, which faces the camera then: in the order it is an upright one all the same.
  bool upright = false;
  bool leans() const { return plane && !upright; }
  std::array<double, 3> z{1, 1, 1};        // of an upright one before or behind a plane: its distance at the three instants
  /// The leaning layer, by its index, on which it stands, if upright, or lies: the plane's `seen` is then that of the last
  /// one down, whatever its own says.
  std::optional<std::size_t> ground;
  std::size_t painted = 0;                 // its place in paint order, which decides between what is at one distance
  double opacity = 1, brightness = 1;
  Blend blend = Blend::Normal;             // Normal, Plus or Multiply
};

struct World {
  int width = 0, height = 0;
  std::array<double, 3> background{};      // encoded
  std::vector<WorldLayer> layers;          // the upright ones from the back to the front, those on planes anywhere among them
};

struct WorldImage {
  int width = 0, height = 0;
  std::vector<double> light;               // three a pixel, linear, not cut at white
  std::vector<float> error;                // the same shape: in codes of that light encoded, by a curve carried on above white
  std::vector<std::uint8_t> level;
  /// Not zero where a drawing on a plane changes places with another or with an upright layer within the pixel: there the
  /// page has each ray meet each with its own cover, and here each has its mean of the pixel. Empty without planes.
  std::vector<std::uint8_t> meet;
  int moments = 1;                         // the most that a pixel is the mean of
};

/// `only`: a byte a pixel, not zero to draw it (null: all); the others stay 0.
WorldImage draw_layers(const World& world, OverlayOptions options = {}, const std::uint8_t* only = nullptr);

/// The parabola through a map's three, at `s` from 0 to 1.
std::array<double, 6> seen_at(const WorldLayer& layer, double s);
/// How much of a layer is its blurred picture, the rest being its sharp one.
double blurred_part(double blur);
/// Whether any of a picture's groups blends by Plus, at any depth but not in a mask.
bool adds_light(const Picture& picture);

}  // namespace palladion::reference
