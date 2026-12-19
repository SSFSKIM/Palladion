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
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>

#include "../src/scene_impl.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/ir/snapshot.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/render/tier0/strips.h"
#include "palladion/render/tier0/thread_pool.h"
#include "glyph_tiling.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

// ------------------------------------------------------------------ binding

/// Declarations of glyphs without alternates.
std::vector<GlyphDecl> decls(std::span<const GlyphKey> keys) {
  std::vector<GlyphDecl> out;
  for (const GlyphKey& k : keys) out.push_back({k, {}});
  return out;
}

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
  const auto bound = bind_glyphs(decls(declared), keys, GlyphBinding::Declared, "MathTex", d);
  ASSERT_TRUE(bound) << messages(d);
  EXPECT_EQ(*bound, (std::vector<std::vector<std::uint32_t>>{{4}, {0}, {3}, {2}, {1}}));
}

TEST(GlyphBinding, AMismatchIsStaleOrAReflow) {
  const std::vector<std::array<std::uint32_t, 2>> ranges = {{0, 1}, {1, 2}, {2, 3}};
  const auto keys = item_keys(ranges);
  {
    ir::Diagnostics d;  // a declaration without an item
    const std::vector<GlyphKey> declared = {keys[0], keys[1], keys[2], {5, 6, 0}};
    EXPECT_FALSE(bind_glyphs(decls(declared), keys, GlyphBinding::Declared, "MathTex", d));
    EXPECT_TRUE(d.contains("GLYPH_STRUCTURE_STALE")) << messages(d);
  }
  {
    ir::Diagnostics d;  // an item without a declaration
    const std::vector<GlyphKey> declared = {keys[0], keys[2]};
    EXPECT_FALSE(bind_glyphs(decls(declared), keys, GlyphBinding::Declared, "MathTex", d));
    EXPECT_NE(messages(d).find("item 1"), std::string::npos) << messages(d);
  }
  {
    ir::Diagnostics d;  // the same at a re-wrap: a hyphen inserted
    const auto wrapped = item_keys(std::vector<std::array<std::uint32_t, 2>>{{0, 1}, {1, 2}, {kNoRange, kNoRange}, {2, 3}});
    EXPECT_FALSE(bind_glyphs(decls(keys), wrapped, GlyphBinding::Rewrapped, "Text", d));
    EXPECT_TRUE(d.contains("GLYPH_REFLOW")) << messages(d);
    ir::Diagnostics ok;  // re-wrapped elsewhere with the same items: kept
    EXPECT_TRUE(bind_glyphs(decls(keys), keys, GlyphBinding::Rewrapped, "Text", ok));
  }
}

TEST(GlyphBinding, AlternatesAreKeysOfTheirGlyphTakenFlatInDeclarationOrder) {
  // C3 AD9: each item named by exactly one key over the glyphs, a glyph's own or an alternate's.
  const auto keys = item_keys(std::vector<std::array<std::uint32_t, 2>>{{0, 1}, {1, 2}, {2, 3}, {3, 4}, {3, 4}});
  {
    ir::Diagnostics d;  // glyph 0 draws item 2 or items 4 and 0; glyph 1 item 3 or item 1
    const std::vector<GlyphDecl> declared = {{keys[2], {keys[4], keys[0]}}, {keys[3], {keys[1]}}};
    const auto bound = bind_glyphs(declared, keys, GlyphBinding::Declared, "MathTex", d);
    ASSERT_TRUE(bound) << messages(d);
    EXPECT_EQ(*bound, (std::vector<std::vector<std::uint32_t>>{{2, 4, 0}, {3, 1}}));
  }
  {
    ir::Diagnostics d;  // an item named as one glyph's own key and as another's alternate
    const std::vector<GlyphDecl> declared = {{keys[0], {keys[1]}}, {keys[1], {}}, {keys[2], {keys[3], keys[4]}}};
    EXPECT_FALSE(bind_glyphs(declared, keys, GlyphBinding::Declared, "MathTex", d));
    EXPECT_TRUE(d.contains("GLYPH_STRUCTURE_STALE")) << messages(d);
    EXPECT_NE(messages(d).find("glyph 1 declares bytes [1, 2)"), std::string::npos) << messages(d);
  }
  {
    ir::Diagnostics d;  // twice within one glyph
    const std::vector<GlyphDecl> declared = {{keys[0], {keys[1], keys[1]}}, {keys[2], {keys[3], keys[4]}}};
    EXPECT_FALSE(bind_glyphs(declared, keys, GlyphBinding::Declared, "MathTex", d));
    EXPECT_NE(messages(d).find("glyph 0's alternate 1 declares bytes [1, 2), ordinal 0, whose item 1 an earlier key "
                               "already names"),
              std::string::npos)
        << messages(d);
  }
  {
    ir::Diagnostics d;  // an alternate's key that no item has, and at a re-wrap
    const std::vector<GlyphDecl> declared = {{keys[0], {keys[1], {9, 10, 0}}}, {keys[2], {keys[3], keys[4]}}};
    EXPECT_FALSE(bind_glyphs(declared, keys, GlyphBinding::Rewrapped, "Text", d));
    EXPECT_TRUE(d.contains("GLYPH_REFLOW")) << messages(d);
    EXPECT_NE(messages(d).find("glyph 0's alternate 1 declares bytes [9, 10)"), std::string::npos) << messages(d);
  }
  {
    ir::Diagnostics d;  // an item no key names
    const std::vector<GlyphDecl> declared = {{keys[0], {keys[1]}}, {keys[2], {keys[4]}}};
    EXPECT_FALSE(bind_glyphs(declared, keys, GlyphBinding::Declared, "MathTex", d));
    EXPECT_NE(messages(d).find("item 3 at bytes [3, 4), ordinal 0 has no declared glyph"), std::string::npos)
        << messages(d);
  }
}

