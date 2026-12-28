// The composing functions of a draw in view (C12 N1, D18; the composite's 4.3, "One departure from
// the flat snapshot", binding: one definition each, exported, and called by the writer,
// to_snapshot, the oracle and every consumer, so two draws with equal placements get equal
// transforms).
//
// A draw in view (Place::InView) stores its placement in the view group's coordinates and its
// stroke's width below the group, both binary64; its overlay step's header holds the group's world
// transform and inherited stroke scale. Composing them gives what production's snapshot holds for
// the draw: the transform (the header's times the placement, in binary64, narrowed to float32
// once) and the stroke's width (the header's scale times the width below the group, narrowed
// once). The two products associate differently from production's, so they can differ from its
// bytes in the last place (the report's tolerance row states the bound a comparison uses).
#pragma once
#include <array>
#include <optional>

#include "palladion/scene/description.h"

namespace palladion::scene {

/// The composed affine in binary64: `header` times `placement`, in affine2's order
/// ({a, b, c, d, tx, ty}: x' = a x + c y + tx, y' = b x + d y + ty).
Affine2d composed_affine(const Affine2d& header, const Affine2d& placement);

/// The draw's transform as the 2D function takes it: the composed affine narrowed to float32 once.
/// For a draw not in view, its stored transform (the header is not read).
Affine2 composed_transform(const Draw2& d, const std::optional<OverlayHeader>& header);

/// A stroke's composed width in binary64: the header's stroke scale times the width below the
/// group for a draw in view; the stored width otherwise.
double composed_width_d(const Draw2& d, const std::optional<OverlayHeader>& header);
/// That width narrowed to float32 once, as the snapshot's Stroke.width holds it.
float composed_width(const Draw2& d, const std::optional<OverlayHeader>& header);
/// Whether a stroke shows after composing: trunk's stroke_shows on the composed width (its alpha
/// shows already, or the record would not exist). A stroke that does not show is skipped by every
/// consumer, so the drawn set is production's. A fill always shows.
bool composed_shows(const Draw2& d, const std::optional<OverlayHeader>& header);

/// The map from a draw's stored points to scene units (the view group's coordinates): the
/// placement narrowed once for a draw in view, the stored scene map for an own draw, the transform
/// for a direct one. It never reads the header, so no 2D camera's move or zoom reaches it (the
/// stroke's coincidence test reads it, the renderer and the lint alike).
Affine2 scene_units_map(const Draw2& d);

/// Rule 5's anchor form (4.3) after the composed product: px = M (p - a) + b, with M the composed
/// affine's linear part narrowed to float32 and b the composed affine applied to the anchor `a`
/// (a float32 local point the consumer names) in binary64.
struct Anchored {
  std::array<float, 4> linear{};  // a, b, c, d
  std::array<double, 2> b{};
};
Anchored anchored(const Affine2d& composed, const Vec2& anchor);

/// A draw as production's snapshot holds it: for a draw in view under `header`, its composed
/// transform, its scene-unit map as its scene map and, for a stroke, its composed width (an own
/// draw's fields); any other draw as it is. Nothing for a stroke that does not show after
/// composing.
std::optional<Draw2> composed_draw(const Draw2& d, const std::optional<OverlayHeader>& header);

/// The frame with its layers in the world as draws of its overlay, below the overlay's own and from back to front, each
/// where the scene's camera sees it at the frame's one instant: what a consumer shows that asks which draw is where. The
/// lens's blur, the shutter's, and a layer's own opacity, brightness and blend are not in it. `d` itself where it has none.
std::shared_ptr<const FrameDescription> laid_flat(std::shared_ptr<const FrameDescription> d);
/// The same of a frame some of whose layers lie on planes, and which has nothing else in 3D. No flat picture has those as they
/// are seen but at one place, `at` in the frame's units from its middle: there each drawing is what is seen, as large as it is
/// seen the way it is seen largest, and what is farther or nearer there is under it or over it.
/// `stands`: what the picture of standing_at says is there, 0 for nothing. No ground cuts what stands on it (planes.h
/// lay_down), so the plane under its feet is then left out.
std::shared_ptr<const FrameDescription> laid_flat_at(const FrameDescription& d, const std::array<double, 2>& at, std::uint32_t stands = 0);
/// Of the same place, only what stands on some ground, each draw's entity a number for laid_flat_at. Null where nothing
/// would be left out whatever stands there.
std::shared_ptr<const FrameDescription> standing_at(const FrameDescription& d, const std::array<double, 2>& at);
/// The frame with all it draws, no light on it and no surface of an author's shader. `d` itself where it has neither.
std::shared_ptr<const FrameDescription> without_light(std::shared_ptr<const FrameDescription> d);
/// The frame whose surfaces with an author's shader have an ordinary look instead, that of their one material (Draw3::material):
/// for a device whose lit view runs no such shader yet. Their shape stays, by numbers that a shader made too. `d` itself where
/// none wears one.
std::shared_ptr<const FrameDescription> without_materials(std::shared_ptr<const FrameDescription> d);

}  // namespace palladion::scene
