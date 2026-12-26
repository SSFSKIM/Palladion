// C1's condition on the layout stage (C3 V8): a package in which no container item has a
// non-identity constant base Rotation, Angle or Scale, laid out from the same measurements,
// bakes the same `baked.layout` as K9's stage at 0b7d42e2. The condition is on the stage, not
// on what the typesetting library measures: each fixture's equations take fixed extents,
// those the library measured for K9's stage (kK9Extents, written over the typeset stage's
// results before layout), so a better typeset measurement moves nothing here; the library's
// measurements are the typeset tests' to pin. Each fixture's boxes below were baked by that
// stage and are compared exactly, bit for bit as doubles, in order: a box that moves by its
// last bit fails here. Never re-record them; a fixture that has to move under its fixed
// measurements is a finding for the report.
//
// One ruled exception (C1, V8's stage part 2): a nested container's `baseline` is its true first
// baseline, where K9's stage wrote min.y. Two values moved for it and nothing else did, each
// marked below with K9's value: NestedColumnInARow's column (its first square's bottom edge) and
// GridHoldingARowOfTexts's row (its first text's baseline). PythonTimelineGrid's row keeps its
// value: its first text has no depth, so its baseline is the row's bottom edge.
#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cinttypes>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

#include <map>
#include <optional>

#include "layout_fixtures.h"
#include "palladion/ir/build.h"

namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace jt = palladion::daemon::jobs::test;
namespace S = palladion::schema;

namespace {

struct Box {
  std::uint32_t node;
  std::int64_t frame;
  double min_x, min_y, max_x, max_y, origin_x, origin_y, baseline;
};

std::string hex(double v) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%a", v);
  return buf;
}

std::string row(const Box& b) {
  return "{" + std::to_string(b.node) + ", " + std::to_string(b.frame) + ", " + hex(b.min_x) + ", " + hex(b.min_y) +
         ", " + hex(b.max_x) + ", " + hex(b.max_y) + ", " + hex(b.origin_x) + ", " + hex(b.origin_y) + ", " +
         hex(b.baseline) + "},";
}

bool same(double a, double b) { return std::bit_cast<std::uint64_t>(a) == std::bit_cast<std::uint64_t>(b); }

// Each fixture equation's typeset box as the library measured it for K9's stage, in em
// (width, height, depth, the library's single precision): the extents the layout stage is
// pinned under.
const std::map<std::string, std::array<float, 3>> kK9Extents = {
    {"x^2 + y_1", {3.1810443f, 0.877692f, 0.205f}},
    {"(\\sum_{k=1}^{n} k^2)", {3.3988667f, 1.4657f, 1.1098f}},
    {"\\frac{a}{b} + y_1", {2.9297445f, 1.119f, 0.697f}},
    {"e^{i\\pi} + 1 = 0", {4.8476f, 0.876992f, 0.083f}},
    {"x", {0.572f, 0.442f, 0.011f}},
    {"\\int_0^1 f(t)\\,dt", {4.3986335f, 1.5785803f, 0.9249996f}},
    {"y = mx + c", {4.965f, 0.583f, 0.205f}},
};

