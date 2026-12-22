// Within one shutter only. Step zero initializes the complete view and IDs. A smaller later
// write preserves everything outside it, including referenced sample data, in this recording.
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "palladion/scene/description.h"

namespace palladion::render::regions {

using U = std::uint32_t;
struct Rect {
  U x0, y0, x1, y1;  // half-open output pixels, origin at top left
  bool operator==(const Rect&) const = default;
  bool empty() const { return x0 >= x1 || y0 >= y1; }
};
struct Box { scene::Vec3 lo, hi; };
using Region = std::vector<Rect>;

// Bounds of this mesh's float positions in local space, and the actual float clip matrix used
// by its vertex program. No vertex displacement. Unknown / unsafe to project: nullopt, not empty.
std::optional<Rect> project(std::span<const Box> boxes, const scene::Mat4& clip, U width, U height);

// What one box covers under any of several clip transforms (a shutter's poses), as spans in row
// bands of `rows` pixels aligned at zero. Promises what project() does for each pose, but follows
// the box's projected silhouette, so a slanted or flat box does not claim its whole rectangle.
// Appends to out; poses may overlap. False exactly where project() is nullopt for some pose, with
// out as it was. Meant to be called for every draw of every frame: linear in poses and bands.
bool project_spans(const Box& box, std::span<const scene::Mat4> clips, U width, U height, U rows, Region& out);

// The description's resident mesh data and transforms after preparation, by draw; the cards follow
// the draws, in the description's order. Appends what the draw may cover at any pose of the
// shutter, including all local effects, and returns true (nothing appended: it covers nothing).
// False: unbounded.
using Footprint = std::function<bool(std::size_t draw, Region& out)>;

// Every pixel whose view may differ between two poses, as overlapping spans handed over draw by
// draw. False: not known, or `take` returned false to stop; then assume the whole frame.
// Only for local primary visibility and fixed lights/materials as represented by the validated
// N1 description. Any other time dependence, e.g. secondary effects, uses the full path.
// Under a moving camera this is all the draws and cards cover: a pixel none of them reaches holds
// the background, which the description gives once per shutter.
bool visit_backdrop(const scene::FrameDescription&, const schema::PresetSettingsT&, const Footprint&,
                    const std::function<bool(std::span<const Rect>)>& take);

struct Changes {
  Region backdrop;   // union over every pose, including the old footprint
  Region composite;  // pixels requiring ordered per-step updates, not just the held fold
};

// visit_backdrop's spans collected, or full.
// A varying overlay with no evidence of its changed pixels makes only the composite full.
Changes changes(const scene::FrameDescription&, const schema::PresetSettingsT&, const Footprint&,
                std::optional<std::span<const Rect>> overlay_changes = std::nullopt);

// Disjoint writes in the destination band. Expand by downstream reach BEFORE cutting bands:
// a neighbouring band's changes may reach us. Alignment is an execution choice, not identity.
Region lower(std::span<const Rect> source, U width, U height, U y0, U y1, U align_x, U align_y, U reach = 0);

}  // namespace palladion::render::regions
