// The C interface (contract Y6) from C++: a batch in, one arena out, through the header
// consumers include. Runs in the release and sanitize builds.
#include "palladion_typeset.h"
#include "palladion_vector.h"

#include <gtest/gtest.h>
#include <atomic>

#include <cmath>
#include <string>
#include <string_view>
#include <thread>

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

// A layout node with no flags: a version-4 node.
PldTsLayoutNode node(uint32_t parent, std::string_view style, const PldTsRequest* leaf) {
  PldTsLayoutNode n{};
  n.parent = parent;
  n.style = str(style);
  n.leaf = leaf;
  return n;
}

PldTsRequest layout_of(const PldTsLayoutNode* nodes, size_t count) {
  PldTsRequest r{};
  r.kind = PLD_TS_LAYOUT;
  r.nodes = nodes;
  r.node_count = count;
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
    // a rule has no glyph id; neither has a glyph assembly, whose flag is clear
    if (it.flags & PLD_TS_ITEM_RULE) EXPECT_EQ(o.glyph, PLD_TS_NONE);
    // an item's ink box lies in the content's, which is their union; NaN when it draws
    // nothing
    if (!std::isnan(it.ink[0])) {
      EXPECT_LE(it.ink[0], it.ink[2]);
      EXPECT_LE(it.ink[1], it.ink[3]);
      EXPECT_GE(it.ink[0], c.ink[0]);
      EXPECT_GE(it.ink[1], c.ink[1]);
      EXPECT_LE(it.ink[2], c.ink[2]);
      EXPECT_LE(it.ink[3], c.ink[3]);
    } else {
      EXPECT_TRUE(std::isnan(it.ink[1]) && std::isnan(it.ink[2]) && std::isnan(it.ink[3]));
    }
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
  ASSERT_EQ(pld_typeset_batch(reqs, 4, &out), PLD_TS_OK);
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
  ASSERT_EQ(pld_typeset_batch(reqs, 3, &out), PLD_TS_OK);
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
      node(PLD_TS_NONE, "display: flex; flex-direction: row; gap: 1em; align-items: baseline", nullptr),
      node(0, "", &leaves[1]),
      node(0, "", &leaves[0]),
  };
  PldTsRequest req{};
  req.kind = PLD_TS_LAYOUT;
  req.nodes = nodes;
  req.node_count = 3;

  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset_batch(&req, 1, &out), PLD_TS_OK);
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
        node(PLD_TS_NONE, root, nullptr),
        node(0, "width: 8em; padding: 0em 2em", &leaf),
    };
    PldTsRequest req{};
    req.kind = PLD_TS_LAYOUT;
    req.nodes = nodes;
    req.node_count = 2;
    PldTsResults* out = nullptr;
    ASSERT_EQ(pld_typeset_batch(&req, 1, &out), PLD_TS_OK);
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
      node(PLD_TS_NONE, "display: flex; padding: 0 2em; gap: 0", nullptr),
      node(0, "margin: 0; flex-grow: 0; flex-basis: 0", &leaf),
  };
  PldTsRequest req{};
  req.kind = PLD_TS_LAYOUT;
  req.nodes = nodes;
  req.node_count = 2;
  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset_batch(&req, 1, &out), PLD_TS_OK);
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
      node(PLD_TS_NONE, "display: flex; gap: 1em", nullptr),
      node(0, "", &leaves[0]),
      node(0, "", &leaves[1]),
  };
  const PldTsLayoutNode tree_b[5] = {
      node(PLD_TS_NONE, "display: grid; grid-template-columns: auto auto", nullptr),
      node(0, "", &leaves[2]),
      node(0, "", &leaves[3]),
      node(0, "display: flex", nullptr),
      node(3, "", &leaves[4]),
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
  ASSERT_EQ(pld_typeset_batch(reqs, 4, &out), PLD_TS_OK);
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

// What a call is setting, asked from another thread: the long equation, by its index in the call,
// past a request the library refuses; and nothing once the call has returned.
TEST(TypesetC, ARunningCallSaysWhatItIsSetting) {
  std::string sum = "a";
  for (int i = 0; i < 4000; ++i) sum += "+\\frac{a}{b}";
  PldTsRequest r[3] = {};
  r[0].kind = 99;
  r[1].kind = r[2].kind = PLD_TS_MATH;
  r[1].source = str("x");
  r[2].source = str(sum);
  std::atomic<bool> returned{false};
  PldTsResults* out = nullptr;
  std::thread call([&] {
    EXPECT_EQ(pld_typeset_batch(r, 3, &out), PLD_TS_OK);
    returned = true;
  });
  bool seen = false;
  while (!returned && !seen) {
    uint32_t setting[2] = {};
    const size_t n = pld_typeset_running(r, setting, 2);
    seen = n > 0 && setting[n > 1 ? 1 : 0] == 2;
  }
  call.join();
  EXPECT_TRUE(seen);
  EXPECT_EQ(pld_typeset_running(r, nullptr, 0), 0u);
  pld_typeset_free(out);
}

// A caller built against other types would read the requests with another stride: the
// library refuses it before reading any.
TEST(TypesetC, AMismatchedCallerIsRefusedBeforeAnyRequestIsRead) {
  int sentinel = 0;
  PldTsResults* out = reinterpret_cast<PldTsResults*>(&sentinel);
  // NULL requests with a non-zero count: read, they would be invalid, not refused
  EXPECT_EQ(pld_typeset_checked(PLD_TS_ABI_VERSION + 1, sizeof(PldTsRequest), nullptr, 1, &out), PLD_TS_ERR_VERSION);
  EXPECT_EQ(out, nullptr);
  EXPECT_EQ(pld_typeset_checked(PLD_TS_ABI_VERSION, sizeof(PldTsRequest) - 8, nullptr, 1, &out), PLD_TS_ERR_VERSION);
  EXPECT_EQ(pld_typeset_checked(PLD_TS_ABI_VERSION, sizeof(PldTsRequest), nullptr, 0, &out), PLD_TS_OK);
  pld_typeset_free(out);
}

// A Tex paragraph through the C interface: its markers, its lines and its tree.
TEST(TypesetC, ATexParagraphCarriesItsMarkersLinesAndTree) {
  const std::string_view src = "fi $x$";
  const uint32_t markers[] = {1};
  PldTsRequest r[2] = {};
  for (auto& q : r) {
    q.kind = PLD_TS_TEX;
    q.source = str(src);
    q.environment = str("center");
  }
  r[1].markers = markers;
  r[1].marker_count = 1;
  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset_batch(r, 2, &out), PLD_TS_OK);
  ASSERT_EQ(out->results[0].status, PLD_TS_OK) << view(out->results[0].message);
  ASSERT_EQ(out->results[1].status, PLD_TS_OK) << view(out->results[1].message);
  // the ligature, then x; f and i apart, then x
  EXPECT_EQ(out->results[0].content.item_count, 2u);
  EXPECT_EQ(out->results[1].content.item_count, 3u);
  const PldTsContent& c = out->results[1].content;
  for (size_t i = 0; i < c.item_count; ++i) EXPECT_EQ(c.items[i].line, 0u);
  EXPECT_EQ(view(c.syntax[0].kind), "TexParagraph");
  EXPECT_EQ(view(out->outlines[c.items[0].outline].font), "CMR10");
  EXPECT_EQ(out->outlines[c.items[0].outline].glyph, uint32_t('f'));
  pld_typeset_free(out);
}

