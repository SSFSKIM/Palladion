// The mirrored part of a surface: GGX with the height-correlated Smith term, and what of an even light it sends back.
#pragma once
#include <vector>

#include "sample.h"
#include "vec.h"

namespace palladion::reference::scene {

/// The light definition's `n·v` counts as this where it is less.
inline constexpr double kLeastFacing = 1e-4;

class Widths;
class DrawnOut;

/// Of one width `alpha`, in the frame whose z is the shading normal; or of two, along that frame's x and its y.
class Lobe {
 public:
  /// `rings` by `sectors` points integrate what an even light sends back, at `places` slants of the viewer.
  explicit Lobe(double roughness, int places = 385, int rings = 256, int sectors = 384);
  /// One among `widths`, which outlives it, from whose tables it takes what is sent back.
  Lobe(double roughness, const Widths& widths);
  /// Drawn out along x: `anisotropy` over 0, up to 1. One among `all`, which outlives it, from whose tables it takes what is
  /// sent back.
  static Lobe drawn(double roughness, double anisotropy, const DrawnOut* all = nullptr);
  double alpha() const { return alpha_; }
  double alpha_along() const { return along_; }

  /// D V n·l for unit `v` and `l`, with `nv` in place of v.z.
  double shape(const Vec& v, double nv, const Vec& l) const;
  /// A direction by the slopes seen from `v` (Heitz 2018), v.z > 0; it may lie under the surface.
  Vec direction(const Vec& v, Pair p) const;
  double density(const Vec& v, const Vec& l) const;

  /// Of an even light of 1 with F = 1, what is sent back towards `nv`: W; and the part of it that (1 − v·h)^5 weighs.
  struct Sent {
    double all = 0, edge = 0;
  };
  Sent sent(double nv) const;
  /// Towards unit `v`, whose z counts as `nv`: a lobe that is drawn out sends otherwise to its sides.
  Sent sent(const Vec& v, double nv) const;
  /// The same by integration, not from the table.
  Sent integrate(double nv, int rings, int sectors) const;
  Sent integrate(const Vec& v, double nv, int rings, int sectors) const;

 private:
  Lobe() = default;
  double alpha_ = 0, a2_ = 0, along_ = 0;
  double roughness_ = 0, anisotropy_ = 0;
  const Widths* among_ = nullptr;
  const DrawnOut* drawn_ = nullptr;
  std::vector<Sent> table_;  // at nv = least + (1 - least) x^2, x even over [0, 1]
};

/// Lobes of every width, for a roughness that changes from point to point.
class Widths {
 public:
  explicit Widths(int threads, int widths = 97);
  Lobe::Sent sent(double roughness, double nv) const;

 private:
  std::vector<Lobe> at_;  // by roughness from where a lobe is narrowest, closer together there
};

/// What lobes that are drawn out send back, by their two widths and by the slant and the side from which they are seen.
class DrawnOut {
 public:
  /// Of one lobe, or of every one, where an image gives a roughness or a share of the drawing out from point to point.
  DrawnOut(double roughness, double anisotropy, int threads) : DrawnOut({roughness}, {anisotropy}, 97, 21, 160, 320, threads) {}
  explicit DrawnOut(int threads);
  Lobe::Sent sent(double roughness, double anisotropy, const Vec& v, double nv) const;

 private:
  DrawnOut(std::vector<double> roughness, std::vector<double> anisotropy, int slants, int sides, int rings, int sectors, int threads);
  std::size_t widths_, shares_, slants_, sides_;
  std::vector<Lobe::Sent> at_;  // by roughness, anisotropy, slant and side
};

/// The layer of fibres that a cloth has over it: a cosine lobe moved by a matrix (Zeltner, Burley and Chiang 2022), by the
/// closed forms that the light definition gives. Towards one viewer, in the frame whose z is the shading normal.
class Cloth {
 public:
  /// `v` unit, its z held to 0 to 1; roughness held to 0.01 to 1.
  Cloth(double roughness, const Vec& v);
  /// Of an even light of 1, what a white layer sends back.
  double sent() const { return sent_; }
  /// How what it sends back comes from the directions: its integral over the half sphere is 1. And a direction chosen so.
  double density(const Vec& l) const;
  Vec direction(Pair p) const;

 private:
  double sent_, a_, b_;
  double x_, y_;  // the way of `v` along the surface, unit
};

/// A thread (Chiang, Bitterli, Tappan and Burley 2016, as pbrt-v4's HairBxDF has it) seen from one direction at one place across
/// it, in the frame whose x runs along it to its tip and whose z is the surface's normal. It takes light from all round.
class Hair {
 public:
  struct Made {
    Vec color;             // over light's primaries, as it was written: held to its range here
    double roughness = 0;  // along the thread and about it
    double tilt = 0;       // of its scales, radians
    double specular = 1;   // times what its outside mirrors
  };
  Hair(const Made& made, const Vec& v);
  /// f |cos| of what its outside throws back, and of what went into it and comes out.
  Vec outside(const Vec& l) const { return shares_[0] * (along(0, l) * about(0, l)); }
  Vec inside(const Vec& l) const;
  /// The shares of an even white light that the two send back, the mean over the channels.
  double outside_share() const { return chance_[0]; }
  double inside_share() const { return chance_[1] + chance_[2] + chance_[3]; }
  Vec toward_outside(Pair p) const { return toward(0, p); }
  Vec toward_inside(Pair p) const;
  double density_outside(const Vec& l) const { return along(0, l) * about(0, l); }
  double density_inside(const Vec& l) const;
  /// How much of a white light it sends back, by channel, over 0 to 3 passes: A_p.
  const Vec& share(int p) const { return shares_[p]; }

 private:
  double along(int p, const Vec& l) const;  // M_p
  double about(int p, const Vec& l) const;  // N_p
  Vec toward(int p, Pair pair) const;
  Vec shares_[4];
  double chance_[4];
  double sin_[4], cos_[4];  // of the viewer's angle, leant for each of the passes
  double wide_[4];          // v_p
  double round_, trim_;     // s, and what of a logistic lies within a turn
  double from_[3];          // the angle about the thread at which each of the passes is brightest
};

/// e^-x I0(x), x from 0.
double bessel_i0e(double x);

}  // namespace palladion::reference::scene
