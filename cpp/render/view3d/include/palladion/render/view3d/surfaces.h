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

namespace palladion::render::exprnodes {
class Package;
}
namespace palladion::render::view3d {

inline constexpr char kSurfaces[] = "engine.surfaces";
/// k     RG32Uint  a pixel's first surface: its depth; its flat normal, and how many surfaces the pixel has
/// s     RG32Uint  the shading normal, the samples, the triangle; where k counts any
/// more  R32Uint   where the pixel's other surfaces begin in `rest`; where k counts more than one
/// rest  16-byte records, k's and s's words of a surface
/// moved words: where the hits on surfaces given as a formula were moved to on them (moved_place.slang), for who reads u and v
///       there: a pixel's first surface's, then `rest`'s. 4 bytes, and nothing of use in them, where nothing on such a surface
///       asks (FormulaHits, formula_hits.h); never written where the node is given no formula's points.
inline constexpr char kSurfacesForm[] = "surfaces.v1";
enum SurfacesComponent : std::uint32_t { SurfacesK, SurfacesS, SurfacesMore, SurfacesRest, SurfacesMoved };

/// The same nodes, which give their raster too, for engine.lit3d where something transparent lies over the view: what is
/// drawn there is held against the opaque things' depth, and nobody draws them again. For who reads surfaces alone it is
/// kSurfacesForm, whose components come first. Never kept for another frame: the raster is as large as four pictures.
/// ids    R32Uint at 4 samples       the triangle that a sample sees (ids.slang), 0 for none
/// depth  Depth32Float at 4 samples  its depth, reversed
inline constexpr char kDrawnSurfaces[] = "engine.surfaces.drawn", kDrawnForm[] = "surfaces.drawn.v1";
enum DrawnComponent : std::uint32_t { DrawnIds = SurfacesMoved + 1, DrawnDepth };

// surfaces.slang's.
struct Surfaces {
  std::uint64_t rest = 0;                // an address
  std::uint64_t k = 0, s = 0, more = 0;  // handles
};
static_assert(sizeof(Surfaces) == 32);
// Its SurfaceCamera is prepare.h's, and surface_camera fills it.

/// First rooms, in records, of what lies along the edges of things. Edges are lengths: their pixels grow with the picture's
/// side and not with its area, so a small picture has more of them for its size, and a room that is a part of the area
/// alone is too small there. The numbers are about twice what a classroom, a gearbox and a diorama need. A frame that needs
/// more is drawn again.
std::uint64_t first_room(std::uint64_t pixels, std::uint32_t part, std::uint32_t along);
/// `rest`'s, which who keeps a record for each of `rest`'s takes too.
inline std::uint64_t first_rest(std::uint64_t pixels) { return first_room(pixels, 8, 128); }
/// A lit view's pixels that are shaded for each sample.
inline std::uint64_t first_edges(std::uint64_t pixels) { return first_room(pixels, 16, 80); }

/// Whose draw a triangle of a surface is, a front one's too, for a reader that needs it (surfaceDraw's words, which it uploads): the same in
/// every frame that has the product's key. How many bits number a chunk's triangles, and over five bits the scene's chunks;
/// the draw of each; and for every copy's, which come after them, the number of draws.
std::vector<std::uint32_t> chunk_draws(const FrameData&);
/// Of each draw, how far off its surface a ray has to begin whatever a pixel is: past what the floats of its corners' places
/// are worth, in the thing's own space and where the thing stands. A camera a hair's breadth off a table sees pixels finer than
/// that. Of one that is kFarReaching the same with a minus: to that height over it a ray passes over the draw itself, and begins
/// where any does. Empty where a pixel's share is more on every draw, seen by this camera at `step`.
std::vector<float> draw_starts(const FrameData&, const SurfaceCamera&, std::uint32_t step);
/// chunk_draws' words, but of each chunk its draw's, as a float's bits, and after them chunk_draws' own; empty where that is.
/// No more than twice as many as those.
std::vector<std::uint32_t> chunk_starts(const FrameData&, const SurfaceCamera&, std::uint32_t step);

/// The same view with a margin round the frame, for a reader that needs what is about to come into the picture. Two more
/// parameters give its size in pixels, the frame's and as much more on every side, and what is made from it takes its own
/// size from there: the margin is half of what it has more than the frame. A pixel (x, y) of the frame is its (x + margin,
/// y + margin), seen along the same line, and the camera that its readers upload is surface_camera's with that margin.
/// Never kept for another frame: only one that moves asks.
/// One port more, `open`, none or one product in form kOpenForm or kShutterForm, of the same size: the view is then drawn in
/// the tiles that it names alone, and elsewhere a pixel has no surface.
inline constexpr char kWideSurfaces[] = "engine.surfaces.wide";
/// With its raster, as kDrawnSurfaces: for engine.shutter.glass and the front ones below. Where `open` leaves the view out
/// a sample has no triangle, and its depth is 1, the nearest there is.
inline constexpr char kWideDrawnSurfaces[] = "engine.surfaces.wide.drawn";

/// The same of the nearest transparent surface that a sample sees, where nothing opaque is before it: what light arrives at
/// a pane, or at a thing that fades in, is asked for as at anything else. Only of what is lit and not wholly clear. What
/// lies behind a sample's nearest is in no list. A frame asks for it only where it draws such a surface
/// (FrameData::front). One parameter more, the last, says of which draws: 0 of those that only fade now, 1 of those that
/// are never opaque in the scene (scene::Draw3::glass), 2 of clear solids (scene::Clear). No kind hides another here, so that a thing which begins to
/// fade in before a pane takes no light from it, nor a pane from a thing that turns opaque behind it. The shading of a transparent fragment finds its surface by frontSurface (surfaces.slang).
/// One port more, the last, `drawn`: none, or the same view's opaque things in form kDrawnForm, which are then not drawn
/// again; `open` says nothing more then.
inline constexpr char kFrontSurfaces[] = "engine.surfaces.front";
inline constexpr char kWideFrontSurfaces[] = "engine.surfaces.front.wide";  // as engine.surfaces.wide

/// Of what a pixel of a wide view shows without its nearest draw, in some tiles of 16 pixels alone; elsewhere a pixel has no
/// surface. engine.shutter asks for it where something is seen that neither of its views shows. engine.surfaces.wide's
/// ports and parameters, `open` always there, and one port more, `near`, a product in the same forms that says what is left
/// out. Of each only one component is read, and kShutterForm begins with these two (shutter.h's ShutterViewComponent):
///   tiles  words: {6, count, 0, 0}, a draw's; {count, 1, 1, 0}, a dispatch's; then each tile's column | row << 16
///   near   RG32Uint, in y one more than the pixel's nearest draw, 0 for none
inline constexpr char kWideUnderSurfaces[] = "engine.surfaces.under.wide", kOpenForm[] = "open_tiles.v1", kShutterForm[] = "shutter_view.v1";
enum OpenComponent : std::uint32_t { OpenTiles, OpenNear };
inline constexpr std::uint32_t kOpenWords = 8;  // before the tiles
/// The same of the next surface that a pixel shows behind its nearest one, of whatever draw, the same one's too: what a lens
/// or a motion sees past an edge. It counts with the sides that the nearest one does, and lies farther by more than the last parameter, in the
/// raster's depth, and by more than its own depth changes in a pixel. `near` is an engine.shutter.need's of one view in the
/// middle of the shutter, whose x is such a depth.
inline constexpr char kWideBehindSurfaces[] = "engine.surfaces.behind.wide";
/// Their kinds, the second where it is asked for; and the implementations of those that there are, for Vulkan alone.
void register_under_surfaces_kind(graph::Registry&, bool behind = true);
void register_under_surfaces(graph::Registry&);

/// Which pixels show nothing of the view's opaque surfaces, for whoever would work out a light there that nobody sees: what the surfaces
/// mirror (cpp/render/sky/mirror.h). Not how much light arrives, which a way that is bent or mirrored may bring from behind. Input: nearest surfaces
/// that hide all behind them, one kFrontSurfaces or more, each of what is opaque all over: clear solids (cpp/render/clear), and whatever else covers.
///   bits  a bit a pixel, its rows a whole number of 32-bit words
/// Of a moment, as they are: what a shutter's lookup finds at a place that the solid has left has the light of the open sky's closed form there.
inline constexpr char kHidden[] = "engine.hidden", kHiddenForm[] = "hidden.v1";

/// The kinds and the three forms; after register_today_kinds.
void register_surfaces_kind(graph::Registry&);
/// Their implementations, by the name of surfaces_implementation. On Vulkan a hit on a surface given as a formula is moved along
/// its line of sight onto the formula, whose slopes there give the normal; the interpreter of formulas answers, group "tape". On
/// Metal such a surface is what its triangles are.
std::string surfaces_implementation(gpu::DeviceClass);
void register_surfaces(graph::Registry&);
/// The same by the formulas' own kernels, group "kernel" (exprnodes/node.h has the two evaluators): for every kind above that
/// is registered by then.
void register_surfaces_kernels(graph::Registry&, const exprnodes::Package&);

/// The same nodes under another name, over a view of its own and a grid of its own: the surfaces of a key view
/// (cpp/render/sky), whose data the frame gives beside its own (loop::Described::others), at 1 / `divide` of the frame's
/// side. Never kept: what is made from it is.
inline constexpr char kKeySurfaces[] = "engine.key_surfaces.";
inline constexpr std::uint32_t kMostDivide = 4;
std::string key_surfaces(std::uint32_t divide);  // its kind, 1 to kMostDivide
void register_key_surfaces(graph::Registry&);

}  // namespace palladion::render::view3d
