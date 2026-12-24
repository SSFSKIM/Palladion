// The typeset stage's two seams for the layout stage (src/typeset_call.h): a node's request as
// the stage composes it, and a set content written as the stage writes a result. Both are held
// to the stage itself: the stage's own contents written back through rewrite_typeset_result
// give the stage's package byte for byte.
#include <gtest/gtest.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <deque>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include "palladion/daemon/core/item_outline.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/ir/container.h"
#include "palladion_typeset.h"
#include "scene_build.h"
#include "typeset_call.h"

namespace jobs = palladion::daemon::jobs;
namespace detail = palladion::daemon::jobs::detail;
namespace et = palladion::eval::test;
namespace ir = palladion::ir;
namespace S = palladion::schema;

namespace {

std::uint32_t text(et::Package& p, bool math, std::string source, double size, std::string font = "",
                   std::uint32_t weight = 400, bool italic = false, bool tex = false) {
  S::TextStyleT style;
  style.font_size = size;
  style.font_family = std::move(font);
  style.weight = weight;
  style.italic = italic;
  S::NodeKindUnion k;
  if (math) {
    S::EquationT e;
    e.source = std::move(source);
    e.style = std::make_unique<S::TextStyleT>(style);
    e.engine = tex ? S::TexEngine::Tex : S::TexEngine::Typst;
    k.Set(std::move(e));
  } else {
    S::TextT t;
    t.source = std::move(source);
    t.style = std::make_unique<S::TextStyleT>(style);
    k.Set(std::move(t));
  }
  const std::uint32_t n = p.add(std::move(k), 0, math ? "MathTex" : "Text");
  p.base(n, S::PropertyId::FillColor, et::constant({0.9, 0.8, 0.2}));
  p.base(n, S::PropertyId::FillOpacity, et::constant({1}));
  p.base(n, S::PropertyId::StrokeWidth, et::constant({0}));
  return n;
}

void glyphs_of(et::Package& p, std::uint32_t parent, const std::string& source) {
  PldTsRequest q{};
  q.kind = PLD_TS_MATH;
  q.source = {source.data(), source.size()};
  PldTsResults* r = nullptr;
  ASSERT_EQ(pld_typeset_batch(&q, 1, &r), PLD_TS_OK);
  const PldTsContent& c = r->results[0].content;
  std::vector<std::array<std::uint32_t, 2>> ranges;
  for (std::size_t i = 0; i < c.item_count; ++i) ranges.push_back({c.items[i].source_start, c.items[i].source_end});
  pld_typeset_free(r);
  for (const palladion::eval::GlyphKey& key : palladion::eval::item_keys(ranges)) {
    S::GlyphT g;
    g.source_start = key.start;
    g.source_end = key.end;
    g.ordinal = key.ordinal;
    S::NodeKindUnion k;
    k.Set(std::move(g));
    const std::uint32_t n = p.add(std::move(k), parent, "Glyph");
    p.pkg->composition->nodes[n]->key =
        "g" + std::to_string(key.start) + "_" + std::to_string(key.end) + "_" + std::to_string(key.ordinal);
    p.base(n, S::PropertyId::FillColor, et::constant({0.9, 0.8, 0.2}));
    p.base(n, S::PropertyId::FillOpacity, et::constant({1}));
    p.base(n, S::PropertyId::StrokeWidth, et::constant({0}));
  }
}

const std::string kItems = "x + \\frac{x}{b}";

// An equation, a styled text, and an equation that declares a Glyph per item (written by items).
et::Package scene() {
  et::Package p;
  text(p, true, "e^{i\\pi} + 1 = 0", 0.4);
  text(p, false, "A composed label", 0.3, "Palladion Text", 700, true);
  const std::uint32_t eq = text(p, true, kItems, 0.5);
  glyphs_of(p, eq, kItems);
  p.t().root = p.seq({p.frames(2)});
  return p;
}

// build_package's stages, with `after_typeset` run between the typeset and glyph stages.
std::optional<ir::BuiltPackage> build(et::Package& p, ir::Diagnostics& d,
                                      const std::function<bool(ir::PackageBuild&)>& after_typeset = {}) {
  const std::vector<std::uint8_t> wire = p.wire();
  std::optional<ir::PackageBuild> b = ir::PackageBuild::from_wire(wire, d);
  if (!b || !ir::validate_stage(*b, d) || !jobs::typeset_stage(*b, d)) return std::nullopt;
  if (after_typeset && !after_typeset(*b)) return std::nullopt;
  if (!jobs::glyph_stage(*b, d) || !ir::solve_stage(*b, d) || !ir::resolve_stage(*b, d) ||
      !jobs::layout_stage(*b, d) || !ir::bake_stage(*b, d, 1) || !ir::entity_stage(*b, d))
    return std::nullopt;
  return b->finish(d);
}

std::uint32_t node_count(ir::PackageBuild& b) { return b.view().composition()->nodes()->size(); }

}  // namespace

