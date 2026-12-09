// A Glyph's Choice evaluated (C3 AD9, V1 stage 2): at each instant the node draws the item its
// Choice selects, with that item's outline, origin and linear part, and every other property its
// own; at the empty choice it draws nothing, has no geometry, and keeps choice 0's placement. A
// box read is over the chosen item at the instant read. The static path and the reference agree,
// and a package without alternates or a Choice keeps its bytes and keys.
#include <gtest/gtest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "../src/scene_impl.h"
#include "glyph_tiling.h"
#include "hand_glyphs.h"
#include "palladion/ir/hash.h"
#include "palladion/ir/keys.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;

constexpr char kDigits[] = "0123456789";

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

const S::OverlayStep& step(const std::vector<std::uint8_t>& snap, std::uint32_t k = 0) {
  return *root(snap).overlay()->steps()->Get(k);
}

/// A draw's bytes but its entity (which names another node in another scene).
std::vector<std::uint8_t> draw_bytes(const S::Draw2D& d) {
  auto t = std::unique_ptr<S::Draw2DT>(d.UnPack());
  t->entity = 0;
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(S::Draw2D::Pack(fbb, t.get()));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}

/// The draws of a frame's overlay, over its steps (none: no steps, or steps without draws).
std::size_t draw_count(const std::vector<std::uint8_t>& snap) {
  std::size_t n = 0;
  if (const auto* steps = root(snap).overlay() ? root(snap).overlay()->steps() : nullptr)
    for (const S::OverlayStep* st : *steps) n += st->draws() ? st->draws()->size() : 0;
  return n;
}

bool same_bits(const Mat4& a, const Mat4& b) {
  for (int k = 0; k < 16; ++k)
    if (std::bit_cast<std::uint64_t>(a[k]) != std::bit_cast<std::uint64_t>(b[k])) return false;
  return true;
}

/// The digits typeset once: one slot node with nine alternates (`slot`), or a Glyph per digit.
struct Digits {
  const Typeset& ts;
  Package s;
  std::uint32_t eq = 0;
  explicit Digits(const Typeset& t, bool slot, std::int64_t frames = 30) : ts(t) {
    s.t().root = s.frames(frames);
    eq = equation(s, kDigits, ts, true, "eq", {-2, 0.25}, false, slot ? 9 : 0);
  }
  std::uint32_t glyph(std::uint32_t k = 0) const { return eq + 1 + k; }
  std::unique_ptr<Built> build() {
    ir::Diagnostics d;
    auto b = build_typeset(s, {eq}, ts, d);
    EXPECT_TRUE(b) << messages(d);
    return b;
  }
};

/// Choice = floor(t * 20): digit k over frames 3k to 3k + 2 at 60 frames a second.
E stepping(Package& s) { return floor(s.b.time() * 20.0); }

// ------------------------------------------------------------------ what draws