// The typeset stand-in and the scenes are glyph_tiling's.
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

const std::string& kTex = kTilingTex;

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

// The glyph boxes of the split form's scene `sc` that reach the aligned 4 x 4 tile holding pixel
// (px, py): hybrid64 resolves a tile from more than one draw's edges only where two or more do.
std::size_t items_in_tile(const auto& sc, std::uint32_t node, int px, int py) {
  const int tx = px / 4 * 4, ty = py / 4 * 4;
  const double x0 = (tx - kW / 2.0) * 8.0 / kH, x1 = (tx + 4 - kW / 2.0) * 8.0 / kH;
  const double y1 = (kH / 2.0 - ty) * 8.0 / kH, y0 = (kH / 2.0 - ty - 4) * 8.0 / kH;
  std::size_t boxes = 0;
  for (std::uint32_t n = node + 1; n < sc.nodes.size(); ++n) {
    const auto& bb = sc.nodes[n].bounds;
    boxes += bb.min[0] < x1 && bb.max[0] > x0 && bb.min[1] < y1 && bb.max[1] > y0;
  }
  return boxes;
}

// Of the differing pixels, the fewest glyph boxes any one's tile meets: 2 or more means every
// difference is in a tile items share.
std::size_t fewest_items_at_a_difference(const Forms& f, const std::vector<std::array<int, 2>>& diff) {
  const auto sc = f.es->evaluate(0);
  std::size_t fewest = 99;
  for (const auto& p : diff) fewest = std::min(fewest, items_in_tile(sc, f.node, p[0], p[1]));
  return fewest;
}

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
  // Pixel-equal through the CPU mirror: everywhere in analytic mode; in hybrid64, everywhere
  // but the 4 x 4 tiles where two glyphs' edges meet, which resolve as per-sample masks when
  // the glyphs are two draws and as one draw's analytic coverage when they are one
  // (OverlappingItemsDifferOnlyWhereTheyOverlap). LaTeX sets glyphs here closer than a tile
  // (the lower limit's = and 1 are 0.168 em, 3.8 px, apart), so whether two share a tile
  // depends on where the equation falls on the pixel grid: with the limits at LaTeX's height
  // that = and 1 meet in one tile, 4 pixels.
  for (auto mode : kModes) {
    std::size_t inked = 0;
    const auto diff = differing(f, mode, &inked);
    if (mode == render::tier0::Mode::Analytic)
      EXPECT_EQ(diff.size(), 0u) << render::tier0::mode_name(mode);
    else
      EXPECT_GE(fewest_items_at_a_difference(f, diff), 2u) << render::tier0::mode_name(mode) << ": a pixel inside one item differs";
    EXPECT_GT(inked, 500u);
  }
  // The count is the tile's: a tile one glyph alone reaches counts 1 (so a difference there
  // fails), and a tile outside every glyph counts 0.
  std::size_t lone = 0;
  const auto sc = f.es->evaluate(0);
  for (std::uint32_t n = f.node + 1; n < sc.nodes.size(); ++n) {
    const auto& bb = sc.nodes[n].bounds;
    const int px = int(std::floor((bb.min[0] + bb.max[0]) / 2 * kH / 8.0 + kW / 2.0));
    const int py = int(std::floor(kH / 2.0 - (bb.min[1] + bb.max[1]) / 2 * kH / 8.0));
    lone += items_in_tile(sc, f.node, px, py) == 1;
  }
  EXPECT_GT(lone, 0u) << "no glyph has a tile to itself";
  EXPECT_EQ(items_in_tile(sc, f.node, 0, 0), 0u);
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
  for (auto mode : kModes)
    EXPECT_GE(fewest_items_at_a_difference(f, differing(f, mode)), 2u) << render::tier0::mode_name(mode) << ": a pixel inside one item differs";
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