TEST(TypesetCall, AnAskIsTheStagesRequestAndReadsOnlyTheNode) {
  et::Package p = scene();
  text(p, true, "x", 0.5, "", 400, false, true);  // external TeX: the stage refuses it, so no ask
  text(p, false, "nothing", 0);                    // no size: likewise
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = p.wire();
  std::optional<ir::PackageBuild> b = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(b && ir::validate_stage(*b, d)) << et::messages(d);
  const std::uint64_t calls = jobs::typeset_calls();
  const std::size_t diagnostics = d.items().size();
  const S::ScenePackage& pkg = b->view();

  EXPECT_FALSE(detail::typeset_ask(pkg, 0)) << "the root is not a text";
  auto eq = detail::typeset_ask(pkg, 1);
  ASSERT_TRUE(eq);
  EXPECT_EQ(eq->request.kind, PLD_TS_MATH);
  EXPECT_EQ(std::string(eq->request.source.ptr, eq->request.source.len), "e^{i\\pi} + 1 = 0");
  EXPECT_EQ(eq->request.font.len, 0u) << "an equation names no face";
  EXPECT_EQ(eq->request.wrap_width, 0.f);
  EXPECT_EQ(eq->size, 0.4);
  auto tx = detail::typeset_ask(pkg, 2);
  ASSERT_TRUE(tx);
  EXPECT_EQ(tx->request.kind, PLD_TS_TEXT);
  EXPECT_EQ(tx->request.flags, PLD_TS_TEXT_ITALIC);
  EXPECT_EQ(std::string(tx->request.font.ptr, tx->request.font.len), "Palladion Text");
  EXPECT_EQ(tx->request.weight, 700u);
  EXPECT_EQ(tx->size, 0.3);
  const std::uint32_t n = node_count(*b);
  EXPECT_FALSE(detail::typeset_ask(pkg, n - 2)) << "external TeX";
  EXPECT_FALSE(detail::typeset_ask(pkg, n - 1)) << "a size of 0";
  EXPECT_FALSE(detail::typeset_ask(pkg, n)) << "no such node";
  EXPECT_EQ(jobs::typeset_calls(), calls) << "no library call";
  EXPECT_EQ(d.items().size(), diagnostics) << "no diagnostic";

  // A copy points into its own strings, whatever happens to the original.
  std::vector<detail::TypesetAsk> held;
  for (int i = 0; i < 8; ++i) held.push_back(*tx);  // reallocations copy
  tx.reset();
  for (const auto& a : held) {
    EXPECT_EQ(a.request.source.ptr, a.source.data());
    EXPECT_EQ(a.request.font.ptr, a.font.data());
  }
}

TEST(TypesetCall, AParagraphsAskCarriesItsEnvironmentAndMarkersIntoEveryCopy) {
  et::Package p = scene();
  const std::uint32_t n = text(p, true, "fi", 0.5);
  auto& e = *p.pkg->composition->nodes[n]->kind.AsEquation();
  e.mode = S::EquationMode::TexParagraph;
  e.environment = "center";
  e.markers = {1};
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = p.wire();
  std::optional<ir::PackageBuild> b = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(b && ir::validate_stage(*b, d)) << et::messages(d);
  auto ask = detail::typeset_ask(b->view(), n);
  ASSERT_TRUE(ask);
  EXPECT_EQ(ask->request.kind, PLD_TS_TEX);
  EXPECT_EQ(ask->request.font.len, 0u) << "a paragraph names no face";
  std::vector<detail::TypesetAsk> held;
  for (int i = 0; i < 8; ++i) held.push_back(*ask);
  ask.reset();
  for (const auto& a : held) {
    EXPECT_EQ(a.request.environment.ptr, a.environment.data());
    EXPECT_EQ(std::string(a.request.environment.ptr, a.request.environment.len), "center");
    ASSERT_EQ(a.request.marker_count, 1u);
    EXPECT_EQ(a.request.markers, a.markers.data());
    EXPECT_EQ(a.request.markers[0], 1u);
  }
}