// build_package's stages with its default options, and, when `fixed`, every equation's typeset
// box set to its kK9Extents entry (times its font size, as the typeset stage scales the
// library's em) before the layout stage. Unfixed, it is build_package itself
// (TheFixedBuildIsBuildPackageWithoutTheOverride holds it there).
std::optional<jt::Laid> build_fixed(et::Package& p, ir::Diagnostics& d, bool fixed = true) {
  const palladion::daemon::jobs::BuildOptions options;
  const std::vector<std::uint8_t> wire = p.wire();
  std::optional<ir::PackageBuild> b = ir::PackageBuild::from_wire(wire, d);
  if (!b || !ir::validate_stage(*b, d) || !palladion::daemon::jobs::typeset_stage(*b, d)) return std::nullopt;
  const S::Baked* baked = b->view().baked();
  if (fixed && baked && baked->typeset() && baked->typeset()->size() > 0) {  // object() only when there is a box to set
    S::ScenePackageT& pkg = b->object();
    for (auto& r : pkg.baked->typeset) {
      const auto* eq = pkg.composition->nodes[r->node]->kind.AsEquation();
      if (!eq) continue;
      const auto it = kK9Extents.find(eq->source);
      EXPECT_NE(it, kK9Extents.end()) << "no fixed extent for " << eq->source;
      if (it == kK9Extents.end() || !eq->style) return std::nullopt;
      const double em = eq->style->font_size;
      r->width = em * double(it->second[0]);
      r->height = em * double(it->second[1]);
      r->depth = em * double(it->second[2]);
    }
  }
  if (!palladion::daemon::jobs::glyph_stage(*b, d) || !ir::solve_stage(*b, d) || !ir::resolve_stage(*b, d) ||
      !palladion::daemon::jobs::layout_stage(*b, d) || !ir::bake_stage(*b, d, options.threads) || !ir::light_stage(*b, d, options.threads) ||
      !palladion::daemon::jobs::blob_stage(*b, options.blob_root, d) || !ir::entity_stage(*b, d))
    return std::nullopt;
  auto built = b->finish(d);
  if (!built) return std::nullopt;
  jt::Laid l;
  l.file = std::move(built->file);
  auto c = ir::parse_container(l.file, ir::Verify::Full, d);
  if (!c) return std::nullopt;
  l.c = std::make_unique<ir::Container>(std::move(*c));
  return l;
}

void expect_baked(et::Package& p, const std::vector<Box>& expected) {
  ir::Diagnostics d;
  auto l = build_fixed(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  std::vector<Box> got;
  if (const auto* layout = l->baked().layout())
    for (const S::LayoutBox* b : *layout)
      got.push_back({b->node(), b->frame(), b->min()->x(), b->min()->y(), b->max()->x(), b->max()->y(),
                     b->origin()->x(), b->origin()->y(), b->baseline()});
  std::size_t i = 0;
  for (; i < got.size() && i < expected.size(); ++i) {
    const Box &g = got[i], &e = expected[i];
    if (g.node != e.node || g.frame != e.frame || !same(g.min_x, e.min_x) || !same(g.min_y, e.min_y) ||
        !same(g.max_x, e.max_x) || !same(g.max_y, e.max_y) || !same(g.origin_x, e.origin_x) ||
        !same(g.origin_y, e.origin_y) || !same(g.baseline, e.baseline))
      break;
  }
  if (i < got.size() || i < expected.size()) {
    std::string table;
    for (const Box& g : got) table += "    " + row(g) + "\n";
    ADD_FAILURE() << "baked.layout differs from K9's stage from box " << i << " on (of " << expected.size()
                  << " expected); the boxes baked now:\n"
                  << table;
  }
}

// Each fixture is one of the stage's own tests at 0b7d42e2 (layout_test.cpp), one of the
// Python suite's container trees exactly as the SDK emits them, a variant of those, or a scene
// that exercises what the stage did not measure then (a translation, a transform that is an
// expression of time, an identity written as a constant), which must still bake the same.
// (src/layout.cpp is the same file at 0b7d42e2 and at acc279bf.)

TEST(LayoutBytes, RowOfBoxes) {  // layout_test.cpp: RowOfBoxesCentredOnTheContainer
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
  p.path(row, et::unit_square());
  p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(3)});
  expect_baked(p, {
    {2, 0, -0x1.2p+1, -0x1p+0, -0x1p-2, 0x1p+0, -0x1.4p+0, 0x0p+0, -0x1p+0},
    {3, 0, 0x1p-2, -0x1p+0, 0x1.2p+1, 0x1p+0, 0x1.4p+0, 0x0p+0, -0x1p+0},
  });
}