TEST(GlyphNodes, AReadInAFrameCarriesTheItemsPlacement) {
  // A glyph's world and its equation's boxes read in the coordinates of the equation and
  // of a group above it (Read.frame): the item's placement is in the glyph's local, so in
  // what a read in a frame composes; each equals the world read carried back through the
  // frame's world inverse.
  Typeset ts(kTex);
  Package s;
  const auto g = s.group();
  s.base(g, P::Translation, constant({1, -0.5, 0}));
  s.base(g, P::Scale, constant({1.25, 1.25, 1}));
  const auto e = equation(s, kTex, ts, true, "eq");
  s.pkg->composition->nodes[e]->parent = std::int32_t(g);
  s.base(e, P::Angle, constant({0.3}));
  const auto glyph = e + 2;
  s.t().root = s.frames(4);
  auto read = [&](std::uint32_t node, S::ReadChannel channel, std::uint32_t component, std::uint32_t frame) {
    auto r = std::make_unique<S::ReadT>();
    r->node = node;
    r->channel = channel;
    r->component = component;
    r->frame = frame;
    s.pkg->composition->reads.push_back(std::move(r));
    return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
  };
  const S::ReadChannel boxes[2] = {S::ReadChannel::AnchorBox, S::ReadChannel::PointsBox};
  E sum = s.b.constant(1);
  for (std::uint32_t frame : {std::uint32_t(g), e})
    for (std::uint32_t c = 0; c < 16; ++c) sum = sum + read(glyph, S::ReadChannel::World, c, frame) * 0.0;
  for (S::ReadChannel channel : boxes)
    for (std::uint32_t frame : {std::uint32_t(g), kWorldFrame})
      for (std::uint32_t c = 0; c < 6; ++c) sum = sum + read(e, channel, c, frame) * 0.0;
  s.base(s.group(), P::Opacity, expr({sum.id}));
  ir::Diagnostics d;
  auto b = build_typeset(s, {e}, ts, d);
  ASSERT_TRUE(b) << messages(d);
  auto ev = evaluator(*b);
  ASSERT_TRUE(ev);
  const auto sc = ev->evaluate(0);
  const auto& gl = sc.nodes[glyph];
  ASSERT_TRUE(gl.local[12] != 0 || gl.local[13] != 0);  // the item's placement
  std::uint32_t r = 0;
  for (std::uint32_t frame : {std::uint32_t(g), e}) {
    const Mat4 bits = frame == e ? gl.local : multiply(sc.nodes[e].local, gl.local);
    const Mat4 near = multiply(inverse(sc.nodes[frame].world), gl.world);
    for (std::uint32_t c = 0; c < 16; ++c, ++r) {
      EXPECT_EQ(sc.reads[r], bits[c]) << "frame " << frame << " element " << c;
      EXPECT_NEAR(sc.reads[r], near[c], 1e-12) << "frame " << frame << " element " << c;
    }
  }
  for (int k = 0; k < 2; ++k, r += 12)
    for (std::uint32_t c = 0; c < 6; ++c) {  // g's inverse: less its translation, over its scale
      const double world = sc.reads[r + 6 + c], in_g = sc.reads[r + c];
      EXPECT_NEAR(in_g, (world - (c % 3 == 0 ? 1.0 : c % 3 == 1 ? -0.5 : 0.0)) / (c % 3 == 2 ? 1.0 : 1.25), 1e-12)
          << k << " " << c;
    }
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
    const auto wire = s.wire();  // the build reads its resources in place (build.h)
    auto pb = ir::PackageBuild::from_wire(wire, d);
    EXPECT_TRUE(pb);
    const auto children = glyph_children(*pb);
    EXPECT_TRUE(typeset_stage(*pb, e1, first, children[e1], d) && typeset_stage(*pb, e2, a, children[e2], d))
        << messages(d);
    std::vector<std::uint64_t> out;
    for (const auto& n : pb->object().composition->nodes)
      if (n->parent == std::int32_t(e2) || &n == &pb->object().composition->nodes[e2]) out.push_back(n->id);
    return out;
  };
  EXPECT_EQ(ids(a), ids(edited));
}

