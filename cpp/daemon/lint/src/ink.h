// A drawn 2D node's outline as polylines in frame units, for the contact checks (lint.cpp): each
// contour flattened, with its box. Curves take a fixed number of chords: the checks ask whether
// two things on screen meet over a second or more, not where to the pixel.
#pragma once
#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <optional>
#include <utility>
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
  Box grown(double r) const {
    Box b = *this;
    b.x0 -= r, b.y0 -= r, b.x1 += r, b.y1 += r;
    return b;
  }
  Box common(const Box& b) const {
    return {std::max(x0, b.x0), std::max(y0, b.y0), std::min(x1, b.x1), std::min(y1, b.y1)};
  }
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
struct Outline : std::vector<Contour> {
  bool even_odd = false;  // its fill rule; else non-zero, as every glyph's is
};
/// The four sides of `b`.
Outline outline_of(const Box& b);

/// Half the width of a node's stroke where it shows, else 0.
inline double half_stroke(const eval::EvaluatedNode& n) {
  const double width = eval::stroke_width(n);
  return eval::stroke_shows(width, n[schema::PropertyId::StrokeOpacity][0]) ? width / 2 : 0;
}

/// What is left of each node's opacity in a scene under all that fades the groups it shows in.
std::vector<double> faded(const eval::SceneEvaluator& evaluator, const schema::Composition& c, const eval::EvaluatedScene& s);
/// The scene at an instant as a viewer has it: each node's opacity with that.
eval::EvaluatedScene seen_at(const eval::SceneEvaluator& evaluator, const schema::Composition& c, std::int64_t flicks);

/// Flattens resources once each. One per thread.
class Ink {
 public:
  Ink(const eval::SceneEvaluator& evaluator, const schema::Composition& c);
  /// Node `i`'s outline in frame units, a trail's the part drawn by then (snapshot's range). Empty
  /// for a node with no 2D outline at hand (a mesh, a surface, an empty path).
  Outline outline(const eval::EvaluatedScene& s, std::uint32_t i) { return outline(s, i, s.nodes[i].world); }
  /// The same where `place` has it: in its own units by a unit matrix.
  Outline outline(const eval::EvaluatedScene& s, std::uint32_t i, const eval::Mat4& place);
  /// The box of what is drawn of a flat node, its stroke's width left out: its bounds, which for a
  /// trail are its whole history's, so there the box of its outline.
  Box box(const eval::EvaluatedScene& s, std::uint32_t i);
  /// Whether all of a flat node's ink, its stroke included, lies outside the frame. No telling of
  /// one whose box is empty or of NaNs.
  bool off_frame(const eval::EvaluatedScene& s, std::uint32_t i);
  /// Of the flat nodes `under` node `i`, each with its box, those its fill hides if it is opaque:
  /// taken out of `under`.
  std::vector<std::uint32_t> cover(const eval::EvaluatedScene& s, std::uint32_t i,
                                   std::vector<std::pair<std::uint32_t, Box>>& under);

  /// How much of what lies under it node `i`'s fill hides where it lies, from 0 to 1: nothing where it blends or a
  /// gradient paints nothing, and under a gradient what its thinnest stop hides; nor in a group that is clipped, masked,
  /// faded or blended as one, which may leave out any of it.
  double hiding(const eval::EvaluatedScene& s, std::uint32_t i) const;

 private:
  std::vector<char> thinned_;  // per node: it, or a group around it, is one of those
  const eval::SceneEvaluator& evaluator_;
  const schema::Composition& composition_;
  const flatbuffers::Vector<flatbuffers::Offset<schema::Node>>& nodes_;
  std::map<ir::Hash, Outline> local_;
};

/// Whether `p` lies in the shape's fill, by its fill rule.
bool inside(const Outline& shape, const Point& p);
/// Whether the fill of `cover` hides everything the outline `under` holds: none of it lies outside,
/// in a hole or across an edge. Forgives a hundredth of its size, so a shape hides its like.
bool hides(const Outline& cover, const Outline& under);
/// Points spread over the ink of one contour of a text, as `text`, all of it, fills it: the counter
/// of an O has none.
std::vector<Point> ink_points(const Contour& letter, const Outline& text);
/// Whether the ink of contour `a` of text `A` meets that of contour `b` of text `B`: they cross, or
/// one lies in the other's fill.
bool ink_meets(const Contour& a, const Outline& A, const Contour& b, const Outline& B);
/// Whether some of the lines of `shape` comes within `reach` of `p`.
bool passes(const Outline& shape, const Point& p, double reach);
/// Whether a line along `path`, `half` its width, passes through a letter of `text`: into the middle
/// three fifths of its box, and there over its ink, or from the counter there over the ink around it.
/// A line that grazes a serif does not, nor one that stays in the counter.
bool strikes(const Contour& path, double half, const Contour& letter, const Outline& text);

}  // namespace palladion::daemon::lint
