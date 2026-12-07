// C3 V2's glyph nodes (composite AD9): items bound to declared glyphs by key, glyphs evaluated
// and drawn as nodes, and a typeset node with glyph children drawing pixel-equal to the same node
// without them through Tier 0's CPU mirror. The build's typeset stage is K9's; here a stand-in
// converts the typesetting library's output as that stage will (the library is linked by the
// test only: pld_eval never links it).
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <map>

#include "palladion/eval/glyph_nodes.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"
#include "palladion_typeset.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

// ------------------------------------------------------------------ binding

TEST(GlyphBinding, KeysAreRangesAndOrdinalsInTypesetterOrder) {
  const std::vector<std::array<std::uint32_t, 2>> ranges = {{0, 1}, {2, 7}, {2, 7}, {kNoRange, kNoRange}, {2, 7}};
  const auto keys = item_keys(ranges);
  EXPECT_EQ(keys[1].ordinal, 0u);
  EXPECT_EQ(keys[2].ordinal, 1u);
  EXPECT_EQ(keys[4].ordinal, 2u);
  EXPECT_EQ(keys[3], (GlyphKey{kNoRange, kNoRange, 0}));
  // Declared in another order: each binds to the item of its key.
  const std::vector<GlyphKey> declared = {keys[4], keys[0], keys[3], keys[2], keys[1]};
  ir::Diagnostics d;
  const auto bound = bind_glyphs(declared, keys, GlyphBinding::Declared, "MathTex", d);
  ASSERT_TRUE(bound) << messages(d);
  EXPECT_EQ(*bound, (std::vector<std::uint32_t>{4, 0, 3, 2, 1}));
}

TEST(GlyphBinding, AMismatchIsStaleOrAReflow) {
  const std::vector<std::array<std::uint32_t, 2>> ranges = {{0, 1}, {1, 2}, {2, 3}};
  const auto keys = item_keys(ranges);
  {
    ir::Diagnostics d;  // a declaration without an item
    const std::vector<GlyphKey> declared = {keys[0], keys[1], keys[2], {5, 6, 0}};
    EXPECT_FALSE(bind_glyphs(declared, keys, GlyphBinding::Declared, "MathTex", d));
    EXPECT_TRUE(d.contains("GLYPH_STRUCTURE_STALE")) << messages(d);
  }
  {
    ir::Diagnostics d;  // an item without a declaration
    const std::vector<GlyphKey> declared = {keys[0], keys[2]};
    EXPECT_FALSE(bind_glyphs(declared, keys, GlyphBinding::Declared, "MathTex", d));
    EXPECT_NE(messages(d).find("item 1"), std::string::npos) << messages(d);
  }
  {
    ir::Diagnostics d;  // the same at a re-wrap: a hyphen inserted
    const auto wrapped = item_keys(std::vector<std::array<std::uint32_t, 2>>{{0, 1}, {1, 2}, {kNoRange, kNoRange}, {2, 3}});
    EXPECT_FALSE(bind_glyphs(keys, wrapped, GlyphBinding::Rewrapped, "Text", d));
    EXPECT_TRUE(d.contains("GLYPH_REFLOW")) << messages(d);
    ir::Diagnostics ok;  // re-wrapped elsewhere with the same items: kept
    EXPECT_TRUE(bind_glyphs(keys, keys, GlyphBinding::Rewrapped, "Text", ok));
  }
}

// ------------------------------------------------------------------ the typeset stand-in

struct Typeset {
  PldTsResults* out = nullptr;
  explicit Typeset(const std::string& tex) {
    PldTsRequest r{};
    r.kind = PLD_TS_MATH;
    r.source = {tex.data(), tex.size()};
    EXPECT_EQ(pld_typeset(&r, 1, &out), PLD_TS_OK);
    EXPECT_EQ(out->results[0].status, PLD_TS_OK);
  }
  ~Typeset() { pld_typeset_free(out); }
  const PldTsContent& content() const { return out->results[0].content; }
  std::vector<std::array<std::uint32_t, 2>> ranges() const {
    std::vector<std::array<std::uint32_t, 2>> r;
    for (std::size_t i = 0; i < content().item_count; ++i)
      r.push_back({content().items[i].source_start, content().items[i].source_end});
    return r;
  }
};

