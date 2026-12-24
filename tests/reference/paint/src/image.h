// An image as a paint (picture.h), at a point of it or over a frame's pixel.
#pragma once
#include <memory>
#include <vector>

#include "palladion/reference/picture.h"

namespace palladion::reference::image {

/// Premultiplied encoded, neither tinted nor faded. `p` is in the image's pixels, the first one from (0, 0) to (1, 1).
class Reader {
 public:
  explicit Reader(const Paint& paint) : Reader(*paint.image, paint.wrap, paint.pixelated, paint.to_gradient) {}
  /// `m`: from the frame's pixels to the image's.
  Reader(const Pixels& image, const std::array<Paint::Spread, 2>& wrap, bool pixelated, const std::array<double, 6>& m);
  /// The colour at a point: the pixel's it lies in, or the cubic's.
  Rgba at(P2 p) const;
  /// Of a smoothed image, what a frame's pixel with its centre at `p` takes. `level`: how finely the mean is taken.
  Rgba of_pixel(P2 p, int level) const;
  /// Whether that is worked out: not where the box is hundreds of pixels wide, whose colour at its middle it then gives.
  bool known() const;

 private:
  const Pixels& image_;
  Paint::Spread wrap_u_, wrap_v_;
  bool pixelated_;
  P2 side_;  // how wide and high the box is whose mean a frame's pixel takes; 0 where the image isn't drawn smaller
};

/// A grain's image (picture.h Paint::grain): at a point of it the mean of its three colours, read smoothed.
class Light {
 public:
  /// Of one image there is one, for all who hold it.
  static std::shared_ptr<const Light> of(const std::shared_ptr<const Pixels>& image, const std::array<Paint::Spread, 2>& wrap);
  double at(P2 p) const;

 private:
  Light(std::shared_ptr<const Pixels> image, const std::array<Paint::Spread, 2>& wrap);
  std::shared_ptr<const Pixels> image_;
  std::array<Paint::Spread, 2> wrap_;
  std::vector<double> grey_;  // its pixels' light, where all of them are grey and opaque
};

}  // namespace palladion::reference::image
