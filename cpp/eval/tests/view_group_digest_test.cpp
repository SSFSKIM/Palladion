// C3 V1's view group: a scene with no view group keeps every snapshot byte it had before
// Composition.view_group and Draw2D.scene_map existed.
#include <gtest/gtest.h>

#include <cstdio>

#include "palladion/ir/hash.h"
#include "view_group_scene.h"

namespace palladion::eval::test {
namespace {

TEST(ViewGroup, WithoutAViewGroupTheSnapshotsAreUnchanged) {
  // The content of view_group_scene.h under a plain group, no view group named. The digest of
  // every frame's snapshot at 1, 2 and 8 shutter steps was trunk 7ec39866's, before the member, until
  // its curve came to be drawn in cubics; recorded on the CPU build machine. The frame keys are digested apart: each key hashes its
  // snapshot's canonical encoding, which holds a presence byte for every member of a Draw2D, the
  // absent scene map's included (ir/hash.h), so every key moves once with the member, as with any
  // member added to the snapshot (trunk's: 0ac0798c5c43f1ea1454bb8a9e2794b38f50e30e134033f6068a531653c8373f);
  // pinned as of the last member added, a stroke's widths (schema 49). The package's bytes hold the schema version, which moves at the
  // slot: printed, compared by hand.
  // Schema 41 moved both once: a frame without light holds no environment, and the view holds its look.
  Package s;
  const std::uint32_t group = s.group();
  s.base(group, S::PropertyId::Translation, constant({0.25, -0.125, 0}));
  ViewContent c = view_content(s, group, group);
  auto b = build_typeset(s, [&](ir::PackageBuild& pb) { c.glyphs.typeset(pb); });
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EverySnapshot all = every_snapshot(*e);
  const std::string snapshots = ir::blake3(all.snapshots).hex(), keys = ir::blake3(all.keys).hex();
  std::printf("view-group-less digests: snapshots %s, keys %s (package %s, schema version %u)\n", snapshots.c_str(),
              keys.c_str(), ir::blake3(b->file).hex().c_str(), b->container->package()->schema_version());
  EXPECT_EQ(snapshots, "9b27a77b53656d9c595a38e803e928ff82a9d5f3993d58ab10ab241bda3f09e9");
  EXPECT_EQ(keys, "a8246faf1db0ac210d21cbce1778bef485f2d9c28bfcd0b7217d540cfb4b8c9a");
}

}  // namespace
}  // namespace palladion::eval::test