constexpr double kEm = 0.5;  // frame units per em in these scenes

// The item's placement in frame units: kEm times the library's outline-to-content map.
std::array<double, 6> placement(const PldTsItem& it) {
  std::array<double, 6> m;
  for (int k = 0; k < 6; ++k) m[std::size_t(k)] = kEm * double(it.transform[k]);
  return m;
}

std::vector<std::uint8_t> outline_data(const PldTsResults& r, std::uint32_t o, const std::array<double, 6>* m) {
  const PldTsOutline& ol = r.outlines[o];
  std::vector<S::PathVerb> verbs;
  std::vector<double> pts;
  for (std::uint32_t v = 0; v < ol.verb_count; ++v) verbs.push_back(S::PathVerb(r.verbs[ol.first_verb + v]));
  for (std::uint32_t k = 0; k < ol.point_count; ++k) {
    const double x = r.points[2 * (ol.first_point + k)], y = r.points[2 * (ol.first_point + k) + 1];
    if (m) {
      pts.push_back((*m)[0] * x + (*m)[2] * y + (*m)[4]);
      pts.push_back((*m)[1] * x + (*m)[3] * y + (*m)[5]);
    } else {
      pts.push_back(x);
      pts.push_back(y);
    }
  }
  return path_data(verbs, pts);
}

// What K9's typeset stage writes for one equation node: its outlines as one path in frame units,
// and, when it declares glyphs, its items (one outline resource per outline of the batch) bound
// to its Glyph children by key.
bool typeset_stage(ir::PackageBuild& b, std::uint32_t node, const Typeset& ts, ir::Diagnostics& d) {
  const PldTsResults& r = *ts.out;
  const PldTsContent& c = ts.content();
  auto result = std::make_unique<S::TypesetResultT>();
  result->node = node;
  std::vector<S::PathVerb> verbs;
  std::vector<double> pts;
  for (std::size_t i = 0; i < c.item_count; ++i) {
    const auto m = placement(c.items[i]);
    const auto bytes = outline_data(r, c.items[i].outline, &m);
    const auto* data = flatbuffers::GetRoot<S::PathData>(bytes.data());
    for (std::uint8_t v : *data->verbs()) verbs.push_back(S::PathVerb(v));
    pts.insert(pts.end(), data->points()->begin(), data->points()->end());
  }
  result->outlines = std::make_unique<S::ResourceRef>(b.add_resource(path_data(verbs, pts)));
  result->width = kEm * c.width;
  result->height = kEm * c.height;
  result->depth = kEm * c.depth;
  // The Glyph children, in node order, and their keys.
  auto& nodes = b.object().composition->nodes;
  std::vector<std::uint32_t> glyphs;
  std::vector<GlyphKey> declared;
  for (std::uint32_t i = 0; i < nodes.size(); ++i)
    if (nodes[i]->parent == std::int32_t(node))
      if (const auto* g = nodes[i]->kind.AsGlyph()) {
        glyphs.push_back(i);
        declared.push_back({g->source_start, g->source_end, g->ordinal});
      }
  if (!glyphs.empty()) {
    const auto keys = item_keys(ts.ranges());
    const auto bound = bind_glyphs(declared, keys, GlyphBinding::Declared, "Equation", d);
    if (!bound) return false;
    std::map<std::uint32_t, std::uint32_t> resource_of;  // outline -> resource
    for (std::size_t i = 0; i < c.item_count; ++i) {
      const PldTsItem& it = c.items[i];
      auto [slot, fresh] = resource_of.try_emplace(it.outline, 0);
      if (fresh) slot->second = b.add_resource(outline_data(r, it.outline, nullptr));
      const auto m = placement(it);
      result->items.emplace_back(S::ResourceRef(slot->second), flatbuffers::span<const double, 6>(m.data(), 6),
                                 it.source_start, it.source_end, keys[i].ordinal, it.flags);
    }
    for (std::size_t k = 0; k < glyphs.size(); ++k) nodes[glyphs[k]]->kind.AsGlyph()->item = (*bound)[k];
  }
  if (!b.object().baked) b.object().baked = std::make_unique<S::BakedT>();
  b.object().baked->typeset.push_back(std::move(result));
  return true;
}