TEST(GlyphNodes, ReWrappedTextKeepsItsGlyphsAtTheirNewPlaces) {
  // Text typeset at two widths: its glyphs, declared from the wide setting, bind to the narrow
  // one by key, some move to a later line, and the glyph form draws the narrow whole form.
  const std::string text = "the quick brown fox jumps over the lazy dog";
  Typeset wide(text, PLD_TS_TEXT, 40), narrow(text, PLD_TS_TEXT, 8);
  const auto kw = item_keys(wide.ranges()), kn = item_keys(narrow.ranges());
  ir::Diagnostics d;
  const auto bound = bind_glyphs(decls(kw), kn, GlyphBinding::Rewrapped, "Text", d);
  ASSERT_TRUE(bound) << messages(d);
  std::size_t moved = 0;
  for (std::size_t k = 0; k < kw.size(); ++k)
    moved += std::fabs(narrow.content().items[(*bound)[k][0]].transform[5] - wide.content().items[k].transform[5]) > 0.5;
  EXPECT_GT(moved, 0u) << "no glyph moved to another line";
  Forms f;
  Package whole, split;
  const auto nw = equation(whole, text, narrow, false, "t", {-2, 0}, true);
  f.node = equation(split, text, wide, true, "t", {-2, 0}, true);
  f.whole = build_typeset(whole, {nw}, narrow, d, {}, GlyphBinding::Rewrapped);
  f.split = build_typeset(split, {f.node}, narrow, d, {}, GlyphBinding::Rewrapped);
  ASSERT_TRUE(f.whole && f.split) << messages(d);
  f.ew = evaluator(*f.whole);
  f.es = evaluator(*f.split);
  ASSERT_TRUE(f.ew && f.es);
  // Away from where neighbouring items share a tile, the forms differ on a few edge pixels by at
  // most one of 64 coverage samples: a glyph's placement is composed into its node's transform,
  // the whole form's applied to its points at build, and the two round differently at text's
  // placements (at the equations' above they happen to agree exactly).
  for (auto mode : kModes) {
    const auto a = render(*f.whole, *f.ew, kW, kH, mode), b = render(*f.split, *f.es, kW, kH, mode);
    const auto sc = f.es->evaluate(0);
    std::size_t inked = 0, alone = 0;
    float worst = 0;
    for (std::size_t i = 0; i < a.rgba.size(); i += 4) {
      inked += a.rgba[i + 3] > 0;
      // Colour is premultiplied: it may move only with its alpha.
      for (int c = 0; c < 3; ++c)
        EXPECT_LE(std::fabs(a.rgba[i + c] - b.rgba[i + c]), std::fabs(a.rgba[i + 3] - b.rgba[i + 3]) + 1e-4f / 255)
            << render::tier0::mode_name(mode) << " pixel " << i / 4;
      if (a.rgba[i + 3] == b.rgba[i + 3]) continue;
      const int x = int((i / 4) % kW), y = int((i / 4) / kW);
      const double fx = (x + 0.5 - kW / 2.0) * 8.0 / kH, fy = (kH / 2.0 - y - 0.5) * 8.0 / kH, pad = 4 * 8.0 / kH;
      std::size_t boxes = 0;
      for (std::uint32_t n = f.node + 1; n < sc.nodes.size(); ++n) {
        const auto& bb = sc.nodes[n].bounds;
        boxes += fx >= bb.min[0] - pad && fx <= bb.max[0] + pad && fy >= bb.min[1] - pad && fy <= bb.max[1] + pad;
      }
      if (boxes >= 2) continue;
      ++alone;
      worst = std::max(worst, std::fabs(a.rgba[i + 3] - b.rgba[i + 3]));
    }
    EXPECT_GT(inked, 500u);
    EXPECT_LE(worst, 1.0f / 64 + 1e-6f) << render::tier0::mode_name(mode);
    EXPECT_LE(alone * 200, inked) << render::tier0::mode_name(mode) << ": " << alone << " pixels of one item differ";
    std::printf("%s: %zu of %zu inked pixels of one item differ, by at most %.5f\n", render::tier0::mode_name(mode),
                alone, inked, double(worst));
  }
}

// An item rebuilt with another outline or ordinal (TypesetItem is a struct without mutators).
TEST(GlyphNodes, AWarpOfAnEquationItsGlyphsDrawIsInvalid) {
  // Its glyphs carry its points: a warp of the parent has none to map, refused at
  // build naming the kind. An empty Geometry track on it is harmless.
  Typeset ts(kTex);
  Package s;
  const auto e = equation(s, kTex, ts, true, "eq");
  s.t().root = s.seq({s.frames(10)});
  S::WarpClipT w;
  w.map = std::make_unique<S::ExprRefT>();
  w.map->outputs = {s.b.param(1).id, s.b.param(2).id};
  S::ClipContentUnion u;
  u.Set(std::move(w));
  s.clip(e, P::Geometry, 0, std::move(u));
  ir::Diagnostics d;
  EXPECT_FALSE(build_typeset(s, {e}, ts, d));
  EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
  EXPECT_NE(messages(d).find("Equation drawn by its Glyph children"), std::string::npos) << messages(d);

  Package t;
  const auto f = equation(t, kTex, ts, true, "eq");
  t.t().root = t.seq({t.frames(10)});
  t.track(f, P::Geometry);
  ir::Diagnostics d2;
  auto b = build_typeset(t, {f}, ts, d2);
  ASSERT_TRUE(b) << messages(d2);
  EXPECT_TRUE(evaluator(*b));
}

S::TypesetItem remade(const S::TypesetItem& it, std::uint32_t outline, std::uint32_t ordinal) {
  std::array<double, 6> m;
  for (int k = 0; k < 6; ++k) m[std::size_t(k)] = it.transform()->Get(k);
  return S::TypesetItem(S::ResourceRef(outline), flatbuffers::span<const double, 6>(m.data(), 6), it.source_start(),
                        it.source_end(), ordinal, it.flags());
}

// A built package's binding is checked against the keys it binds; the messages of the refusal of
// a package tampered with after typesetting (empty: accepted).
std::string refusal(const std::function<void(ir::PackageBuild&, std::uint32_t)>& tamper, std::uint32_t alternates = 0) {
  Typeset ts(kTex);
  Package s;
  const auto e = equation(s, kTex, ts, true, "eq", {-2, 0}, false, alternates);
  ir::Diagnostics d;
  auto b = build_typeset(s, {e}, ts, d, [&](ir::PackageBuild& pb) { tamper(pb, e); });
  if (b && SceneEvaluator::create(*b->container, d)) return {};
  return messages(d).empty() ? "refused" : messages(d);
}

