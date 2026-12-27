// A frame without 3D, whole: the picture of its opening instant, or over the shutter the mean of its
// instants' pictures as light; with layers in the world, those over the shutter and what is flat on them (world.h).
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/reference/picture.h"

namespace palladion::reference {

struct FlatFrame {
  int width = 0, height = 0;
  std::vector<float> rgb;    // three a pixel, sRGB-encoded, not rounded, with the light of layers in the world above 1 where
                             // it is above white; NaN where not asked for
  std::vector<float> bent;   // the same shape: where some of it is above white, how a screen whose peak is white shows it
  std::vector<float> error;  // the same shape: the largest change when chords and integrals were halved, in codes
  int instants = 1;          // different pictures drawn; with layers in the world, the most moments of them in a pixel
  int layers = 0;            // in the world
  /// How many nodes are chords of a traced curve that the evaluator made, and how far those may lie from it, in pixels
  /// (0 where there are none). `error` doesn't hold it: at a sharp edge it is as many times 255 codes, times the contrast.
  int traced = 0;
  double traced_departure = 0;
};

/// `only`: a byte a pixel, non-zero to draw it (null: all). `laid`: the scene lies so on the picture (picture.h View::laid), and is no
/// frame of its own. Refused names what isn't drawn.
FlatFrame draw_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame,
                    const eval::Shutter& shutter, int width, int height, double tolerance_codes = 0.25,
                    const std::uint8_t* only = nullptr, int threads = 0, const std::array<double, 6>* laid = nullptr);

/// How a view's shutter is open: as the frame's is that shows it.
struct Open {
  eval::Shutter shutter{};
  std::vector<std::int64_t> since;  // or, where there are any, at these instants after a frame's start
  bool operator==(const Open&) const = default;
};
/// Who draws a view whose scene is not flat, which this library, lying below, can't: false where the scene is flat after all. A program
/// that has one says so once. `only`: the pixels that are asked for.
using ViewsDrawn = std::function<bool(const View& view, const Open& open, int width, int height, double tolerance_codes, const std::uint8_t* only, int threads, FlatFrame& out)>;
void views_drawn_by(ViewsDrawn draws);
/// Draws what is seen in the views of some pictures, each a frame of its scene (the definition page, "Paints"). `only`: the pixels
/// that will be asked for.
void show_views(std::span<Picture> pictures, const Open& open, double tolerance_codes, const std::uint8_t* only, int threads);

/// The same over given instants (Flicks), each of equal weight: the mean of their pictures as light.
FlatFrame draw_flat(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::span<const std::int64_t> times,
                    int width, int height, double tolerance_codes = 0.25, const std::uint8_t* only = nullptr, int threads = 0, const std::array<double, 6>* laid = nullptr);

/// What a finish asks of the frame that it is laid on (docs/doperpowers/specs/2026-12-26-c4-finish.md, 1 to 3).
struct UnderFinish {
  double exposure = 1;  // E, what all light is multiplied by
  /// Each makes four numbers of h, what is seen at one place and moment, E in it. Their means over the shutter are asked for, by
  /// `cells` by `cells` parts of each pixel.
  std::vector<std::function<std::array<double, 4>(const std::array<double, 3>& h)>> gives;
  std::vector<double> from;  // by `gives`, if anything: all four are 0 where no channel of h is above this
  int cells = 1;
};
struct BeforeFinish {
  int width = 0, height = 0;
  std::vector<double> light, error;  // three a pixel: the picture as light over sRGB's primaries, E in it, held to nothing; and how far off, as light. NaN and 0 where not asked for
  struct Means {
    std::vector<double> mean, change;  // four a pixel: over it, and what the last halving of chords and integrals changed
    std::vector<double> off;           // the same without its sign, instant by instant: how far the mean may be off
    std::vector<float> parts;          // of each part of a pixel, row by row, four: its share, so that they sum to the mean
  };
  std::vector<Means> given;  // by `gives`
  /// What is fixed to the frame and lies over the finished picture, at each instant of equal weight; one where all are alike, none
  /// where there is nothing. Four a pixel, premultiplied and encoded, and errors in codes.
  struct Fixed {
    std::vector<double> rgba;
    std::vector<float> error;
  };
  std::vector<Fixed> fixed;
  int instants = 1, layers = 0, traced = 0;  // as FlatFrame has them
  double traced_departure = 0;
  double half_tan = 0.2;  // by which glare has its angles: with layers in the world their camera's own
};
/// The instant whose numbers the finish of a frame without 3D has: its opening, and with a layer in the world the middle of its shutter.
std::int64_t finish_time(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame, const eval::Shutter& shutter);
/// The same frame for a finish, over the shutter or over given instants. At a place and moment the light of layers in the world is the mean over the
/// lens there, before anything is made of it.
BeforeFinish draw_before_finish(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::int64_t frame, const eval::Shutter& shutter, int width, int height,
                                const UnderFinish& finish, double tolerance_codes = 0.25, const std::uint8_t* only = nullptr, int threads = 0);
BeforeFinish draw_before_finish(const ir::Container& package, const eval::SceneEvaluator& evaluator, std::span<const std::int64_t> times, int width, int height,
                                const UnderFinish& finish, double tolerance_codes = 0.25, const std::uint8_t* only = nullptr, int threads = 0);

}  // namespace palladion::reference
