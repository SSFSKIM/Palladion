// A Glyph's alternates and its Choice (C3 AD9, V1): what the build refuses of the selecting value.
// Choice on any other node kind; a Choice that varies with time on a glyph whose geometry a warp
// writes; a constant Choice that selects no item. The pick itself is the evaluator's (stage 2).
#include <gtest/gtest.h>

#include <cmath>
#include <algorithm>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "hand_glyphs.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/validate.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;

/// The three-item equation of hand_glyphs.h, its first glyph given `alternates` alternates (keys
/// that need not name items: validation does not bind).
struct Choosing {
  Package s;
  std::uint32_t glyph = 0;
  std::uint32_t iv = 0, later = 0;

  explicit Choosing(std::uint32_t alternates = 2) {
    iv = s.frames(10);
    later = s.frames(10);
    s.t().root = s.seq({iv, later});
    glyph = three_items(s, true).glyphs[0];
    auto& alts = s.pkg->composition->nodes[glyph]->kind.AsGlyph()->alternates;
    for (std::uint32_t k = 0; k < alternates; ++k) alts.emplace_back(10 + k, 11 + k, 0, 0xFFFFFFFFu);
  }
  void warp(std::uint32_t interval) {
    S::WarpClipT w;
    w.map = std::make_unique<S::ExprRefT>();
    w.map->outputs = {s.b.param(1).id, s.b.param(2).id};
    S::ClipContentUnion u;
    u.Set(std::move(w));
    s.clip(glyph, P::Geometry, interval, std::move(u));
  }
};

/// Adds a read to the package and returns its leaf.
E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

/// What check_choices adds for the package, with the binding times through reads validation computes.
ir::Diagnostics choices(Package& s) {
  const S::ScenePackage& pkg = s.pack();
  const Graph graph = from_schema(pkg.composition()->expr());
  std::string error;
  const auto own = validate(graph, std::uint32_t(s.pkg->runtime_inputs.size()), error);
  EXPECT_TRUE(!own.empty() || graph.nodes.empty()) << error;
  ir::Diagnostics d;
  const auto through = facts_through_reads(pkg, graph, own, d);
  EXPECT_TRUE(through) << messages(d);
  if (through) check_choices(pkg, graph, *through, d);
  return d;
}

/// What validate_expressions adds for the package.
ir::Diagnostics validated(Package& s) {
  ir::Diagnostics d;
  validate_expressions(s.pack(), d);
  return d;
}

const char* kWarp = "its choice varies with time and its Geometry track holds a WarpClip";
const char* kConstant = "which selects no item";

bool has(const ir::Diagnostics& d, const char* text) { return messages(d).find(text) != std::string::npos; }

// ------------------------------------------------------------------ the node kind

TEST(GlyphChoice, IsRefusedOnEveryKindButAGlyph) {
  auto add = [](Package& s, auto table, const char* name) {
    S::NodeKindUnion k;
    k.Set(std::move(table));
    return s.add(std::move(k), 0, name);
  };
  struct Case {
    const char* kind;
    std::function<std::uint32_t(Package&)> make;
  };
  const Case cases[] = {
      {"Group", [](Package& s) { return s.group(); }},
      {"Path2D", [](Package& s) { return s.path(0, unit_square()); }},
      {"Tracker", [&](Package& s) { return add(s, S::TrackerT{}, "ValueTracker"); }},
      {"Camera", [](Package& s) { return s.camera(); }},
      {"Surface", [](Package& s) { return s.mesh(0); }},
      {"Equation", [](Package& s) { return three_items(s, true).node; }},
  };
  for (const Case& c : cases)
    for (bool tracked : {false, true}) {
      SCOPED_TRACE(std::string(c.kind) + (tracked ? ", tracked" : ", set"));
      Package s;
      const auto iv = s.frames(4);
      s.t().root = s.seq({iv});
      const auto n = c.make(s);
      if (tracked)
        s.tween(n, P::Choice, iv, constant({0}), constant({1}));
      else
        s.base(n, P::Choice, constant({0}));
      const ir::Diagnostics d = validated(s);
      const std::string want =
          "PACKAGE_INVALID: node " + std::to_string(n) + " (" + c.kind + "): choice selects the item a Glyph draws";
      EXPECT_NE(messages(d).find(want), std::string::npos) << messages(d);
      EXPECT_EQ(has(d, "set it on its Glyph nodes"), std::string(c.kind) == "Equation") << messages(d);
    }
  // On a glyph, set or tracked, the kind is right: refused only as not evaluated yet (stage 2).
  for (bool tracked : {false, true}) {
    Choosing c;
    if (tracked)
      c.s.tween(c.glyph, P::Choice, c.iv, constant({0}), constant({1}));
    else
      c.s.base(c.glyph, P::Choice, constant({2}));
    const ir::Diagnostics d = validated(c.s);
    EXPECT_FALSE(d.contains("PACKAGE_INVALID")) << messages(d);
    EXPECT_TRUE(has(d, "the property choice is not evaluated yet")) << messages(d);
  }
  // Every property a node states is checked: a trim, valid on a path, does not hide its choice.
  {
    Package s;
    s.t().root = s.seq({s.frames(4)});
    const auto path = s.path(0, unit_square());
    s.base(path, P::TrimEnd, constant({0.5}));
    s.base(path, P::Choice, constant({0}));
    const ir::Diagnostics d = validated(s);
    EXPECT_TRUE(has(d, ("node " + std::to_string(path) + " (Path2D): choice selects the item a Glyph draws").c_str()))
        << messages(d);
  }
  // A Choice track with no clip states nothing.
  Choosing c;
  c.s.track(c.s.group(), P::Choice);
  const ir::Diagnostics d = validated(c.s);
  EXPECT_TRUE(d.items().empty()) << messages(d);
}

