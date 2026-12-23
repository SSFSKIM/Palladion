// engine.surfaces: what a view's pixels show of opaque things, for whatever asks for light there before it is shaded: the
// shadow passes, and engine.lit3d (lit.h), which shades from it. The scene is drawn as triangle numbers, and one pass reads
// each triangle once.
//
// Kind: inputs and parameters are engine.view3d's own (the scene's surfaces given as a formula; the view's hash, the 3D
// section's, the step). One product, Pixels of data, in form kSurfacesForm.
//
// A reader's kernel includes shaders/view3d/surfaces.slang and takes a Surfaces and the address of a SurfaceCamera, which it
// uploads itself. Its pass names each component that it reads as a use of its own, k among them, which says where the
// others are defined. A frame that needs more of `rest` than it was given is drawn again.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/render/view3d/view.h"

namespace palladion::render::view3d {

inline constexpr char kSurfaces[] = "engine.surfaces";
/// k     RG32Uint  a pixel's first surface: its depth; its flat normal, and how many surfaces the pixel has
/// s     RG32Uint  the shading normal, the samples, the triangle; where k counts any
/// more  R32Uint   where the pixel's other surfaces begin in `rest`; where k counts more than one
/// rest  16-byte records, k's and s's words of a surface
inline constexpr char kSurfacesForm[] = "surfaces.v1";
enum SurfacesComponent : std::uint32_t { SurfacesK, SurfacesS, SurfacesMore, SurfacesRest };

// surfaces.slang's.
struct Surfaces {
  std::uint64_t rest = 0;                // an address
  std::uint64_t k = 0, s = 0, more = 0;  // handles
};
static_assert(sizeof(Surfaces) == 32);
// Its SurfaceCamera is prepare.h's, and surface_camera fills it.

/// Whose draw a triangle of a surface is, a front one's too, for a reader that needs it (surfaceDraw's words, which it uploads): the same in
/// every frame that has the product's key.
std::vector<std::uint32_t> chunk_draws(const FrameData&);

/// The same view with a margin round the frame, for a reader that needs what is about to come into the picture. Two more
/// parameters give its size in pixels, the frame's and as much more on every side, and what is made from it takes its own
/// size from there: the margin is half of what it has more than the frame. A pixel (x, y) of the frame is its (x + margin,
/// y + margin), seen along the same line, and the camera that its readers upload is surface_camera's with that margin.
/// Never kept for another frame: only one that moves asks.
inline constexpr char kWideSurfaces[] = "engine.surfaces.wide";

/// The same of the nearest transparent surface that a sample sees, where nothing opaque is before it: what light arrives at
/// a pane, or at a thing that fades in, is asked for as at anything else. Only of what is lit and not wholly clear. What
/// lies behind a sample's nearest is in no list. A frame asks for it only where it draws such a surface
/// (FrameData::front). The shading of a transparent fragment finds its surface by frontSurface (surfaces.slang).
inline constexpr char kFrontSurfaces[] = "engine.surfaces.front";
inline constexpr char kWideFrontSurfaces[] = "engine.surfaces.front.wide";  // as engine.surfaces.wide

/// The kinds and their form; after register_today_kinds.
void register_surfaces_kind(graph::Registry&);
/// Their implementation, for Vulkan alone.
void register_surfaces(graph::Registry&);

/// The same nodes under another name, over a view of its own and a grid of its own: the surfaces of a key view
/// (cpp/render/sky), whose data the frame gives beside its own (loop::Described::others), at 1 / `divide` of the frame's
/// side. Never kept: what is made from it is.
inline constexpr char kKeySurfaces[] = "engine.key_surfaces.";
inline constexpr std::uint32_t kMostDivide = 4;
std::string key_surfaces(std::uint32_t divide);  // its kind, 1 to kMostDivide
void register_key_surfaces(graph::Registry&);

}  // namespace palladion::render::view3d
