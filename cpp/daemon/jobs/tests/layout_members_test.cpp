// The layout members (src/layout.cpp's header, "The members"): a container's own size, a grid's
// padding, tracks, areas and alignment, an item's members, and the flow. Each expected box is
// derived in the test from CSS's rules for the same tree, whose leaves are sized boxes; lengths
// compare to 1e-5, the library's single precision at these sizes. Boxes are in the container's
// coordinates, y up, the container's border box centred on its origin.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>

#include "layout_css.h"
#include "layout_fixtures.h"

namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace jobs = palladion::daemon::jobs;
namespace jt = palladion::daemon::jobs::test;
namespace lc = palladion::daemon::jobs::layout;
namespace S = palladion::schema;

namespace {

constexpr double kTol = 1e-5;

// A w by h rectangle centred on its local origin.
std::vector<std::uint8_t> rect(double w, double h) {
  using V = S::PathVerb;
  return et::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                       {-w / 2, -h / 2, w / 2, -h / 2, w / 2, h / 2, -w / 2, h / 2});
}

S::LayoutItemT& item(et::Package& p, std::uint32_t node) {
  auto& li = p.pkg->composition->nodes[node]->layout_item;
  if (!li) li = std::make_unique<S::LayoutItemT>();
  return *li;
}
S::FlexContainerT& flex_of(et::Package& p, std::uint32_t node) {
  return *p.pkg->composition->nodes[node]->kind.AsFlexContainer();
}
S::GridContainerT& grid_of(et::Package& p, std::uint32_t node) {
  return *p.pkg->composition->nodes[node]->kind.AsGridContainer();
}
void track(std::vector<std::unique_ptr<S::GridTrackT>>& tracks, S::TrackSizing sizing, double value = 0) {
  auto t = std::make_unique<S::GridTrackT>();
  t->sizing = sizing;
  t->value = value;
  tracks.push_back(std::move(t));
}

// The box written for `node` at frame 0, as [x0, y0, x1, y1].
void expect_box(const jt::Laid& l, std::uint32_t node, std::array<double, 4> want, std::size_t pose = 0) {
  const auto boxes = l.of(node);
  ASSERT_GT(boxes.size(), pose) << "node " << node;
  const S::LayoutBox& b = *boxes[pose];
  const std::array<double, 4> got{b.min()->x(), b.min()->y(), b.max()->x(), b.max()->y()};
  for (int k = 0; k < 4; ++k) EXPECT_NEAR(got[k], want[k], kTol) << "node " << node << ", bound " << k;
}

// A sized item's extent sits at its box's start: a centred w by h rectangle's origin is w/2 to
// the right of the box's left edge and h/2 below its top.
void expect_origin(const jt::Laid& l, std::uint32_t node, double x, double y, std::size_t pose = 0) {
  const S::LayoutBox& b = *l.of(node).at(pose);
  EXPECT_NEAR(b.origin()->x(), x, kTol) << "node " << node;
  EXPECT_NEAR(b.origin()->y(), y, kTol) << "node " << node;
}

std::optional<jt::Laid> built(et::Package& p) {
  ir::Diagnostics d;
  auto l = jt::build(p, d);
  EXPECT_TRUE(l) << et::messages(d);
  EXPECT_FALSE(d.contains("FLEX_WRAP_NO_WIDTH")) << et::messages(d);
  return l;
}

