// Where a frame's cutters stand in the bodies they cut (package.fbs Cutter), for whoever takes away what lies in them.
#pragma once
#include <array>
#include <cstddef>
#include <optional>

#include "palladion/scene/description.h"

namespace palladion::scene {

/// The columns of a matrix, then its translation.
using CutterPlace = std::array<double, 12>;
CutterPlace cutter_place(const Pose&);
/// From a draw's own space to the cutter's at a shutter step; none where the cutter takes nothing then, or the draw is
/// flattened to a point.
std::optional<CutterPlace> into_cutter(const Cutter&, const Draw3&, std::size_t step);
/// At one step, or at every step of a frame, what a pose or a place is there: one stands for all.
template <class T>
const auto& step_of(const T& all, std::size_t step) {
  return all[all.size() == 1 ? 0 : step];
}

/// Whether two places in a cutter are one, but for what binary32 matrices are off by.
bool same_place(const CutterPlace&, const CutterPlace&);

/// Whether a cutter moves in a body that it cuts while the shutter is open, so that the body's cut faces are others at each
/// step. Then two moments don't tell what lies between them.
bool cutters_slide(const FrameDescription&);

}  // namespace palladion::scene