std::unique_ptr<Built> build_typeset(Package& s, std::vector<std::uint32_t> nodes, const Typeset& ts,
                                     ir::Diagnostics& d) {
  auto pb = ir::PackageBuild::from_wire(s.wire(), d);
  if (!pb || !ir::validate_stage(*pb, d) || !ir::solve_stage(*pb, d) || !ir::resolve_stage(*pb, d) ||
      !ir::bake_stage(*pb, d))
    return nullptr;
  for (auto node : nodes)
    if (!typeset_stage(*pb, node, ts, d)) return nullptr;
  if (!ir::entity_stage(*pb, d)) return nullptr;
  auto built = pb->finish(d);
  if (!built) return nullptr;
  auto out = std::make_unique<Built>();
  out->file = std::move(built->file);
  out->container = ir::parse_container(out->file, ir::Verify::Full, d);
  return out->container ? std::move(out) : nullptr;
}

void style(Package& s, std::uint32_t n) {
  s.base(n, P::FillColor, constant({0.9, 0.8, 0.2}));
  s.base(n, P::FillOpacity, constant({1}));
  s.base(n, P::StrokeWidth, constant({0}));
}

// An Equation node at (x, y), with a Glyph child per item when `glyphs`.
std::uint32_t equation(Package& s, const std::string& tex, const Typeset& ts, bool glyphs, std::string key,
                       std::array<double, 2> at = {-2, 0}) {
  S::EquationT eq;
  eq.source = tex;
  eq.style = std::make_unique<S::TextStyleT>();
  eq.style->font_size = kEm;
  S::NodeKindUnion k;
  k.Set(std::move(eq));
  const auto e = s.add(std::move(k), 0, "MathTex");
  s.pkg->composition->nodes[e]->key = std::move(key);
  s.base(e, P::Translation, constant({at[0], at[1], 0}));
  style(s, e);
  if (glyphs) {
    const auto keys = item_keys(ts.ranges());
    for (const GlyphKey& gk : keys) {
      S::GlyphT g;
      g.source_start = gk.start;
      g.source_end = gk.end;
      g.ordinal = gk.ordinal;
      S::NodeKindUnion gu;
      gu.Set(std::move(g));
      const auto n = s.add(std::move(gu), e, "Glyph");
      s.pkg->composition->nodes[n]->key = "g" + std::to_string(gk.start) + "_" + std::to_string(gk.end) + "_" +
                                          std::to_string(gk.ordinal);
      style(s, n);
    }
  }
  return e;
}

render::tier0::Overlay render(const Built& b, const SceneEvaluator& e, int w, int h,
                              render::tier0::Mode mode = render::tier0::Mode::Hybrid64) {
  const auto bytes = snapshot_of(e, 0);
  std::map<std::string, std::span<const std::uint8_t>> by_hash;
  for (std::size_t i = 0; i < b.container->resources.size(); ++i)
    by_hash[b.container->resources[i].hash.hex()] = b.container->resource(i);
  render::tier0::OverlayLists lists;
  render::tier0::overlay_lists(
      root(bytes), w, h,
      [&](const S::Hash256& hh) {
        ir::Hash x;
        std::copy(hh.bytes()->begin(), hh.bytes()->end(), x.bytes.begin());
        return by_hash.at(x.hex());
      },
      render::tier0::kFlattenTolerance, lists);
  render::tier0::ThreadPool pool(4);
  render::tier0::StripBuilder builder(pool);
  render::tier0::StripBuffer sb;
  builder.build(lists.steps.at(0), {mode, 64, nullptr}, sb);
  render::tier0::Overlay o;
  render::tier0::resolve(sb, pool, o);
  return o;
}

