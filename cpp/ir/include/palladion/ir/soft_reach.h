// How far a blurred picture reaches past the bounds of what is blurred, for whoever has to give it a box
// (scene/description.h SoftPicture; docs/doperpowers/specs/2026-12-23-c2-paints-groups-effects-design.md, section 2).
#pragma once

namespace palladion::ir {

/// The cells a blur is kept on are a third of its width; the blur takes eleven on each side of one, and a read of the
/// result one and a half more, of which one may lie between the bounds and the grid.
inline constexpr int kSoftCells = 3, kSoftTaps = 11;
/// In widths of the blur, along the axis it is the width of. Nothing of the picture lies further out, save within a
/// pixel or two of the output where the blur is itself no wider than that.
inline constexpr double kSoftReach = (kSoftTaps + 2.5) / kSoftCells;

}  // namespace palladion::ir
