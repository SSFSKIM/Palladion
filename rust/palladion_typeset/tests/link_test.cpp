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

// Text is set in the default text face, and a character no linked face has is an error
// that names it rather than an empty box.
TEST(TypesetC, DefaultTextFaceAndMissingGlyphs) {
  PldTsRequest reqs[3] = {text("Area"), text("x \xe4\xb8\xad"), math("\\text{\xd0\xb6}")};
  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset(reqs, 3, &out), PLD_TS_OK);
  const PldTsResult& t = out->results[0];
  ASSERT_EQ(t.status, PLD_TS_OK) << view(t.message);
  ASSERT_GT(t.content.item_count, 0u);
  for (size_t i = 0; i < t.content.item_count; ++i)
    EXPECT_EQ(view(out->outlines[t.content.items[i].outline].font), "PalladionText-Regular");
  for (size_t i : {size_t{1}, size_t{2}}) {
    EXPECT_EQ(out->results[i].status, PLD_TS_ERR_GLYPH) << i;
    EXPECT_NE(view(out->results[i].message).find(i == 1 ? "U+4E2D" : "U+0436"), std::string_view::npos)
        << view(out->results[i].message);
    EXPECT_EQ(out->results[i].content.item_count, 0u);
  }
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

// A text leaf with horizontal padding wraps at its content box in the size pass as in
// the final setting, so its auto height holds its content, in flex and in grid.
TEST(TypesetC, PaddedTextLeafBoxHoldsItsContent) {
  for (const char* root : {"display: flex; align-items: flex-start", "display: grid"}) {
    PldTsRequest leaf = text("the rate at which a sum of two odd but real terms can grow or end");
    const PldTsLayoutNode nodes[2] = {
        {PLD_TS_NONE, str(root), nullptr},
        {0, str("width: 8em; padding: 0em 2em"), &leaf},
    };
    PldTsRequest req{};
    req.kind = PLD_TS_LAYOUT;
    req.nodes = nodes;
    req.node_count = 2;
    PldTsResults* out = nullptr;
    ASSERT_EQ(pld_typeset(&req, 1, &out), PLD_TS_OK);
    const PldTsResult& r = out->results[0];
    ASSERT_EQ(r.status, PLD_TS_OK) << view(r.message);
    const PldTsLayoutBox& b = r.boxes[1];
    ASSERT_NE(b.content, nullptr);
    EXPECT_NEAR(b.width, 8.0f, 1e-4) << root;
    EXPECT_LE(b.content->width, 4.0f + 1e-3) << root;
    EXPECT_GT(b.content->height + b.content->depth, 2.0f) << root << ": the text wraps to several lines";
    EXPECT_GE(b.height + 1e-3f, b.content->height + b.content->depth) << root << ": the box holds its content";
    pld_typeset_free(out);
  }
}

// A unitless 0 is a length where CSS takes a length.
TEST(TypesetC, UnitlessZeroIsALength) {
  PldTsRequest leaf = text("x");
  const PldTsLayoutNode nodes[2] = {
      {PLD_TS_NONE, str("display: flex; padding: 0 2em; gap: 0"), nullptr},
      {0, str("margin: 0; flex-grow: 0; flex-basis: 0"), &leaf},
  };
  PldTsRequest req{};
  req.kind = PLD_TS_LAYOUT;
  req.nodes = nodes;
  req.node_count = 2;
  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset(&req, 1, &out), PLD_TS_OK);
  const PldTsResult& r = out->results[0];
  ASSERT_EQ(r.status, PLD_TS_OK) << view(r.message);
  EXPECT_NEAR(r.boxes[1].left, 2.0f, 1e-4);
  pld_typeset_free(out);
}

