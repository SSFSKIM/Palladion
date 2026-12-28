// What the air makes of the light on its way to the eye, over the whole of a shutter, for whoever shows a frame that is looked up in few views (shutter.h): the
// views have the light as it leaves things, and how near those are.
//
//   engine.air.tiles   kAirTilesForm: the frame's air as one block (air.h, AirShutter), and what each tile of 16 px asks for: how often within the shutter, at how
//                      many distances, and which pixels' distances (engine.solids). Inputs: the products of engine.shutter.need and engine.shutter.motion;
//                      engine.solids.tiles; and the walks through the frame's bodies, those of a step after those of the step before
//   engine.air.over    kAirOverForm: for the pixels of the tiles that have something in their air one to sixteen knots (shaders/view3d/air_knots.slang). Inputs: the
//                      same with the tiles' product, engine.solids, or none where nothing asks it, and the first view as it is lit
//   engine.air.before  the input picture seen through the air to its own distance. Also takes the tiles' block and the walks.
#pragma once
#include <cstdint>

#include "palladion/graph/registry.h"

namespace palladion::render::view3d {

inline constexpr char kAirTiles[] = "engine.air.tiles", kAirOver[] = "engine.air.over", kAirBefore[] = "engine.air.before";
/// asks    what engine.solids is asked for
/// words   air_knots.slang's, with how often in the place's stead
/// air     AirShutter's block, and before it the shutter's values
inline constexpr char kAirTilesForm[] = "air_tiles.v1";
/// words   air_knots.slang's, one of each of the picture's tiles
/// knots   the records that they name. A frame that asks for more than there was room for is drawn again.
inline constexpr char kAirOverForm[] = "air_over.v1";
/// As lines_drawn.v1 but each quarter keeps its other colour too, as light must stay light up to the shutter's mean
/// (air_quarter.slang). Only where "more" has area. The order and count of the pictures stay the same.
inline constexpr char kAirBeforeForm[] = "lines_in_air.v1";
enum AirTilesComponent : std::uint32_t { AirAsks, AirTileWords, AirBlock };
enum AirOverComponent : std::uint32_t { AirWords, AirKnots };

void ensure_air_forms(graph::Registry&);
/// After register_solids, among whose readers kAirTilesForm has to be, and with the kinds that register_shutter_lookup makes.
void register_air_over(graph::Registry&);

}  // namespace palladion::render::view3d
