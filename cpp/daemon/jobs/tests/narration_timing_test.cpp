// The lowering proposed for a narration's cue (C1, K9.b): a pin at a word is a Constraint from
// the narration leaf's start to the pinned interval's start with lo = hi = the word's offset
// rounded to whole frames. Checks that K1's solve places it on the grid when the narration
// itself starts at a solved, non-constant time, and what it does with an offset that is not a
// whole number of frames.
#include <gtest/gtest.h>

#include "palladion/daemon/jobs/build.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace jobs = palladion::daemon::jobs;
namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;

namespace {

struct Solved {
  std::int64_t start, end;
};

// root = Parallel(Sequential(hold, narration), Sequential(lead, pinned), gate): the narration
// waits for `gate` (2 s) to end, so its start is decided by the solve, not by a constant.
std::optional<std::vector<Solved>> solve(std::int64_t offset, ir::Diagnostics& d, std::uint32_t* narr,
                                         std::uint32_t* pinned) {
  et::Package p(30);
  const std::int64_t F = p.frame;  // Flicks per frame
  const std::uint32_t hold = p.elastic(F * 37 / 3, "hold");             // prefers 12.33 frames
  *narr = p.fixed(F * 151, "narration");                               // the audio, rounded up
  const std::uint32_t lead = p.elastic(F * 5, "lead");
  *pinned = p.frames(10, "pinned");
  const std::uint32_t gate = p.frames(60, "gate");
  const std::uint32_t a = p.seq({hold, *narr}), b = p.seq({lead, *pinned});
  p.t().root = p.par({a, b, gate});
  p.constrain(et::end(gate), et::start(*narr), 0, et::kUnboundedHi, "after the gate");
  p.constrain(et::start(*narr), et::start(*pinned), offset, offset, "at the word");
  auto built = jobs::build_package(p.wire(), d);
  if (!built) return std::nullopt;
  auto c = ir::parse_container(built->file, ir::Verify::Structure, d);
  std::vector<Solved> out;
  for (const auto* s : *c->package()->baked()->solved()) out.push_back({s->start(), s->end()});
  return out;
}

TEST(NarrationCueLowering, WholeFrameOffsetFromASolvedStart) {
  ir::Diagnostics d;
  std::uint32_t narr = 0, pinned = 0;
  const std::int64_t F = palladion::eval::kFlicksPerSecond / 30;
  // A word at 1.517 s: 45.51 frames, rounded to 46 before it is written.
  const std::int64_t word = palladion::eval::kFlicksPerSecond * 1517 / 1000;
  const std::int64_t rounded = (word + F / 2) / F * F;
  auto s = solve(rounded, d, &narr, &pinned);
  ASSERT_TRUE(s) << et::messages(d);
  EXPECT_EQ((*s)[narr].start, 60) << "the narration waits for the gate";
  EXPECT_EQ((*s)[narr].end - (*s)[narr].start, 151);
  EXPECT_EQ((*s)[pinned].start, 60 + 46) << "the pin sits at the word's nearest frame after the narration's start";
}

TEST(NarrationCueLowering, OffsetNotAWholeFrame) {
  ir::Diagnostics d;
  std::uint32_t narr = 0, pinned = 0;
  const std::int64_t word = palladion::eval::kFlicksPerSecond * 1517 / 1000;  // 45.51 frames, unrounded
  // The solve does not round a hard bound for the lowering: it refuses, naming the constraint.
  EXPECT_FALSE(solve(word, d, &narr, &pinned));
  EXPECT_TRUE(d.contains("GRID_INFEASIBLE")) << et::messages(d);
  EXPECT_NE(et::messages(d).find("not a whole number of frames"), std::string::npos) << et::messages(d);
}

}  // namespace
