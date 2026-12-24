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
  // every frame's snapshot at 1, 2 and 8 shutter steps is trunk 7ec39866's, before the member,
  // recorded on the CPU build machine. The frame keys are digested apart: each key hashes its
  // snapshot's canonical encoding, which holds a presence byte for every member of a Draw2D, the
  // absent scene map's included (ir/hash.h), so every key moves once with the member, as with any
  // member added to the snapshot (trunk's: 0ac0798c5c43f1ea1454bb8a9e2794b38f50e30e134033f6068a531653c8373f);
  // pinned as of the last member added, a draw's brightness (schema 46). The package's bytes hold the schema version, which moves at the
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
  EXPECT_EQ(snapshots, "a818fe16580bfab7003c17ede2d4a003131f36fc379d167181ec4d9108da9c8e");
  EXPECT_EQ(keys, "87462bad0e185f08141bea50f235bd9648f56f8dbc3396f4a66a44392d239829");
}

}  // namespace
}  // namespace palladion::eval::test
