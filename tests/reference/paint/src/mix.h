// How the area renderer takes a paint's colour at a point and mixes draws and groups there.
#pragma once
#include <span>
#include <vector>

#include "palladion/reference/picture.h"

namespace palladion::reference::mix {

/// A draw's paint made ready: premultiplied encoded colour at a point, the draw's alpha in it.
class Shader {
 public:
  explicit Shader(const Draw& draw);
  bool constant() const { return constant_; }
  Rgba at(double x, double y) const;

  /// Curves of the pixel square [i, i+1) x [j, j+1) along which the colour jumps or bends: lines
  /// a x + b y = c, and circles. More of them than there are does no harm.
  struct Line {
    double a, b, c;
  };
  struct Circle {
    P2 centre;  // in the gradient's coordinates
    double radius;
  };
  void seams(int i, int j, std::vector<Line>& lines, std::vector<Circle>& circles) const;
  /// The gradient's coordinates to pixels (of a Radial with a seam).
  P2 to_pixels(P2 g) const;

 private:
  bool coordinate(double x, double y, double& t) const;
  Rgba color(double t) const;
  void places(double lo, double hi, std::vector<double>& out) const;

  const Draw* draw_;
  bool constant_ = true;
  Rgba solid_;
  double ax_ = 0, ay_ = 0, a0_ = 0;                   // a Linear's coordinate: ax x + ay y + a0
  std::vector<std::array<double, 4>> mixed_;          // the stops' colours in the space they mix in
};

/// The composite of `covering` (indices into picture.draws, ascending) at a point.
class Mixer {
 public:
  Mixer(const Picture& picture, const std::vector<Shader>& shaders) : picture_(picture), shaders_(shaders) {}
  Rgba operator()(std::span<const std::uint32_t> covering, double x, double y, bool on_background);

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