// The card grid: columns `auto 1fr`, areas "title title" / "eq note" / "eq caption" (the title
// across both columns, the equation down two rows), width 10, padding 0.5, column gap 0.5, row
// gap 0.25; the title a Text, the equation an Equation, the note a 1 by 1 and the caption a 2 by
// 0.5 rectangle. CSS: the content box is 9 wide; the auto column takes the equation's width w
// (the only item in it alone; the title spans the flexible column, so it does not size it), and
// 1fr the rest, 9 - w - 0.5. No row tracks are stated, so the areas' three rows are auto: the
// title's height th, then the note's 1 and the caption's 0.5 (the equation, eh tall, fits in
// 1 + 0.25 + 0.5, so it adds nothing). The grid is 0.5 + th + 0.25 + 1 + 0.25 + 0.5 + 0.5 tall,
// centred, and each sized item sits at the start of its area (align and justify_items Start:
// CSS's `normal`).
TEST(LayoutMembers, CardGridWithTracksAreasGapAndPadding) {
  et::Package p;
  const std::uint32_t g = jt::grid(p, 0, 0, 0, et::constant({0.5}), et::constant({0.25}));
  S::GridContainerT& gc = grid_of(p, g);
  gc.width = et::constant({10});
  gc.padding = et::constant({0.5});
  track(gc.column_tracks, S::TrackSizing::Auto);
  track(gc.column_tracks, S::TrackSizing::Fraction, 1);
  gc.areas = {"title title", "eq    note", "eq caption"};
  const std::uint32_t title = jt::text(p, g, "Gauss");
  const std::uint32_t eq = jt::equation(p, g, "x^2");
  const std::uint32_t note = p.path(g, rect(1, 1));
  const std::uint32_t caption = p.path(g, rect(2, 0.5));
  item(p, title).area = "title";
  item(p, eq).area = "eq";
  item(p, note).area = "note";
  item(p, caption).area = "caption";
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  const S::TypesetResult &tt = *l->typeset(title), &te = *l->typeset(eq);
  const double th = tt.height() + tt.depth(), w = te.width(), eh = te.height() + te.depth();
  ASSERT_LT(eh, 1.75) << "the fixture's equation fits in the two rows it spans";
  const double height = 0.5 + th + 0.25 + 1 + 0.25 + 0.5 + 0.5;
  const double top = height / 2 - 0.5;            // the content box's top
  const double c1 = -4.5, c2 = -4.5 + w + 0.5;      // the columns' left edges
  const double r2 = top - th - 0.25, r3 = r2 - 1 - 0.25;  // rows 2 and 3's tops
  expect_box(*l, title, {c1, top - th, c1 + tt.width(), top});
  expect_box(*l, eq, {c1, r2 - eh, c1 + w, r2});
  expect_box(*l, note, {c2, r2 - 1, c2 + 1, r2});
  expect_box(*l, caption, {c2, r3 - 0.5, c2 + 2, r3});
  expect_origin(*l, note, c2 + 0.5, r2 - 0.5);
}

// A column with a height wraps (its main axis is vertical): height 5, gap 0.5, justify and
// align center; items A 2 by 2, B 1 by 2, C 2 by 2. CSS: line 1 holds A and B (2 + 0.5 + 2 = 4.5
// <= 5), C wraps to line 2. The lines are 2 wide (B's 1 is centred in line 1's 2) with the gap
// between them: the column is 4.5 by 5, x in [-2.25, 2.25], y in [-2.5, 2.5]. Line 1's free 0.5
// is split about it (0.25 at the top), line 2's free 3 (1.5 at the top).
TEST(LayoutMembers, ColumnWithAHeightWrapsAndAlignsItsLines) {
  et::Package p;
  const std::uint32_t col = jt::flex(p, 0, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Column);
  flex_of(p, col).wrap = true;
  flex_of(p, col).justify = S::FlexJustify::Center;
  flex_of(p, col).height = et::constant({5});
  const std::uint32_t a = p.path(col, rect(2, 2)), b = p.path(col, rect(1, 2)), c = p.path(col, rect(2, 2));
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, a, {-2.25, 0.25, -0.25, 2.25});
  expect_box(*l, b, {-1.75, -2.25, -0.75, -0.25});
  expect_box(*l, c, {0.25, -1, 2.25, 1});
}

// An item out of the flow has no box and is not measured (a camera out of the flow is no
// refusal); the others close up: two 2 by 2 squares with a gap of 0.5 are [-2.25, -0.25] and
// [0.25, 2.25]. A nested row out of the flow is laid out as a root container of its own: no box,
// its two squares at [-2, 0] and [0, 2] about its own origin.
TEST(LayoutMembers, AnItemOutOfTheFlowHasNoBox) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
  const std::uint32_t a = p.path(row, rect(2, 2));
  const std::uint32_t out = p.path(row, rect(7, 7));
  item(p, out).in_flow = false;
  const std::uint32_t cam = p.camera(row);
  item(p, cam).in_flow = false;
  const std::uint32_t inner = jt::flex(p, row, et::constant({0}));
  item(p, inner).in_flow = false;
  const std::uint32_t i1 = p.path(inner, rect(2, 2)), i2 = p.path(inner, rect(2, 2));
  const std::uint32_t c = p.path(row, rect(2, 2));
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  EXPECT_TRUE(l->of(out).empty());
  EXPECT_TRUE(l->of(cam).empty());
  EXPECT_TRUE(l->of(inner).empty());
  expect_box(*l, a, {-2.25, -1, -0.25, 1});
  expect_box(*l, c, {0.25, -1, 2.25, 1});
  expect_box(*l, i1, {-2, -1, 0, 1});
  expect_box(*l, i2, {0, -1, 2, 1});
}

