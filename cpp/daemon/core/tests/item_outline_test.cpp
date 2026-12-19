// A typeset item's outline as resource bytes (item_outline.h). The bytes are the library's
// outline as given, so one letter gives one byte string at any size and in any place, within
// one equation and across equations, and equal rules give one byte string wherever they
// stand. Every item gives a PathData whose verbs and points agree, a rule and a glyph
// assembly included.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <stdexcept>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/daemon/core/item_outline.h"
#include "palladion/ir/schema.h"

namespace {

using palladion::daemon::item_outline;
using palladion::daemon::outline_is_rectangle;
using Bytes = std::vector<std::uint8_t>;

PldTsRequest math(const std::string& source) {
  PldTsRequest r{};
  r.kind = PLD_TS_MATH;
  r.source = {source.data(), source.size()};
  return r;
}

// One call's arena; requests must outlive the call only.
struct Batch {
  PldTsResults* r = nullptr;
  explicit Batch(const std::vector<PldTsRequest>& requests) {
    if (pld_typeset_batch(requests.data(), requests.size(), &r) != PLD_TS_OK) throw std::runtime_error("the batch failed");
    for (std::size_t i = 0; i < r->result_count; ++i)
      if (r->results[i].status != PLD_TS_OK) throw std::runtime_error("request " + std::to_string(i) + " failed");
  }
  ~Batch() { pld_typeset_free(r); }
  Batch(const Batch&) = delete;
  Batch& operator=(const Batch&) = delete;
  const PldTsContent& content(std::size_t i) const { return r->results[i].content; }
};

// The items of `c` whose source range is [start, end), in emission order.
std::vector<const PldTsItem*> at(const PldTsContent& c, std::uint32_t start, std::uint32_t end) {
  std::vector<const PldTsItem*> out;
  for (std::size_t i = 0; i < c.item_count; ++i)
    if (c.items[i].source_start == start && c.items[i].source_end == end) out.push_back(&c.items[i]);
  return out;
}

// The bytes are a verified PathData with at least one verb and as many points as its verbs take.
void expect_outline(const Bytes& bytes) {
  flatbuffers::Verifier v(bytes.data(), bytes.size());
  ASSERT_TRUE(v.VerifyBuffer<palladion::schema::PathData>(nullptr));
  const auto* p = flatbuffers::GetRoot<palladion::schema::PathData>(bytes.data());
  ASSERT_TRUE(p->verbs() && p->verbs()->size() > 0);
  std::size_t used = 0;
  for (std::uint8_t verb : *p->verbs()) used += verb == PLD_TS_MOVE || verb == PLD_TS_LINE ? 1 : verb == PLD_TS_QUAD ? 2 : verb == PLD_TS_CUBIC ? 3 : 0;
  EXPECT_EQ(p->points() ? p->points()->size() : 0, 2 * used);
}

TEST(ItemOutline, OneLetterGivesOneByteStringAtEverySizeAndPlace) {
  // Math: x in two places of one equation and in a second equation; the text face's x at
  // full size and in a superscript (0.7), within one equation. (A math letter in a script
  // takes the font's script variant, another glyph, so the text face is the one letter the
  // library sets at two sizes in one equation.)
  const std::string a = "x + x", b = "a = x", c = "\\text{x} + y^{\\text{x}}";
  // A layout leaf set at three times the em: the same equation at another size.
  const std::string leaf_source = "x";
  const PldTsRequest leaf = math(leaf_source);
  const std::string flex = "display: flex";
  const PldTsLayoutNode nodes[2] = {{PLD_TS_NONE, {flex.data(), flex.size()}, nullptr, 0, 0, 0},
                                    {0, {nullptr, 0}, &leaf, PLD_TS_NODE_SCALE, 3.0f, 0}};
  PldTsRequest layout{};
  layout.kind = PLD_TS_LAYOUT;
  layout.nodes = nodes;
  layout.node_count = 2;
  const Batch batch({math(a), math(b), math(c), layout});

  const auto first = at(batch.content(0), 0, 1), second = at(batch.content(0), 4, 5), other = at(batch.content(1), 4, 5);
  ASSERT_EQ(first.size(), 1u);
  ASSERT_EQ(second.size(), 1u);
  ASSERT_EQ(other.size(), 1u);
  ASSERT_NE(first[0]->transform[4], second[0]->transform[4]) << "two places";
  ASSERT_NE(first[0]->transform[4], other[0]->transform[4]) << "two places across equations";
  const Bytes x = item_outline(*batch.r, *first[0]);
  expect_outline(x);
  EXPECT_EQ(item_outline(*batch.r, *second[0]), x);
  EXPECT_EQ(item_outline(*batch.r, *other[0]), x);

  ASSERT_EQ(batch.r->results[3].box_count, 2u);
  const PldTsContent* scaled = batch.r->results[3].boxes[1].content;
  ASSERT_NE(scaled, nullptr);
  ASSERT_EQ(scaled->item_count, 1u);
  ASSERT_FLOAT_EQ(scaled->items[0].transform[0], 3.0f * first[0]->transform[0]) << "the leaf's size";
  EXPECT_EQ(item_outline(*batch.r, scaled->items[0]), x);

  // "\text{x}" is bytes [6, 7), its superscript copy bytes [20, 21).
  const auto full = at(batch.content(2), 6, 7), script = at(batch.content(2), 20, 21);
  ASSERT_EQ(full.size(), 1u);
  ASSERT_EQ(script.size(), 1u);
  ASSERT_LT(script[0]->transform[0], full[0]->transform[0]) << "two sizes within one equation";
  expect_outline(item_outline(*batch.r, *full[0]));
  EXPECT_EQ(item_outline(*batch.r, *script[0]), item_outline(*batch.r, *full[0]));

  // Across two calls the bytes are the same too: they hold nothing of the batch.
  const Batch again({math(b)});
  EXPECT_EQ(item_outline(*again.r, *at(again.content(0), 4, 5)[0]), x);
}

TEST(ItemOutline, ARuleGivesAnOutline) {
  const Batch batch({math("\\frac{a}{b}")});
  const PldTsContent& c = batch.content(0);
  std::size_t rules = 0;
  for (std::size_t i = 0; i < c.item_count; ++i)
    if (c.items[i].flags & PLD_TS_ITEM_RULE) {
      ++rules;
      expect_outline(item_outline(*batch.r, c.items[i]));
    }
  EXPECT_EQ(rules, 1u) << "the fraction bar";
}

TEST(ItemOutline, EqualRulesInTwoPlacesGiveOneByteString) {
  // Since Y6 version 6 (K3.h) a shape is emitted in its own frame, its position in the
  // item's transform: equal bars give equal bytes wherever they stand, within one equation
  // and across equations; a bar of another length gives other bytes.
  const Batch batch({math("\\frac{a}{b} + \\frac{a}{b}"), math("x + \\frac{a}{b}"), math("\\frac{abcd}{b}")});
  auto rules = [&](std::size_t i) {
    std::vector<const PldTsItem*> out;
    const PldTsContent& c = batch.content(i);
    for (std::size_t k = 0; k < c.item_count; ++k)
      if (c.items[k].flags & PLD_TS_ITEM_RULE) out.push_back(&c.items[k]);
    return out;
  };
  const auto two = rules(0), one = rules(1), longer = rules(2);
  ASSERT_EQ(two.size(), 2u);
  ASSERT_EQ(one.size(), 1u);
  ASSERT_EQ(longer.size(), 1u);
  EXPECT_NE(two[0]->transform[4], two[1]->transform[4]) << "two places";
  const Bytes bar = item_outline(*batch.r, *two[0]);
  EXPECT_EQ(item_outline(*batch.r, *two[1]), bar);
  EXPECT_EQ(item_outline(*batch.r, *one[0]), bar);
  EXPECT_NE(item_outline(*batch.r, *longer[0]), bar);
}

TEST(ItemOutline, AGlyphAssemblyGivesOneOutline) {
  // A delimiter taller than its largest variant is assembled from parts, and since Y6's
  // K3.f the assembly is one item of the delimiter's token (bytes [5, 6), the "(" after
  // \left), its outline holding every part's contours, with no glyph id.
  const Batch batch({math("\\left( \\begin{matrix} a \\\\ b \\\\ c \\\\ d \\\\ e \\\\ f \\\\ g \\\\ h \\end{matrix} \\right)")});
  const auto parts = at(batch.content(0), 5, 6);
  ASSERT_EQ(parts.size(), 1u);
  EXPECT_EQ(parts[0]->flags & PLD_TS_ITEM_RULE, 0u);
  EXPECT_EQ(batch.r->outlines[parts[0]->outline].glyph, PLD_TS_NONE) << "an assembly, not a variant glyph";
  expect_outline(item_outline(*batch.r, *parts[0]));
}

// A PathData of `verbs` and `points`, as item_outline writes one.
Bytes path(std::vector<std::uint8_t> verbs, std::vector<double> points) {
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(palladion::schema::CreatePathDataDirect(fbb, &verbs, &points));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

const std::vector<std::uint8_t> kQuad = {PLD_TS_MOVE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_CLOSE};

TEST(OutlineIsRectangle, FourSidesHorizontalAndVerticalAtAnyCornerInEitherWindingClosedEitherWay) {
  // The corners of [0, 2] x [-0.5, 0.5], each as the start, both windings.
  const double cx[4] = {0, 2, 2, 0}, cy[4] = {0.5, 0.5, -0.5, -0.5};
  for (int start = 0; start < 4; ++start)
    for (int step : {1, 3}) {
      std::vector<double> pts;
      for (int k = 0; k < 4; ++k) {
        const int c = (start + step * k) % 4;
        pts.insert(pts.end(), {cx[c], cy[c]});
      }
      EXPECT_TRUE(outline_is_rectangle(path(kQuad, pts))) << start << " " << step;
      // The same contour with its fourth side drawn as a LINE back to the start.
      std::vector<double> back = pts;
      back.insert(back.end(), {pts[0], pts[1]});
      EXPECT_TRUE(outline_is_rectangle(
          path({PLD_TS_MOVE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_CLOSE}, back)))
          << start << " " << step;
    }
}

TEST(OutlineIsRectangle, AnythingElseIsNot) {
  const std::vector<double> box = {0, 0.5, 2, 0.5, 2, -0.5, 0, -0.5};
  ASSERT_TRUE(outline_is_rectangle(path(kQuad, box)));
  // No tolerance: one coordinate one ulp off.
  std::vector<double> off = box;
  off[3] = std::nextafter(off[3], 1.0);
  EXPECT_FALSE(outline_is_rectangle(path(kQuad, off)));
  // Sides not axis-aligned (a rotated quad, as \cancel's stroke).
  EXPECT_FALSE(outline_is_rectangle(path(kQuad, {0, 0, 2, 1, 1.5, 2, -0.5, 1})));
  // A crossed quad, whose sides are axis-aligned but do not alternate.
  EXPECT_FALSE(outline_is_rectangle(path(kQuad, {0, 0.5, 2, 0.5, 0, -0.5, 2, -0.5})));
  // No width, or no height.
  EXPECT_FALSE(outline_is_rectangle(path(kQuad, {0, 0.5, 0, 0.5, 0, -0.5, 0, -0.5})));
  EXPECT_FALSE(outline_is_rectangle(path(kQuad, {0, 0.5, 2, 0.5, 2, 0.5, 0, 0.5})));
  // A fourth LINE that does not return to the start exactly, or a fifth side.
  const std::vector<std::uint8_t> returned = {PLD_TS_MOVE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_LINE,
                                              PLD_TS_CLOSE};
  EXPECT_FALSE(outline_is_rectangle(path(returned, {0, 0.5, 2, 0.5, 2, -0.5, 0, -0.5, 0, std::nextafter(0.5, 1.0)})));
  EXPECT_FALSE(outline_is_rectangle(path(returned, {0, 0.5, 2, 0.5, 2, -0.5, 0, -0.5, 0, 0})));
  // Not closed; a curve; two contours; nothing.
  EXPECT_FALSE(outline_is_rectangle(path({PLD_TS_MOVE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_LINE}, box)));
  EXPECT_FALSE(outline_is_rectangle(
      path({PLD_TS_MOVE, PLD_TS_LINE, PLD_TS_LINE, PLD_TS_QUAD, PLD_TS_CLOSE}, {0, 0.5, 2, 0.5, 2, -0.5, 1, -1, 0, -0.5})));
  std::vector<double> twice = box;
  twice.insert(twice.end(), box.begin(), box.end());
  std::vector<std::uint8_t> two = kQuad;
  two.insert(two.end(), kQuad.begin(), kQuad.end());
  EXPECT_FALSE(outline_is_rectangle(path(two, twice)));
  EXPECT_FALSE(outline_is_rectangle(path({}, {})));
  // A NaN corner; points that do not match the verbs; bytes that are not a PathData.
  std::vector<double> nan = box;
  nan[0] = nan[6] = std::nan("");
  EXPECT_FALSE(outline_is_rectangle(path(kQuad, nan)));
  EXPECT_FALSE(outline_is_rectangle(path(kQuad, {0, 0.5, 2, 0.5, 2, -0.5})));
  EXPECT_FALSE(outline_is_rectangle(Bytes{}));
  EXPECT_FALSE(outline_is_rectangle(Bytes{1, 2, 3, 4, 5, 6, 7, 8}));
}

TEST(OutlineIsRectangle, OfTheLibrarysOutlines) {
  // A stroked straight line (a fraction bar, an overline, a radical's bar, an underline)
  // is MOVE, three LINEs and CLOSE: a rectangle. \colorbox's background has
  // rounded corners (mitex's radius: 2pt); \cancel's and \xcancel's strokes are rotated
  // quads; \boxed's frame is a ring of two contours; a glyph has curves. (\not is a glyph,
  // cmsy's negation slash, as in LaTeX.)
  const std::vector<std::string> sources = {"\\frac{a}{b}", "\\overline{x}", "\\sqrt{x}",
                                            "\\underline{x}",
                                            "\\colorbox{red}{x}", "\\cancel{x}", "\\xcancel{x}", "\\boxed{x}", "x"};
  std::vector<PldTsRequest> requests;
  for (const std::string& s : sources) requests.push_back(math(s));
  const Batch batch(requests);
  auto verdicts = [&](std::size_t i) {
    std::vector<std::pair<bool, bool>> out;  // (rule, rectangle) of each item, in order
    const PldTsContent& c = batch.content(i);
    for (std::size_t k = 0; k < c.item_count; ++k)
      out.emplace_back((c.items[k].flags & PLD_TS_ITEM_RULE) != 0,
                       outline_is_rectangle(item_outline(*batch.r, c.items[k])));
    return out;
  };
  auto rectangles_are_rules = [&](std::size_t i, int want) {
    int n = 0;
    for (auto [rule, rectangle] : verdicts(i)) {
      if (rectangle) EXPECT_TRUE(rule) << sources[i];
      n += rectangle;
    }
    EXPECT_EQ(n, want) << sources[i];
  };
  rectangles_are_rules(0, 1);  // the bar
  rectangles_are_rules(1, 1);  // the overline
  rectangles_are_rules(2, 1);  // the radical's bar; the sign is a glyph
  rectangles_are_rules(3, 1);  // the underline
  for (std::size_t i = 4; i < sources.size(); ++i) rectangles_are_rules(i, 0);
  // Each of those draws a rule that is not a rectangle.
  for (std::size_t i = 4; i + 1 < sources.size(); ++i) {
    bool rule = false;
    for (auto [r, rect] : verdicts(i)) rule = rule || r;
    EXPECT_TRUE(rule) << sources[i];
  }
}

TEST(ItemOutline, AnItemNamingNoOutlineIsRefused) {
  const Batch batch({math("x")});
  PldTsItem item = batch.content(0).items[0];
  item.outline = std::uint32_t(batch.r->outline_count);
  EXPECT_THROW(item_outline(*batch.r, item), std::out_of_range);
}

}  // namespace