// Every text the stage set, rewritten from the stage's own contents: one at a time, or in one batch.
void the_stages_own_content_written_back(bool batch) {
  et::Package p = scene();
  ir::Diagnostics d;
  const auto stage = build(p, d);
  ASSERT_TRUE(stage) << et::messages(d);

  std::uint64_t calls = 0;
  const auto rewritten = build(p, d, [&](ir::PackageBuild& b) {
    std::deque<detail::TypesetAsk> asks;
    std::vector<std::uint32_t> nodes;
    std::vector<PldTsRequest> requests;
    for (std::uint32_t i = 0; i < node_count(b); ++i)
      if (auto a = detail::typeset_ask(b.view(), i)) {
        asks.push_back(*a);
        nodes.push_back(i);
      }
    for (const auto& a : asks) requests.push_back(a.request);
    detail::Arena arena;
    if (detail::typeset(requests.data(), requests.size(), &arena.r) != PLD_TS_OK) return false;
    const std::uint64_t set = jobs::typeset_calls();
    if (batch) {
      std::vector<detail::TypesetRewrite> all;
      for (std::size_t k = 0; k < nodes.size(); ++k)
        all.push_back({nodes[k], arena.r, &arena.r->results[k].content, asks[k].size});
      if (!detail::rewrite_typeset_results(b, all, d)) return false;
    } else {
      for (std::size_t k = 0; k < nodes.size(); ++k)
        if (!detail::rewrite_typeset_result(b, nodes[k], *arena.r, arena.r->results[k].content, asks[k].size, d))
          return false;
    }
    calls = jobs::typeset_calls() - set;
    return true;
  });
  ASSERT_TRUE(rewritten) << et::messages(d);
  EXPECT_EQ(calls, 0u) << "rewriting makes no library call";
  EXPECT_EQ(stage->file, rewritten->file) << "a rewritten result differs from the stage's";
}

TEST(TypesetCall, TheStagesOwnContentWrittenBackGivesTheStagesPackage) { the_stages_own_content_written_back(false); }

TEST(TypesetCall, TheStagesOwnContentWrittenBackInOneBatchGivesTheStagesPackage) {
  the_stages_own_content_written_back(true);
}

