// Texts in the layout (src/layout_text.h): which texts a width can reach, and how each is to be
// set. The classification is tested on its own over the stage's data, and through the stage,
// which refuses every such text while setting a text at a width is not built, naming the text,
// the member and the node that states it. A text no width can reach is laid out as before.
#include <gtest/gtest.h>

#include <array>
#include <functional>
#include <numbers>
#include <string>
#include <tuple>
#include <vector>

#include "layout_css.h"
#include "layout_fixtures.h"
#include "layout_items.h"
#include "layout_text.h"

namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace jobs = palladion::daemon::jobs;
namespace jt = palladion::daemon::jobs::test;
namespace lc = palladion::daemon::jobs::layout;
namespace S = palladion::schema;

namespace {

// ------------------------------------------------------------------ the classification

lc::Input stated(double v) { return lc::Input{true, v, -1}; }

// A row, a column and a grid, as containers an item sits in.
lc::Container container_of_kind(bool grid, S::FlexDirection direction) {
  lc::Container c;
  c.grid = grid;
  c.direction = direction;
  return c;
}
const lc::Container kRow = container_of_kind(false, S::FlexDirection::Row);
const lc::Container kColumn = container_of_kind(false, S::FlexDirection::Column);
const lc::Container kGrid = container_of_kind(true, S::FlexDirection::Row);

std::string member_of(const std::optional<lc::Giver>& g) { return g ? std::string(g->member) : "(none)"; }

TEST(LayoutText, AnItemsOwnMembersThatGiveItAWidth) {
  lc::Member m;
  EXPECT_FALSE(lc::own_width(4, m, kRow)) << "the defaults give none";
  m.grow = 0, m.shrink = 0;
  EXPECT_FALSE(lc::own_width(4, m, kRow)) << "a grow or shrink of 0 is the default";
  for (const lc::Container& in : {kRow, kColumn, kGrid}) {
    lc::Member w;
    w.width = stated(3);
    const auto g = lc::own_width(4, w, in);
    ASSERT_TRUE(g);
    EXPECT_EQ(g->node, 4u);
    EXPECT_STREQ(g->member, "LayoutItem.width");
  }
  lc::Member grow, shrink, basis;
  grow.grow = 1;
  shrink.shrink = 2;
  basis.basis = stated(0);  // a basis of 0 is stated: it sizes the item
  EXPECT_EQ(member_of(lc::own_width(4, grow, kRow)), "LayoutItem.grow");
  EXPECT_EQ(member_of(lc::own_width(4, shrink, kRow)), "LayoutItem.shrink");
  EXPECT_EQ(member_of(lc::own_width(4, basis, kRow)), "LayoutItem.basis");
  // In a column grow, shrink and basis size the height, and a grid does not read them: they give
  // no width there.
  for (const lc::Member& x : {grow, shrink, basis}) {
    EXPECT_FALSE(lc::own_width(4, x, kColumn));
    EXPECT_FALSE(lc::own_width(4, x, kGrid));
  }
  lc::Member height;
  height.height = stated(2);
  EXPECT_FALSE(lc::own_width(4, height, kRow)) << "a height gives no width";
}

TEST(LayoutText, AContainersMembersThatGiveAWidth) {
  lc::Container row;
  row.node = 1;
  EXPECT_FALSE(lc::container_width(row));
  row.width = stated(5);
  const auto g = lc::container_width(row);
  ASSERT_TRUE(g);
  EXPECT_EQ(g->node, 1u);
  EXPECT_STREQ(g->member, "FlexContainer.width");

  // A column's height and a stretch are no trigger: neither changes the width a text is set at
  // (a stretch alone would move today's packages, which state none of the new members).
  lc::Container column;
  column.direction = S::FlexDirection::Column;
  column.align = S::FlexAlign::Stretch;
  column.height = stated(5);
  column.wrap = true;
  EXPECT_FALSE(lc::container_width(column));

  // A grid by its count of auto columns, at its default Stretch, gives none; a stated width or
  // stated column tracks (any of them, auto included) give one; row tracks do not.
  lc::Container grid;
  grid.grid = true;
  grid.columns = 3;
  EXPECT_FALSE(lc::container_width(grid));
  S::GridContainerT g1;
  auto add = [](std::vector<std::unique_ptr<S::GridTrackT>>& tracks, S::TrackSizing sizing) {
    auto t = std::make_unique<S::GridTrackT>();
    t->sizing = sizing;
    t->value = 1;
    tracks.push_back(std::move(t));
  };
  add(g1.row_tracks, S::TrackSizing::Fraction);
  add(g1.column_tracks, S::TrackSizing::Auto);
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::GridContainer::Pack(fbb, &g1));
  const S::GridContainer* packed = flatbuffers::GetRoot<S::GridContainer>(fbb.GetBufferPointer());
  grid.row_tracks = packed->row_tracks();
  EXPECT_FALSE(lc::container_width(grid)) << "row tracks give no width";
  grid.column_tracks = packed->column_tracks();
  EXPECT_EQ(member_of(lc::container_width(grid)), "GridContainer.column_tracks");
  grid.width = stated(4);
  EXPECT_EQ(member_of(lc::container_width(grid)), "GridContainer.width");
}

