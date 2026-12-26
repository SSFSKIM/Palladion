// C3 V1's view group: a scene with no view group keeps every snapshot byte it had before
// Composition.view_group and Draw2D.scene_map existed.
#include <gtest/gtest.h>

#include <cstdio>

#include "palladion/ir/hash.h"
#include "view_group_scene.h"

namespace palladion::eval::test {
namespace {

TEST(ViewGroup, WithoutAViewGroupTheSnapshotsAreUnchanged) {
  // The content of view_group_scene.h under a plain group, no view group named. The digests of
  // every frame's snapshot, at one shutter step and at 2 and 8, were trunk 7ec39866's, before the member, until
  // its curve came to be drawn in cubics; recorded on the CPU build machine. The blurred frames' moved again when a
  // shutter's steps came to stand in the middle of their parts. The frame keys are digested apart: each key hashes its
  // snapshot's canonical encoding, which holds a presence byte for every member of a Draw2D, the
  // absent scene map's included (ir/hash.h), so every key moves once with the member, as with any
  // member added to the snapshot; pinned as of the last member added, the lamps that a draw has to do with (schema 70).
  // The package's bytes hold the schema version, which moves at the slot: printed, compared by hand.
  // Schema 41 moved both once: a frame without light holds no environment, and the view holds its look.
  Package s;
  const std::uint32_t group = s.group();
  s.base(group, S::PropertyId::Translation, constant({0.25, -0.125, 0}));
  ViewContent c = view_content(s, group, group);
  auto b = build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const FramesDigest sharp = digest_of_frames(*e, {1}), blurred = digest_of_frames(*e, {2, 8});
  std::printf("view-group-less digests: sharp %s, keys %s; blurred %s, keys %s (package %s, schema version %u)\n", sharp.snapshots.c_str(),
              sharp.keys.c_str(), blurred.snapshots.c_str(), blurred.keys.c_str(), ir::blake3(b->file).hex().c_str(),
              b->container->package()->schema_version());
  EXPECT_EQ(sharp.snapshots, "49d190704473e8294b9532d6cd15b769ac6afe9538185da0f4756415b32dffef");
  EXPECT_EQ(sharp.keys, "560b1091f04f7883cbd9e4b42454c486a3f209e42492f73f1c13ded44b63e4e3");
  EXPECT_EQ(blurred.snapshots, "fd97444cd888a9dc0473124558784f933a7aa1b8894ec8fbdfa1a6c9773320e6");
  EXPECT_EQ(blurred.keys, "b074c2c064bb912b48100e206f61e0bdb61067ca54ac3837d10411f8c0daa0af");
}

}  // namespace
}  // namespace palladion::eval::test