TEST(GlyphChoiceEval, ADigitSlotDrawsEachItemWhereTheTypesetterPlacedIt) {
  // The slot stepping 0 to 9 against a Glyph per digit of the same typesetting request: at every
  // frame the slot is the glyph of its digit, the same world transform (T(origin) * local *
  // L(linear) of that item, bit for bit), outline, bounds and draw; trimmed, the same cut.
  const Typeset ts(kDigits);
  ASSERT_EQ(ts.content().item_count, 10u);
  for (const bool trimmed : {false, true}) {
  SCOPED_TRACE(trimmed ? "trimmed" : "whole");
  Digits slot(ts, true), each(ts, false);
  slot.s.base(slot.glyph(), P::Choice, expr({stepping(slot.s).id}));
  if (trimmed) {
    slot.s.base(slot.glyph(), P::TrimEnd, constant({0.5}));
    for (std::uint32_t k = 0; k < 10; ++k) each.s.base(each.glyph(k), P::TrimEnd, constant({0.5}));
  }
  auto a = slot.build(), b = each.build();
  ASSERT_TRUE(a && b);
  auto ea = evaluator(*a), eb = evaluator(*b);
  ASSERT_TRUE(ea && eb);
  std::vector<int> seen(10, 0);
  for (std::int64_t f = 0; f < 30; ++f) {
    SCOPED_TRACE(f);
    const std::uint32_t k = std::uint32_t(f / 3);
    const EvaluatedScene sa = ea->evaluate(f * slot.s.frame), sb = eb->evaluate(f * each.s.frame);
    const EvaluatedNode &x = sa.nodes[slot.glyph()], &y = sb.nodes[each.glyph(k)];
    ASSERT_EQ(x[P::Choice][0], double(k));
    EXPECT_TRUE(same_bits(x.world, y.world));
    ASSERT_EQ(x.geometry.kind, trimmed ? NodeGeometry::Kind::Path : NodeGeometry::Kind::PathResource);
    ASSERT_EQ(x.geometry.kind, y.geometry.kind);
    if (trimmed) {
      EXPECT_EQ(x.geometry.path->verbs, y.geometry.path->verbs);
      EXPECT_EQ(x.geometry.path->points, y.geometry.path->points);
    } else {
      EXPECT_EQ(x.geometry.resource, y.geometry.resource);
    }
    EXPECT_EQ(x.bounds.min, y.bounds.min);
    EXPECT_EQ(x.bounds.max, y.bounds.max);
    const auto snap_a = snapshot_of(*ea, f), snap_b = snapshot_of(*eb, f);
    ASSERT_EQ(step(snap_a).draws()->size(), 1u);
    ASSERT_EQ(step(snap_b).draws()->size(), 10u);
    EXPECT_EQ(draw_bytes(*step(snap_a).draws()->Get(0)), draw_bytes(*step(snap_b).draws()->Get(k)));
    ++seen[k];
  }
  for (int k = 0; k < 10; ++k) EXPECT_EQ(seen[std::size_t(k)], 3) << k;
  }
}

TEST(GlyphChoiceEval, TheEmptyChoiceDrawsNothingAndKeepsChoiceZerosPlacement) {
  // Choice 0 over the first 10 frames, then `empty`: below 0, NaN, not an integer, past the last
  // choice. There the slot has no geometry and no bounds, draws nothing, a box over it holds
  // nothing, and its world transform (a World read included) is choice 0's.
  const Typeset ts(kDigits);
  const double nan = std::numeric_limits<double>::quiet_NaN();
  for (const double empty : {-1.0, nan, 2.5, 10.0}) {
    SCOPED_TRACE(empty);
    Digits slot(ts, true, 20);
    Package& s = slot.s;
    s.base(slot.glyph(), P::Choice,
           expr({select(lt(s.b.time(), s.b.constant(10.0 / 60)), s.b.constant(0), s.b.constant(empty)).id}));
    // Readers: the slot's World x, and the anchor box of its equation (min x, max x).
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const auto reader = s.add(std::move(k), 0, "ValueTracker");
    s.base(reader, P::Value, expr({read(s, slot.glyph(), C::World, 12).id, read(s, slot.eq, C::AnchorBox, 3).id}));
    auto b = slot.build();
    ASSERT_TRUE(b);
    auto e = evaluator(*b);
    ASSERT_TRUE(e);
    const EvaluatedScene shown = e->evaluate(5 * s.frame), hidden = e->evaluate(15 * s.frame);
    const EvaluatedNode &x = shown.nodes[slot.glyph()], &y = hidden.nodes[slot.glyph()];
    EXPECT_EQ(x.geometry.kind, NodeGeometry::Kind::PathResource);
    EXPECT_EQ(y.geometry.kind, NodeGeometry::Kind::None);
    EXPECT_TRUE(y.bounds.empty());
    EXPECT_TRUE(same_bits(x.world, y.world));
    EXPECT_EQ(hidden.nodes[reader][P::Value][0], x.world[12]);
    EXPECT_LT(shown.nodes[reader][P::Value][1], -1);  // the digit's right edge, the equation at x = -2
    EXPECT_EQ(hidden.nodes[reader][P::Value][1], 0);  // Manim's empty box
    const auto drawn = snapshot_of(*e, 5), none = snapshot_of(*e, 15);
    EXPECT_EQ(draw_count(drawn), 1u);
    EXPECT_EQ(draw_count(none), 0u);
  }
}