// ------------------------------------------------------------------ under a warp

TEST(GlyphChoice, ThatVariesWithTimeUnderAWarpIsRefused) {
  // Tracked, from an expression of time, through a read of something that varies with time; and a
  // Choice key after the warp clip's end, since the clip's geometry holds after it.
  enum Form { Tween, TweenAfterTheWarp, Time, ReadOfTime };
  for (Form form : {Tween, TweenAfterTheWarp, Time, ReadOfTime}) {
    SCOPED_TRACE(int(form));
    Choosing c;
    c.warp(c.iv);
    switch (form) {
      case Tween: c.s.tween(c.glyph, P::Choice, c.iv, constant({0}), constant({2})); break;
      case TweenAfterTheWarp: c.s.tween(c.glyph, P::Choice, c.later, constant({1}), constant({1})); break;
      case Time: c.s.base(c.glyph, P::Choice, expr({floor(c.s.b.time()).id})); break;
      case ReadOfTime: {
        const auto other = c.s.group();
        c.s.base(other, P::Opacity, expr({c.s.b.time().id}));
        c.s.base(c.glyph, P::Choice, expr({read(c.s, other, C::Property, 0, P::Opacity).id}));
        break;
      }
    }
    // Through the build's validation, warps being evaluated, and through check_choices alone.
    for (const ir::Diagnostics& d : {validated(c.s), choices(c.s)}) {
      EXPECT_TRUE(d.contains("PACKAGE_INVALID")) << messages(d);
      EXPECT_TRUE(has(d, ("node " + std::to_string(c.glyph) + " (Glyph): " + kWarp).c_str())) << messages(d);
    }
  }
}

TEST(GlyphChoice, ThatDoesNotVaryWithTimeOrHasNoWarpIsNotRefused) {
  enum Form { ConstantUnderAWarp, RuntimeInputUnderAWarp, UnsetUnderAWarp, TimeWithoutAWarp, WarpOfAnotherGlyph };
  for (Form form :
       {ConstantUnderAWarp, RuntimeInputUnderAWarp, UnsetUnderAWarp, TimeWithoutAWarp, WarpOfAnotherGlyph}) {
    SCOPED_TRACE(int(form));
    Choosing c;
    switch (form) {
      case ConstantUnderAWarp:
        c.warp(c.iv);
        c.s.base(c.glyph, P::Choice, constant({1}));
        break;
      case RuntimeInputUnderAWarp:
        c.warp(c.iv);
        c.s.base(c.glyph, P::Choice, expr({c.s.slider("digit").id}));
        break;
      case UnsetUnderAWarp: c.warp(c.iv); break;
      case TimeWithoutAWarp: c.s.tween(c.glyph, P::Choice, c.iv, constant({0}), constant({2})); break;
      case WarpOfAnotherGlyph: {
        c.s.tween(c.glyph, P::Choice, c.iv, constant({0}), constant({2}));
        const std::uint32_t mine = c.glyph;
        c.glyph = mine + 1;  // the equation's second glyph
        c.warp(c.iv);
        break;
      }
    }
    const ir::Diagnostics d = choices(c.s);
    EXPECT_TRUE(d.items().empty()) << messages(d);
    const ir::Diagnostics v = validated(c.s);
    EXPECT_FALSE(v.contains("PACKAGE_INVALID")) << messages(v);
  }
}

