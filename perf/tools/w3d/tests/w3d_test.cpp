// W-3d's snapshots are valid frames of the one encoding (palladion/ir/snapshot.h), with S3's draws,
// a card per label, the resources they name, and per-step vectors that move where the scene moves.
#include <gtest/gtest.h>

#include "palladion/ir/schema.h"
#include "palladion/ir/snapshot.h"
#include "palladion/perf/w3d.h"

namespace S = palladion::schema;
namespace w3d = palladion::perf::w3d;

TEST(W3d, EverySnapshotIsValidAndNamesOnlyItsResources) {
  w3d::Options o;
  o.frames = 3;
  const w3d::Workload w(o);
  const w3d::Summary& s = w.summary();
  EXPECT_EQ(s.draws, 13u);
  EXPECT_EQ(s.translucent_draws, 8u);
  EXPECT_EQ(s.cards, 9u);
  EXPECT_GT(s.glyphs, 40u);
  EXPECT_GT(s.triangles_translucent, 900'000u);
  for (uint32_t f = 0; f < o.frames; ++f) {
    const std::vector<uint8_t> bytes = w.snapshot(f);
    const palladion::ir::Diagnostics d = palladion::ir::validate_snapshot(bytes, o.steps);
    ASSERT_FALSE(d.has_errors()) << "frame " << f << ": " << (d.items().empty() ? "" : d.items()[0].message);
    const S::FrameSnapshot& snap = *flatbuffers::GetRoot<S::FrameSnapshot>(bytes.data());
    EXPECT_EQ(snap.view()->steps()->size(), o.steps) << "the camera orbits";
    EXPECT_EQ(snap.overlay()->steps()->size(), o.steps) << "the progress bar grows";
    ASSERT_EQ(snap.tier1()->draws()->size(), s.draws);
    EXPECT_EQ(snap.tier1()->draws()->Get(0)->model()->size(), 1u) << "the ground holds still";
    EXPECT_EQ(snap.tier1()->draws()->Get(4)->model()->size(), o.steps) << "the emissive sphere moves";
    ASSERT_EQ(snap.tier1()->cards()->size(), s.cards);
    for (const S::InWorldCard* c : *snap.tier1()->cards()) EXPECT_EQ(c->plane()->size(), o.steps) << "the cards face the camera";
    auto named = [&](const S::Hash256* h) {
      palladion::ir::Hash k;
      std::memcpy(k.bytes.data(), h->bytes()->data(), 32);
      return w.resources().count(k) == 1;
    };
    for (const S::Tier1Draw* d : *snap.tier1()->draws()) EXPECT_TRUE(named(d->geometry_as_MeshGeometry()->mesh()));
    for (const S::InWorldCard* c : *snap.tier1()->cards())
      for (const S::Draw2D* g : *c->draws()) EXPECT_TRUE(named(g->geometry_as_PathGeometry()->path()));
  }
  EXPECT_NE(w.snapshot(0), w.snapshot(1));
}
