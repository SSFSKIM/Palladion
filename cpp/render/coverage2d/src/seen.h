// What of a step's draws can be seen, tile by tile, found on the host before anything of them is stored
// (docs/doperpowers/specs/2026-12-25-c2-deep-tiles-design.md).
//
// The draws are walked from the topmost down, with a bit a tile for "covered from here up". A draw is SEEN in the tiles that
// an edge of it can meet or that lie inside it, less those that an opaque draw above covers and those that its clips miss.
// It errs on one side only: a tile may count as seen in which nothing of the draw shows, but one that is left out is one
// that folding (groups.h) or P6 would have cut. So the bytes are the same. What makes that true, and has to stay:
//  * "Opaque" is the draw's own flag, Paint::opaque(), which folding and P6 read too. The host judges no paint.
//  * A cover goes no farther than its level, and out of it only where the group's end would let folding do the same
//    (Group::plain). A mask that folding would take off is still one here.
//  * A mask's level begins with the cover of the level that its group lies in, as its content's does: both are hidden
//    together, and folding never sees one without the other.
//  * A step is one moment of the shutter, and nothing in one reads the picture of a group beyond its own pixel: what
//    spreads (shadows, glows, blurs) is a picture made before the step, and here a paint like any other.
#pragma once
#include <span>
#include <vector>

#include "tiles.h"
#include "palladion/render/coverage2d/groups.h"

namespace palladion::render::coverage2d::bin {

struct Seen {
  // Tiles side by side in which a draw is seen: from x up to `end`, in row y. Their path tiles lie in a row from `at`.
  struct Run {
    U x, end, at, draw, y;
  };
  struct Of {
    Rect box{0,0,0,0};   // of the tiles where it is seen
    U tiles = 0, edges = 0, widest = 0;  // how many, how many of them can have an edge of it, and the longest run
    U pixels = 0;        // of those that an edge can touch, at most
    U layers = 0, laid = 0;  // the tiles and the pixels that an edge can touch, of it or of a clip that narrows it
    U row = 0;           // of `rows`: that of its box's first row of tiles
  };
  std::vector<Of> of;    // by draw
  std::vector<U> rows;   // by row of a draw's box, the first of its runs; and at the end how many there are
  std::vector<Run> runs; // the topmost draw's first
  // By tile: the draws seen there, the segments of them at most, and whether one of them is a clip that can have an edge.
  std::vector<U> depth, segments;
  std::vector<uint8_t> clip_edges;
  U tiles = 0, incidences = 0;  // of all draws: path tiles, and segments in them
  U most = 0;  // segments of one draw in one tile
};

// The tiles that a draw's box can meet, of these. Throws Refused.
Rect drawn_tiles(const Draw&, const PathWords&, Rect frame);

// `window`: C_WINDOW: what lies out of it is not seen. The groups in the numbers of these draws. Throws Refused.
Seen see(std::span<const Draw>, std::span<const PathWords* const> paths, const GroupTable&, int across, int down, const View&, const TileWindow& window);

}  // namespace palladion::render::coverage2d::bin
