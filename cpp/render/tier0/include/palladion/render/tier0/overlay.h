// From a FrameSnapshot's overlay section (contract Y3, cpp/ir/schema/snapshot.fbs) to Tier 0's
// display lists: one per overlay step given, so a collapsed section (one step: every step equal,
// FD6) is rasterized once and Y5 carries one step for it.
//
// Coordinates. Overlay frame units have their origin at the frame's centre with +Y up; they map to
// device pixels by s = width / frame_size.x, with the frame's centre at (width / 2, height / 2)
// and pixel row 0 at the top: x_px = s x + width / 2, y_px = height / 2 - s y.
//
// A draw is a fill, or a stroke when `stroke` is present. A stroke's width is in frame units after
// the draw's transform, so its path is transformed to pixels and stroked there (width s * width),
// and the outline is filled with the non-zero rule: the union of what the stroke sweeps
// (curve/stroke.h). `fill_rule` has no meaning on a stroke and is ignored there; the stroke of a
// path is the same whichever rule the draw names.
//
// Colour. SolidPaint's colour is sRGB-encoded with straight alpha; `opacity` multiplies its alpha,
// and Tier 0 takes it premultiplied: (r a', g a', b a', a') with a' = alpha * opacity.
#pragma once
#include <cstdint>
#include <deque>
#include <functional>
#include <span>
#include <vector>

#include "palladion/curve/path.h"
#include "palladion/ir/schema.h"
#include "palladion/render/tier0/display_list.h"

namespace palladion::render::tier0 {

// The bytes of the PathData resource a PathGeometry names (a FlatBuffer, root PathData); they
// need only live until overlay_lists returns.
using PathResource = std::function<std::span<const uint8_t>(const schema::Hash256&)>;

// Move-only: `steps` point into `paths`, so a copy's lists would borrow the original's paths. A
// move keeps them valid (a deque's elements stay where they are when the deque moves).
struct OverlayLists {
  std::deque<curve::Path> paths;  // the paths the lists borrow
  std::vector<DisplayList> steps;  // one per OverlaySection step, in order

  OverlayLists() = default;
  OverlayLists(const OverlayLists&) = delete;
  OverlayLists& operator=(const OverlayLists&) = delete;
  OverlayLists(OverlayLists&&) = default;
  OverlayLists& operator=(OverlayLists&&) = default;
};

// Fills `out` from `snapshot`'s overlay section for a frame of width x height pixels. Strokes are
// expanded within `tolerance` px. Throws std::invalid_argument, naming the draw
// ("overlay.steps[0].draws[3]: ..."), for what Tier 0 cannot draw: an absent section, step,
// transform or paint, a paint other than SolidPaint, a colour or opacity outside [0, 1] or not
// finite, a non-positive frame size, a PathData that does not verify or is malformed, and a stroke
// that curve::stroke refuses.
void overlay_lists(const schema::FrameSnapshot& snapshot, int width, int height, const PathResource& resource,
                   float tolerance, OverlayLists& out);

}  // namespace palladion::render::tier0