TEST(LayoutBytes, EquationAboveASquare) {  // layout_test.cpp: TypesetItemsSitOnTheirBaseline
  et::Package p;
  const std::uint32_t col = jt::flex(p, 0, et::constant({0.25}), S::FlexAlign::Start, S::FlexDirection::Column);
  jt::equation(p, col, "x^2 + y_1", 0.5);
  p.path(col, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  expect_baked(p, {
    {2, 0, -0x1p+0, 0x1.b56a5ap-1, 0x1.2e58ecp-1, 0x1.654ad4p+0, -0x1p+0, 0x1.e9e53cp-1, 0x1.e9e53cp-1},
    {3, 0, -0x1p+0, -0x1.654ad3p+0, 0x1p+0, 0x1.356a5ap-1, 0x0p+0, -0x1.952b4cp-2, -0x1.654ad3p+0},
  });
}

TEST(LayoutBytes, SweptGap) {  // layout_test.cpp: TimeVaryingGapGivesAPosePerChange
  et::Package p(10);
  const ev::E gap = 0.1 * ev::floor(2.0 * p.b.time());
  const std::uint32_t row = jt::flex(p, 0, et::expr({gap.id}));
  p.path(row, et::unit_square());
  p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(14)});
  expect_baked(p, {
    {2, 0, -0x1p+1, -0x1p+0, 0x0p+0, 0x1p+0, -0x1p+0, 0x0p+0, -0x1p+0},
    {2, 5, -0x1.066666p+1, -0x1p+0, -0x1.99998p-5, 0x1p+0, -0x1.0cccccp+0, 0x0p+0, -0x1p+0},
    {2, 10, -0x1.0cccccp+1, -0x1p+0, -0x1.99998p-4, 0x1p+0, -0x1.199998p+0, 0x0p+0, -0x1p+0},
    {3, 0, 0x0p+0, -0x1p+0, 0x1p+1, 0x1p+0, 0x1p+0, 0x0p+0, -0x1p+0},
    {3, 5, 0x1.99998p-5, -0x1p+0, 0x1.066666p+1, 0x1p+0, 0x1.0cccccp+0, 0x0p+0, -0x1p+0},
    {3, 10, 0x1.9999cp-4, -0x1p+0, 0x1.0ccccep+1, 0x1p+0, 0x1.19999cp+0, 0x0p+0, -0x1p+0},
  });
}

TEST(LayoutBytes, NestedColumnInARow) {  // layout_test.cpp: ContainerWithoutSweptInputsMakesOnePose
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t inner = jt::flex(p, row, et::constant({0.1}), S::FlexAlign::Center, S::FlexDirection::Column);
  p.path(inner, et::unit_square());
  p.path(inner, et::unit_square());
  p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(30)});
  expect_baked(p, {
    {2, 0, -0x1p+1, -0x1.066666p+1, 0x0p+0, 0x1.066666p+1, -0x1p+0, 0x0p+0, 0x1.99998p-5},  // K9: -0x1.066666p+1
    {3, 0, -0x1p+0, 0x1.99998p-5, 0x1p+0, 0x1.066666p+1, 0x0p+0, 0x1.0cccccp+0, 0x1.99998p-5},
    {4, 0, -0x1p+0, -0x1.066666p+1, 0x1p+0, -0x1.99998p-5, 0x0p+0, -0x1.0cccccp+0, -0x1.066666p+1},
    {5, 0, 0x0p+0, -0x1p+0, 0x1p+1, 0x1p+0, 0x1p+0, 0x0p+0, -0x1p+0},
  });
}

TEST(LayoutBytes, WrapWithoutAWidth) {  // layout_test.cpp: WrapWithoutAWidthIsAWarning
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  p.pkg->composition->nodes[row]->kind.AsFlexContainer()->wrap = true;
  p.path(row, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  expect_baked(p, {
    {2, 0, -0x1p+0, -0x1p+0, 0x1p+0, 0x1p+0, 0x0p+0, 0x0p+0, -0x1p+0},
  });
}

// A variant of the Python suite's row (below): centred items.
TEST(LayoutBytes, RowOfTwoTexts) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.2}));
  p.base(row, S::PropertyId::Translation, et::constant({0, -2, 0}));
  jt::text(p, row, "p");
  jt::text(p, row, "q");
  p.t().root = p.seq({p.frames(1)});
  expect_baked(p, {
    {2, 0, -0x1.d867c2p-2, -0x1.d242e8p-3, -0x1.735eep-4, 0x1.d242e8p-3, -0x1.d867c2p-2, -0x1.d242e8p-3, -0x1.d242e8p-3},
    {3, 0, 0x1.bfd458p-4, -0x1.d242e8p-3, 0x1.d867c6p-2, 0x1.d242e8p-3, 0x1.bfd458p-4, -0x1.d242e8p-3, -0x1.d242e8p-3},
  });
}

