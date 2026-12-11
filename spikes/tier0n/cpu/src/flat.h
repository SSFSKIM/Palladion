// Production's flattening (cpp/curve/src/flatten.cpp), copied with one change: the curve buffer is the
// caller's, so a frame allocates nothing per path. The arithmetic is production's, line for line.
#pragma once
#include <vector>

#include "palladion/curve/flatten.h"

namespace tier0n::cpu::fl {
void flatten(const palladion::curve::Path& path, const palladion::curve::Affine& m, float tolerance,
             std::vector<palladion::curve::Segment>& out, const palladion::curve::FlattenOptions& options,
             std::vector<palladion::curve::Point>& buf);
}
