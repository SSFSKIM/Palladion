// The frames worth looking at (C8): the fewest stills that show every element of a scene in each
// place and state it rests in. A contact sheet of evenly spaced frames of an eight-minute video is
// one look each forty seconds; these are the frames a person pausing at each finished step sees.
//
// An element rests while it looks the same for `rest` seconds or longer: its place, shape, paint
// and opacity, and nothing opaque drawn over it. Each rest is an interval of time that some chosen
// frame must fall in. The choice is the least one: go through the rests by when they end, and take
// the last moment of each that holds no frame yet. So a frame stands just before something leaves
// or changes, with everything that came in by then; a list revealed line by line is seen once,
// complete; and an equation that comes and goes while a dot circles beside it is seen too, which
// waiting for the whole picture to stand still would miss. A picture with nothing in it rests too.
//
// What never rests has no such frame, so where the picture keeps changing for `gap` seconds with
// none chosen, frames are added evenly over the change. A picture standing still adds none. The
// last frame is always taken.
//
// A function of the package alone: no device and no render; one evaluation each tenth of a second.
#pragma once
#include <cstdint>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"

namespace palladion::daemon::lint {

struct Moments {
  double rest = 1;  // seconds
  double gap = 5;   // seconds
};

/// Increasing frame indices, none twice; empty for a scene with no frames.
std::vector<std::int64_t> settled_frames(const ir::Container& package, const eval::SceneEvaluator& evaluator,
                                         const Moments& options = {});

struct Stretch {
  std::int64_t first, last;  // frames
};

/// Where nothing on screen changes in the frames `within`: the whole picture, not one element, and
/// nothing flat outside the frame. To the frame, and every one of `least` seconds or longer; some
/// shorter ones come along.
std::vector<Stretch> stills(const ir::Container& package, const eval::SceneEvaluator& evaluator, const Stretch& within,
                            double least);

}  // namespace palladion::daemon::lint
