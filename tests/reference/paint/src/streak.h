// A picture spread by a Gaussian along one axis alone: across it, it is as sharp as its source.
//
// At a point it is an integral along one line of the source, whose outlines (chords, nearer at each level) cut the line
// into parts that the same draws cover: of one colour a part's share is the Gaussian's own, of others it is taken by
// Gauss's rules, halved until they agree.
#pragma once
#include <memory>
#include <utility>
#include <vector>

#include "palladion/reference/picture.h"

namespace palladion::reference::soft {

class Streak {
 public:
  /// `sigma`: one of the two is 0. `near`: how far a chord may lie from its curve at level 0, in the source's coordinates.
  Streak(const Picture& source, std::array<double, 2> sigma, bool light, double near);
  ~Streak();
  /// Premultiplied and encoded, at a point of the source's coordinates. Thread-safe.
  Rgba at(P2 p, int level) const;
  /// How many sigmas a box of the source's coordinates is long; 0 where it is seen to have one colour.
  double sigmas(P2 low, P2 high) const;
  bool reaches(P2 low, P2 high) const;
  /// The lines in a box, from point to point, across which it jumps or goes over within less than the box. Returns how many
  /// periods of detail cross the box that they don't name (mix.h, seams), more than are drawn where it can't tell.
  double seams(P2 low, P2 high, int level, std::vector<std::pair<P2, P2>>& out) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::reference::soft