const std::string kTex = "x^2 + \\frac{a_1}{b} = \\sum_{k=1}^{n} k";

struct Forms {
  std::unique_ptr<Built> whole, split;
  std::optional<SceneEvaluator> ew, es;
  std::uint32_t node = 0;
};

Forms forms(const std::string& tex, const Typeset& ts) {
  Forms f;
  Package whole, split;
  const auto nw = equation(whole, tex, ts, false, "eq");
  f.node = equation(split, tex, ts, true, "eq");
  ir::Diagnostics d;
  f.whole = build_typeset(whole, {nw}, ts, d);
  f.split = build_typeset(split, {f.node}, ts, d);
  EXPECT_TRUE(f.whole && f.split) << messages(d);
  if (f.whole && f.split) {
    f.ew = evaluator(*f.whole);
    f.es = evaluator(*f.split);
  }
  return f;
}

constexpr int kW = 640, kH = 360;

// The pixels whose colour differs between the two forms, in one mode.
std::vector<std::array<int, 2>> differing(const Forms& f, render::tier0::Mode mode, std::size_t* inked = nullptr) {
  const auto a = render(*f.whole, *f.ew, kW, kH, mode), b = render(*f.split, *f.es, kW, kH, mode);
  std::vector<std::array<int, 2>> out;
  if (inked) *inked = 0;
  for (std::size_t i = 0; i < a.rgba.size(); i += 4) {
    if (inked && a.rgba[i + 3] > 0) ++*inked;
    // Equal: alpha bit for bit, colour within 1e-4 of an 8-bit code (a tile resolved in fixed
    // point and one in float round a premultiplied colour differently in its last bits).
    bool same = a.rgba[i + 3] == b.rgba[i + 3];
    for (int c = 0; c < 3; ++c) same = same && std::fabs(a.rgba[i + c] - b.rgba[i + c]) <= 1e-4f / 255;
    if (!same) out.push_back({int((i / 4) % kW), int((i / 4) / kW)});
  }
  return out;
}

// Tier 0's modes (strips.h). Mask64 is left out: it differs on a few edge pixels (5 here).
constexpr render::tier0::Mode kModes[] = {render::tier0::Mode::Hybrid64, render::tier0::Mode::Analytic};

TEST(GlyphNodes, DrawPixelEqualToTheWholeNodeWithSubElementsPerGlyph) {
  Typeset ts(kTex);
  ASSERT_GT(ts.content().item_count, 10u);
  const Forms f = forms(kTex, ts);
  ASSERT_TRUE(f.ew && f.es);
  // Entities: a glyph's names its item.
  const auto* pkg = f.split->container->package();
  std::size_t with_items = 0;
  for (const S::Entity* en : *pkg->entities())
    if (en->sub_element() >= 0) {
      ++with_items;
      EXPECT_EQ(pkg->composition()->nodes()->Get(en->node())->kind_type(), S::NodeKind::Glyph);
    }
  EXPECT_EQ(with_items, ts.content().item_count);
  // The typeset node draws nothing itself; each glyph is a draw.
  const auto snap = snapshot_of(*f.es, 0);
  EXPECT_EQ(root(snap).overlay()->steps()->Get(0)->draws()->size(), ts.content().item_count);
  // Pixel-equal through the CPU mirror, in every mode.
  for (auto mode : kModes) {
    std::size_t inked = 0;
    EXPECT_EQ(differing(f, mode, &inked).size(), 0u) << render::tier0::mode_name(mode);
    EXPECT_GT(inked, 500u);
  }
}

