// How fast the picture moves (C11's edit preview; the cinematic study's sketch): what an author tunes a camera, a staging and
// a pace by, and what no still shows.
//
// Of a frame and the next: at 15 places of the picture, five across and three down, what is seen there (the surface or the
// filled drawing in front, solids by a ray) and where that same point of it is seen a frame later. The middle one of those
// ways is the picture's speed, in widths of the picture a second. And of the parts that are in the picture, the one whose
// middle goes farthest.
//
// A point keeps its place in its thing's own space: what a formula, a skeleton or a morph does to a thing in between isn't
// seen here, nor is a copy among more than sight.h's most.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/schema.h"

namespace palladion::daemon::lint {

struct Motion {
  struct Step {
    std::int64_t frame = 0;    // to the one after it
    float picture = 0;         // widths a second; NaN where nothing is seen at any place
    float part = 0;            // the fastest one's; 0 for none
    std::int32_t which = -1;   // of `parts`
  };
  struct Part {
    std::string name, where;   // as lint calls it; "scene.py:88", or nothing
  };
  std::vector<Step> steps;     // one for each frame but the last, or evenly fewer of a long scene
  std::vector<Part> parts;
};

Motion motion(const schema::Composition& composition, const eval::SceneEvaluator& evaluator);

}  // namespace palladion::daemon::lint