TEST(LayoutText, AWidthReachesDownTheTree) {
  lc::Container root, inner;
  root.node = 1;
  inner.node = 2;
  EXPECT_FALSE(lc::reach(root, nullptr, nullptr, std::nullopt));
  root.width = stated(5);
  const auto from_root = lc::reach(root, nullptr, nullptr, std::nullopt);
  ASSERT_TRUE(from_root);
  // A nested container under a container a width reaches is reached by it.
  lc::Member plain;
  const auto inherited = lc::reach(inner, &plain, &kRow, from_root);
  ASSERT_TRUE(inherited);
  EXPECT_EQ(inherited->node, 1u);
  // A nested container given a width by its parent (its grow, shrink or basis in a row) passes it to what is inside it, as a container's width above it would.
  lc::Member basis;
  basis.basis = stated(3);
  const auto given = lc::reach(inner, &basis, &kRow, std::nullopt);
  ASSERT_TRUE(given);
  EXPECT_EQ(given->node, 2u);
  EXPECT_STREQ(given->member, "LayoutItem.basis");
  EXPECT_FALSE(lc::reach(inner, &basis, &kGrid, std::nullopt)) << "a grid does not read basis";
  EXPECT_FALSE(lc::reach(inner, &basis, &kColumn, std::nullopt)) << "in a column, basis sizes the height";
  // The nearest member is named: the container's own width, then what it is given as an item.
  inner.width = stated(2);
  EXPECT_EQ(member_of(lc::reach(inner, &basis, &kRow, from_root)), "FlexContainer.width");
  EXPECT_EQ(lc::reach(inner, &basis, &kRow, from_root)->node, 2u);
}

TEST(LayoutText, TheSettingOfATypesetItem) {
  // What measure() gives: a typeset item upright at scale 1 has its baseline; a turned one has none.
  auto typeset = [](bool text, bool upright) {
    lc::Extent e;
    e.w = 2, e.h = 1, e.oy = 0.8;
    e.baseline = upright;
    e.text = text;
    return e;
  };
  const lc::Extent upright_text = typeset(true, true), turned_text = typeset(true, false);
  const lc::Extent equation = typeset(false, true), path;
  const std::optional<lc::Giver> reached = lc::Giver{1, "FlexContainer.width"}, none;
  lc::Member m, width, grow;
  width.width = stated(3);
  grow.grow = 1;

  auto setting = [](const lc::TextSetting& s) { return s.setting; };
  EXPECT_EQ(setting(lc::text_setting(5, upright_text, m, kRow, none)), lc::Setting::Box);
  const lc::TextSetting by_container = lc::text_setting(5, upright_text, m, kRow, reached);
  EXPECT_EQ(by_container.setting, lc::Setting::Leaf);
  EXPECT_EQ(member_of(by_container.by), "FlexContainer.width");
  const lc::TextSetting by_grow = lc::text_setting(5, upright_text, grow, kRow, none);
  EXPECT_EQ(by_grow.setting, lc::Setting::Leaf);
  EXPECT_EQ(by_grow.by->node, 5u);
  EXPECT_EQ(member_of(by_grow.by), "LayoutItem.grow");
  EXPECT_EQ(setting(lc::text_setting(5, upright_text, grow, kGrid, none)), lc::Setting::Box) << "unread in a grid";
  EXPECT_EQ(setting(lc::text_setting(5, upright_text, grow, kColumn, none)), lc::Setting::Box) << "the height";
  EXPECT_EQ(setting(lc::text_setting(5, upright_text, width, kColumn, none)), lc::Setting::Leaf);
  EXPECT_EQ(setting(lc::text_setting(5, upright_text, width, kGrid, none)), lc::Setting::Leaf);
  // Turned, stretched or mirrored: set alone at a width only where it states one; its grow,
  // shrink, basis and the containers' widths move its box and never its lines.
  const lc::TextSetting turned = lc::text_setting(5, turned_text, width, kRow, reached);
  EXPECT_EQ(turned.setting, lc::Setting::StatedWidth);
  EXPECT_EQ(member_of(turned.by), "LayoutItem.width");
  EXPECT_EQ(setting(lc::text_setting(5, turned_text, grow, kRow, reached)), lc::Setting::Box);
  // An equation never wraps, and anything else is no text.
  for (const lc::Member& x : {m, width, grow}) {
    EXPECT_EQ(setting(lc::text_setting(5, equation, x, kRow, reached)), lc::Setting::Box);
    EXPECT_EQ(setting(lc::text_setting(5, path, x, kRow, reached)), lc::Setting::Box);
  }
}