// ------------------------------------------------------------------ a constant

TEST(GlyphChoice, AConstantThatSelectsNoItemIsRefusedAtBuild) {
  const double nan = std::numeric_limits<double>::quiet_NaN(), inf = std::numeric_limits<double>::infinity();
  struct Case {
    double v;
    std::uint32_t alternates;
    bool refused;
  };
  const Case cases[] = {
      {0, 0, false}, {0, 2, false}, {1, 2, false}, {2, 2, false}, {-0.0, 2, false},
      {1, 0, true},  {3, 2, true},  {-1, 2, true}, {1.5, 2, true}, {nan, 2, true}, {inf, 2, true}, {-inf, 2, true},
  };
  for (const Case& k : cases)
    for (bool expression : {false, true}) {
      SCOPED_TRACE(std::to_string(k.v) + " of " + std::to_string(k.alternates) + (expression ? ", an expression" : ""));
      Choosing c(k.alternates);
      if (expression)  // constants alone, so constant: evaluated at build
        c.s.base(c.glyph, P::Choice, expr({(c.s.b.constant(k.v) + 0.0).id}));
      else
        c.s.base(c.glyph, P::Choice, constant({k.v}));
      const ir::Diagnostics d = validated(c.s);  // through validate_expressions, as the build runs it
      EXPECT_EQ(has(d, kConstant), k.refused) << messages(d);
      EXPECT_EQ(d.contains("PACKAGE_INVALID"), k.refused) << messages(d);
      if (k.refused)
        EXPECT_TRUE(has(d, ("an integer from 0 to " + std::to_string(k.alternates)).c_str())) << messages(d);
    }
  // Not constant: a value tracked over time, or given by a runtime input, is the empty choice where
  // it selects nothing, and no refusal.
  {
    Choosing c;
    c.s.base(c.glyph, P::Choice, constant({1.5}));
    c.s.tween(c.glyph, P::Choice, c.iv, constant({0}), constant({1}));
    EXPECT_FALSE(has(choices(c.s), kConstant));
  }
  {
    Choosing c;
    c.s.base(c.glyph, P::Choice, expr({(c.s.slider("digit") - 7.5).id}));
    EXPECT_FALSE(has(choices(c.s), kConstant));
  }
}

// ------------------------------------------------------------------ reads of a choice

TEST(GlyphChoice, AReadOfAChoiceNamesAGlyphAndWaitsForTheEvaluator) {
  // Of a Tracker: invalid, naming the read and the node.
  {
    Choosing c;
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const auto tracker = c.s.add(std::move(k), 0, "ValueTracker");
    const auto other = c.s.group();
    c.s.base(other, P::Opacity, expr({read(c.s, tracker, C::Property, 0, P::Choice).id}));
    const ir::Diagnostics d = validated(c.s);
    EXPECT_TRUE(has(d, ("PACKAGE_INVALID: Composition.reads[0] reads choice of node " + std::to_string(tracker) +
                        " (Tracker)").c_str()))
        << messages(d);
  }
  // Of a glyph: well formed, and a use of Choice, refused until the evaluator draws it (stage 2).
  {
    Choosing c;
    const auto other = c.s.group();
    c.s.base(other, P::Opacity, expr({read(c.s, c.glyph, C::Property, 0, P::Choice).id}));
    const ir::Diagnostics d = validated(c.s);
    EXPECT_FALSE(d.contains("PACKAGE_INVALID")) << messages(d);
    EXPECT_TRUE(has(d, "Composition.reads[0]: the property choice is not evaluated yet")) << messages(d);
  }
}

// ------------------------------------------------------------------ a constant through what it reads