// A variant of the Python suite's grid (below): gaps, centred items and a second cell.
TEST(LayoutBytes, GridHoldingARowOfTexts) {
  et::Package p;
  const std::uint32_t g = jt::grid(p, 0, 2, 0, et::constant({0.25}), et::constant({0.25}));
  const std::uint32_t row = jt::flex(p, g, et::constant({0.25}));
  jt::text(p, row, "a");
  jt::text(p, row, "b");
  jt::equation(p, g, "(\\sum_{k=1}^{n} k^2)");
  p.t().root = p.seq({p.frames(1)});
  expect_baked(p, {
    {2, 0, -0x1.72d3a8p+0, -0x1.486ebp-1, -0x1.fa694p-2, 0x1.486ebp-1, -0x1.f16df8p-1, 0x0p+0, -0x1.d242e8p-3},  // K9: -0x1.486ebp-1
    {3, 0, -0x1.e872bp-2, -0x1.d242e8p-3, -0x1.263ab4p-3, 0x1.d242e8p-3, -0x1.e872bp-2, -0x1.d242e8p-3, -0x1.d242e8p-3},
    {4, 0, 0x1.b38aap-4, -0x1.d242e8p-3, 0x1.e872b2p-2, 0x1.d242e8p-3, 0x1.b38aap-4, -0x1.d242e8p-3, -0x1.d242e8p-3},
    {5, 0, -0x1.f4d28p-3, -0x1.486ebp-1, 0x1.72d3a8p+0, 0x1.486ebp-1, -0x1.f4d28p-3, -0x1.6b148519d2bbp-4, -0x1.6b148519d2bbp-4},
  });
}

// The Python suite's container trees exactly as the SDK emits them (members, defaults, keys,
// children and the Text style properties, read from a dump of each scene's wire): Flex's
// default align and justify are "start", Grid's gaps 0. These two were recorded from the stage
// at acc279bf (src/layout.cpp of that commit built into this test).
void python_text(et::Package& p, std::uint32_t parent, std::string source) {
  const std::uint32_t t = jt::text(p, parent, std::move(source));
  p.base(t, S::PropertyId::FillColor, et::constant({1, 1, 1}));
  p.base(t, S::PropertyId::FillOpacity, et::constant({1}));
  p.base(t, S::PropertyId::StrokeColor, et::constant({1, 1, 1}));
  p.base(t, S::PropertyId::StrokeWidth, et::constant({0}));
}

// python/palladion/timeline/tests/test_contract_build.py:
// Flex(Text("p"), Text("q"), gap=0.2, key="row").shift(DOWN * 2)
TEST(LayoutBytes, PythonContractBuildRow) {
  et::Package p(30);
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.2}), S::FlexAlign::Start);
  p.pkg->composition->nodes[row]->key = "row";
  p.base(row, S::PropertyId::Translation, et::constant({0, -2, 0}));
  python_text(p, row, "p");
  python_text(p, row, "q");
  p.t().root = p.seq({p.frames(1)});
  expect_baked(p, {
    {2, 0, -0x1.d867c2p-2, -0x1.d242e8p-3, -0x1.735eep-4, 0x1.d242e8p-3, -0x1.d867c2p-2, -0x1.d242e8p-3, -0x1.d242e8p-3},
    {3, 0, 0x1.bfd458p-4, -0x1.d242e8p-3, 0x1.d867c6p-2, 0x1.d242e8p-3, 0x1.bfd458p-4, -0x1.d242e8p-3, -0x1.d242e8p-3},
  });
}

