// Where a frame's cutters stand in the bodies they cut (package.fbs Cutter), for whoever takes away what lies in them.
#pragma once
#include <array>
#include <cstddef>
#include <optional>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::scene {

CutterPlace cutter_place(const Pose&);
/// From a draw's own space to the cutter's at a shutter step; none where the cutter takes nothing then, or the draw is
/// flattened to a point.
std::optional<CutterPlace> into_cutter(const Cutter&, const Draw3&, std::size_t step);
/// At one step, or at every step of a frame, what a pose or a place is there: one stands for all.
template <class T>
const auto& step_of(const T& all, std::size_t step) {
  return all[all.size() == 1 ? 0 : step];
}

/// Whether a cutter takes part of a draw otherwise at one of its first `steps` steps than at the first: it lies elsewhere in
/// it, by more than rounding, or takes nothing.
bool slides(const Cutter&, const Draw3&, std::size_t steps);

/// Whether a cutter moves in a body that it cuts while the shutter is open, so that the body's cut faces are others at each
/// step. Keep those sections for the rays even when the frame uses just two lit views.
bool cutters_slide(const FrameDescription&);
/// The entities of the draws that they are.
std::vector<std::uint32_t> cut_in_motion(const FrameDescription&);

}  // namespace palladion::scene
