// The build job's stages without a daemon: a composed equation and text typeset into the
// package in frame units, the library's refusals as registered diagnostics with the node's
// source line, and the call counter FD3's closure is shown by.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <span>
#include <string_view>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "palladion/curve/shape_key.h"
#include "palladion/daemon/core/item_outline.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion_typeset.h"
#include "scene_build.h"

namespace jobs = palladion::daemon::jobs;
namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;

namespace {

std::uint32_t typeset_node(et::Package& p, bool math, std::string source, double size, std::uint32_t line = 0,
                           std::string font = "") {
  S::TextStyleT style;
  style.font_size = size;
  style.font_family = std::move(font);
  style.weight = 400;
  S::NodeKindUnion k;
  if (math) {
    S::EquationT e;
    e.source = std::move(source);
    e.style = std::make_unique<S::TextStyleT>(style);
    k.Set(std::move(e));
  } else {
    S::TextT t;
    t.source = std::move(source);
    t.style = std::make_unique<S::TextStyleT>(style);
    k.Set(std::move(t));
  }
  const std::uint32_t n = p.add(std::move(k), 0, math ? "MathTex" : "Text");
  if (line) p.pkg->composition->nodes[n]->provenance = et::at_line(line);
  return n;
}

et::Package scene(double size) {
  et::Package p;
  typeset_node(p, true, "e^{i\\pi} + 1 = 0", size);
  typeset_node(p, false, "A composed label", size);
  p.t().root = p.seq({p.frames(2)});
  return p;
}

std::optional<ir::BuiltPackage> build(et::Package& p, ir::Diagnostics& d) {
  return jobs::build_package(p.wire(), d);
}

TEST(BuildJob, TypesetsIntoFrameUnits) {
  ir::Diagnostics d;
  et::Package small = scene(0.5), large = scene(1.0);
  const std::uint64_t before = jobs::typeset_calls();
  auto a = build(small, d);
  ASSERT_TRUE(a) << et::messages(d);
  auto b = build(large, d);
  ASSERT_TRUE(b) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), before + 2) << "one batch a build";

  auto ca = ir::parse_container(a->file, ir::Verify::Full, d);
  auto cb = ir::parse_container(b->file, ir::Verify::Full, d);
  ASSERT_TRUE(ca && cb);
  const auto* ta = ca->package()->baked()->typeset();
  const auto* tb = cb->package()->baked()->typeset();
  ASSERT_TRUE(ta && tb);
  ASSERT_EQ(ta->size(), 2u);
  for (std::uint32_t i = 0; i < 2; ++i) {
    EXPECT_GT(ta->Get(i)->width(), 0);
    EXPECT_DOUBLE_EQ(tb->Get(i)->width(), 2 * ta->Get(i)->width());
    EXPECT_DOUBLE_EQ(tb->Get(i)->height(), 2 * ta->Get(i)->height());
  }
  // The package renders with no typesetting: the evaluator draws the outline resources.
  auto e = palladion::eval::SceneEvaluator::create(*cb, d);
  ASSERT_TRUE(e) << et::messages(d);
  const palladion::eval::EvaluatedScene s = e->evaluate(0);
  for (std::uint32_t node : {1u, 2u}) {
    EXPECT_EQ(s.nodes[node].geometry.kind, palladion::eval::NodeGeometry::Kind::PathResource);
    EXPECT_FALSE(s.nodes[node].bounds.empty());
  }
  // The equation's ink is about as wide as the box the library reported for it.
  const double ink = s.nodes[1].bounds.max[0] - s.nodes[1].bounds.min[0];
  EXPECT_NEAR(ink, tb->Get(0)->width(), 0.2 * tb->Get(0)->width());
}

TEST(BuildJob, RefusalNamesNodeAndLine) {
  et::Package p;
  typeset_node(p, true, "x + \\text{\xe4\xb8\xad}", 1.0, 42);  // a CJK character in \text{}
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  EXPECT_FALSE(build(p, d));
  ASSERT_TRUE(d.contains("TYPESET_GLYPH")) << et::messages(d);
  const ir::Diagnostic& x = d.items().front();
  EXPECT_EQ(x.line, 42u);
  EXPECT_NE(x.node_id, 0u);
  EXPECT_NE(x.message.find("PLD_TS_ERR_GLYPH"), std::string::npos) << x.message;
}

TEST(BuildJob, SceneWithoutTextMakesNoCall) {
  et::Package p;
  p.path(0, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  const std::uint64_t before = jobs::typeset_calls();
  EXPECT_TRUE(build(p, d)) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), before);
}

// ------------------------------------------------------------------ glyph nodes (C3 AD9)

// What the library returns for one request, read here directly (the build's own call is the
// counted one): the reference the package's items are checked against.
struct Library {
  PldTsResults* r = nullptr;
  Library(const std::string& source, bool math) {
    PldTsRequest q{};
    q.kind = math ? PLD_TS_MATH : PLD_TS_TEXT;
    q.source = {source.data(), source.size()};
    if (pld_typeset_batch(&q, 1, &r) != PLD_TS_OK || r->results[0].status != PLD_TS_OK)
      throw std::runtime_error("the library refused " + source);
  }
  ~Library() { pld_typeset_free(r); }
  const PldTsContent& content() const { return r->results[0].content; }
  std::vector<palladion::eval::GlyphKey> keys() const {
    std::vector<std::array<std::uint32_t, 2>> ranges;
    for (std::size_t i = 0; i < content().item_count; ++i)
      ranges.push_back({content().items[i].source_start, content().items[i].source_end});
    return palladion::eval::item_keys(ranges);
  }
};

void filled(et::Package& p, std::uint32_t n) {
  p.base(n, S::PropertyId::FillColor, et::constant({0.9, 0.8, 0.2}));
  p.base(n, S::PropertyId::FillOpacity, et::constant({1}));
  p.base(n, S::PropertyId::StrokeWidth, et::constant({0}));
}