TEST(GlyphChoice, AConstantThroughReadsOfConstantsIsCheckedAtBuild) {
  auto tracker = [](Package& s, double value, bool set = true) {
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    const auto t = s.add(std::move(k), 0, "ValueTracker");
    if (set) s.base(t, P::Value, constant({value, 0}));
    return t;
  };
  struct Case {
    const char* what;
    std::function<E(Choosing&)> choice;
    bool refused;
  };
  const Case cases[] = {
      {"a tracker at 1.5", [&](Choosing& c) { return read(c.s, tracker(c.s, 1.5), C::Property, 0, P::Value); }, true},
      {"a tracker at 2", [&](Choosing& c) { return read(c.s, tracker(c.s, 2), C::Property, 0, P::Value); }, false},
      {"a tracker unset (0)",
       [&](Choosing& c) { return read(c.s, tracker(c.s, 0, false), C::Property, 0, P::Value); }, false},
      {"a tracker at 3, past two alternates",
       [&](Choosing& c) { return read(c.s, tracker(c.s, 3), C::Property, 0, P::Value); }, true},
      {"a tracker whose value reads another's (1 + 0.5)",
       [&](Choosing& c) {
         const auto a = tracker(c.s, 1);
         const auto b = tracker(c.s, 0, false);
         c.s.base(b, P::Value, expr({(read(c.s, a, C::Property, 0, P::Value) + 0.5).id, c.s.b.constant(0).id}));
         return read(c.s, b, C::Property, 0, P::Value);
       },
       true},
      {"an unset rotation's w (1)",
       [&](Choosing& c) { return read(c.s, c.s.group(), C::Property, 3, P::Rotation); }, false},
  };
  for (const Case& k : cases) {
    SCOPED_TRACE(k.what);
    Choosing c;
    c.s.base(c.glyph, P::Choice, expr({k.choice(c).id}));
    const ir::Diagnostics d = validated(c.s);
    EXPECT_EQ(has(d, kConstant), k.refused) << messages(d);
  }
  // A tracked tracker is no constant: the empty choice where it selects nothing, no refusal.
  {
    Choosing c;
    const auto t = tracker(c.s, 1.5);
    c.s.tween(t, P::Value, c.iv, constant({0, 0}), constant({1, 0}));
    c.s.base(c.glyph, P::Choice, expr({read(c.s, t, C::Property, 0, P::Value).id}));
    EXPECT_FALSE(has(validated(c.s), kConstant));
  }
  // A world or box read is not resolved at validation (the layout and the typeset outlines come
  // after it): not checked at build, the empty choice where it selects nothing (check_choices).
  {
    Choosing c;
    const auto g = c.s.group();
    c.s.base(g, P::Translation, constant({1.5, 0, 0}));
    c.s.base(c.glyph, P::Choice, expr({read(c.s, g, C::World, 12, P::Translation).id}));
    EXPECT_FALSE(has(validated(c.s), kConstant));
  }
}

TEST(GlyphChoice, AMorphsOwnPropertiesAreConstantsAndItsStyleIsNot) {
  // A morph's fill and stroke are computed from its progress (morph_bake.h): not resolved at
  // validation. Its other properties are its own, read as any node's.
  for (const auto& [property, refused] : {std::pair{P::Angle, true}, std::pair{P::FillOpacity, false}}) {
    SCOPED_TRACE(int(property));
    Choosing c;
    const auto a = c.s.path(0, unit_square()), b = c.s.path(0, unit_square());
    S::MorphT m;
    m.source = a;
    m.target = b;
    m.interval = c.iv;
    S::Path2DT path;
    path.source.Set(std::move(m));
    S::NodeKindUnion k;
    k.Set(std::move(path));
    const auto morph = c.s.add(std::move(k), 0, "Morph");
    c.s.base(morph, property, constant({1.5}));
    c.s.base(c.glyph, P::Choice, expr({read(c.s, morph, C::Property, 0, property).id}));
    const ir::Diagnostics d = validated(c.s);
    EXPECT_EQ(has(d, kConstant), refused) << messages(d);
  }
}

