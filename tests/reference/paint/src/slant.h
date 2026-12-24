// A drawing on a plane that stands anywhere before the camera (world.h's Plane): its light at a pixel, by the page
// (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "The picture", 1 to 3).
//
// Its outlines are laid on the frame of one moment, where a plane's lines are lines, and its light is worked out there by
// exact area on small cells. What a disc gathers about a point of any moment's frame is an ellipse there too, or what a
// line leaves of two, and the pixel is the mean over the discs about points of it.
#pragma once
#include <memory>
#include <vector>

#include "cells.h"
#include "homography.h"
#include "palladion/reference/world.h"

namespace palladion::reference {

/// A plane as it stands at one moment.
struct Stance {
  Nine to{}, back{};         // the plane to the frame, whose third number is the distance, and back
  Row nearness{};            // 1 / distance at a point of the frame
  Row radius{};              // of the disc there, signed; before it is held to `most`
  double most = 0;
  /// Nothing where it is seen from its edge.
  static std::optional<Stance> at(const Plane& plane, double s);
  double steep() const { return std::hypot(radius[0], radius[1]); }
  /// The point whose light the lens's place `w` lays on `q`.
  P2 source(P2 q, P2 w) const;
};

class Slant {
 public:
  /// `width`, `height`: the frame's.
  Slant(std::shared_ptr<const area::Ready> picture, const Plane& plane, int width, int height, bool plus);
  bool moves() const { return moves_; }
  /// The pixels that a point of it goes by at most, in sight, over the shutter.
  double way() const { return way_; }
  /// The mean over pixel (i, j) at moment `s`, standing so; the cells halved so many times, and the points' distance.
  Rgba mean(const Stance& now, double s, int i, int j, int cells, int points) const;
  /// Whether the drawing is in sight at all.
  bool seen() const { return !parts_.empty(); }

 private:
  struct Sums;
  struct Part;
  struct Spot;
  Plane plane_;
  bool moves_ = false;
  double way_ = 0;
  std::vector<std::shared_ptr<Part>> parts_;  // of the shutter, equally long
};

}  // namespace palladion::reference
