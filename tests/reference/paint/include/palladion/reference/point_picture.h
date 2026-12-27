// A picture (picture.h) at one point, by the definition alone and with nothing of overlay.h's: a fill by
// where a ray meets its curves, a stroke by the feet of the normals from the point to its centre line,
// colours by their own arithmetic. Slow, and there to judge the renderer by area.
#pragma once
#include <functional>

#include "palladion/reference/picture.h"

namespace palladion::reference {

bool covers(const Region& region, P2 p);  // both in the region's own coordinates
bool covers(const Picture& picture, std::uint32_t region, P2 p);
/// `random`: numbers in [0, 1), for a paint that is a blurred picture. It is then the source's colour at one point that
/// the Gaussian draws, whose mean over many calls is the blurred one; right for one averaged in encoded values, and
/// where what lies above it mixes linearly. Without it a blurred picture is refused. The same goes for the mean that a
/// smoothed image drawn small is, for which without it many points are taken.
/// `pixels`: a smoothed image is read once for each of the picture's pixels; else at the point.
/// `draws`: a blurred picture is the mean over so many points that its Gaussian draws. With more than one a blur averaged
/// in linear light, and one under what mixes otherwise than linearly, are off by what falls with their number.
Rgba at_point(const Picture& picture, P2 p, bool on_background, const std::function<double()>* random = nullptr, bool pixels = true,
              int draws = 1);

}  // namespace palladion::reference
