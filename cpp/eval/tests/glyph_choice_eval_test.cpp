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
#include <optional>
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

// ------------------------------------------------------------------ what the build refuses

TEST(GlyphChoiceEval, AConstantChoiceThatReadsAWorldIsRefusedOnceTheBuildHasIt) {
  // The slot's Choice is the World x of a stationary group: constant, but validation cannot
  // evaluate it (the layout comes after). The bake stage does, on the package laid out and
  // typeset: at 1.5 it selects nothing and is refused as the same constant is at validation; at
  // 2 the package builds and the slot draws digit 2.
  const Typeset ts(kDigits);
  auto refusal = [&](bool through_world, double x) {
    Digits slot(ts, true);
    if (through_world) {
      const auto g = slot.s.group();
      slot.s.base(g, P::Translation, constant({x, 0, 0}));
      slot.s.base(slot.glyph(), P::Choice, expr({read(slot.s, g, C::World, 12).id}));
    } else {
      slot.s.base(slot.glyph(), P::Choice, constant({x}));
    }
    ir::Diagnostics d;
    const bool built = build_typeset(slot.s, {slot.eq}, ts, d) != nullptr;
    EXPECT_EQ(built, d.items().empty()) << messages(d);
    return d;
  };
  const ir::Diagnostics at_validation = refusal(false, 1.5), deferred = refusal(true, 1.5);
  ASSERT_EQ(at_validation.items().size(), 1u) << messages(at_validation);
  ASSERT_EQ(deferred.items().size(), 1u) << messages(deferred);
  EXPECT_EQ(messages(deferred), messages(at_validation));
  EXPECT_NE(messages(deferred).find("(Glyph): its choice is the constant 1.5, which selects "
                                    "no item: a constant choice is an integer from 0 to 9"),
            std::string::npos)
      << messages(deferred);
  EXPECT_EQ(deferred.items()[0].node_id, at_validation.items()[0].node_id);
  EXPECT_EQ(deferred.items()[0].line, at_validation.items()[0].line);
  for (const double x : {-2.0, 10.0}) {
    const auto early = refusal(false, x), late = refusal(true, x);
    ASSERT_TRUE(early.contains("PACKAGE_INVALID")) << messages(early);
    EXPECT_NE(messages(early).find("a constant choice is an integer from 0 to 9"), std::string::npos);
    EXPECT_EQ(messages(late), messages(early));
  }
  EXPECT_TRUE(refusal(true, -1).items().empty());
  // In range: built, and drawn.
  Digits slot(ts, true);
  const auto g = slot.s.group();
  slot.s.base(g, P::Translation, constant({2, 0, 0}));
  slot.s.base(slot.glyph(), P::Choice, expr({read(slot.s, g, C::World, 12).id}));
  ir::Diagnostics d;
  const auto b = build_typeset(slot.s, {slot.eq}, ts, d);
  ASSERT_TRUE(b) << messages(d);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const EvaluatedScene scene = e->evaluate(0);
  EXPECT_EQ(scene.nodes[slot.glyph()][P::Choice][0], 2.0);
  EXPECT_EQ(scene.nodes[slot.glyph()].geometry.kind, NodeGeometry::Kind::PathResource);
}

TEST(GlyphChoiceEval, OnlyAChoiceValidationDeferredIsCheckedAtTheBake) {
  // Validation records the glyphs whose constant Choice it could not evaluate; the bake stage
  // checks those alone, and none when there are none: a Choice that varies with time, a
  // constant one, and no Choice at all leave the list empty; a World read fills it.
  const Typeset ts(kDigits);
  auto deferred = [&](int which) {
    Digits slot(ts, true);
    const auto g = slot.s.group();
    if (which == 0) slot.s.base(slot.glyph(), P::Choice, expr({stepping(slot.s).id}));
    if (which == 1) slot.s.base(slot.glyph(), P::Choice, expr({floor(read(slot.s, g, C::Property, 0) + 2.0).id}));
    if (which == 3) slot.s.base(slot.glyph(), P::Choice, expr({read(slot.s, g, C::World, 12).id}));
    ir::Diagnostics d;
    const std::vector<std::uint8_t> wire = slot.s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, d);
    EXPECT_TRUE(pb && ir::validate_stage(*pb, d)) << messages(d);
    EXPECT_EQ(slot.glyph(), 2u);
    return pb ? pb->deferred_choices : std::vector<std::uint32_t>{99};
  };
  EXPECT_TRUE(deferred(0).empty());  // floor(t * 20)
  EXPECT_TRUE(deferred(1).empty());  // a constant validation evaluates
  EXPECT_TRUE(deferred(2).empty());  // no Choice
  EXPECT_EQ(deferred(3), std::vector<std::uint32_t>{2});  // the slot
}

