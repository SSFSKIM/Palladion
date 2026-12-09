// Declared poses (src/layout_poses.h): a state's members read from the sets applied, the tie rule,
// and Z6's span rules as the layout stage resolves them, over plain values.
#include <gtest/gtest.h>

#include <utility>
#include <vector>

#include "layout_fixtures.h"
#include "layout_poses.h"

namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace jt = palladion::daemon::jobs::test;
namespace lp = palladion::daemon::jobs::layout_poses;
namespace S = palladion::schema;

namespace {

// ------------------------------------------------------------------ the declared state

S::LayoutPoseT& add_pose(et::Package& p, std::uint32_t node) {
  auto x = std::make_unique<S::LayoutPoseT>();
  x->container = node;
  p.pkg->composition->layout_poses.push_back(std::move(x));
  return *p.pkg->composition->layout_poses.back();
}

template <class State>
void add_set(S::LayoutPoseT& pose, std::uint32_t node, State state, std::vector<std::uint16_t> fields) {
  auto s = std::make_unique<S::LayoutSetT>();
  s->node = node;
  s->state.Set(std::move(state));
  s->fields = std::move(fields);
  pose.sets.push_back(std::move(s));
}

S::FlexContainerT flex_gap(S::ValueUnion gap) {
  S::FlexContainerT f;
  f.gap = std::move(gap);
  return f;
}

constexpr std::uint16_t kGap = lp::field(S::FlexContainer::VT_GAP);
constexpr std::uint16_t kPadding = lp::field(S::FlexContainer::VT_PADDING);
constexpr std::uint16_t kInFlow = lp::field(S::LayoutItem::VT_IN_FLOW);
constexpr std::uint16_t kWidth = lp::field(S::LayoutItem::VT_WIDTH);

double constant_of(S::Value type, const void* v) {
  EXPECT_EQ(type, S::Value::Constant);
  return type == S::Value::Constant ? static_cast<const S::Constant*>(v)->values()->Get(0) : 0;
}

TEST(LayoutPosesState, TheFieldIdsAreTheSchemas) {
  EXPECT_EQ(kGap, 5);  // a Value member is named by its value's id
  EXPECT_EQ(kPadding, 7);
  EXPECT_EQ(lp::field(S::FlexContainer::VT_WIDTH), 9);
  EXPECT_EQ(lp::field(S::GridContainer::VT_JUSTIFY_ITEMS), 16);
  EXPECT_EQ(kInFlow, 0);
  EXPECT_EQ(kWidth, 14);
  EXPECT_EQ(lp::field(S::LayoutItem::VT_HEIGHT), 16);
  EXPECT_LT(lp::field(S::LayoutItem::VT_HEIGHT), lp::kFields);
}

// A set's members are read from its state from then on, every other member from where it was;
// a node with no LayoutItem reads the defaults; a Value member a set names with no value in its
// state is absent.
TEST(LayoutPosesState, ASetsMembersAreReadFromItsStateAndTheRestFromWhereTheyWere) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}), S::FlexAlign::Center, S::FlexDirection::Row,
                                     et::constant({0.1}));
  const std::uint32_t a = p.path(row, et::unit_square());
  const std::uint32_t b = p.path(row, et::unit_square());
  auto& li = p.pkg->composition->nodes[b]->layout_item;
  li = std::make_unique<S::LayoutItemT>();
  li->width = et::constant({3});
  S::LayoutPoseT& first = add_pose(p, row);
  add_set(first, row, flex_gap(et::constant({1})), {kGap});
  S::LayoutItemT out;
  out.in_flow = false;
  add_set(first, a, std::move(out), {kInFlow});
  S::LayoutPoseT& second = add_pose(p, row);
  add_set(second, b, S::LayoutItemT{}, {kWidth});  // width named, none given: back to its content's size
  const S::ScenePackage& pkg = p.pack();

  lp::Sources s = lp::base_sources(pkg);
  const auto& gap0 = lp::flex(s[row].kind[kGap]);
  EXPECT_EQ(constant_of(gap0.gap_type(), gap0.gap()), 0.5);
  EXPECT_TRUE(lp::item(s[a].item[kInFlow]).in_flow()) << "no LayoutItem: the defaults";
  EXPECT_EQ(s[a].item[kInFlow].table, nullptr);

  const auto& poses = *pkg.composition()->layout_poses();
  for (const S::LayoutSet* set : *poses.Get(0)->sets()) lp::apply(s, *set, 0);
  const auto& gap1 = lp::flex(s[row].kind[kGap]);
  EXPECT_EQ(constant_of(gap1.gap_type(), gap1.gap()), 1);
  EXPECT_EQ(s[row].kind[kGap].pose, 0);
  const auto& padding = lp::flex(s[row].kind[kPadding]);
  EXPECT_EQ(constant_of(padding.padding_type(), padding.padding()), 0.1) << "a member no set names keeps its value";
  EXPECT_EQ(s[row].kind[kPadding].pose, -1);
  EXPECT_FALSE(lp::item(s[a].item[kInFlow]).in_flow());
  EXPECT_EQ(s[a].item[kWidth].table, nullptr) << "the set names in_flow only";

  const auto& width1 = lp::item(s[b].item[kWidth]);
  EXPECT_EQ(constant_of(width1.width_type(), width1.width()), 3);
  for (const S::LayoutSet* set : *poses.Get(1)->sets()) lp::apply(s, *set, 1);
  EXPECT_EQ(lp::item(s[b].item[kWidth]).width_type(), S::Value::NONE);
  EXPECT_EQ(s[b].item[kWidth].pose, 1);
}