// ------------------------------------------------------------------ through the stage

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

constexpr const char* kSentence = "A short sentence that sets on several lines";

std::optional<jt::Laid> build(et::Package& p, ir::Diagnostics& d) {
  p.t().root = p.seq({p.frames(1)});
  return jt::build(p, d);
}

// The LAYOUT_UNSUPPORTED diagnostics that name `node`.
std::vector<std::string> refusals(const ir::Diagnostics& d, std::uint32_t node) {
  std::vector<std::string> out;
  for (const ir::Diagnostic& x : d.items())
    if (x.code->code == std::string_view("LAYOUT_UNSUPPORTED") &&
        x.message.find("(node " + std::to_string(node) + ")") != std::string::npos)
      out.push_back(x.message);
  return out;
}

std::size_t count_of(const ir::Diagnostics& d, std::string_view code) {
  std::size_t n = 0;
  for (const ir::Diagnostic& x : d.items()) n += x.code->code == code;
  return n;
}

bool has(const std::string& message, const std::string& part) { return message.find(part) != std::string::npos; }

// One package per trigger, each holding one text a width reaches; `by` names what gives it the
// width as the message does.
struct Trigger {
  std::string name;
  std::function<std::uint32_t(et::Package&, std::uint32_t& giver)> make;
  std::string member;  // the member; the message says "its own <member>" when the text states it
};