// python/palladion/timeline/tests/test_timeline.py:
// Grid(Flex(Text("a"), Text("b"), gap=0.25, key="row"), columns=2, key="grid"): one occupied
// cell and an empty auto column.
TEST(LayoutBytes, PythonTimelineGrid) {
  et::Package p(30);
  const std::uint32_t g = jt::grid(p, 0, 2, 0, et::constant({0}), et::constant({0}));
  p.pkg->composition->nodes[g]->key = "grid";
  const std::uint32_t row = jt::flex(p, g, et::constant({0.25}), S::FlexAlign::Start);
  p.pkg->composition->nodes[row]->key = "row";
  python_text(p, row, "a");
  python_text(p, row, "b");
  p.t().root = p.seq({p.frames(1)});
  expect_baked(p, {
    {2, 0, -0x1.e872bp-2, -0x1.d242e8p-3, 0x1.e872bp-2, 0x1.d242e8p-3, 0x0p+0, 0x0p+0, -0x1.d242e8p-3},
    {3, 0, -0x1.e872bp-2, -0x1.d242e8p-3, -0x1.263ab4p-3, 0x1.d242e8p-3, -0x1.e872bp-2, -0x1.d242e8p-3, -0x1.d242e8p-3},
    {4, 0, 0x1.b38aap-4, -0x1.d242e8p-3, 0x1.e872b2p-2, 0x1.d242e8p-3, 0x1.b38aap-4, -0x1.d242e8p-3, -0x1.d242e8p-3},
  });
}

// Three root containers in one package, each its own tree: typeset items of awkward sizes in
// a row aligned to the end with padding, a stretched column, and a 2 by 2 grid.
et::Package mixed_items_in_three_roots() {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.3}), S::FlexAlign::End, S::FlexDirection::Row,
                                     et::constant({0.1}));
  jt::text(p, row, "Gauss", 0.3);
  jt::equation(p, row, "\\frac{a}{b} + y_1");
  p.path(row, et::unit_square());
  jt::text(p, row, "fig", jt::kTextEm * 1.3, 700, true);
  const std::uint32_t col = jt::flex(p, 0, et::constant({0.15}), S::FlexAlign::Stretch, S::FlexDirection::Column);
  jt::text(p, col, "a longer line of text");
  p.path(col, et::unit_square());
  jt::equation(p, col, "e^{i\\pi} + 1 = 0", 0.7);
  const std::uint32_t g = jt::grid(p, 0, 2, 2, et::constant({0.4}), et::constant({0.1}));
  jt::equation(p, g, "x");
  jt::text(p, g, "Wide label");
  p.path(g, et::unit_square());
  jt::equation(p, g, "\\int_0^1 f(t)\\,dt");
  p.t().root = p.seq({p.frames(1)});
  return p;
}

TEST(LayoutBytes, MixedItemsInThreeRoots) {
  et::Package p = mixed_items_in_three_roots();
  expect_baked(p, {
    {2, 0, -0x1.8c5f033p+1, -0x1.ffffff8p-1, -0x1.276ae43p+1, -0x1.971758p-1, -0x1.8c5f033p+1, -0x1.ffffff6666666p-1, -0x1.ffffff6666666p-1},
    {3, 0, -0x1.01047ep+1, -0x1.fffffep-1, -0x1.18db9p-1, -0x1.86bap-4, -0x1.01047ep+1, -0x1.4e3c0da0ff0b2p-1, -0x1.4e3c0da0ff0b2p-1},
    {4, 0, -0x1.fd07ep-3, -0x1.ffffff4p-1, 0x1.c05f04p+0, 0x1.0000006p+0, 0x1.80be08p-1, 0x1.8p-26, -0x1.ffffff4p-1},
    {5, 0, 0x1.0695e8p+1, -0x1p+0, 0x1.8c5f05p+1, -0x1.9f32a8p-2, 0x1.0695e8p+1, -0x1p+0, -0x1p+0},
    {7, 0, -0x1.6f87dap+1, 0x1.4221f2p+0, 0x1.6f87dap+1, 0x1.b6b2acp+0, -0x1.6f87dap+1, 0x1.4221f2p+0, 0x1.4221f2p+0},
    {8, 0, -0x1.6f87dap+1, -0x1.c888e8p-1, -0x1.be1f68p-1, 0x1.1bbb8cp+0, -0x1.df0fb4p+0, 0x1.bbb8cp-4, -0x1.c888e8p-1},
    {9, 0, -0x1.6f87dap+1, -0x1.b6b2afp+0, 0x1.0b41d8p-1, -0x1.0aaadcp+0, -0x1.6f87dap+1, -0x1.a7d30acccccccp+0, -0x1.a7d30acccccccp+0},
    {11, 0, -0x1.631d5cp+1, 0x1.0d50b78p+0, -0x1.3ea4b94p+1, 0x1.47152ap+0, -0x1.631d5cp+1, 0x1.0eb7d16c1320dp+0, 0x1.0eb7d16c1320dp+0},
    {12, 0, -0x1.7f514p-2, 0x1.a508ep-1, 0x1.631d5ap+1, 0x1.47152ap+0, -0x1.7f514p-2, 0x1.a508ep-1, 0x1.a508ep-1},
    {13, 0, -0x1.631d5cp+1, -0x1.47152ap+0, -0x1.8c757p-1, 0x1.71d5acp-1, -0x1.c63ab8p+0, -0x1.1c54a8p-2, -0x1.47152ap+0},
    {14, 0, -0x1.7f514p-2, -0x1.0caff4p-1, 0x1.d117ap+0, 0x1.71d5acp-1, -0x1.7f514p-2, -0x1.062d4ae113728p-4, -0x1.062d4ae113728p-4},
  });
}

