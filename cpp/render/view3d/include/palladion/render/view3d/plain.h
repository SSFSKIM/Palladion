// A Mac's plain light: a view drawn as engine.view3d shades it, with the shadow of one lamp by a map of it, and composed and
// coded in the same pass, so that no sample leaves the GPU's tile memory. For previews while one works (`--light plain`).
//
// What costs most of a simple 3D frame on a Mac is to go over the picture again: the samples are stored, then lit, composed and
// coded, and rays are asked for shadows. Here a surface's fragment takes the look of its light itself (shaders/view3d/
// plain_draw.slang), a sample keeps what it shows in four bytes, and a kernel at the pass's end averages them and writes the
// video's planes (plain_end.slang). What is see-through keeps its light until then, since light goes through the look mixed: those
// layers are tile.cpp's, as exactly in order.
//
// What it leaves out beside engine.lit3d: how far a shadow's edge is from what casts it (it is some three texels of the map soft),
// the shadow of every casting lamp but one that is far away, what stands about a thing in the light from all round, and what
// polished things mirror of each other.
//
// Its view is a kind of its own, "engine.plain3d", which no member draws by itself: engine.view3d's would draw it without a shadow.
// So it is drawn in a pass with what reads it, by one of twelve forms, or refused: "engine.plain.planes", to the two planes of
// engine.out.surface, "engine.plain.planes.finished", with the finish between, and "engine.plain.picture", to engine.composite's
// picture for whoever reads that; each for solid things alone, and ".layers" for any. And of each one, ".kept", whose targets have
// memory, for a frame of more triangles than a pass holds without.
//
// A scene is drawn by them whole or not at all, or its look would change from one frame to the next: by full light where it has
// something that they don't draw (beyond_plain). Who makes the frames decides that and says so in each (FrameDescription::plain).
// So a registry with them draws every other scene as it did without.
#pragma once
#include <string>

#include "palladion/graph/registry.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

/// The kind of such a view, with engine.view3d's ports and parameters (graph/today.cpp).
inline constexpr const char* kPlain = "engine.plain3d";

/// After the kinds and members of engine.view3d, the composite and the output kinds.
void register_plain(graph::Registry&);

/// Of a registry that has those and a finish (loop/finish.h): "engine.plain.planes.finished", with the finish between the two, where it
/// asks no light of other pixels, which who makes the frames sees to.
void register_plain_finish(graph::Registry&);

/// Whether the registry has register_plain's.
bool draws_plain(const graph::RegistrySnapshot&);

/// The first thing of a package that they don't draw, as "node 3 ('mist') is light or mist in the air"; "": nothing.
std::string beyond_plain(const schema::ScenePackage&);
/// The first lamp that casts and whose shadow they leave out, as "node 3 ('bulb') is a lamp that casts shadows"; "": none. Of a scene that
/// states no lamps, which has more than one that casts, only where no shadow is drawn at all.
std::string beyond_plain_lamp(const schema::ScenePackage&);

/// The lamp whose shadow such a view has: the first far away that casts. None: -1.
int plain_lamp(const scene::Scene3&);

}  // namespace palladion::render::view3d
