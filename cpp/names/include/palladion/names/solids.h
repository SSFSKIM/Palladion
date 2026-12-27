// Triangles in a tree of boxes, asked whether a segment meets them, and points strewn over them; and many balls, asked which
// a segment comes by.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace palladion::names {

using Vec2 = std::array<double, 2>;
using Vec3 = std::array<double, 3>;

class Solid {
 public:
  Solid() = default;
  /// Positions, three numbers each, and triangles, three positions each. Triangles without area, or with a number that
  /// isn't finite, are left out.
  Solid(std::span<const float> positions, std::span<const std::uint32_t> triangles);

  bool empty() const { return triangles_.empty(); }
  /// Of memory that it holds.
  std::size_t bytes() const { return boxes_.capacity() * sizeof(Box) + triangles_.capacity() * sizeof(Triangle) + sums_.capacity() * sizeof(double); }
  /// The corners of its box; meaningless for an empty one.
  const Vec3& low() const { return low_; }
  const Vec3& high() const { return high_; }

  /// Whether a meeting at this share of a segment is one: what was cut away meets nothing.
  using Counts = std::function<bool(double)>;
  /// Whether the segment meets a triangle, of either side, strictly between its ends, that `counts`.
  bool meets(const Vec3& from, const Vec3& to, const Counts* counts = nullptr) const;
  /// The share of the segment at which it first meets one, 1 where it meets none.
  double first(const Vec3& from, const Vec3& to, const Counts* counts = nullptr) const;
  /// How many times it winds around a point, its triangles' fronts outside.
  int around(const Vec3& point) const;

  double area() const { return area_; }
  /// What it encloses, its triangles' fronts outside; of one that doesn't close, nothing that means something.
  double volume() const { return volume_; }

  /// `count` points spread evenly over its area, the same ones every time. The first few of them are spread too.
  std::vector<Vec3> strewn(std::size_t count) const;
  /// Its farthest points along 26 ways, so that what is found of its reach from points is right for its corners too.
  const std::vector<Vec3>& farthest() const { return farthest_; }

 private:
  /// Every meeting of the segment short of `found`, with its share and whether it leaves through a front; `takes` says
  /// where to look on to.
  template <class Takes>
  void each(const Vec3& from, const Vec3& to, double found, Takes&& takes) const;
  std::vector<Vec3> found_farthest() const;
  struct Box {
    std::array<float, 3> low, high;
    std::uint32_t first;  // of a leaf its first triangle, else the second of its two boxes (the first comes next)
    std::uint32_t count;  // of a leaf's triangles; 0 for no leaf
  };
  struct Triangle {
    std::array<float, 3> corner, u, v;
  };
  std::vector<Box> boxes_;
  std::vector<Triangle> triangles_;
  std::vector<double> sums_;  // of each triangle and those before it, twice its area
  std::vector<Vec3> farthest_;
  Vec3 low_{}, high_{};
  double area_ = 0, volume_ = 0;
};

/// Balls in a tree: about each of many copies of a solid.
class Crowd {
 public:
  struct Ball {
    Vec3 at{};
    double radius = -1;  // below 0: it isn't there
  };
  Crowd() = default;
  explicit Crowd(std::vector<Ball> balls);
  const std::vector<Ball>& balls() const { return balls_; }
  /// Those whose balls the segment enters, in no order that means something, until `meets` has enough of them.
  void along(const Vec3& from, const Vec3& to, const std::function<bool(std::uint32_t)>& meets) const;

 private:
  struct Node {
    Ball about;
    std::uint32_t first = 0, last = 0;  // of `order_`; of a leaf, else its halves are the next node and `second`
    std::uint32_t second = 0;           // 0: a leaf
  };
  std::vector<Ball> balls_;
  std::vector<std::uint32_t> order_;
  std::vector<Node> nodes_;
};

}  // namespace palladion::names
