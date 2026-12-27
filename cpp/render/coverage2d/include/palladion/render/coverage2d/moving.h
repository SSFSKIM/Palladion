// A step of the shutter whose drawings change shape while it lasts: the scalar definition.
//
// A drawing is a list of pieces, each a directed segment that goes straight from its place at the step's begin to its place
// at the end. A piece holds its place in the middle, which is the moment that a step without movement shows, and its way.
//
//  * In a pixel where no drawing's border moves by more than kStill across itself, all is as at the middle (oracle.h).
//  * In any other, each of the 64 places has a time of its own in the step (kPointRank), and a drawing covers a place where
//    its winding there at that time says so. The places are taken in `mixings` groups, one after another in time. In a
//    group the colours of the places are averaged as encoded values, as an edge's are, and the groups' as light, as the
//    shutter's steps are.
//
// A position is mid + w way in binary32, w = (2 rank - 63) / 128, about the pixel's corner. So two pieces that share an end
// have it at the same place at every time, and drawings that share a border part its places between them.
//
// Which pixels a piece can touch while it moves: those that meet its line in the middle grown by its largest half way in x
// and in y, and that lie no farther from the endless line than its ends stray across it. Both are bounds, never too small.
//
// `Windings` is how a kernel comes to the winding of a place: from the one at the pixel's corner in the middle of the step,
// which today's passes take, and the pieces that can touch the pixel alone. Of the others only the ends that they share
// with those count, and a piece takes both its ends into account by itself.
#pragma once
#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "palladion/render/coverage2d/last_map.h"
#include "palladion/render/coverage2d/paint.h"
#include "palladion/render/coverage2d/sample_layout.h"
#include "palladion/render/tier0/thread_pool.h"

namespace palladion::render::coverage2d {

inline constexpr float kStill = .5f;  // px of a step, across the border

struct MovingPiece {
  std::array<int32_t, 4> mid{};  // start and end, 2^-10 px
  std::array<int32_t, 4> way{};  // of both, from the step's begin to its end
  bool operator==(const MovingPiece&) const = default;
};
struct MovingDraw {
  std::vector<MovingPiece> pieces;
  std::vector<uint32_t> contours;  // each one's first piece
  bool even_odd = false;
  C4 color{};  // premultiplied
};

// The pieces of a path between its shapes `from` and `to`, which have the same verbs. A curve gets as many chords as
// the one of the two needs that needs more.
MovingDraw moving_draw(const curve::Path& from, const LastMap& at_from, const curve::Path& to, const LastMap& at_to, float tolerance);

// How far the line of `p` goes across itself at the middle of a pixel during the step, px.
float across(const MovingPiece& p, int x, int y);
// Whether `p` can touch the pixel.
bool sweeps(const MovingPiece& p, int x, int y);
// The winding of all of `pieces` at the 64 places of a pixel, each at its time.
std::array<int, 64> windings(std::span<const MovingPiece> pieces, int x, int y);
// The same from the winding at the pixel's corner in the middle of the step and the pieces that sweep the pixel.
std::array<int, 64> windings(int corner, std::span<const MovingPiece> sweeping, int x, int y);
int corner_winding(std::span<const MovingPiece> pieces, int x, int y);

struct MovingStep {
  std::vector<C4> light;       // by pixel: linear, 2^-24
  std::vector<uint8_t> timed;  // by pixel: whether its places have times
};
// Solid drawings in paint order over an opaque ground.
MovingStep moving_step(int width, int height, std::span<const MovingDraw> draws, const C4& ground, int mixings, tier0::ThreadPool& pool);

}  // namespace palladion::render::coverage2d