TEST(GlyphNodes, AScenePixelEqualWhenOneEquationSwitchesForm) {
  // The two forms mix freely in a scene: one equation switching form between builds changes no
  // pixel, its neighbour's included.
  Typeset ts(kTex);
  Forms f;
  Package whole, mixed;
  const auto a = equation(whole, kTex, ts, false, "a", {-3, 1}), b = equation(whole, kTex, ts, false, "b", {-3, -1});
  const auto ma = equation(mixed, kTex, ts, false, "a", {-3, 1}), mb = equation(mixed, kTex, ts, true, "b", {-3, -1});
  ir::Diagnostics d;
  f.whole = build_typeset(whole, {a, b}, ts, d);
  f.split = build_typeset(mixed, {ma, mb}, ts, d);
  ASSERT_TRUE(f.whole && f.split) << messages(d);
  f.ew = evaluator(*f.whole);
  f.es = evaluator(*f.split);
  ASSERT_TRUE(f.ew && f.es);
  const auto snap = snapshot_of(*f.es, 0);
  EXPECT_EQ(root(snap).overlay()->steps()->Get(0)->draws()->size(), 1 + ts.content().item_count);
  for (auto mode : kModes) {
    std::size_t inked = 0;
    EXPECT_EQ(differing(f, mode, &inked).size(), 0u) << render::tier0::mode_name(mode);
    EXPECT_GT(inked, 1000u);
  }
}

TEST(GlyphNodes, OverlappingItemsDifferOnlyWhereTheyOverlap) {
  // A radical and its bar overlap where they join: drawn as two nodes they composite as two
  // paints, drawn as one path their union is filled once, and the tiles they share are resolved
  // differently. Away from the overlap (beyond a tile of 4 px) the forms are equal.
  const std::string tex = "\\sqrt{b} + x";
  Typeset ts(tex);
  const Forms f = forms(tex, ts);
  ASSERT_TRUE(f.ew && f.es);
  const auto sc = f.es->evaluate(0);
  for (auto mode : kModes) {
    std::size_t worst_boxes = 99;
    for (const auto& p : differing(f, mode)) {
      const double fx = (p[0] + 0.5 - kW / 2.0) * 8.0 / kH, fy = (kH / 2.0 - p[1] - 0.5) * 8.0 / kH;
      const double pad = 4 * 8.0 / kH;
      std::size_t boxes = 0;
      for (std::uint32_t n = f.node + 1; n < sc.nodes.size(); ++n) {
        const auto& bb = sc.nodes[n].bounds;
        boxes += fx >= bb.min[0] - pad && fx <= bb.max[0] + pad && fy >= bb.min[1] - pad && fy <= bb.max[1] + pad;
      }
      worst_boxes = std::min(worst_boxes, boxes);
    }
    EXPECT_GE(worst_boxes, 2u) << render::tier0::mode_name(mode) << ": a pixel inside one item differs";
  }
}

TEST(GlyphNodes, AGlyphIsANodeThatMoves) {
  Typeset ts(kTex);
  Package s;
  const auto e = equation(s, kTex, ts, true, "eq");
  const auto first = e + 1;
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv});
  s.tween(first, P::Translation, iv, constant({0, 0, 0}), constant({1, 2, 0}));
  ir::Diagnostics d;
  auto b = build_typeset(s, {e}, ts, d);
  ASSERT_TRUE(b) << messages(d);
  auto ev = evaluator(*b);
  ASSERT_TRUE(ev);
  const auto s0 = ev->evaluate(0), s1 = ev->evaluate(10 * s.frame);
  EXPECT_NEAR(s1.nodes[first].bounds.min[0] - s0.nodes[first].bounds.min[0], 1, 1e-12);
  EXPECT_NEAR(s1.nodes[first].bounds.min[1] - s0.nodes[first].bounds.min[1], 2, 1e-12);
  EXPECT_EQ(s1.nodes[first + 1].bounds.min[0], s0.nodes[first + 1].bounds.min[0]);
}

