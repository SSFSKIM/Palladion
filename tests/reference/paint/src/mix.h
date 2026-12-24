// How the area renderer takes a paint's colour at a point and mixes draws and groups there.
#pragma once
#include <span>
#include <vector>

#include "palladion/reference/picture.h"
#include "soft.h"

namespace palladion::reference::mix {

/// A draw's paint made ready: premultiplied encoded colour at a point, the draw's alpha in it.
class Shader {
 public:
  explicit Shader(const Draw& draw);
  bool constant() const { return constant_; }
  /// `level`: how finely a blurred picture is made.
  Rgba at(double x, double y, int level) const;

  /// Curves of the rectangle from `lo` to `hi` along which the colour jumps or bends: lines
  /// a x + b y = c, and circles. More of them than there are does no harm.
  struct Line {
    double a, b, c;
  };
  struct Circle {
    P2 centre;  // in the gradient's coordinates
    double radius;
  };
  /// Returns how many periods of a repeated gradient cross it, where they are too many to name, or how many tenfold sigmas
  /// of a blur, where it is wider than two; else 0. A fifth of one hides nothing from a few points.
  double seams(P2 lo, P2 hi, std::vector<Line>& lines, std::vector<Circle>& circles) const;
  /// The gradient's coordinates to pixels (of a Radial with a seam).
  P2 to_pixels(P2 g) const;

 private:
  bool coordinate(double x, double y, double& t) const;
  Rgba color(double t) const;
  bool places(double lo, double hi, std::vector<double>& out) const;

  const Draw* draw_;
  bool constant_ = true;
  Rgba solid_;
  std::shared_ptr<const soft::Field> field_;          // a Soft's
  double ax_ = 0, ay_ = 0, a0_ = 0;                   // a Linear's coordinate: ax x + ay y + a0
  std::vector<std::array<double, 4>> mixed_;          // the stops' colours in the space they mix in
};

/// The composite of `covering` (indices into picture.draws, ascending) at a point.
class Mixer {
 public:
  Mixer(const Picture& picture, const std::vector<Shader>& shaders) : picture_(picture), shaders_(shaders) {}
  Rgba operator()(std::span<const std::uint32_t> covering, double x, double y, bool on_background, int level);

 private:
  struct Open {
    std::uint32_t group;
    Rgba sum;
    double mask;
  };
  void close();
  const Picture& picture_;
  const std::vector<Shader>& shaders_;
  std::vector<Open> open_;
  std::vector<std::uint32_t> chain_;
};

}  // namespace palladion::reference::mix
