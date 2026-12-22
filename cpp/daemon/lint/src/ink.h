// A drawn 2D node's outline as polylines in frame units, for the contact checks (lint.cpp): each
// contour flattened, with its box. Curves take a fixed number of chords: the checks ask whether
// two things on screen meet over a second or more, not where to the pixel.
#pragma once
#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <optional>
#include <vector>

#include "palladion/eval/scene.h"

namespace palladion::daemon::lint {

struct Box {
  double x0 = std::numeric_limits<double>::infinity(), y0 = x0, x1 = -x0, y1 = -x0;
  bool empty() const { return !(x0 <= x1); }
  double width() const { return x1 - x0; }
  double height() const { return y1 - y0; }
  void add(double x, double y) { x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y); }
  void add(const Box& b) { x0 = std::min(x0, b.x0), y0 = std::min(y0, b.y0), x1 = std::max(x1, b.x1), y1 = std::max(y1, b.y1); }
  bool meets(const Box& b) const { return x0 < b.x1 && b.x0 < x1 && y0 < b.y1 && b.y0 < y1; }
  bool holds(const Box& b, double slack = 0) const {
    return b.x0 >= x0 - slack && b.x1 <= x1 + slack && b.y0 >= y0 - slack && b.y1 <= y1 + slack;
  }
};

using Point = std::array<double, 2>;

struct Contour {
  std::vector<Point> points;
  Box box;
};
using Outline = std::vector<Contour>;

/// Flattens resources once each. One per thread.
class Ink {
 public:
  explicit Ink(const eval::SceneEvaluator& evaluator) : evaluator_(evaluator) {}
  /// The node's outline in frame units. Empty for a node with no 2D outline at hand (a mesh, a
  /// surface, a trail, an empty path).
  Outline outline(const eval::EvaluatedNode& node);

 private:
  const eval::SceneEvaluator& evaluator_;
  std::map<ir::Hash, Outline> local_;
};

/// Even-odd: whether `p` lies inside the closed shape the contours bound.
bool inside(const Outline& shape, const Point& p);
/// Whether two letters' ink meets: their outlines cross, or one lies in the other.
bool ink_meets(const Contour& a, const Contour& b);
/// Whether the open line `path` passes through the letter `glyph`: into the middle three fifths of
/// its box, and there through its outline or its inside. A line that grazes a serif does not.
bool strikes(const Contour& path, const Contour& glyph);

}  // namespace palladion::daemon::lint
