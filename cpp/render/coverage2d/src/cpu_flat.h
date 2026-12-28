// X1's flattening order and denormal rules, reading N1 paths directly.
// Port of spike A's cpux flat, with a reusable curve buffer per worker.
#pragma once

#include "palladion/curve/flatten.h"
#include "palladion/render/coverage2d/last_map.h"
#include "palladion/render/coverage2d/outline.h"
#include "palladion/scene/description.h"

namespace palladion::render::coverage2d::cpu::fl {
LastMap flushed(const LastMap& m);
curve::Point flushed(curve::Point p);
void flatten(const scene::Path32&, const LastMap&, float tolerance, std::vector<curve::Segment>&,
             const curve::Bounds& view, std::vector<curve::Point>& buf);
// Of a stroke: its sides are cut into chords (stroke_sides.h).
void flatten(const Outline&, const LastMap&, float tolerance, std::vector<curve::Segment>&, const curve::Bounds& view,
             std::vector<curve::Point>& buf);
}  // namespace palladion::render::coverage2d::cpu::fl