// The flow is ordered by `order`, then node order: a (order 1), b (0), c (-1) lay out as c, b, a,
// three 2-wide squares in a gapless row: [-3, -1], [-1, 1], [1, 3].
TEST(LayoutMembers, OrderReordersTheFlow) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t a = p.path(row, rect(2, 2)), b = p.path(row, rect(2, 2)), c = p.path(row, rect(2, 2));
  item(p, a).order = 1;
  item(p, c).order = -1;
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, c, {-3, -1, -1, 1});
  expect_box(*l, b, {-1, -1, 1, 1});
  expect_box(*l, a, {1, -1, 3, 1});
}

// grow shares the free main-axis space: a column 10 tall holds two 2 by 2 squares with grow 1 and
// 3, so the free 6 goes 1.5 and 4.5: boxes 3.5 and 6.5 tall, [1.5, 5] and [-5, 1.5]. Each square
// sits at the start of its box: its origin 1 right of the box's left edge and 1 below its top.
TEST(LayoutMembers, GrowSharesTheFreeSpace) {
  et::Package p;
  const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
  flex_of(p, col).height = et::constant({10});
  const std::uint32_t a = p.path(col, rect(2, 2)), b = p.path(col, rect(2, 2));
  item(p, a).grow = 1;
  item(p, b).grow = 3;
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, a, {-1, 1.5, 1, 5});
  expect_box(*l, b, {-1, -5, 1, 1.5});
  expect_origin(*l, a, 0, 4);
  expect_origin(*l, b, 0, 0.5);
}

// shrink: a column 3 tall holds two 2 by 2 squares, a with shrink 1 and b with the default 0. The
// overflow of 1 is taken from a alone (a sized box has no content, so no automatic minimum): a's
// box is 1 tall, [0.5, 1.5], b's [-1.5, 0.5]. a's square sits at its box's start and overflows
// it downward: its origin is 1 below the box's top, at 0.5.
TEST(LayoutMembers, ShrinkTakesTheOverflowFromTheItemsThatShrink) {
  et::Package p;
  const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
  flex_of(p, col).height = et::constant({3});
  const std::uint32_t a = p.path(col, rect(2, 2)), b = p.path(col, rect(2, 2));
  item(p, a).shrink = 1;
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, a, {-1, 0.5, 1, 1.5});
  expect_box(*l, b, {-1, -1.5, 1, 0.5});
  expect_origin(*l, a, 0, 0.5);
}

// basis is the main size before growing and shrinking: in a row sized to its items, a 2 by 2
// square with basis 3 takes a 3-wide box beside a plain one: 5 wide, [-2.5, 0.5] and [0.5, 2.5].
TEST(LayoutMembers, BasisSetsTheMainSize) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t a = p.path(row, rect(2, 2)), b = p.path(row, rect(2, 2));
  item(p, a).basis = et::constant({3});
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, a, {-2.5, -1, 0.5, 1});
  expect_box(*l, b, {0.5, -1, 2.5, 1});
  expect_origin(*l, a, -1.5, 0);
}

// Self-alignment in a flex row aligned to the start: a 2 by 4 rectangle makes the line 4 tall
// (y in [-2, 2]); b (align_self End) sits at the bottom, c (Center) in the middle, and d
// (Stretch) at the start, since a sized box has a definite height and CSS stretches only an auto
// one. Each 2 wide, gapless: x from -4.
TEST(LayoutMembers, AlignSelfInARow) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start);
  const std::uint32_t a = p.path(row, rect(2, 4)), b = p.path(row, rect(2, 2)), c = p.path(row, rect(2, 2)),
                      e = p.path(row, rect(2, 2));
  item(p, b).align_self = S::ItemAlign::End;
  item(p, c).align_self = S::ItemAlign::Center;
  item(p, e).align_self = S::ItemAlign::Stretch;
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, a, {-4, -2, -2, 2});
  expect_box(*l, b, {-2, -2, 0, 0});
  expect_box(*l, c, {0, -1, 2, 1});
  expect_box(*l, e, {2, 0, 4, 2});
}

