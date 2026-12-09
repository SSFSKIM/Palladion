// A Glyph's alternates and its Choice (C3 AD9, V1): what the build refuses of the selecting value.
// Choice on any other node kind; a Choice that varies with time on a glyph whose geometry a warp
// writes; a constant Choice that selects no item. The pick itself is the evaluator's (stage 2).
#include <gtest/gtest.h>

#include <cmath>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "hand_glyphs.h"
#include "palladion/eval/reads.h"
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

}  // namespace
}  // namespace palladion::eval::test