TEST(GlyphChoiceEval, ABoxReadIsOverTheChosenItemAtTheInstant) {
  // A reader of the slot's anchor and points boxes against readers of each digit's glyph: equal at
  // every frame, bit for bit.
  const Typeset ts(kDigits);
  Digits slot(ts, true), each(ts, false);
  slot.s.base(slot.glyph(), P::Choice, expr({stepping(slot.s).id}));
  auto reader = [](Package& s, std::uint32_t of) {
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const auto t = s.add(std::move(k), 0, "ValueTracker");
    s.base(t, P::Value, expr({read(s, of, C::AnchorBox, 0).id, read(s, of, C::PointsBox, 4).id}));
    return t;
  };
  const auto r = reader(slot.s, slot.glyph());
  std::vector<std::uint32_t> rs;
  for (std::uint32_t k = 0; k < 10; ++k) rs.push_back(reader(each.s, each.glyph(k)));
  auto a = slot.build(), b = each.build();
  ASSERT_TRUE(a && b);
  auto ea = evaluator(*a), eb = evaluator(*b);
  ASSERT_TRUE(ea && eb);
  for (std::int64_t f = 0; f < 30; ++f) {
    SCOPED_TRACE(f);
    const auto va = ea->evaluate(f * slot.s.frame).nodes[r][P::Value];
    const auto vb = eb->evaluate(f * each.s.frame).nodes[rs[std::size_t(f / 3)]][P::Value];
    EXPECT_EQ(std::bit_cast<std::uint64_t>(va[0]), std::bit_cast<std::uint64_t>(vb[0]));
    EXPECT_EQ(std::bit_cast<std::uint64_t>(va[1]), std::bit_cast<std::uint64_t>(vb[1]));
  }
}

TEST(GlyphChoiceEval, AWarpCapturesTheChosenItem) {
  // A constant choice under a warp: the warp's captured points are the chosen item's, as a warp of
  // that digit's own glyph captures them.
  const Typeset ts(kDigits);
  Digits slot(ts, true), each(ts, false);
  auto warp = [](Package& s, std::uint32_t node) {
    S::WarpClipT w;
    w.map = std::make_unique<S::ExprRefT>();
    w.map->outputs = {(s.b.param(1) + s.b.param(0)).id, s.b.param(2).id};
    S::ClipContentUnion u;
    u.Set(std::move(w));
    s.clip(node, P::Geometry, s.t().root, std::move(u));
  };
  slot.s.base(slot.glyph(), P::Choice, constant({3}));
  warp(slot.s, slot.glyph());
  warp(each.s, each.glyph(3));
  auto a = slot.build(), b = each.build();
  ASSERT_TRUE(a && b);
  auto ea = evaluator(*a), eb = evaluator(*b);
  ASSERT_TRUE(ea && eb);
  for (std::int64_t f : {0, 7, 15}) {
    const EvaluatedScene sa = ea->evaluate(f * slot.s.frame), sb = eb->evaluate(f * each.s.frame);
    const EvaluatedNode &x = sa.nodes[slot.glyph()], &y = sb.nodes[each.glyph(3)];
    ASSERT_EQ(x.geometry.kind, NodeGeometry::Kind::Path) << f;
    ASSERT_EQ(y.geometry.kind, NodeGeometry::Kind::Path) << f;
    EXPECT_EQ(x.geometry.path->verbs, y.geometry.path->verbs) << f;
    EXPECT_EQ(x.geometry.path->points, y.geometry.path->points) << f;
  }
}

// ------------------------------------------------------------------ the static path