TEST(TypesetC, InvalidCalls) {
  // every failure with a writable `out` leaves it NULL, whatever it held before
  int sentinel = 0;
  PldTsResults* out = reinterpret_cast<PldTsResults*>(&sentinel);
  EXPECT_EQ(pld_typeset_batch(nullptr, 1, &out), PLD_TS_ERR_INVALID);
  EXPECT_EQ(out, nullptr);
  PldTsRequest r = math("x");
  EXPECT_EQ(pld_typeset_batch(&r, 1, nullptr), PLD_TS_ERR_INVALID);
  r.kind = 99;
  ASSERT_EQ(pld_typeset_batch(&r, 1, &out), PLD_TS_OK);
  EXPECT_EQ(out->results[0].status, PLD_TS_ERR_INVALID);
  pld_typeset_free(out);
  pld_typeset_free(nullptr);
  ASSERT_EQ(pld_typeset_batch(nullptr, 0, &out), PLD_TS_OK);
  EXPECT_EQ(out->result_count, 0u);
  pld_typeset_free(out);

  // a negative or non-finite wrap width is an invalid request, not "no wrap"
  PldTsRequest wraps[3] = {text("a b"), text("a b"), text("a b")};
  wraps[0].wrap_width = -1.0f;
  wraps[1].wrap_width = INFINITY;
  wraps[2].wrap_width = NAN;
  ASSERT_EQ(pld_typeset_batch(wraps, 3, &out), PLD_TS_OK);
  for (size_t i = 0; i < 3; ++i) EXPECT_EQ(out->results[i].status, PLD_TS_ERR_INVALID) << i;
  pld_typeset_free(out);

  // a layout's text leaf is wrapped by its box, so the same width there is not read
  PldTsRequest leaf = text("a b");
  leaf.wrap_width = -1.0f;
  const PldTsLayoutNode nodes[2] = {node(PLD_TS_NONE, "display: flex", nullptr), node(0, "", &leaf)};
  PldTsRequest layout{};
  layout.kind = PLD_TS_LAYOUT;
  layout.nodes = nodes;
  layout.node_count = 2;
  PldTsRequest both[2] = {leaf, layout};
  ASSERT_EQ(pld_typeset_batch(both, 2, &out), PLD_TS_OK);
  EXPECT_EQ(out->results[0].status, PLD_TS_ERR_INVALID);
  EXPECT_EQ(out->results[1].status, PLD_TS_OK) << view(out->results[1].message);
  pld_typeset_free(out);
}

