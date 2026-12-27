// What solid stands at the picture's pixels while the shutter is open, and what is transparent before it, for whatever is laid over a frame
// whose shutter is looked up in few views and stands in none of them (shutter.h): lines in space (lines_tiles.h), and what comes to be.
// Two Data-stage nodes. The first answers for a tile of 16 px and the whole shutter: what lies wholly before that, or wholly behind it, needs to
// look at no pixel. The second answers for the pixels of the tiles that some reader asks about, and does nothing in the others.
//
//   engine.solids.tiles   kSolidTilesForm. Input: the products of engine.shutter.need and engine.shutter.motion
//   engine.solids         kSolidsForm. Inputs: the same; the first two nodes' engine.shutter.glass, or none; the tiles' product; and its readers' products
//                         that say what they ask
//
// A reader knows the answers and not who made them from what: another way to look the shutter up gives the same forms. How near two things are is always one
// over the distance along the view (of a camera without a perspective too), so that nothing depends on a view's depth range or on its size.
//
// Not in it: whole things that are transparent, one behind another. They are one layer here as everywhere (shutter.h), and a card that is read as a picture is no solid
// thing: who is laid among those goes through them itself, in the order of the layers.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/scene/description.h"

namespace palladion::render::view3d {

inline constexpr char kSolidTiles[] = "engine.solids.tiles", kSolids[] = "engine.solids";
/// tiles   SolidTile (shaders/regions/solids.h.slang) for each of the picture's tiles, row by row
/// moves   how the views' things move, for engine.solids alone
inline constexpr char kSolidTilesForm[] = "solid_tiles.v1";
/// Of a raster twice the picture's width: two pictures side by side, for the shutter's halves.
///   asked   words: what was asked for of each tile (ASKS_SOLID, ASKS_VEIL), and where the others are defined
///   solid   RGBA32Float: one over the distance of the solid thing in the middle of each eighth of the shutter, four to a half, each at one of the
///           pixel's places; 0 where nothing is
///   veil    RGBA16Float: for two quarters each, one over the distance of the nearest transparent thing, and how much comes through all there is
inline constexpr char kSolidsForm[] = "solids.v1";
enum SolidTilesComponent : std::uint32_t { SolidTilesOf, SolidMoves };
enum SolidsComponent : std::uint32_t { SolidsAsked, SolidsSolid, SolidsVeil };
/// The tiles of a picture.
inline constexpr std::uint32_t kSolidTile = 16;
constexpr std::array<std::uint32_t, 2> solid_tiles(std::uint32_t width, std::uint32_t height) { return {(width + kSolidTile - 1) / kSolidTile, (height + kSolidTile - 1) / kSolidTile}; }

/// The forms of whoever asks: component 0 of each is a word for each of the picture's tiles.
void register_solids(graph::Registry&, std::vector<std::string> readers);

}  // namespace palladion::render::view3d
