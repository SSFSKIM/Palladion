// Texts in the layout (src/layout_text.h): which texts a width can reach, and how each is set.
// The classification is tested on its own over the stage's data, and through the stage, which
// sets every such text at the width the layout gives it: an upright text as a typeset leaf of the
// layout at its solved width, a turned, stretched or mirrored one alone at the width it states.
// Each re-set text keeps one TypesetResult, compared with the same text set alone by the library.
// A text no width can reach is laid out as before.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <numbers>
#include <string>
#include <tuple>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "layout_css.h"
#include "layout_fixtures.h"
#include "layout_items.h"
#include "layout_text.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/ir/reflect.h"
#include "palladion/ir/schema.h"
#include "palladion_typeset.h"
#include "typeset_call.h"

namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace jobs = palladion::daemon::jobs;
namespace detail = palladion::daemon::jobs::detail;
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
  // shrink and basis resize its box and never its lines, and a container's width reaches nothing.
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
const std::string& source_of(et::Package& p, std::uint32_t text) {
  return p.pkg->composition->nodes[text]->kind.AsText()->source;
}

constexpr const char* kSentence = "A short sentence that sets on several lines";
constexpr const char* kShort = "Short words";
constexpr double kEm = jt::kTextEm;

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

// ------------------------------------------------------------------ the text set alone

// `source` set alone by the typesetting library as the typeset stage asks for a Text of the
// fixtures (the default face, weight 400, upright), at `wrap` em (0: on one line). A direct,
// uncounted call, so the counts of the build's calls hold.
std::unique_ptr<detail::Arena> set_alone(const std::string& source, float wrap) {
  PldTsRequest q{};
  q.kind = PLD_TS_TEXT;
  q.source = {source.data(), source.size()};
  q.weight = 400;
  q.wrap_width = wrap;
  auto a = std::make_unique<detail::Arena>();
  if (pld_typeset(&q, 1, &a->r) != PLD_TS_OK || a->r->results[0].status != PLD_TS_OK) {
    ADD_FAILURE() << "the library did not set \"" << source << "\" at " << wrap << " em";
    pld_typeset_free(a->r);
    a->r = nullptr;
  }
  return a;
}

// The bound between a leaf's TypesetResult and the same text set alone. The library returns a
// leaf's content as the content set alone with every length (width, height, depth, each item's
// transform) multiplied by the leaf's scale in single precision, one rounding each
// (palladion_typeset.h, PLD_TS_NODE_SCALE), and the stage divides that same scale back out in
// double. So each of width, height and depth is within 2^-24 of its own magnitude, and each
// outline coordinate (three terms of an item's transform: a x + c y + e) within 2^-24 of the sum
// of the terms' magnitudes; what is left is double rounding. A text set alone is written exactly.
constexpr double kSingle = 0x1p-24;

// Whether text `node`'s TypesetResult is `source` set alone at `wrap` em, in frame units of `size`
// per em (the typeset stage's units): bit for bit where `exact` (a text set alone), else within
// the leaf's bound. The outline is compared point by point, verbs and all.
::testing::AssertionResult set_alone_at(const jt::Laid& l, std::uint32_t node, const std::string& source,
                                        double size, float wrap, bool exact) {
  const S::TypesetResult* r = l.typeset(node);
  if (r == nullptr) return ::testing::AssertionFailure() << "node " << node << " has no TypesetResult";
  const auto alone = set_alone(source, wrap);
  if (alone->r == nullptr) return ::testing::AssertionFailure() << "not set alone";
  const PldTsResults& a = *alone->r;
  const PldTsContent& c = a.results[0].content;
  auto off = [&](double got, double want, double magnitude) {
    return exact ? got != want : !(std::abs(got - want) <= kSingle * magnitude * (1 + 1e-9) + 1e-14 * (1 + magnitude));
  };
  const std::array<std::tuple<const char*, double, float>, 3> lengths{
      {{"width", r->width(), c.width}, {"height", r->height(), c.height}, {"depth", r->depth(), c.depth}}};
  for (const auto& [name, got, em] : lengths)
    if (const double want = size * double(em); off(got, want, std::abs(want)))
      return ::testing::AssertionFailure() << name << " " << got << ", set alone " << want;
  std::vector<std::uint8_t> verbs;
  std::vector<double> want, magnitude;
  for (std::size_t i = 0; i < c.item_count; ++i) {
    const PldTsItem& it = c.items[i];
    const PldTsOutline& o = a.outlines[it.outline];
    const float* t = it.transform;
    for (std::uint32_t v = 0; v < o.verb_count; ++v) verbs.push_back(a.verbs[o.first_verb + v]);
    for (std::uint32_t k = 0; k < o.point_count; ++k) {
      const double x = a.points[2 * (o.first_point + k)], y = a.points[2 * (o.first_point + k) + 1];
      want.push_back(size * (double(t[0]) * x + double(t[2]) * y + double(t[4])));
      magnitude.push_back(size * (std::abs(double(t[0]) * x) + std::abs(double(t[2]) * y) + std::abs(double(t[4]))));
      want.push_back(size * (double(t[1]) * x + double(t[3]) * y + double(t[5])));
      magnitude.push_back(size * (std::abs(double(t[1]) * x) + std::abs(double(t[3]) * y) + std::abs(double(t[5]))));
    }
  }
  const auto bytes = l.c->resource(r->outlines()->index());
  const S::PathData* path = flatbuffers::GetRoot<S::PathData>(bytes.data());
  if (!path->verbs() || !path->points() || path->verbs()->size() != verbs.size() ||
      path->points()->size() != want.size())
    return ::testing::AssertionFailure() << "the outline is not the one set alone (" << want.size() / 2
                                         << " points set alone)";
  for (std::size_t v = 0; v < verbs.size(); ++v)
    if (path->verbs()->Get(std::uint32_t(v)) != verbs[v]) return ::testing::AssertionFailure() << "verb " << v;
  for (std::size_t k = 0; k < want.size(); ++k)
    if (off(path->points()->Get(std::uint32_t(k)), want[k], magnitude[k]))
      return ::testing::AssertionFailure() << "coordinate " << k << " is " << path->points()->Get(std::uint32_t(k))
                                           << ", set alone " << want[k];
  return ::testing::AssertionSuccess();
}

// A text's height and depth over those of its one-line setting: about its number of lines.
double lines(const S::TypesetResult& r, const std::string& source, double size) {
  const auto one = set_alone(source, 0);
  if (one->r == nullptr) return 0;
  const PldTsContent& c = one->r->results[0].content;
  return (r.height() + r.depth()) / (size * (double(c.height) + double(c.depth)));
}

// The width the library sets a leaf at, in its own em: its solved content-box width in the
// tree's em (its box, written in its container's coordinates, times `k`, the product of the
// scales of the containers above it) over its scale (font size times its own scale `s` times
// k), in single precision, as the stage sends the scale and the library divides.
float leaf_wrap(const S::LayoutBox& b, double size, double s = 1, double k = 1) {
  return float((b.max()->x() - b.min()->x()) * k) / float(size * s * k);
}

// A text's extent sits at the top-left corner of the box it is given: its origin (the left end
// of its first baseline) is the corner plus its height above that baseline (times `s`, its own
// scale, in its container's coordinates), and its baseline is that origin's.
void expect_at_top_left(const S::LayoutBox& b, const S::TypesetResult& r, double s, const std::string& what) {
  EXPECT_NEAR(b.origin()->x(), b.min()->x(), 1e-5) << what;
  EXPECT_NEAR(b.origin()->y(), b.max()->y() - s * r.height(), 1e-5) << what;
  EXPECT_DOUBLE_EQ(b.baseline(), b.origin()->y()) << what;
}

// Every Text and Equation node has exactly one TypesetResult.
void expect_one_result_each(et::Package& p, const jt::Laid& l) {
  std::vector<int> results(p.pkg->composition->nodes.size(), 0);
  for (const S::TypesetResult* t : *l.baked().typeset()) ++results.at(t->node());
  for (std::size_t i = 0; i < results.size(); ++i) {
    const auto kind = p.pkg->composition->nodes[i]->kind.type;
    EXPECT_EQ(results[i], kind == S::NodeKind::Text || kind == S::NodeKind::Equation ? 1 : 0) << "node " << i;
  }
}

// A Glyph child for each item of `source` set alone on one line (the typeset stage's setting),
// keyed as the glyph stage binds them.
void declare_glyphs(et::Package& p, std::uint32_t text, const std::string& source) {
  const auto a = set_alone(source, 0);
  ASSERT_TRUE(a->r);
  const PldTsContent& c = a->r->results[0].content;
  std::vector<std::array<std::uint32_t, 2>> ranges;
  for (std::size_t i = 0; i < c.item_count; ++i) ranges.push_back({c.items[i].source_start, c.items[i].source_end});
  for (const ev::GlyphKey& key : ev::item_keys(ranges)) {
    S::GlyphT g;
    g.source_start = key.start;
    g.source_end = key.end;
    g.ordinal = key.ordinal;
    S::NodeKindUnion k;
    k.Set(std::move(g));
    const std::uint32_t n = p.add(std::move(k), text, "Glyph");
    p.pkg->composition->nodes[n]->key =
        "g" + std::to_string(key.start) + "_" + std::to_string(key.end) + "_" + std::to_string(key.ordinal);
  }
}

