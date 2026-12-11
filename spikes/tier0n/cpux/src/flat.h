// The executor's copy of C0+'s flatten (spikes/tier0n/cpu/src/flat.h: production's, the curve buffer the caller's),
// so the executor can follow G2's model where the function's definition departs from production (denormals).
#pragma once
#ifndef CPUX_NS
#define CPUX_NS cpux
#endif
#include <vector>

#include "palladion/curve/flatten.h"

namespace tier0n::CPUX_NS::fl {
// G2's denormal rules (g2/src/denorm.h): the transform's entries and the points flushed as read; a curve's direction
// chosen with coordinates below 2^-100 px as 0.
palladion::curve::Affine flushed(const palladion::curve::Affine& m);
palladion::curve::Point flushed(palladion::curve::Point p);
void flatten(const palladion::curve::Path& path, const palladion::curve::Affine& m, float tolerance,
             std::vector<palladion::curve::Segment>& out, const palladion::curve::FlattenOptions& options,
             std::vector<palladion::curve::Point>& buf);
}