// A Glyph child of `parent` declaring `key`.
std::uint32_t glyph(et::Package& p, std::uint32_t parent, const palladion::eval::GlyphKey& key) {
  S::GlyphT g;
  g.source_start = key.start;
  g.source_end = key.end;
  g.ordinal = key.ordinal;
  S::NodeKindUnion k;
  k.Set(std::move(g));
  const std::uint32_t n = p.add(std::move(k), parent, "Glyph");
  p.pkg->composition->nodes[n]->key =
      "g" + std::to_string(key.start) + "_" + std::to_string(key.end) + "_" + std::to_string(key.ordinal);
  filled(p, n);
  return n;
}

const std::string kGlyphTex = "x + \\frac{x}{b}";  // two x's: one outline resource
constexpr double kSize = 0.5;

// An equation declaring a Glyph per item in `order` (indices into the library's items), or none.
et::Package glyph_scene(const Library& lib, const std::vector<std::size_t>& order, std::uint32_t line = 7) {
  et::Package p;
  const std::uint32_t eq = typeset_node(p, true, kGlyphTex, kSize, line);
  filled(p, eq);
  const auto keys = lib.keys();
  for (std::size_t i : order) glyph(p, eq, keys[i]);
  p.t().root = p.seq({p.frames(1)});
  return p;
}

TEST(GlyphStage, ADeclaringNodeIsTypesetByItemsAndEachGlyphNamesTheItemOfItsKey) {
  const Library lib(kGlyphTex, true);
  const std::size_t n = lib.content().item_count;
  ASSERT_GE(n, 5u);
  std::vector<std::size_t> order;  // declared in another order than the items'
  for (std::size_t i = n; i-- > 0;) order.push_back(i);
  et::Package p = glyph_scene(lib, order);
  ir::Diagnostics d;
  const std::uint64_t before = jobs::typeset_calls();
  auto built = build(p, d);
  ASSERT_TRUE(built) << et::messages(d);
  EXPECT_EQ(jobs::typeset_calls(), before + 1) << "still one batch a build";
  auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c);
  const S::ScenePackage& pkg = *c->package();

  // Every item the library emits, in its order, with its key, flags and placement in frame units.
  const S::TypesetResult* r = pkg.baked()->typeset()->Get(0);
  ASSERT_TRUE(r->items());
  ASSERT_EQ(r->items()->size(), n);
  const auto keys = lib.keys();
  std::map<std::uint32_t, std::uint32_t> resource_of;  // the library's outline -> the package's resource
  for (std::uint32_t i = 0; i < n; ++i) {
    const S::TypesetItem& it = *r->items()->Get(i);
    const PldTsItem& want = lib.content().items[i];
    EXPECT_EQ(it.source_start(), want.source_start);
    EXPECT_EQ(it.source_end(), want.source_end);
    EXPECT_EQ(it.ordinal(), keys[i].ordinal);
    EXPECT_EQ(it.flags(), want.flags);
    for (int k = 0; k < 6; ++k) EXPECT_EQ(it.transform()->Get(k), kSize * double(want.transform[k])) << i << " " << k;
    // The outline is the library's as returned (no transform, no size): item_outline's bytes.
    const auto bytes = c->resource(it.outline().index());
    const auto expected = palladion::daemon::item_outline(*lib.r, want);
    EXPECT_TRUE(std::equal(bytes.begin(), bytes.end(), expected.begin(), expected.end())) << "item " << i;
    const auto slot = resource_of.try_emplace(want.outline, it.outline().index()).first;
    EXPECT_EQ(slot->second, it.outline().index()) << "one outline, one resource";
  }
  std::set<std::uint32_t> resources;
  for (const auto& [outline, resource] : resource_of) resources.insert(resource);
  EXPECT_EQ(resources.size(), resource_of.size()) << "one resource, one outline";
  EXPECT_LT(resource_of.size(), n) << "the two x's share their outline";

  // Each Glyph names the item of its key; its entity is the glyph's sub-element.
  const auto* nodes = pkg.composition()->nodes();
  for (std::size_t k = 0; k < order.size(); ++k) {
    const std::uint32_t node = 2 + std::uint32_t(k);
    ASSERT_EQ(nodes->Get(node)->kind_type(), S::NodeKind::Glyph);
    EXPECT_EQ(nodes->Get(node)->kind_as_Glyph()->item(), order[k]);
    EXPECT_EQ(pkg.entities()->Get(node + 1)->sub_element(), std::int32_t(order[k]));
  }

  // The package loads (the evaluator checks the glyphs against the items again) and draws each
  // glyph once, the equation itself not at all.
  auto e = palladion::eval::SceneEvaluator::create(*c, d);
  ASSERT_TRUE(e) << et::messages(d);
  const auto snap = e->snapshot(0, {1}, d);
  ASSERT_TRUE(snap) << et::messages(d);
  const auto* draws = flatbuffers::GetRoot<S::FrameSnapshot>(snap->data())->overlay()->steps()->Get(0)->draws();
  ASSERT_EQ(draws->size(), n);
  for (const S::Draw2D* dr : *draws) EXPECT_GE(dr->entity(), 3u) << "a glyph's entity, not the equation's";
  // The glyphs together cover what the equation alone covers.
  const palladion::eval::EvaluatedScene s = e->evaluate(0);
  std::array<double, 2> lo{1e9, 1e9}, hi{-1e9, -1e9};
  for (std::uint32_t g = 2; g < s.nodes.size(); ++g)
    for (int a = 0; a < 2; ++a) {
      lo[a] = std::min(lo[a], s.nodes[g].bounds.min[a]);
      hi[a] = std::max(hi[a], s.nodes[g].bounds.max[a]);
    }
  et::Package whole = glyph_scene(lib, {});
  auto wb = build(whole, d);
  ASSERT_TRUE(wb) << et::messages(d);
  auto wc = ir::parse_container(wb->file, ir::Verify::Full, d);
  auto we = palladion::eval::SceneEvaluator::create(*wc, d);
  ASSERT_TRUE(we) << et::messages(d);
  const auto ws = we->evaluate(0);
  for (int a = 0; a < 2; ++a) {
    EXPECT_NEAR(lo[a], ws.nodes[1].bounds.min[a], 1e-9);
    EXPECT_NEAR(hi[a], ws.nodes[1].bounds.max[a], 1e-9);
  }
  // Without Glyph children the node is one path, with no items.
  const auto* wr = wc->package()->baked()->typeset()->Get(0);
  EXPECT_TRUE(!wr->items() || wr->items()->size() == 0);
}