// Two poses (of one end) tie where they assign one member of one node different values: equal
// values, other members and other nodes are no tie. Values compare as written: a Constant's
// values, an ExprRef's outputs, a grid's tracks.
TEST(LayoutPosesState, TiesAreOneMemberOfOneNodeGivenDifferentValues) {
  et::Package p;
  const ev::E t = p.b.time();
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
  const std::uint32_t a = p.path(row, et::unit_square());
  const std::uint32_t g = jt::grid(p, 0, 2, 0, et::constant({0}), et::constant({0}));
  const auto pose_gap = [&](S::ValueUnion v) {
    add_set(add_pose(p, row), row, flex_gap(std::move(v)), {kGap});
  };
  pose_gap(et::constant({1}));                // 0
  pose_gap(et::constant({2}));                // 1: ties 0
  pose_gap(et::constant({1}));                // 2: ties 1, not 0
  {
    S::FlexContainerT f;
    f.padding = et::constant({2});
    add_set(add_pose(p, row), row, std::move(f), {kPadding});  // 3: another member
  }
  {
    S::LayoutItemT w;
    w.width = et::constant({2});
    add_set(add_pose(p, row), a, std::move(w), {kWidth});  // 4: another node
  }
  pose_gap(et::expr({t.id}));                 // 5: ties 0, 1 and 2
  pose_gap(et::expr({t.id}));                 // 6: the same outputs as 5
  const auto tracks = [&](double fr) {
    S::GridContainerT x;
    auto k = std::make_unique<S::GridTrackT>();
    k->sizing = S::TrackSizing::Fraction;
    k->value = fr;
    x.column_tracks.push_back(std::move(k));
    add_set(add_pose(p, g), g, std::move(x), {lp::field(S::GridContainer::VT_COLUMN_TRACKS)});
  };
  tracks(1);  // 7
  tracks(1);  // 8: equal
  tracks(2);  // 9: ties 7 and 8
  const S::ScenePackage& pkg = p.pack();

  const auto pairs = [&](std::vector<std::uint32_t> poses) {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> out;
    for (const lp::Tie& x : lp::ties(pkg, poses)) out.emplace_back(x.first, x.second);
    return out;
  };
  using P = std::vector<std::pair<std::uint32_t, std::uint32_t>>;
  EXPECT_EQ(pairs({0, 1, 2, 3, 4}), (P{{0, 1}, {1, 2}}));
  EXPECT_EQ(pairs({0, 2, 3, 4}), P{});
  EXPECT_EQ(pairs({5, 6}), P{});
  EXPECT_EQ(pairs({0, 5}), (P{{0, 5}}));
  EXPECT_EQ(pairs({7, 8, 9}), (P{{7, 9}, {8, 9}}));
  const std::vector<lp::Tie> one = lp::ties(pkg, std::vector<std::uint32_t>{0, 1});
  ASSERT_EQ(one.size(), 1u);
  EXPECT_EQ(one[0].node, row);
  EXPECT_EQ(one[0].member, "FlexContainer.gap");
}

