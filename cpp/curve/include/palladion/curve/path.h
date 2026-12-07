// Paths and affine transforms: the geometry K9 and C2 hand to Tier 0 (C1 K5).
//
// A path is a sequence of subpaths, each beginning with a move; lines, quadratic and cubic
// Béziers follow, and a close joins the subpath back to its start. Coordinates are float32,
// so a point that two paths share is bit-identical in both, which exact abutting needs.
#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace palladion::curve {

struct Point {
  float x = 0, y = 0;
  friend bool operator==(const Point&, const Point&) = default;
};

// SVG order: x' = a x + c y + e, y' = b x + d y + f.
struct Affine {
  float a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;

  Point apply(Point p) const { return {a * p.x + c * p.y + e, b * p.x + d * p.y + f}; }
  // this ∘ o: o applies first.
  Affine operator*(const Affine& o) const {
    return {a * o.a + c * o.b, b * o.a + d * o.b, a * o.c + c * o.d,
            b * o.c + d * o.d, a * o.e + c * o.f + e, b * o.e + d * o.f + f};
  }
  static Affine scale(float s) { return {s, 0, 0, s, 0, 0}; }
  static Affine translate(float x, float y) { return {1, 0, 0, 1, x, y}; }
  friend bool operator==(const Affine&, const Affine&) = default;
};

// The largest factor by which `m` stretches a length (its largest singular value): a tolerance
// in device units divided by it is a tolerance in the path's own units.
double max_scale(const Affine& m);

enum class Verb : uint8_t { Move = 0, Line = 1, Quad = 2, Cubic = 3, Close = 4 };
// Points each verb consumes: Move 1, Line 1, Quad 2, Cubic 3, Close 0.
int verb_points(Verb v);

class Path {
 public:
  Path() = default;
  // A path from verb and point arrays; throws std::invalid_argument unless every subpath
  // begins with a move, the points match the verbs and every coordinate is finite.
  static Path from(std::span<const Verb> verbs, std::span<const Point> points);

  Path& move_to(Point p);
  // These continue the current subpath; with none begun they throw std::logic_error.
  Path& line_to(Point p);
  Path& quad_to(Point c, Point p);
  Path& cubic_to(Point c1, Point c2, Point p);
  Path& close();

  const std::vector<Verb>& verbs() const { return verbs_; }
  const std::vector<Point>& points() const { return points_; }
  bool empty() const { return verbs_.empty(); }

 private:
  void need_subpath() const;
  std::vector<Verb> verbs_;
  std::vector<Point> points_;
  bool begun_ = false;
};

}  // namespace palladion::curve