// A grid's own alignment and an item's: two fixed columns of 4 and one fixed row of 4 (the grid
// 8 by 4, x in [-4, 4], y in [-2, 2]), align Center and justify_items End. a, with neither of its
// own, is at the end of cell 1 ([-4, 0]) and centred in the row: [-2, 0] x [-1, 1]. b states
// justify_self Start and align_self End: at the start of cell 2 and the row's bottom, [0, 2] x
// [-2, 0].
TEST(LayoutMembers, GridAlignmentAndSelfAlignment) {
  et::Package p;
  const std::uint32_t g = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
  S::GridContainerT& gc = grid_of(p, g);
  track(gc.column_tracks, S::TrackSizing::Fixed, 4);
  track(gc.column_tracks, S::TrackSizing::Fixed, 4);
  track(gc.row_tracks, S::TrackSizing::Fixed, 4);
  gc.align = S::FlexAlign::Center;
  gc.justify_items = S::FlexAlign::End;
  const std::uint32_t a = p.path(g, rect(2, 2)), b = p.path(g, rect(2, 2));
  item(p, b).justify_self = S::ItemAlign::Start;
  item(p, b).align_self = S::ItemAlign::End;
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, a, {-2, -1, 0, 1});
  expect_box(*l, b, {0, -2, 2, 0});
}

// Placement by lines and spans: three fixed columns and rows of 1 (the grid 3 by 3, centred).
// b at column 2, row 2, spanning two columns, justified to the end of its two cells: x in
// [0.5, 1.5] (not [-0.5, 0.5], where one column would put it). d at column 1, row 2, spanning two
// rows, aligned to their end: y in [-1.5, -0.5]. a and c are placed automatically, after the
// placed items, row-major: cells (1, 1) and (2, 1).
TEST(LayoutMembers, GridPlacementByLinesAndSpans) {
  et::Package p;
  const std::uint32_t g = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
  S::GridContainerT& gc = grid_of(p, g);
  for (int i = 0; i < 3; ++i) {
    track(gc.column_tracks, S::TrackSizing::Fixed, 1);
    track(gc.row_tracks, S::TrackSizing::Fixed, 1);
  }
  const std::uint32_t a = p.path(g, rect(1, 1)), b = p.path(g, rect(1, 1)), c = p.path(g, rect(1, 1)),
                      e = p.path(g, rect(1, 1));
  S::LayoutItemT& ib = item(p, b);
  ib.column = 2, ib.row = 2, ib.column_span = 2, ib.justify_self = S::ItemAlign::End;
  S::LayoutItemT& ie = item(p, e);
  ie.column = 1, ie.row = 2, ie.row_span = 2, ie.align_self = S::ItemAlign::End;
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, a, {-1.5, 0.5, -0.5, 1.5});
  expect_box(*l, c, {-0.5, 0.5, 0.5, 1.5});
  expect_box(*l, b, {0.5, -0.5, 1.5, 0.5});
  expect_box(*l, e, {-1.5, -1.5, -0.5, -0.5});
}

