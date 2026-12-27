// A frame drawn until it states a small enough error for each pixel.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "finish.h"
#include "look.h"
#include "world.h"

namespace palladion::reference::scene {

/// The independent parts a pixel's points fall into, from whose spread its error is taken.
inline constexpr int kBatches = 16;

/// 2D over the view at one instant, as root I4 lays it: sRGB-encoded, premultiplied.
class Over {
 public:
  virtual ~Over() = default;
  /// The mean over a pixel's square of the exact composite, and its bound in codes. Where its alpha is 1 it is so at
  /// every point.
  virtual Paint mean(int x, int y) const = 0;
  virtual double error(int x, int y) const = 0;
  /// The composite at a point of the picture, in pixels; where none is given it is taken to be even over a pixel.
  virtual Paint at(double x, double y) const { return mean(int(std::floor(x)), int(std::floor(y))); }
  /// The alpha at a point of the picture, in pixels.
  virtual double alpha(double x, double y) const = 0;
  /// Whether `other`, of another instant, has the same mean in a pixel.
  virtual bool same(const Over& other, int x, int y) const {
    const Paint a = mean(x, y), b = other.mean(x, y);
    return &other == this || (a.color == b.color && a.alpha == b.alpha);
  }
};

/// `n` places in a pixel's square, y down: Vulkan's standard sample locations for 4 (a rotated grid), 8 and 16, and
/// Hammersley's points for 64. Throws for another number.
std::vector<Pair> sample_places(int n);

/// Where the look is applied (root I4).
enum class LookAt : std::uint8_t {
  Place,  // to the mean light of each place in the pixel, over the shutter, the lens and the light: the pixel is the mean of these
  Pixel,  // to the mean light of the pixel, as engines did up to the 50th
};

/// What a frame's finish needs of its points (Unfinished).
struct Glows {
  Finish finish;
  Look own, bright, bare;  // the look with the finish's exposure, the same for a screen of 100 times white, and light as it is
  double peak = 1;         // the brightest that `own` shows
  Primaries light = Primaries::Srgb;  // of what the looks are given
};

struct Ask {
  LookAt look_at = LookAt::Place;
  int width = 0, height = 0;
  std::uint64_t seed = 1;
  double tolerance = 0.25;          // the standard error sought, in codes
  std::uint32_t least = 64;         // points of a batch, at least and at most: powers of two
  std::uint32_t most = 16384;
  std::uint32_t least_open = 512;   // and of a view through an open lens so many: a light may come through a small part of it
  std::uint32_t times = 1;          // as many points as were found to be needed, times this; at each place its root's times as many
  std::vector<std::uint8_t> only;   // one for each pixel, or empty: the pixels to draw where not all
  std::vector<Pair> places;         // the pixel is the mean of these places, not of its whole square: a power of two of them
  int threads = 1;
  std::size_t room = std::size_t(1) << 30;  // bytes for the sums of pixels that need many points; changes no picture
  std::shared_ptr<const Glows> glows;  // its `own` is then the look asked for: Picture::unfinished
  bool covered = false;             // the radiance also of pixels that `over` covers whole
  std::vector<const Look*> also;    // the same points seen through these looks too: Picture::others
  std::vector<const Over*> over;    // what lies over the view at each instant (one may serve several), or empty
};

struct Picture {
  int width = 0, height = 0;
  std::shared_ptr<Unfinished> unfinished;  // of Ask::glows; the errors are then judged as the finish shows them, with its exposure
  std::vector<Picture> others;           // of Ask::also, in its order: what a look has a part in, down to look_bias_most
  std::vector<float> value;              // RGB, sRGB-encoded, 0 to 1; NaN where not asked for
  // RGB, the standard error of each in codes, and with it what the look of noisy means may leave and what no point met beside
  // an overlay. A light that comes by less of a pixel's points than about 3 of them may be missing from it.
  std::vector<float> error;
  std::vector<float> by_pixel, by_pixel_error;  // of LookAt::Place: from the same points the same as LookAt::Pixel has it
  double look_bias = 0, look_bias_most = 0;     // what the look of noisy means may leave, in codes: the mean over the pixels, and the most
  std::vector<std::uint32_t> samples;    // points of each pixel, all batches together
  std::vector<float> radiance;           // RGB, the pixel's mean scene-referred light before exposure and look
  std::vector<float> radiance_error;     // its standard error, absolute
  std::uint64_t rays = 0;
  double seconds = 0;
};

/// For a run that looks for faults and at no figures (tests/sparing_main.cpp): not 0, no batch of a pixel has more points than so many, a power
/// of two, whatever is asked.
inline std::uint32_t sparing = 0;

/// The mean over `instants`, evenly weighted. A run of them over which a pixel's overlay stays the same is one class, whose
/// light is averaged and tone-mapped once (root I4); without an overlay that is all of them.
Picture draw(std::span<const std::unique_ptr<const Stage>> instants, const Look& look, const Ask& ask);
Picture draw(const Stage& stage, const Look& look, const Ask& ask);

}  // namespace palladion::reference::scene
