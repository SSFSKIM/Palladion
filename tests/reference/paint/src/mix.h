// How the area renderer takes a paint's colour at a point and mixes draws and groups there.
#pragma once
#include <span>
#include <vector>

#include "palladion/reference/picture.h"
#include "image.h"
#include "soft.h"

namespace palladion::reference::mix {

/// A draw's paint made ready: premultiplied encoded colour at a point, the draw's alpha in it.
class Shader {
 public:
  /// `like`: of the same paint elsewhere, whose blurred picture it takes over.
  explicit Shader(const Draw& draw, const Shader* like = nullptr);
  bool constant() const { return constant_; }
  /// `level`: how finely a blurred picture is made, or the mean of an image.
  Rgba at(double x, double y, int level) const;
  /// Whether it is seen that it paints nothing in the rectangle from `lo` to `hi`.
  bool nothing(P2 lo, P2 hi) const;
  /// Whether all of a frame's pixel has one colour, that at its centre.
  bool by_pixel() const { return image_ && !draw_->paint.pixelated && !draw_->paint.pointwise; }
  bool known() const { return image_->known(); }  // that colour
  Rgba of_pixel(double i, double j, int level) const;
  /// Of an image whose pixels are squares, the lines between them: a x + b y + c is `first`, one more, and so on to
  /// `last`, within its ends. They are not among the seams.
  struct Lines {
    double a, b, c, first, last;
  };
  bool squares() const { return image_ && draw_->paint.pixelated; }
  std::array<Lines, 2> between_squares() const;

  /// Curves of the rectangle from `lo` to `hi` along which the colour jumps or bends: lines
  /// a x + b y = c, and circles. More of them than there are does no harm.
  struct Line {
    double a, b, c;
  };
  struct Circle {
    P2 centre;  // in the gradient's coordinates
    double radius;
  };
  /// Returns how much detail crosses it that isn't named, in units of which a fifth hides nothing from a few points:
  /// periods of a repeated gradient, ten sigmas of a blur, two and a half pixels of a smoothed image; 0 where there is so
  /// little that a few points see it.
  double seams(P2 lo, P2 hi, std::vector<Line>& lines, std::vector<Circle>& circles) const;
  /// The gradient's coordinates to pixels (of a Radial with a seam).
  P2 to_pixels(P2 g) const;

 private:
  bool coordinate(double x, double y, double& t) const;
  Rgba color(double t) const;
  bool places(double lo, double hi, std::vector<double>& out) const;
  Rgba painted(Rgba v) const;
  std::pair<P2, P2> box_in_paint(P2 low, P2 high) const;  // its middle and half its size
  P2 in_paint(double x, double y) const {
    const auto& m = draw_->paint.to_gradient;
    return {m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]};
  }

  const Draw* draw_;
  bool constant_ = true;
  Rgba solid_;
  std::shared_ptr<const soft::Field> field_;          // a Soft's
  std::shared_ptr<const image::Reader> image_;        // an Image's
  double ax_ = 0, ay_ = 0, a0_ = 0;                   // a Linear's coordinate: ax x + ay y + a0
  std::vector<std::array<double, 4>> mixed_;          // the stops' colours in the space they mix in
};

/// The composite of `covering` (indices into picture.draws, ascending) at a point.
class Mixer {
 public:
  /// `pixels`: the picture's own pixels are drawn, which read images once each.
  Mixer(const Picture& picture, const std::vector<Shader>& shaders, bool pixels)
      : picture_(picture), shaders_(shaders), pixels_(pixels) {}
  Rgba operator()(std::span<const std::uint32_t> covering, double x, double y, bool on_background, int level);

 private:
  struct Open {
    std::uint32_t group;
    Rgba sum;
    double mask;
  };
  void close();
  Rgba color(std::uint32_t draw, double x, double y, int level);
  const Picture& picture_;
  const std::vector<Shader>& shaders_;
  const bool pixels_;
  struct Read {
    std::uint32_t draw;
    double i, j;
    int level;
    Rgba value;
  };
  std::vector<Read> read_;  // the last of each draw that reads by the pixel
  std::vector<Open> open_;
  std::vector<std::uint32_t> chain_;
};

}  // namespace palladion::reference::mix