TEST(GlyphChoiceEval, TheStaticPathDrawsWhatTheReferenceDraws) {
  // A slot stepped by a track (clips only: nothing else of it moves), one by an expression of
  // time that changes within frames and runs past the last choice into the empty one, a constant
  // one, and a trimmed slot whose trim moves and whose choice changes within frames: every frame
  // at 1, 2 and 8 shutter steps, with the static path and without, byte for byte.
  const Typeset ts(kDigits);
  Package s;
  std::vector<std::uint32_t> spans;
  for (int k = 0; k < 4; ++k) spans.push_back(s.frames(3));
  const auto iv = s.frames(12);
  spans.push_back(s.frames(6));
  s.t().root = s.par({s.seq(spans), iv});
  std::vector<std::uint32_t> eqs;
  for (int k = 0; k < 4; ++k)
    eqs.push_back(equation(s, kDigits, ts, true, "eq" + std::to_string(k), {-4 + 2.0 * k, 0}, false, 9));
  // A track of steps: an ExprClip of a constant per span of three frames, the last held.
  for (int k = 0; k < 4; ++k)
    s.expr_clip(eqs[0] + 1, P::Choice, spans[std::size_t(k)], {s.b.constant(double(2 * k + 1)).id});
  s.base(eqs[1] + 1, P::Choice,
         expr({select(lt(s.b.time(), s.b.constant(0.25)), floor(s.b.time() * 90.0), s.b.constant(-1)).id}));
  s.base(eqs[2] + 1, P::Choice, constant({7}));
  s.base(eqs[3] + 1, P::Choice, expr({floor(s.b.time() * 50.0).id}));
  s.tween(eqs[3] + 1, P::TrimEnd, iv, constant({0.25}), constant({1}));
  ir::Diagnostics d;
  auto b = build_typeset(s, eqs, ts, d);
  ASSERT_TRUE(b) << messages(d);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  int moving = 0;
  for (std::uint32_t steps : {1u, 2u, 8u})
    for (std::int64_t f = 0; f < e->duration() + 2; ++f) {
      ir::Diagnostics x, y;
      const auto got = e->snapshot(f, steps, x);
      set_static_path(false);
      const auto want = e->snapshot(f, steps, y);
      set_static_path(true);
      ASSERT_TRUE(got && want) << messages(x) << messages(y);
      ASSERT_EQ(*got, *want) << "frame " << f << " steps " << steps;
      if (root(*got).overlay()->steps()->size() > 1) ++moving;
    }
  EXPECT_GT(moving, 0);
}

// ------------------------------------------------------------------ without alternates

/// Hand glyphs (no typesetting library: the same bits on every IEEE host), no alternates and no
/// Choice: a trim, an opacity tween and a translation tween.
std::unique_ptr<Built> plain_glyphs() {
  Package s;
  const auto a = s.frames(10), b = s.frames(10);
  s.t().root = s.seq({a, b});
  HandEquation h = three_items(s, true);
  s.tween(h.glyphs[0], P::TrimEnd, a, constant({0}), constant({1}));
  s.tween(h.glyphs[1], P::Opacity, b, constant({1}), constant({0.25}));
  s.tween(h.node, P::Translation, a, constant({0, 0, 0}), constant({1, 0.5, 0}));
  return build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
}

TEST(GlyphChoiceEval, WithoutAlternatesOrAChoiceTheSnapshotsAndKeysAreUnchanged) {
  // Every frame's snapshot bytes and frame key, at 1, 2 and 8 shutter steps, digested; the digest
  // is cff4a786's (stage 1, before the pick), recorded on the CPU build machine. The package's
  // bytes hold the schema version, which moves at the slot: printed, compared by hand.
  auto b = plain_glyphs();
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  std::vector<std::uint8_t> all;
  for (std::uint32_t steps : {1u, 2u, 8u})
    for (std::int64_t f = 0; f < e->duration() + 2; ++f) {
      const auto snap = snapshot_of(*e, f, steps);
      const ir::Hash k = ir::frame_key(root(snap));
      all.insert(all.end(), snap.begin(), snap.end());
      all.insert(all.end(), k.bytes.begin(), k.bytes.end());
    }
  const std::string digest = ir::blake3(all).hex();
  std::printf("no-alternates digest: %s (package %s, schema version %u)\n", digest.c_str(),
              ir::blake3(b->file).hex().c_str(), b->container->package()->schema_version());
  EXPECT_EQ(digest, "c440a474369c6fdb7eb28a83eb470a93ce2301958025789acb960ae1de88698d");
}

}  // namespace
}  // namespace palladion::eval::test
