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

using Origins = std::vector<std::tuple<std::int64_t, double, double>>;  // frame, x, y

void expect_rows(Posed& x, std::uint32_t node, const Origins& want) {
  const auto got = x.of(node);
  ASSERT_EQ(got.size(), want.size()) << "node " << node;
  for (std::size_t k = 0; k < want.size(); ++k) {
    EXPECT_EQ(got[k]->frame(), std::get<0>(want[k])) << "node " << node << ", row " << k;
    EXPECT_EQ(got[k]->origin()->x(), std::get<1>(want[k])) << "node " << node << ", row " << k;
    EXPECT_EQ(got[k]->origin()->y(), std::get<2>(want[k])) << "node " << node << ", row " << k;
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

// Ten frames, the span of twenty, ten more: at 10 fps the span is [10, 30). Returns the span.
std::uint32_t ten_span_ten(et::Package& p) {
  const std::uint32_t before = p.frames(10), span = p.frames(20), after = p.frames(10);
  p.t().root = p.seq({before, span, after});
  return span;
}

// ------------------------------------------------------------------ the span

// A row's gap grows from 0.5 to 1 over [10, 30): every square after the first travels from its
// slot at the old gap to its slot at the new one, the first (at the row's left edge) does not move
// and has no travel. The pose is a key pose of the row (a second box where one moved), and its
// counterfactual is one more tree of the same counted call. With a rate, the travel carries it.
TEST(LayoutTravel, AGapThatGrowsOverASpanMovesEveryItemAfterTheFirst) {
  for (const bool rated : {false, true}) {
    et::Package p(10);
    const ev::E q = p.b.param(0);
    const ev::E square = q * q;
    const Row r = row(p, 3);
    set_gap(pose(p, r.node, ten_span_ten(p), rated ? square.id : kLinear), r.node, 1);
    ir::Diagnostics d;
    const std::uint64_t calls = jobs::typeset_calls(), trees = jobs::layout_trees();
    auto x = run(p, d);
    ASSERT_TRUE(x) << et::messages(d);
    EXPECT_TRUE(d.items().empty()) << et::messages(d);
    EXPECT_EQ(jobs::typeset_calls() - calls, 1u) << "one counted call";
    EXPECT_EQ(jobs::layout_trees() - trees, 3u) << "frame 0, frame 30 and the pose's counterfactual";
    const std::uint32_t rate = rated ? square.id : kLinear;
    expect_rows(*x, r.items[0], {{0, -4, 0}});
    expect_rows(*x, r.items[1], {{0, -1.5, 0}, {30, -1, 0}});
    expect_rows(*x, r.items[2], {{0, 1, 0}, {30, 2, 0}});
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
  EXPECT_EQ(jobs::layout_trees() - trees, 2u) << "no counterfactual for a step";
  expect_rows(*x, r.items[1], {{0, -1.5, 0}, {10, -1, 0}});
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
  expect_rows(*x, r.items[0], {{0, -4, 0}, {30, -2, 0}});
  expect_rows(*x, r.items[1], {{0, -1.5, 0}, {30, 1, 0}});
  expect_rows(*x, r.items[2], {{0, 1, 0}, {30, 4, 0}});
  // Without the gap pose: 7 wide from x = -2: -1, 1.5, 4.
  expect_travels(*x, r.items[0], {{10, 30, 30, -4, 0, -2, 0}});
  expect_travels(*x, r.items[1], {{10, 30, 30, -1.5, 0, 1, 0}});
  expect_travels(*x, r.items[2], {});
}

// Two poses of one end that assign one member of one node different values are refused, naming
// both; equal values build. (Equal, neither pose moves anything by Z6's rule 3: with either left
// out the other still sets the gap, so the squares step at the end.)
TEST(LayoutTravel, TwoPosesOfOneEndGivingOneMemberTwoValuesAreRefused) {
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
    if (second == 1.0) {
      ASSERT_TRUE(x) << et::messages(d);
      expect_rows(*x, r.items[1], {{0, -1.5, 0}, {30, -1, 0}});
      EXPECT_EQ(x->travel_count(), 0u);
      continue;
    }
    EXPECT_FALSE(x);
    EXPECT_EQ(jobs::typeset_calls(), calls) << "refused before any call";
    const auto m = messages_of(d, "LAYOUT_POSE_CONFLICT");
    ASSERT_EQ(m.size(), 1u) << et::messages(d);
    EXPECT_EQ(m[0], "the layout pose Composition.layout_poses[0] (scene.py:40) and the layout pose "
                    "Composition.layout_poses[1] (scene.py:41) both end at frame 30 and assign the "
                    "FlexContainer.gap of node " + std::to_string(r.node) +
                        " different values, so the first of the two could never be seen: give them one value, or "
                        "end them at different times");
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
  expect_rows(*x, r.items[1], {{0, -1.5, 0}, {40, -0.5, 0}, {60, -1, 0}});
  expect_rows(*x, r.items[2], {{0, 1, 0}, {40, 3, 0}, {60, 2, 0}});
  expect_travels(*x, r.items[0], {});
  expect_travels(*x, r.items[1], {{0, 60, 60, -1.5, 0, -1, 0}});
  expect_travels(*x, r.items[2], {{0, 60, 60, 1, 0, 2, 0}});
  const auto w = messages_of(d, "LAYOUT_SPAN_ABSORBED");
  ASSERT_EQ(w.size(), 1u) << et::messages(d);
  EXPECT_EQ(w[0], "the layout pose Composition.layout_poses[1] (scene.py:41): its span, frames 20 to 40, lies inside "
                  "the span of the layout pose Composition.layout_poses[0] (scene.py:40), frames 0 to 60, which "
                  "governs every node this pose moves: they travel over that span to slots that include this pose, "
                  "and this span shows nothing of its own. End it after the other one, or give it no span");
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
  const ev::E square = q * q;
  const Row r = row(p, 3);
  const std::uint32_t first = p.frames(40), lead = p.frames(20), second = p.frames(40);
  p.t().root = p.par({first, p.seq({lead, second})});
  set_gap(pose(p, r.node, first, square.id), r.node, 1);
  set_gap(pose(p, r.node, second), r.node, 2);
  ir::Diagnostics d;
  auto x = run(p, d);
  ASSERT_TRUE(x) << et::messages(d);
  EXPECT_TRUE(d.items().empty()) << et::messages(d);
  expect_rows(*x, r.items[1], {{0, -1.5, 0}, {40, -1, 0}, {60, 0, 0}});
  expect_rows(*x, r.items[2], {{0, 1, 0}, {40, 2, 0}, {60, 4, 0}});
  expect_travels(*x, r.items[1], {{0, 40, 20, -1.5, 0, -1, 0, square.id}, {20, 60, 60, -1.375, 0, 0, 0}});
  expect_travels(*x, r.items[2], {{0, 40, 20, 1, 0, 2, 0, square.id}, {20, 60, 60, 1.25, 0, 4, 0}});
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
    expect_rows(*x, cols[c].node, {{0, at, 0}, {end, at, 0}});
    expect_travels(*x, cols[c].node, {});
    expect_rows(*x, cols[c].items[0], {{0, 0, 1.25}, {end, 0, 1.75}});
    expect_rows(*x, cols[c].items[1], {{0, 0, -1.25}, {end, 0, -1.75}});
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
    expect_rows(*x, r.items[0], {{0, -4, 0}});
    expect_rows(*x, b, {{joins ? 30 : 0, -1.5, 0}});
    expect_travels(*x, b, {});
    expect_rows(*x, r.items[2], joins ? Origins{{0, -1.5, 0}, {30, 1, 0}} : Origins{{0, 1, 0}, {30, -1.5, 0}});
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
  expect_rows(*x, col, {{0, -4, 0}, {30, -3.5, 0}});
  expect_rows(*x, after, {{0, -1.5, 0}, {30, -0.5, 0}});
  expect_rows(*x, inside, {{0, 0, 0}});
  expect_travels(*x, col, {{10, 30, 30, -4, 0, -3.5, 0}});
  expect_travels(*x, after, {{10, 30, 30, -1.5, 0, -0.5, 0}});
  expect_travels(*x, inside, {});
}

// A nested column (two squares, gap 0.5: 2 by 4.5) leaves its row's flow over [10, 30): it keeps
// its last box, nothing inside it moves (nothing is solved for it), and the square after it closes
// up. Then its own gap grows to 1.5 over [30, 50): its squares are laid out as in a root of its last
// box's size, from its top, so the first stays and the second, overflowing that box, travels down.
TEST(LayoutTravel, ANestedContainerLeavingTheFlowKeepsItsLastBox) {
  et::Package p(10);
  const Row r = row(p, 1);
  const std::uint32_t col = jt::flex(p, r.node, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Column);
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
  EXPECT_EQ(jobs::layout_trees() - trees, 4u)
      << "the row at 0 and 30, the first pose's counterfactual, the column alone at 50";
  expect_rows(*x, col, {{0, -1.5, 0}});
  expect_rows(*x, after, {{0, 1, 0}, {30, -1.5, 0}});
  expect_travels(*x, after, {{10, 30, 30, 1, 0, -1.5, 0}});
  expect_travels(*x, col, {});
  expect_rows(*x, top, {{0, 0, 1.25}});
  expect_rows(*x, bottom, {{0, 0, -1.25}, {50, 0, -2.25}});
  expect_travels(*x, top, {});
  expect_travels(*x, bottom, {{30, 50, 50, 0, -1.25, 0, -2.25}});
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
  expect_rows(*x, r.items[0], {{0, -4, 0}, {25, 0.5, 0}});  // at 25: from x = 5 - 4 - 1.5
  expect_rows(*x, r.items[1], {{0, -1.5, 0}, {10, -1, 0}, {20, -0.5, 0}, {25, 4, 0}});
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
// whose width goes from 20 to 21 keeps its line and builds, with three calls; a sentence whose width
// goes from 3 to 6 is refused, naming the pose that sets it.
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

}  // namespace
