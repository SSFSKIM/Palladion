// How a layer on a plane stands before the camera at an instant, by the page's arithmetic
// (docs/doperpowers/specs/2026-12-24-c4-leaning-layers-design.md, "The arithmetic").
#pragma once
#include <array>
#include <optional>

#include "homography.h"
#include "standing.h"

namespace palladion::reference::standing {

/// The layout to the plane's own coordinates, for good; the third number isn't above 0 where the plane doesn't show it.
/// `ground`: the plane's own layout, that of `l` itself unless it lies on another's, as seen; `distance` and `turn`: the
/// plane's when `l` was laid out. (One that lies in plan on another goes where that one's plan has its places: standing.cpp.)
std::optional<Nine> onto_plane(const PlaneLayout& l, Drawn drawn, const PlaneLayout& ground, double distance, const Turn& turn);
/// The plane's coordinates to the frame's units, seen by `now`: the third number is the distance ahead of the eye.
Nine plane_seen(const PlaneLayout& ground, const Eye& now, double distance, const Turn& turn);

}  // namespace palladion::reference::standing
