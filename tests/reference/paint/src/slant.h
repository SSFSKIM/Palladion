// A drawing on a plane that stands anywhere before the camera (world.h's Plane): its light at a pixel, by the page
// (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "The picture", 1 to 3).
//
// Its outlines are laid on the frame of one moment, where a plane's lines are lines, and its light is worked out there by
// exact area on small cells. A pixel at any moment is their sum, each by how much of the pixel lies within the disc that
// the lens makes of the cell's middle, in closed form.
#pragma once
#include <memory>
#include <optional>
#include <vector>

#include "cells.h"
#include "homography.h"
#include "palladion/reference/world.h"

namespace palladion::reference {

/// A plane as it stands at one moment.
struct Stance {
  Nine to{}, back{};         // the plane to the frame, whose third number is the distance, and back
  Nine drawing{};            // the picture to the plane
  std::optional<Nine> from;  // the frame to the picture; nothing where the drawing is pressed flat
  Nine laid() const { return product(to, drawing); }
  Row nearness{};            // 1 / distance at a point of the frame
  Row radius{};              // of the disc there, signed; before it is held to `most`
  double most = 0;
  double part = 1;           // of the lens that counts for it, where the eye comes near to it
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
  /// How large a drawing on the plane is on the frame at most, where it is in sight, over the shutter; 1 at least.
  static double largest(const Plane& plane, int width, int height);
  bool moves() const { return moves_; }
  /// How many moments the shutter takes at first, for what moves fastest in the frame.
  int moments() const { return moves_ ? std::max(2, int(std::ceil(std::min(steps_, 4096.0)))) : 1; }
  struct Part;  // cells on the frame of one moment
  /// It at one moment of the shutter: with cells of that moment's own, and those that it shares with others near it.
  struct Now {
    Stance stance;
    std::shared_ptr<const Part> own, shared;
    Nine to{}, from{};  // this moment's frame to that of the shared ones, and back
  };
  std::optional<Now> at(double s) const;
  /// The mean over pixel (i, j) at such a moment, with cells halved so many times.
  Rgba mean(const Now& now, int i, int j, int halved) const;
  /// Whether the drawing is in sight at all.
  bool seen() const { return !parts_.empty(); }

 private:
  struct Square;
  bool in_sight(const Stance& s, P2 p) const;
  std::shared_ptr<Part> part(const Stance& stance) const;
  std::shared_ptr<const area::Ready> picture_;
  Plane plane_;
  bool plus_;
  std::vector<P2> grid_;  // points of the frame and about it, at which it is looked at
  bool moves_ = false;
  double steps_ = 0;
  std::vector<std::shared_ptr<Part>> parts_;  // of the shutter, equally long
};

}  // namespace palladion::reference
