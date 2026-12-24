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
/// view's surfaces; the kSkyLight of the same; the structure of all that is in the way; and those of what throws a lamp's
/// shadow, what is opaque and what is not, where there are.
inline constexpr char kSkyMirror[] = "engine.sky_mirror";
/// How many things a ray follows one after another, as long as they are polished. After the last the sky counts where it is
/// open, and of a fill what the nearness of things leaves. 0: what stands in the way is black.
inline constexpr std::uint32_t kMirrorSteps = 2;

/// The rays that a surface sends, and those of one whose rays or whose neighbours' do not agree; 0: as many as any. The
/// preset's choice, by the group that it names for kSkyMirror.
struct MirrorQuality {
  std::uint32_t first, own;
};
inline constexpr MirrorQuality kMirrorQualities[] = {{4, 32}, {2, 0}, {4, 0}, {8, 0}, {32, 0}, {2, 16}, {2, 32}, {4, 16}, {4, 64}, {8, 64}, {256, 0}};
std::string group_of(const MirrorQuality&);  // "4.32"

/// After register_sky.
void register_mirror(graph::Registry&);

}  // namespace palladion::render::sky