// ------------------------------------------------------------------ an upright text: a leaf

// The design's test (C3 AD11): a column 4 wide, narrower than the sentence on one line, holds the
// sentence and a 2 by 2 square. The text wraps at the column's width: its TypesetResult is the
// sentence set alone at 4 frame units (several lines, within the leaf's bound), and the square
// sits right below it. The library's leaf reports its longest line, not the width it was given
// (CSS's fit-content): stretched across the column (align Stretch) its box is the column's
// content width, and at the column's start it is its longest line. Either way the text sits at
// its box's top-left corner.
TEST(LayoutText, AContainersWidthReachesATextAndItIsSetAtTheSolvedWidth) {
  for (const S::FlexAlign align : {S::FlexAlign::Stretch, S::FlexAlign::Start}) {
    const bool stretch = align == S::FlexAlign::Stretch;
    const std::string what = stretch ? "stretched across the column" : "at the column's start";
    et::Package p;
    const std::uint32_t col = jt::flex(p, 0, et::constant({0}), align, S::FlexDirection::Column);
    flex_of(p, col).width = et::constant({4});
    const std::uint32_t t = jt::text(p, col, kSentence);
    const std::uint32_t square = p.path(col, et::unit_square());
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << what << "\n" << et::messages(d);
    expect_one_result_each(p, *l);
    const S::TypesetResult& r = *l->typeset(t);
    EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, float(4.0) / float(kEm), false)) << what;
    EXPECT_GT(lines(r, kSentence, kEm), 1.5) << what << ": several lines";
    EXPECT_LT(r.width(), 4) << what;
    const auto tb = l->of(t), sb = l->of(square);
    ASSERT_EQ(tb.size(), 1u) << what;
    ASSERT_EQ(sb.size(), 1u) << what;
    const S::LayoutBox& b = *tb[0];
    EXPECT_NEAR(b.min()->x(), -2, 1e-5) << what;
    EXPECT_NEAR(b.max()->x(), stretch ? 2 : -2 + r.width(), 1e-5) << what;
    EXPECT_NEAR(b.max()->y() - b.min()->y(), r.height() + r.depth(), 1e-5) << what;
    EXPECT_NEAR(b.max()->y(), (r.height() + r.depth() + 2) / 2, 1e-5) << what << ": the column is centred";
    expect_at_top_left(b, r, 1, what);
    EXPECT_NEAR(sb[0]->max()->y(), b.min()->y(), 1e-5) << what << ": the next item sits below the text";
    EXPECT_NEAR(sb[0]->min()->y(), b.min()->y() - 2, 1e-5) << what;
  }
}

// A column narrower than one word of the sentence ("sentence" is 2.43 frame units; the column is
// 2), aligned to the start, with no gap and a 2 by 2 square below. CSS's answer: the column does
// not stretch the text, so its box is fit-content, max(min-content, min(max-content, available)):
// here its longest word, wider than the column, which it overflows to the right; the text breaks
// at that width, the box is as tall as those lines (their height and depth), and the square sits
// directly below them. (Before the library's measure fix the box was as tall as the breaks at 2
// and the lines were set at the wider box, so the square sat below a gap.)
TEST(LayoutText, AColumnNarrowerThanAWordGivesTheTextItsLongestLine) {
  et::Package p;
  const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
  flex_of(p, col).width = et::constant({2});
  const std::uint32_t t = jt::text(p, col, kSentence);
  const std::uint32_t square = p.path(col, et::unit_square());
  ir::Diagnostics d;
  const auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const auto tb = l->of(t), sb = l->of(square);
  ASSERT_EQ(tb.size(), 1u);
  ASSERT_EQ(sb.size(), 1u);
  const S::LayoutBox& b = *tb[0];
  const S::TypesetResult& r = *l->typeset(t);
  const double hd = r.height() + r.depth();
  EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, leaf_wrap(b, kEm), false)) << "its lines: set at its box's width";
  EXPECT_GT(lines(r, kSentence, kEm), 1.5);
  EXPECT_GT(r.width(), 2) << "its longest line is a word wider than the column";
  EXPECT_NEAR(b.min()->x(), -1, 1e-5) << "at the column's start";
  EXPECT_NEAR(b.max()->x() - b.min()->x(), r.width(), 1e-5) << "its box is its longest line";
  EXPECT_NEAR(b.max()->y() - b.min()->y(), hd, 1e-5) << "as tall as its lines";
  EXPECT_NEAR(b.max()->y(), (hd + 2) / 2, 1e-5) << "the column is centred";
  expect_at_top_left(b, r, 1, "fit-content");
  EXPECT_NEAR(sb[0]->max()->y(), b.min()->y(), 1e-5) << "the square sits directly below the lines";
  EXPECT_NEAR(sb[0]->min()->y(), b.min()->y() - 2, 1e-5);
}

// Where a text's width is given, a word wider than that width overflows it, and the box and the
// lines agree: CSS's answer for a box of definite width is to break the text at that width and let
// an unbreakable word overflow to the right, the box as tall as the lines (no height stated or
// stretched), the next item placed from those lines. The width is 2, the word "sentence" 2.43:
// - its own `width` 2, in a column aligned to the start, a square below;
// - stretched across a column 2 wide (`align` Stretch), a square below.
// On a row's main axis CSS's answer differs: a flex item that states no width has its min-content
// width, its longest word, as its automatic minimum size (min-width: auto), so a `basis` of 2 gives
// a box as wide as "sentence" and nothing overflows (with a stated width, the next test); the square beside it starts where the box ends, and the row
// is as tall as the lines.
TEST(LayoutText, AWordWiderThanAGivenWidthAndTheBoxAgreeWithTheLines) {
  for (const std::string name : {"its own width", "stretched across a column"}) {
    et::Package p;
    const bool own = name == "its own width";
    const std::uint32_t col = jt::flex(p, 0, et::constant({0}), own ? S::FlexAlign::Start : S::FlexAlign::Stretch,
                                       S::FlexDirection::Column);
    if (!own) flex_of(p, col).width = et::constant({2});
    const std::uint32_t t = jt::text(p, col, kSentence);
    if (own) item(p, t).width = et::constant({2});
    const std::uint32_t square = p.path(col, et::unit_square());
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << name << "\n" << et::messages(d);
    const S::LayoutBox &b = *l->of(t).at(0), &sq = *l->of(square).at(0);
    const S::TypesetResult& r = *l->typeset(t);
    EXPECT_NEAR(b.max()->x() - b.min()->x(), 2, 1e-5) << name << ": the width it is given";
    EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, float(2.0) / float(kEm), false)) << name;
    EXPECT_GT(r.width(), 2) << name << ": the word overflows the box";
    expect_at_top_left(b, r, 1, name + ": overflowing to the right");
    EXPECT_NEAR(b.max()->y() - b.min()->y(), r.height() + r.depth(), 1e-5) << name << ": as tall as its lines";
    EXPECT_NEAR(sq.max()->y(), b.min()->y(), 1e-5) << name << ": the square sits below the lines";
  }
  {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start);
    const std::uint32_t t = jt::text(p, row, kSentence);
    item(p, t).basis = et::constant({2});
    const std::uint32_t square = p.path(row, et::unit_square());
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << et::messages(d);
    const S::LayoutBox &b = *l->of(t).at(0), &sq = *l->of(square).at(0);
    const S::TypesetResult& r = *l->typeset(t);
    const double w = b.max()->x() - b.min()->x();
    EXPECT_GT(w, 2) << "its automatic minimum, its longest word";
    EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, leaf_wrap(b, kEm), false));
    EXPECT_NEAR(r.width(), w, 1e-5) << "its longest line fills the box: nothing overflows";
    expect_at_top_left(b, r, 1, "basis");
    EXPECT_NEAR(b.max()->y() - b.min()->y(), r.height() + r.depth(), 1e-5) << "as tall as its lines";
    EXPECT_NEAR(sq.min()->x(), b.max()->x(), 1e-5) << "the square starts where the box ends";
  }
}