// Beyond the stated tracks a grid adds auto tracks (CSS's implicit tracks). One fixed column of 3
// and a column gap of 0.5: a in column 1, b placed at column 3 adds column 2 (empty, auto: 0) and
// column 3 (auto: b's 2). 3 + 0.5 + 0 + 0.5 + 2 = 6 wide: a at [-3, -1], b at [1, 3]; one implicit
// auto row, 2 tall. An area beyond the tracks does the same: one fixed column of 3 and areas
// "x y" make column 2 auto, sized by y's 2: 5 wide, x's 1 by 1 at [-2.5, -1.5] at the top of the
// row (2 tall, y's), y at [0.5, 2.5].
TEST(LayoutMembers, ImplicitTracksBeyondTheStatedOnes) {
  et::Package p;
  const std::uint32_t g = jt::grid(p, 0, 0, 0, et::constant({0.5}), et::constant({0}));
  track(grid_of(p, g).column_tracks, S::TrackSizing::Fixed, 3);
  const std::uint32_t a = p.path(g, rect(2, 2)), b = p.path(g, rect(2, 2));
  item(p, b).column = 3;
  const std::uint32_t h = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
  track(grid_of(p, h).column_tracks, S::TrackSizing::Fixed, 3);
  grid_of(p, h).areas = {"x y"};
  const std::uint32_t x = p.path(h, rect(1, 1)), y = p.path(h, rect(2, 2));
  item(p, x).area = "x";
  item(p, y).area = "y";
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, a, {-3, -1, -1, 1});
  expect_box(*l, b, {1, -1, 3, 1});
  expect_box(*l, x, {-2.5, 0, -1.5, 1});
  expect_box(*l, y, {0.5, -1, 2.5, 1});
}

// Lengths that are expressions of time are swept as gap is, with a pose where one changes, and
// each root container is solved only at its own poses (C1's per-root key poses count every swept
// input, a container's and its items'). At 10 fps over 14 frames:
// - a grid of two 1fr columns whose width is 4 + floor(2 t) (4, 5, 6 from frames 0, 5, 10): a's
//   1 by 1 sits at the start of column 1, x0 = -width / 2, so it has a box at each of the three
//   poses; b sits at the start of column 2, x0 = 0, at every width, so it has one box;
// - a row whose item a2 has width 1 + 0.5 floor(t + 0.25) (1, then 1.5 from frame 8): two poses,
//   b2 moving by 0.25 at frame 8 (the row is centred);
// - a still row: one tree. Six trees in all, one call.
TEST(LayoutMembers, TimeVaryingWidthsGiveAPosePerChange) {
  et::Package p(10);
  auto& eb = p.b;
  const ev::E width = 4.0 + ev::floor(2.0 * eb.time());
  const std::uint32_t g = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
  grid_of(p, g).width = et::expr({width.id});
  track(grid_of(p, g).column_tracks, S::TrackSizing::Fraction, 1);
  track(grid_of(p, g).column_tracks, S::TrackSizing::Fraction, 1);
  const std::uint32_t a = p.path(g, rect(1, 1)), b = p.path(g, rect(1, 1));
  const ev::E w2 = 1.0 + 0.5 * ev::floor(eb.time() + 0.25);
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t a2 = p.path(row, rect(1, 1)), b2 = p.path(row, rect(1, 1));
  item(p, a2).width = et::expr({w2.id});
  const std::uint32_t still = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t s = p.path(still, rect(1, 1));
  p.t().root = p.seq({p.frames(14)});
  ir::Diagnostics d;
  const std::uint64_t calls = jobs::typeset_calls(), trees = jobs::layout_trees();
  auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), calls + 1);
  EXPECT_EQ(jobs::layout_trees(), trees + 6);
  const auto pa = l->of(a);
  ASSERT_EQ(pa.size(), 3u);
  EXPECT_EQ(pa[1]->frame(), 5);
  EXPECT_EQ(pa[2]->frame(), 10);
  for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(pa[k]->min()->x(), -(4.0 + double(k)) / 2, kTol);
  ASSERT_EQ(l->of(b).size(), 1u);
  expect_box(*l, b, {0, -0.5, 1, 0.5});
  const auto pb2 = l->of(b2);
  ASSERT_EQ(pb2.size(), 2u);
  EXPECT_EQ(pb2[1]->frame(), 8);
  EXPECT_NEAR(pb2[0]->min()->x(), 0, kTol);       // 2 wide: [-1, 0] and [0, 1]
  EXPECT_NEAR(pb2[1]->min()->x(), 0.25, kTol);    // 2.5 wide: [-1.25, 0.25] and [0.25, 1.25]
  EXPECT_NEAR(l->of(a2)[1]->max()->x() - l->of(a2)[1]->min()->x(), 1.5, kTol);
  EXPECT_EQ(l->of(s).size(), 1u);
}