TEST(TypesetCall, ARewriteReplacesOnlyItsNodeAndRefusesWhatTheStageRefuses) {
  et::Package p = scene();
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = p.wire();
  std::optional<ir::PackageBuild> b = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(b && ir::validate_stage(*b, d) && jobs::typeset_stage(*b, d)) << et::messages(d);
  auto results = [&] {
    std::vector<std::vector<std::uint8_t>> out;
    for (const S::TypesetResult* r : *b->view().baked()->typeset()) {
      flatbuffers::FlatBufferBuilder fbb;
      std::unique_ptr<S::TypesetResultT> t(r->UnPack());
      fbb.Finish(S::TypesetResult::Pack(fbb, t.get()));
      out.emplace_back(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
    }
    return out;
  };
  const auto before = results();
  ASSERT_EQ(before.size(), 3u);

  // The equation at twice its units: its result alone changes, and stays one result.
  const auto ask = detail::typeset_ask(b->view(), 1);
  ASSERT_TRUE(ask);
  detail::Arena arena;
  ASSERT_EQ(detail::typeset(&ask->request, 1, &arena.r), PLD_TS_OK);
  const double width = b->view().baked()->typeset()->Get(0)->width();
  ASSERT_TRUE(detail::rewrite_typeset_result(*b, 1, *arena.r, arena.r->results[0].content, 2 * ask->size, d));
  const auto after = results();
  ASSERT_EQ(after.size(), 3u) << "one result per node";
  EXPECT_NE(after[0], before[0]);
  EXPECT_DOUBLE_EQ(b->view().baked()->typeset()->Get(0)->width(), 2 * width);
  EXPECT_EQ(after[1], before[1]);
  EXPECT_EQ(after[2], before[2]);

  // Refused as the stage refuses, naming the node: an item naming no outline, both where the
  // node is written by items and where it has no Glyph children (its outlines alone); and a node
  // the stage set no text for. A refusal adds no resource and changes no result.
  const std::size_t resources = b->resource_count();
  auto out_of_range = [](const PldTsResults& r, std::vector<PldTsItem>& items) {
    PldTsContent bad = r.results[0].content;
    items.assign(bad.items, bad.items + bad.item_count);
    items.back().outline = std::uint32_t(r.outline_count);  // the earlier items are good
    bad.items = items.data();
    return bad;
  };
  const std::uint32_t items_node = 3;
  const auto ia = detail::typeset_ask(b->view(), items_node);
  ASSERT_TRUE(ia);
  detail::Arena ib;
  ASSERT_EQ(detail::typeset(&ia->request, 1, &ib.r), PLD_TS_OK);
  std::vector<PldTsItem> items;
  ASSERT_GT(ib.r->results[0].content.item_count, 1u);
  ir::Diagnostics refused;
  EXPECT_FALSE(detail::rewrite_typeset_result(*b, items_node, *ib.r, out_of_range(*ib.r, items), ia->size, refused));
  ASSERT_EQ(refused.items().size(), 1u);
  EXPECT_NE(et::messages(refused).find("node " + std::to_string(items_node)), std::string::npos)
      << et::messages(refused);
  EXPECT_EQ(b->resource_count(), resources) << "a refused rewrite added a resource";

  ASSERT_GT(arena.r->results[0].content.item_count, 1u);
  ir::Diagnostics plain;
  EXPECT_FALSE(detail::rewrite_typeset_result(*b, 1, *arena.r, out_of_range(*arena.r, items), ask->size, plain));
  ASSERT_EQ(plain.items().size(), 1u) << "a node without Glyph children skipped the item";
  EXPECT_NE(et::messages(plain).find("TYPESET_INTERNAL"), std::string::npos) << et::messages(plain);
  EXPECT_NE(et::messages(plain).find("node 1"), std::string::npos) << et::messages(plain);
  EXPECT_EQ(b->resource_count(), resources) << "a refused rewrite added a resource";

  ir::Diagnostics none;
  EXPECT_FALSE(detail::rewrite_typeset_result(*b, 0, *ib.r, ib.r->results[0].content, 1, none));
  EXPECT_EQ(none.items().size(), 1u);
  EXPECT_EQ(b->resource_count(), resources);
  EXPECT_EQ(results(), after) << "a refused rewrite changes nothing";

  // A batch is refused whole: a node named twice, and a good rewrite followed by a refused one.
  const detail::TypesetRewrite good{1, arena.r, &arena.r->results[0].content, ask->size};
  const PldTsContent bad = out_of_range(*ib.r, items);
  ir::Diagnostics twice;
  const std::vector<detail::TypesetRewrite> doubled{good, good};
  EXPECT_FALSE(detail::rewrite_typeset_results(*b, doubled, twice));
  EXPECT_NE(et::messages(twice).find("twice"), std::string::npos) << et::messages(twice);
  EXPECT_EQ(results(), after) << "a refused batch changes no result";
  ir::Diagnostics late;
  const auto ink = b->glyph_ink;
  const std::vector<detail::TypesetRewrite> then_bad{
      {items_node, ib.r, &ib.r->results[0].content, 2 * ia->size}, {1, ib.r, &bad, ia->size}};
  EXPECT_FALSE(detail::rewrite_typeset_results(*b, then_bad, late));
  EXPECT_NE(et::messages(late).find("node 1"), std::string::npos) << et::messages(late);
  EXPECT_EQ(b->glyph_ink, ink) << "a refused batch leaves layout measuring the original setting";
  EXPECT_EQ(results(), after) << "a refused batch changes no result";
}

TEST(TypesetCall, ABatchWritesEachTextFromItsOwnArena) {
  // Two equations with Glyph children, each set in its own arena at twice its units: the same
  // outline index names different glyphs in the two arenas, and each item names its own.
  et::Package p;
  const std::string other = "y - q";
  const std::uint32_t first = text(p, true, kItems, 0.5);
  glyphs_of(p, first, kItems);
  const std::uint32_t second = text(p, true, other, 0.4);
  glyphs_of(p, second, other);
  p.t().root = p.seq({p.frames(2)});
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = p.wire();
  std::optional<ir::PackageBuild> b = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(b && ir::validate_stage(*b, d) && jobs::typeset_stage(*b, d)) << et::messages(d);

  const std::array<std::uint32_t, 2> nodes{first, second};
  std::array<detail::Arena, 2> arenas;
  std::vector<detail::TypesetRewrite> batch;
  std::array<double, 2> widths{};
  for (std::size_t k = 0; k < 2; ++k) {
    const auto ask = detail::typeset_ask(b->view(), nodes[k]);
    ASSERT_TRUE(ask);
    ASSERT_EQ(detail::typeset(&ask->request, 1, &arenas[k].r), PLD_TS_OK);
    widths[k] = 2 * ask->size * double(arenas[k].r->results[0].content.width);
    batch.push_back({nodes[k], arenas[k].r, &arenas[k].r->results[0].content, 2 * ask->size});
  }
  ASSERT_TRUE(detail::rewrite_typeset_results(*b, batch, d)) << et::messages(d);

  const auto* results = b->view().baked()->typeset();
  for (std::size_t k = 0; k < 2; ++k) {
    const S::TypesetResult* r = nullptr;
    for (const S::TypesetResult* x : *results)
      if (x->node() == nodes[k]) r = x;
    ASSERT_NE(r, nullptr);
    EXPECT_DOUBLE_EQ(r->width(), widths[k]) << "node " << nodes[k] << " was not rewritten";
    const PldTsContent& c = arenas[k].r->results[0].content;
    ASSERT_EQ(r->items()->size(), c.item_count);
    for (std::size_t i = 0; i < c.item_count; ++i) {
      const auto bytes = b->resource(r->items()->Get(i)->outline().index());
      EXPECT_EQ(std::vector<std::uint8_t>(bytes.begin(), bytes.end()),
                palladion::daemon::item_outline(*arenas[k].r, c.items[i]))
          << "node " << nodes[k] << " item " << i << " names another arena's outline";
    }
  }
}

// A library that ends only once the report is made, and says what it is setting: the node is named
// with its source, and the stage goes no further, though the call has returned after all.
std::atomic<bool> g_release{false};
std::int32_t held(const PldTsRequest* requests, std::size_t count, PldTsResults** out) {
  while (!g_release) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  return pld_typeset_batch(requests, count, out);
}
std::size_t the_second(const PldTsRequest*, std::uint32_t* indices, std::size_t cap) {
  if (cap) indices[0] = 1;
  return 1;
}
// One whose requests wait for the library's threads for four times the limit, and are then set.
std::atomic<int> g_waits{0};
std::int32_t held_a_while(const PldTsRequest* requests, std::size_t count, PldTsResults** out) {
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  return pld_typeset_batch(requests, count, out);
}
std::size_t none(const PldTsRequest*, std::uint32_t*, std::size_t) {
  ++g_waits;
  return 0;
}

TEST(TypesetCall, ACallThatDoesNotEndIsReportedByWhatItIsSettingAndItsStageStops) {
  ::setenv("PALLADION_TYPESET_LIMIT", "0.05", 1);
  g_release = false;
  detail::set_typeset_call(&held, &the_second);
  et::Package p;
  text(p, true, "a", 1), text(p, true, "x^2", 1), text(p, true, "b", 1);
  ir::Diagnostics d;
  std::optional<ir::PackageBuild> build = ir::PackageBuild::from_wire(p.wire(), d);
  ASSERT_TRUE(build);
  std::string said;
  const std::function<void(std::string)> report = [&](std::string why) {
    said = std::move(why);
    g_release = true;  // in the daemon the process ends here
  };
  {
    const detail::HangReport hang(&report);
    EXPECT_THROW(jobs::typeset_stage(*build, d), std::runtime_error);
  }
  EXPECT_NE(said.find("did not end within 0.05 s"), std::string::npos) << said;
  EXPECT_NE(said.find("x^2"), std::string::npos) << said;
  EXPECT_EQ(said.find(";"), std::string::npos) << "only the one it is setting: " << said;

  // The wait for the library's threads, which other calls keep, is not the call's.
  detail::set_typeset_call(&held_a_while, &none);
  said.clear();
  std::optional<ir::PackageBuild> waiting = ir::PackageBuild::from_wire(p.wire(), d);
  {
    const detail::HangReport hang(&report);
    EXPECT_TRUE(jobs::typeset_stage(*waiting, d));
  }
  EXPECT_EQ(said, "");
  EXPECT_GT(g_waits, 0);

  // One that ends in time is reported by nobody.
  detail::set_typeset_call(nullptr);
  said.clear();
  std::optional<ir::PackageBuild> again = ir::PackageBuild::from_wire(p.wire(), d);
  ::unsetenv("PALLADION_TYPESET_LIMIT");
  {
    const detail::HangReport hang(&report);
    EXPECT_TRUE(jobs::typeset_stage(*again, d));
  }
  EXPECT_EQ(said, "");
}
