// Clear things that bend light: glass, water, ice (the light definition, docs/doperpowers/specs/2026-12-24-3d-light-definition.md,
// "Clear things that bend light"). What a face does with a way, how much a sheet lets through, and light from lamps that such faces
// throw on what is matte. How ways go from face to face is the stage's (world.cpp).
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "sample.h"
#include "vec.h"

namespace palladion::reference::scene {

struct Shape;

/// The share that a smooth face mirrors, by a way that meets it at so much a cosine from the thinner or the denser side: Fresnel's, of
/// unpolarised light. `eta`: the index behind the face over that before it. 1 where nothing can go through.
double fresnel(double cosine, double eta);
/// `v`, unit and away from the face, bent through it about `h`, unit and on its side: unit, on the other side. Where something can go through.
Vec bent_through(const Vec& v, const Vec& h, double eta);

/// A dull face, its slopes GGX's of the width `alpha`, both of whose ways share what a single meeting with them loses. In a frame whose z is
/// the face's normal, on the side from which a way comes along -v. Densities and values are of light's flux; that light is denser by
/// eta² behind the face is whoever's asks.
class Facets {
 public:
  Facets(double alpha, double eta);
  struct Way {
    Vec to;             // unit; above the face where it is mirrored
    double weight = 0;  // the value over the density; 0 where the slopes keep it
    double kept = 0;    // that before what is lost is shared: of light that comes this way it is shared by e(-to)
  };
  Way way(const Vec& v, Pair slope, double choice) const;
  /// Of a way to `to`, on either side: how densely it is chosen; and how much goes there, f |n·to|.
  double density(const Vec& v, const Vec& to) const { return of(v, to).density; }
  double value(const Vec& v, const Vec& to) const;
  /// What one meeting sends on, of all that comes along -v: e(v).
  double sent(double cosine) const;
  double alpha() const { return alpha_; }

 private:
  struct Of {
    double density = 0, much = 0;  // much: the value before what is lost is shared
  };
  Of of(const Vec& v, const Vec& to) const;
  double smith(const Vec& w) const;  // Λ
  double slopes(const Vec& h) const;  // D
  Vec seen_slope(const Vec& v, Pair p) const;
  double alpha_, eta_;
  std::vector<double> sent_;  // by the square root of the cosine
};
/// One for each width and index, made once and kept.
const Facets& facets(double alpha, double eta);

/// A smooth sheet, two faces with the stuff between them at one place, by a way at this cosine: what it sends back and lets through of
/// each channel. `through`: what of each its stuff leaves of light that crosses it upright.
struct Sheeted {
  Vec back, through;
};
Sheeted sheeted(double cosine, double eta, const Vec& through);

/// What it takes from light for each metre, where `color` is left after `depth` of them.
Vec taken_by(const Vec& color, double depth);

/// Whether every edge of a shape has a triangle on either side, each going along it the other way; corners as near as a millionth of its size
/// are one. And what it holds, by its fronts, in its own space; over 0 where these look outwards.
bool closed(const Shape& shape);
double held_by(const Shape& shape);
/// Four times that over its area, its mean thickness.
double mean_thickness(const Shape& shape);

/// Light that lamps sent through clear faces, where it landed.
class Landed {
 public:
  struct One {
    std::array<float, 3> at, way;  // from where it came, unit
    std::array<float, 3> much;     // its flux by channel, in lumens
    std::uint32_t on = 0;          // which body, or card past those
    std::uint16_t lamp = 0, there = 0;  // which of those that fade were there for it
  };
  Landed() = default;
  Landed(std::vector<One> ones, int threads);
  std::size_t size() const { return ones_.size(); }
  /// Calls `met(const One&, double squared)` for each within `radius` of `at`.
  template <class F>
  void near(const Vec& at, double radius, F&& met) const {
    if (ones_.empty()) return;
    const double most = radius * radius;
    std::array<std::uint32_t, 64> left;
    std::size_t n = 0;
    left[n++] = 1;
    while (n) {
      const std::uint32_t k = left[--n];
      const Bounds& b = bounds_[k];
      double off = 0;
      for (int c = 0; c < 3; ++c) {
        const double d = std::max({double(b.low[std::size_t(c)]) - at[c], at[c] - double(b.high[std::size_t(c)]), 0.0});
        off += d * d;
      }
      if (!(off <= most)) continue;
      if (k < leaves_) {
        left[n++] = 2 * k, left[n++] = 2 * k + 1;
        continue;
      }
      const std::size_t first = std::size_t(k - leaves_) * kLeaf;
      for (std::size_t i = first; i < std::min(first + kLeaf, ones_.size()); ++i) {
        const Vec d = Vec{double(ones_[i].at[0]), double(ones_[i].at[1]), double(ones_[i].at[2])} - at;
        if (const double squared = dot(d, d); squared <= most) met(ones_[i], squared);
      }
    }
  }

 private:
  static constexpr std::size_t kLeaf = 16;
  struct Bounds {
    std::array<float, 3> low{INFINITY, INFINITY, INFINITY}, high{-INFINITY, -INFINITY, -INFINITY};
  };
  std::vector<One> ones_;       // along a curve that fills space, so that those that follow one another lie close
  std::vector<Bounds> bounds_;  // of a tree with two under each, the root at 1, its leaves from `leaves_` on
  std::uint32_t leaves_ = 0;
};

}  // namespace palladion::reference::scene