std::vector<Trigger> triggers() {
  return {
      {"its own width",
       [](et::Package& p, std::uint32_t& giver) {
         const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
         giver = jt::text(p, row, kSentence);
         item(p, giver).width = et::constant({2});
         return giver;
       },
       "LayoutItem.width"},
      {"grow in a row with a width",
       [](et::Package& p, std::uint32_t& giver) {
         const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
         flex_of(p, row).width = et::constant({20});
         giver = jt::text(p, row, "Short");
         item(p, giver).grow = 1;
         return giver;
       },
       "LayoutItem.grow"},
      {"shrink in a row with a width",
       [](et::Package& p, std::uint32_t& giver) {
         const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
         flex_of(p, row).width = et::constant({2});
         giver = jt::text(p, row, kSentence);
         item(p, giver).shrink = 1;
         return giver;
       },
       "LayoutItem.shrink"},
      {"basis",
       [](et::Package& p, std::uint32_t& giver) {
         const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
         giver = jt::text(p, row, kSentence);
         item(p, giver).basis = et::constant({2});
         return giver;
       },
       "LayoutItem.basis"},
      {"a grid's fraction column",
       [](et::Package& p, std::uint32_t& giver) {
         giver = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
         track(grid_of(p, giver).column_tracks, S::TrackSizing::Fraction, 1);
         return jt::text(p, giver, kSentence);
       },
       "GridContainer.column_tracks"},
      {"a column's width",
       [](et::Package& p, std::uint32_t& giver) {
         giver = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
         flex_of(p, giver).width = et::constant({2});
         return jt::text(p, giver, kSentence);
       },
       "FlexContainer.width"},
      {"a nested column given a width by its parent",
       [](et::Package& p, std::uint32_t& giver) {
         const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
         giver = jt::flex(p, row, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
         item(p, giver).basis = et::constant({2});
         return jt::text(p, giver, kSentence);
       },
       "LayoutItem.basis"},
      {"a grid's width two levels up",
       [](et::Package& p, std::uint32_t& giver) {
         giver = jt::grid(p, 0, 1, 0, et::constant({0}), et::constant({0}));
         grid_of(p, giver).width = et::constant({3});
         const std::uint32_t row = jt::flex(p, giver, et::constant({0}));
         return jt::text(p, row, kSentence);
       },
       "GridContainer.width"},
  };
}

// Each trigger refuses its text, once, naming the text, what gives it the width (its own member,
// or the member and the node that states it), that the setting is not built, and what to write.
TEST(LayoutText, EachTriggerRefusesTheTextNamingWhatGivesItAWidth) {
  for (const Trigger& t : triggers()) {
    et::Package p;
    std::uint32_t giver = 0;
    const std::uint32_t text = t.make(p, giver);
    ir::Diagnostics d;
    EXPECT_FALSE(build(p, d)) << t.name;
    EXPECT_EQ(count_of(d, "LAYOUT_UNSUPPORTED"), 1u) << t.name << "\n" << et::messages(d);
    const std::vector<std::string> r = refusals(d, text);
    ASSERT_EQ(r.size(), 1u) << t.name << "\n" << et::messages(d);
    const std::string by =
        giver == text ? "its own " + t.member : "the " + t.member + " of node " + std::to_string(giver);
    EXPECT_TRUE(has(r[0], "a width reaches this text through " + by + ",")) << t.name << "\n" << r[0];
    EXPECT_TRUE(has(r[0], "not built yet")) << r[0];
    EXPECT_TRUE(has(r[0], "state none of the members that give it a width")) << r[0];
    EXPECT_TRUE(has(r[0], "an Equation is unaffected")) << r[0];
  }
}

// The second class: a turned, stretched or mirrored text that states a width, which it is to be
// wrapped at along its own axis. Without a width of its own such a text is today's box, whatever
// reaches it (its grow, its container's width).
TEST(LayoutText, ATurnedOrStretchedTextWithAWidthIsRefused) {
  for (const auto& [name, id, value] : std::vector<std::tuple<std::string, S::PropertyId, std::vector<double>>>{
           {"turned", S::PropertyId::Angle, {std::numbers::pi / 2}},
           {"stretched", S::PropertyId::Scale, {2, 1, 1}},
           {"mirrored", S::PropertyId::Scale, {-1, 1, 1}},
       }) {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
    flex_of(p, row).width = et::constant({3});
    const std::uint32_t t = jt::text(p, row, kSentence);
    p.base(t, id, et::constant(value));
    item(p, t).width = et::constant({2});
    item(p, t).grow = 1;
    ir::Diagnostics d;
    EXPECT_FALSE(build(p, d)) << name;
    const std::vector<std::string> r = refusals(d, t);
    ASSERT_EQ(r.size(), 1u) << name << "\n" << et::messages(d);
    EXPECT_TRUE(has(r[0], "it is turned, stretched or mirrored and states its own LayoutItem.width")) << r[0];
    EXPECT_TRUE(has(r[0], "not built yet")) << r[0];
    EXPECT_TRUE(has(r[0], "remove its LayoutItem.width")) << r[0];
  }
}

// Every text a width reaches is reported in one build, one diagnostic each; the equation, the
// path and the turned text without a width beside them are not.
TEST(LayoutText, EveryTextAWidthReachesIsReportedOnce) {
  et::Package p;
  const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
  flex_of(p, col).width = et::constant({3});
  const std::uint32_t a = jt::text(p, col, kSentence);
  const std::uint32_t eq = jt::equation(p, col, "x^2 + y^2");
  const std::uint32_t b = jt::text(p, col, "Another sentence");
  item(p, b).width = et::constant({2});
  const std::uint32_t turned = jt::text(p, col, "Turned");
  p.base(turned, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
  p.path(col, et::unit_square());
  const std::uint32_t other = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
  track(grid_of(p, other).column_tracks, S::TrackSizing::Fraction, 1);
  const std::uint32_t c = jt::text(p, other, kSentence);
  ir::Diagnostics d;
  EXPECT_FALSE(build(p, d));
  EXPECT_EQ(count_of(d, "LAYOUT_UNSUPPORTED"), 3u) << et::messages(d);
  EXPECT_EQ(refusals(d, a).size(), 1u);
  EXPECT_EQ(refusals(d, b).size(), 1u);
  EXPECT_TRUE(has(refusals(d, b).at(0), "its own LayoutItem.width")) << "its own member is the nearest";
  EXPECT_EQ(refusals(d, c).size(), 1u);
  EXPECT_TRUE(refusals(d, eq).empty());
  EXPECT_TRUE(refusals(d, turned).empty());
}

// No trigger, no change: where nothing can give a text another width it builds, and its box is
// the typeset stage's box (its width, and its height and depth), as before.
TEST(LayoutText, WithoutATriggerATextIsTodaysBox) {
  const std::vector<std::pair<std::string, std::function<std::uint32_t(et::Package&)>>> cases = {
      {"a default grid with auto tracks",
       [](et::Package& p) {
         const std::uint32_t g = jt::grid(p, 0, 2, 0, et::constant({0}), et::constant({0}));
         p.path(g, et::unit_square());
         p.path(g, et::unit_square());
         return jt::text(p, g, kSentence);
       }},
      {"a column with align Stretch",
       [](et::Package& p) {
         const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
         p.path(col, et::unit_square());
         return jt::text(p, col, kSentence);
       }},
      {"a row with a gap",
       [](et::Package& p) {
         const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}));
         p.path(row, et::unit_square());
         return jt::text(p, row, kSentence);
       }},
      {"a wrapping column with a height",
       [](et::Package& p) {
         const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
         flex_of(p, col).height = et::constant({1});
         flex_of(p, col).wrap = true;
         return jt::text(p, col, kSentence);
       }},
      {"grow, shrink and basis in a grid, which reads none of them",
       [](et::Package& p) {
         const std::uint32_t g = jt::grid(p, 0, 1, 0, et::constant({0}), et::constant({0}));
         const std::uint32_t t = jt::text(p, g, kSentence);
         item(p, t).grow = 1;
         item(p, t).shrink = 1;
         item(p, t).basis = et::constant({1});
         return t;
       }},
      {"shrink and basis in a column, which size the height",
       [](et::Package& p) {
         const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
         const std::uint32_t t = jt::text(p, col, kSentence);
         item(p, t).shrink = 1;
         item(p, t).basis = et::constant({2});
         return t;
       }},
      {"a nested column given a basis in a column",
       [](et::Package& p) {
         const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
         const std::uint32_t inner = jt::flex(p, col, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
         item(p, inner).basis = et::constant({3});
         return jt::text(p, inner, kSentence);
       }},
      {"a nested row with grow in a grid",
       [](et::Package& p) {
         const std::uint32_t g = jt::grid(p, 0, 1, 0, et::constant({0}), et::constant({0}));
         const std::uint32_t row = jt::flex(p, g, et::constant({0}));
         item(p, row).grow = 1;
         return jt::text(p, row, kSentence);
       }},
  };
  for (const auto& [name, make] : cases) {
    et::Package p;
    const std::uint32_t text = make(p);
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << name << "\n" << et::messages(d);
    const S::TypesetResult& t = *l->typeset(text);
    const auto boxes = l->of(text);
    ASSERT_EQ(boxes.size(), 1u) << name;
    EXPECT_NEAR(boxes[0]->max()->x() - boxes[0]->min()->x(), t.width(), 1e-5) << name;
    if (name.find("basis in a column") == std::string::npos)  // a basis sizes its height there
      EXPECT_NEAR(boxes[0]->max()->y() - boxes[0]->min()->y(), t.height() + t.depth(), 1e-5) << name;
    EXPECT_DOUBLE_EQ(boxes[0]->baseline(), boxes[0]->origin()->y()) << name;
  }
}