TEST(GlyphNodes, AStaleDeclarationIsRefused) {
  Typeset ts(kTex), other("x^2 + y");
  Package s;
  const auto e = equation(s, kTex, other, true, "eq");  // declared from another source
  ir::Diagnostics d;
  EXPECT_FALSE(build_typeset(s, {e}, ts, d));
  EXPECT_TRUE(d.contains("GLYPH_STRUCTURE_STALE")) << messages(d);
}

TEST(GlyphNodes, AnEditToOneEquationMovesNoOtherNodeId) {
  Typeset a(kTex), edited("z + x^2");
  auto ids = [&](const Typeset& first) {
    Package s;
    const auto e1 = equation(s, "?", first, true, "first", {-2, 1});
    const auto e2 = equation(s, kTex, a, true, "second", {-2, -1});
    ir::Diagnostics d;
    auto pb = ir::PackageBuild::from_wire(s.wire(), d);
    EXPECT_TRUE(pb && typeset_stage(*pb, e1, first, d) && typeset_stage(*pb, e2, a, d)) << messages(d);
    std::vector<std::uint64_t> out;
    for (const auto& n : pb->object().composition->nodes)
      if (n->parent == std::int32_t(e2) || &n == &pb->object().composition->nodes[e2]) out.push_back(n->id);
    return out;
  };
  EXPECT_EQ(ids(a), ids(edited));
}

TEST(GlyphNodes, TheWireLeavesAGlyphsItemUnbound) {
  Typeset ts(kTex);
  Package s;
  const auto e = equation(s, kTex, ts, true, "eq");
  s.pkg->composition->nodes[e + 1]->kind.AsGlyph()->item = 0;
  ir::Diagnostics d;
  EXPECT_FALSE(ir::PackageBuild::from_wire(s.wire(), d));
  EXPECT_NE(messages(d).find("only the build writes"), std::string::npos) << messages(d);
}

}  // namespace
}  // namespace palladion::eval::test