// ------------------------------------------------------------------ spans and travels

std::vector<lp::Governing> governing(std::vector<lp::Span> spans, std::vector<lp::Absorbed>* absorbed = nullptr) {
  std::vector<lp::Absorbed> a;
  auto g = lp::governing(spans, a);
  if (absorbed) *absorbed = a;
  return g;
}

double progress(const lp::Span& s, std::int64_t at) { return double(at - s.start) / double(s.end - s.start); }

// Linear where the span is, else smoothstep.
double reached(const lp::Span& s, std::int64_t at) {
  const double p = progress(s, at);
  return s.rate == lp::kLinear ? p : p * p * (3 - 2 * p);
}

TEST(LayoutPosesGoverning, SpansApartEachGovernTheirOwnFrames) {
  const auto g = governing({{10, 20}, {30, 45}, {20, 30}});
  ASSERT_EQ(g.size(), 3u);
  EXPECT_EQ(g[0].span, 0u);
  EXPECT_EQ(g[1].span, 2u);  // sorted by start
  EXPECT_EQ(g[2].span, 1u);
  for (const auto& x : g) EXPECT_GT(x.until, x.start);
  EXPECT_EQ(g[0].until, 20);
  EXPECT_EQ(g[1].start, 20);
}

TEST(LayoutPosesGoverning, ASpanInsideOneEndingLaterIsAbsorbedAndReported) {
  std::vector<lp::Absorbed> absorbed;
  const auto g = governing({{0, 100, lp::kLinear, 0}, {20, 50, lp::kLinear, 1}, {60, 100, lp::kLinear, 2}}, &absorbed);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].until, 100);
  ASSERT_EQ(absorbed.size(), 2u);  // an equal end goes to the one that started first
  EXPECT_EQ(absorbed[0].span, 1u);
  EXPECT_EQ(absorbed[0].by, 0u);
  EXPECT_EQ(absorbed[1].span, 2u);
}

TEST(LayoutPosesGoverning, ASpanEndingLaterTakesOverAtItsStart) {
  std::vector<lp::Absorbed> absorbed;
  const auto g = governing({{0, 50, lp::kLinear, 0}, {20, 80, lp::kLinear, 1}, {30, 60, lp::kLinear, 2}}, &absorbed);
  ASSERT_EQ(g.size(), 2u);
  EXPECT_EQ(g[0].span, 0u);
  EXPECT_EQ(g[0].until, 20);  // cut short
  EXPECT_EQ(g[1].span, 1u);
  EXPECT_EQ(g[1].start, 20);
  EXPECT_EQ(g[1].until, 80);
  ASSERT_EQ(absorbed.size(), 1u);  // the third begins inside the second, which ends later
  EXPECT_EQ(absorbed[0].span, 2u);
  EXPECT_EQ(absorbed[0].by, 1u);
}

TEST(LayoutPosesGoverning, EqualSpansTheFirstDeclaredGoverns) {
  std::vector<lp::Absorbed> absorbed;
  const auto g = governing({{5, 9, 7, 3}, {5, 9, 8, 1}}, &absorbed);
  ASSERT_EQ(g.size(), 1u);
  EXPECT_EQ(g[0].span, 1u) << "pose 1 is declared before pose 3";
  ASSERT_EQ(absorbed.size(), 1u);
  EXPECT_EQ(absorbed[0].span, 0u);
}