// Version 5: a leaf set at its own size beside a sized box that states its baseline, in
// a row aligned on baselines; the leaf's content is its content alone, magnified.
TEST(TypesetC, ScaledLeafAndStatedBaseline) {
  PldTsRequest leaf = math("\\frac{m}{n} + 1");
  PldTsLayoutNode nodes[3] = {
      node(PLD_TS_NONE, "display: flex; align-items: baseline; gap: 1em", nullptr),
      node(0, "width: 1em; height: 3em", nullptr),
      node(0, "", &leaf),
  };
  nodes[1].flags = PLD_TS_NODE_BASELINE;
  nodes[1].baseline = 2.5f;
  nodes[2].flags = PLD_TS_NODE_SCALE;
  nodes[2].scale = 1.5f;
  PldTsRequest reqs[2] = {layout_of(nodes, 3), leaf};

  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset_batch(reqs, 2, &out), PLD_TS_OK);
  const PldTsResult& r = out->results[0];
  ASSERT_EQ(r.status, PLD_TS_OK) << view(r.message);
  const PldTsContent& alone = out->results[1].content;
  const PldTsLayoutBox& sized = r.boxes[1];
  const PldTsLayoutBox& big = r.boxes[2];
  EXPECT_EQ(sized.content, nullptr);
  EXPECT_EQ(sized.baseline, 2.5f);
  ASSERT_NE(big.content, nullptr);
  EXPECT_NEAR(sized.top + sized.baseline, big.top + big.baseline, 1e-4);
  EXPECT_EQ(r.boxes[0].baseline, sized.top + 2.5f - r.boxes[0].top);
  const PldTsContent& c = *big.content;
  EXPECT_EQ(c.width, alone.width * 1.5f);
  EXPECT_EQ(c.height, alone.height * 1.5f);
  EXPECT_EQ(c.depth, alone.depth * 1.5f);
  ASSERT_EQ(c.item_count, alone.item_count);
  for (size_t i = 0; i < c.item_count; ++i) {
    for (int k = 0; k < 6; ++k) EXPECT_EQ(c.items[i].transform[k], alone.items[i].transform[k] * 1.5f) << i;
    EXPECT_EQ(c.items[i].source_start, alone.items[i].source_start);
    EXPECT_EQ(c.items[i].node, alone.items[i].node);
  }
  expect_well_formed(out, c);
  pld_typeset_free(out);
}