TEST(GlyphChoice, ALongChainOfConstantReadsResolves) {
  // 20000 trackers, each the one before plus 0, the first at 1.5: resolved through every read,
  // with one buffer and no recursion (validate.cpp Constants).
  constexpr std::uint32_t kChain = 20000;
  Choosing c;
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  std::uint32_t prev = c.s.add(std::move(k), 0, "ValueTracker");
  c.s.base(prev, P::Value, constant({1.5, 0}));
  for (std::uint32_t i = 1; i < kChain; ++i) {
    S::NodeKindUnion u;
    u.Set(S::TrackerT{});
    const auto t = c.s.add(std::move(u), 0, "ValueTracker");
    c.s.base(t, P::Value, expr({(read(c.s, prev, C::Property, 0, P::Value) + 0.0).id, c.s.b.constant(0).id}));
    prev = t;
  }
  c.s.base(c.glyph, P::Choice, expr({read(c.s, prev, C::Property, 0, P::Value).id}));
  const ir::Diagnostics d = validated(c.s);
  EXPECT_TRUE(has(d, "its choice is the constant 1.5")) << messages(d).substr(0, 2000);
}

TEST(GlyphChoice, AConstantFromASampledTableIsEvaluatedWithItsResource) {
  // Through the build (validate_stage hands validation the package's resources): the table
  // [0, 2] over [0, 1] gives 1 at 0.5 and 1.5 at 0.75.
  for (const auto& [x, refused] : {std::pair{0.5, false}, std::pair{0.75, true}}) {
    SCOPED_TRACE(x);
    Choosing c;
    std::vector<std::uint8_t> bytes = sampled_function(0, 1, 1, {0, 2});
    const auto table = sampled_table(bytes);
    ASSERT_TRUE(table);
    const std::uint32_t r = c.s.resource(std::move(bytes));
    const E v = c.s.b.sampled(std::make_shared<const SampledTable>(*table), r, c.s.b.constant(x));
    c.s.base(c.glyph, P::Choice, expr({v.id}));
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(c.s.wire(), d));  // a Choice is not evaluated yet (stage 2)
    EXPECT_EQ(has(d, kConstant), refused) << messages(d);
  }
}

// ------------------------------------------------------------------ a glyph's placement follows its choice

TEST(GlyphChoice, AWorldOrBoxReadOfAGlyphCarriesItsChoice) {
  // A warped glyph whose Choice reads the world or the box of a second glyph, whose own Choice
  // time drives: the read varies with time, through the chosen item's placement.
  for (C channel : {C::World, C::AnchorBox}) {
    SCOPED_TRACE(int(channel));
    Choosing c;
    const auto second = c.glyph + 1;  // the equation's second glyph
    c.s.pkg->composition->nodes[second]->kind.AsGlyph()->alternates.emplace_back(20, 21, 0, 0xFFFFFFFFu);
    c.s.tween(second, P::Choice, c.iv, constant({0}), constant({1}));
    c.warp(c.iv);
    c.s.base(c.glyph, P::Choice, expr({floor(read(c.s, second, channel, channel == C::World ? 12 : 0, P::Translation)).id}));
    const ir::Diagnostics d = validated(c.s);
    EXPECT_TRUE(has(d, ("node " + std::to_string(c.glyph) + " (Glyph): " + kWarp).c_str())) << messages(d);
  }
  // Its transform step waits for its Choice: a Choice that reads the glyph's own world or box is a
  // cycle of reads.
  for (C channel : {C::World, C::AnchorBox}) {
    SCOPED_TRACE(int(channel));
    Choosing c;
    c.s.base(c.glyph, P::Choice, expr({read(c.s, c.glyph, channel, channel == C::World ? 12 : 0, P::Translation).id}));
    const ir::Diagnostics d = validated(c.s);
    EXPECT_TRUE(d.contains("EXPR_READ_CYCLE")) << messages(d);
  }
  // What a glyph reaches through its Choice's reads (NodeReach): the node its Choice reads.
  {
    Choosing c;
    const auto other = c.s.group();
    c.s.base(c.glyph, P::Choice, expr({read(c.s, other, C::Property, 0, P::Opacity).id}));
    ir::Diagnostics d;
    const auto reach = NodeReach::of(c.s.pack(), d);
    ASSERT_TRUE(reach) << messages(d);
    const auto reached = reach->reached(c.glyph, d);
    ASSERT_TRUE(reached) << messages(d);
    EXPECT_NE(std::find(reached->begin(), reached->end(), other), reached->end());
  }
}

}  // namespace
}  // namespace palladion::eval::test