TEST(LayoutPosesTravels, FromTheSlotBeforeTheStartToTheSlotAtThePose) {
  const std::vector<lp::Slot> slots{{0, 1.0, 2.0}, {30, 4.0, -1.0}};
  const std::vector<lp::Span> spans{{10, 30}};
  const auto t = lp::travels(slots, spans, governing(spans), reached);
  ASSERT_EQ(t.size(), 1u);
  EXPECT_EQ(t[0].start, 10);
  EXPECT_EQ(t[0].end, 30);
  EXPECT_EQ(t[0].until, 30);
  EXPECT_EQ(t[0].from[0], 1.0);
  EXPECT_EQ(t[0].from[1], 2.0);
  EXPECT_EQ(t[0].to[0], 4.0);
  EXPECT_EQ(t[0].to[1], -1.0);
}

// A pose at the span's very start lies inside [S, E): the travel leaves from the slot before it
// (the left limit), and the pose's slot never shows on its own (scratch library: from that slot).
TEST(LayoutPosesTravels, APoseAtTheSpansStartShowsNoStepOfItsOwn) {
  const std::vector<lp::Slot> slots{{0, 0.0, 0.0}, {10, 1.0, 0.0}, {30, 5.0, 0.0}};
  const std::vector<lp::Span> spans{{10, 30}};
  const auto t = lp::travels(slots, spans, governing(spans), reached);
  ASSERT_EQ(t.size(), 1u);
  EXPECT_EQ(t[0].from[0], 0.0);
  EXPECT_EQ(t[0].to[0], 5.0);
}

TEST(LayoutPosesTravels, APoseInsideASpanMovesTheDestinationAndIsHidden) {
  // The pose at 20 (a swept input, say) falls inside [10, 30): one travel from the slot at 10
  // to the slot at 30, and the slot at 20 never shows.
  const std::vector<lp::Slot> slots{{0, 0.0, 0.0}, {20, 9.0, 9.0}, {30, 2.0, 0.0}};
  const std::vector<lp::Span> spans{{10, 30}};
  const auto t = lp::travels(slots, spans, governing(spans), reached);
  ASSERT_EQ(t.size(), 1u);
  EXPECT_EQ(t[0].from[0], 0.0);
  EXPECT_EQ(t[0].to[0], 2.0);
}

TEST(LayoutPosesTravels, ANodeThatDoesNotMoveGetsNoTravelUnlessASlotWouldShowThrough) {
  const std::vector<lp::Span> spans{{10, 30}};
  const std::vector<lp::Slot> still{{0, 3.0, 3.0}};
  EXPECT_TRUE(lp::travels(still, spans, governing(spans), reached).empty());
  const std::vector<lp::Slot> there_and_back{{0, 3.0, 3.0}, {20, 8.0, 3.0}, {30, 3.0, 3.0}};
  const auto t = lp::travels(there_and_back, spans, governing(spans), reached);
  ASSERT_EQ(t.size(), 1u);  // written, so that the slot at 20 is hidden
  EXPECT_EQ(t[0].from[0], t[0].to[0]);
  const std::vector<lp::Slot> at_start{{0, 3.0, 3.0}, {10, 8.0, 3.0}, {30, 3.0, 3.0}};
  EXPECT_EQ(lp::travels(at_start, spans, governing(spans), reached).size(), 1u) << "the slot at the start too";
}