// grow sizes an item's main axis, so in a column it gives a text height and no width: a text with
// grow 1, alone in a column 10 tall aligned to the start, builds, its box the typeset width by the
// whole height ([-w/2, w/2] x [-5, 5], the column as wide as the text and centred), and its origin
// (the left end of its first baseline) at the box's top-left corner plus the text's height above
// that baseline, which is also its baseline. The same text with grow 1 in a row 20 wide is reached
// by a width, and refused.
TEST(LayoutText, GrowInAColumnGivesATextHeightAndNoWidth) {
  {
    et::Package p;
    const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
    flex_of(p, col).height = et::constant({10});
    const std::uint32_t t = jt::text(p, col, kSentence);
    item(p, t).grow = 1;
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << et::messages(d);
    const S::TypesetResult& r = *l->typeset(t);
    const auto boxes = l->of(t);
    ASSERT_EQ(boxes.size(), 1u);
    const S::LayoutBox& b = *boxes[0];
    const double w = r.width();
    EXPECT_NEAR(b.min()->x(), -w / 2, 1e-5);
    EXPECT_NEAR(b.max()->x(), w / 2, 1e-5);
    EXPECT_NEAR(b.min()->y(), -5, 1e-5);
    EXPECT_NEAR(b.max()->y(), 5, 1e-5);
    EXPECT_NEAR(b.origin()->x(), -w / 2, 1e-5);
    EXPECT_NEAR(b.origin()->y(), 5 - r.height(), 1e-5);
    EXPECT_DOUBLE_EQ(b.baseline(), b.origin()->y());
  }
  {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start);
    flex_of(p, row).width = et::constant({20});
    const std::uint32_t t = jt::text(p, row, kSentence);
    item(p, t).grow = 1;
    ir::Diagnostics d;
    EXPECT_FALSE(build(p, d));
    const std::vector<std::string> r = refusals(d, t);
    ASSERT_EQ(r.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(r[0], "a width reaches this text through its own LayoutItem.grow,")) << r[0];
  }
}