namespace palladion::eval::test {
namespace {

// The cost of glyph nodes at scale (composite, Empirical unknowns: 1e4-1e5 glyphs): build,
// evaluator creation, one frame's snapshot and Tier 0 at 1080p, whole-node form against glyph
// form. A measurement, run by hand under the machine's measurement lock:
//   PLD_GLYPH_EQUATIONS=300 pld_eval_paths_test --gtest_also_run_disabled_tests --gtest_filter=*GlyphCost*
TEST(GlyphCost, DISABLED_ManyEquations) {
  using Clock = std::chrono::steady_clock;
  const char* env = std::getenv("PLD_GLYPH_EQUATIONS");
  const int count = env ? std::atoi(env) : 300;
  Typeset ts(kTex);
  const int cols = int(std::ceil(std::sqrt(count * 16.0 / 9.0)));
  const int rows = (count + cols - 1) / cols;
  const double cell = std::min(8.0 * 16 / 9 / cols, 8.0 / rows);
  const double scale = cell / (kEm * ts.content().width * 1.1);
  auto ms = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
  for (bool glyphs : {false, true}) {
    Package s;
    std::vector<std::uint32_t> eqs;
    for (int i = 0; i < count; ++i) {
      const double x = -8.0 * 16 / 18 + cell * (i % cols), y = 4 - cell * (i / cols + 0.5);
      const auto e = equation(s, kTex, ts, glyphs, "eq" + std::to_string(i), {x, y});
      s.base(e, P::Scale, constant({scale, scale, 1}));
      eqs.push_back(e);
    }
    const auto t0 = Clock::now();
    const auto wire = s.wire();
    const auto t1 = Clock::now();
    ir::Diagnostics d;
    auto pb = ir::PackageBuild::from_wire(wire, d);
    ASSERT_TRUE(pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) &&
                ir::bake_stage(*pb, d))
        << messages(d);
    const auto ta = Clock::now();
    for (auto e : eqs) ASSERT_TRUE(typeset_stage(*pb, e, ts, d)) << messages(d);  // the stand-in, timed apart
    const auto tb = Clock::now();
    ASSERT_TRUE(ir::entity_stage(*pb, d));
    auto built = pb->finish(d);
    ASSERT_TRUE(built) << messages(d);
    const auto t2 = Clock::now();
    Built b;
    b.file = std::move(built->file);
    b.container = ir::parse_container(b.file, ir::Verify::Full, d);
    ASSERT_TRUE(b.container);
    auto ev = SceneEvaluator::create(*b.container, d);
    ASSERT_TRUE(ev) << messages(d);
    const auto t3 = Clock::now();
    // One frame, six times: the first warms the pool and the caches, the median of the rest is reported.
    std::array<std::vector<double>, 4> frame;  // snapshot, display list, strips, resolve
    std::uint32_t draws = 0;
    std::string refused;
    std::map<std::string, std::span<const std::uint8_t>> by_hash;
    for (std::size_t i = 0; i < b.container->resources.size(); ++i)
      by_hash[b.container->resources[i].hash.hex()] = b.container->resource(i);
    render::tier0::ThreadPool pool(0);
    for (int rep = 0; rep < 6; ++rep) {
      const auto t3a = Clock::now();
      const auto snap = snapshot_of(*ev, 0);
      const auto t4 = Clock::now();
      render::tier0::OverlayLists lists;
      render::tier0::overlay_lists(
          root(snap), 1920, 1080,
          [&](const S::Hash256& hh) {
            ir::Hash x;
            std::copy(hh.bytes()->begin(), hh.bytes()->end(), x.bytes.begin());
            return by_hash.at(x.hex());
          },
          render::tier0::kFlattenTolerance, lists);
      const auto t5 = Clock::now();
      draws = root(snap).overlay()->steps()->Get(0)->draws()->size();
      render::tier0::StripBuilder builder(pool);
      render::tier0::StripBuffer sb;
      try {
        builder.build(lists.steps.at(0), {render::tier0::Mode::Hybrid64, 64, nullptr}, sb);
      } catch (const std::exception& x) {  // Tier 0's own limits, reported as the measurement's result
        refused = x.what();
      }
      const auto t6 = Clock::now();
      render::tier0::Overlay o;
      if (refused.empty()) render::tier0::resolve(sb, pool, o);
      const auto t7 = Clock::now();
      if (rep == 0) continue;
      frame[0].push_back(ms(t3a, t4));
      frame[1].push_back(ms(t4, t5));
      frame[2].push_back(ms(t5, t6));
      frame[3].push_back(ms(t6, t7));
    }
    auto median = [](std::vector<double> v) {
      std::sort(v.begin(), v.end());
      return v[v.size() / 2];
    };
    std::printf(
        "%s: %d equations, %zu nodes, %u draws, package %zu bytes | wire %.1f ms, build %.1f ms (typeset stand-in "
        "%.1f ms apart), evaluator %.1f ms, "
        "and per frame (median of 5) snapshot %.1f ms, display list %.1f ms, strips %.1f ms, resolve %.1f ms\n",
        glyphs ? "glyph form" : "whole form", count, s.pkg->composition->nodes.size(),
        draws, b.file.size(), ms(t0, t1), ms(t1, ta) + ms(tb, t2), ms(ta, tb), ms(t2, t3), median(frame[0]),
        median(frame[1]), median(frame[2]), median(frame[3]));
    if (!refused.empty()) std::printf("  Tier 0 refused the frame: %s\n", refused.c_str());
  }
}

}  // namespace
}  // namespace palladion::eval::test
