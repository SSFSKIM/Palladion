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
#include <cstdint>
#include <memory>
#include <vector>

#include "palladion/reference/overlay.h"
#include "palladion/reference/picture.h"

namespace palladion::reference {

struct WorldLayer {
  std::uint32_t node = 0;                  // of the package, for messages
  std::shared_ptr<const Picture> picture;  // its background isn't used; `above_white`
  /// The picture's coordinates to the frame's pixels, SVG order, when the shutter opens, in the middle and at its last
  /// instant; between them each number goes along the parabola through its three.
  std::array<std::array<double, 6>, 3> seen{};
  double blur = 0;                         // the disc's diameter, in the frame's pixels
  double opacity = 1, brightness = 1;
  Blend blend = Blend::Normal;             // Normal, Plus or Multiply
};

struct World {
  int width = 0, height = 0;
  std::array<double, 3> background{};      // encoded
  std::vector<WorldLayer> layers;          // from the back to the front
};

struct WorldImage {
  int width = 0, height = 0;
  std::vector<double> light;               // three a pixel, linear, not cut at white
  std::vector<float> error;                // the same shape: in codes of that light encoded, by a curve carried on above white
  std::vector<std::uint8_t> level;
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
