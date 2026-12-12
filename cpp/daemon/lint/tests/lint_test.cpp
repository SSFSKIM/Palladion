// OFF_FRAME over a composed scene, and the layout dump's fields.
#include <gtest/gtest.h>

#include <set>

#include "hand_glyphs.h"
#include "palladion/daemon/lint/lint.h"
#include "scene_build.h"

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;
namespace lint = palladion::daemon::lint;

namespace {

struct Fixture {
  std::unique_ptr<et::Built> built;
  std::optional<palladion::eval::SceneEvaluator> evaluator;
};

// A square sliding in from far left over six frames (wholly outside the frame for frames 0-3),
// holding for six; and a second one always inside.
Fixture slide_in() {
  et::Package p;
  const std::uint32_t a = p.path(0, et::unit_square());
  p.pkg->composition->nodes[a]->provenance = et::at_line(77);
  p.pkg->composition->nodes[a]->key = "seeded";
  p.path(0, et::unit_square());
  const std::uint32_t slide = p.frames(6), hold = p.frames(6);
  p.t().root = p.seq({slide, hold});
  p.tween(a, S::PropertyId::Translation, slide, et::constant({-20, 0, 0}), et::constant({0, 0, 0}));
  Fixture f;
  f.built = et::build(p);
  f.evaluator = et::evaluator(*f.built);
  return f;
}

TEST(Lint, OffFrameNamesNodeLineAndFrames) {
  Fixture f = slide_in();
  ir::Diagnostics d;
  lint::lint(*f.built->container, *f.evaluator, d);
  ASSERT_EQ(d.items().size(), 1u) << et::messages(d);
  const ir::Diagnostic& x = d.items()[0];
  EXPECT_EQ(x.code->code, "OFF_FRAME");
  EXPECT_EQ(x.severity(), ir::Severity::Warning);
  EXPECT_FALSE(d.has_errors());
  EXPECT_EQ(x.line, 77u);
  EXPECT_NE(x.node_id, 0u);
  EXPECT_NE(x.message.find("from frame 0 to frame 3"), std::string::npos) << x.message;
  ASSERT_TRUE(x.time_start && x.time_end);
  EXPECT_EQ(*x.time_start, 0);
  EXPECT_EQ(*x.time_end, f.evaluator->grid().frame_start(4));
}

TEST(Lint, HiddenOrTransparentIsNotOffFrame) {
  et::Package p;
  const std::uint32_t a = p.path(0, et::unit_square());
  p.base(a, S::PropertyId::Translation, et::constant({-30, 0, 0}));
  p.base(a, S::PropertyId::Opacity, et::constant({0}));
  p.t().root = p.seq({p.frames(2)});
  auto built = et::build(p);
  auto e = et::evaluator(*built);
  ir::Diagnostics d;
  lint::lint(*built->container, *e, d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
}

TEST(Lint, LayoutDumpNamesEntitiesAndBounds) {
  Fixture f = slide_in();
  const std::int64_t frames[] = {0, 8};
  const std::string dump = lint::layout_dump(*f.built->container, *f.evaluator, frames);
  EXPECT_NE(dump.find("\"format\": \"palladion.layout/0\""), std::string::npos);
  EXPECT_NE(dump.find("\"key\": \"seeded\""), std::string::npos);
  EXPECT_NE(dump.find("\"line\": 77"), std::string::npos);
  EXPECT_NE(dump.find("\"entity\": 2"), std::string::npos);  // node 1, the seeded square
  EXPECT_NE(dump.find("[-21, -1, 0, -19, 1, 0]"), std::string::npos) << dump;  // frame 0's bounds
  EXPECT_NE(dump.find("[-1, -1, 0, 1, 1, 0]"), std::string::npos);
}

TEST(Lint, LayoutDumpNamesTheEntityAFramesEntityBufferHoldsForEachNode) {
  // Glyph nodes' entity entries carry their item (C3 AD9): the dump names, for every node, the
  // entity its draws carry in a frame, a glyph's included, and every other node keeps entry i + 1.
  et::Package p;
  p.t().root = p.seq({p.frames(2)});
  const et::HandEquation h = et::three_items(p, true);
  auto built = et::build_typeset(p, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  ASSERT_TRUE(built);
  auto e = et::evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t frames[] = {0};
  const std::string dump = lint::layout_dump(*built->container, *e, frames);
  std::vector<std::uint32_t> dumped;  // node order
  for (std::size_t at = dump.find("{\"entity\": "); at != std::string::npos; at = dump.find("{\"entity\": ", at + 1))
    dumped.push_back(std::uint32_t(std::stoul(dump.substr(at + 11))));
  const auto* nodes = built->container->package()->composition()->nodes();
  ASSERT_EQ(dumped.size(), nodes->size()) << dump;
  std::set<std::uint32_t> drawn;
  for (const S::OverlayStep* st : *et::root(et::snapshot_of(*e, 0)).overlay()->steps())
    if (st->draws())
      for (const S::Draw2D* d : *st->draws()) drawn.insert(d->entity());
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    EXPECT_EQ(dumped[i], e->entity(i)) << "node " << i;
    if (nodes->Get(i)->kind_type() == S::NodeKind::Glyph) {
      EXPECT_NE(dumped[i], 0u) << "glyph node " << i;
      EXPECT_TRUE(drawn.count(dumped[i])) << "glyph node " << i << " dumps entity " << dumped[i];
    } else {
      EXPECT_EQ(dumped[i], i + 1) << "node " << i;
    }
  }
  EXPECT_EQ(h.glyphs.size(), 3u);
}

TEST(Lint, LayoutDumpNamesEachNodesZIndexAndPaintRank) {
  // Paint order among siblings is (z_index, paint_rank), then node order: the dump states both.
  et::Package p;
  const std::uint32_t a = p.path(0, et::unit_square());
  const std::uint32_t b = p.path(0, et::unit_square());
  p.base(a, S::PropertyId::ZIndex, et::constant({1.5}));
  p.base(a, S::PropertyId::PaintRank, et::constant({7}));
  p.base(b, S::PropertyId::PaintRank, et::constant({-2.25}));
  p.t().root = p.seq({p.frames(2)});
  auto built = et::build(p);
  ASSERT_TRUE(built);
  auto e = et::evaluator(*built);
  ASSERT_TRUE(e);
  const std::int64_t frames[] = {0};
  const std::string dump = lint::layout_dump(*built->container, *e, frames);
  EXPECT_NE(dump.find("\"z_index\": 1.5, \"paint_rank\": 7, \"opacity\""), std::string::npos) << dump;
  EXPECT_NE(dump.find("\"z_index\": 0, \"paint_rank\": -2.25, \"opacity\""), std::string::npos) << dump;
}

}  // namespace
