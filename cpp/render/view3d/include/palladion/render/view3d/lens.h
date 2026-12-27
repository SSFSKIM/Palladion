// engine.lens: a frame seen through a lens that is open, and over the time its shutter is, from one view in the middle of the
// shutter (shaders/view3d/lens.slang says how). Each pixel asks from several places, a point of the lens and a moment together,
// so what is out of focus and what moves cost the same reads, and hide each other as they do behind a real lens.
//
//   inputs   the view's surfaces, engine.surfaces.wide's, and its light, engine.lit3d.wide's; then the same two of what lies
//            behind its nearest surfaces, engine.surfaces.behind.wide's, or nothing: where the view hides what another point of
//            the lens sees, the pixel's other places stand for it
//   params   the background, as engine.composite's; the view's and the scene's hashes; the steps, which are three: the frame is described with
//            the middle of its shutter (scene::with_middle)
//   product  a stored view of the frame's size (graph::kStoredView), as engine.view3d's: the light is the mean over the lens and
//            the shutter, and the look comes after it. So whatever reads a view reads this one, and an overlay lies over it as it
//            does over any other.
//
// The frame's view has a margin round the picture, for what comes in and for what is blurred over the rim (ShutterData).
#pragma once
#include <array>
#include <cstdint>
#include <optional>

#include "palladion/graph/registry.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr char kLens[] = "engine.lens";
/// The tiles of a view in which the lens, or what moves, sees behind its nearest surfaces (shaders/view3d/lens_open.slang), for the `open` of
/// engine.surfaces.behind.wide: from the view's surfaces and its engine.shutter.need. Its product is kOpenForm's tiles alone.
inline constexpr char kLensOpen[] = "engine.lens.open";

/// What the polished surfaces of a view mirror, apart, and where another point of the lens or another moment sees it on them
/// (shaders/view3d/lens_mirrors.slang). Ports and parameters as engine.shutter.glass, of which it reads those of the opaque surfaces:
/// for a transparent layer its nearest surfaces, engine.surfaces.front.wide's, stand there; and the view's engine.shutter.need last.
/// `.things` is for a view whose surfaces mirror things (kMirrorForm), which stand somewhere: such light is looked up by its own matrix, and
/// the first three of these are there. Of lamps and skies alone the light is told as it changes over the lens, at its surface.
///   light  what is mirrored of the lamps and the sky, a part of the view's light; and how far it goes from its surface at most, px
///   place  eight halves: where a point o of the lens sees it, from here, M o, by columns; and its way from here to where it is
///          when the shutter opens, and when it closes
///   whose  0 where nothing is apart; else its draw, one more, and 16 bits down its normal
///   tiles  a word for each tile of 16 px: 0 where nothing in it is polished so; there the textures of the light have nothing to be read
inline constexpr char kLensMirrors[] = "engine.lens.mirrors", kLensMirrorsForm[] = "lens_mirrors.v1";
inline constexpr char kLensMirrorsThings[] = "engine.lens.mirrors.things", kLensMirrorsThingsForm[] = "lens_mirrors.things.v1";
enum LensMirrorsComponent : std::uint32_t { MirrorsTint, MirrorsTurn0, MirrorsTurn1, MirrorsWhen, MirrorsTiles, MirrorsLight, MirrorsPlace, MirrorsWhose };
/// The points of the lens, right and down of a unit disc, about which the first, the second and so on of every pixel's places lie.
std::array<std::array<float, 2>, 8> lens_points();

/// The disc in px that a point spreads to: c = kr (1 / distance - focus), positive before what is in focus.
struct Discs {
  double kr = 0, focus = 0;
};
/// Of a frame's camera at one of its steps. None: its lens is closed, or it is not in perspective.
std::optional<Discs> discs_of(const scene::CameraStep&, std::uint32_t height);
/// Whether the lens of a frame's camera shows: somewhere, a disc of half a pixel or more.
bool lens_shows(const scene::View&, std::uint32_t height);
/// How far what is blurred reaches over the picture's rim, px: the disc of what is infinitely far away. What stands near the eye
/// may reach farther.
double lens_reach(const scene::View&, std::uint32_t height);

/// How much farther, in the raster's depth, the surface lies that the lens sees behind another: what comes nearer to it, as the inner side of
/// a thin wall does, is as good as in one place with it, and hides what lies there.
float lens_apart(const scene::View&, std::uint32_t height);

/// The kind and its implementation, for Vulkan alone; after register_shutter_lookup.
void register_lens(graph::Registry&);
void register_lens_open(graph::Registry&);  // its parts
void register_lens_mirrors(graph::Registry&);

}  // namespace palladion::render::view3d
