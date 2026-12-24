// How a layer on a plane stands before the camera at an instant, by the page's arithmetic
// (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "The arithmetic").
#pragma once
#include <array>
#include <optional>

#include "homography.h"
#include "standing.h"

namespace palladion::reference::standing {

/// Quaternions x, y, z, w. A plane's turns it from a card upright before its layout's camera, in that camera's own axes:
/// to the right, up, and back towards the eye.
using Turn = std::array<double, 4>;

enum class Drawn { AsSeen, InPlan };

/// What an entry on a plane was laid out with.
struct PlaneLayout {
  Eye eye;
  P2 anchor;            // in the layout
  Nine seen{1, 0, 0, 0, 1, 0, 0, 0, 1};  // L: from the layout to the frame, there and then
  double distance = 0;  // its Distance there
  Turn turn{0, 0, 0, 1};
};

/// The layout to the plane's own coordinates, for good; the third number isn't above 0 where the plane doesn't show it.
/// `ground`: the plane's own layout, that of `l` itself unless it lies on another's.
std::optional<Nine> onto_plane(const PlaneLayout& l, Drawn drawn, const PlaneLayout& ground);
/// The plane's coordinates to the frame's units, seen by `now`: the third number is the distance ahead of the eye.
Nine plane_seen(const PlaneLayout& ground, const Eye& now, double distance, const Turn& turn);

}  // namespace palladion::reference::standing