// A row's automatic minimum is the smaller of the text's longest word and its stated `width`
// (CSS Flexbox 4.5: a flex item's content-based minimum size is the smaller of its content size
// suggestion, its min-content width, and its specified size suggestion, its `width`). So a text
// that states a width can be flexed narrower than its longest word, which then overflows its box
// to the right; one that states none is never narrower than that word. The text, of size 1 (a unit
// is the text's em), is "abcdefghijklmno a b c d e f g", its longest word 7.169 wide; it sits at
// the start of a row of the given width, a 2-wide square (shrink 0) after it where marked:
// - `width` 1 and `grow` 1, alone in a row 2 wide: it grows by the free 1 to 2, neither its stated
//   width nor its longest word;
// - `width` 1 and `grow` 1, in a row 4 wide with the square: it grows by the free 1 to 2 likewise,
//   and the square starts where its box ends;
// - `width` 3 and `shrink` 1, alone in a row 1 wide: it may not shrink below its stated 3;
// - `width` 8 and `shrink` 1, alone in a row 1 wide: it shrinks and stops at its longest word,
//   7.169, not at the row's 1;
// - no `width`, `shrink` 1, alone in a row 2 wide: likewise its longest word, 7.169;
// - `width` 1 and no flex factor, alone in a row 2 wide: its stated width.
// In every case the text is set at its box's width, the box is as tall as its lines, and the
// content's longest line is the word, which overflows a box narrower than it.
TEST(LayoutText, ARowFlexesATextThatStatesAWidthBelowItsLongestWord) {
  const std::string source = "abcdefghijklmno a b c d e f g";
  struct Case {
    const char* name;
    double row, width, grow, shrink;
    bool square;
    double box;  // the box's width
  };
  for (const Case& c : {Case{"width 1, grow 1, alone", 2, 1, 1, 0, false, 2},
                        Case{"width 1, grow 1, beside a square", 4, 1, 1, 0, true, 2},
                        Case{"width 3, shrink 1", 1, 3, 0, 1, false, 3},
                        Case{"width 8, shrink 1", 1, 8, 0, 1, false, 7.169},
                        Case{"no width, shrink 1", 2, 0, 0, 1, false, 7.169},
                        Case{"width 1, no flex factor", 2, 1, 0, 0, false, 1}}) {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start);
    flex_of(p, row).width = et::constant({c.row});
    const std::uint32_t t = jt::text(p, row, source, 1);
    if (c.width != 0) item(p, t).width = et::constant({c.width});
    if (c.grow != 0) item(p, t).grow = c.grow;
    if (c.shrink != 0) item(p, t).shrink = c.shrink;
    std::uint32_t square = 0;
    if (c.square) square = p.path(row, et::unit_square());
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << c.name << "\n" << et::messages(d);
    const S::LayoutBox& b = *l->of(t).at(0);
    const S::TypesetResult& r = *l->typeset(t);
    EXPECT_NEAR(b.min()->x(), -c.row / 2, 1e-5) << c.name << ": at the row's start";
    EXPECT_NEAR(b.max()->x() - b.min()->x(), c.box, 1e-5) << c.name;
    EXPECT_TRUE(set_alone_at(*l, t, source, 1, leaf_wrap(b, 1), false)) << c.name << ": set at its box's width";
    EXPECT_NEAR(r.width(), 7.169, 1e-5) << c.name << ": its longest line is the word";
    EXPECT_NEAR(b.max()->y() - b.min()->y(), r.height() + r.depth(), 1e-5) << c.name << ": as tall as its lines";
    expect_at_top_left(b, r, 1, c.name);
    if (c.square) EXPECT_NEAR(l->of(square).at(0)->min()->x(), b.max()->x(), 1e-5) << c.name;
  }
}

// An upright text given a width of 0 (its own `width`) breaks at every opportunity: one word a
// line, CSS's answer for a box with no room. A request set alone at 0 would be one line (the
// library reads 0 there as "unwrapped"), so the comparison is with the text set alone at a width
// below every word, 1e-6 em, which the library sets as it sets 0 in a leaf (its narrowest block).
// Its box is 0 wide, and every word overflows it to the right.
TEST(LayoutText, AnUprightTextGivenAWidthOfZeroBreaksAtEveryOpportunity) {
  et::Package p;
  const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
  const std::uint32_t t = jt::text(p, col, "Every word alone");
  item(p, t).width = et::constant({0});
  ir::Diagnostics d;
  const auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const S::LayoutBox& b = *l->of(t).at(0);
  EXPECT_NEAR(b.max()->x() - b.min()->x(), 0, 1e-9);
  EXPECT_TRUE(set_alone_at(*l, t, "Every word alone", kEm, 1e-6f, false));
  EXPECT_GT(lines(*l->typeset(t), "Every word alone", kEm), 2.5) << "three words, three lines";
}

// Holds by the layout library's rule (K3), the measure and the final setting through one
// function: a line fits a wrap width it exceeds by at most 1e-4 of the text's em, or 2e-7 of the
// width where that is more, so a text set again at a width it reported keeps its lines. Before
// that rule "word word word word word", one line 12.042 em wide unwrapped, broke into two when
// set in a block that wide.
//
// A short text of several words in a column whose `width` is comfortably wider than it (so a
// width reaches it and it is a leaf), nothing stated on the item, a square below. CSS's answer:
// the column does not stretch the text (align Center, and Start), so its box is fit-content,
// min(max-content, available), its one line; the text set at that width is that one line; the box
// is as wide as the line and as tall as its height and depth, and the square sits directly below.
// The result depends on the rounding of the width, so several texts and font sizes are tried.
TEST(LayoutText, AShortTextInAWideColumnStaysOnOneLine) {
  for (const S::FlexAlign align : {S::FlexAlign::Center, S::FlexAlign::Start})
    for (const std::string source : {"word word word word word", "A label of a few words", "Some short words here",
                                     "Five words on one line"})
      for (const double size : {kEm, 0.5, 1.0, 0.37}) {
        const std::string what = source + " at " + std::to_string(size) +
                                 (align == S::FlexAlign::Start ? ", start" : ", centre");
        et::Package p;
        const std::uint32_t col = jt::flex(p, 0, et::constant({0}), align, S::FlexDirection::Column);
        flex_of(p, col).width = et::constant({40});
        const std::uint32_t t = jt::text(p, col, source, size);
        const std::uint32_t square = p.path(col, et::unit_square());
        ir::Diagnostics d;
        const auto l = build(p, d);
        ASSERT_TRUE(l) << what << "\n" << et::messages(d);
        const S::LayoutBox &b = *l->of(t).at(0), &sq = *l->of(square).at(0);
        const S::TypesetResult& r = *l->typeset(t);
        const double hd = r.height() + r.depth(), bw = b.max()->x() - b.min()->x(), bh = b.max()->y() - b.min()->y();
        const std::string numbers = what + ": " + std::to_string(lines(r, source, size)) + " lines, content " +
                                    std::to_string(r.width()) + " by " + std::to_string(hd) + ", box " +
                                    std::to_string(bw) + " by " + std::to_string(bh);
        EXPECT_LT(lines(r, source, size), 1.2) << numbers;
        EXPECT_TRUE(set_alone_at(*l, t, source, size, 0, false)) << numbers;
        EXPECT_NEAR(bw, r.width(), 1e-5) << numbers;
        EXPECT_NEAR(bh, hd, 1e-5) << numbers;
        EXPECT_NEAR(sq.max()->y(), b.min()->y(), 1e-5) << numbers;
      }
}

// A w by h rectangle about its origin, a leaf the typeset stage does not set.
std::vector<std::uint8_t> rect_path(double w, double h) {
  using V = S::PathVerb;
  return et::path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                       {-w / 2, -h / 2, w / 2, -h / 2, w / 2, h / 2, -w / 2, h / 2});
}

// A text whose box is exactly its unwrapped width stays on one line (the library's leaf fit). A
// wrapping column of `height` 2 and no width, inside a row 8 wide, stretches a text of size 1 (a
// unit is the text's em), then two 1 by 1 squares. The column's line is as wide as the text's one
// line, so the stretch gives the text exactly its unwrapped width; set there, it stays one line,
// its box agrees with it, and the first square sits directly below it (the second wraps to the
// column's next line). Before the leaf fit the text broke into two lines inside a one-line box:
// "word word word word word" 9.567 by 1.666 in 12.042 by 0.683.
TEST(LayoutText, ATextStretchedToItsOwnUnwrappedWidthStaysOnOneLine) {
  struct Case {
    const char* source;
    double width;  // its one line
  };
  for (const Case& c : {Case{"word word word word word", 12.042},
                        Case{"The quick brown fox jumps over the lazy dog again and again", 27.123}}) {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start);
    flex_of(p, row).width = et::constant({8});
    const std::uint32_t col = jt::flex(p, row, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
    flex_of(p, col).wrap = true;
    flex_of(p, col).height = et::constant({2});
    const std::uint32_t t = jt::text(p, col, c.source, 1);
    const std::uint32_t square = p.path(col, rect_path(1, 1));
    p.path(col, rect_path(1, 1));
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << c.source << "\n" << et::messages(d);
    const S::LayoutBox &b = *l->of(t).at(0), &sq = *l->of(square).at(0), &cb = *l->of(col).at(0);
    const S::TypesetResult& r = *l->typeset(t);
    EXPECT_TRUE(set_alone_at(*l, t, c.source, 1, 0, false)) << c.source << ": one line";
    EXPECT_NEAR(r.width(), c.width, 1e-5) << c.source;
    EXPECT_NEAR(r.height() + r.depth(), 0.683, 1e-5) << c.source;
    EXPECT_NEAR(b.max()->x() - b.min()->x(), c.width, 1e-5) << c.source;
    EXPECT_NEAR(b.max()->y() - b.min()->y(), 0.683, 1e-5) << c.source;
    expect_at_top_left(b, r, 1, c.source);
    EXPECT_NEAR(sq.max()->y(), b.min()->y(), 1e-5) << c.source << ": the square directly below";
    EXPECT_NEAR(sq.min()->x(), b.min()->x(), 1e-5) << c.source;
    EXPECT_NEAR(cb.max()->x() - cb.min()->x(), c.width + 1, 1e-5) << c.source << ": the text's line, then a square's";
    EXPECT_NEAR(cb.max()->y() - cb.min()->y(), 2, 1e-5) << c.source;
  }
}

