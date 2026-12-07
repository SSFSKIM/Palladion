// The build job's stages without a daemon: a composed equation and text typeset into the
// package in frame units, the library's refusals as registered diagnostics with the node's
// source line, and the call counter FD3's closure is shown by.
#include <gtest/gtest.h>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "scene_build.h"

namespace jobs = palladion::daemon::jobs;
namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;

namespace {

std::uint32_t typeset_node(et::Package& p, bool math, std::string source, double size, std::uint32_t line = 0) {
  S::TextStyleT style;
  style.font_size = size;
  style.weight = 400;
  S::NodeKindUnion k;
  if (math) {
    S::EquationT e;
    e.source = std::move(source);
    e.style = std::make_unique<S::TextStyleT>(style);
    k.Set(std::move(e));
  } else {
    S::TextT t;
    t.source = std::move(source);
    t.style = std::make_unique<S::TextStyleT>(style);
    k.Set(std::move(t));
  }
  const std::uint32_t n = p.add(std::move(k), 0, math ? "MathTex" : "Text");
  if (line) p.pkg->composition->nodes[n]->provenance = et::at_line(line);
  return n;
}

et::Package scene(double size) {
  et::Package p;
  typeset_node(p, true, "e^{i\\pi} + 1 = 0", size);
  typeset_node(p, false, "A composed label", size);
  p.t().root = p.seq({p.frames(2)});
  return p;
}

std::optional<ir::BuiltPackage> build(et::Package& p, ir::Diagnostics& d) {
  return jobs::build_package(p.wire(), d);
}

TEST(BuildJob, TypesetsIntoFrameUnits) {
  ir::Diagnostics d;
  et::Package small = scene(0.5), large = scene(1.0);
  const std::uint64_t before = jobs::typeset_calls();
  auto a = build(small, d);
  ASSERT_TRUE(a) << et::messages(d);
  auto b = build(large, d);
  ASSERT_TRUE(b) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), before + 2) << "one batch a build";

  auto ca = ir::parse_container(a->file, ir::Verify::Full, d);
  auto cb = ir::parse_container(b->file, ir::Verify::Full, d);
  ASSERT_TRUE(ca && cb);
  const auto* ta = ca->package()->baked()->typeset();
  const auto* tb = cb->package()->baked()->typeset();
  ASSERT_TRUE(ta && tb);
  ASSERT_EQ(ta->size(), 2u);
  for (std::uint32_t i = 0; i < 2; ++i) {
    EXPECT_GT(ta->Get(i)->width(), 0);
    EXPECT_DOUBLE_EQ(tb->Get(i)->width(), 2 * ta->Get(i)->width());
    EXPECT_DOUBLE_EQ(tb->Get(i)->height(), 2 * ta->Get(i)->height());
  }
  // The package renders with no typesetting: the evaluator draws the outline resources.
  auto e = palladion::eval::SceneEvaluator::create(*cb, d);
  ASSERT_TRUE(e) << et::messages(d);
  const palladion::eval::EvaluatedScene s = e->evaluate(0);
  for (std::uint32_t node : {1u, 2u}) {
    EXPECT_EQ(s.nodes[node].geometry.kind, palladion::eval::NodeGeometry::Kind::PathResource);
    EXPECT_FALSE(s.nodes[node].bounds.empty());
  }
  // The equation's ink is about as wide as the box the library reported for it.
  const double ink = s.nodes[1].bounds.max[0] - s.nodes[1].bounds.min[0];
  EXPECT_NEAR(ink, tb->Get(0)->width(), 0.2 * tb->Get(0)->width());
}

TEST(BuildJob, RefusalNamesNodeAndLine) {
  et::Package p;
  typeset_node(p, true, "x + \\text{\xe4\xb8\xad}", 1.0, 42);  // a CJK character in \text{}
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  EXPECT_FALSE(build(p, d));
  ASSERT_TRUE(d.contains("TYPESET_GLYPH")) << et::messages(d);
  const ir::Diagnostic& x = d.items().front();
  EXPECT_EQ(x.line, 42u);
  EXPECT_NE(x.node_id, 0u);
  EXPECT_NE(x.message.find("PLD_TS_ERR_GLYPH"), std::string::npos) << x.message;
}

TEST(BuildJob, SceneWithoutTextMakesNoCall) {
  et::Package p;
  p.path(0, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  const std::uint64_t before = jobs::typeset_calls();
  EXPECT_TRUE(build(p, d)) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), before);
}

}  // namespace
