// Light and mist in the air: what they add to a line of sight and take from it, by the page that states them
// (docs/doperpowers/specs/2026-12-24-c12-densities-design.md, "Exactly").
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "tree.h"
#include "vec.h"

namespace palladion::reference::scene {

struct Density {
  enum class Kind : std::uint8_t { Ball, Halo, Haze, Cone, Shaft } kind = Kind::Ball;
  std::string name;
  Place place;
  bool covers = false;            // mist; else light
  bool display_referred = false;  // its colour is what is shown
  Vec color;
  double amount = 1;  // a light's Strength times Opacity; a mist's optical depth on the line it is stated for, a haze's for a metre
  double core = 0.1, height = 0;
  std::uint32_t node = 0;  // of the package
  /// A light that is a lamp's picture in the air, as what the lamp stands in is on surfaces: it is seen, and lights nothing.
  bool pictures = false;

  /// How much there is at a place of its own space (of a Haze with a height: at `z` metres above it).
  double much(const Vec& p) const;
  /// The sum of that along the line it is stated for.
  double stated() const;
};

/// The air along a ray, from where it starts to places ever farther along it. `all` outlives it.
class Air {
 public:
  /// `fine`: in stretches so short that it hardly matters where in one of them its light and its colour lie.
  Air(std::span<const Density> all, const Ray& ray, bool fine = false);
  /// Goes on to `at`, as distances are along the ray.
  void to(double at);

  /// A short stretch of the way: what it sends, dimmed by the mist before each place of it.
  struct Stretch {
    double from = 0, to = 0;
    Vec lit, shown;            // scene light, a scene-lit mist's among it, and written mist's colour
    double cover = 0, veil = 0;  // how much of what is behind scene-lit mist and written mist take
    Vec glare;                   // by how much the part of the written lights grows
  };
  /// All that lie between the ray's start and where it has come to.
  const std::vector<Stretch>& stretches() const { return stretches_; }
  /// What mist lets through as far as there.
  double through() const { return std::exp(-depth_); }
  /// The part of all the written lights together as far as there, each held to 1: what is behind counts by one less that.
  Vec glare() const;

 private:
  struct One {
    const Density* density;
    Vec from, along;  // in its own space; of a Haze with a height, z in metres above it
    double scale;     // from a sum over the ray's distance to a share
  };
  struct Sum {
    Stretch stretch;
    double depth = 0;
    std::vector<Vec> glares;  // by written light
  };
  /// One stretch, after mist of the depth `before`.
  Sum sum(double from, double to, double before) const;
  void halved(double from, double to, const Sum& whole, int depth);
  std::vector<One> all_;
  std::vector<double> edges_;  // where one begins, ends or bends
  std::size_t next_ = 0;
  double at_ = 0, depth_ = 0;
  int parts_ = 1;     // into so many each stretch is cut at least,
  double most_ = 1;   // so that it takes less than this of what is behind it
  std::vector<Stretch> stretches_;
  std::vector<Vec> glares_;
};

}  // namespace palladion::reference::scene