// Nested containers with sizes. In a grid of two auto columns, a row 3 tall (FlexContainer.height,
// align center) holds a 2 by 2 square, beside a 2 by 2 square: the row's stated height is not
// stretched, so the grid is 4 by 3; the row's box is [-2, 0] x [-1.5, 1.5], its square centred in
// it ([-1, 1]^2 about the row's origin), and the second square at the start of its cell, [0, 2] x
// [-0.5, 1.5]. In a row aligned to the start, a grid 3 wide with padding 0.25 holding a 1 by 1
// square (3 by 1.5 in its own coordinates) and scaled 2 takes 6 by 3, beside a 2 by 2 square:
// [-4, 2] x [-1.5, 1.5] and [2, 4] x [-0.5, 1.5]; inside it the square is at the start of its
// content box, [-1.25, -0.25] x [-0.5, 0.5].
TEST(LayoutMembers, NestedContainersWithSizes) {
  et::Package p;
  const std::uint32_t g = jt::grid(p, 0, 2, 0, et::constant({0}), et::constant({0}));
  const std::uint32_t row = jt::flex(p, g, et::constant({0}));
  flex_of(p, row).height = et::constant({3});
  const std::uint32_t in_row = p.path(row, rect(2, 2));
  const std::uint32_t beside = p.path(g, rect(2, 2));
  const std::uint32_t outer = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start);
  const std::uint32_t inner = jt::grid(p, outer, 1, 0, et::constant({0}), et::constant({0}));
  grid_of(p, inner).width = et::constant({3});
  grid_of(p, inner).padding = et::constant({0.25});
  p.base(inner, S::PropertyId::Scale, et::constant({2, 2, 2}));
  const std::uint32_t in_grid = p.path(inner, rect(1, 1));
  const std::uint32_t next = p.path(outer, rect(2, 2));
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, row, {-2, -1.5, 0, 1.5});
  expect_box(*l, in_row, {-1, -1, 1, 1});
  expect_box(*l, beside, {0, -0.5, 2, 1.5});
  expect_box(*l, inner, {-4, -1.5, 2, 1.5});
  expect_box(*l, in_grid, {-1.25, -0.5, -0.25, 0.5});
  expect_box(*l, next, {2, -0.5, 4, 1.5});
}

// An item's width and height are the box it is given in its container's coordinates, whatever
// its measured linear part. A 3 by 1 rectangle turned a quarter covers 1 by 3 (x in [-0.5, 0.5],
// y in [-1.5, 1.5] about its origin); given 4 by 4 alone in a row its box is [-2, 2]^2, and its
// extent sits at the box's start: the origin 0.5 right of the left edge and 1.5 below the top.
TEST(LayoutMembers, AnItemsSizeIsTheBoxItIsGiven) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  const std::uint32_t r = p.path(row, rect(3, 1));
  p.base(r, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
  item(p, r).width = et::constant({4});
  item(p, r).height = et::constant({4});
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, r, {-2, -2, 2, 2});
  expect_origin(*l, r, -1.5, 0.5);
}

// The grammar of areas, checked before anything reaches the request (the schema owner's
// condition): CSS's rows of names and dots.
TEST(LayoutMembers, CssAreaRowsAreAccepted) {
  const std::vector<std::string> rows{"title title", "eq note", "eq  caption"};
  EXPECT_EQ(lc::check_areas(rows), std::nullopt);
  EXPECT_TRUE(lc::has_area(rows, "caption"));
  EXPECT_FALSE(lc::has_area(rows, "foot"));
  EXPECT_EQ(lc::check_areas(std::vector<std::string>{"a . b", "a ... b"}), std::nullopt);
}

TEST(LayoutMembers, WhatCssRefusesInAreasIsRefusedWithWhatIsWrong) {
  auto bad = [](std::vector<std::string> rows) { return lc::check_areas(rows).value_or(""); };
  EXPECT_NE(bad({"a b", "a"}).find("every row names every column"), std::string::npos);
  EXPECT_NE(bad({"a b", "b a"}).find("not one rectangle"), std::string::npos);
  EXPECT_NE(bad({"a a", "a b"}).find("not one rectangle"), std::string::npos);
  EXPECT_NE(bad({""}).find("empty"), std::string::npos);
  for (const char* row : {"a; display: none", "a\"b", "a'b c", "1a b", "a\tb", "a/b", "a:b", "a b}", "\xc3\xa9 b"})
    EXPECT_NE(bad({row}).find("not an area name"), std::string::npos) << row;
}