// A single `1fr` track takes the text's max-content width, and the text set at it stays on that
// one line. A grid with one `1fr` column and no width holds, in its cell, a column Flex stretching
// a text of size 1 then a 12 by 1 rectangle, or (direct) the text and the rectangle as its own
// items. The track is 12.042 wide, the text's one line; the text's box is that line, 12.042 by
// 0.683, and the rectangle sits directly below. Before the leaf fit the text broke into a second
// line there, its box two lines tall.
TEST(LayoutText, ATextInAOneFrGridTrackStaysOnItsOneLine) {
  const std::string source = "word word word word word";
  for (const bool direct : {false, true}) {
    const std::string what = direct ? "the text in the grid" : "the text in a column cell";
    et::Package p;
    const std::uint32_t grid = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
    track(grid_of(p, grid).column_tracks, S::TrackSizing::Fraction, 1);
    const std::uint32_t cell =
        direct ? grid : jt::flex(p, grid, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
    const std::uint32_t t = jt::text(p, cell, source, 1);
    const std::uint32_t below = p.path(cell, rect_path(12, 1));
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << what << "\n" << et::messages(d);
    const S::LayoutBox &b = *l->of(t).at(0), &rb = *l->of(below).at(0);
    const S::TypesetResult& r = *l->typeset(t);
    EXPECT_TRUE(set_alone_at(*l, t, source, 1, 0, false)) << what << ": one line";
    EXPECT_NEAR(r.width(), 12.042, 1e-5) << what;
    EXPECT_NEAR(r.height() + r.depth(), 0.683, 1e-5) << what;
    EXPECT_NEAR(b.max()->x() - b.min()->x(), 12.042, 1e-5) << what;
    EXPECT_NEAR(b.max()->y() - b.min()->y(), 0.683, 1e-5) << what;
    expect_at_top_left(b, r, 1, what);
    EXPECT_NEAR(rb.max()->y(), b.min()->y(), 1e-5) << what << ": the rectangle directly below";
    EXPECT_NEAR(rb.min()->x(), b.min()->x(), 1e-5) << what;
    if (!direct) {
      const S::LayoutBox& cb = *l->of(cell).at(0);
      EXPECT_NEAR(cb.max()->x() - cb.min()->x(), 12.042, 1e-5) << what;
      EXPECT_NEAR(cb.max()->y() - cb.min()->y(), 1.683, 1e-5) << what;
    }
  }
}

// PINS A LAYOUT LIBRARY DEFECT (K3's class 3), today's numbers; when K3's patch is merged, turn
// the Start, Center and End cases to the cure's numbers below and remove this paragraph.
//
// A grid with one Fixed column track of 2, its items justified (Start, Center or End, so not
// stretched across the track), holding a column Flex that stretches a text of size 1 (a unit is
// the text's em), then a square in the next row. The text's longest word is 7.169 wide, so the
// column ends up 7.169 wide, wider than its track. The library sizes the row from the column laid
// out at the track's width, where the text is four lines (3.632 tall), then lays the column out at
// 7.169 and stretches the text to it without finding its height again: the text's box keeps the
// 3.632, while the text set at 7.169 is two lines, 1.666 tall, and the square sits below the
// taller row. CSS lays the column out at the width it ends up: the cure gives the column and the
// text's box 7.169 by 1.666, and the square directly below a row 1.666 tall.
//
// Stretched across the track (the grid's default), or given a `width`, the text agrees with its
// box: 2 wide, four lines 3.632 tall, its longest word overflowing the box to the right.
TEST(LayoutText, AColumnJustifiedInANarrowerGridTrackKeepsTheHeightTheTrackGaveIt) {
  const std::string source = "abcdefghijklmno a b c d e f g";
  struct Case {
    const char* name;
    S::FlexAlign justify_items;
    bool width;
    std::array<double, 4> column, text, square;  // min x, max x, min y, max y
    double content_height;
  };
  const Case cases[] = {
      {"Start", S::FlexAlign::Start, false, {-1, 6.169, -0.816, 2.816}, {-3.5845, 3.5845, -1.816, 1.816},
       {-1, 1, -2.816, -0.816}, 1.666},
      {"Center", S::FlexAlign::Center, false, {-3.5845, 3.5845, -0.816, 2.816}, {-3.5845, 3.5845, -1.816, 1.816},
       {-1, 1, -2.816, -0.816}, 1.666},
      {"End", S::FlexAlign::End, false, {-6.169, 1, -0.816, 2.816}, {-3.5845, 3.5845, -1.816, 1.816},
       {-1, 1, -2.816, -0.816}, 1.666},
      {"Stretch", S::FlexAlign::Stretch, false, {-1, 1, -0.816, 2.816}, {-1, 1, -1.816, 1.816},
       {-1, 1, -2.816, -0.816}, 3.632},
      {"Start, the text's width 2", S::FlexAlign::Start, true, {-1, 1, -0.816, 2.816}, {-1, 1, -1.816, 1.816},
       {-1, 1, -2.816, -0.816}, 3.632},
  };
  auto expect_box = [](const S::LayoutBox& b, const std::array<double, 4>& want, const std::string& what) {
    EXPECT_NEAR(b.min()->x(), want[0], 1e-5) << what;
    EXPECT_NEAR(b.max()->x(), want[1], 1e-5) << what;
    EXPECT_NEAR(b.min()->y(), want[2], 1e-5) << what;
    EXPECT_NEAR(b.max()->y(), want[3], 1e-5) << what;
  };
  for (const Case& c : cases) {
    et::Package p;
    const std::uint32_t grid = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
    track(grid_of(p, grid).column_tracks, S::TrackSizing::Fixed, 2);
    grid_of(p, grid).justify_items = c.justify_items;
    const std::uint32_t col = jt::flex(p, grid, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
    const std::uint32_t t = jt::text(p, col, source, 1);
    if (c.width) item(p, t).width = et::constant({2});
    const std::uint32_t square = p.path(grid, et::unit_square());
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << c.name << "\n" << et::messages(d);
    const S::LayoutBox& b = *l->of(t).at(0);
    const S::TypesetResult& r = *l->typeset(t);
    expect_box(*l->of(col).at(0), c.column, std::string(c.name) + ": the column");
    expect_box(b, c.text, std::string(c.name) + ": the text's box");
    expect_box(*l->of(square).at(0), c.square, std::string(c.name) + ": the square");
    // The text is the leaf set at its box's width, at the box's top-left corner.
    EXPECT_TRUE(set_alone_at(*l, t, source, 1, leaf_wrap(b, 1), false)) << c.name;
    EXPECT_NEAR(r.width(), 7.169, 1e-5) << c.name << ": its longest word";
    EXPECT_NEAR(r.height() + r.depth(), c.content_height, 1e-5) << c.name;
    expect_at_top_left(b, r, 1, c.name);
  }
}

// A NAMED LIMIT, CSS's own result (not a library defect): a text in a wrapping column keeps the
// height of the lines it was measured on when a sibling in its line overflows the column.
//
// A column Flex with `wrap` and `width` 7.5 and no height, so all its items share one flex line,
// stretching a text of size 1 (a unit is the text's em), then a box 20 wide in the same line. CSS
// measures the text at the 7.5 the column offers it (two lines, 1.666 tall) and fixes its height
// there; the line is as wide as its widest item, 20, and the stretch widens the text to 20 without
// measuring it again (CSS Flexbox 9.4: in a multi-line container a line is as wide as its widest
// item, and a stretch sets the cross size without changing the main size). Set at 20 the text is
// one line, 0.683 tall, so its box is 0.983 taller than its lines and the box below sits under the
// two-line height. The author's remedy is a `width` on the text, or an alignment other than
// stretch: either gives a box that agrees with its lines.
TEST(LayoutText, AWrappingColumnsOverflowingSiblingWidensATextWithoutChangingItsHeight) {
  const std::string source = "abcdefghijklmno a b c d e f g";
  struct Case {
    const char* name;
    S::FlexAlign align;
    bool width;
    std::array<double, 4> text;  // min x, max x, min y, max y
    double content_width, content_height;
  };
  const Case cases[] = {
      {"stretched", S::FlexAlign::Stretch, false, {-3.75, 16.25, -0.333, 1.333}, 12.806, 0.683},
      {"stretched, the text's width 7.5", S::FlexAlign::Stretch, true, {-3.75, 3.75, -0.333, 1.333}, 7.169, 1.666},
      {"aligned Start", S::FlexAlign::Start, false, {-3.75, 3.419, -0.333, 1.333}, 7.169, 1.666},
  };
  for (const Case& c : cases) {
    et::Package p;
    const std::uint32_t col = jt::flex(p, 0, et::constant({0}), c.align, S::FlexDirection::Column);
    flex_of(p, col).wrap = true;
    flex_of(p, col).width = et::constant({7.5});
    const std::uint32_t t = jt::text(p, col, source, 1);
    if (c.width) item(p, t).width = et::constant({7.5});
    const std::uint32_t wide = p.path(col, et::unit_square());
    item(p, wide).width = et::constant({20});
    item(p, wide).height = et::constant({1});
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << c.name << "\n" << et::messages(d);
    const S::LayoutBox &b = *l->of(t).at(0), &w = *l->of(wide).at(0);
    const S::TypesetResult& r = *l->typeset(t);
    EXPECT_NEAR(b.min()->x(), c.text[0], 1e-5) << c.name;
    EXPECT_NEAR(b.max()->x(), c.text[1], 1e-5) << c.name;
    EXPECT_NEAR(b.min()->y(), c.text[2], 1e-5) << c.name;
    EXPECT_NEAR(b.max()->y(), c.text[3], 1e-5) << c.name;
    EXPECT_TRUE(set_alone_at(*l, t, source, 1, leaf_wrap(b, 1), false)) << c.name;
    EXPECT_NEAR(r.width(), c.content_width, 1e-5) << c.name;
    EXPECT_NEAR(r.height() + r.depth(), c.content_height, 1e-5) << c.name;
    expect_at_top_left(b, r, 1, c.name);
    // The wide box is the line's widest item, directly below the text's box.
    EXPECT_NEAR(w.min()->x(), -3.75, 1e-5) << c.name;
    EXPECT_NEAR(w.max()->x(), 16.25, 1e-5) << c.name;
    EXPECT_NEAR(w.max()->y(), b.min()->y(), 1e-5) << c.name;
  }
}

// One package per trigger, each holding one text a width reaches; `giver` is the node that states
// the member.
struct Trigger {
  std::string name;
  std::function<std::uint32_t(et::Package&, std::uint32_t& giver)> make;
  std::string member;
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

// Each trigger makes its text a leaf, set at the width the layout gives it: its one TypesetResult
// is the text set alone at its box's width (the width the library set it at), and it sits at its
// box's top-left corner. Where the width is narrower than its one line, it wraps (and a word
// longer than the width overflows its box to the right, as in CSS: "sentence" is 2.43 wide).
TEST(LayoutText, EachTriggerSetsTheTextAtTheWidthItIsGiven) {
  for (const Trigger& t : triggers()) {
    et::Package p;
    std::uint32_t giver = 0;
    const std::uint32_t text = t.make(p, giver);
    const std::string source = source_of(p, text);
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << t.name << "\n" << et::messages(d);
    expect_one_result_each(p, *l);
    const auto boxes = l->of(text);
    ASSERT_EQ(boxes.size(), 1u) << t.name;
    const S::LayoutBox& b = *boxes[0];
    const S::TypesetResult& r = *l->typeset(text);
    EXPECT_TRUE(set_alone_at(*l, text, source, kEm, leaf_wrap(b, kEm), false)) << t.name;
    expect_at_top_left(b, r, 1, t.name);
  }
}

// A grid's column tracks alone, with no width stated anywhere, set a text: a fixed track 3 wide,
// narrower than the sentence's one line, wraps it at 3 (more than one line, the sentence set alone
// at 3 frame units), and its box is the track's width, stretched across it.
TEST(LayoutText, AGridsColumnTracksAloneSetATextAtTheTrackWidth) {
  et::Package p;
  const std::uint32_t g = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
  track(grid_of(p, g).column_tracks, S::TrackSizing::Fixed, 3);
  const std::uint32_t t = jt::text(p, g, kSentence);
  ir::Diagnostics d;
  const auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const auto boxes = l->of(t);
  ASSERT_EQ(boxes.size(), 1u);
  const S::LayoutBox& b = *boxes[0];
  const S::TypesetResult& r = *l->typeset(t);
  EXPECT_NEAR(b.min()->x(), -1.5, 1e-5);
  EXPECT_NEAR(b.max()->x(), 1.5, 1e-5);
  EXPECT_GT(lines(r, kSentence, kEm), 1.5) << "wrapped by the track";
  EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, float(3.0) / float(kEm), false));
  expect_at_top_left(b, r, 1, "in a fixed track");
}

// Stretched to its area by the grid's default (CSS's `normal`): a text with no stated size takes
// its area's width, wider than its one line, which sits at the box's top-left corner.
TEST(LayoutText, AGridsStretchSetsATextAcrossItsArea) {
  et::Package p;
  const std::uint32_t g = jt::grid(p, 0, 0, 0, et::constant({0}), et::constant({0}));
  grid_of(p, g).width = et::constant({6});
  track(grid_of(p, g).column_tracks, S::TrackSizing::Fraction, 1);
  const std::uint32_t t = jt::text(p, g, kShort);
  ir::Diagnostics d;
  const auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const auto boxes = l->of(t);
  ASSERT_EQ(boxes.size(), 1u);
  const S::LayoutBox& b = *boxes[0];
  const S::TypesetResult& r = *l->typeset(t);
  EXPECT_NEAR(b.min()->x(), -3, 1e-5);
  EXPECT_NEAR(b.max()->x(), 3, 1e-5);
  EXPECT_LT(r.width(), 5) << "the box is wider than the text set in it";
  EXPECT_LT(lines(r, kShort, kEm), 1.2) << "one line";
  EXPECT_TRUE(set_alone_at(*l, t, kShort, kEm, leaf_wrap(b, kEm), false));
  expect_at_top_left(b, r, 1, "stretched");
}

// A wrapped text aligns by its first baseline in a row aligned on baselines, beside a one-line
// text: their baselines are the same, and the wrapped one is the taller box.
TEST(LayoutText, AWrappedTextAlignsByItsFirstBaselineBesideAOneLineText) {
  et::Package p;
  const std::uint32_t row = jt::flex(p, 0, et::constant({0.5}), S::FlexAlign::Baseline);
  flex_of(p, row).width = et::constant({12});
  const std::uint32_t a = jt::text(p, row, kSentence);
  item(p, a).width = et::constant({3});
  const std::uint32_t b = jt::text(p, row, "One line");
  ir::Diagnostics d;
  const auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  const auto ab = l->of(a), bb = l->of(b);
  ASSERT_EQ(ab.size(), 1u);
  ASSERT_EQ(bb.size(), 1u);
  const S::TypesetResult &ra = *l->typeset(a), &rb = *l->typeset(b);
  EXPECT_GT(lines(ra, kSentence, kEm), 1.5);
  EXPECT_LT(lines(rb, "One line", kEm), 1.2);
  EXPECT_TRUE(set_alone_at(*l, a, kSentence, kEm, leaf_wrap(*ab[0], kEm), false));
  EXPECT_NEAR(ab[0]->max()->x() - ab[0]->min()->x(), 3, 1e-5) << "its stated width";
  EXPECT_NEAR(ab[0]->baseline(), bb[0]->baseline(), 1e-5);
  EXPECT_GT(ab[0]->max()->y() - ab[0]->min()->y(), 1.5 * (bb[0]->max()->y() - bb[0]->min()->y()));
}

// A scaled text wraps at the width it is given in its own em, and its TypesetResult is in its own
// frame units (em times its font size, before its scale): under its own uniform scale 2 in a
// column 6 wide it is set at 3 of its own units; in a column 8 wide of its own coordinates, scaled
// by 0.5 inside a row, at 8.
TEST(LayoutText, AScaledTextWrapsInItsOwnEm) {
  {
    et::Package p;
    const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
    flex_of(p, col).width = et::constant({6});
    const std::uint32_t t = jt::text(p, col, kSentence);
    p.base(t, S::PropertyId::Scale, et::constant({2, 2, 2}));
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << et::messages(d);
    const auto boxes = l->of(t);
    ASSERT_EQ(boxes.size(), 1u);
    const S::LayoutBox& b = *boxes[0];
    const S::TypesetResult& r = *l->typeset(t);
    EXPECT_NEAR(b.min()->x(), -3, 1e-5);
    EXPECT_NEAR(b.max()->x(), 3, 1e-5);
    EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, leaf_wrap(b, kEm, 2), false));
    EXPECT_EQ(leaf_wrap(b, kEm, 2), float(6.0) / float(2 * kEm));
    EXPECT_GT(lines(r, kSentence, kEm), 1.5);
    EXPECT_LT(r.width(), 3) << "in its own units, half the column's";
    EXPECT_NEAR(b.max()->y() - b.min()->y(), 2 * (r.height() + r.depth()), 1e-5);
    expect_at_top_left(b, r, 2, "scaled 2");
  }
  {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
    const std::uint32_t col = jt::flex(p, row, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
    flex_of(p, col).width = et::constant({8});
    p.base(col, S::PropertyId::Scale, et::constant({0.5, 0.5, 0.5}));
    const std::uint32_t t = jt::text(p, col, kSentence);
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << et::messages(d);
    const auto boxes = l->of(t);
    ASSERT_EQ(boxes.size(), 1u);
    const S::LayoutBox& b = *boxes[0];
    const S::TypesetResult& r = *l->typeset(t);
    EXPECT_NEAR(b.min()->x(), -4, 1e-5) << "in the column's own coordinates";
    EXPECT_NEAR(b.max()->x(), 4, 1e-5);
    EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, leaf_wrap(b, kEm, 1, 0.5), false));
    EXPECT_EQ(leaf_wrap(b, kEm, 1, 0.5), float(4.0) / float(0.5 * kEm));
    EXPECT_GT(lines(r, kSentence, kEm), 1.5);
    EXPECT_LT(r.width(), 8);
    expect_at_top_left(b, r, 1, "in a container scaled 0.5");
  }
}