// Several layouts and math requests in one batch: every leaf's content, in every
// result, is readable and consistent (the arena's pointers into its own buffers).
TEST(TypesetC, EveryLeafOfEveryLayoutIsReadable) {
  PldTsRequest leaves[6] = {math("a^2"), text("first"), math("\\frac{1}{2}"),
                            text("second leaf"), math("\\sqrt{x}"), text("third")};
  const PldTsLayoutNode tree_a[3] = {
      {PLD_TS_NONE, str("display: flex; gap: 1em"), nullptr},
      {0, str(""), &leaves[0]},
      {0, str(""), &leaves[1]},
  };
  const PldTsLayoutNode tree_b[5] = {
      {PLD_TS_NONE, str("display: grid; grid-template-columns: auto auto"), nullptr},
      {0, str(""), &leaves[2]},
      {0, str(""), &leaves[3]},
      {0, str("display: flex"), nullptr},
      {3, str(""), &leaves[4]},
  };
  PldTsRequest reqs[4]{};
  reqs[0].kind = PLD_TS_LAYOUT;
  reqs[0].nodes = tree_a;
  reqs[0].node_count = 3;
  reqs[1] = math("x + y");
  reqs[2].kind = PLD_TS_LAYOUT;
  reqs[2].nodes = tree_b;
  reqs[2].node_count = 5;
  reqs[3] = text("between");

  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset(reqs, 4, &out), PLD_TS_OK);
  ASSERT_EQ(out->result_count, 4u);
  size_t leaves_read = 0;
  for (size_t r = 0; r < out->result_count; ++r) {
    const PldTsResult& res = out->results[r];
    ASSERT_EQ(res.status, PLD_TS_OK) << view(res.message);
    if (res.kind != PLD_TS_LAYOUT) {
      expect_well_formed(out, res.content);
      EXPECT_GT(res.content.item_count, 0u);
      continue;
    }
    for (size_t b = 0; b < res.box_count; ++b) {
      const PldTsContent* c = res.boxes[b].content;
      if (c == nullptr) continue;
      ++leaves_read;
      EXPECT_GT(c->item_count, 0u);
      EXPECT_GT(c->width, 0.0f);
      EXPECT_LE(c->width, res.boxes[b].width + 1e-3f);
      expect_well_formed(out, *c);
      for (size_t i = 0; i < c->syntax_count; ++i) EXPECT_FALSE(view(c->syntax[i].kind).empty());
    }
  }
  EXPECT_EQ(leaves_read, 5u);
  pld_typeset_free(out);
}

TEST(TypesetC, InvalidCalls) {
  // every failure with a writable `out` leaves it NULL, whatever it held before
  int sentinel = 0;
  PldTsResults* out = reinterpret_cast<PldTsResults*>(&sentinel);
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

  // a negative or non-finite wrap width is an invalid request, not "no wrap"
  PldTsRequest wraps[3] = {text("a b"), text("a b"), text("a b")};
  wraps[0].wrap_width = -1.0f;
  wraps[1].wrap_width = INFINITY;
  wraps[2].wrap_width = NAN;
  ASSERT_EQ(pld_typeset(wraps, 3, &out), PLD_TS_OK);
  for (size_t i = 0; i < 3; ++i) EXPECT_EQ(out->results[i].status, PLD_TS_ERR_INVALID) << i;
  pld_typeset_free(out);

  // a layout's text leaf is wrapped by its box, so the same width there is not read
  PldTsRequest leaf = text("a b");
  leaf.wrap_width = -1.0f;
  const PldTsLayoutNode nodes[2] = {{PLD_TS_NONE, str("display: flex"), nullptr}, {0, str(""), &leaf}};
  PldTsRequest layout{};
  layout.kind = PLD_TS_LAYOUT;
  layout.nodes = nodes;
  layout.node_count = 2;
  PldTsRequest both[2] = {leaf, layout};
  ASSERT_EQ(pld_typeset(both, 2, &out), PLD_TS_OK);
  EXPECT_EQ(out->results[0].status, PLD_TS_ERR_INVALID);
  EXPECT_EQ(out->results[1].status, PLD_TS_OK) << view(out->results[1].message);
  pld_typeset_free(out);
}
