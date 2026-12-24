// A picture spread by a Gaussian, at any point of it.
//
// The source is drawn by exact area on cells of sigma / 8 (at level 0; half that at each further level), and each cell's
// mean is weighted by the Gaussian's own integral over the cell. What that leaves out is where in a cell an edge runs: it
// falls with the square of the cell, so two levels show it as they show the chords. Between the cells' centres the
// spread picture, which has no detail finer than sigma, is read by a cubic through 4 x 4 of them.
#pragma once
#include <memory>

#include "palladion/reference/picture.h"

namespace palladion::reference::soft {

class Field {
 public:
  /// `light`: the linear light that the colours stand for is averaged, and encoded again afterwards.
  Field(std::shared_ptr<const Picture> source, std::array<double, 2> sigma, bool light);
  ~Field();
  /// Premultiplied and encoded, at a point of the source's coordinates. Thread-safe.
  Rgba at(P2 p, int level) const;
  /// How many sigmas a box of the source's coordinates is wide or high, the more of the two; 0 where it is seen to have
  /// one colour.
  double sigmas(P2 low, P2 high) const;
  /// Whether anything of it is seen in a box of the source's coordinates; true where that isn't plain to see.
  bool reaches(P2 low, P2 high) const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace palladion::reference::soft