// A leaf's scale (its font size, times its own scale, times the scales of the containers above
// it) is the request's single-precision scale, which the library takes from 2^-16 to 2^16:
// outside it the text is refused, naming it, before the request is sent.
TEST(LayoutText, ALeafWhoseScaleTheRequestCannotCarryIsRefused) {
  for (const auto& [size, scale, product] : std::vector<std::tuple<double, double, std::string>>{
           {2, 65536, "131072"},
           {0.5, 1.0 / 65536, "7.62939e-06"},
       }) {
    et::Package p;
    const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Stretch, S::FlexDirection::Column);
    flex_of(p, col).width = et::constant({4});
    const std::uint32_t t = jt::text(p, col, "Big", size);
    p.base(t, S::PropertyId::Scale, et::constant({scale, scale, 1}));
    ir::Diagnostics d;
    EXPECT_FALSE(build(p, d)) << product;
    const std::vector<std::string> r = refusals(d, t);
    ASSERT_EQ(r.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(r[0], "multiply to " + product)) << r[0];
    EXPECT_TRUE(has(r[0], "2^-16 to 2^16")) << r[0];
  }
}

// ------------------------------------------------------------------ a turned text: set alone

// A turned, stretched or mirrored text that states a width is set alone at that width along its
// own axis (the second counted call), exactly as the typeset stage would set it at that width,
// and the layout places the box of its transformed extent: turned a quarter, tall and narrow (its
// lines, 6 long, stand on end).
// Its grow moves its box and leaves its lines as they were.
TEST(LayoutText, ATurnedOrStretchedTextIsSetAloneAtItsStatedWidth) {
  for (const auto& [name, id, value] : std::vector<std::tuple<std::string, S::PropertyId, std::vector<double>>>{
           {"turned", S::PropertyId::Angle, {std::numbers::pi / 2}},
           {"stretched", S::PropertyId::Scale, {2, 1, 1}},
           {"mirrored", S::PropertyId::Scale, {-1, 1, 1}},
       }) {
    std::vector<std::uint8_t> outline;
    for (const bool grow : {false, true}) {
      const std::string what = name + (grow ? ", grown" : "");
      et::Package p;
      const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start);
      flex_of(p, row).width = et::constant({20});
      const std::uint32_t t = jt::text(p, row, kSentence);
      p.base(t, id, et::constant(value));
      item(p, t).width = et::constant({6});
      if (grow) item(p, t).grow = 1;
      ir::Diagnostics d;
      const auto l = build(p, d);
      ASSERT_TRUE(l) << what << "\n" << et::messages(d);
      expect_one_result_each(p, *l);
      const S::TypesetResult& r = *l->typeset(t);
      EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, float(6.0 / kEm), true)) << what;
      EXPECT_GT(lines(r, kSentence, kEm), 1.5) << what;
      const auto bytes = l->c->resource(r.outlines()->index());
      if (grow)
        EXPECT_EQ(std::vector<std::uint8_t>(bytes.begin(), bytes.end()), outline) << what << ": the same lines";
      else
        outline.assign(bytes.begin(), bytes.end());
      const auto boxes = l->of(t);
      ASSERT_EQ(boxes.size(), 1u) << what;
      const S::LayoutBox& b = *boxes[0];
      const double hd = r.height() + r.depth();
      const double w = name == "turned" ? hd : name == "stretched" ? 2 * r.width() : r.width();
      const double h = name == "turned" ? r.width() : hd;
      EXPECT_NEAR(b.max()->x() - b.min()->x(), grow ? 20 : w, 1e-5) << what;
      EXPECT_NEAR(b.max()->y() - b.min()->y(), h, 1e-5) << what;
      if (name == "turned") EXPECT_GT(h, w) << "tall and narrow";
    }
  }
}