// The fixtures' build bypasses build_package to set the extents; without the override it makes
// build_package's file, byte for byte, so a stage build_package adds or reorders fails here
// rather than leaving the fixtures green on the old sequence.
TEST(LayoutBytes, TheFixedBuildIsBuildPackageWithoutTheOverride) {
  et::Package p = mixed_items_in_three_roots();
  ir::Diagnostics d;
  const auto ours = build_fixed(p, d, false);
  const auto theirs = jt::build(p, d);
  ASSERT_TRUE(ours && theirs) << et::messages(d);
  EXPECT_TRUE(ours->file == theirs->file) << "build_fixed's stages are no longer build_package's";
}

// What the measured linear part leaves alone: a translation (never measured), a scale or turn
// that is an expression of time (identity for the layout), and identities written as constants.
TEST(LayoutBytes, TranslationsExpressionsAndConstantIdentities) {
  et::Package p;
  const ev::E t = p.b.time();
  const ev::E grow = 1.0 + 0.5 * t;
  const ev::E one = p.b.constant(1.0);
  const ev::E turn = 0.1 * t;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.2}));
  const std::uint32_t a = p.path(row, et::unit_square());
  p.base(a, S::PropertyId::Scale, et::expr({grow.id, grow.id, one.id}));
  const std::uint32_t b = jt::text(p, row, "turns");
  p.base(b, S::PropertyId::Angle, et::expr({turn.id}));
  const std::uint32_t c = p.path(row, et::unit_square());
  p.base(c, S::PropertyId::Translation, et::constant({1, 2, 0}));
  const std::uint32_t e = p.path(row, et::unit_square());
  p.base(e, S::PropertyId::Rotation, et::constant({0, 0, 0, 1}));
  p.base(e, S::PropertyId::Angle, et::constant({0}));
  p.base(e, S::PropertyId::Scale, et::constant({1, 1, 1}));
  const std::uint32_t f = jt::equation(p, row, "y = mx + c");
  p.base(f, S::PropertyId::Translation, et::constant({0, 0.5, 0}));
  p.base(f, S::PropertyId::Scale, et::expr({grow.id, grow.id, grow.id}));
  p.t().root = p.seq({p.frames(5)});
  expect_baked(p, {
    {2, 0, -0x1.598856p+2, -0x1p+0, -0x1.b310acp+1, 0x1p+0, -0x1.198856p+2, 0x0p+0, -0x1p+0},
    {3, 0, -0x1.997712p+1, -0x1.d242e8p-3, -0x1.ac9d96p+0, 0x1.d242e8p-3, -0x1.997712p+1, -0x1.d242e8p-3, -0x1.d242e8p-3},
    {4, 0, -0x1.796a64p+0, -0x1p+0, 0x1.0d2b38p-1, 0x1p+0, -0x1.e5a99p-2, 0x0p+0, -0x1p+0},
    {5, 0, 0x1.73919p-1, -0x1p+0, 0x1.5ce464p+1, 0x1p+0, 0x1.b9c8c8p+0, 0x0p+0, -0x1p+0},
    {6, 0, 0x1.767dfcp+1, -0x1.91f2dcp-3, 0x1.598852p+2, 0x1.91f2ep-3, 0x1.767dfcp+1, -0x1.81a036c1320d4p-4, -0x1.81a036c1320d4p-4},
  });
}

}  // namespace