TEST(LayoutPosesTravels, ATakeOverStartsFromWhereTheNodeIs) {
  // [0, 40) toward x = 8, cut at 20 by [20, 60) toward x = -4. At 20 the first has gone
  // smooth(0.5) = half way: x = 4, where the second starts.
  const std::vector<lp::Slot> slots{{0, 0.0, 1.0}, {40, 8.0, 1.0}, {60, -4.0, 1.0}};
  const std::vector<lp::Span> spans{{0, 40, 5, 0}, {20, 60, 6, 1}};
  std::vector<std::pair<std::uint32_t, std::int64_t>> asked;
  const auto t = lp::travels(slots, spans, governing(spans), [&](const lp::Span& s, std::int64_t at) {
    asked.emplace_back(s.rate, at);
    return reached(s, at);
  });
  ASSERT_EQ(t.size(), 2u);
  EXPECT_EQ(t[0].until, 20);
  EXPECT_EQ(t[0].end, 40);
  EXPECT_EQ(t[0].to[0], 8.0);
  EXPECT_EQ(t[1].start, 20);
  EXPECT_EQ(t[1].from[0], 4.0);
  EXPECT_EQ(t[1].from[1], 1.0);
  EXPECT_EQ(t[1].to[0], -4.0);
  EXPECT_EQ(t[1].rate, 6u);
  ASSERT_EQ(asked.size(), 1u);  // the first span's rate, at the frame it was cut short
  EXPECT_EQ(asked[0].first, 5u);
  EXPECT_EQ(asked[0].second, 20);
}

TEST(LayoutPosesTravels, ASecondTakeOverCarriesOnFromTheFirst) {
  const std::vector<lp::Slot> slots{{0, 0.0, 0.0}, {40, 8.0, 0.0}, {60, -4.0, 0.0}, {90, 10.0, 0.0}};
  const std::vector<lp::Span> spans{{0, 40}, {20, 60}, {40, 90}};  // linear rates
  const auto t = lp::travels(slots, spans, governing(spans), reached);
  ASSERT_EQ(t.size(), 3u);
  EXPECT_EQ(t[1].from[0], 4.0);                       // 0 -> 8, half way
  EXPECT_EQ(t[2].from[0], 4.0 + (-4.0 - 4.0) * 0.5);  // 4 -> -4, half way
  EXPECT_EQ(t[2].to[0], 10.0);
}

// A span that begins where the one before it ends starts from the point that one reached at its
// end: its slot where its rate ends at 1, and where it ends elsewhere (there and back), there.
TEST(LayoutPosesTravels, ASpanThatBeginsWhereOneEndsStartsWhereThatOneLeftTheNode) {
  const std::vector<lp::Slot> slots{{0, 0.0, 0.0}, {10, 4.0, 0.0}, {20, 8.0, 0.0}};
  const std::vector<lp::Span> spans{{0, 10, 5, 0}, {10, 20, lp::kLinear, 1}};
  const auto t = lp::travels(slots, spans, governing(spans), reached);
  ASSERT_EQ(t.size(), 2u);
  EXPECT_EQ(t[0].until, 10);
  EXPECT_EQ(t[1].from[0], 4.0) << "smoothstep ends at 1: the slot exactly";
  const auto back = lp::travels(slots, spans, governing(spans), [](const lp::Span& s, std::int64_t at) {
    const double p = progress(s, at);
    return s.rate == lp::kLinear ? p : 4 * p * (1 - p);  // there and back
  });
  ASSERT_EQ(back.size(), 2u);
  EXPECT_EQ(back[1].from[0], 0.0) << "it came back to where it started";
}

TEST(LayoutPosesTravels, AnItemWhoseFirstSlotIsAtThePoseSitsThereThroughTheSpan) {
  // It joins the flow at 30: it has no earlier slot, so before its first the first applies.
  const std::vector<lp::Slot> slots{{30, 2.0, 0.0}};
  const std::vector<lp::Span> spans{{10, 30}};
  EXPECT_TRUE(lp::travels(slots, spans, governing(spans), reached).empty());
}

TEST(LayoutPosesTravels, AnItemThatLeavesKeepsItsLastSlot) {
  // It leaves the flow at 30: no slot at 30, so its last holds through the span and after.
  const std::vector<lp::Slot> slots{{0, 2.0, 0.0}};
  const std::vector<lp::Span> spans{{10, 30}};
  EXPECT_TRUE(lp::travels(slots, spans, governing(spans), reached).empty());
}

}  // namespace