// A turned text's box is of definite size, the box of its setting under its transform, so a
// stretch does not resize it (CSS: a stretch stretches only an item whose cross size is auto, and
// so for every sized box since part 2a), and `grow`, `shrink` and `basis` do (on a row's main axis;
// a box with no content has no automatic minimum). Its lines are the same in every case. The text,
// turned a quarter, states width 6: in a column 20 wide that stretches its items it keeps its
// transformed extent; in a row 20 wide it grows to 20; with basis 10 it is 10; shrunk in a row 1
// wide it is 1.
TEST(LayoutText, ATurnedTextIsNotResizedByAStretch) {
  std::vector<std::uint8_t> outline;
  for (const std::string name : {"a column that stretches", "grow", "basis", "shrink"}) {
    et::Package p;
    const bool column = name == "a column that stretches";
    const std::uint32_t c =
        jt::flex(p, 0, et::constant({0}), column ? S::FlexAlign::Stretch : S::FlexAlign::Start,
                 column ? S::FlexDirection::Column : S::FlexDirection::Row);
    flex_of(p, c).width = et::constant({name == "shrink" ? 1.0 : 20.0});
    const std::uint32_t t = jt::text(p, c, kSentence);
    p.base(t, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
    item(p, t).width = et::constant({6});
    if (name == "grow") item(p, t).grow = 1;
    if (name == "basis") item(p, t).basis = et::constant({10});
    if (name == "shrink") item(p, t).shrink = 1;
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << name << "\n" << et::messages(d);
    const S::TypesetResult& r = *l->typeset(t);
    EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, float(6.0 / kEm), true)) << name;
    const auto bytes = l->c->resource(r.outlines()->index());
    if (column)
      outline.assign(bytes.begin(), bytes.end());
    else
      EXPECT_EQ(std::vector<std::uint8_t>(bytes.begin(), bytes.end()), outline) << name << ": the same lines";
    const S::LayoutBox& b = *l->of(t).at(0);
    const double extent = r.height() + r.depth();  // the turned extent's width
    const double want = column ? extent : name == "grow" ? 20 : name == "basis" ? 10 : 1;
    EXPECT_NEAR(b.max()->x() - b.min()->x(), want, 1e-5) << name;
    EXPECT_NEAR(b.max()->y() - b.min()->y(), r.width(), 1e-5) << name << ": its height is its extent's";
  }
}