// The new fields are read only under their flags, and a flag where it does not apply,
// an unknown flag, or a value out of range is an invalid request.
TEST(TypesetC, NodeFlagsAreCheckedAndOnlyTheirValuesRead) {
  PldTsRequest leaf = text("tide");
  // flags 0 with junk in the values: a version-4 node, the same boxes as a zeroed one
  PldTsLayoutNode plain[2] = {node(PLD_TS_NONE, "display: flex", nullptr), node(0, "", &leaf)};
  PldTsLayoutNode junk[2] = {plain[0], plain[1]};
  for (PldTsLayoutNode& n : junk) {
    n.scale = NAN;
    n.baseline = -INFINITY;
  }
  // a flag where it does not apply, or a value it refuses
  PldTsLayoutNode bad[7][2];
  for (auto& b : bad) {
    b[0] = node(PLD_TS_NONE, "display: flex", nullptr);
    b[1] = node(0, "", &leaf);
  }
  bad[0][1].flags = 4;  // not defined
  bad[1][1].flags = PLD_TS_NODE_SCALE;
  bad[1][1].scale = 0.0f;
  bad[2][1].flags = PLD_TS_NODE_SCALE;
  bad[2][1].scale = NAN;
  bad[3][0].flags = PLD_TS_NODE_SCALE;  // on a container
  bad[3][0].scale = 2.0f;
  bad[4][1].flags = PLD_TS_NODE_BASELINE;  // on a leaf
  bad[4][1].baseline = 1.0f;
  bad[5][0].flags = PLD_TS_NODE_BASELINE;  // on a node with children
  bad[5][0].baseline = 1.0f;
  bad[6][1] = node(0, "width: 1em", nullptr);
  bad[6][1].flags = PLD_TS_NODE_BASELINE;
  bad[6][1].baseline = INFINITY;

  PldTsRequest reqs[9] = {layout_of(plain, 2), layout_of(junk, 2)};
  for (size_t i = 0; i < 7; ++i) reqs[2 + i] = layout_of(bad[i], 2);
  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset_batch(reqs, 9, &out), PLD_TS_OK);
  const PldTsResult& a = out->results[0];
  const PldTsResult& b = out->results[1];
  ASSERT_EQ(a.status, PLD_TS_OK) << view(a.message);
  ASSERT_EQ(b.status, PLD_TS_OK) << view(b.message);
  for (size_t i = 0; i < 2; ++i) {
    EXPECT_EQ(a.boxes[i].top, b.boxes[i].top);
    EXPECT_EQ(a.boxes[i].width, b.boxes[i].width);
    EXPECT_EQ(a.boxes[i].height, b.boxes[i].height);
    EXPECT_EQ(a.boxes[i].baseline, b.boxes[i].baseline);
  }
  EXPECT_EQ(a.boxes[1].content->width, b.boxes[1].content->width);
  for (size_t i = 0; i < 7; ++i) {
    EXPECT_EQ(out->results[2 + i].status, PLD_TS_ERR_INVALID) << i;
    EXPECT_FALSE(view(out->results[2 + i].message).empty()) << i;
  }
  pld_typeset_free(out);
}

