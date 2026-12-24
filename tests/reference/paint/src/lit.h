// Light as a paint (picture.h): a Field, which mixes pictures of distances, and a Form, whose heights give the normals that
// its lights fall on. At points, but for the image beside them.
#pragma once
#include <memory>
#include <optional>
#include <vector>

#include "net.h"
#include "palladion/reference/picture.h"
#include "ramp.h"

namespace palladion::reference::lit {

/// What the image beside the numbers gives a point, or all of a frame's pixel.
struct Beside {
  double grain = 0.5;               // a Field's mean of three colours, a Form's blue
  std::array<double, 3> middle{};   // a Form's: the stroke's share of its middle's normal
  Rgba base;                        // of the paint under its lights: its colour, or
  double base_grain = 0.5;          // the grain that it takes itself
};

class Reader {
 public:
  explicit Reader(const Paint& paint);
  /// Premultiplied and encoded, at a point of the drawing's coordinates now. `base`: what a Form's paints there.
  Rgba at(P2 p, const Beside& beside, const Rgba* base = nullptr) const;
  /// The image at a point of them; for the frame's pixel with its centre at (x, y), `m` leading from there to them.
  Beside beside(P2 p) const;
  Beside of_pixel(double x, double y, const std::array<double, 6>& m, int level) const;
  bool known(P2 centre, const std::array<double, 6>& m) const;
  /// As Shader::seams has it, of a box from which `m` leads to them: 0 where the colour goes evenly.
  /// Into `chords` go the curves on which a light passes a stop, in the box's coordinates, the nearer the higher `level`.
  /// `beside`: what all of the box's points take; null where each reads the image by itself.
  double detail(P2 low, P2 high, const std::array<double, 6>& m, int level, const Beside* beside, std::vector<std::pair<P2, P2>>& chords) const;
  const NetReader* net() const { return net_ ? &*net_ : nullptr; }

 private:
  struct Where {  // a point of the form's space, where it was at rest, and what a way becomes on its way there
    P2 now, rest;
    std::array<double, 4> turn{1, 0, 0, 1};
  };
  struct Height {
    double h = 0;
    P2 slope;
  };
  // How a light stands at a point: its place among its stops, and the two that are held between 0 and 1 to make its share.
  struct State {
    double place, strength, rim;
  };
  std::uint32_t triangle(P2 p) const { return net_ ? net_->triangle(p) : 0; }
  P2 rest(std::uint32_t k, P2 p) const { return net_ ? net_->rest(k, p) : p; }
  Where where(std::uint32_t k, P2 now, P2 rest) const;
  Height height(const Where& w) const;
  std::array<double, 3> normal(const Where& w) const;
  Beside from(const Rgba& image, std::uint32_t k, P2 p) const;
  std::array<double, 6> to_image(P2 p, const std::array<double, 6>& m) const;
  void outline_small(P2 low, P2 high, const std::array<double, 6>& m, int level, std::vector<std::pair<P2, P2>>& chords, double& many) const;
  double field(P2 p, const Beside& beside) const;
  void states(P2 p, const Beside& beside, std::vector<State>& out) const;

  const Paint& paint_;
  std::optional<NetReader> net_;
  std::array<double, 6> back_{};       // from the paint's space to the drawing's
  std::vector<mix::Ramp> ramps_;       // a Field's one, or by light
  std::vector<std::vector<double>> bends_;  // the places of its stops
};

}  // namespace palladion::reference::lit
