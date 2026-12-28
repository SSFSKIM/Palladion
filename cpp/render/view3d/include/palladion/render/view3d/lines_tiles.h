// The lines of a frame whose shutter is looked up in few views (shutter.h): no view has them, and one picture of them has the whole shutter (ViewLines, `whole`).
// Three nodes make it, two of them once for each kind of lines there is, those that are light and those that are shown as they are:
//
//   engine.lines         where the points are at both ends of the shutter and in its middle (lines.h)
//   engine.lines.tiles   sets each straight piece up once, and says of each tile of the picture which pieces come into it, the nearest first
//   engine.lines.drawn   for each pixel, what its tile's pieces cover of it in each quarter of the shutter, a cubic by pieces and no sum over moments
//
// Between them engine.solids (solids.h) says what stands before a line, in the tiles where engine.lines.tiles couldn't tell. engine.shutter.lookup lays the
// result over the light of the shutter, and the glow begins from it too (glow.h).
//
// Parameters of both: the view's hash, the 3D section's, and `shown`, 1 for the lines that are shown as they are.
//   engine.lines.tiles   inputs engine.lines and engine.solids.tiles. A frame that needs more entries than it was given is drawn again
//   engine.lines.drawn   inputs engine.lines, engine.lines.tiles and engine.solids
//
// Known: what is transparent lies wholly before a line at a pixel or wholly behind it; and of two lines of different kinds the farther one is laid first for the pixel as a whole.
#pragma once
#include <cstdint>

#include "palladion/graph/registry.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr char kLineTiles[] = "engine.lines.tiles", kLinesDrawn[] = "engine.lines.drawn";
/// asked     words: what the lines ask of each tile of engine.solids
/// lists     LineLists, then where each 256 tiles' entries begin, then where each tile's end (shaders/view3d/lines_tiles.h.slang)
/// records   LineQuick of each piece, then of the other times of those that don't go evenly
/// sorted    the entries
inline constexpr char kLineTilesForm[] = "line_tiles.v1";
enum LineTilesComponent : std::uint32_t { LineAsked, LineListsOf, LineRecords, LineSorted };
/// Of the picture's size, RGBA16Float: for each quarter of the shutter what the pixel gets of the lines and how much they cover of it; and then, each times how much
/// of the pixel they touch: how much longer than the mean those places see them that see them longest, how much of them lies behind something transparent (whose
/// light has been taken from theirs already), how far away they are, and 1.
inline constexpr char kLinesDrawnForm[] = "lines_drawn.v1";
inline constexpr std::uint32_t kLineParts = 4, kLinePictures = kLineParts + 1;
/// The same and one more, of lines some of which glow (engine.lines.drawn.glow): the light round them, as much of it as what stands before it leaves to be seen.
inline constexpr char kLinesDrawnGlow[] = "engine.lines.drawn.glow", kLinesDrawnGlowForm[] = "lines_drawn_glow.v1";
/// How many pictures a product of one of the two has.
template <class Form>
std::uint32_t line_pictures(const Form& form) { return kLinePictures + (form == kLinesDrawnGlowForm ? 1 : 0); }

/// Where the lines are to be seen through the air: the drawn form plus one RGBA32Uint picture. Only where "more" has
/// area: a pair of halves per quarter, its distance and how much of the cover comes through what lies before it.
inline constexpr char kLinesToAir[] = "engine.lines.drawn.air", kLinesToAirForm[] = "lines_to_air.v1";

/// Whose picture a frame has: a bit for the lines that are light, one for those that are shown as they are, one for strands. Who lays them over the shutter's
/// light or begins a glow from them has a port with a product for each, in this order.
inline constexpr std::uint32_t kLinedPictures = 3;
std::uint32_t lined_of(const scene::FrameDescription&);
inline constexpr std::uint32_t kLinedParallel = 1, kLinedCards = 2, kLinedGlows = 8;
/// lined.slang's LinedRef.
struct LinedRef {
  std::uint64_t light[kLinedPictures * kLineParts]{}, more[kLinedPictures]{}, glow[2]{};
  std::uint32_t pictures = 0, flags = 0;  // and from kLinedGlows on, whose light there is round them; LINED_PARALLEL, LINED_CARDS
};
static_assert(sizeof(LinedRef) == 144);
/// Of a pass that names all pictures of such a port: `handle` of the port's element and its component. `glows`: halos_of (lines_halo.h).
template <class Handle>
LinedRef lined_ref(std::uint32_t pictures, std::uint32_t glows, Handle&& handle) {
  LinedRef r;
  r.pictures = pictures | glows << kLinedGlows;
  for (std::uint32_t which = 0, k = 0; which < kLinedPictures; ++which) {
    if (!(pictures >> which & 1)) continue;
    for (std::uint32_t q = 0; q < kLineParts; ++q) r.light[kLineParts * which + q] = handle(k, q);
    r.more[which] = handle(k, kLineParts);
    if (glows >> which & 1) r.glow[which] = handle(k, kLinePictures);
    ++k;
  }
  return r;
}

/// The forms alone, for who reads one where no such node is; then the kinds and their implementations, for Vulkan alone as yet, with engine.solids'. After
/// register_shutter_lookup and register_lines.
void ensure_lines_drawn_form(graph::Registry&);
void register_lines_tiles(graph::Registry&);

}  // namespace palladion::render::view3d
