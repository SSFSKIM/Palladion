// The exposure that brings what a frame is about to a middle grey (`--measure-exposure`, the `meter` job), from what
// engine.meter says of each pixel (render/view3d/meter.h): its light before the look, and how far away it is.
//
// What is measured: the things that are named; else what the lens has in focus; else the middle of the frame. In each, a
// pixel counts by exp(-2 r^2), r being 1 at the ellipse in the box round it all, or in the frame. What shines by itself, a
// lamp, a flame, a screen, says nothing of the light that falls on things, and counts only where it is named, or where
// nothing else is seen. Mist, clouds and beams count with what is seen in them, for all of that is what the picture shows there.
//
// Its limit: what is seen through a glow is left out where it has half of the glow's own light at its middle, whoever sent that.
// A wide faint Halo before a lit scene takes most of it out. In our examples that was at most .4 of a stop (found at 1.5 s,
// caught_star at 6 s; the others under .15). To leave out only what has more than half of its light from a glow, engine.meter
// would have to give a second light for each pixel.
//
// The mean is that of the lightness, the cube root of light (CIE): between the plain mean, which a few highlights decide on
// polished metal, and the logarithm's, which its black reflections do. On skin, cloth and paper the three agree. Of the steel
// lever of a clock that was lit by eye until it was right, it gives +.1 to +.3 of a stop, the plain mean -1.0 and the
// logarithm's +.8.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/description.h"

namespace palladion::daemon::jobs::detail {

inline constexpr double kMiddleGrey = .18;

/// A box in the scene's space as the view has it (Scene3::origin taken off), and one on the frame, in pixels.
struct WorldBox {
  std::array<double, 3> min{}, max{};
};
struct FlatBox {
  std::array<double, 2> min{}, max{};
};

struct MeterAsk {
  std::uint32_t width = 0, height = 0;
  std::span<const std::uint8_t> numbers;  // four bytes a pixel, row by row
  bool has_3d = false;
  /// Of a frame with 3D: where its pixels look, and the lens. `lens`: how wide a point's disc is, of the frame's height, for
  /// an aperture of a metre, at |1/distance - 1/focus| = 1; 0 without an open one. `focus`: along the camera's axis.
  render::view3d::SurfaceCamera eye{};
  double lens = 0, focus = 0;
  /// The named things, as the boxes of all that is drawn of them; `named` though they may have none. Of a frame of layers in
  /// the world by a lens, and of no named thing: `flat` has what lies on those in focus.
  bool named = false;
  std::vector<WorldBox> solid;
  /// Where none is named: what shines by itself, and with how much light of its own.
  struct Shining {
    WorldBox box;
    double light = 0;
    bool through = false;  // it is not solid
  };
  std::vector<Shining> shining;
  std::vector<FlatBox> flat;
};

/// Fills in all of `ask` but the picture's size, which it has, and its numbers, for `named`, places in the composition's nodes
/// (each with all below it that is shown), or none.
void see_by(MeterAsk& ask, std::span<const std::uint32_t> named, const schema::Composition&, const eval::SceneEvaluator&,
            const eval::EvaluatedScene&, const scene::FrameDescription&);

struct Metering {
  enum class Of : std::uint8_t { Named, Focus, Middle } of = Of::Middle;
  /// Why there is no number: what is named is not seen, or in too few pixels; it lies flat over 3D, which gives it no
  /// light; nothing solid is seen; or what is seen has no light.
  enum class None : std::uint8_t { No, Hidden, Flat, Empty, Dark } none = None::No;
  double share = 0;                    // of the frame's pixels: what was measured
  double light = 0;                    // its mean
  double nearest = 0, farthest = 0;    // how far away nearly all of it is (all but a twentieth at each end); 0 unknown
  double stops = 0;                    // the whole exposure that brings it to a middle grey, to a tenth
  double above = 0, below = 0;         // of the frame's pixels, under that exposure
};

/// From which light on a grey surface is as white as the picture gets (within a hundredth), and under which it is black (a
/// hundredth), by the view transform it is shown by; "" for a frame that no look is over.
struct Ends {
  double white = 1, black = 0;
};
Ends ends_of(std::string_view view_transform);

Metering meter(const MeterAsk&, const Ends&);

}  // namespace palladion::daemon::jobs::detail