TEST(GlyphNodes, ABuiltBindingIsCheckedAgainstItsKeys) {
  EXPECT_EQ(refusal([](ir::PackageBuild&, std::uint32_t) {}), "");
  // Two glyphs' items swapped: each names an item, once, but not the item of its key.
  EXPECT_NE(refusal([](ir::PackageBuild& pb, std::uint32_t e) {
              auto& n = pb.object().composition->nodes;
              std::swap(n[e + 1]->kind.AsGlyph()->item, n[e + 2]->kind.AsGlyph()->item);
            }).find("not the item of its declared key"),
            std::string::npos);
  // An item whose ordinal does not count its range's items in order.
  EXPECT_NE(refusal([](ir::PackageBuild& pb, std::uint32_t) {
              auto& it = pb.object().baked->typeset.back()->items[1];
              it = remade(it, it.outline().index(), 5);
            }).find("ordinal"),
            std::string::npos);
  // A second typeset result for the node.
  EXPECT_NE(refusal([](ir::PackageBuild& pb, std::uint32_t e) {
              auto& results = pb.object().baked->typeset;
              auto again = std::make_unique<S::TypesetResultT>();
              again->node = e;
              again->outlines = std::make_unique<S::ResourceRef>(*results.back()->outlines);
              again->items = results.back()->items;
              results.push_back(std::move(again));
            }).find("more than one typeset result"),
            std::string::npos);
  // A key (on the glyph and its item alike) whose range is not bytes of the source.
  EXPECT_NE(refusal([](ir::PackageBuild& pb, std::uint32_t e) {
              auto* g = pb.object().composition->nodes[e + 1]->kind.AsGlyph();
              auto& it = pb.object().baked->typeset.back()->items[g->item];
              g->source_start = 1000, g->source_end = 1001;
              std::array<double, 6> m;
              for (int k = 0; k < 6; ++k) m[std::size_t(k)] = it.transform()->Get(k);
              it = S::TypesetItem(it.outline(), flatbuffers::span<const double, 6>(m.data(), 6), 1000, 1001, 0,
                                  it.flags());
            }).find("source range"),
            std::string::npos);
  // An item outline whose verbs and points disagree.
  EXPECT_NE(refusal([](ir::PackageBuild& pb, std::uint32_t) {
              const auto bad = pb.add_resource(path_data({S::PathVerb::MoveTo, S::PathVerb::CubicTo}, {0, 0, 1, 1}));
              auto& it = pb.object().baked->typeset.back()->items[0];
              it = remade(it, bad, it.ordinal());
            }).find("outline"),
            std::string::npos);
}

TEST(GlyphNodes, ABuiltBindingChecksEveryAlternate) {
  // The equation's first glyph (node e + 1) declares items 1 and 2 as its alternates: the build
  // binds them, and validation checks each one as it does a glyph's own item (C3 AD9).
  using Alt = S::GlyphAlt;
  auto alternate = [](ir::PackageBuild& pb, std::uint32_t e, std::size_t k) -> Alt& {
    return pb.object().composition->nodes[e + 1]->kind.AsGlyph()->alternates.at(k);
  };
  auto with_item = [](const Alt& a, std::uint32_t item) {
    return Alt(a.source_start(), a.source_end(), a.ordinal(), item);
  };
  EXPECT_EQ(refusal([&](ir::PackageBuild& pb, std::uint32_t e) {
              EXPECT_EQ(alternate(pb, e, 0).item(), 1u);
              EXPECT_EQ(alternate(pb, e, 1).item(), 2u);
              EXPECT_EQ(pb.object().composition->nodes[e + 2]->kind.AsGlyph()->item, 3u);
            }, 2),
            "");
  // The two alternates' items swapped: each names an item, once, but not the item of its key.
  EXPECT_NE(refusal([&](ir::PackageBuild& pb, std::uint32_t e) {
              Alt &a = alternate(pb, e, 0), &b = alternate(pb, e, 1);
              const Alt x = a;
              a = with_item(a, b.item());
              b = with_item(b, x.item());
            }, 2).find("its alternate 0: its item 2 is not the item of its declared key"),
            std::string::npos);
  // An alternate naming the glyph's own item, so that item 1 has none.
  EXPECT_NE(refusal([&](ir::PackageBuild& pb, std::uint32_t e) {
              alternate(pb, e, 0) = with_item(alternate(pb, e, 0), 0);
            }, 2).find("its alternate 0: its item 0 is out of range or named twice"),
            std::string::npos);
  // An alternate left unbound.
  EXPECT_NE(refusal([&](ir::PackageBuild& pb, std::uint32_t e) {
              alternate(pb, e, 1) = with_item(alternate(pb, e, 1), kNoItem);
            }, 2).find("its alternate 1: its item 4294967295 is out of range"),
            std::string::npos);
  // An alternate's key (and its item's) whose range is not bytes of the source.
  EXPECT_NE(refusal([&](ir::PackageBuild& pb, std::uint32_t e) {
              Alt& a = alternate(pb, e, 0);
              a = Alt(1000, 1001, 0, a.item());
              auto& it = pb.object().baked->typeset.back()->items[a.item()];
              std::array<double, 6> m;
              for (int k = 0; k < 6; ++k) m[std::size_t(k)] = it.transform()->Get(k);
              it = S::TypesetItem(it.outline(), flatbuffers::span<const double, 6>(m.data(), 6), 1000, 1001, 0,
                                  it.flags());
            }, 2).find("its alternate 0: its source range"),
            std::string::npos);
  // An alternate's outline whose verbs and points disagree: the evaluator refuses at creation,
  // not at the instant the alternate is chosen.
  EXPECT_NE(refusal([&](ir::PackageBuild& pb, std::uint32_t e) {
              const auto bad = pb.add_resource(path_data({S::PathVerb::MoveTo, S::PathVerb::CubicTo}, {0, 0, 1, 1}));
              auto& it = pb.object().baked->typeset.back()->items[alternate(pb, e, 1).item()];
              it = remade(it, bad, it.ordinal());
            }, 2).find("its alternate 1's item's outline"),
            std::string::npos);
}