// An equation never wraps: with every trigger stated it builds, a box of the width it is given.
TEST(LayoutText, AnEquationWithEveryTriggerBuilds) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
  flex_of(p, row).width = et::constant({2});
  const std::uint32_t e = jt::equation(p, row, "a + b + c + d + e + f");
  item(p, e).width = et::constant({1});
  item(p, e).grow = 1;
  item(p, e).shrink = 1;
  item(p, e).basis = et::constant({1});
  const std::uint32_t g = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
  track(grid_of(p, g).column_tracks, S::TrackSizing::Fraction, 1);
  const std::uint32_t e2 = jt::equation(p, g, "x^2");
  ir::Diagnostics d;
  const auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(l->of(e).size(), 1u);
  EXPECT_EQ(l->of(e2).size(), 1u);
}

// ------------------------------------------------------------------ the box an item is given

// Where the layout gives an item another size than its extent's (it states width or height, or
// grows or shrinks), its box is the border box the layout gave it and its extent sits at that
// box's top-left corner, overflowing a smaller box to the right and down; the evaluator reads only
// `origin`, so `origin` keeps the extent's offset from that corner. The shape is a 2 by 1
// rectangle whose local origin is 0.5 from its left edge and 0.75 below its top (x in
// [-0.5, 1.5], y in [-0.25, 0.75]), alone in a row aligned to the start, so the row is the item's
// box, centred: a box [x0, x1] x [y0, y1] puts the origin at (x0 + 0.5, y1 - 0.75).
TEST(LayoutText, AnItemsExtentSitsAtTheTopLeftCornerOfTheBoxItIsGiven) {
  using V = S::PathVerb;
  struct Case {
    std::string name;
    std::function<void(et::Package&, std::uint32_t row, std::uint32_t item)> state;
    std::array<double, 4> box;  // x0, y0, x1, y1
  };
  const std::vector<Case> cases = {
      {"wider: width 4", [](et::Package& p, std::uint32_t, std::uint32_t i) { item(p, i).width = et::constant({4}); },
       {-2, -0.5, 2, 0.5}},
      {"taller: height 3", [](et::Package& p, std::uint32_t, std::uint32_t i) { item(p, i).height = et::constant({3}); },
       {-1, -1.5, 1, 1.5}},
      {"narrower: width 1, overflowing to the right",
       [](et::Package& p, std::uint32_t, std::uint32_t i) { item(p, i).width = et::constant({1}); },
       {-0.5, -0.5, 0.5, 0.5}},
      {"shorter: height 0.5, overflowing downward",
       [](et::Package& p, std::uint32_t, std::uint32_t i) { item(p, i).height = et::constant({0.5}); },
       {-1, -0.25, 1, 0.25}},
      {"grown in a row 5 wide",
       [](et::Package& p, std::uint32_t row, std::uint32_t i) {
         flex_of(p, row).width = et::constant({5});
         item(p, i).grow = 1;
       },
       {-2.5, -0.5, 2.5, 0.5}},
      {"shrunk in a row 1 wide",
       [](et::Package& p, std::uint32_t row, std::uint32_t i) {
         flex_of(p, row).width = et::constant({1});
         item(p, i).shrink = 1;
       },
       {-0.5, -0.5, 0.5, 0.5}},
  };
  for (const Case& c : cases) {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start);
    const std::uint32_t i = p.path(row, et::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                                      {-0.5, -0.25, 1.5, -0.25, 1.5, 0.75, -0.5, 0.75}));
    c.state(p, row, i);
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << c.name << "\n" << et::messages(d);
    const auto boxes = l->of(i);
    ASSERT_EQ(boxes.size(), 1u) << c.name;
    const S::LayoutBox& b = *boxes[0];
    EXPECT_NEAR(b.min()->x(), c.box[0], 1e-5) << c.name;
    EXPECT_NEAR(b.min()->y(), c.box[1], 1e-5) << c.name;
    EXPECT_NEAR(b.max()->x(), c.box[2], 1e-5) << c.name;
    EXPECT_NEAR(b.max()->y(), c.box[3], 1e-5) << c.name;
    EXPECT_NEAR(b.origin()->x(), c.box[0] + 0.5, 1e-5) << c.name;
    EXPECT_NEAR(b.origin()->y(), c.box[3] - 0.75, 1e-5) << c.name;
  }
}

