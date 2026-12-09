// Declared layout poses through the layout stage (src/layout.cpp's header, "Declared poses and their
// spans"; contract Z6): the boxes at each key pose, the travels the stage bakes, and what it refuses
// or warns of. Each expected box and travel is derived in the test from CSS's rules for the same
// tree; the squares are 2 by 2 and centred on their origins, so every length here is exact in the
// library's single precision and compares exactly.
//
// The package validator refuses Composition.layout_poses and Baked.layout_travel until the
// evaluator reads them (V1's two refusals), so these tests run the build's stages up to layout
// themselves, letting those two refusals and nothing else through, and then check the stage's
// output against the validator's checks of a travel at load.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <numbers>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include "layout_fixtures.h"
#include "layout_poses.h"

namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace jobs = palladion::daemon::jobs;
namespace jt = palladion::daemon::jobs::test;
namespace lp = palladion::daemon::jobs::layout_poses;
namespace S = palladion::schema;

namespace {

constexpr std::uint32_t kLinear = 0xFFFFFFFFu;

// ------------------------------------------------------------------ the driver

bool pose_refusal(const ir::Diagnostic& x) {
  return x.code->code == "SCHEMA_MEMBER_UNIMPLEMENTED" &&
         (x.message.find("Composition.layout_poses is not laid out yet") != std::string::npos ||
          x.message.find("Baked.layout_travel is not laid out yet") != std::string::npos);
}

// Copies `from` into `to` but for the validator's two refusals; whether nothing else is an error.
bool all_but_pose_refusals(const ir::Diagnostics& from, ir::Diagnostics& to) {
  bool ok = true;
  for (const ir::Diagnostic& x : from.items()) {
    if (pose_refusal(x)) continue;
    to.add(*x.code, x.message);
    ok = ok && x.severity() != ir::Severity::Error;
  }
  return ok;
}

struct Posed {
  std::vector<std::uint8_t> wire;
  std::optional<ir::PackageBuild> build;
  const S::Baked& baked() { return *build->view().baked(); }
  std::vector<const S::LayoutBox*> of(std::uint32_t node) {
    std::vector<const S::LayoutBox*> out;
    if (const auto* v = baked().layout())
      for (const S::LayoutBox* b : *v)
        if (b->node() == node) out.push_back(b);
    return out;
  }
  std::vector<const S::LayoutTravel*> travels(std::uint32_t node) {
    std::vector<const S::LayoutTravel*> out;
    if (const auto* v = baked().layout_travel())
      for (const S::LayoutTravel* t : *v)
        if (t->node() == node) out.push_back(t);
    return out;
  }
  std::size_t travel_count() { return baked().layout_travel() ? baked().layout_travel()->size() : 0; }
};

// The build's stages through layout, as build_package runs them, with the validator's refusal of
// the two members skipped here (and only here); then the validator again, on what the stage wrote.
std::unique_ptr<Posed> run(et::Package& p, ir::Diagnostics& d) {
  auto x = std::make_unique<Posed>();
  x->wire = p.wire();
  x->build = ir::PackageBuild::from_wire(x->wire, d);
  if (!x->build) return nullptr;
  ir::Diagnostics v;
  ir::validate_stage(*x->build, v);
  if (!all_but_pose_refusals(v, d)) return nullptr;
  if (!jobs::typeset_stage(*x->build, d) || !jobs::glyph_stage(*x->build, d) || !ir::solve_stage(*x->build, d) ||
      !ir::resolve_stage(*x->build, d) || !jobs::layout_stage(*x->build, d))
    return nullptr;
  ir::Diagnostics after;
  ir::validate_stage(*x->build, after);
  EXPECT_TRUE(all_but_pose_refusals(after, d)) << et::messages(after);
  return x;
}

// ------------------------------------------------------------------ fixtures

S::FlexContainerT& flex_of(et::Package& p, std::uint32_t node) {
  return *p.pkg->composition->nodes[node]->kind.AsFlexContainer();
}
S::LayoutItemT& item(et::Package& p, std::uint32_t node) {
  auto& li = p.pkg->composition->nodes[node]->layout_item;
  if (!li) li = std::make_unique<S::LayoutItemT>();
  return *li;
}

// A pose of `node` at the end of `interval`, its provenance at line 40 + its index.
S::LayoutPoseT& pose(et::Package& p, std::uint32_t node, std::uint32_t interval, std::uint32_t rate = kLinear) {
  auto x = std::make_unique<S::LayoutPoseT>();
  x->container = node;
  x->interval = interval;
  x->rate = rate;
  x->provenance = et::at_line(40 + std::uint32_t(p.pkg->composition->layout_poses.size()));
  p.pkg->composition->layout_poses.push_back(std::move(x));
  return *p.pkg->composition->layout_poses.back();
}

template <class State>
void set(S::LayoutPoseT& pose, std::uint32_t node, State state, std::vector<flatbuffers::voffset_t> fields) {
  auto s = std::make_unique<S::LayoutSetT>();
  s->node = node;
  s->state.Set(std::move(state));
  for (const flatbuffers::voffset_t vt : fields) s->fields.push_back(lp::field(vt));
  std::sort(s->fields.begin(), s->fields.end());
  pose.sets.push_back(std::move(s));
}

S::FlexContainerT gap(double g) {
  S::FlexContainerT f;
  f.gap = et::constant({g});
  return f;
}
void set_gap(S::LayoutPoseT& x, std::uint32_t node, double g) { set(x, node, gap(g), {S::FlexContainer::VT_GAP}); }

// A row 10 wide whose items start at its left edge (justify start), with a gap of 0.5, holding `n`
// squares: its border box is [-5, 5], so with a gap g the k-th square's origin is at
// x = -4 + (2 + g) k, y = 0.
struct Row {
  std::uint32_t node = 0;
  std::vector<std::uint32_t> items;
};
Row row(et::Package& p, std::size_t n, std::uint32_t parent = 0) {
  Row r;
  r.node = jt::flex(p, parent, et::constant({0.5}));
  flex_of(p, r.node).width = et::constant({10});
  for (std::size_t k = 0; k < n; ++k) r.items.push_back(p.path(r.node, et::unit_square()));
  return r;
}

// A whole row of Baked.layout: the frame, the box, the origin and the baseline.
struct Box {
  std::int64_t frame;
  double x0, y0, x1, y1;
  double ox, oy;
  double baseline;
};
using Rows = std::vector<Box>;

// A 2 by 2 square centred on (cx, cy): a box with no baseline reports its bottom edge.
Box square(std::int64_t frame, double cx, double cy) { return {frame, cx - 1, cy - 1, cx + 1, cy + 1, cx, cy, cy - 1}; }
// A nested container's box: its origin is its centre.
Box container(std::int64_t frame, double x0, double y0, double x1, double y1, double baseline) {
  return {frame, x0, y0, x1, y1, (x0 + x1) / 2, (y0 + y1) / 2, baseline};
}

void expect_rows(Posed& x, std::uint32_t node, const Rows& want) {
  const auto got = x.of(node);
  ASSERT_EQ(got.size(), want.size()) << "node " << node;
  for (std::size_t k = 0; k < want.size(); ++k) {
    const S::LayoutBox& b = *got[k];
    const Box& w = want[k];
    const std::string at = "node " + std::to_string(node) + ", row " + std::to_string(k);
    EXPECT_EQ(b.frame(), w.frame) << at;
    EXPECT_EQ(b.min()->x(), w.x0) << at;
    EXPECT_EQ(b.min()->y(), w.y0) << at;
    EXPECT_EQ(b.max()->x(), w.x1) << at;
    EXPECT_EQ(b.max()->y(), w.y1) << at;
    EXPECT_EQ(b.origin()->x(), w.ox) << at;
    EXPECT_EQ(b.origin()->y(), w.oy) << at;
    EXPECT_EQ(b.baseline(), w.baseline) << at;
  }
}

struct Want {
  std::int64_t start, end, until;
  double fx, fy, tx, ty;
  std::uint32_t rate = kLinear;
};

void expect_travels(Posed& x, std::uint32_t node, const std::vector<Want>& want) {
  const auto got = x.travels(node);
  ASSERT_EQ(got.size(), want.size()) << "node " << node;
  for (std::size_t k = 0; k < want.size(); ++k) {
    const S::LayoutTravel& t = *got[k];
    const Want& w = want[k];
    EXPECT_EQ(t.start(), w.start) << "node " << node << ", travel " << k;
    EXPECT_EQ(t.end(), w.end) << "node " << node << ", travel " << k;
    EXPECT_EQ(t.until(), w.until) << "node " << node << ", travel " << k;
    EXPECT_EQ(t.from()->x(), w.fx) << "node " << node << ", travel " << k;
    EXPECT_EQ(t.from()->y(), w.fy) << "node " << node << ", travel " << k;
    EXPECT_EQ(t.to()->x(), w.tx) << "node " << node << ", travel " << k;
    EXPECT_EQ(t.to()->y(), w.ty) << "node " << node << ", travel " << k;
    EXPECT_EQ(t.rate(), w.rate) << "node " << node << ", travel " << k;
  }
}

std::vector<std::string> messages_of(const ir::Diagnostics& d, std::string_view code) {
  std::vector<std::string> out;
  for (const ir::Diagnostic& x : d.items())
    if (x.code->code == code) out.push_back(x.message);
  return out;
}

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// The warning of a span over [10, 30) of the first pose that moves nothing.
const std::string kMovesNothing =
    "the layout pose Composition.layout_poses[0] (scene.py:40): it declares a span, frames 10 to 30, and moves no "
    "node: with it left out of frame 30 (every other pose that ends there applied) every node sits where it sits "
    "with it, so nothing travels over the span and what changes there steps at its end. Give it no span, or check "
    "which pose of that end makes the change";

// How the absorbed-span warning says which span wins at a frame.
const std::string kWins =
    " (at a frame inside several spans the one that ends last governs, then the one that starts first, then the "
    "first declared)";

// Ten frames, the span of twenty, ten more: at 10 fps the span is [10, 30). Returns the span.
std::uint32_t ten_span_ten(et::Package& p) {
  const std::uint32_t before = p.frames(10), span = p.frames(20), after = p.frames(10);
  p.t().root = p.seq({before, span, after});
  return span;
}

// ------------------------------------------------------------------ the span

// A row's gap grows from 0.5 to 1 over [10, 30): every square after the first travels from its
// slot at the old gap to its slot at the new one, the first (at the row's left edge) does not move
// and has no travel. The pose is a key pose of the row (a second box where one moved); its
// counterfactual (the gap left at 0.5) is the request of frame 0, whose tree serves it, so nothing
// more is solved. With a rate, the travel carries it.
TEST(LayoutTravel, AGapThatGrowsOverASpanMovesEveryItemAfterTheFirst) {
  for (const bool rated : {false, true}) {
    et::Package p(10);
    const ev::E q = p.b.param(0);
    const ev::E squared = q * q;
    const Row r = row(p, 3);
    set_gap(pose(p, r.node, ten_span_ten(p), rated ? squared.id : kLinear), r.node, 1);
    ir::Diagnostics d;
    const std::uint64_t calls = jobs::typeset_calls(), trees = jobs::layout_trees();
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    EXPECT_TRUE(d.items().empty()) << et::messages(d);
    EXPECT_EQ(jobs::typeset_calls() - calls, 1u) << "one counted call";
    EXPECT_EQ(jobs::layout_trees() - trees, 2u) << "frame 0 (the counterfactual's too) and frame 30";
    const std::uint32_t rate = rated ? squared.id : kLinear;
    expect_rows(*x, r.items[0], {square(0, -4, 0)});
    expect_rows(*x, r.items[1], {square(0, -1.5, 0), square(30, -1, 0)});
    expect_rows(*x, r.items[2], {square(0, 1, 0), square(30, 2, 0)});
    expect_travels(*x, r.items[0], {});
    expect_travels(*x, r.items[1], {{10, 30, 30, -1.5, 0, -1, 0, rate}});
    expect_travels(*x, r.items[2], {{10, 30, 30, 1, 0, 2, 0, rate}});
    EXPECT_EQ(x->travel_count(), 2u);
  }
}

// A package with no pose goes through the whole build as before (layout_bytes_test.cpp holds its
// bytes) and has no travels.
TEST(LayoutTravel, APackageWithNoPoseHasNoTravel) {
  et::Package p(10);
  row(p, 2);
  ten_span_ten(p);
  ir::Diagnostics d;
  const auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(l->baked().layout_travel(), nullptr);
}

// A pose whose interval has no length steps: its boxes at its frame, and no travel.
TEST(LayoutTravel, APoseWithNoSpanSteps) {
  et::Package p(10);
  const Row r = row(p, 2);
  const std::uint32_t before = p.frames(10), at = p.fixed(0), after = p.frames(10);
  p.t().root = p.seq({before, at, after});
  set_gap(pose(p, r.node, at), r.node, 1);
  ir::Diagnostics d;
  const std::uint64_t trees = jobs::layout_trees();
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  EXPECT_EQ(jobs::layout_trees() - trees, 2u) << "no counterfactual for a step";
  expect_rows(*x, r.items[1], {square(0, -1.5, 0), square(10, -1, 0)});
  EXPECT_EQ(x->travel_count(), 0u);
}

// Two poses of one end on different members: the gap grows over [10, 30) and the row's justify
// steps to End at 30. Both apply at 30 (the items end at the right edge, a gap of 1 apart). The gap
// pose moves only what the gap moves with the justify step applied: the first two squares, not the
// last, which sits at the right edge either way and so steps at 30. Were the counterfactual the
// state before 30 (justify start, gap 0.5), the last square would travel too.
TEST(LayoutTravel, TheCounterfactualIsTheEndWithEveryOtherPoseOfItApplied) {
  et::Package p(10);
  const Row r = row(p, 3);
  const std::uint32_t before = p.frames(10), span = p.frames(20), step = p.fixed(0), after = p.frames(10);
  p.t().root = p.seq({before, span, step, after});
  set_gap(pose(p, r.node, span), r.node, 1);
  S::FlexContainerT end;
  end.justify = S::FlexJustify::End;
  set(pose(p, r.node, step), r.node, std::move(end), {S::FlexContainer::VT_JUSTIFY});
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  // At 30: 8 wide in 10, from x = -3: origins -2, 1, 4.
  expect_rows(*x, r.items[0], {square(0, -4, 0), square(30, -2, 0)});
  expect_rows(*x, r.items[1], {square(0, -1.5, 0), square(30, 1, 0)});
  expect_rows(*x, r.items[2], {square(0, 1, 0), square(30, 4, 0)});
  // Without the gap pose: 7 wide from x = -2: -1, 1.5, 4.
  expect_travels(*x, r.items[0], {{10, 30, 30, -4, 0, -2, 0}});
  expect_travels(*x, r.items[1], {{10, 30, 30, -1.5, 0, 1, 0}});
  expect_travels(*x, r.items[2], {});
}

// At one end a member of a node is assigned by at most one pose: two poses of one end that both
// assign it are refused whatever the values, naming both and the member. With different values the
// first could never be seen; with equal ones the change is stated twice (and with either left out
// the other still makes it, so neither span could move anything).
TEST(LayoutTravel, TwoPosesOfOneEndAssigningOneMemberAreRefused) {
  for (const double second : {2.0, 1.0}) {
    et::Package p(10);
    const Row r = row(p, 2);
    const std::uint32_t before = p.frames(10), a = p.frames(20), b = p.frames(20);
    p.t().root = p.seq({before, p.par({a, b})});
    set_gap(pose(p, r.node, a), r.node, 1);
    set_gap(pose(p, r.node, b), r.node, second);
    ir::Diagnostics d;
    const std::uint64_t calls = jobs::typeset_calls();
    auto x = run(p, d);
    EXPECT_FALSE(x);
    EXPECT_EQ(jobs::typeset_calls(), calls) << "refused before any call";
    const auto m = messages_of(d, "LAYOUT_POSE_CONFLICT");
    ASSERT_EQ(m.size(), 1u) << et::messages(d);
    EXPECT_EQ(d.items().size(), 1u) << et::messages(d);
    const std::string both = "the layout pose Composition.layout_poses[0] (scene.py:40) and the layout pose "
                             "Composition.layout_poses[1] (scene.py:41) both end at frame 30 and assign the "
                             "FlexContainer.gap of node " +
                             std::to_string(r.node);
    EXPECT_EQ(m[0], second == 1.0
                        ? both + " the same value: the change is stated twice, and with either pose left out the "
                                 "other still makes it, so neither one's span could move anything: state it once, "
                                 "in one of the two poses"
                        : both + " different values, so the first of the two could never be seen: keep the "
                                 "assignment in one of the two poses, or end them at different times");
    EXPECT_EQ(d.items()[0].line, 41u) << "located at the second pose";
  }
}

// ------------------------------------------------------------------ overlap

// A pose inside a span that ends later: the gap goes to 1 over [0, 60), and another pose sets it
// to 1.5 over [20, 40). Both move the same squares, so the inner span governs none of them: one
// travel each over [0, 60), to the slot at 60 (gap 1), the box at 40 written but never a travel's
// end; and a warning naming both spans.
TEST(LayoutTravel, APoseInsideALongerSpanIsAbsorbedAndWarned) {
  et::Package p(10);
  const Row r = row(p, 3);
  const std::uint32_t outer = p.frames(60), lead = p.frames(20), inner = p.frames(20);
  p.t().root = p.par({outer, p.seq({lead, inner})});
  set_gap(pose(p, r.node, outer), r.node, 1);
  set_gap(pose(p, r.node, inner), r.node, 1.5);
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  expect_rows(*x, r.items[1], {square(0, -1.5, 0), square(40, -0.5, 0), square(60, -1, 0)});
  expect_rows(*x, r.items[2], {square(0, 1, 0), square(40, 3, 0), square(60, 2, 0)});
  expect_travels(*x, r.items[0], {});
  expect_travels(*x, r.items[1], {{0, 60, 60, -1.5, 0, -1, 0}});
  expect_travels(*x, r.items[2], {{0, 60, 60, 1, 0, 2, 0}});
  const auto w = messages_of(d, "LAYOUT_SPAN_ABSORBED");
  ASSERT_EQ(w.size(), 1u) << et::messages(d);
  EXPECT_EQ(w[0], "the layout pose Composition.layout_poses[1] (scene.py:41): its span, frames 20 to 40, governs "
                  "none of the nodes this pose moves: over its frames they are governed by the span of the layout "
                  "pose Composition.layout_poses[0] (scene.py:40), frames 0 to 60" + kWins +
                  ", and travel over it to slots that include this pose, so this span shows nothing of its own. End "
                  "it after the other one, or give it no span");
  EXPECT_FALSE(d.has_errors());
  EXPECT_EQ(d.items().size(), 1u);
}

// A span that begins inside one that ends earlier takes over at its start, from where the other had
// carried the node: the gap goes to 1 over [0, 40) under the rate p^2, and to 2 over [20, 60). At 20
// the first has gone 0.5^2 = 0.25 of its way, so the second square leaves from
// -1.5 + 0.25 (-1 - -1.5) = -1.375 and the third from 1 + 0.25 (2 - 1) = 1.25.
TEST(LayoutTravel, ASpanBeginningInsideOneThatEndsEarlierTakesOver) {
  et::Package p(10);
  const ev::E q = p.b.param(0);
  const ev::E squared = q * q;
  const Row r = row(p, 3);
  const std::uint32_t first = p.frames(40), lead = p.frames(20), second = p.frames(40);
  p.t().root = p.par({first, p.seq({lead, second})});
  set_gap(pose(p, r.node, first, squared.id), r.node, 1);
  set_gap(pose(p, r.node, second), r.node, 2);
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  expect_rows(*x, r.items[1], {square(0, -1.5, 0), square(40, -1, 0), square(60, 0, 0)});
  expect_rows(*x, r.items[2], {square(0, 1, 0), square(40, 2, 0), square(60, 4, 0)});
  expect_travels(*x, r.items[1], {{0, 40, 20, -1.5, 0, -1, 0, squared.id}, {20, 60, 60, -1.375, 0, 0, 0}});
  expect_travels(*x, r.items[2], {{0, 40, 20, 1, 0, 2, 0, squared.id}, {20, 60, 60, 1.25, 0, 4, 0}});
}

// Two columns side by side in one row (centred on its cross axis, so neither column moves when the
// other grows), each a pose of its own: the first column's gap grows over [0, 40) and the second's
// over [20, 60). Each moves only its own column's squares, so each keeps its own span through the
// overlap: no take-over, no absorption.
TEST(LayoutTravel, SiblingContainersKeepTheirOwnSpansAtAnyOverlap) {
  et::Package p(10);
  const std::uint32_t root = jt::flex(p, 0, et::constant({0.5}));
  std::vector<Row> cols;
  for (int c = 0; c < 2; ++c) {
    Row col;
    col.node = jt::flex(p, root, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Column);
    for (int k = 0; k < 2; ++k) col.items.push_back(p.path(col.node, et::unit_square()));
    cols.push_back(col);
  }
  const std::uint32_t first = p.frames(40), lead = p.frames(20), second = p.frames(40);
  p.t().root = p.par({first, p.seq({lead, second})});
  set_gap(pose(p, cols[0].node, first), cols[0].node, 1.5);
  set_gap(pose(p, cols[1].node, second), cols[1].node, 1.5);
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  // A column's box grows about its centre (a second box, the same origin); in its own coordinates
  // its squares sit 1 + g/2 above and below that centre.
  for (int c = 0; c < 2; ++c) {
    const std::int64_t start = c == 0 ? 0 : 20, end = c == 0 ? 40 : 60;
    const double at = c == 0 ? -1.25 : 1.25;
    // The column's first baseline is its top square's bottom edge, 0.25 + g/2 - 0.25 above its centre.
    expect_rows(*x, cols[c].node, {container(0, at - 1, -2.25, at + 1, 2.25, 0.25),
                                   container(end, at - 1, -2.75, at + 1, 2.75, 0.75)});
    expect_travels(*x, cols[c].node, {});
    expect_rows(*x, cols[c].items[0], {square(0, 0, 1.25), square(end, 0, 1.75)});
    expect_rows(*x, cols[c].items[1], {square(0, 0, -1.25), square(end, 0, -1.75)});
    expect_travels(*x, cols[c].items[0], {{start, end, end, 0, 1.25, 0, 1.75}});
    expect_travels(*x, cols[c].items[1], {{start, end, end, 0, -1.25, 0, -1.75}});
  }
}

// ------------------------------------------------------------------ the flow

// An item that joins the flow at 30 has its first box there and sits there through the span; the
// one after it makes room. One that leaves keeps its last slot; the one after it closes up.
TEST(LayoutTravel, AnItemJoiningSitsAtItsSlotAndOneLeavingKeepsItsLast) {
  for (const bool joins : {true, false}) {
    et::Package p(10);
    const Row r = row(p, 3);
    const std::uint32_t b = r.items[1];
    if (joins) item(p, b).in_flow = false;
    S::LayoutItemT flow;
    flow.in_flow = joins;
    set(pose(p, r.node, ten_span_ten(p)), b, std::move(flow), {S::LayoutItem::VT_IN_FLOW});
    ir::Diagnostics d;
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    EXPECT_TRUE(d.items().empty()) << et::messages(d);
    expect_rows(*x, r.items[0], {square(0, -4, 0)});
    expect_rows(*x, b, {square(joins ? 30 : 0, -1.5, 0)});
    expect_travels(*x, b, {});
    expect_rows(*x, r.items[2], joins ? Rows{square(0, -1.5, 0), square(30, 1, 0)}
                                      : Rows{square(0, 1, 0), square(30, -1.5, 0)});
    expect_travels(*x, r.items[2], {{10, 30, 30, joins ? -1.5 : 1, 0, joins ? 1 : -1.5, 0}});
  }
}

// A pose that orders the first square after the second: the two swap slots, each on a straight line.
TEST(LayoutTravel, OrderChangedByAPoseSwapsTwoItems) {
  et::Package p(10);
  const Row r = row(p, 2);
  S::LayoutItemT later;
  later.order = 1;
  set(pose(p, r.node, ten_span_ten(p)), r.items[0], std::move(later), {S::LayoutItem::VT_ORDER});
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  expect_rows(*x, r.items[0], {square(0, -4, 0), square(30, -1.5, 0)});
  expect_rows(*x, r.items[1], {square(0, -1.5, 0), square(30, -4, 0)});
  expect_travels(*x, r.items[0], {{10, 30, 30, -4, 0, -1.5, 0}});
  expect_travels(*x, r.items[1], {{10, 30, 30, -1.5, 0, -4, 0}});
}

// A nested column whose padding grows from 0 to 0.5 widens from 2 to 3: its own box moves (its
// centre) and so does the square after it in the row, each travelling; the square inside it keeps
// its place in its column's coordinates and does not.
TEST(LayoutTravel, ANestedContainerThatGrowsMovesItsParentsOtherItems) {
  et::Package p(10);
  const std::uint32_t r = jt::flex(p, 0, et::constant({0.5}));
  flex_of(p, r).width = et::constant({10});
  const std::uint32_t col = jt::flex(p, r, et::constant({0.5}), S::FlexAlign::Start, S::FlexDirection::Column);
  const std::uint32_t inside = p.path(col, et::unit_square());
  const std::uint32_t after = p.path(r, et::unit_square());
  S::FlexContainerT padded;
  padded.padding = et::constant({0.5});
  set(pose(p, col, ten_span_ten(p)), col, std::move(padded), {S::FlexContainer::VT_PADDING});
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  // 2 by 2, then 3 by 3 (the row's height then 3, the column centred on it); its first baseline is
  // its square's bottom edge, which stays at -1.
  expect_rows(*x, col, {container(0, -5, -1, -3, 1, -1), container(30, -5, -1.5, -2, 1.5, -1)});
  expect_rows(*x, after, {square(0, -1.5, 0), square(30, -0.5, 0)});
  expect_rows(*x, inside, {square(0, 0, 0)});
  expect_travels(*x, col, {{10, 30, 30, -4, 0, -3.5, 0}});
  expect_travels(*x, after, {{10, 30, 30, -1.5, 0, -0.5, 0}});
  expect_travels(*x, inside, {});
}

// A nested column (two squares, gap 0.5: 2 by 4.5) leaves its row's flow over [10, 30): it keeps
// its last box, nothing inside it moves (nothing is solved for it), and the square after it closes
// up. Then its own gap grows to 1.5 over [30, 50): its squares are laid out as in a root of its last
// box's size, from its top, so the first stays and the second, overflowing that box, travels down.
// Under its own scale of 0.5 its box in the row is half that size and it is laid out at the scale it
// had there: its squares sit where they did, in its own coordinates. The row is 6 high, so a box laid
// over anything but the column's last one would move them.
TEST(LayoutTravel, ANestedContainerLeavingTheFlowKeepsItsLastBox) {
  for (const double k : {1.0, 0.5}) {
    et::Package p(10);
    const Row r = row(p, 1);
    flex_of(p, r.node).height = et::constant({6});
    const std::uint32_t col =
        jt::flex(p, r.node, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Column);
    if (k != 1) p.base(col, S::PropertyId::Scale, et::constant({k, k, k}));
    const std::uint32_t top = p.path(col, et::unit_square()), bottom = p.path(col, et::unit_square());
    const std::uint32_t after = p.path(r.node, et::unit_square());
    const std::uint32_t lead = p.frames(10), leave = p.frames(20), grow = p.frames(20), tail = p.frames(10);
    p.t().root = p.seq({lead, leave, grow, tail});
    S::LayoutItemT out;
    out.in_flow = false;
    set(pose(p, r.node, leave), col, std::move(out), {S::LayoutItem::VT_IN_FLOW});
    set_gap(pose(p, col, grow), col, 1.5);
    ir::Diagnostics d;
    const std::uint64_t trees = jobs::layout_trees();
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    EXPECT_TRUE(d.items().empty()) << et::messages(d);
    EXPECT_EQ(jobs::layout_trees() - trees, 3u)
        << "the row at 0 (the first pose's counterfactual too) and at 30, the column alone at 50";
    // The column 2k by 4.5k from x = -2.5 (after the first square and the gap), the square after it
    // from there on; the column's first baseline is its top square's bottom edge, 0.25 k.
    const double right = -2.5 + 2 * k, half = 2.25 * k;
    expect_rows(*x, col, {container(0, -2.5, -half, right, half, 0.25 * k)});
    expect_rows(*x, after, {square(0, right + 1.5, 0), square(30, -1.5, 0)});
    expect_travels(*x, after, {{10, 30, 30, right + 1.5, 0, -1.5, 0}});
    expect_travels(*x, col, {});
    expect_rows(*x, top, {square(0, 0, 1.25)});
    expect_rows(*x, bottom, {square(0, 0, -1.25), square(50, 0, -2.25)});
    expect_travels(*x, top, {});
    expect_travels(*x, bottom, {{30, 50, 50, 0, -1.25, 0, -2.25}});
  }
}

// A swept gap (0.5, then 1 from frame 10, then 1.5 from 20) and a pose that steps the row's justify
// to End at 25: the row's key poses are the union, 0, 10, 20 and 25.
TEST(LayoutTravel, KeyPosesAreTheSweptChangesAndThePoses) {
  et::Package p(10);
  const Row r = row(p, 2);
  flex_of(p, r.node).gap = et::expr({(0.5 + 0.5 * ev::floor(p.b.time())).id});
  const std::uint32_t before = p.frames(25), at = p.fixed(0), after = p.frames(5);
  p.t().root = p.seq({before, at, after});
  S::FlexContainerT end;
  end.justify = S::FlexJustify::End;
  set(pose(p, r.node, at), r.node, std::move(end), {S::FlexContainer::VT_JUSTIFY});
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  expect_rows(*x, r.items[0], {square(0, -4, 0), square(25, 0.5, 0)});  // at 25: from x = 5 - 4 - 1.5
  expect_rows(*x, r.items[1], {square(0, -1.5, 0), square(10, -1, 0), square(20, -0.5, 0), square(25, 4, 0)});
}

// ------------------------------------------------------------------ texts

constexpr const char* kSentence = "A sentence long enough to wrap at a width of three frame units";

// A pose that gives a column a width makes its text a re-set text for the whole scene: a label that
// stays on one line builds (and, its column now 3 wide, travels to its new place); a sentence that
// the width wraps is refused, naming the pose as what changes its width.
TEST(LayoutTravel, APoseThatGivesATextAWidthNamesItselfWhereTheTextWouldWrap) {
  for (const bool wraps : {false, true}) {
    et::Package p(10);
    const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
    const std::uint32_t t = jt::text(p, col, wraps ? kSentence : "Pose");
    S::FlexContainerT wide;
    wide.width = et::constant({3});
    set(pose(p, col, ten_span_ten(p)), col, std::move(wide), {S::FlexContainer::VT_WIDTH});
    ir::Diagnostics d;
    const std::uint64_t calls = jobs::typeset_calls();
    auto x = run(p, d);
    if (!wraps) {
      ASSERT_TRUE(x) << et::messages(d);
      EXPECT_TRUE(d.items().empty()) << et::messages(d);
      EXPECT_EQ(jobs::typeset_calls() - calls, 2u) << "the typeset stage's and the layout's";
      const auto rows = x->of(t);
      ASSERT_EQ(rows.size(), 2u);
      EXPECT_EQ(rows[1]->frame(), 30);
      EXPECT_NEAR(rows[1]->min()->x(), -1.5, 1e-6);
      expect_travels(*x, t,
                     {{10, 30, 30, rows[0]->origin()->x(), rows[0]->origin()->y(), rows[1]->origin()->x(),
                       rows[1]->origin()->y()}});
      continue;
    }
    EXPECT_FALSE(x);
    const auto m = messages_of(d, "LAYOUT_UNSUPPORTED");
    ASSERT_EQ(m.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(m[0], "than at frame 30, where it is given 3 (between the two frames the layout pose "
                          "Composition.layout_poses[0] (scene.py:40) changes the width it is given)"))
        << m[0];
  }
}

// A turned text's own width that a pose assigns is one more request of the second call: a label
// whose width goes from 20 to 21 keeps its line and builds, with three calls (its span then moves
// nothing, and is warned of); a sentence whose width goes from 3 to 6 is refused, naming the pose
// that sets it.
TEST(LayoutTravel, APoseOnATurnedTextsWidthIsOneMoreRequestOfTheSecondCall) {
  for (const bool wraps : {false, true}) {
    et::Package p(10);
    const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
    const std::uint32_t t = jt::text(p, col, wraps ? kSentence : "Turned");
    p.base(t, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
    item(p, t).width = et::constant({wraps ? 3.0 : 20.0});
    S::LayoutItemT w;
    w.width = et::constant({wraps ? 6.0 : 21.0});
    set(pose(p, col, ten_span_ten(p)), t, std::move(w), {S::LayoutItem::VT_WIDTH});
    ir::Diagnostics d;
    const std::uint64_t calls = jobs::typeset_calls();
    auto x = run(p, d);
    if (!wraps) {
      ASSERT_TRUE(x) << et::messages(d);
      EXPECT_EQ(jobs::typeset_calls() - calls, 3u);
      EXPECT_EQ(x->of(t).size(), 1u) << "its box does not move";
      EXPECT_EQ(x->travel_count(), 0u);
      EXPECT_EQ(messages_of(d, "LAYOUT_SPAN_MOVES_NOTHING"), std::vector<std::string>{kMovesNothing})
          << et::messages(d);
      EXPECT_EQ(d.items().size(), 1u) << et::messages(d);
      continue;
    }
    EXPECT_FALSE(x);
    const auto m = messages_of(d, "LAYOUT_UNSUPPORTED");
    ASSERT_EQ(m.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(m[0], "its own LayoutItem.width is 3 at frame 0 and 6 at frame 30 (the layout pose "
                          "Composition.layout_poses[0] (scene.py:40) sets it), which set it on other lines"))
        << m[0];
  }
}

// A counterfactual is never on screen: a text set on other lines only there refuses nothing. The
// column is 3 wide and stretches its sentence, which wraps there; at 30 one pose widens the column to 6 (a step) and
// another, with a span, gives the sentence its own width of 3. On screen the sentence is always 3
// wide; only the span's counterfactual (the column 6 wide, no width of its own) would set it on
// other lines.
TEST(LayoutTravel, ATextSetOnOtherLinesOnlyInACounterfactualRefusesNothing) {
  et::Package p(10);
  const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
  flex_of(p, col).width = et::constant({3});
  const std::uint32_t t = jt::text(p, col, kSentence);
  const std::uint32_t before = p.frames(10), span = p.frames(20), step = p.fixed(0), after = p.frames(10);
  p.t().root = p.seq({before, span, step, after});
  S::LayoutItemT own;
  own.width = et::constant({3});
  set(pose(p, col, span), t, std::move(own), {S::LayoutItem::VT_WIDTH});
  S::FlexContainerT wide;
  wide.width = et::constant({6});
  set(pose(p, col, step), col, std::move(wide), {S::FlexContainer::VT_WIDTH});
  ir::Diagnostics d;
  const std::uint64_t trees = jobs::layout_trees();
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  EXPECT_EQ(jobs::layout_trees() - trees, 3u);
  const auto rows = x->of(t);
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_NEAR(rows[1]->min()->x(), -3, 1e-6) << "at the left edge of the wider column";
  EXPECT_NEAR(rows[1]->max()->x() - rows[1]->min()->x(), 3, 1e-6);
}

// ------------------------------------------------------------------ fix round 1

// A stepping pose that lands on a span's first frame shows its step there, and the travel leaves
// from it: the gap steps to 2 at 10, then shrinks to 1 over [10, 30).
TEST(LayoutTravel, AStepOnASpansFirstFrameShowsAndTheTravelLeavesFromIt) {
  et::Package p(10);
  const Row r = row(p, 2);
  const std::uint32_t lead = p.frames(10), step = p.fixed(0), span = p.frames(20), tail = p.frames(10);
  p.t().root = p.seq({lead, step, span, tail});
  set_gap(pose(p, r.node, step), r.node, 2);
  set_gap(pose(p, r.node, span), r.node, 1);
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  expect_rows(*x, r.items[1], {square(0, -1.5, 0), square(10, 0, 0), square(30, -1, 0)});
  expect_travels(*x, r.items[1], {{10, 30, 30, 0, 0, -1, 0}});
}

// A parent's span that joins a standalone column at the frame where the column's own stepping pose
// changes its gap: the counterfactual lays the column out alone with its new gap, so its squares
// step at 30 (the gap pose's doing, not the span's) and only the square after it travels. The row
// holds a square, the column (out of the flow until 30) and a square; the column's gap goes from
// 0.5 to 1.5 at 30.
TEST(LayoutTravel, ACounterfactualLaysOutEveryRootThePoseTouches) {
  et::Package p(10);
  const Row r = row(p, 1);
  const std::uint32_t col = jt::flex(p, r.node, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Column);
  const std::uint32_t top = p.path(col, et::unit_square()), bottom = p.path(col, et::unit_square());
  const std::uint32_t after = p.path(r.node, et::unit_square());
  item(p, col).in_flow = false;
  const std::uint32_t lead = p.frames(10), span = p.frames(20), step = p.fixed(0), tail = p.frames(10);
  p.t().root = p.seq({lead, span, step, tail});
  S::LayoutItemT in;
  in.in_flow = true;
  set(pose(p, r.node, span), col, std::move(in), {S::LayoutItem::VT_IN_FLOW});
  set_gap(pose(p, col, step), col, 1.5);
  ir::Diagnostics d;
  const std::uint64_t trees = jobs::layout_trees();
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  EXPECT_EQ(jobs::layout_trees() - trees, 4u)
      << "the row and the column at 0, the row at 30 (the row's counterfactual is the one at 0), the column "
         "alone at 30";
  // At 30 the column (2 by 5.5) is the row's second item, its first baseline its top square's bottom.
  expect_rows(*x, col, {container(30, -2.5, -2.75, -0.5, 2.75, 0.75)});
  expect_rows(*x, top, {square(0, 0, 1.25), square(30, 0, 1.75)});
  expect_rows(*x, bottom, {square(0, 0, -1.25), square(30, 0, -1.75)});
  expect_rows(*x, after, {square(0, -1.5, 0), square(30, 1, 0)});
  expect_rows(*x, r.items[0], {square(0, -4, 0)});
  expect_travels(*x, top, {});
  expect_travels(*x, bottom, {});
  expect_travels(*x, col, {});
  expect_travels(*x, after, {{10, 30, 30, -1.5, 0, 1, 0}});
  EXPECT_EQ(x->travel_count(), 1u);
}

// A turned text's extent in a counterfactual is its own there: the sentence's width is 6 until
// frame 30 and 3 from there (an expression of time), and a pose over [10, 30) keeps it at 6. On
// screen it is always 6, one request; without the pose it would be 3 at 30, one more request of the
// same second call, whose extent lays the counterfactual out (so the square after it moves there,
// and the span moves something: no warning). Nothing travels, since on screen nothing moves.
TEST(LayoutTravel, ATurnedTextsCounterfactualWidthIsSetForItsExtentThere) {
  et::Package p(10);
  const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
  const std::uint32_t t = jt::text(p, col, kSentence);
  const std::uint32_t below = p.path(col, et::unit_square());
  p.base(t, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
  item(p, t).width = et::expr({(6.0 - 3.0 * ev::floor(p.b.time() / 3.0)).id});
  S::LayoutItemT w;
  w.width = et::constant({6});
  set(pose(p, col, ten_span_ten(p)), t, std::move(w), {S::LayoutItem::VT_WIDTH});
  ir::Diagnostics d;
  const std::uint64_t calls = jobs::typeset_calls(), trees = jobs::layout_trees();
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls() - calls, 3u);
  EXPECT_EQ(jobs::layout_trees() - trees, 2u) << "frame 0, and the counterfactual at 30";
  EXPECT_EQ(x->of(t).size(), 1u);
  EXPECT_EQ(x->of(below).size(), 1u);
  EXPECT_EQ(x->travel_count(), 0u);
}

// A text out of its container's flow on screen is drawn as set, on one line there, and is compared
// with that setting: a sentence that joins a stretched column 3 wide over [10, 30) would wrap there,
// and is refused; a short label builds (the square after it makes room).
TEST(LayoutTravel, ATextOutOfTheFlowIsComparedWithItsOneLineSetting) {
  for (const bool wraps : {false, true}) {
    et::Package p(10);
    const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
    flex_of(p, col).width = et::constant({3});
    const std::uint32_t t = jt::text(p, col, wraps ? kSentence : "Pose");
    const std::uint32_t below = p.path(col, et::unit_square());
    item(p, t).in_flow = false;
    S::LayoutItemT in;
    in.in_flow = true;
    set(pose(p, col, ten_span_ten(p)), t, std::move(in), {S::LayoutItem::VT_IN_FLOW});
    ir::Diagnostics d;
    const std::uint64_t trees = jobs::layout_trees();
    auto x = run(p, d);
    if (!wraps) {
      ASSERT_TRUE(x) << et::messages(d);
      EXPECT_TRUE(d.items().empty()) << et::messages(d);
      EXPECT_EQ(jobs::layout_trees() - trees, 3u) << "the column at 0 and 30, the label alone on one line";
      EXPECT_EQ(x->travels(below).size(), 1u);
      continue;
    }
    EXPECT_FALSE(x);
    const auto m = messages_of(d, "LAYOUT_UNSUPPORTED");
    ASSERT_EQ(m.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(m[0], "it is out of its container's flow at frame 0, where it is drawn on one line, and the "
                          "layout sets it on other lines at frame 30, where it is given a width of 3 (the layout pose "
                          "Composition.layout_poses[0] (scene.py:40) puts it in the flow), and a text has one "
                          "setting in a scene (one TypesetResult)"))
        << m[0];
  }
}

// The same for a turned text set alone at its own width: out of the flow until 30 it is drawn on one
// line, and its width of 3 there wraps it: refused, naming both frames.
TEST(LayoutTravel, ATurnedTextOutOfTheFlowIsComparedWithItsOneLineSetting) {
  et::Package p(10);
  const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
  const std::uint32_t t = jt::text(p, col, kSentence);
  p.base(t, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
  item(p, t).width = et::constant({3});
  item(p, t).in_flow = false;
  S::LayoutItemT in;
  in.in_flow = true;
  set(pose(p, col, ten_span_ten(p)), t, std::move(in), {S::LayoutItem::VT_IN_FLOW});
  ir::Diagnostics d;
  auto x = run(p, d);
  EXPECT_FALSE(x);
  const auto m = messages_of(d, "LAYOUT_UNSUPPORTED");
  ASSERT_EQ(m.size(), 1u) << et::messages(d);
  EXPECT_TRUE(has(m[0], "it is out of its container's flow at frame 0, where it is drawn on one line, and the layout "
                        "sets it on other lines at frame 30, where its own LayoutItem.width is 3 (the layout pose "
                        "Composition.layout_poses[0] (scene.py:40) puts it in the flow), and a text has one "
                        "setting in a scene (one TypesetResult)"))
      << m[0];
}

// A departed container's own width and height are unread: a column whose height is 4.5 while in
// its row's flow, and -1 from frame 40, after it left at 30, builds, and nothing is solved for it.
TEST(LayoutTravel, ADepartedContainersOwnSizeIsUnread) {
  et::Package p(10);
  const Row r = row(p, 1);
  const std::uint32_t col = jt::flex(p, r.node, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Column);
  const std::uint32_t top = p.path(col, et::unit_square()), bottom = p.path(col, et::unit_square());
  const std::uint32_t after = p.path(r.node, et::unit_square());
  flex_of(p, col).height = et::expr({(4.5 - 5.5 * ev::floor(p.b.time() / 4.0)).id});
  const std::uint32_t lead = p.frames(10), leave = p.frames(20), tail = p.frames(20);
  p.t().root = p.seq({lead, leave, tail});
  S::LayoutItemT out;
  out.in_flow = false;
  set(pose(p, r.node, leave), col, std::move(out), {S::LayoutItem::VT_IN_FLOW});
  ir::Diagnostics d;
  const std::uint64_t trees = jobs::layout_trees();
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  EXPECT_EQ(jobs::layout_trees() - trees, 2u) << "the row at 0 and at 30";
  expect_rows(*x, col, {container(0, -2.5, -2.25, -0.5, 2.25, 0.25)});
  expect_rows(*x, top, {square(0, 0, 1.25)});
  expect_rows(*x, bottom, {square(0, 0, -1.25)});
  expect_travels(*x, after, {{10, 30, 30, 1, 0, -1.5, 0}});
}

// A take-over's point is where the span cut short had carried the node, from its rate: a rate of
// 1 / (p - 0.5) is not finite at the half way frame where the second span takes over, and is refused
// there, naming its pose.
TEST(LayoutTravel, ATakeOverPointThatIsNotFiniteIsRefused) {
  et::Package p(10);
  const ev::E q = p.b.param(0);
  const ev::E steep = 1.0 / (q - 0.5);
  const Row r = row(p, 3);
  const std::uint32_t first = p.frames(40), lead = p.frames(20), second = p.frames(40);
  p.t().root = p.par({first, p.seq({lead, second})});
  set_gap(pose(p, r.node, first, steep.id), r.node, 1);
  set_gap(pose(p, r.node, second), r.node, 2);
  ir::Diagnostics d;
  auto x = run(p, d);
  EXPECT_FALSE(x);
  const auto m = messages_of(d, "LAYOUT_UNSUPPORTED");
  ASSERT_EQ(m.size(), 1u) << et::messages(d);
  EXPECT_EQ(m[0], "the layout pose Composition.layout_poses[0] (scene.py:40): its rate is not a finite number at "
                  "frame 20, where another span takes over the nodes it moves, so the point it has carried them to "
                  "there is not a point: give it a rate that is finite over its span");
  EXPECT_EQ(d.items().size(), 1u) << et::messages(d);
}

// A span absorbed by several: two columns in a row 20 high, each growing its gap over [0, 60), and a
// pose over [20, 40) that sets both columns' align_self to End. For each column the span of its
// own gap governs, so the warning names both.
TEST(LayoutTravel, AnAbsorbedSpanNamesEverySpanThatGoverns) {
  et::Package p(10);
  const std::uint32_t root = jt::flex(p, 0, et::constant({0.5}), S::FlexAlign::Start);
  flex_of(p, root).height = et::constant({20});
  std::vector<std::uint32_t> cols;
  for (int c = 0; c < 2; ++c) {
    cols.push_back(jt::flex(p, root, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Column));
    for (int k = 0; k < 2; ++k) p.path(cols.back(), et::unit_square());
  }
  const std::uint32_t a = p.frames(60), b = p.frames(60), lead = p.frames(20), inner = p.frames(20);
  p.t().root = p.par({a, b, p.seq({lead, inner})});
  set_gap(pose(p, cols[0], a), cols[0], 1.5);
  set_gap(pose(p, cols[1], b), cols[1], 1.5);
  S::LayoutPoseT& down = pose(p, root, inner);
  for (const std::uint32_t c : cols) {
    S::LayoutItemT end;
    end.align_self = S::ItemAlign::End;
    set(down, c, std::move(end), {S::LayoutItem::VT_ALIGN_SELF});
  }
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  const auto w = messages_of(d, "LAYOUT_SPAN_ABSORBED");
  ASSERT_EQ(w.size(), 1u) << et::messages(d);
  EXPECT_EQ(d.items().size(), 1u) << et::messages(d);
  EXPECT_EQ(w[0], "the layout pose Composition.layout_poses[2] (scene.py:42): its span, frames 20 to 40, governs "
                  "none of the nodes this pose moves: over its frames they are governed by the spans of the layout "
                  "pose Composition.layout_poses[0] (scene.py:40), frames 0 to 60, and of the layout pose "
                  "Composition.layout_poses[1] (scene.py:41), frames 0 to 60" + kWins +
                  ", and travel over them to slots that include this pose, so this span shows nothing of its own. "
                  "End it after the others, or give it no span");
}

// The spans that govern an absorbed span's frames, not only the one it began in: [10, 30) begins
// inside [0, 40), and [20, 60) takes over from that one at 20, so both govern its frames.
TEST(LayoutTravel, AnAbsorbedSpanNamesTheSpansThatTakeOverInsideIt) {
  et::Package p(10);
  const Row r = row(p, 3);
  const std::uint32_t a = p.frames(40), lead_b = p.frames(10), b = p.frames(20), lead_c = p.frames(20),
                      c = p.frames(40);
  p.t().root = p.par({a, p.seq({lead_b, b}), p.seq({lead_c, c})});
  set_gap(pose(p, r.node, a), r.node, 1);
  set_gap(pose(p, r.node, b), r.node, 1.5);
  set_gap(pose(p, r.node, c), r.node, 2);
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  const auto w = messages_of(d, "LAYOUT_SPAN_ABSORBED");
  ASSERT_EQ(w.size(), 1u) << et::messages(d);
  EXPECT_EQ(d.items().size(), 1u) << et::messages(d);
  EXPECT_EQ(w[0], "the layout pose Composition.layout_poses[1] (scene.py:41): its span, frames 10 to 30, governs "
                  "none of the nodes this pose moves: over its frames they are governed by the spans of the layout "
                  "pose Composition.layout_poses[0] (scene.py:40), frames 0 to 40, and of the layout pose "
                  "Composition.layout_poses[2] (scene.py:42), frames 20 to 60" + kWins +
                  ", and travel over them to slots that include this pose, so this span shows nothing of its own. "
                  "End it after the others, or give it no span");
}

// A container that departs inside a departed one: an outer column (an inner column of two squares,
// then a square) leaves its row over [10, 30), and the inner column leaves the outer over [30, 50).
// The outer keeps its last box (7 high, in a row 10 high), the inner its own in it, and the square
// closes up to the outer's top, travelling there; the square after the outer in the row closes up
// at 30.
TEST(LayoutTravel, AContainerDepartingInsideADepartedOne) {
  et::Package p(10);
  const Row r = row(p, 0);
  flex_of(p, r.node).height = et::constant({10});
  const std::uint32_t outer = jt::flex(p, r.node, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Column);
  const std::uint32_t inner = jt::flex(p, outer, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Column);
  const std::uint32_t a = p.path(inner, et::unit_square()), b = p.path(inner, et::unit_square());
  const std::uint32_t s = p.path(outer, et::unit_square());
  const std::uint32_t after = p.path(r.node, et::unit_square());
  const std::uint32_t lead = p.frames(10), first = p.frames(20), second = p.frames(20), tail = p.frames(10);
  p.t().root = p.seq({lead, first, second, tail});
  const auto out = [] {
    S::LayoutItemT x;
    x.in_flow = false;
    return x;
  };
  set(pose(p, r.node, first), outer, out(), {S::LayoutItem::VT_IN_FLOW});
  set(pose(p, outer, second), inner, out(), {S::LayoutItem::VT_IN_FLOW});
  ir::Diagnostics d;
  const std::uint64_t trees = jobs::layout_trees();
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  EXPECT_EQ(jobs::layout_trees() - trees, 3u) << "the row at 0 and 30, the outer column alone at 50";
  // The outer (2 by 7) at the row's left edge; the inner (2 by 4.5) at its top, the square below.
  // Each column's first baseline is its first square's bottom edge.
  expect_rows(*x, outer, {container(0, -5, -3.5, -3, 3.5, 1.5)});
  expect_rows(*x, inner, {container(0, -1, -1, 1, 3.5, 1.5)});
  expect_rows(*x, a, {square(0, 0, 1.25)});
  expect_rows(*x, b, {square(0, 0, -1.25)});
  expect_rows(*x, s, {square(0, 0, -2.5), square(50, 0, 2.5)});
  expect_rows(*x, after, {square(0, -1.5, 0), square(30, -4, 0)});
  expect_travels(*x, s, {{30, 50, 50, 0, -2.5, 0, 2.5}});
  expect_travels(*x, after, {{10, 30, 30, -1.5, 0, -4, 0}});
  EXPECT_EQ(x->travel_count(), 2u);
}

// A departed grid: a grid of two squares (column gap 0.5) leaves its row over [10, 30), then its
// column gap grows to 1.5 over [30, 50). Its squares are laid out in its last box (4.5 wide) from
// its left edge: the first stays, the second travels right.
TEST(LayoutTravel, ADepartedGridKeepsItsLastBox) {
  et::Package p(10);
  const Row r = row(p, 0);
  const std::uint32_t g = jt::grid(p, r.node, 2, 1, et::constant({0.5}), et::constant({0}));
  const std::uint32_t left = p.path(g, et::unit_square()), right = p.path(g, et::unit_square());
  const std::uint32_t after = p.path(r.node, et::unit_square());
  const std::uint32_t lead = p.frames(10), leave = p.frames(20), grow = p.frames(20), tail = p.frames(10);
  p.t().root = p.seq({lead, leave, grow, tail});
  S::LayoutItemT out;
  out.in_flow = false;
  set(pose(p, r.node, leave), g, std::move(out), {S::LayoutItem::VT_IN_FLOW});
  S::GridContainerT wider;
  wider.column_gap = et::constant({1.5});
  set(pose(p, g, grow), g, std::move(wider), {S::GridContainer::VT_COLUMN_GAP});
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  expect_rows(*x, g, {container(0, -5, -1, -0.5, 1, -1)});
  expect_rows(*x, left, {square(0, -1.25, 0)});
  expect_rows(*x, right, {square(0, 1.25, 0), square(50, 2.25, 0)});
  expect_rows(*x, after, {square(0, 1, 0), square(30, -4, 0)});
  expect_travels(*x, left, {});
  expect_travels(*x, right, {{30, 50, 50, 1.25, 0, 2.25, 0}});
  expect_travels(*x, after, {{10, 30, 30, 1, 0, -4, 0}});
}

}  // namespace
