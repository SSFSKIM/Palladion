// A frame without 3D, whole: the picture of its opening instant, or over the shutter the mean of its
// instants' pictures as light; with layers in the world, those over the shutter and what is flat on them (world.h).
#pragma once
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"

namespace palladion::reference {

struct FlatFrame {
  int width = 0, height = 0;
  std::vector<float> rgb;    // three a pixel, sRGB-encoded, not rounded, with the light of layers in the world above 1 where
                             // it is above white; NaN where not asked for
  std::vector<float> bent;   // the same shape: where some of it is above white, how a screen whose peak is white shows it
  std::vector<float> error;  // the same shape: the largest change when chords and integrals were halved, in codes
  int instants = 1;          // different pictures drawn; with layers in the world, the most moments of them in a pixel
  int layers = 0;            // in the world
  int meet = 0;              // the pixels in which layers in the world change places, drawings on planes among them: a known
                             // fault (world.h), so their error is said to be 255
  /// How many nodes are chords of a traced curve that the evaluator made, and how far those may lie from it, in pixels
  /// (0 where there are none). `error` doesn't hold it: at a sharp edge it is as many times 255 codes, times the contrast.
  int traced = 0;
  double traced_departure = 0;
};

/// `only`: a byte a pixel, non-zero to draw it (null: all). Refused names what isn't drawn.
FlatFrame draw_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame,
                    const eval::Shutter& shutter, int width, int height, double tolerance_codes = 0.25,
                    const std::uint8_t* only = nullptr, int threads = 0);

/// The same over given instants (Flicks), each of equal weight: the mean of their pictures as light.
FlatFrame draw_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::span<const std::int64_t> times,
                    int width, int height, double tolerance_codes = 0.25, const std::uint8_t* only = nullptr, int threads = 0);

}  // namespace palladion::reference