TEST(GlyphChoiceEval, ABuildThatSkipsTheBakeStageIsRefusedForAnUncheckedDeferredChoice) {
  // finish() refuses a deferred choice no bake stage checked, as it refuses a captured outline with no bake:
  // without the check, an invalid constant choice would close into a package that
  // draws nothing and says nothing. A bake before the typesetting has bound the glyph checks
  // nothing and leaves it owed; the bake after it empties the list, and then the build closes.
  const Typeset ts(kDigits);
  enum Bake { None, BeforeTypeset, AfterTypeset };
  for (const Bake bake : {None, BeforeTypeset, AfterTypeset}) {
    SCOPED_TRACE(bake == None ? "no bake stage" : bake == BeforeTypeset ? "baked before the typesetting" : "baked");
    Digits slot(ts, true);
    const auto g = slot.s.group();
    slot.s.base(g, P::Translation, constant({2, 0, 0}));
    slot.s.base(slot.glyph(), P::Choice, expr({read(slot.s, g, C::World, 12).id}));
    slot.s.pkg->composition->nodes[slot.glyph()]->provenance = at_line(23);
    ir::Diagnostics d;
    const std::vector<std::uint8_t> wire = slot.s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, d);
    ASSERT_TRUE(pb && ir::validate_stage(*pb, d)) << messages(d);
    const std::vector<std::uint32_t> owed{slot.glyph()};
    ASSERT_EQ(pb->deferred_choices, owed);
    ASSERT_TRUE(ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d)) << messages(d);
    if (bake == BeforeTypeset) {
      ASSERT_TRUE(ir::bake_stage(*pb, d)) << messages(d);
      EXPECT_EQ(pb->deferred_choices, owed);  // unbound: not checked, still owed
    }
    ASSERT_TRUE(typeset_stage(*pb, slot.eq, ts, glyph_children(*pb)[slot.eq], d)) << messages(d);
    if (bake == AfterTypeset) {
      ASSERT_TRUE(ir::bake_stage(*pb, d)) << messages(d);
      EXPECT_TRUE(pb->deferred_choices.empty());
    }
    ASSERT_TRUE(ir::entity_stage(*pb, d)) << messages(d);
    const auto built = pb->finish(d);
    EXPECT_EQ(bool(built), bake == AfterTypeset) << messages(d);
    if (bake == AfterTypeset) continue;
    ASSERT_EQ(d.items().size(), 1u) << messages(d);
    const ir::Diagnostic& diag = d.items()[0];
    EXPECT_EQ(diag.code->code, "PACKAGE_INVALID");
    EXPECT_NE(diag.message.find("node " + std::to_string(slot.glyph()) +
                                " is a Glyph whose constant Choice validation deferred: no stage"),
              std::string::npos)
        << diag.message;
    EXPECT_EQ(diag.node_id, pb->view().composition()->nodes()->Get(slot.glyph())->id());
    EXPECT_EQ(diag.line, 23u);
  }
}

// ------------------------------------------------------------------ what draws