TEST(GlyphStage, AlternatesBindToTheItemsOfTheirKeysAndTheEntityNamesChoiceZero) {
  // C3 AD9: the first glyph declares the last item as its own key and items 0 and 2 as its
  // alternates; every other item has a glyph of its own. Each key, own or alternate, binds to the
  // item of that key, and the glyph's entity names its own item (choice 0).
  const Library lib(kGlyphTex, true);
  const std::size_t n = lib.content().item_count;
  ASSERT_GE(n, 5u);
  const auto keys = lib.keys();
  auto scene = [&](std::vector<std::size_t> alternates) {
    et::Package p;
    const std::uint32_t eq = typeset_node(p, true, kGlyphTex, kSize, 9);
    filled(p, eq);
    const std::uint32_t first = glyph(p, eq, keys[n - 1]);
    auto& alts = p.pkg->composition->nodes[first]->kind.AsGlyph()->alternates;
    for (std::size_t i : alternates) alts.emplace_back(keys[i].start, keys[i].end, keys[i].ordinal, 0xFFFFFFFFu);
    for (std::size_t i = 0; i + 1 < n; ++i)
      if (i != 0 && i != 2) glyph(p, eq, keys[i]);
    p.t().root = p.seq({p.frames(1)});
    return p;
  };
  {
    et::Package p = scene({0, 2});
    ir::Diagnostics d;
    auto built = build(p, d);
    ASSERT_TRUE(built) << et::messages(d);
    auto c = ir::parse_container(built->file, ir::Verify::Full, d);
    ASSERT_TRUE(c && palladion::eval::SceneEvaluator::create(*c, d)) << et::messages(d);
    const S::ScenePackage& pkg = *c->package();
    const S::Glyph* g = pkg.composition()->nodes()->Get(2)->kind_as_Glyph();
    EXPECT_EQ(g->item(), n - 1);
    ASSERT_TRUE(g->alternates());
    ASSERT_EQ(g->alternates()->size(), 2u);
    EXPECT_EQ(g->alternates()->Get(0)->item(), 0u);
    EXPECT_EQ(g->alternates()->Get(1)->item(), 2u);
    EXPECT_EQ(pkg.entities()->Get(3)->sub_element(), std::int32_t(n - 1));
    for (std::uint32_t node = 3; node < pkg.composition()->nodes()->size(); ++node) {
      const S::Glyph* other = pkg.composition()->nodes()->Get(node)->kind_as_Glyph();
      const auto& it = *pkg.baked()->typeset()->Get(0)->items()->Get(other->item());
      EXPECT_EQ(it.source_start(), other->source_start());
      EXPECT_EQ(it.ordinal(), other->ordinal());
      EXPECT_FALSE(other->alternates()) << "no alternates: no vector";
    }
  }
  {
    // An alternate whose item another glyph names as its own: stale, naming the alternate.
    et::Package p = scene({0, 2, 1});
    ir::Diagnostics d;
    EXPECT_FALSE(build(p, d));
    ASSERT_TRUE(d.contains("GLYPH_STRUCTURE_STALE")) << et::messages(d);
    EXPECT_NE(et::messages(d).find("glyph 1 declares"), std::string::npos) << et::messages(d);
    EXPECT_EQ(d.items().front().line, 9u);
  }
}

// A text's family is part of its value: the same string in two faces draws two frames with two
// keys (the outlines the stage writes are resources the snapshot names by hash), and the same
// face built twice keys the same frame.
TEST(BuildJob, ATextsFamilyIsInItsFramesKey) {
  auto key = [](const std::string& font) {
    et::Package p;
    filled(p, typeset_node(p, false, "Area under a curve", 0.5, 0, font));
    p.t().root = p.seq({p.frames(1)});
    ir::Diagnostics d;
    auto built = jobs::build_package(p.wire(), d);
    EXPECT_TRUE(built) << et::messages(d);
    auto c = ir::parse_container(built->file, ir::Verify::Full, d);
    EXPECT_TRUE(c) << et::messages(d);
    auto e = palladion::eval::SceneEvaluator::create(*c, d);
    EXPECT_TRUE(e) << et::messages(d);
    return et::key_of(*e, 0);
  };
  const ir::Hash noto = key("Noto Serif"), latex = key("Palladion Text");
  EXPECT_NE(noto, latex);
  EXPECT_NE(key(""), noto) << "the library's own default is Palladion Text; the SDK names Noto Serif";
  EXPECT_EQ(key(""), latex);
  EXPECT_EQ(key("Noto Serif"), noto);
}

TEST(GlyphStage, TextGlyphsBindByTheirShapedBytes) {
  const std::string text = "Tea, tea";
  const Library lib(text, false);
  et::Package p;
  const std::uint32_t t = typeset_node(p, false, text, kSize);
  filled(p, t);
  for (const auto& k : lib.keys()) glyph(p, t, k);
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  auto built = build(p, d);
  ASSERT_TRUE(built) << et::messages(d);
  auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c && palladion::eval::SceneEvaluator::create(*c, d)) << et::messages(d);
  const auto* items = c->package()->baked()->typeset()->Get(0)->items();
  ASSERT_EQ(items->size(), lib.content().item_count);
  for (std::uint32_t i = 0; i < items->size(); ++i)
    EXPECT_EQ(c->package()->composition()->nodes()->Get(2 + i)->kind_as_Glyph()->item(), i);
}