TEST(LayoutMembers, AnAreaNameIsAnIdentifier) {
  for (const char* ok : {"a", "_x", "main-2", "Title_1"}) EXPECT_TRUE(lc::area_name(ok)) << ok;
  for (const char* no : {"", "2a", "-a", "a b", "a;", ".", "a.b"}) EXPECT_FALSE(lc::area_name(no)) << no;
}

// Malformed areas, and an item naming an area its grid does not have, are refused naming the
// node, before the library is called.
TEST(LayoutMembers, MalformedAreasAndAnUnknownAreaAreRefused) {
  auto refused = [](std::vector<std::string> areas, std::string area, std::uint32_t& named) {
    et::Package p;
    const std::uint32_t g = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
    grid_of(p, g).areas = std::move(areas);
    const std::uint32_t a = p.path(g, rect(1, 1));
    if (!area.empty()) item(p, a).area = area;
    named = area.empty() ? g : a;
    p.t().root = p.seq({p.frames(1)});
    ir::Diagnostics d;
    const std::uint64_t calls = jobs::typeset_calls();
    EXPECT_FALSE(jt::build(p, d));
    EXPECT_EQ(jobs::typeset_calls(), calls);
    return d;
  };
  std::uint32_t node = 0;
  for (const auto& [areas, why] : {std::pair{std::vector<std::string>{"a b", "a"}, "every row names every column"},
                                   std::pair{std::vector<std::string>{"a\"; display: none; \"b"}, "not an area name"}}) {
    const ir::Diagnostics d = refused(areas, "", node);
    ASSERT_TRUE(d.contains("LAYOUT_AREAS_INVALID")) << et::messages(d);
    const std::string m = et::messages(d);
    EXPECT_NE(m.find("Grid (node " + std::to_string(node) + ")"), std::string::npos) << m;
    EXPECT_NE(m.find(why), std::string::npos) << m;
  }
  const ir::Diagnostics d = refused({"a b"}, "c", node);
  ASSERT_TRUE(d.contains("LAYOUT_AREAS_INVALID")) << et::messages(d);
  EXPECT_NE(et::messages(d).find("Path (node " + std::to_string(node) + "): its LayoutItem.area \"c\""),
            std::string::npos)
      << et::messages(d);
}

// A size is finite and not negative at every key pose: a grid whose width is 2 - t (10 fps, 30
// frames) is refused at frame 21, where it is first below 0, naming the node.
TEST(LayoutMembers, ANegativeSizeIsRefused) {
  et::Package p(10);
  const ev::E width = 2.0 - p.b.time();
  const std::uint32_t g = jt::grid(p, 0, 1, 0, et::constant({0}), et::constant({0}));
  grid_of(p, g).width = et::expr({width.id});
  p.path(g, rect(1, 1));
  p.t().root = p.seq({p.frames(30)});
  ir::Diagnostics d;
  EXPECT_FALSE(jt::build(p, d));
  EXPECT_NE(et::messages(d).find("Grid (node " + std::to_string(g) + "): its GridContainer.width is -0.1 at frame 21"),
            std::string::npos)
      << et::messages(d);
}

}  // namespace

namespace {

// A nested container's LayoutBox.baseline is its true first baseline, in its parent's
// coordinates, where the library aligns it: in a row aligned on baselines, a text and a nested row
// share one line, which is the text's origin and the nested row's reported baseline. The nested
// row (aligned to the start, so none of its items is aligned on baselines) takes its first item's:
// its small text's baseline, which, moved by the row's origin, lands on the line too, near the
// row's top (its square makes it 2 tall), far from its bottom edge.
TEST(LayoutMembers, ANestedContainersBaselineIsItsFirstBaseline) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.25}), S::FlexAlign::Baseline);
  const std::uint32_t big = jt::text(p, row, "Ag", 1.0);
  const std::uint32_t inner = jt::flex(p, row, et::constant({0.25}), S::FlexAlign::Start);
  const std::uint32_t small = jt::text(p, inner, "x", 0.4);
  p.path(inner, rect(2, 2));
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  const S::LayoutBox &bb = *l->of(big)[0], &bi = *l->of(inner)[0], &bs = *l->of(small)[0];
  EXPECT_NEAR(bi.baseline(), bb.origin()->y(), kTol);
  EXPECT_NEAR(bs.baseline() + bi.origin()->y(), bi.baseline(), kTol);
  EXPECT_GT(bi.baseline(), bi.min()->y() + 1) << "not the bottom edge";
}

