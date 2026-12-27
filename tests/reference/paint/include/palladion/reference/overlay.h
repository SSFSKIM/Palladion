// A picture (picture.h) drawn by exact area. A pixel's square is cut into trapezoids by every edge of
// every region in it; over a trapezoid the same regions cover every point, so the composite there is one
// colour, or the integral of one smooth function where a paint varies. Groups, clips and masks are
// functions of which regions cover a point, so they need no pictures of their own.
//
// What is not exact is the chords that stand for curves, and those integrals. Both come from a level:
// each level halves the chords' length and tightens the integrals. A pixel is drawn at two levels, its
// value is the finer one's and its error their largest difference, in codes of the 8-bit picture; where
// that is over the tolerance the next level is drawn.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "palladion/reference/picture.h"

namespace palladion::reference {

struct OverlayOptions {
  double tolerance_codes = 0.25;
  int max_level = 6;
  int threads = 0;  // 0: a quarter of the hardware's. The result never depends on it
};

struct OverlayImage {
  int width = 0, height = 0;
  std::vector<double> rgba;   // four a pixel: the mean over its square, premultiplied and encoded
  std::vector<float> error;   // four a pixel, in codes
  std::vector<float> of_views;  // the part of it that comes from its views' own errors, one a pixel; empty without a view
  std::vector<std::uint8_t> level;  // the one its value is of
};

/// Four numbers that each place of a picture gives by its colour, whose means they are: of what a finish spreads (flat_frame.h).
struct Given {
  std::vector<double> mean, change;  // four a pixel: the mean over it, and by how much the last halving of chords and integrals changed that
  std::vector<float> parts;          // of each of `cells` by `cells` parts of a pixel, row by row, four: what it has of the mean, so that they sum to it
};

/// What a picture is drawn on: nothing (an overlay over 3D), or the picture's own background, which is
/// then its lowest drawing.
enum class Ground : std::uint8_t { Nothing, Background };

class Overlay {
 public:
  explicit Overlay(Picture picture, OverlayOptions options = {});
  Overlay(Overlay&&) noexcept;
  Overlay& operator=(Overlay&&) noexcept;
  ~Overlay();

  const Picture& picture() const;

  /// The whole frame, or the pixels that `only` names (a byte each, not zero); the others are left at zero.
  OverlayImage draw(Ground ground, const std::uint8_t* only = nullptr) const;

  /// What `gives` makes of the colour at each place, on the picture's background. `enough`: of each pixel, how large a last change is
  /// small enough.
  Given give(const std::function<Rgba(const Rgba&)>& gives, int cells, const std::vector<double>& enough, const std::uint8_t* only = nullptr) const;

  /// The composite at a point of the frame on nothing, and its alpha alone; nothing outside the frame.
  /// Thread-safe, and quick after the first call, which finds every pixel's edges. A curve is met as the chords of the finest level that `draw` uses at first (within
  /// 0.0005 pixel of it).
  Rgba at(double x, double y) const;
  double alpha(double x, double y) const { return at(x, y).a; }

  /// Whether no draw reaches pixel (x, y): the overlay is nothing all over it.
  bool nothing(int x, int y) const;

 struct Impl;  // the renderer's own

 private:
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::reference
