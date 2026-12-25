// How deep a place lies in bodies that triangles bound together: how far below their skin, and below 0 how far outside
// (docs/doperpowers/specs/2026-12-25-inside-a-body.md). python/palladion/three_d/depth.py says what it is and does the same in
// NumPy where this isn't built.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <vector>

namespace palladion::eval {

class BodyDepth {
 public:
  using Point = std::array<double, 3>;
  using Triangle = std::array<Point, 3>;

  /// A body is what the triangles wind around more than half a time. What of a surface lies inside another is no skin. None:
  /// every place lies infinitely far outside.
  explicit BodyDepth(std::vector<Triangle> triangles);
  ~BodyDepth();

  /// Of one place, and, with `slope`, how it changes there: a direction of length 1. Not a number for a place that has a part
  /// that is none. From several threads at once.
  double at(const Point& p, Point* slope = nullptr) const;
  /// Of many, three numbers each, on several threads.
  void at(std::span<const double> places, std::span<double> out) const;
  /// How often the triangles wind around a place, to within a few hundredths.
  double winding(const Point& p) const;

 private:
  struct Tree;
  const Tree& bare() const;

  std::unique_ptr<const Tree> tree_;
  mutable std::once_flag once_;
  mutable std::unique_ptr<const Tree> bare_;  // where some of the skin is covered, the rest of it
};

}  // namespace palladion::eval