// ------------------------------------------------------------------ the count of library calls

// One side of the count (the other, a build holding a turned text that states a width making
// exactly one more, comes with setting a text at a width, beside it): a build with texts and
// containers makes the calls it always made, the typeset stage's one and the layout's one, and
// nothing in the stage adds one, whatever it holds (texts in a default grid and in a row, a turned
// text that a width cannot reach, equations with every trigger, nested containers, two roots and a
// swept length that gives a second pose).
TEST(LayoutTextCalls, WithoutATurnedTextThatStatesAWidthABuildMakesTwoCalls) {
  et::Package p(10);
  const std::uint32_t g = jt::grid(p, 0, 2, 0, et::constant({0.25}), et::constant({0}));
  jt::text(p, g, kSentence);
  jt::equation(p, g, "x^2");
  const std::uint32_t inner = jt::flex(p, g, et::constant({0}), S::FlexAlign::Baseline);
  jt::text(p, inner, "Inner");
  const std::uint32_t row = jt::flex(p, 0, et::expr({(0.25 + 0.25 * palladion::eval::floor(p.b.time())).id}));
  flex_of(p, row).width = et::constant({6});
  const std::uint32_t turned = jt::text(p, row, "Turned");
  p.base(turned, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
  item(p, turned).grow = 1;
  const std::uint32_t e = jt::equation(p, row, "a + b");
  item(p, e).width = et::constant({1});
  item(p, e).shrink = 1;
  item(p, e).basis = et::constant({1});
  p.t().root = p.seq({p.frames(25)});
  ir::Diagnostics d;
  const std::uint64_t before = jobs::typeset_calls(), trees = jobs::layout_trees();
  const auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls() - before, 2u);
  EXPECT_EQ(jobs::layout_trees() - trees, 4u) << "the grid once, the row at each of its three gaps";
}

}  // namespace