// A turned or stretched text with a width is wrapped along its own axis and placed by the box of
// its transformed extent, so a height would lie in another frame than the width: refused, naming
// width as the member that has a meaning there. Without a width, or upright, or for an equation,
// the height is the box it is given, as before.
TEST(LayoutText, AHeightBesideTheWidthOfATurnedTextIsRefused) {
  struct Case {
    std::string name;
    bool turn, stretch, equation, width, height, refused;
  };
  const std::vector<Case> cases = {
      {"turned, width and height", true, false, false, true, true, true},
      {"stretched, width and height", false, true, false, true, true, true},
      {"turned, width only", true, false, false, true, false, false},
      {"turned, height only", true, false, false, false, true, false},
      {"upright, width and height", false, false, false, true, true, false},
      {"a turned equation, width and height", true, false, true, true, true, false},
  };
  for (const Case& c : cases) {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
    const std::uint32_t t = c.equation ? jt::equation(p, row, "x^2") : jt::text(p, row, kSentence);
    if (c.turn) p.base(t, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
    if (c.stretch) p.base(t, S::PropertyId::Scale, et::constant({2, 1, 1}));
    if (c.width) item(p, t).width = et::constant({2});
    if (c.height) item(p, t).height = et::constant({3});
    ir::Diagnostics d;
    const auto l = build(p, d);
    EXPECT_EQ(bool(l), !c.refused) << c.name << "\n" << et::messages(d);
    const std::vector<std::string> r = refusals(d, t);
    if (!c.refused) {
      EXPECT_TRUE(r.empty()) << c.name << "\n" << et::messages(d);
      continue;
    }
    ASSERT_EQ(r.size(), 1u) << c.name << "\n" << et::messages(d);
    EXPECT_TRUE(has(r[0], "its LayoutItem.height is stated beside its LayoutItem.width")) << r[0];
    EXPECT_TRUE(has(r[0], "state LayoutItem.width only")) << r[0];
  }
}

// The library reads a wrap width of 0 as "one line", the opposite of what a width of 0 asks: a
// turned text that states one is refused, naming it and the frame, at a constant and where a
// swept width reaches 0.
TEST(LayoutText, AStatedWidthOfZeroOnATurnedTextIsRefused) {
  for (const bool swept : {false, true}) {
    et::Package p(10);
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
    const std::uint32_t t = jt::text(p, row, kSentence);
    p.base(t, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
    if (swept)
      item(p, t).width = et::expr({(2.0 - 2.0 * ev::floor(p.b.time())).id});
    else
      item(p, t).width = et::constant({0});
    p.t().root = p.seq({p.frames(14)});
    ir::Diagnostics d;
    EXPECT_FALSE(jt::build(p, d));
    const std::vector<std::string> r = refusals(d, t);
    ASSERT_EQ(r.size(), 1u) << et::messages(d);
    EXPECT_TRUE(has(r[0], std::string("its LayoutItem.width is 0 at frame ") + (swept ? "10" : "0"))) << r[0];
    EXPECT_TRUE(has(r[0], "state a positive width")) << r[0];
  }
}

// ------------------------------------------------------------------ one setting per text

// A node has one TypesetResult, so a text has one setting in a scene. A width that changes over
// time builds where every pose sets the text on the same lines (a short label in a column that
// grows, or a turned one whose stated width grows), and is refused where two poses set it on
// other lines, naming the text, the two frames with the width it is given at each, and every swept
// input of its root that differs between them, claiming none of them as the cause (a one-item
// column whose gap grows with its width names both). At 10 fps over 14 frames, each width (and
// the gap) steps at frame 10.
TEST(LayoutText, ASweptWidthBuildsOnlyWhereEveryPoseSetsTheTextAlike) {
  struct Case {
    std::string name;
    bool turned;
    const char* source;
    double base, step;
    bool refused;
    bool gap = false;  // the column's gap grows with its width
  };
  for (const Case& c : std::vector<Case>{
           {"a short label in a column that grows", false, kShort, 6, 1, false},
           {"a sentence in a column that grows", false, kSentence, 3, 3, true},
           {"a turned label whose width grows", true, kShort, 20, 1, false},
           {"a turned sentence whose width grows", true, kSentence, 3, 3, true},
           {"a sentence in a one-item column whose gap grows with its width", false, kSentence, 3, 3, true, true},
       }) {
    et::Package p(10);
    const ev::E width = c.base + c.step * ev::floor(p.b.time());
    const std::uint32_t col =
        jt::flex(p, 0, c.gap ? et::expr({(0.1 + 0.1 * ev::floor(p.b.time())).id}) : et::constant({0}),
                 S::FlexAlign::Stretch, S::FlexDirection::Column);
    const std::uint32_t t = jt::text(p, col, c.source);
    if (c.turned) {
      p.base(t, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
      item(p, t).width = et::expr({width.id});
    } else {
      flex_of(p, col).width = et::expr({width.id});
    }
    p.t().root = p.seq({p.frames(14)});
    ir::Diagnostics d;
    const std::uint64_t calls = jobs::typeset_calls();
    const auto l = jt::build(p, d);
    const std::vector<std::string> r = refusals(d, t);
    if (c.refused) {
      EXPECT_FALSE(l) << c.name;
      ASSERT_EQ(r.size(), 1u) << c.name << "\n" << et::messages(d);
      EXPECT_EQ(count_of(d, "LAYOUT_UNSUPPORTED"), 1u) << et::messages(d);
      EXPECT_TRUE(has(r[0], "frame 0")) << r[0];
      EXPECT_TRUE(has(r[0], "frame 10")) << r[0];
      const std::string node = std::to_string(col);
      if (c.turned) {
        EXPECT_TRUE(has(r[0], "its own LayoutItem.width is 3 at frame 0 and 6 at frame 10")) << r[0];
      } else {
        EXPECT_TRUE(has(r[0], "at frame 0, where it is given a width of 3, than at frame 10, where it is given 6"))
            << r[0];
        EXPECT_TRUE(has(r[0], c.gap ? "(between the two frames the FlexContainer.gap of node " + node +
                                          " and the FlexContainer.width of node " + node + " change)"
                                    : "(between the two frames the FlexContainer.width of node " + node + " changes)"))
            << r[0];
      }
      EXPECT_TRUE(has(r[0], "cannot change inside one scene")) << r[0];
      continue;
    }
    ASSERT_TRUE(l) << c.name << "\n" << et::messages(d);
    EXPECT_EQ(jobs::typeset_calls() - calls, c.turned ? 3u : 2u) << c.name;
    expect_one_result_each(p, *l);
    const S::TypesetResult& res = *l->typeset(t);
    EXPECT_LT(lines(res, c.source, kEm), 1.2) << c.name;
    const auto boxes = l->of(t);
    if (c.turned) {
      EXPECT_TRUE(set_alone_at(*l, t, c.source, kEm, float(c.base / kEm), true)) << c.name;
      EXPECT_EQ(boxes.size(), 1u) << c.name << ": its box does not move";
    } else {
      ASSERT_EQ(boxes.size(), 2u) << c.name << ": a box at each width";
      EXPECT_EQ(boxes[1]->frame(), 10);
      EXPECT_TRUE(set_alone_at(*l, t, c.source, kEm, leaf_wrap(*boxes[0], kEm), false)) << c.name;
    }
  }
}

// Every text a width reaches in one build is set, each keeping one TypesetResult; the equation,
// the path and the turned text without a width beside them are set as before (the turned text on
// one line, exactly the typeset stage's setting).
TEST(LayoutText, EveryTextAWidthReachesIsSetAndKeepsOneResult) {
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
  const auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  expect_one_result_each(p, *l);
  for (const auto& [node, source] : std::vector<std::pair<std::uint32_t, std::string>>{
           {a, kSentence}, {b, "Another sentence"}, {c, kSentence}}) {
    const auto boxes = l->of(node);
    ASSERT_EQ(boxes.size(), 1u) << node;
    EXPECT_TRUE(set_alone_at(*l, node, source, kEm, leaf_wrap(*boxes[0], kEm), false)) << node;
  }
  EXPECT_GT(lines(*l->typeset(a), kSentence, kEm), 1.5);
  EXPECT_TRUE(set_alone_at(*l, turned, "Turned", kEm, 0, true));
  ASSERT_EQ(l->of(eq).size(), 1u);
  EXPECT_NEAR(l->of(eq)[0]->max()->x() - l->of(eq)[0]->min()->x(), l->typeset(eq)->width(), 1e-5);
}

// A re-set text leaves no resource behind. The rewrite replaces each text's TypesetResult, so its
// first, one-line outline is no longer referred to, and PackageBuild::finish() keeps only the
// resources the finished package refers to. A column whose width wraps two texts therefore holds
// as many resources as the same column without a width, where the texts keep their one-line
// setting, and every one of its resources is referred to; one TypesetResult per text.
TEST(LayoutText, AReSetLeavesNoUnreferencedResource) {
  auto make = [](bool width) {
    et::Package p;
    const std::uint32_t col = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
    if (width) flex_of(p, col).width = et::constant({4});
    jt::text(p, col, kSentence);
    jt::text(p, col, "Another sentence that wraps here");
    return p;
  };
  // The distinct resources a built package's references name.
  auto referred = [](const jt::Laid& l) {
    std::vector<std::uint8_t> ir(l.c->ir.begin(), l.c->ir.end());
    std::vector<char> named(l.c->resources.size(), 0);
    auto& root = *reinterpret_cast<flatbuffers::Table*>(flatbuffers::GetMutableRoot<S::ScenePackage>(ir.data()));
    ir::for_each_resource_ref(ir::object_of<S::ScenePackage>(), root,
                              [&](std::uint32_t& index) { named.at(index) = 1; });
    return std::size_t(std::count(named.begin(), named.end(), 1));
  };
  et::Package wrapped = make(true), one_line = make(false);
  ir::Diagnostics d;
  const auto lw = build(wrapped, d), lo = build(one_line, d);
  ASSERT_TRUE(lw && lo) << et::messages(d);
  EXPECT_EQ(lw->baked().typeset()->size(), 2u);
  for (const S::TypesetResult* t : *lw->baked().typeset())
    EXPECT_GT(lines(*t, source_of(wrapped, t->node()), kEm), 1.5)
        << "node " << t->node() << " is set again on several lines";
  EXPECT_EQ(referred(*lw), lw->c->resources.size()) << "every resource of the re-set package is referred to";
  EXPECT_EQ(referred(*lo), lo->c->resources.size());
  EXPECT_EQ(lw->c->resources.size(), lo->c->resources.size());
}

// A text set again would bind its Glyph children to items of another setting; that binding is not
// built (C3 V2), so such a text is refused, naming it and what gives it the width. The same text
// with its glyphs and no trigger builds.
TEST(LayoutText, GlyphChildrenOfATextSetAgainAreRefused) {
  struct Case {
    std::string name;
    std::function<std::uint32_t(et::Package&, std::uint32_t& giver)> make;
    std::string by;  // the giver as the message names it; empty: no trigger
  };
  const std::vector<Case> cases = {
      {"its own width",
       [](et::Package& p, std::uint32_t& giver) {
         const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
         giver = jt::text(p, row, kSentence);
         item(p, giver).width = et::constant({2});
         return giver;
       },
       "its own LayoutItem.width"},
      {"a column's width",
       [](et::Package& p, std::uint32_t& giver) {
         giver = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start, S::FlexDirection::Column);
         flex_of(p, giver).width = et::constant({2});
         return jt::text(p, giver, kSentence);
       },
       "the FlexContainer.width of node "},
      {"a turned text's own width",
       [](et::Package& p, std::uint32_t& giver) {
         const std::uint32_t row = jt::flex(p, 0, et::constant({0}));
         giver = jt::text(p, row, kSentence);
         p.base(giver, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
         item(p, giver).width = et::constant({2});
         return giver;
       },
       "its own LayoutItem.width"},
      {"no trigger",
       [](et::Package& p, std::uint32_t& giver) {
         giver = jt::flex(p, 0, et::constant({0}));
         return jt::text(p, giver, kSentence);
       },
       ""},
  };
  for (const Case& c : cases) {
    et::Package p;
    std::uint32_t giver = 0;
    const std::uint32_t text = c.make(p, giver);
    declare_glyphs(p, text, kSentence);
    ir::Diagnostics d;
    const auto l = build(p, d);
    const std::vector<std::string> r = refusals(d, text);
    if (c.by.empty()) {
      EXPECT_TRUE(l) << c.name << "\n" << et::messages(d);
      continue;
    }
    EXPECT_FALSE(l) << c.name;
    ASSERT_EQ(r.size(), 1u) << c.name << "\n" << et::messages(d);
    EXPECT_TRUE(has(r[0], "declares Glyph children")) << r[0];
    const std::string by = c.by.back() == ' ' ? c.by + std::to_string(giver) : c.by;
    EXPECT_TRUE(has(r[0], by)) << c.name << "\n" << r[0];
  }
}

// No trigger, no change: where nothing can give a text another width it builds, its box is the
// typeset stage's box (its width, and its height and depth), and its TypesetResult is the typeset
// stage's, the text set alone on one line, bit for bit.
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
    EXPECT_TRUE(set_alone_at(*l, text, kSentence, kEm, 0, true)) << name;
    const auto boxes = l->of(text);
    ASSERT_EQ(boxes.size(), 1u) << name;
    EXPECT_NEAR(boxes[0]->max()->x() - boxes[0]->min()->x(), t.width(), 1e-5) << name;
    if (name.find("basis in a column") == std::string::npos)  // a basis sizes its height there
      EXPECT_NEAR(boxes[0]->max()->y() - boxes[0]->min()->y(), t.height() + t.depth(), 1e-5) << name;
    EXPECT_DOUBLE_EQ(boxes[0]->baseline(), boxes[0]->origin()->y()) << name;
  }
}

// grow sizes an item's main axis, so in a column it gives a text height and no width: a text with
// grow 1, alone in a column 10 tall aligned to the start, is today's box, the typeset width by the
// whole height ([-w/2, w/2] x [-5, 5], the column as wide as the text and centred), and its origin
// (the left end of its first baseline) at the box's top-left corner plus the text's height above
// that baseline, which is also its baseline. The same text with grow 1 in a row 20 wide is given
// the row's width, and set at it (on one line: it is shorter).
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
    EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, 0, true));
    const auto boxes = l->of(t);
    ASSERT_EQ(boxes.size(), 1u);
    const S::LayoutBox& b = *boxes[0];
    const double w = r.width();
    EXPECT_NEAR(b.min()->x(), -w / 2, 1e-5);
    EXPECT_NEAR(b.max()->x(), w / 2, 1e-5);
    EXPECT_NEAR(b.min()->y(), -5, 1e-5);
    EXPECT_NEAR(b.max()->y(), 5, 1e-5);
    expect_at_top_left(b, r, 1, "grown in a column");
  }
  {
    et::Package p;
    const std::uint32_t row = jt::flex(p, 0, et::constant({0}), S::FlexAlign::Start);
    flex_of(p, row).width = et::constant({20});
    const std::uint32_t t = jt::text(p, row, kSentence);
    item(p, t).grow = 1;
    ir::Diagnostics d;
    const auto l = build(p, d);
    ASSERT_TRUE(l) << et::messages(d);
    const auto boxes = l->of(t);
    ASSERT_EQ(boxes.size(), 1u);
    const S::LayoutBox& b = *boxes[0];
    EXPECT_NEAR(b.min()->x(), -10, 1e-5);
    EXPECT_NEAR(b.max()->x(), 10, 1e-5);
    EXPECT_TRUE(set_alone_at(*l, t, kSentence, kEm, leaf_wrap(b, kEm), false));
    EXPECT_LT(lines(*l->typeset(t), kSentence, kEm), 1.2);
    expect_at_top_left(b, *l->typeset(t), 1, "grown in a row");
  }
}

