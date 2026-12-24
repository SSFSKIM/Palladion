// A net (picture.h) made ready to be asked: which triangle holds a point, and how it takes that to the drawing at rest.
#pragma once
#include <cmath>
#include <vector>

#include "palladion/reference/picture.h"

namespace palladion::reference {

class NetReader {
 public:
  explicit NetReader(const Net& net);
  std::size_t size() const { return maps_.size(); }
  /// The triangle by which a point goes to its place at rest.
  std::uint32_t triangle(P2 now) const;
  /// Its map from now to rest, in SVG's order, and a way at rest as it lies now.
  const std::array<double, 6>& map(std::uint32_t k) const { return maps_[k]; }
  P2 rest(std::uint32_t k, P2 now) const {
    const auto& m = maps_[k];
    return {m[0] * now.x + m[2] * now.y + m[4], m[1] * now.x + m[3] * now.y + m[5]};
  }
  P2 way_now(std::uint32_t k, P2 way) const {
    const auto& m = maps_[k];
    const double det = m[0] * m[3] - m[1] * m[2];
    return {(m[3] * way.x - m[2] * way.y) / det, (m[0] * way.y - m[1] * way.x) / det};
  }
  /// The corners between which it holds points: a little outside of its own, by a share of 2^-12.
  const std::array<P2, 3>& holds(std::uint32_t k) const { return wide_[k]; }

  struct Shown {
    std::vector<std::pair<P2, P2>> edges;  // which run through the box: the colour may jump or bend there
    std::vector<std::uint32_t> triangles;  // that may show in it
    bool beyond = false;                   // some of it may lie outside them all, where no edge says which counts
  };
  /// Of a rectangle in other coordinates, those of the net being `m` (no mirror or turn is left out) of them.
  Shown shown(P2 low, P2 high, const std::array<double, 6>& m) const;

 private:
  std::pair<int, int> square(P2 p) const;
  double least(std::uint32_t k, P2 p) const;
  std::vector<std::array<double, 6>> maps_;
  std::vector<std::array<P2, 3>> wide_;
  std::vector<std::array<bool, 3>> outer_;  // by the edge from each corner to the next: no other triangle is seen to go on past it
  // Squares over all of the net, and in each the triangles that may reach into it, the later first.
  int n_ = 1;
  P2 low_{INFINITY, INFINITY}, high_{-INFINITY, -INFINITY};
  std::vector<std::vector<std::uint32_t>> squares_;
};

}  // namespace palladion::reference