TEST(GlyphChoiceEval, ADigitSlotDrawsEachItemWhereTheTypesetterPlacedIt) {
  // The slot stepping 0 to 9 against a Glyph per digit of the same typesetting request: at every
  // frame the slot is the glyph of its digit, the same world transform (T(origin) * local *
  // L(linear) of that item, bit for bit), outline, bounds and draw; trimmed, the same cut.
  const Typeset ts(kDigits);
  ASSERT_EQ(ts.content().item_count, 10u);
  for (auto mode : std::array<std::optional<S::TrimMode>, 3>{std::nullopt, S::TrimMode::Proportion,
                                                            S::TrimMode::ArcLength}) {
  const bool trimmed = mode.has_value();
  SCOPED_TRACE(trimmed ? S::EnumNameTrimMode(*mode) : "whole");
  Digits slot(ts, true), each(ts, false);
  slot.s.base(slot.glyph(), P::Choice, expr({stepping(slot.s).id}));
  if (trimmed) {
    auto half = [&](Digits& d, std::uint32_t glyph) {
      d.s.pkg->composition->nodes[glyph]->kind.AsGlyph()->trim_mode = *mode;
      d.s.base(glyph, P::TrimEnd, constant({0.5}));
    };
    half(slot, slot.glyph());
    for (std::uint32_t k = 0; k < 10; ++k) half(each, each.glyph(k));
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

TEST(GlyphChoiceEval, EachChoiceTakesItsItemsOwnLinearPart) {
  // Hand items whose placements differ in their linear parts (the digits' share one scale): item
  // 1 sheared and scaled apart from item 0. A slot whose alternates are items 1 and 2, stepping
  // through them, has at each frame the world transform of the Glyph of its item, bit for bit.
  const std::vector<std::array<double, 6>> placements = {
      {0.5, 0, 0, 0.5, -2, 0}, {0.25, 0.125, -0.375, 0.75, 0, 0.5}, {0.75, 0, 0, 0.375, 2, -0.25}};
  std::int64_t frame = 0;
  auto scene = [&](bool slot, HandEquation& h) {
    Package s;
    frame = s.frame;
    s.t().root = s.frames(9);
    h = three_items(s, !slot);
    h.placements = placements;
    if (slot) {
      S::GlyphT g;
      g.source_start = 0;
      g.source_end = 1;
      for (std::uint32_t k = 1; k < 3; ++k) g.alternates.emplace_back(k, k + 1, 0, 0xFFFFFFFFu);
      S::NodeKindUnion u;
      u.Set(std::move(g));
      const auto n = s.add(std::move(u), h.node, "Glyph");
      s.pkg->composition->nodes[n]->key = "slot";
      s.base(n, P::FillColor, constant({0.9, 0.8, 0.2}));
      s.base(n, P::FillOpacity, constant({1}));
      s.base(n, P::Choice, expr({stepping(s).id}));
      h.glyphs = {n};
    }
    return build_typeset(s, [&](ir::PackageBuild& pb) { h.typeset(pb); });
  };
  HandEquation hs, ho;
  auto a = scene(true, hs), b = scene(false, ho);
  ASSERT_TRUE(a && b);
  auto ea = evaluator(*a), eb = evaluator(*b);
  ASSERT_TRUE(ea && eb);
  for (std::int64_t f = 0; f < 9; ++f) {
    SCOPED_TRACE(f);
    const std::uint32_t k = std::uint32_t(f / 3);
    const EvaluatedScene sa = ea->evaluate(f * frame), sb = eb->evaluate(f * frame);
    const EvaluatedNode &x = sa.nodes[hs.glyphs[0]], &y = sb.nodes[ho.glyphs[k]];
    ASSERT_EQ(x[P::Choice][0], double(k));
    EXPECT_TRUE(same_bits(x.world, y.world));
    EXPECT_EQ(x.geometry.resource, y.geometry.resource);
    EXPECT_EQ(x.bounds.min, y.bounds.min);
    EXPECT_EQ(x.bounds.max, y.bounds.max);
  }
}

TEST(GlyphChoiceEval, ExplicitEmptyHasTheSameDrawsAndKeysAsReachingEmptyInTime) {
  const Typeset ts(kDigits);
  for (const bool alternates : {false, true}) {
    // Without alternates the other nine glyphs remain visible. With them
    // the omitted glyph is the whole equation.
    Digits fixed(ts, alternates), moving(ts, alternates);
    fixed.s.base(fixed.glyph(), P::Choice, constant({-1}));
    auto& b = moving.s.b;
    moving.s.base(moving.glyph(), P::Choice,
                  expr({select(lt(b.time(), b.constant(0.1)), b.constant(0), b.constant(-1)).id}));
    auto a = fixed.build(), m = moving.build();
    ASSERT_TRUE(a && m);
    auto x = evaluator(*a), y = evaluator(*m);
    ASSERT_TRUE(x && y);
    const auto visible = alternates ? 0u : 9u;
    EXPECT_EQ(draw_count(snapshot_of(*y, 0)), visible + 1);
    for (const auto steps : {1u, 8u}) {
      const auto left = snapshot_of(*x, 15, steps), right = snapshot_of(*y, 15, steps);
      EXPECT_EQ(draw_count(left), visible);
      EXPECT_EQ(left, right);
      EXPECT_EQ(ir::frame_key(root(left)), ir::frame_key(root(right)));
    }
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

TEST(GlyphChoiceEval, AStepDrawnWholeInAFrameAnotherStepCutsDrawsTheChosenItemInline) {
  // The slot at choice 3 (not choice 0, whose outline is the node's own), its trim whole up to the
  // middle of frame 0: the frame's first shutter step draws it whole and its second cuts it, so the
  // snapshot draws the first inline from its uncut outline too. That outline is the chosen
  // item's: the first step's draw is the one of a Glyph of digit 3 under the same trim.
  const Typeset ts(kDigits);
  Digits slot(ts, true), each(ts, false);
  slot.s.base(slot.glyph(), P::Choice, constant({3}));
  const auto trim = [](Package& s) { return expr({(1.0 - max(s.b.time() * 60.0 - 0.5, s.b.constant(0.0))).id}); };
  slot.s.base(slot.glyph(), P::TrimEnd, trim(slot.s));
  each.s.base(each.glyph(3), P::TrimEnd, trim(each.s));
  auto a = slot.build(), b = each.build();
  ASSERT_TRUE(a && b);
  auto ea = evaluator(*a), eb = evaluator(*b);
  ASSERT_TRUE(ea && eb);
  const auto times = ea->step_times(0, {2});
  ASSERT_EQ(times.size(), 2u);
  ASSERT_EQ(ea->evaluate(times[0]).nodes[slot.glyph()].geometry.kind, NodeGeometry::Kind::PathResource);
  ASSERT_EQ(ea->evaluate(times[1]).nodes[slot.glyph()].geometry.kind, NodeGeometry::Kind::Path);
  const auto snap_a = snapshot_of(*ea, 0, 2), snap_b = snapshot_of(*eb, 0, 2);
  ASSERT_EQ(root(snap_a).overlay()->steps()->size(), 2u);
  for (std::uint32_t k : {0u, 1u}) {
    SCOPED_TRACE(k);
    ASSERT_EQ(step(snap_a, k).draws()->size(), 1u);
    ASSERT_EQ(step(snap_b, k).draws()->size(), 10u);
    const S::Draw2D& x = *step(snap_a, k).draws()->Get(0);
    EXPECT_EQ(x.geometry_type(), S::Geometry2D::InlinePath);
    EXPECT_EQ(draw_bytes(x), draw_bytes(*step(snap_b, k).draws()->Get(3)));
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
      const auto got = e->snapshot(f, {steps}, x);
      set_static_path(false);
      const auto want = e->snapshot(f, {steps}, y);
      set_static_path(true);
      ASSERT_TRUE(got && want) << messages(x) << messages(y);
      ASSERT_EQ(*got, *want) << "frame " << f << " steps " << steps;
      if (root(*got).overlay()->steps()->size() > 1) ++moving;
    }
  EXPECT_GT(moving, 0);
}

TEST(GlyphChoiceEval, OnlyAChoiceThatChangesWithinAFrameRunsItsStepsAgain) {
  // The shutter's rerun list (varying_steps): a slot whose choice is the constant 7 holds over
  // every frame, its Choice, transform and geometry steps never run again; one whose choice is
  // floor(t * 90) changes within each frame at 8 steps, and its three run again there.
  const Typeset ts(kDigits);
  Package s;
  s.t().root = s.frames(6);
  const auto still = equation(s, kDigits, ts, true, "still", {-2, 0}, false, 9) + 1;
  const auto moving = equation(s, kDigits, ts, true, "moving", {2, 0}, false, 9) + 1;
  s.base(still, P::Choice, constant({7}));
  s.base(moving, P::Choice, expr({floor(s.b.time() * 90.0).id}));
  ir::Diagnostics d;
  auto b = build_typeset(s, {still - 1, moving - 1}, ts, d);
  ASSERT_TRUE(b) << messages(d);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  const SceneEvaluator::Impl& impl = impl_of(*e);
  // Each slot's Choice, transform and geometry steps, by position in the order.
  auto steps_of = [&](std::uint32_t n) {
    std::vector<std::uint32_t> out;
    for (std::uint32_t k = 0; k < impl.order.size(); ++k) {
      const EvalStep& st = impl.order[k];
      if (st.node == n && (st.kind == EvalStep::Kind::Transform || st.kind == EvalStep::Kind::Geometry ||
                           (st.kind == EvalStep::Kind::Property && st.property == P::Choice)))
        out.push_back(k);
    }
    EXPECT_EQ(out.size(), 3u) << n;
    return out;
  };
  const auto held = steps_of(still), changing = steps_of(moving);
  for (std::int64_t f = 0; f < 6; ++f) {
    SCOPED_TRACE(f);
    const auto times = e->step_times(f, {8});
    const auto rerun = impl.varying_steps(times.front(), times.back());
    // floor(t * 90) moves by 1.5 a frame: it changes between the frame's first and last steps.
    ASSERT_NE(e->evaluate(times.front()).nodes[moving][P::Choice][0],
              e->evaluate(times.back()).nodes[moving][P::Choice][0]);
    for (std::uint32_t k : held) EXPECT_FALSE(std::count(rerun.begin(), rerun.end(), k)) << k;
    for (std::uint32_t k : changing) EXPECT_TRUE(std::count(rerun.begin(), rerun.end(), k)) << k;
  }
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
  // Every frame's snapshot bytes and frame key, at 1, 2 and 8 shutter steps, digested; the snapshots'
  // digest is trunk 7ec39866's, recorded on the CPU build machine (the bytes and keys together were
  // cff4a786's, stage 1, before the pick, until the keys moved). The package's bytes hold the
  // schema version, which moves at the slot: printed, compared by hand. Schema 41 moved both once: a frame without light
  // holds no environment, and the view holds its look. The blurred frames' moved
  // when a shutter's steps came to stand in the middle of their parts.
  auto b = plain_glyphs();
  ASSERT_TRUE(b);
  auto e = evaluator(*b);
  ASSERT_TRUE(e);
  // The keys digested apart: each hashes its snapshot's canonical encoding, which holds a presence
  // byte for every member of a snapshot table, an absent one's included, so the keys move once with
  // each member a table gains (Draw2D.scene_map, C3 V1's view group) while the snapshots keep their bytes.
  const FramesDigest sharp = digest_of_frames(*e, {1}), blurred = digest_of_frames(*e, {2, 8});
  std::printf("no-alternates digests: sharp %s, keys %s; blurred %s, keys %s (package %s, schema version %u)\n", sharp.snapshots.c_str(),
              sharp.keys.c_str(), blurred.snapshots.c_str(), blurred.keys.c_str(), ir::blake3(b->file).hex().c_str(),
              b->container->package()->schema_version());
  EXPECT_EQ(sharp.snapshots, "541ece2d01fd91fc0c245cb5e93d50397645a1d0dde5ba3c831aca29d8ed8ccf");
  EXPECT_EQ(sharp.keys, "df364c8c300db67ccd1ebed66becb0a5e56a1d73a8eda9accae3107cebb17af7");
  EXPECT_EQ(blurred.snapshots, "b413e988fd93c2d064c02103a20ed4925f982d795c3ed682c1def701b3fd3c18");
  EXPECT_EQ(blurred.keys, "231168ff3448a05f4cdeae32778aa4d893e84bc5d6502e64e197723bb66cd80c");
}

}  // namespace
}  // namespace palladion::eval::test