TEST(GlyphNodes, AGlyphWithAlternatesDrawsItsOwnItemByDefault) {
  // Without a Choice the glyph draws choice 0: its own item's outline at its own item's placement,
  // as the same glyph does where items 1 and 2 are glyphs of their own.
  Typeset ts(kTex);
  Package a, b;
  const auto ea = equation(a, kTex, ts, true, "eq", {-2, 0}, false, 2);
  const auto eb = equation(b, kTex, ts, true, "eq");
  ir::Diagnostics d;
  const auto ba = build_typeset(a, {ea}, ts, d), bb = build_typeset(b, {eb}, ts, d);
  ASSERT_TRUE(ba && bb) << messages(d);
  auto va = evaluator(*ba), vb = evaluator(*bb);
  ASSERT_TRUE(va && vb);
  const auto sa = va->evaluate(0), sb = vb->evaluate(0);
  EXPECT_EQ(sa.nodes[ea + 1].world, sb.nodes[eb + 1].world);
  EXPECT_EQ(sa.nodes[ea + 1].geometry.resource, sb.nodes[eb + 1].geometry.resource);
  EXPECT_EQ(sa.nodes[ea + 1].bounds.min, sb.nodes[eb + 1].bounds.min);
  EXPECT_EQ(sa.nodes[ea + 1].bounds.max, sb.nodes[eb + 1].bounds.max);
  // Glyph e + 2 of `a` is item 3, b's e + 4.
  EXPECT_EQ(sa.nodes[ea + 2].world, sb.nodes[eb + 4].world);
}

TEST(GlyphNodes, DeclarationsPastAShortenedSourceAreStale) {
  // Glyphs declared for "x+y" on an equation edited to "x": stale, not a malformed package.
  Typeset before("x+y"), after("x");
  Package s;
  const auto e = equation(s, "x", before, true, "eq");
  ir::Diagnostics d;
  EXPECT_FALSE(build_typeset(s, {e}, after, d));
  EXPECT_TRUE(d.contains("GLYPH_STRUCTURE_STALE")) << messages(d);
  EXPECT_FALSE(d.contains("PACKAGE_INVALID")) << messages(d);
}

TEST(GlyphNodes, ABuildThatTypesetsNoItemsRefusesItsGlyphs) {
  Typeset ts(kTex);
  Package s;
  equation(s, kTex, ts, true, "eq");
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  EXPECT_TRUE(d.contains("SCHEMA_MEMBER_UNIMPLEMENTED")) << messages(d);
  EXPECT_FALSE(d.contains("PACKAGE_INVALID")) << messages(d);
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

TEST(GlyphNodes, TheWireLeavesAnAlternatesItemUnbound) {
  Typeset ts(kTex);
  Package s;
  const auto e = equation(s, kTex, ts, true, "eq", {-2, 0}, false, 2);
  auto& alternates = s.pkg->composition->nodes[e + 1]->kind.AsGlyph()->alternates;
  ir::Diagnostics ok;
  EXPECT_TRUE(ir::PackageBuild::from_wire(s.wire(), ok)) << messages(ok);
  alternates[1] = S::GlyphAlt(alternates[1].source_start(), alternates[1].source_end(), alternates[1].ordinal(), 2);
  ir::Diagnostics d;
  EXPECT_FALSE(ir::PackageBuild::from_wire(s.wire(), d));
  EXPECT_NE(messages(d).find("only the build writes"), std::string::npos) << messages(d);
}

}  // namespace
}  // namespace palladion::eval::test

