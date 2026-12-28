// A frame of a finished video that stands alone: some of it is unlike both the frames beside it, while those two are alike.
// A flash, a wrong tile, a thing that is there for one frame. Nobody sees it on a sheet or a strip, which show a few frames of
// thousands, and every viewer sees it in the film.
//
// It is looked for in the frames as they were coded, each made small (palladion/render/loop/row_hashes.h, SmallPicture):
// what the script says of a frame can be right where its picture isn't.
#pragma once

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace palladion::daemon::lint {

/// A film's frames made small: each the means of its places, three planes one after another, in codes of 8 bits.
struct SmallFilm {
  std::uint32_t across = 0, down = 0;    // places
  std::uint32_t width = 0, height = 0;   // of a frame, in pixels: the last places end with it
  /// Frame `n`'s, or nothing where it isn't known. Asked for in order, each a few times.
  std::function<std::span<const std::uint8_t>(std::int64_t n)> frame;
  std::int64_t frames = 0;
};

struct Alone {
  std::int64_t frame = 0;
  /// The places it is about, from the first to past the last, in parts of the picture's width and height from its top left.
  double left = 0, top = 0, right = 0, bottom = 0;
  /// How far those places are from what they are in the nearer of the two frames, on average, in codes of 8 bits.
  double by = 0;
};
/// In order.
std::vector<Alone> frames_alone(const SmallFilm&);

}  // namespace palladion::daemon::lint
