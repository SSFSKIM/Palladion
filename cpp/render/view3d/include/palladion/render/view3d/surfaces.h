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

/// Whose draw a triangle of a surface is, for a reader that needs it (surfaceDraw's words, which it uploads): the same in
/// every frame that has the product's key.
std::vector<std::uint32_t> chunk_draws(const FrameData&);

/// The kind and its form; after register_today_kinds.
void register_surfaces_kind(graph::Registry&);
/// Its implementation, for Vulkan alone.
void register_surfaces(graph::Registry&);

/// The same nodes under another name, over a view of its own and a grid of its own: the surfaces of a key view
/// (cpp/render/sky), whose data the frame gives beside its own (loop::Described::others), at 1 / `divide` of the frame's
/// side. Never kept: what is made from it is.
inline constexpr char kKeySurfaces[] = "engine.key_surfaces.";
inline constexpr std::uint32_t kMostDivide = 3;
std::string key_surfaces(std::uint32_t divide);  // its kind, 1 to kMostDivide
void register_key_surfaces(graph::Registry&);

}  // namespace palladion::render::view3d
