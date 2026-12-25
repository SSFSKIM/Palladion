// What stands at a place of the picture, and where that same point stands in another frame: for how fast the picture
// moves. Solids by rays (a formula by at most 49 by 49 of its samples), flat drawings by the map that the camera or a layer's
// distance gives them. By the evaluated scene alone; no device.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>

#include "palladion/eval/scene.h"

namespace palladion::eval {

class OnScreen {
 public:
  /// Runs a function for each number below a count, on as many threads as it likes.
  using Each = std::function<void(std::size_t, const std::function<void(std::size_t)>&)>;
  OnScreen(const SceneEvaluator& evaluator, const Each& each);
  ~OnScreen();
  OnScreen(const OnScreen&) = delete;
  OnScreen& operator=(const OnScreen&) = delete;

  struct Frame;
  std::shared_ptr<const Frame> frame(std::int64_t frame) const;
  static const EvaluatedScene& scene(const Frame& f);

  /// Where a point is seen: x and y in the frame's units, and how far ahead of the eye.
  using Seen = std::array<double, 3>;

  /// A point of a surface, in its own space.
  struct Point {
    std::uint32_t node = 0;
    std::array<double, 3> at{};
    std::int32_t surface = -1;  // of a copied one: which of the surfaces it is, and on which row's copy
    std::uint32_t row = 0;
    double ahead = 0;
  };
  /// The nearest surface at (x, y) that lets less than half of the light by.
  std::optional<Point> solid_at(const Frame& f, double x, double y) const;
  std::optional<Seen> seen(const Frame& f, const Point& p) const;
  /// A point of the world by the scene's camera.
  std::optional<Seen> seen(const Frame& f, const std::array<double, 3>& world) const;

  /// Where the plane of a card (z = 0 of the space that `world` places) is met at (x, y): in that space, and how far ahead.
  std::optional<Seen> card_at(const Frame& f, const Mat4& world, double x, double y) const;

  /// Whether the scene's camera stands in a box of the world.
  bool eye_in(const Frame& f, const Bounds& box) const;

  /// How flat content is seen: [a b c d e f] from where the evaluated scene has it to the frame, and how far ahead it
  /// stands, where it stands in the world. Nothing for what isn't to be seen.
  struct Flat {
    std::array<double, 6> map{1, 0, 0, 1, 0, 0};
    std::optional<double> ahead;
    double shows = 1;  // what is left of it as it comes close to the eye (near_fade)
  };
  std::optional<Flat> flat(const Frame& f, std::uint32_t node) const;

  /// Whether a node is drawn for the rows of a table: its own place is then none of theirs.
  bool copied(std::uint32_t node) const;

 private:
  struct Impl;
  std::unique_ptr<const Impl> impl_;
};

}  // namespace palladion::eval
