// Solids that go through each other while the film runs (GOES_THROUGH). An author who looks at stills and sheets is seen to
// miss it: it lasts a few frames, somewhere at the side of what the shot is about.
//
// Reported: two solids that stood apart, and then one comes out on the other side of the other, where the camera sees it.
// That is, over a thirtieth of a second at least:
// - they meet in an unbroken line that is seen, kThroughLine of the picture's height long;
// - the line goes round more than half of each of them: on both it runs along faces that look opposite ways. A foot on the
//   ground, a paw on a cheek, a man in a seat and a molecule on its receptor meet along one side of the larger one. A sheet
//   without thickness has both sides wherever it is;
// - it is deep: moving one of them by a fiftieth of the picture's height would not free it;
// - they move against the faces of one of them, not along those of both, as an axle in its bearing does;
// - they do not end at rest in each other, and do not stay so for more than four seconds: what arrives there, or works
//   there as gears do, is meant to be there.
// Not looked at: what one sees through, or a Cutter opens; ground, sea and other sheets that face up everywhere, into which things go; and one
// against another of more than a thousand copies, such as blades of grass.
#pragma once
#include <cstdint>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "solids.h"

namespace palladion::daemon::lint {

inline constexpr double kThroughLine = .04;

struct Through {
  SolidKey a, b;                     // a is the smaller one
  std::int64_t first = 0, last = 0;  // the frames between which one sees them cross
  std::int64_t worst = 0;
  double line = 0, deep = 0;  // there, of the picture's height
  double x = 0, y = 0;        // where, in heights of the picture from its middle, y up
};

/// Pairs of solids, the worst first.
std::vector<Through> through(const ir::Container& package, const eval::SceneEvaluator& evaluator);

}  // namespace palladion::daemon::lint
