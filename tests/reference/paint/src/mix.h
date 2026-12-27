// How the area renderer takes a paint's colour at a point and mixes draws and groups there.
#pragma once
#include <span>
#include <vector>

#include "palladion/reference/picture.h"
#include "edge.h"
#include "homography.h"
#include "image.h"
#include "lit.h"
#include "net.h"
#include "ramp.h"
#include "soft.h"
#include "streak.h"

namespace palladion::reference::mix {

/// A draw's paint made ready: premultiplied encoded colour at a point, the draw's alpha in it.
class Shader {
 public:
  /// `near`: how far a chord of its soft edge may lie from the curve at level 0. `like`: of the same paint elsewhere, whose
  /// blurred picture and edge it takes over.
  /// `back`: of one that a tilt lays down (picture.h), from the picture to the coordinates that its paint is said in. `at`,
  /// `nothing`, `edged` and the seams are asked in those; what is read by the pixel, by the picture's own.
  explicit Shader(const Draw& draw, double near, const Shader* like = nullptr, const Nine* back = nullptr);
  P2 own(P2 p) const { return back_ ? on(*back_, p) : p; }
  bool constant() const { return constant_ && !edge_; }
  /// `level`: how finely a blurred picture is made, or the mean of an image.
  Rgba at(double x, double y, int level) const;
  /// Whether it is seen that it paints nothing in the rectangle from `lo` to `hi`.
  bool nothing(P2 lo, P2 hi) const;
  /// Whether all of a frame's pixel has one colour, that at its centre, but for a soft edge, which `edged` puts to it.
  bool by_pixel() const { return view() || (draw_->paint.kind == Paint::Kind::Image && !draw_->paint.pixelated && !draw_->paint.pointwise); }
  bool view() const { return draw_->paint.kind == Paint::Kind::View; }
  bool known(P2 centre) const;  // that colour
  Rgba of_pixel(double i, double j, int level) const;
  bool has_edge() const { return edge_ != nullptr; }
  Rgba edged(Rgba v, double x, double y, int level) const;
  /// Whether what it paints at the points of a frame's pixel takes something that is read once for all of it: a Field's
  /// grain, a Form's strokes, a smoothed image under its lights.
  bool has_beside() const;
  lit::Beside beside(double i, double j, int level) const;
  Rgba at(double x, double y, const lit::Beside& beside, int level) const;
  /// Of an image whose pixels are squares, as those of strokes that tear a Form's borders are, the lines between them: a x + b y + c is `first`, one more, and so on to
  /// `last`, within its ends. They are not among the seams.
  struct Lines {
    double a, b, c, first, last;
  };
  bool squares() const { return (image_ && draw_->paint.pixelated) || (lit_ && lit_->torn() && !lit_->net()); }  // not on a net: there they are seams
  bool lit() const { return lit_ != nullptr; }  // a Field or a Form
  /// Whether, where its seams come back with detail, it is of cells in each of which more is to be found by many points alone.
  bool torn() const { return lit_ && lit_->torn(); }
  /// Whether it is code, of which nobody knows where it jumps: many points alone find that, others at each level.
  bool code() const { return draw_->paint.kind == Paint::Kind::Code; }
  bool even_squares() const { return image_ != nullptr; }  // each has one colour, but for a soft edge
  std::array<Lines, 2> between_squares() const;

  /// Curves of the rectangle from `lo` to `hi` along which the colour jumps or bends: lines
  /// a x + b y = c, circles, and chords of others, from point to point, nearer to them at each level. More of them than there are does no harm.
  struct Line {
    double a, b, c;
  };
  struct Circle {
    P2 centre;  // in the gradient's coordinates
    double radius;
    const Shader* of;
  };
  /// `beside`: what is read once for all of the rectangle, if anything is. `painted`: the level at which its points are asked for next.
  /// Returns how much detail crosses it that isn't named, in units of which a fifth hides nothing from a few points:
  /// periods of a repeated gradient, ten sigmas of a blur, two and a half pixels of a smoothed image; 0 where there is so
  /// little that a few points see it.
  double seams(P2 lo, P2 hi, int level, int painted, std::vector<Line>& lines, std::vector<Circle>& circles, std::vector<std::pair<P2, P2>>& chords, const lit::Beside* beside = nullptr) const;
  /// The same of its soft edge alone.
  double edge_seams(P2 lo, P2 hi, int painted, std::vector<std::pair<P2, P2>>& chords) const;
  /// The gradient's coordinates to pixels (of a Radial with a seam).
  P2 to_pixels(P2 g) const;

