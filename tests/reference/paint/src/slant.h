// A drawing on a plane that stands anywhere before the camera (world.h's Plane): its light at a pixel, by the page
// (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "The picture", 1 to 4).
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

/// Drawings that lie in one plane, or a single one: at each moment and each place they are laid on one another, and the lens
/// acts on what comes of that.
class Slant {
 public:
  struct Sheet {
    std::shared_ptr<const area::Ready> picture;
    Plane plane;        // the same for all, by each one's own coordinates
    double opacity = 1, brightness = 1;
    Blend blend = Blend::Normal;
    bool plus = false;  // light was added in it
  };
  /// `sheets`: from the back. `width`, `height`: the frame's. `through`: for the means of how much of each channel all of them
  /// let through, in place of those of their light and of one less that; they differ only where one blends by Multiply.
  Slant(std::vector<Sheet> sheets, int width, int height, bool through = false);
  /// How large a drawing on the plane is on the frame at most, where it is in sight, over the shutter; 1 at least.
  static double largest(const Plane& plane, int width, int height);
  /// The same at one moment; 0 where none of it is in sight.
  static double largest(const Plane& plane, const Stance& stance, int width, int height);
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
  /// Whether all that comes to a pixel has one light, and one cover.
  struct Even {
    bool light, cover;
  };
  /// The mean over a square of the frame at such a moment, a pixel or a part of one, with cells halved so many times.
  Rgba mean(const Now& now, P2 middle, double side, int halved, Even* even = nullptr) const;
  /// Which part of a plane is meant: that where the disc's radius (Stance::radius) goes by its slope, or those where it is held
  /// to its most, on either side of the line of focus.
  enum class Disc { Sloped, Largest, Least };
  /// `of` on the frame as the lens's place `w` shows it, at the moment of `stance`, which has a `from`; `first` is that of what
  /// lies first in the plane, by which the lens goes. `large`: `largest` then.
  static area::Stack::Sheet on_frame(const Sheet& of, const Stance& stance, const Stance& first, double large, P2 w, Disc disc);
  /// Whether the drawing is in sight at all.
  bool seen() const { return !parts_.empty(); }

 private:
  struct Square;
  std::shared_ptr<Part> part(double s, bool own) const;  // `own`: of that moment alone, so that they fade in it
  std::vector<Sheet> sheets_;
  std::shared_ptr<const area::Ready> picture_;  // all of them
  bool through_;
  std::array<double, 2> fades_{INFINITY, 0};    // of any of them: nothing is left of the last, and all of the first
  std::vector<P2> grid_;  // points of the frame and about it, at which it is looked at
  bool moves_ = false;
  double steps_ = 0;
  std::vector<std::shared_ptr<Part>> parts_;  // of the shutter, equally long
};

}  // namespace palladion::reference
