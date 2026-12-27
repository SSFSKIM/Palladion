// Light and mist in the air: what they add to a line of sight and take from it, by the page that states them
// (docs/doperpowers/specs/2026-12-24-c12-densities-design.md, "Exactly").
#pragma once
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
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
  /// A mist that states what it is made of: the share of what it takes that goes on as light, and whether that goes on
  /// forwards (Henyey and Greenstein's g). `color` is then what it sends by itself.
  Vec on;
  double forward = 0;
  bool spreads() const { return covers && largest(on) > 0; }

  /// How much there is at a place of its own space (of a Haze with a height: at `z` metres above it).
  double much(const Vec& p) const;
  /// The sum of that along the line it is stated for.
  double stated() const;
};

/// Where along a ray, before `end`, light that comes back along it was thrown last by one of the mists of `all` that spread it: how far,
/// and which; one of the places there are, each as often as it is the first that is met. `luck` gives numbers in (0, 1).
struct Thrown {
  double at;
  std::uint32_t by;
};
std::optional<Thrown> thrown(std::span<const Density> all, const Ray& ray, double end, const std::function<double()>& luck);
/// How much of each of them there is for each unit of the ray's distance, at `at`: of those that spread light.
std::vector<double> rates(std::span<const Density> all, const Ray& ray, double at);

/// The air along a ray, from where it starts to places ever farther along it. `all` outlives it.
class Air {
 public:
  /// `fine`: in stretches so short that it hardly matters where in one of them its light and its colour lie.
  /// `spread_apart`: mists that spread light take nothing here and only send what they send by themselves; who asks has chosen a place in them.
  Air(std::span<const Density> all, const Ray& ray, bool fine = false, bool spread_apart = false);
  /// Goes on to `at`, as distances are along the ray.
  void to(double at);

  /// A short stretch of the way: what it sends, dimmed by the mist before each place of it.
  struct Stretch {
    double from = 0, to = 0;
    Vec lit, shown;            // scene light, a scene-lit mist's among it, and written mist's colour
    double cover = 0, veil = 0;  // how much of what is behind scene-lit mist and written mist take
    double spread = 0;           // and what of that is by mist that spreads light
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
    double first = -std::numeric_limits<double>::infinity(), last = std::numeric_limits<double>::infinity();  // it lies between these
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
  bool spread_apart_ = false;
  int parts_ = 1;     // into so many each stretch is cut at least,
  double most_ = 1;   // so that it takes less than this of what is behind it
  std::vector<Stretch> stretches_;
  std::vector<Vec> glares_;
};

}  // namespace palladion::reference::scene