// An equation never wraps: with every trigger stated it builds, a box of the width it is given,
// and keeps its one result.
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
  const std::uint64_t calls = jobs::typeset_calls();
  const auto l = build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls() - calls, 2u);
  expect_one_result_each(p, *l);
  EXPECT_EQ(l->of(e).size(), 1u);
  ASSERT_EQ(l->of(e2).size(), 1u);
  EXPECT_NEAR(l->of(e2)[0]->max()->x() - l->of(e2)[0]->min()->x(), l->typeset(e2)->width(), 1e-5)
      << "a sized box at the start of its area";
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

// The build the count is pinned on: texts in a default grid and in a nested baseline row (no
// trigger), an upright text a row's width reaches (a leaf, set inside the layout's own call), a
// turned text that a width cannot reach (it states none), equations with every trigger, two roots,
// and a swept gap that gives the row three poses. With `stated`, two turned texts that state a
// width, in the two roots.
et::Package calls_scene(bool stated) {
  et::Package p(10);
  const std::uint32_t g = jt::grid(p, 0, 2, 0, et::constant({0.25}), et::constant({0}));
  jt::text(p, g, kSentence);
  jt::equation(p, g, "x^2");
  const std::uint32_t inner = jt::flex(p, g, et::constant({0}), S::FlexAlign::Baseline);
  jt::text(p, inner, "Inner");
  const std::uint32_t row = jt::flex(p, 0, et::expr({(0.25 + 0.25 * palladion::eval::floor(p.b.time())).id}));
  flex_of(p, row).width = et::constant({6});
  jt::text(p, row, "Reached");
  const std::uint32_t turned = jt::text(p, row, "Turned");
  p.base(turned, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
  item(p, turned).grow = 1;
  const std::uint32_t e = jt::equation(p, row, "a + b");
  item(p, e).width = et::constant({1});
  item(p, e).shrink = 1;
  item(p, e).basis = et::constant({1});
  if (stated)
    for (const std::uint32_t parent : {g, row}) {
      const std::uint32_t t = jt::text(p, parent, kSentence);
      p.base(t, S::PropertyId::Angle, et::constant({std::numbers::pi / 2}));
      item(p, t).width = et::constant({3});
    }
  p.t().root = p.seq({p.frames(25)});
  return p;
}

// The count, both ways (the previous owner's condition for the second call): a build with no
// turned or stretched text that states a width makes exactly the calls it always made, the typeset
// stage's one and the layout's one, however many texts the layout sets as its leaves; a build with
// such texts makes exactly one more, one batch for all of them, before the layout's call.
TEST(LayoutTextCalls, WithoutATurnedTextThatStatesAWidthABuildMakesTwoCalls) {
  et::Package p = calls_scene(false);
  ir::Diagnostics d;
  const std::uint64_t before = jobs::typeset_calls(), trees = jobs::layout_trees();
  const auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls() - before, 2u);
  EXPECT_EQ(jobs::layout_trees() - trees, 4u) << "the grid once, the row at each of its three gaps";
}

TEST(LayoutTextCalls, WithTurnedTextsThatStateAWidthABuildMakesThreeCalls) {
  et::Package p = calls_scene(true);
  ir::Diagnostics d;
  const std::uint64_t before = jobs::typeset_calls(), trees = jobs::layout_trees();
  const auto l = jt::build(p, d);
  ASSERT_TRUE(l) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls() - before, 3u);
  EXPECT_EQ(jobs::layout_trees() - trees, 4u);
}

}  // namespace