// A nested container whose items have no baseline takes its first item's bottom edge (CSS's
// rule: a column takes its first item, and an item without a baseline gives the bottom of its
// box): a column of two 2 by 2 squares, 4.5 tall, reports the first square's bottom, 2 below its
// top, and a text beside it in a row aligned on baselines sits there. A nested container with no
// item in the flow has no baseline and reports its bottom edge, where a square beside it, aligned
// by its own bottom edge, sits too.
TEST(LayoutMembers, ANestedContainerWithoutABaselineChild) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Baseline);
  const std::uint32_t col = jt::flex(p, row, et::constant({0.5}), S::FlexAlign::Start, S::FlexDirection::Column);
  p.path(col, rect(2, 2));
  p.path(col, rect(2, 2));
  const std::uint32_t t = jt::text(p, row, "A");
  const std::uint32_t row2 = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Baseline);
  const std::uint32_t empty = jt::flex(p, row2, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Row,
                                       et::constant({0.5}));
  const std::uint32_t gone = p.path(empty, rect(2, 2));
  item(p, gone).in_flow = false;
  const std::uint32_t sq = p.path(row2, rect(2, 2));
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  const S::LayoutBox &bc = *l->of(col)[0], &bt = *l->of(t)[0];
  EXPECT_NEAR(bc.max()->y() - bc.min()->y(), 4.5, kTol);
  EXPECT_NEAR(bc.baseline(), bc.max()->y() - 2, kTol);
  EXPECT_NEAR(bt.origin()->y(), bc.baseline(), kTol);
  const S::LayoutBox &be = *l->of(empty)[0], &bq = *l->of(sq)[0];
  EXPECT_NEAR(be.max()->y() - be.min()->y(), 1, kTol);
  EXPECT_EQ(be.baseline(), be.min()->y());
  EXPECT_NEAR(bq.min()->y(), be.min()->y(), kTol);
}

}  // namespace

namespace {

// The wrapping row: width 5, wrap, gap 0.5, justify and align center; items A 2 by 2, B 2 by 1,
// C 2 by 2. CSS: line 1 holds A and B (2 + 0.5 + 2 = 4.5 <= 5), C wraps to line 2. Each line is
// 2 tall with the gap between them: the row is 5 by 4.5, x in [-2.5, 2.5], y in [-2.25, 2.25].
// Line 1's free 0.5 is split about it (0.25 on the left), line 2's free 3 (1.5); B is centred in
// line 1's height.
TEST(LayoutMembers, RowWithAWidthWrapsAndAlignsItsLines) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}), S::FlexAlign::Center);
  flex_of(p, row).wrap = true;
  flex_of(p, row).justify = S::FlexJustify::Center;
  flex_of(p, row).width = et::constant({5});
  const std::uint32_t a = p.path(row, rect(2, 2)), b = p.path(row, rect(2, 1)), c = p.path(row, rect(2, 2));
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, a, {-2.25, 0.25, -0.25, 2.25});
  expect_box(*l, b, {0.25, 0.75, 2.25, 1.75});
  expect_box(*l, c, {-1, -2.25, 1, -0.25});
}

// grow in a row with a width: 10 wide, two 2 by 2 squares with grow 1 each share the free 6: each
// box is 5 wide, [-5, 0] and [0, 5], its square at the box's start.
TEST(LayoutMembers, GrowInARowWithAWidth) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  flex_of(p, row).width = et::constant({10});
  const std::uint32_t a = p.path(row, rect(2, 2)), b = p.path(row, rect(2, 2));
  item(p, a).grow = 1;
  item(p, b).grow = 1;
  p.t().root = p.seq({p.frames(1)});
  auto l = built(p);
  ASSERT_TRUE(l);
  expect_box(*l, a, {-5, -1, 0, 1});
  expect_box(*l, b, {0, -1, 5, 1});
  expect_origin(*l, a, -4, 0);
}

}  // namespace