TEST(GlyphStage, AStaleDeclarationIsRefusedNamingTheTypesetNodeAndLine) {
  const Library lib(kGlyphTex, true);
  std::vector<std::size_t> all;
  for (std::size_t i = 0; i < lib.content().item_count; ++i) all.push_back(i);
  {
    // An item left undeclared.
    std::vector<std::size_t> missing(all.begin(), all.end() - 1);
    et::Package p = glyph_scene(lib, missing, 31);
    ir::Diagnostics d;
    EXPECT_FALSE(build(p, d));
    ASSERT_TRUE(d.contains("GLYPH_STRUCTURE_STALE")) << et::messages(d);
    const ir::Diagnostic& x = d.items().front();
    EXPECT_EQ(x.line, 31u);
    EXPECT_NE(x.node_id, 0u);
    EXPECT_NE(x.message.find("MathTex (node 1)"), std::string::npos) << x.message;
  }
  {
    // A key no item has: the source edited after the glyphs were declared.
    et::Package p = glyph_scene(lib, all);
    glyph(p, 1, {0, 1, 5});
    ir::Diagnostics d;
    EXPECT_FALSE(build(p, d));
    EXPECT_TRUE(d.contains("GLYPH_STRUCTURE_STALE")) << et::messages(d);
  }
}

// ------------------------------------------------------------- Tex paragraphs (K3 2b)

// A Tex paragraph straight through the library (PLD_TS_TEX): the reference the build is checked
// against.
struct Paragraph {
  PldTsResults* r = nullptr;
  Paragraph(const std::string& source, const std::string& environment, const std::vector<std::uint32_t>& markers) {
    PldTsRequest q{};
    q.kind = PLD_TS_TEX;
    q.source = {source.data(), source.size()};
    q.environment = {environment.data(), environment.size()};
    q.markers = markers.data();
    q.marker_count = markers.size();
    if (pld_typeset_batch(&q, 1, &r) != PLD_TS_OK || r->results[0].status != PLD_TS_OK)
      throw std::runtime_error("the library refused the paragraph " + source);
  }
  ~Paragraph() { pld_typeset_free(r); }
  const PldTsContent& content() const { return r->results[0].content; }
  std::vector<palladion::eval::GlyphKey> keys() const {
    std::vector<std::array<std::uint32_t, 2>> ranges;
    for (std::size_t i = 0; i < content().item_count; ++i)
      ranges.push_back({content().items[i].source_start, content().items[i].source_end});
    return palladion::eval::item_keys(ranges);
  }
};

std::uint32_t paragraph_node(et::Package& p, std::string source, std::string environment,
                             std::vector<std::uint32_t> markers, double size,
                             S::EquationMode mode = S::EquationMode::TexParagraph, std::uint32_t line = 0) {
  S::TextStyleT style;
  style.font_size = size;
  style.weight = 400;
  S::EquationT e;
  e.source = std::move(source);
  e.style = std::make_unique<S::TextStyleT>(style);
  e.mode = mode;
  e.environment = std::move(environment);
  e.markers = std::move(markers);
  S::NodeKindUnion k;
  k.Set(std::move(e));
  const std::uint32_t n = p.add(std::move(k), 0, "Tex");
  if (line) p.pkg->composition->nodes[n]->provenance = et::at_line(line);
  return n;
}

TEST(BuildJob, AParagraphEquationIsSetFromItsModeEnvironmentAndMarkersWithItsGlyphsBound) {
  // Tex("fi") and Tex("f", "i"): one source, the marker stops the ligature. Each builds as the
  // library sets its own request, and its glyphs, declared by its own keys, bind.
  for (const std::vector<std::uint32_t>& markers : {std::vector<std::uint32_t>{}, std::vector<std::uint32_t>{1}}) {
    SCOPED_TRACE(markers.empty() ? "fi" : "f|i");
    const Paragraph lib("fi", "center", markers);
    const std::size_t n = lib.content().item_count;
    EXPECT_EQ(n, markers.empty() ? 1u : 2u);
    et::Package p;
    const std::uint32_t eq = paragraph_node(p, "fi", "center", markers, kSize);
    filled(p, eq);
    for (const auto& k : lib.keys()) glyph(p, eq, k);
    p.t().root = p.seq({p.frames(1)});
    ir::Diagnostics d;
    auto built = build(p, d);
    ASSERT_TRUE(built) << et::messages(d);
    auto c = ir::parse_container(built->file, ir::Verify::Full, d);
    ASSERT_TRUE(c && palladion::eval::SceneEvaluator::create(*c, d)) << et::messages(d);
    const S::ScenePackage& pkg = *c->package();
    const S::Equation* e = pkg.composition()->nodes()->Get(eq)->kind_as_Equation();
    EXPECT_EQ(e->mode(), S::EquationMode::TexParagraph);
    EXPECT_EQ(e->environment()->str(), "center");
    EXPECT_EQ(e->markers() ? e->markers()->size() : 0u, markers.size());
    const S::TypesetResult* r = pkg.baked()->typeset()->Get(0);
    EXPECT_EQ(r->width(), kSize * double(lib.content().width));
    ASSERT_TRUE(r->items());
    ASSERT_EQ(r->items()->size(), n);
    for (std::uint32_t i = 0; i < n; ++i) {
      const S::TypesetItem& it = *r->items()->Get(i);
      const PldTsItem& want = lib.content().items[i];
      EXPECT_EQ(it.source_start(), want.source_start);
      EXPECT_EQ(it.source_end(), want.source_end);
      for (int k = 0; k < 6; ++k) EXPECT_EQ(it.transform()->Get(k), kSize * double(want.transform[k]));
      const auto bytes = c->resource(it.outline().index());
      const auto expected = palladion::daemon::item_outline(*lib.r, want);
      EXPECT_TRUE(std::equal(bytes.begin(), bytes.end(), expected.begin(), expected.end())) << "item " << i;
      EXPECT_EQ(pkg.composition()->nodes()->Get(eq + 1 + i)->kind_as_Glyph()->item(), i);
    }
  }
}

