// How a frame's layers in the world are seen where some lie on planes (description.h CardLayer): the numbers that a pass
// which draws them takes, and that the reference is made from. In binary64, from the description alone.
//
// Places of the picture are in the frame's units, right and up from its middle. A place of a plane is `z` ahead of the eye,
// and 1 / z is a linear function of where it is seen: so the plane's horizon is where that is 0, and what is beyond the
// horizon is farther than everything, by the same function.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene {

/// Three rows of three.
using Map3 = std::array<double, 9>;
/// A linear function of a place of the picture.
struct Linear2 {
  double x = 0, y = 0, one = 0;
  double at(double px, double py) const { return x * px + y * py + one; }
};

/// The lens of the shutter's middle, by which every layer in the world is blurred. A point seen from the middle of the lens
/// at p is seen from its place `o`, on a disc of radius 1, at p + o radius(1 / its distance).
struct LayerLens {
  double spread = 0;  // of what is infinitely far off, for each unit of `focus`
  double focus = 0;   // 1 over the distance that is sharp
  double widest = 0;  // no disc has a larger radius
  /// Above 0 of what is farther than what is sharp, below 0 of what is nearer; not yet held to `widest`.
  double radius(double nearness) const { return spread * (focus - nearness); }
};
LayerLens layer_lens(const View& view);

/// A layer on a plane at one step of the shutter.
struct PlaneSeen {
  Map3 to_picture{};    // (x, y, 1) of the content to (X, Y, 1) of the picture, times a number of its own
  Map3 from_picture{};  // and back. A place is shown where the third number that this gives and `nearness` are both above 0
  Linear2 nearness;     // 1 / z
  /// The signed radius of the lens's disc, not held to LayerLens::widest. Where it would change by more than 0.9 of a way
  /// along the picture it is made smaller everywhere, as by a narrower lens; what is sharp stays where it is.
  Linear2 blur;
};
/// Nothing where the plane is seen edge-on.
std::optional<PlaneSeen> plane_seen(const Card& card, const View& view, std::size_t step);

/// What is left of the opacity of a place, by 1 over its distance (CardLayer::nearest): 0 behind the eye and beyond the
/// horizon.
double near_share(const CardLayer& layer, double nearness);

/// The place of the plane that is seen at `at` of the picture from place `lens` on the unit disc of the lens: the one that lies
/// `lens` times its own radius, held to the widest, from there.
std::array<double, 2> place_behind(const PlaneSeen& plane, const LayerLens& lens, const std::array<double, 2>& from, const std::array<double, 2>& at);

/// What a layer in the world gives a pixel, its own mean there: its light, premultiplied, and how much it covers.
struct LayerShare {
  std::array<double, 3> light{};
  double alpha = 0;
  schema::BlendMode blend = schema::BlendMode::Normal;
  double nearness = 0;       // 1 over its distance, where a ray meets it
  std::uint32_t rank = 0;    // CardLayer::rank, SeenLayer::rank
  std::uint32_t plane = 0;   // CardLayer::ground; 0: it is upright
  std::uint32_t stands = 0;  // SeenLayer::ground
};
/// The order along one ray, from back to front, by places in `layers`: the upright ones as they come there, which is the
/// frame's (FrameDescription::world); each plane directly behind the first of them, counted from the back, that is nearer
/// than it; and what lies on one plane right after its ground there, in paint order. Of two at one distance, to one part in
/// 10^9, the paint order says which is nearer, a plane having its ground's place in it.
std::vector<std::uint32_t> order_along(std::span<const LayerShare> layers);
/// What the layers give the pixel in that order, and what they leave of the light behind them.
///
/// No ground cuts what stands on it. With the figure's alpha a the picture is a times the one in which the figure covers all
/// behind it and its ground isn't there, with all that lies on it, and 1 - a times the one in which the figure isn't and the
/// ground is in its place. Of several figures the nearest is asked first. Its light counts once, whatever a is.
struct Laid {
  std::array<double, 3> light{}, left{1, 1, 1};
};
Laid lay_down(std::span<const LayerShare> layers, std::span<const std::uint32_t> order);

}  // namespace palladion::scene