// A text leaf whose first word overflows its 2-em column, at the column's start: its
// box is as wide as its content and as tall as the content set at that width, so the
// box below it starts where the text ends.
TEST(TypesetC, OverflowingTextLeafBoxHoldsItsContent) {
  PldTsRequest leaf = text("abcdefghijklmno a b c d e f g");
  const PldTsLayoutNode nodes[3] = {
      node(PLD_TS_NONE, "display: flex; flex-direction: column; align-items: flex-start; width: 2em", nullptr),
      node(0, "", &leaf),
      node(0, "width: 1em; height: 1em", nullptr),
  };
  PldTsRequest req = layout_of(nodes, 3);
  PldTsResults* out = nullptr;
  ASSERT_EQ(pld_typeset_batch(&req, 1, &out), PLD_TS_OK);
  const PldTsResult& r = out->results[0];
  ASSERT_EQ(r.status, PLD_TS_OK) << view(r.message);
  const PldTsLayoutBox& t = r.boxes[1];
  ASSERT_NE(t.content, nullptr);
  EXPECT_GT(t.width, 2.0f);
  EXPECT_NEAR(t.width, t.content->width, 1e-4);
  EXPECT_EQ(t.height, t.content->height + t.content->depth);
  EXPECT_EQ(r.boxes[2].top, t.top + t.height);
  pld_typeset_free(out);
}

TEST(VectorC, AFileComesAsItsParts) {
  constexpr std::string_view svg =
      "<svg xmlns='http://www.w3.org/2000/svg' width='9' height='9'><rect width='4' height='2'/></svg>";
  const auto* bytes = reinterpret_cast<const uint8_t*>(svg.data());
  PldVecAnswer* out = nullptr;
  ASSERT_EQ(pld_vector_import_svg(bytes, svg.size(), 0, 3, &out), PLD_VEC_OK) << view(out->message);
  ASSERT_EQ(out->part_count, 3u);  // the picture, verbs and points: it has no image
  EXPECT_EQ(out->parts[0].ptr[0], '{');
  EXPECT_EQ(out->parts[1].len, 5u);
  EXPECT_EQ(out->parts[2].len, 4 * 2 * sizeof(double));
  pld_vector_free(out);

  EXPECT_EQ(pld_vector_import_svg(bytes, svg.size() / 2, 0, 0, &out), PLD_VEC_ERR_UNREADABLE);
  EXPECT_FALSE(view(out->message).empty());
  EXPECT_EQ(out->part_count, 0u);
  pld_vector_free(out);
  EXPECT_EQ(pld_vector_import_svg(nullptr, 1, 0, 0, &out), PLD_VEC_ERR_INVALID);
  pld_vector_free(out);
}

TEST(VectorC, ShapesCombine) {
  const uint8_t verbs[5] = {0, 1, 1, 1, 4};
  const double a[8] = {0, 0, 2, 0, 2, 2, 0, 2}, b[8] = {1, 0, 3, 0, 3, 2, 1, 2};
  const PldVecPath paths[2] = {{verbs, 5, a, 4, 0}, {verbs, 5, b, 4, 0}};
  PldVecShape ask{};
  ask.op = PLD_VEC_INTERSECTION;
  ask.paths = paths;
  ask.path_count = 2;
  PldVecAnswer* out = nullptr;
  ASSERT_EQ(pld_vector_shape(&ask, &out), PLD_VEC_OK) << view(out->message);
  ASSERT_EQ(out->part_count, 4u);
  EXPECT_EQ(out->parts[0].len, 5u);  // the rectangle they share
  pld_vector_free(out);

  ask.op = PLD_VEC_OUTSET;
  EXPECT_EQ(pld_vector_shape(&ask, &out), PLD_VEC_ERR_INVALID);
  EXPECT_NE(view(out->message).find("one path, not 2"), std::string_view::npos);
  pld_vector_free(out);
  pld_vector_free(nullptr);
}
