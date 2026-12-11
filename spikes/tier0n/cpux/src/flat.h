// The executor's copy of C0+'s flatten (spikes/tier0n/cpu/src/flat.h: production's, the curve buffer the caller's),
// so the executor can follow G2's model where the function's definition departs from production (denormals).
#pragma once
#include <vector>

#include "palladion/curve/flatten.h"

namespace tier0n::cpux::fl {
void flatten(const palladion::curve::Path& path, const palladion::curve::Affine& m, float tolerance,
             std::vector<palladion::curve::Segment>& out, const palladion::curve::FlattenOptions& options,
             std::vector<palladion::curve::Point>& buf);
}