 private:
  struct Bent;
  struct Base;
  double paint_seams(P2 lo, P2 hi, int level, std::vector<Line>& lines, std::vector<Circle>& circles, std::vector<std::pair<P2, P2>>& chords, const lit::Beside* beside) const;
  double seams_on_net(P2 lo, P2 hi, int level, std::vector<Line>& lines, std::vector<Circle>& circles, std::vector<std::pair<P2, P2>>& chords) const;
  double gradient_seams(P2 lo, P2 hi, std::vector<Line>& lines, std::vector<Circle>& circles) const;
  double grain_seams(P2 lo, P2 hi, int level, std::vector<std::pair<P2, P2>>& chords) const;
  Rgba fill(double x, double y, int level) const;  // without the edge
  Rgba lit(double x, double y, const lit::Beside& beside, bool pixels, int level) const;
  // Of a paint of squares, the lines between them in a box; of more than there may be the result is as seams'.
  double square_seams(P2 lo, P2 hi, std::vector<Line>& lines) const;
  Line line_through(P2 p, P2 q) const;  // of the paint's coordinates
  bool coordinate(double x, double y, double& t) const;
  double spread(double t) const;
  Ramp::Color grained(double x, double y, double t) const;  // t after its spread
  Rgba color(double x, double y, double t) const;
  bool places(double lo, double hi, std::vector<double>& out) const;
  Rgba painted(Rgba v) const;
  std::pair<P2, P2> box_in_paint(P2 low, P2 high) const;  // its middle and half its size
  P2 in_paint(double x, double y) const {
    const auto& m = to_own_;
    return {m[0] * x + m[2] * y + m[4], m[1] * x + m[3] * y + m[5]};
  }

  Rgba of_pixel(const std::array<double, 6>& next, P2 centre, int level) const;
  bool known(const std::array<double, 6>& next, P2 centre) const;
  lit::Beside beside(const std::array<double, 6>& next, P2 centre, int level) const;
  // From the picture's coordinates to its own, about a pixel's centre.
  std::array<double, 6> next(P2 centre) const { return back_ ? next_to(*back_, centre) : std::array<double, 6>{1, 0, 0, 1, 0, 0}; }

  const Draw* draw_;
  std::optional<Nine> back_;
  bool constant_ = true;
  std::array<double, 6> to_own_;                      // to the paint's coordinates, or a net's, a Field's or a Form's drawing's
  bool grained_ = false;                              // a gradient's ways are broken up by its image,
  std::array<double, 6> to_grain_{};                  // to which this leads
  std::shared_ptr<const image::Light> light_;
  Rgba solid_;
  std::shared_ptr<const soft::Field> field_;          // a Soft's,
  std::shared_ptr<const soft::Streak> streak_;        // or that of one which is spread along one axis alone
  std::shared_ptr<const image::Reader> image_;        // an Image's
  std::shared_ptr<const Bent> bent_;                  // of one on a net, and then nothing else of it: a shader for each triangle
  double ax_ = 0, ay_ = 0, a0_ = 0;                   // a Linear's coordinate: ax x + ay y + a0
  std::shared_ptr<const Ramp> ramp_;                  // and a Radial's: the stops' colours
  std::shared_ptr<const lit::Reader> lit_;            // a Field's and a Form's
  std::shared_ptr<const Base> base_;                  // what a Form's lights lie on
  std::shared_ptr<const edge::Reader> edge_;          // of a fill that ends softly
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
    lit::Beside beside;
  };
  std::vector<Read> read_;  // the last of each draw that reads by the pixel
  std::vector<Open> open_;
  std::vector<std::uint32_t> chain_;
};

}  // namespace palladion::reference::mix
