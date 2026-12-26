// The skin of a body that closed surfaces bound together, and how deep below it a place lies
// (docs/doperpowers/specs/2026-12-25-inside-a-body.md): the plain way, each triangle cut where others meet it and each piece
// asked for the windings on its two sides.
#pragma once
#include <vector>

#include "tree.h"

namespace palladion::reference::scene {

/// Of a ray that meets a triangle: 1 where it goes in by its front, -1 where it comes out, and 0 where it meets the triangle at an
/// edge that it passes by the neighbour. `beside` is a frame about the ray's way.
inline int passed(const Meeting& m, const Vec& along, const Frame& beside) {
  const Triangle& t = *m.triangle;
  const int add = dot(cross(t.b - t.a, t.c - t.a), along) < 0 ? 1 : -1;
  // On an edge that two triangles share it meets both, and passes through one: that on whose left, seen along the ray, the
  // edge goes up. At an edge that turns back it so passes both or none.
  const auto passes = [&](int corner, const Vec& from, const Vec& to) {
    if (!(m.none >> corner & 1)) return true;
    const double up = dot(to - from, beside.y) * add, right = dot(to - from, beside.x) * add;
    return up > 0 || (up == 0 && right > 0);
  };
  return passes(0, t.b, t.c) && passes(1, t.c, t.a) && passes(2, t.a, t.b) ? add : 0;
}

class Skin {
 public:
  /// Walls of two bodies nearer than this, as a share of the whole's size, are flush: neither is skin.
  static constexpr double kFlush = 2e-6;
  /// Of triangles whose fronts look outwards; a place that they wind around more than zero times lies inside. Throws where
  /// they leave more open than the cracks between surfaces that are cut into triangles each by itself.
  explicit Skin(std::vector<Triangle> triangles, int threads = 1);
  /// How often they wind around a place that lies on none of them.
  int winds(const Vec& p) const;
  /// How far a place lies from the skin, on either side of it.
  double far(const Vec& p) const;
  /// What of the triangles is skin, each cut into as many as it takes.
  const std::vector<Triangle>& skin() const { return skin_.triangles; }

 private:
  struct Boxes {
    struct Node {
      Vec low, high;
      std::uint32_t first = 0, count = 0;  // of triangles; an inner node: count 0, and its two follow one another from `first`
    };
    std::vector<Triangle> triangles;
    std::vector<Node> nodes;
    Boxes() = default;
    explicit Boxes(std::vector<Triangle> of);
    void part(std::size_t at, std::uint32_t first, std::uint32_t last);
  };
  int winds(const Vec& p, const Vec& along) const;  // as a ray that way tells, which has length 1
  void closed() const;
  void cut(const Triangle& t, std::vector<Triangle>& out) const;
  Tree tree_;
  Boxes all_, skin_;
  double flush_ = 0;
};

}  // namespace palladion::reference::scene
