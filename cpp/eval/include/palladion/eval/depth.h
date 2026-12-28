// How deep a place lies in bodies that triangles bound together: how far below their skin, and below 0 how far outside
// (docs/doperpowers/specs/2026-12-25-inside-a-body.md). The SDK asks it too, by its compiled part (cpp/pywire,
// python/palladion/three_d/depth.py).
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace palladion::eval {

class BodyDepth {
 public:
  using Point = std::array<double, 3>;
  using Triangle = std::array<Point, 3>;

  /// A body is what the triangles wind around more than half a time. Skin is what has the inside on one side
  /// alone: not what lies inside another body, nor a wall where two stand flush, nearer than two millionths of the whole's
  /// size. Without any, every place lies infinitely far outside.
  explicit BodyDepth(std::vector<Triangle> triangles);
  ~BodyDepth();

  /// Of one place, and, with `slope`, how it changes there: a direction of length 1. Not a number for a place that has a part
  /// that is none. From several threads at once.
  double at(const Point& p, Point* slope = nullptr) const;
  /// Of many, three numbers each, on several threads.
  void at(std::span<const double> places, std::span<double> out) const;
  /// How often the triangles wind around a place, to within a few hundredths.
  double winding(const Point& p) const;

  /// The skin's triangles in their tree, for a kernel that asks how far they are from a place it knows to lie inside
  /// (shaders/graph/palladion/graph/skin_depth.slang): {nodes, triangles, 0, 0}, the root first and eight words each, a box's low corner and the
  /// first of what it holds, its high corner and how many triangles, or 0 where two nodes follow one another there; and nine words
  /// a triangle.
  std::vector<std::uint32_t> words() const;

 private:
  struct Tree;
  std::unique_ptr<const Tree> tree_, skin_;
};

}  // namespace palladion::eval