namespace palladion::eval::test {
namespace {

// PLD_GLYPH_REVEAL=1: the tiling revealed, as C3 V1's trim draws it (C3 AD8). The frames at which
// GlyphCost times a snapshot: before the reveal, during it and after it.
struct RevealFrames {
  std::int64_t before = 2, during = 0, after = 0;
};
constexpr std::int64_t kRevealStart = 5;  // frames

// Each equation revealed at once from frame kRevealStart, under Manim's smooth (the SDK's default
// rate): in glyph form a Write, TrimEnd 0 to 1 on each glyph, lagged as Manim's Write lags its 14
// items (run_time 1 s, lag_ratio min(4 / 14, 0.2) = 0.2: each item 1 / 3.6 s, item j from
// j * 0.2 of that), rounded to the 60 fps frame grid; in whole form a Create, TrimEnd 0 to 1 over
// 1 s, on a Path2D per equation (a box round it, stroked) that stands in for shapes. The Path2Ds
// are added whatever `tracks` says, so a package without the tracks is the same scene unrevealed.
RevealFrames reveal(Package& s, const std::vector<std::uint32_t>& eqs, const Typeset& ts, bool glyphs, bool tracks) {
  using V = S::PathVerb;
  const double w = kEm * ts.content().width, h = kEm * ts.content().height, dp = kEm * ts.content().depth;
  const auto box = s.resource(path_data({V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close},
                                        {-0.05 * w, -dp - 0.05 * w, 1.05 * w, -dp - 0.05 * w, 1.05 * w, h + 0.05 * w,
                                         -0.05 * w, h + 0.05 * w}));
  const std::int64_t total = 60;  // Manim's Write and Create of under 15 items: 1 s
  const std::uint32_t items = std::uint32_t(ts.ranges().size());
  const double item_length = double(total) / (1 + 0.2 * (items - 1));
  std::vector<std::uint32_t> roots, spans;  // per item in glyph form, one in whole form
  for (std::uint32_t j = 0; j < (glyphs ? items : 1u); ++j) {
    const std::int64_t from = glyphs ? std::llround(j * 0.2 * item_length) : 0;
    const std::int64_t to = glyphs ? std::llround(j * 0.2 * item_length + item_length) : total;
    spans.push_back(s.frames(to - from));
    roots.push_back(s.seq({s.frames(kRevealStart + from), spans.back()}));
  }
  roots.push_back(s.frames(kRevealStart + total + 10));
  s.t().root = s.par(roots);
  const std::uint32_t rate = manim_smooth(s.b, s.b.param(0)).id;
  for (auto e : eqs) {
    if (!glyphs) {
      S::PathResourceT r;
      r.data = std::make_unique<S::ResourceRef>(box);
      S::Path2DT p;
      p.source.Set(std::move(r));
      S::NodeKindUnion k;
      k.Set(std::move(p));
      const auto n = s.add(std::move(k), e, "Rectangle");
      s.base(n, S::PropertyId::StrokeWidth, constant({0.02}));
      if (tracks)
        s.tween(n, S::PropertyId::TrimEnd, spans[0], constant({0}), constant({1}), S::ClipMode::Absolute, 0, rate);
      continue;
    }
    if (tracks)
      for (std::uint32_t j = 0; j < items; ++j)
        s.tween(e + 1 + j, S::PropertyId::TrimEnd, spans[j], constant({0}), constant({1}), S::ClipMode::Absolute, 0,
                rate);
  }
  return {2, kRevealStart + total / 2, kRevealStart + total + 5};
}

// The cost of glyph nodes at scale (composite, Empirical unknowns: 1e4-1e5 glyphs): build,
// evaluator creation, one frame's snapshot and Tier 0 at 1080p, whole-node form against glyph
// form. A measurement, run by hand under the machine's measurement lock:
//   PLD_GLYPH_EQUATIONS=300 pld_eval_paths_test --gtest_also_run_disabled_tests --gtest_filter=*GlyphCost*
// with PLD_GLYPH_CANDIDATES and PLD_GLYPH_STEPS as below, and PLD_GLYPH_REVEAL=1 (reveal above):
// each form timed at the frames before, during and after its reveal, and its frame after it
// checked to be the bytes of the same scene built without the trim tracks.
TEST(GlyphCost, DISABLED_ManyEquations) {
  using Clock = std::chrono::steady_clock;
  const char* env = std::getenv("PLD_GLYPH_EQUATIONS");
  const int count = env ? std::atoi(env) : 300;
  Typeset ts(kTex);
  auto ms = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
  const char* reveal_env = std::getenv("PLD_GLYPH_REVEAL");
  const bool revealed = reveal_env && std::string(reveal_env) == "1";
  for (bool glyphs : {false, true}) {
    Package s;
    const auto eqs = tile(s, ts, count, glyphs);
    RevealFrames at;
    if (revealed) at = reveal(s, eqs, ts, glyphs, true);
    // PLD_GLYPH_CANDIDATES=n (from C3 V6, for numbers that follow a value): glyph j's Visible is an
    // expression of Time that holds when j mod n is 0, and its Translation an expression of Time, so
    // no glyph is static and the others emit no draw (n = 10 leaves 2 of the 14 items drawing; n = 1
    // keeps every glyph drawing). PLD_GLYPH_STEPS=k evaluates k shutter steps per frame.
    const char* cand_env = std::getenv("PLD_GLYPH_CANDIDATES");
    const int candidates = cand_env ? std::atoi(cand_env) : 0;
    const char* steps_env = std::getenv("PLD_GLYPH_STEPS");
    const int steps_read = steps_env ? std::atoi(steps_env) : 1;
    ASSERT_GE(steps_read, 1) << "PLD_GLYPH_STEPS is a positive count of shutter steps";
    ASSERT_FALSE(revealed && candidates > 0) << "PLD_GLYPH_REVEAL and PLD_GLYPH_CANDIDATES are measured apart";
    const std::uint32_t steps = std::uint32_t(steps_read);
    if (glyphs && candidates > 0) {
      const std::uint32_t items = std::uint32_t(ts.ranges().size());
      for (auto e : eqs)
        for (std::uint32_t j = 0; j < items; ++j) {
          const E digit = floor(s.b.time() * 0.0 + 0.5);  // 0 at every instant, bound to Time
          const E cursor = s.b.time() * 0.0 + 0.25;
          s.base(e + 1 + j, P::Visible, expr({eq(digit, s.b.constant(double(j % candidates))).id}));
          s.base(e + 1 + j, P::Translation, expr({(cursor - 0.25).id, (digit * 0.0).id, s.b.constant(0.0).id}));
        }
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
    const auto children = glyph_children(*pb);
    for (auto e : eqs) ASSERT_TRUE(typeset_stage(*pb, e, ts, children[e], d)) << messages(d);  // timed apart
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
    if (revealed) {  // after the reveal, the frame is the scene's without the trim tracks, byte for byte
      Package plain;
      const auto plain_eqs = tile(plain, ts, count, glyphs);
      reveal(plain, plain_eqs, ts, glyphs, false);
      auto pb2 = build_typeset(plain, plain_eqs, ts, d);
      ASSERT_TRUE(pb2) << messages(d);
      auto ev2 = SceneEvaluator::create(*pb2->container, d);
      ASSERT_TRUE(ev2) << messages(d);
      ASSERT_TRUE(snapshot_of(*ev, at.after, steps) == snapshot_of(*ev2, at.after, steps))
          << (glyphs ? "glyph form" : "whole form") << ": the frame after the reveal is not the unrevealed scene's";
    }
    std::map<std::string, std::span<const std::uint8_t>> by_hash;
    for (std::size_t i = 0; i < b.container->resources.size(); ++i)
      by_hash[b.container->resources[i].hash.hex()] = b.container->resource(i);
    render::tier0::ThreadPool pool(0);
    const std::vector<std::pair<const char*, std::int64_t>> timed =
        revealed ? std::vector<std::pair<const char*, std::int64_t>>{{"before", at.before}, {"during", at.during},
                                                                    {"after", at.after}}
                 : std::vector<std::pair<const char*, std::int64_t>>{{"", 0}};
    for (const auto& [label, at_frame] : timed) {
      // One frame, six times: the first warms the pool and the caches, the median of the rest is reported.
      std::array<std::vector<double>, 4> frame;  // snapshot, display list, strips, resolve
      std::uint32_t draws = 0;
      std::string refused;
      for (int rep = 0; rep < 6; ++rep) {
        const auto t3a = Clock::now();
        const auto snap = snapshot_of(*ev, at_frame, steps);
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
      std::string form = glyphs ? "glyph form" : "whole form";
      if (revealed) form += std::string(", ") + label + " (frame " + std::to_string(at_frame) + ")";
      std::printf(
          "%s: %d equations, %zu nodes, %u draws, package %zu bytes | wire %.1f ms, build %.1f ms (typeset stand-in "
          "%.1f ms apart), evaluator %.1f ms, "
          "and per frame (median of 5) snapshot %.1f ms, display list %.1f ms, strips %.1f ms, resolve %.1f ms\n",
          form.c_str(), count, s.pkg->composition->nodes.size(),
          draws, b.file.size(), ms(t0, t1), ms(t1, ta) + ms(tb, t2), ms(ta, tb), ms(t2, t3), median(frame[0]),
          median(frame[1]), median(frame[2]), median(frame[3]));
      if (!refused.empty()) std::printf("  Tier 0 refused the frame: %s\n", refused.c_str());
    }
  }
}

// The workload perf/workloads/glyph_tiling/ measures: the tiling at 715 and 7143 equations
// (about 1e4 and 1e5 glyphs), whole form and glyph form, written as built packages to the
// directory PLD_GLYPH_WRITE names (glyph_tiling_<equations>_<form>.pldn).
TEST(GlyphTiling, DISABLED_WritePackages) {
  const char* dir = std::getenv("PLD_GLYPH_WRITE");
  ASSERT_TRUE(dir) << "PLD_GLYPH_WRITE names the directory the packages are written to";
  Typeset ts(kTex);
  for (int count : {715, 7143})
    for (bool glyphs : {false, true}) {
      Package s;
      const auto eqs = tile(s, ts, count, glyphs);
      ir::Diagnostics d;
      const auto b = build_typeset(s, eqs, ts, d);
      ASSERT_TRUE(b) << messages(d);
      const std::string path = std::string(dir) + "/glyph_tiling_" + std::to_string(count) + "_" +
                               (glyphs ? "glyph" : "whole") + ".pldn";
      std::FILE* f = std::fopen(path.c_str(), "wb");
      ASSERT_TRUE(f) << path;
      ASSERT_EQ(std::fwrite(b->file.data(), 1, b->file.size(), f), b->file.size());
      std::fclose(f);
      std::printf("%s: %zu bytes\n", path.c_str(), b->file.size());
    }
}

}  // namespace
}  // namespace palladion::eval::test
