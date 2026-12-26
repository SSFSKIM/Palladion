// Light as a paint (picture.h): a Field, which mixes pictures of distances, and a Form, whose heights give the normals that
// its lights fall on. At points, but for the image beside them.
#pragma once
#include <functional>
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
  P2 stroke;                        // that middle, in the form's space, and its height, where shadows ask for them
  double stroke_height = 0;
  Rgba base;                        // of the paint under its lights: its colour, or
  double base_grain = 0.5;          // the grain that it takes itself
};

class Reader {
 public:
  explicit Reader(const Paint& paint);
  /// Premultiplied and encoded, at a point of the drawing's coordinates now. `base`: what a Form's paints there.
  Rgba at(P2 p, const Beside& beside, const Rgba* base = nullptr) const;
  /// Whether each point reads the image's own pixel that it lies in: then nothing of it is read once for the frame's.
  bool torn() const { return paint_.form && paint_.form->torn > 0; }
  /// The image at a point of them; for the frame's pixel with its centre at (x, y), `m` leading from there to them.
  Beside beside(P2 p) const;
  Beside of_pixel(double x, double y, const std::array<double, 6>& m, int level) const;
  bool known(P2 centre, const std::array<double, 6>& m) const;
  /// As Shader::seams has it, of a box from which `m` leads to them: 0 where the colour goes evenly.
  /// Into `chords` go the curves on which a light passes a stop, in the box's coordinates, the nearer the higher `level`.
  /// `beside`: what all of the box's points take; null where each reads the image by itself. Of a torn one the lines between
  /// the image's pixels, a x + b y = c, go into `lines` on a net, and else are left to who asks.
  double detail(P2 low, P2 high, const std::array<double, 6>& m, int level, const Beside* beside, std::vector<std::pair<P2, P2>>& chords,
                std::vector<std::array<double, 3>>& lines) const;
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
    double place, strength, rim, shadow = 0;  // and what is taken of it,
    double turn = 0;                          // which goes over between 0 and 1 of this where its borders are torn
  };
  // A caster's capsule where it is round (package.fbs FormPaint): `across` leads there from the form's space, a height h is
  // (h - rise) / flat, and a length of there is one of the form's by the scale of the caster's place.
  struct Round {
    std::array<double, 6> across;
    double rise, flat, alpha;
    std::array<double, 3> a, b;
    double ra, rb;
  };
  // What makes the shadow of one of a capsule's three balls, each held between 0 and 1: how deep within its edge the way to the
  // lamp passes, how far on that way, how near, how large the ball is, and how far it stands from a lamp that isn't far.
  struct Ball {
    double in, on, near, wide, off;
    double nearer = 0;           // by how much `near` may be more where the way goes through its middle
    double depth = 0, edge = 1;  // `in` as lengths: how deep in the ball the way passes, and how wide its edge is there
    double shadow() const;
  };
  struct States {
    std::vector<State> lights;
    std::vector<Ball> balls;  // by lamp that is shaded, by capsule, three of each
  };
  void balls(const std::array<double, 3>& p, const Paint::Form::Light& light, std::vector<Ball>& out) const;
  std::uint32_t triangle(P2 p) const { return net_ ? net_->triangle(p) : 0; }
  P2 rest(std::uint32_t k, P2 p) const { return net_ ? net_->rest(k, p) : p; }
  Where where(std::uint32_t k, P2 now, P2 rest) const;
  Height height(const Where& w) const;
  std::array<double, 3> normal(const Where& w) const;
  P2 way_of(const Rgba& image) const;  // at rest, to the middle of the stroke
  Beside from(const Rgba& image, std::uint32_t k, P2 p) const;
  std::array<double, 6> to_image(P2 p, const std::array<double, 6>& m) const;
  void outline_small(P2 low, P2 high, const std::array<double, 6>& m, int level, std::vector<std::pair<P2, P2>>& chords, double& many) const;
  double field(P2 p, const Beside& beside) const;
  void states(P2 p, const Beside& beside, States& out) const;
  // Where the lights and the shadows bend in a box, as `look` has them at a point of the drawing.
  double bends(P2 low, P2 high, const std::array<double, 6>& m, int level, const std::function<void(P2, States&)>& look, std::vector<std::pair<P2, P2>>& chords) const;
  double bends_by_stroke(P2 low, P2 high, const std::array<double, 6>& m, int level, std::vector<std::pair<P2, P2>>& chords, std::vector<std::array<double, 3>>& lines) const;

  const Paint& paint_;
  const Paint::Form::Piece* plane_ = nullptr;  // in place of heights
  std::optional<NetReader> net_;
  double share_ = 0;                   // of the strokes' middles
  std::array<double, 6> back_{};       // from the paint's space to the drawing's
  std::vector<mix::Ramp> ramps_;       // a Field's one, or by light
  std::vector<std::vector<double>> bends_;  // the places of its stops
  std::vector<Round> rounds_;
  std::vector<std::size_t> shaded_;         // lights whose lamps are shaded, one of each lamp,
  std::vector<std::ptrdiff_t> shades_;      // and by light which of these is its own, or -1
};

}  // namespace palladion::reference::lit
