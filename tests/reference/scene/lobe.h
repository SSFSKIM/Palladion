// The mirrored part of a surface: GGX with the height-correlated Smith term, and what of an even light it sends back.
#pragma once
#include <vector>

#include "sample.h"
#include "vec.h"

namespace palladion::reference::scene {

/// The light definition's `n·v` counts as this where it is less.
inline constexpr double kLeastFacing = 1e-4;

/// Of one width `alpha`, in the frame whose z is the shading normal.
class Lobe {
 public:
  /// `rings` by `sectors` points integrate what an even light sends back, at `places` slants of the viewer.
  explicit Lobe(double roughness, int places = 385, int rings = 256, int sectors = 384);
  double alpha() const { return alpha_; }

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
  /// The same by integration, not from the table.
  Sent integrate(double nv, int rings, int sectors) const;

 private:
  double alpha_, a2_;
  std::vector<Sent> table_;  // at nv = least + (1 - least) x^2, x even over [0, 1]
};

}  // namespace palladion::reference::scene