TEST(BuildJob, AParagraphsGlyphsDeclaredFromTheOtherMarkersAreStale) {
  // The marked pair's keys differ (f and i apart against the fi ligature): glyphs declared from
  // one and built as the other are refused, never bound to the other's items.
  const Paragraph lig("fi", "center", {});
  et::Package p;
  const std::uint32_t eq = paragraph_node(p, "fi", "center", {1}, kSize, S::EquationMode::TexParagraph, 12);
  filled(p, eq);
  for (const auto& k : lig.keys()) glyph(p, eq, k);
  p.t().root = p.seq({p.frames(1)});
  ir::Diagnostics d;
  EXPECT_FALSE(build(p, d));
  ASSERT_TRUE(d.contains("GLYPH_STRUCTURE_STALE")) << et::messages(d);
  EXPECT_EQ(d.items().front().line, 12u);
}

TEST(BuildJob, AnEquationsParagraphFieldsAreRefusedWhereTheyCannotBeRead) {
  auto refused = [](et::Package p, std::string_view code, std::string_view says) {
    p.t().root = p.seq({p.frames(1)});
    ir::Diagnostics d;
    const std::uint64_t before = jobs::typeset_calls();
    EXPECT_FALSE(build(p, d));
    EXPECT_TRUE(d.contains(std::string(code))) << et::messages(d);
    EXPECT_NE(et::messages(d).find(says), std::string::npos) << et::messages(d);
    EXPECT_EQ(jobs::typeset_calls(), before) << "refused before the library is called";
  };
  {
    et::Package p;
    paragraph_node(p, "x", "center", {}, 1.0, S::EquationMode::Math);
    refused(std::move(p), "TYPESET_INVALID", "only a TexParagraph reads");
  }
  {
    et::Package p;
    paragraph_node(p, "x", "", {0}, 1.0, S::EquationMode::Math);
    refused(std::move(p), "TYPESET_INVALID", "only a TexParagraph reads");
  }
  {
    // A mode the schema does not list is refused with the package, before any stage.
    et::Package p;
    paragraph_node(p, "x", "center", {}, 1.0, static_cast<S::EquationMode>(7));
    refused(std::move(p), "PACKAGE_INVALID", "not a member of EquationMode");
  }
  {
    // External TeX stays refused, a paragraph as a math body.
    et::Package p;
    const std::uint32_t n = paragraph_node(p, "x", "center", {}, 1.0);
    p.pkg->composition->nodes[n]->kind.AsEquation()->engine = S::TexEngine::Tex;
    refused(std::move(p), "TYPESET_INVALID", "engine=\"tex\"");
  }
  {
    // The library's own refusal of a paragraph's fields reaches the diagnostic, naming it.
    et::Package p;
    paragraph_node(p, "x", "itemize", {}, 1.0);
    p.t().root = p.seq({p.frames(1)});
    ir::Diagnostics d;
    EXPECT_FALSE(build(p, d));
    EXPECT_TRUE(d.contains("TYPESET_INVALID")) << et::messages(d);
    EXPECT_NE(et::messages(d).find("itemize"), std::string::npos) << et::messages(d);
  }
}

using Digest = std::array<std::uint8_t, 32>;

Digest digest_of(std::string_view bytes) {
  return palladion::curve::sha256(std::span(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()));
}

// A blob named by `digest`, of `size` bytes (0: not stated), with a role.
void name_blob(et::Package& p, const Digest& digest, std::uint64_t size, std::string role) {
  auto b = std::make_unique<S::BlobT>();
  b->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(digest));
  b->size = size;
  b->role = std::move(role);
  p.pkg->blobs.push_back(std::move(b));
}

struct Store {
  std::filesystem::path root =
      std::filesystem::temp_directory_path() / ("k9-blobs-" + std::to_string(::getpid()));
  Store() { std::filesystem::remove_all(root); }
  ~Store() { std::filesystem::remove_all(root); }
  // Stores `bytes` under the id of `digest` (their own digest unless another is given).
  void put(const Digest& digest, std::string_view bytes) {
    const auto p = jobs::blob_path(root, "sha256:" + palladion::curve::to_hex(digest));
    std::filesystem::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary | std::ios::trunc) << bytes;
  }
};

const std::string kNarration = "voice", kOther = "abc";

