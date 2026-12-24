// What polished surfaces mirror, by rays along their lobes (shaders/view3d/mirror.slang): the light from all round as far as it
// is open, and what the things that stand in its way send, lit as the eye would see them from there, with their shadows. What
// kSkyLight says of a place holds where it is open in eight numbers, which is all that a broad lobe needs; one narrower than
// those hold is as open as a few rays along it find, and as many where they do not agree. A surface asks by how narrow its
// lobe is and by how much of its light is mirrored, and between asking and not the two are mixed, so that nothing steps where
// a value moves. The rays say a share of the closed form's light: with nothing in the way the picture is what it is without them.
//
// It is of the view, not of the place: what is mirrored moves with the camera, so no key view holds it.
#pragma once
#include <cstdint>
#include <string>

#include "palladion/graph/registry.h"

namespace palladion::render::sky {

/// In view3d::kMirrorForm, for engine.lit3d. Inputs: the frame's surfaces given as a formula, as engine.view3d has them; the
/// view's surfaces; its lamps' shares and the kSkyLight of the same; the structure of all that is in the way; and those of what throws a lamp's
/// shadow, what is opaque and what is not, where there are.
inline constexpr char kSkyMirror[] = "engine.sky_mirror";
/// The rays that a surface sends, which its neighbours use too, and how many more where these leave it uncertain. How many
/// things a ray follows one after another at most, as long as they are polished and more than `least` thousandths of what the
/// next one sends come to the eye; at the end the sky counts where it is open, and of a fill what the nearness of things leaves.
/// No step: what stands in the way is black. The preset's choice, by the group that it names for kSkyMirror.
struct MirrorQuality {
  std::uint32_t first, own, steps, least;
};
inline constexpr MirrorQuality kMirrorQualities[] = {{1, 4, 4, 200}, {1, 4, 1, 0}, {1, 4, 2, 0}, {1, 4, 3, 0}, {1, 4, 4, 0}, {1, 4, 4, 100}, {1, 4, 4, 300}, {1, 4, 0, 0}, {1, 1, 4, 200}, {1, 2, 4, 200},
                                                     {1, 0, 2, 0}, {1, 8, 2, 0}, {1, 16, 2, 0}, {2, 0, 2, 0}, {4, 0, 2, 0}, {16, 0, 2, 0}, {64, 0, 2, 0}, {64, 0, 8, 0}, {64, 0, 0, 0}, {16, 0, 8, 0}};
std::string mirror_group(const MirrorQuality&);  // "1.4.4.200"

/// After register_sky.
void register_mirror(graph::Registry&);

}  // namespace palladion::render::sky
