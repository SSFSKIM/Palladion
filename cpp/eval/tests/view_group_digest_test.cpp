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
  // every frame's snapshot, at one shutter step and at 2 and 8, were trunk 7ec39866's, before the member,
  // recorded on the CPU build machine; the blurred frames' moved when a shutter's steps came to stand in the
  // middle of their parts. The frame keys are digested apart: each key hashes its
  // snapshot's canonical encoding, which holds a presence byte for every member of a Draw2D, the
  // absent scene map's included (ir/hash.h), so every key moves once with the member, as with any
  // member added to the snapshot; pinned as of the last member added, a stroke's widths (schema 49).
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
  EXPECT_EQ(sharp.snapshots, "34970ed936af4c9eed552957fee7ac244e2e8f5742a18d53d6389688aee27d72");
  EXPECT_EQ(sharp.keys, "118fdcd0ff136e23ab3ba5311e6052f21abaa8fa9a4c25a619fc63bb60abb204");
  EXPECT_EQ(blurred.snapshots, "8c15532d89416f8a2b07c189015f833add50be98bd3699d1e791920fea35da91");
  EXPECT_EQ(blurred.keys, "0528380aecb080e44252a8d32bab31a9ddf130efd655307aa7951503bf58677f");
}

}  // namespace
}  // namespace palladion::eval::test