et::Package with_blobs() {
  et::Package p;
  p.path(0, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  // The table is in digest order.
  const bool narration_first = digest_of(kNarration) < digest_of(kOther);
  if (!narration_first) name_blob(p, digest_of(kOther), 0, "");
  name_blob(p, digest_of(kNarration), kNarration.size(), "narration");
  if (narration_first) name_blob(p, digest_of(kOther), 0, "");
  return p;
}

TEST(BlobStage, PresentBlobsBuildAndAreListed) {
  Store s;
  s.put(digest_of(kNarration), kNarration);
  s.put(digest_of(kOther), kOther);  // the package states no size: any size is accepted
  et::Package p = with_blobs();
  ir::Diagnostics d;
  auto built = jobs::build_package(p.wire(), d, {.threads = 0, .blob_root = s.root});
  ASSERT_TRUE(built) << et::messages(d);
  ir::Diagnostics dd;
  auto c = ir::parse_container(built->file, ir::Verify::Structure, dd);
  ASSERT_TRUE(c) << et::messages(dd);
  const auto list = jobs::list_blobs(*c->package(), s.root);
  ASSERT_EQ(list.size(), 2u);
  const std::string narration_id = "sha256:" + palladion::curve::to_hex(digest_of(kNarration));
  const std::size_t n = list[0].id == narration_id ? 0 : 1;
  EXPECT_EQ(list[n].id, narration_id);
  EXPECT_EQ(list[n].role, "narration");
  EXPECT_EQ(list[n].size, 5u);
  EXPECT_TRUE(list[0].present && list[1].present);
  EXPECT_EQ(list[1 - n].stored, 3u);
  // Listed with no store, nothing is present.
  EXPECT_FALSE(jobs::list_blobs(*c->package(), {})[0].present);
}

TEST(BlobStage, MissingAndMismatchedBlobsStopTheBuild) {
  Store s;
  s.put(digest_of(kNarration), "voic");  // the package says 5 bytes
  et::Package p = with_blobs();
  ir::Diagnostics d;
  EXPECT_FALSE(jobs::build_package(p.wire(), d, {.threads = 0, .blob_root = s.root}));
  ASSERT_TRUE(d.contains("LOCK_BLOB_MISMATCH")) << et::messages(d);
  ASSERT_TRUE(d.contains("LOCK_BLOB_MISSING")) << et::messages(d);
  const std::string other_hex = palladion::curve::to_hex(digest_of(kOther));
  for (const ir::Diagnostic& x : d.items()) {
    if (x.code->code == std::string_view("LOCK_BLOB_MISMATCH"))
      EXPECT_NE(x.message.find("(narration)"), std::string::npos) << x.message;
    else
      EXPECT_NE(x.message.find(other_hex), std::string::npos) << x.message;
  }
  ir::Diagnostics none;
  EXPECT_FALSE(jobs::build_package(p.wire(), none));
  EXPECT_NE(et::messages(none).find("no blob root"), std::string::npos) << et::messages(none);
}

// A shape's samples (package.fbs ShapeSample) may be thousands: the build looks whether each is there and as long as it says,
// and whoever draws finds out by reading it whole whether it is what its id says.
TEST(BlobStage, AShapesBlockIsHashedWhenAFrameReadsIt) {
  Store s;
  et::Package p;
  p.path(0, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  name_blob(p, digest_of(kNarration), kNarration.size(), "shape");
  ir::Hash id;
  std::ranges::copy(digest_of(kNarration), id.bytes.begin());
  const auto blobs = jobs::blobs_at(s.root);
  const auto said = [&](const std::function<void()>& read) -> std::string {
    try {
      read();
    } catch (const std::exception& e) {
      return e.what();
    }
    return {};
  };
  const auto refused = [&](const std::string& what) {
    const std::string got = said([&] { blobs->open(id, true); });
    EXPECT_NE(got.find(what), std::string::npos) << got;
    EXPECT_NE(got.find(id.hex()), std::string::npos) << got;
  };
  refused("LOCK_BLOB_MISSING");
  s.put(digest_of(kNarration), "other");
  ir::Diagnostics d;
  EXPECT_TRUE(jobs::build_package(p.wire(), d, {.threads = 0, .blob_root = s.root})) << et::messages(d);
  refused("not to its id");
  s.put(digest_of(kNarration), "voic");
  EXPECT_FALSE(jobs::build_package(p.wire(), d, {.threads = 0, .blob_root = s.root}));
  s.put(digest_of(kNarration), kNarration);
  const auto held = blobs->open(id, true);
  EXPECT_EQ(std::string(held.bytes.begin(), held.bytes.end()), kNarration);
  const std::string none = said([&] { jobs::blobs_at({})->open(id, true); });
  EXPECT_NE(none.find("no blob store"), std::string::npos) << none;
}

// C6-D8: a blob of the stated size whose bytes no longer hash to its id is refused, whether
// the package states its size or not.
TEST(BlobStage, ACorruptBlobOfTheRightSizeStopsTheBuild) {
  Store s;
  s.put(digest_of(kNarration), "vOice");  // same length, other bytes
  s.put(digest_of(kOther), "abd");
  et::Package p = with_blobs();
  ir::Diagnostics d;
  EXPECT_FALSE(jobs::build_package(p.wire(), d, {.threads = 0, .blob_root = s.root}));
  std::size_t mismatches = 0;
  for (const ir::Diagnostic& x : d.items()) {
    EXPECT_EQ(x.code->code, std::string_view("LOCK_BLOB_MISMATCH")) << x.message;
    EXPECT_NE(x.message.find("hashes to sha256:"), std::string::npos) << x.message;
    ++mismatches;
  }
  EXPECT_EQ(mismatches, 2u) << et::messages(d);
  // Restored, the same package builds.
  s.put(digest_of(kNarration), kNarration);
  s.put(digest_of(kOther), kOther);
  ir::Diagnostics ok;
  EXPECT_TRUE(jobs::build_package(p.wire(), ok, {.threads = 0, .blob_root = s.root})) << et::messages(ok);
}

// A text in an author's font names the file by its digest, and the typeset stage takes it from the
// store: what is wrong with it is said at the text's line, with the file's name.
TEST(BlobStage, ATextsFontFileComesFromTheStore) {
  std::string font;
  {
    std::ifstream in(PLD_TEST_FONTS "/Outfit-subset.ttf", std::ios::binary);
    font.assign(std::istreambuf_iterator<char>(in), {});
  }
  ASSERT_GT(font.size(), 1000u);
  const auto scene = [&](const Digest& digest) {
    et::Package p;
    S::TextT t;
    t.source = "AVA 01";
    t.style = std::make_unique<S::TextStyleT>();
    t.style->font_size = 1;
    t.style->weight = 400;
    t.style->font_family = "font-family: \"Mine.ttf\" sha256:" + palladion::curve::to_hex(digest) + " 0; line-height: 1.5";
    S::NodeKindUnion k;
    k.Set(std::move(t));
    p.add(std::move(k), 0, "Text");
    p.t().root = p.seq({p.frames(1)});
    name_blob(p, digest, 0, "font");
    return p;
  };
  const auto refused = [&](const Digest& digest, const std::filesystem::path& root, const char* code, const char* why) {
    ir::Diagnostics d;
    EXPECT_FALSE(jobs::build_package(scene(digest).wire(), d, {.threads = 0, .blob_root = root}));
    EXPECT_TRUE(d.contains(code)) << et::messages(d);
    EXPECT_NE(et::messages(d).find("Mine.ttf"), std::string::npos) << et::messages(d);
    EXPECT_NE(et::messages(d).find(why), std::string::npos) << et::messages(d);
  };
  Store s;
  const Digest id = digest_of(font);
  refused(id, s.root, "LOCK_BLOB_MISSING", "is not in the blob store");
  refused(id, {}, "LOCK_BLOB_MISSING", "no blob store");
  s.put(id, "other bytes");
  refused(id, s.root, "LOCK_BLOB_MISMATCH", "than its digest says");
  const std::string junk = "no font at all";
  s.put(digest_of(junk), junk);
  refused(digest_of(junk), s.root, "TYPESET_INVALID", "no TrueType or OpenType font");
  s.put(id, font);
  ir::Diagnostics ok;
  EXPECT_TRUE(jobs::build_package(scene(id).wire(), ok, {.threads = 0, .blob_root = s.root})) << et::messages(ok);
}

// C6-D8's memo of blob digests. The tests move the memo's clock on (an hour, unless they say)
// instead of waiting for the files they write to be a second old; moving it empties the memo,
// so each test starts with none. A miss a test expects needs a key that differs: another inode,
// or a change time the file system has stamped later (stamp_past).
struct OldFiles {
  explicit OldFiles(std::chrono::nanoseconds by = std::chrono::hours(1)) { jobs::detail::set_blob_clock_offset(by); }
  ~OldFiles() { jobs::detail::set_blob_clock_offset({}); }
};

// A package naming one blob of the narration's size, under the narration's id or `digest`.
et::Package with_narration(const Digest& digest = digest_of(kNarration)) {
  et::Package p;
  p.path(0, et::unit_square());
  p.t().root = p.seq({p.frames(1)});
  name_blob(p, digest, kNarration.size(), "narration");
  return p;
}

timespec mtime_of(const std::filesystem::path& path) {
  struct stat st {};
  EXPECT_EQ(::stat(path.c_str(), &st), 0);
#ifdef __APPLE__
  return st.st_mtimespec;
#else
  return st.st_mtim;
#endif
}

timespec ctime_of(const std::filesystem::path& path) {
  struct stat st {};
  EXPECT_EQ(::stat(path.c_str(), &st), 0);
#ifdef __APPLE__
  return st.st_ctimespec;
#else
  return st.st_ctim;
#endif
}

// Returns once the file system in `dir` stamps a change time later than `t`, by rewriting a
// scratch file there. Linux stamps files from a clock that moves once per timer tick, so a file
// changed, or created on a reused inode, in the tick a remembered key was taken in could keep
// that key. Fails the test if the clock has not moved in two seconds.
void stamp_past(const timespec& t, const std::filesystem::path& dir) {
  const auto scratch = dir / "tick";
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  for (;;) {
    std::ofstream(scratch, std::ios::binary | std::ios::trunc) << 't';
    const timespec now = ctime_of(scratch);
    if (now.tv_sec > t.tv_sec || (now.tv_sec == t.tv_sec && now.tv_nsec > t.tv_nsec)) break;
    if (std::chrono::steady_clock::now() > deadline) {
      ADD_FAILURE() << "the file system's clock did not move in two seconds";
      break;
    }
  }
  std::filesystem::remove(scratch);
}

// Builds `p` against the store; `hashed` is the blob files the build read.
bool build_counting(et::Package& p, const Store& s, ir::Diagnostics& d, std::uint64_t& hashed) {
  const std::uint64_t before = jobs::blob_hashes();
  const bool ok = jobs::build_package(p.wire(), d, {.threads = 0, .blob_root = s.root}).has_value();
  hashed = jobs::blob_hashes() - before;
  return ok;
}

TEST(BlobMemo, AnUnchangedOldBlobIsHashedOnce) {
  OldFiles old;
  Store s;
  s.put(digest_of(kNarration), kNarration);
  et::Package p = with_narration();
  for (const std::uint64_t expected : {1u, 0u}) {
    ir::Diagnostics d;
    std::uint64_t hashed = 0;
    EXPECT_TRUE(build_counting(p, s, d, hashed)) << et::messages(d);
    EXPECT_EQ(hashed, expected);
  }
}

// A blob used within a second of being written is not remembered (git's racy-clean rule). The
// clock is half a second on, so a margin of zero would remember the file; a pause of more than
// half a second between the write and the hash would make the file truly old and fail this.
TEST(BlobMemo, AYoungBlobIsHashedOnEveryBuild) {
  OldFiles half(std::chrono::milliseconds(500));
  Store s;
  s.put(digest_of(kNarration), kNarration);
  et::Package p = with_narration();
  for (int i = 0; i < 2; ++i) {
    ir::Diagnostics d;
    std::uint64_t hashed = 0;
    EXPECT_TRUE(build_counting(p, s, d, hashed)) << et::messages(d);
    EXPECT_EQ(hashed, 1u);
  }
}

// Other bytes of the same size at the path, by rename (another inode), written in place (a new
// modification and change time), or written in place with the modification time set back (the
// change time the only sign), are hashed again and refused.
TEST(BlobMemo, ABlobReplacedOrModifiedIsHashedAgainAndRefused) {
  OldFiles old;
  Store s;
  const auto path = jobs::blob_path(s.root, "sha256:" + palladion::curve::to_hex(digest_of(kNarration)));
  const std::vector<std::function<void()>> changes = {
      [&] {
        const auto tmp = s.root / "tmp" / "blob";
        std::filesystem::create_directories(tmp.parent_path());
        std::ofstream(tmp, std::ios::binary) << "vOice";
        std::filesystem::rename(tmp, path);
      },
      [&] {
        stamp_past(ctime_of(path), s.root);
        std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
        f.seekp(1);
        f << 'O';
      },
      [&] {
        stamp_past(ctime_of(path), s.root);
        const timespec was = mtime_of(path);
        {
          std::fstream f(path, std::ios::binary | std::ios::in | std::ios::out);
          f.seekp(1);
          f << 'O';
        }
        const timespec times[2] = {{0, UTIME_OMIT}, was};
        ASSERT_EQ(::utimensat(AT_FDCWD, path.c_str(), times, 0), 0);
        const timespec now = mtime_of(path);
        ASSERT_TRUE(now.tv_sec == was.tv_sec && now.tv_nsec == was.tv_nsec);
      },
  };
  for (const auto& change : changes) {
    if (std::filesystem::exists(path)) stamp_past(ctime_of(path), s.root);  // put writes in place
    s.put(digest_of(kNarration), kNarration);
    et::Package p = with_narration();
    std::uint64_t hashed = 0;
    for (int i = 0; i < 2; ++i) {
      ir::Diagnostics d;
      EXPECT_TRUE(build_counting(p, s, d, hashed)) << et::messages(d);
    }
    EXPECT_EQ(hashed, 0u);  // remembered
    change();
    ASSERT_EQ(std::filesystem::file_size(path), kNarration.size());
    ir::Diagnostics d;
    EXPECT_FALSE(build_counting(p, s, d, hashed));
    EXPECT_EQ(hashed, 1u);
    EXPECT_TRUE(d.contains("LOCK_BLOB_MISMATCH")) << et::messages(d);
    EXPECT_NE(et::messages(d).find("hashes to sha256:"), std::string::npos) << et::messages(d);
  }
}

// The memo holds a digest, not a verdict: a corrupt blob it remembers is refused on every
// build without being read, and the blob restored builds.
TEST(BlobMemo, ARememberedCorruptBlobIsRefusedWithoutBeingRead) {
  OldFiles old;
  Store s;
  s.put(digest_of(kNarration), "vOice");
  et::Package p = with_narration();
  for (const std::uint64_t expected : {1u, 0u}) {
    ir::Diagnostics d;
    std::uint64_t hashed = 0;
    EXPECT_FALSE(build_counting(p, s, d, hashed));
    EXPECT_EQ(hashed, expected);
    EXPECT_TRUE(d.contains("LOCK_BLOB_MISMATCH")) << et::messages(d);
    EXPECT_NE(et::messages(d).find("hashes to sha256:"), std::string::npos) << et::messages(d);
  }
  const auto path = jobs::blob_path(s.root, "sha256:" + palladion::curve::to_hex(digest_of(kNarration)));
  stamp_past(ctime_of(path), s.root);  // put writes in place
  s.put(digest_of(kNarration), kNarration);
  ir::Diagnostics d;
  std::uint64_t hashed = 0;
  EXPECT_TRUE(build_counting(p, s, d, hashed)) << et::messages(d);
  EXPECT_EQ(hashed, 1u);
}

// The remembered digest is compared with the id a package asks for, not taken as a verdict:
// one file under two ids (a hard link, made before it is remembered) is refused under the id
// that is not its digest, naming its digest, without being read again.
TEST(BlobMemo, ARememberedDigestIsComparedWithTheIdAsked) {
  OldFiles old;
  Store s;
  s.put(digest_of(kNarration), kNarration);
  const std::string narration_hex = palladion::curve::to_hex(digest_of(kNarration));
  const auto alias = jobs::blob_path(s.root, "sha256:" + palladion::curve::to_hex(digest_of(kOther)));
  std::filesystem::create_directories(alias.parent_path());
  std::filesystem::create_hard_link(jobs::blob_path(s.root, "sha256:" + narration_hex), alias);
  et::Package p = with_narration();
  ir::Diagnostics d;
  std::uint64_t hashed = 0;
  EXPECT_TRUE(build_counting(p, s, d, hashed)) << et::messages(d);
  EXPECT_EQ(hashed, 1u);
  et::Package q = with_narration(digest_of(kOther));
  ir::Diagnostics dq;
  EXPECT_FALSE(build_counting(q, s, dq, hashed));
  EXPECT_EQ(hashed, 0u);
  EXPECT_TRUE(dq.contains("LOCK_BLOB_MISMATCH")) << et::messages(dq);
  EXPECT_NE(et::messages(dq).find("hashes to sha256:" + narration_hex), std::string::npos) << et::messages(dq);
}

// A store removed and made again under one clock: the second store's file, of the same size
// and other bytes, is read as itself whatever inode it is given (Linux reuses a freed inode).
TEST(BlobMemo, AFileInAStoreMadeAgainIsReadAsItself) {
  OldFiles old;
  timespec remembered{};
  {
    Store s;
    s.put(digest_of(kNarration), kNarration);
    et::Package p = with_narration();
    ir::Diagnostics d;
    std::uint64_t hashed = 0;
    EXPECT_TRUE(build_counting(p, s, d, hashed)) << et::messages(d);
    remembered = ctime_of(jobs::blob_path(s.root, "sha256:" + palladion::curve::to_hex(digest_of(kNarration))));
  }
  stamp_past(remembered, std::filesystem::temp_directory_path());
  Store s;
  s.put(digest_of(kNarration), "vOice");
  et::Package p = with_narration();
  ir::Diagnostics d;
  std::uint64_t hashed = 0;
  EXPECT_FALSE(build_counting(p, s, d, hashed));
  EXPECT_EQ(hashed, 1u);
  EXPECT_TRUE(d.contains("LOCK_BLOB_MISMATCH")) << et::messages(d);
}

}  // namespace
