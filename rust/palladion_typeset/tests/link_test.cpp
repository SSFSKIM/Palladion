// The C interface (contract Y6) from C++: a batch in, one arena out, through the header
// consumers include. Runs in the release and sanitize builds.
#include "palladion_typeset.h"

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <string_view>

namespace {

PldTsStr str(std::string_view s) { return PldTsStr{s.data(), s.size()}; }

std::string_view view(PldTsStr s) { return s.len ? std::string_view(s.ptr, s.len) : std::string_view(); }

PldTsRequest math(std::string_view tex) {
  PldTsRequest r{};
  r.kind = PLD_TS_MATH;
  r.source = str(tex);
  return r;
}

PldTsRequest text(std::string_view t) {
  PldTsRequest r{};
  r.kind = PLD_TS_TEXT;
  r.source = str(t);
  return r;
}

// Every item names an outline of the table, and every outline's verbs and points are in
// the arena's buffers, consistent with each other.
void expect_well_formed(const PldTsResults* out, const PldTsContent& c) {
  for (size_t i = 0; i < c.item_count; ++i) {
    const PldTsItem& it = c.items[i];
    ASSERT_LT(it.outline, out->outline_count);
    const PldTsOutline& o = out->outlines[it.outline];
    ASSERT_LE(size_t{o.first_verb} + o.verb_count, out->verb_count);
    ASSERT_LE(size_t{o.first_point} + o.point_count, out->point_count);
    size_t points = 0;
    for (uint32_t v = 0; v < o.verb_count; ++v) {
      const uint8_t verb = out->verbs[o.first_verb + v];
      ASSERT_LE(verb, PLD_TS_CLOSE);
      points += verb == PLD_TS_CLOSE ? 0 : verb == PLD_TS_MOVE ? 1 : verb;
    }
    EXPECT_EQ(points, o.point_count);
    EXPECT_EQ((it.flags & PLD_TS_ITEM_RULE) != 0, o.glyph == PLD_TS_NONE);
  }
}

}  // namespace

TEST(TypesetC, AbiVersionMatchesHeader) { EXPECT_EQ(pld_typeset_abi_version(), PLD_TS_ABI_VERSION); }

TEST(TypesetC, BatchOfMathTextAndErrors) {
  constexpr std::string_view quadratic = "x = \\frac{-b \\pm \\sqrt{b^2 - 4ac}}{2a}";
  const char bad_utf8[] = {'\xff', 'x'};
  PldTsRequest reqs[4] = {math(quadratic), text("Hello, world"), math("\\begin{nosuchenv}x\\end{nosuchenv}"), math("x")};
  reqs[3].source = PldTsStr{bad_utf8, sizeof bad_utf8};

  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset(reqs, 4, &out), PLD_TS_OK);
  ASSERT_NE(out, nullptr);
  EXPECT_EQ(out->abi_version, PLD_TS_ABI_VERSION);
  ASSERT_EQ(out->result_count, 4u);

  // The quadratic formula: glyphs with provenance into the source, a fraction bar and a
  // radical synthesized by the layout and attributed to their commands.
  const PldTsResult& q = out->results[0];
  ASSERT_EQ(q.status, PLD_TS_OK) << view(q.message);
  EXPECT_EQ(q.kind, PLD_TS_MATH);
  EXPECT_GT(q.content.width, 5.0f);
  EXPECT_GT(q.content.height, 1.0f);
  EXPECT_GT(q.content.depth, 0.5f);
  ASSERT_GT(q.content.syntax_count, 0u);
  expect_well_formed(out, q.content);
  size_t rules = 0;
  for (size_t i = 0; i < q.content.item_count; ++i) {
    const PldTsItem& it = q.content.items[i];
    ASSERT_LT(it.node, q.content.syntax_count);
    const PldTsSyntaxNode& n = q.content.syntax[it.node];
    EXPECT_EQ(n.source_start, it.source_start);
    EXPECT_EQ(n.source_end, it.source_end);
    ASSERT_LE(it.source_end, quadratic.size());
    const std::string_view src = quadratic.substr(it.source_start, it.source_end - it.source_start);
    if (it.flags & PLD_TS_ITEM_RULE) {
      ++rules;
      EXPECT_TRUE(src.rfind("\\frac", 0) == 0 || src.rfind("\\sqrt", 0) == 0) << src;
    }
  }
  EXPECT_EQ(rules, 2u);

  const PldTsResult& t = out->results[1];
  ASSERT_EQ(t.status, PLD_TS_OK) << view(t.message);
  EXPECT_EQ(t.kind, PLD_TS_TEXT);
  EXPECT_EQ(t.content.syntax_count, 0u);
  EXPECT_GT(t.content.item_count, 9u);
  expect_well_formed(out, t.content);

  // LaTeX the converter does not know and invalid UTF-8 are per-request errors.
  EXPECT_EQ(out->results[2].status, PLD_TS_ERR_CONVERT);
  EXPECT_FALSE(view(out->results[2].message).empty());
  EXPECT_EQ(out->results[3].status, PLD_TS_ERR_INVALID);
  EXPECT_EQ(out->results[3].content.item_count, 0u);

  pld_typeset_free(out);
}

TEST(TypesetC, LayoutTreeWithLeaves) {
  PldTsRequest leaves[2] = {math("e^{i\\pi} + 1 = 0"), text("Euler")};
  const PldTsLayoutNode nodes[3] = {
      {PLD_TS_NONE, str("display: flex; flex-direction: row; gap: 1em; align-items: baseline"), nullptr},
      {0, str(""), &leaves[1]},
      {0, str(""), &leaves[0]},
  };
  PldTsRequest req{};
  req.kind = PLD_TS_LAYOUT;
  req.nodes = nodes;
  req.node_count = 3;

  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset(&req, 1, &out), PLD_TS_OK);
  const PldTsResult& r = out->results[0];
  ASSERT_EQ(r.status, PLD_TS_OK) << view(r.message);
  ASSERT_EQ(r.box_count, 3u);
  const PldTsLayoutBox& text_box = r.boxes[1];
  const PldTsLayoutBox& math_box = r.boxes[2];
  ASSERT_NE(text_box.content, nullptr);
  ASSERT_NE(math_box.content, nullptr);
  EXPECT_EQ(r.boxes[0].content, nullptr);
  // In a row aligned on baselines, both leaves' first baselines are level, and the
  // second leaf starts a gap after the first.
  EXPECT_NEAR(text_box.top + text_box.baseline, math_box.top + math_box.baseline, 1e-4);
  EXPECT_NEAR(math_box.left, text_box.left + text_box.width + 1.0f, 1e-4);
  EXPECT_FALSE(std::isnan(r.boxes[0].baseline));
  expect_well_formed(out, *math_box.content);
  pld_typeset_free(out);
}

TEST(TypesetC, InvalidCalls) {
  PldTsResults* out = nullptr;
  EXPECT_EQ(pld_typeset(nullptr, 1, &out), PLD_TS_ERR_INVALID);
  EXPECT_EQ(out, nullptr);
  PldTsRequest r = math("x");
  EXPECT_EQ(pld_typeset(&r, 1, nullptr), PLD_TS_ERR_INVALID);
  r.kind = 99;
  ASSERT_EQ(pld_typeset(&r, 1, &out), PLD_TS_OK);
  EXPECT_EQ(out->results[0].status, PLD_TS_ERR_INVALID);
  pld_typeset_free(out);
  pld_typeset_free(nullptr);
  ASSERT_EQ(pld_typeset(nullptr, 0, &out), PLD_TS_OK);
  EXPECT_EQ(out->result_count, 0u);
  pld_typeset_free(out);
}
