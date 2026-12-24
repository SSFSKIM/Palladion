// Layers in the world (world.h) at one pixel, by points drawn at random and by the page alone, with nothing of world.cpp's.
// Slow, and there to judge it.
#pragma once
#include <array>
#include <functional>

#include "palladion/reference/world.h"

namespace palladion::reference {

/// The light of pixel (i, j): the mean over `moments` instants, one in each equal part of the shutter, of the layers laid
/// on one another, each of them the mean of `side` by `side` points. With more than one moment every layer has points of
/// its own at each, whose mean is right for what is multiplied; only a sharp layer's step from encoded to light is off by
/// what falls with `side`. `draws`: as at_point's. Refuses an image in a sharp layer whose map is no turn, mirror and one scale.
std::array<double, 3> light_by_points(const World& world, int i, int j, int moments, int side, const std::function<double()>& random,
                                      int draws = 1);

}  // namespace palladion::reference
