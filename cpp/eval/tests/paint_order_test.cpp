// The two members that make a node's place and its drawing order free of Manim's shapes (package.fbs Skew, Order and
// Node.order_by): a transform of any linear map, against matrix products, and a drawing order beside a named node,
// against a sort written from the rule (order_scene.h), alone and among layers; and what is refused by name.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <random>
#include <string>
#include <tuple>
#include <vector>

#include "../src/scene_impl.h"
#include "order_scene.h"
#include "palladion/eval/paint_order.h"
#include "palladion/ir/snapshot.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using M3 = std::array<std::array<double, 3>, 3>;

M3 times(const M3& a, const M3& b) {
  M3 out{};
  for (int r = 0; r < 3; ++r)
    for (int c = 0; c < 3; ++c)
      for (int k = 0; k < 3; ++k) out[r][c] += a[r][k] * b[k][c];
  return out;
}
M3 turned(const std::array<double, 4>& q) {
  const auto [x, y, z, w] = q;
  return {{{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
           {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
           {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}}};
}

// -- Skew -------------------------------------------------------------------------------------------------------------

TEST(Skew, ALinearPartIsTheProductOfItsFourMaps) {
  std::mt19937 rng(7);
  const auto real = [&](double lo, double hi) { return lo + (hi - lo) * double(rng() % 100000) / 100000.0; };
  for (int k = 0; k < 2000; ++k) {
    const std::array<double, 4> q = unit_quaternion({real(-1, 1), real(-1, 1), real(-1, 1), real(-1, 1)});
    const double angle = real(-7, 7);
    const std::array<double, 4> skew{k % 3 ? real(-3, 3) : 0, k % 5 ? real(-3, 3) : 0, k % 7 ? real(-3, 3) : 0, 0};
    const std::array<double, 4> scale{real(-3, 3), real(-3, 3), real(-3, 3), 0};
    const double c = std::cos(angle), s = std::sin(angle);
    const M3 whole = times(times(times(turned(q), {{{c, -s, 0}, {s, c, 0}, {0, 0, 1}}}),
                                 {{{1, skew[0], skew[1]}, {0, 1, skew[2]}, {0, 0, 1}}}),
                           {{{scale[0], 0, 0}, {0, scale[1], 0}, {0, 0, scale[2]}}});
    const Linear got = linear_part(q, angle, skew, scale);
    for (int r = 0; r < 3; ++r)
      for (int j = 0; j < 3; ++j) EXPECT_NEAR(got[r][j], whole[r][j], 1e-13) << k << " at " << r << ", " << j;
  }
}

/// With no skew a node's matrix is to the bit what it was before the member: R * Rz * S, each sum in its order.
TEST(Skew, WithoutOneTheMatrixIsTheOneBeforeIt) {
  std::mt19937 rng(11);
  const auto real = [&](double lo, double hi) { return lo + (hi - lo) * double(rng() % 100000) / 100000.0; };
  for (int k = 0; k < 500; ++k) {
    const std::array<double, 4> q = unit_quaternion({real(-1, 1), real(-1, 1), real(-1, 1), real(-1, 1)});
    const std::array<double, 4> scale{real(-3, 3), real(-3, 3), real(-3, 3), 0};
    const double angle = real(-7, 7);
    const Turn turn = turn_of(angle);
    const M3 r = turned(q), rz{{{turn.cos, -turn.sin, 0}, {turn.sin, turn.cos, 0}, {0, 0, 1}}};
    const Linear got = linear_part(q, angle, {0, -0.0, 0, 0}, scale);
    for (int row = 0; row < 3; ++row)
      for (int col = 0; col < 3; ++col) {
        double v = 0;
        for (int j = 0; j < 3; ++j) v = v + (r[row][j] * rz[j][col]);
        EXPECT_EQ(got[row][col], v * scale[col]);
      }
  }
}

/// A square through a skew: its draw's transform, its bounds and its box, and a read of the skew and of the place it
/// makes, all of one matrix; tweened, half way is the matrix of half the skew.
TEST(Skew, IsInThePlaceTheBoundsTheBoxAndEveryRead) {
  Package s;
  const auto a = s.path(0, unit_square());
  s.base(a, P::FillOpacity, constant({1}));
  s.base(a, P::Translation, constant({1, 2, 0}));
  s.base(a, P::Angle, constant({0.5}));
  s.base(a, P::Scale, constant({2, 0.5, 1}));
  const auto iv = s.frames(10);
  s.t().root = s.seq({iv, s.frames(10)});
  s.tween(a, P::Skew, iv, constant({0, 0, 0}), constant({1.5, 0, 0}));
  const auto read = [&](std::uint32_t node, S::ReadChannel channel, std::uint32_t component, P property = P::Translation) {
    auto r = std::make_unique<S::ReadT>();
    r->node = node, r->channel = channel, r->property = property, r->component = component;
    s.pkg->composition->reads.push_back(std::move(r));
    return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1)).id;
  };
  const auto follows = s.path(0, unit_square());
  s.base(follows, P::Translation, expr({read(a, S::ReadChannel::Property, 0, P::Skew), read(a, S::ReadChannel::World, 4),
                                        read(a, S::ReadChannel::AnchorBox, 3)}));
  const auto b = build(s);
  ASSERT_TRUE(b);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  for (const std::int64_t f : {0, 5, 10, 15}) {
    const double k = 1.5 * std::min(1.0, double(f) / 10);
    const EvaluatedScene at = e->evaluate(f * s.frame);
    const Linear l = linear_part({0, 0, 0, 1}, 0.5, {k, 0, 0, 0}, {2, 0.5, 1, 0});
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) EXPECT_EQ(at.nodes[a].world[std::size_t(c * 4 + r)], l[r][c]) << f;
    const double right = 1 + std::abs(l[0][0]) + std::abs(l[0][1]);
    EXPECT_NEAR(at.nodes[a].bounds.max[0], right, 1e-12);
    EXPECT_EQ(at.nodes[follows][P::Translation][0], k);
    EXPECT_EQ(at.nodes[follows][P::Translation][1], l[0][1]);
    EXPECT_NEAR(at.nodes[follows][P::Translation][2], right, 1e-12);
    const auto bytes = snapshot_of(*e, f);
    const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws();
    ASSERT_GE(draws->size(), 1u);
    EXPECT_EQ(draws->Get(0)->transform()->m()->Get(2), float(l[0][1]));
  }
}

// -- Order ------------------------------------------------------------------------------------------------------------

TEST(Order, RandomTreesAreDrawnAsTheRuleSortsThem) {
  std::size_t placed = 0, drawn = 0;
  for (std::uint32_t seed = 1; seed <= 200; ++seed) {
    OrderScene o = order_scene(seed, 6 + seed % 40, 12, seed % 4 == 0);
    const auto b = build(*o.package);
    ASSERT_TRUE(b) << "seed " << seed;
    const auto e = evaluator(*b);
    ASSERT_TRUE(e) << "seed " << seed;
    const std::vector<Ordered> ordered = ordered_nodes(*b->container->package()->composition());
    std::vector<std::vector<std::uint32_t>> children(o.nodes.size());
    for (std::uint32_t i = 1; i < o.nodes.size(); ++i) children[std::size_t(o.nodes[i].parent)].push_back(i);
    for (std::int64_t f = 0; f < o.frames; ++f) {
      const std::vector<std::uint32_t> want = o.drawn(std::size_t(f));
      const auto bytes = snapshot_of(*e, f, 2);
      ASSERT_EQ(messages(ir::validate_snapshot(bytes, 2)), "") << "seed " << seed << " frame " << f;
      std::vector<std::uint32_t> got;
      if (const auto* draws = root(bytes).overlay()->steps()->Get(0)->draws())
        for (const S::Draw2D* d : *draws) got.push_back(d->entity());
      std::vector<std::uint32_t> entities;
      for (std::uint32_t i : want) entities.push_back(e->entity(i));
      ASSERT_EQ(got, entities) << "seed " << seed << " frame " << f;
      // The walk by itself, and each node's own visibility.
      const EvaluatedScene at = e->evaluate(f * o.package->frame);
      for (std::uint32_t i = 0; i < o.nodes.size(); ++i) {
        ASSERT_EQ(at.nodes[i].visible, o.shown(i, std::size_t(f))) << "seed " << seed << " frame " << f << " node " << i;
        placed += o.beside(i, std::size_t(f)) != nullptr;
      }
      drawn += want.size();
    }
  }
  EXPECT_GT(placed, 2000u);
  EXPECT_GT(drawn, 10000u);
}

std::string words(const OrderScene::Group& g) {
  std::string out = std::to_string(g.first) + "-" + std::to_string(g.last);
  if (g.clipped) out += " clip";
  if (g.mask != S::MaskKind::None) out += std::string(" ") + S::EnumNameMaskKind(g.mask) + "@" + std::to_string(g.mask_first);
  if (g.isolate) out += " isolate";
  if (g.blend != S::BlendMode::Normal) out += std::string(" ") + S::EnumNameBlendMode(g.blend);
  if (g.opacity != 1) out += " " + std::to_string(g.opacity);
  return out;
}
/// The groups of a step in words; the blend mode of one draw is that of a run of it alone.
std::vector<std::string> layers(const S::OverlayStep& step) {
  std::vector<OrderScene::Group> all;
  if (const auto* groups = step.groups())
    for (const S::DrawGroup* g : *groups)
      all.push_back({g->first(), g->last(), g->mask_first(), g->mask(), g->clipped(), g->isolate(), g->blend(), g->opacity()});
  for (std::uint32_t k = 0; step.draws() && k < step.draws()->size(); ++k)
    if (const auto mode = step.draws()->Get(k)->blend(); mode && *mode != S::BlendMode::Normal) {
      OrderScene::Group g;
      g.first = k, g.last = k + 1, g.blend = *mode;
      all.push_back(g);
    }
  std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) {
    return std::tuple(a.first, ~a.last) < std::tuple(b.first, ~b.last);
  });
  std::vector<std::string> out;
  for (const auto& g : all) out.push_back(words(g));
  return out;
}

/// The same trees with layers: what each node that shows as one is a run of, what cuts it, and how it lies on what is
/// below it. A node beside another is in that one's layers, and takes along the fades of those it leaves. On the way
/// from a draw to the frame each node that fades it does so once: those above it, and those that act on its place.
TEST(Order, RandomLayersHoldWhatTheirPlacesDo) {
  std::size_t left = 0, joined = 0, cut = 0, both = 0;
  for (std::uint32_t seed = 1; seed <= 400; ++seed) {
    OrderScene o = order_scene(seed, 8 + seed % 40, 8, seed % 4 == 0, false, true);
    const auto b = build(*o.package);
    ASSERT_TRUE(b) << "seed " << seed;
    const auto e = evaluator(*b);
    ASSERT_TRUE(e) << "seed " << seed;
    for (std::int64_t f = 0; f < o.frames; ++f) {
      const std::vector<std::uint32_t> want = o.drawn(std::size_t(f));
      const auto bytes = snapshot_of(*e, f, 2);
      ASSERT_EQ(messages(ir::validate_snapshot(bytes, 2)), "") << "seed " << seed << " frame " << f;
      const S::OverlayStep& step = *root(bytes).overlay()->steps()->Get(0);
      std::vector<std::uint32_t> got, entities;
      if (step.draws())
        for (const S::Draw2D* x : *step.draws()) got.push_back(x->entity());
      for (std::uint32_t i : want) entities.push_back(e->entity(i));
      ASSERT_EQ(got, entities) << "seed " << seed << " frame " << f;
      std::vector<std::string> runs;
      for (const OrderScene::Group& g : o.groups(want, std::size_t(f))) {
        runs.push_back(words(g));
        left += g.left;
        cut += g.clipped || g.mask != S::MaskKind::None;
        for (std::uint32_t k = g.first; k < g.last; ++k) joined += !o.holds(g.node, want[k]);
      }
      ASSERT_EQ(layers(step), runs) << "seed " << seed << " frame " << f;
      for (std::uint32_t k = 0; k < want.size(); ++k) {
        const std::uint32_t i = want[k];
        if (o.nodes[i].part == S::Part::Clip) continue;
        double got_opacity = step.draws()->Get(k)->opacity(), opacity = 1;
        if (step.groups())
          for (const S::DrawGroup* g : *step.groups())
            if (g->first() <= k && k < g->last()) got_opacity *= g->opacity();
        for (std::uint32_t a : o.over(i, std::size_t(f))) opacity *= o.nodes[a].opacity[std::size_t(f)];
        OrderScene::Nodes over;
        for (std::uint32_t p : o.place(i, std::size_t(f)))
          for (std::int32_t a = std::int32_t(p); a >= 0; a = o.nodes[std::size_t(a)].parent) over.insert(std::uint32_t(a));
        for (std::uint32_t a : over)
          if (!o.nodes[a].layer.empty()) opacity *= o.nodes[a].layer[std::size_t(f)];
        ASSERT_NEAR(got_opacity, opacity, 1e-6) << "seed " << seed << " frame " << f << " node " << i;
        const OrderScene::Nodes around = o.around(i, std::size_t(f)), near = o.near(i);
        both += std::any_of(near.begin(), near.end(), [&](std::uint32_t a) {
          return around.count(a) && o.nodes[a].opacity[std::size_t(f)] != 1;
        });
      }
    }
  }
  EXPECT_GT(left, 200u);
  EXPECT_GT(joined, 200u);
  EXPECT_GT(cut, 500u);
  EXPECT_GT(both, 20u);  // one above a node that fades what the node stands in as well
}

/// Which lists are refused: exactly those that make a circle, each node followed to its parent and to all it lists,
/// or name a node that holds the one that lists it.
TEST(Order, RandomListsAreRefusedExactlyWhereNoOrderCouldBe) {
  std::size_t refused = 0;
  for (std::uint32_t seed = 1; seed <= 300; ++seed) {
    std::mt19937 rng(seed);
    OrderScene o;
    Package& s = *o.package;
    o.nodes.push_back({});
    const std::uint32_t count = 4 + rng() % 8;
    for (std::uint32_t i = 1; i < count; ++i) {
      const std::uint32_t parent = rng() % i;
      s.group(parent);
      o.nodes.push_back({.parent = std::int32_t(parent)});
    }
    for (std::uint32_t i = 0; i < count; ++i)
      if (rng() % 3 == 0) {
        std::vector<std::pair<std::uint32_t, bool>> by;
        for (std::uint32_t k = 1 + rng() % 2; k-- > 0;) by.emplace_back(rng() % count, rng() % 2 == 0);
        o.order_by(i, by);
      }
    s.t().root = s.frames(1);
    bool bad = false;
    for (std::uint32_t i = 0; i < count; ++i) {
      bad = bad || o.leads(i, i);
      for (const auto& [n, behind] : o.nodes[i].by) bad = bad || o.holds(n, i);
    }
    ir::Diagnostics d;
    const bool built = ir::build_package(s.wire(), d).has_value();
    ASSERT_EQ(built, !bad) << "seed " << seed << ": " << messages(d);
    if (!built) {
      ASSERT_EQ(std::string(d.items()[0].code->code), "ORDER_INVALID") << messages(d);
      ++refused;
    }
  }
  EXPECT_GT(refused, 50u);
  EXPECT_LT(refused, 250u);
}

/// What is refused, and in which words.
std::string refusal(const std::function<void(Package&, std::uint32_t, std::uint32_t)>& set) {
  Package s;
  const auto a = s.path(0, unit_square()), b = s.path(0, unit_square());
  s.pkg->composition->nodes[a]->order_by.emplace_back(b, S::OrderSide::InFront);
  set(s, a, b);
  if (s.t().intervals.empty()) s.t().root = s.frames(4);
  ir::Diagnostics d;
  return ir::build_package(s.wire(), d) ? "" : messages(d);
}

TEST(Order, WhatCannotPickIsRefusedByName) {
  const auto has = [](const std::string& text, const std::string& part) {
    EXPECT_NE(text.find("ORDER_INVALID"), std::string::npos) << text;
    EXPECT_NE(text.find(part), std::string::npos) << text;
  };
  EXPECT_EQ(refusal([](Package& s, auto a, auto) { s.base(a, P::Order, constant({1})); }), "");
  has(refusal([](Package& s, auto a, auto) { s.base(a, P::Order, constant({2})); }), "from 0 (its own place) to 1");
  has(refusal([](Package& s, auto a, auto) { s.base(a, P::Order, constant({0.5})); }), "its order is 0.5");
  has(refusal([](Package& s, auto, auto b) { s.base(b, P::Order, constant({1})); }), "from 0 (its own place) to 0");
  has(refusal([](Package& s, auto a, auto) {
        const auto iv = s.frames(4);
        s.t().root = iv;
        s.tween(a, P::Order, iv, constant({0}), constant({1}));
      }),
      "is a tween with a length; an order is held for whole frames");
  has(refusal([](Package& s, auto a, auto) {
        const auto iv = s.frames(4);
        s.t().root = iv;
        s.expr_clip(a, P::Order, iv, {s.b.constant(1).id}, S::ClipMode::Additive);
      }),
      "adds to it");
  has(refusal([](Package& s, auto a, auto) {
        const auto iv = s.frames(4);
        s.t().root = iv;
        s.spring(a, P::Order, iv, constant({1}), 100, 20);
      }),
      "is a spring");
  EXPECT_NE(refusal([](Package& s, auto a, auto b) {
              s.pkg->composition->nodes[a]->order_by[0] = S::OrderBy(b, S::OrderSide(7));
            }).find("order_by[0].side: 7, not a member of OrderSide"),
            std::string::npos);
  has(refusal([](Package& s, auto a, auto) {
        s.pkg->composition->nodes[a]->order_by[0] = S::OrderBy(99, S::OrderSide::InFront);
      }),
      "node 99, which the composition does not have");
}

TEST(Order, OnlyTwoDimensionalContentOfThePictureHasAPlace) {
  const auto has = [](const std::string& text, const std::string& part) {
    EXPECT_NE(text.find("ORDER_INVALID"), std::string::npos) << text;
    EXPECT_NE(text.find(part), std::string::npos) << text;
  };
  const auto by = [](Package& s, std::uint32_t a, std::uint32_t n) {
    s.pkg->composition->nodes[a]->order_by[0] = S::OrderBy(n, S::OrderSide::InFront);
  };
  has(refusal([&](Package& s, auto a, auto) {
        const auto m = s.mesh(0);
        s.camera();
        by(s, a, m);
      }),
      "draws nothing in the picture's 2D layer");
  has(refusal([&](Package& s, auto a, auto) {
        const auto g = s.group();
        s.mesh(g);
        s.camera();
        by(s, a, g);
      }),
      "holds content drawn in the 3D world");
  has(refusal([&](Package& s, auto a, auto) {
        const auto card = s.group(0, S::Embedding::PlanarInWorld);
        const auto on = s.path(card, unit_square());
        s.camera();
        by(s, a, on);
      }),
      "is drawn in the 3D world");
  has(refusal([&](Package& s, auto a, auto) { by(s, a, s.camera()); }), "draws nothing");
  has(refusal([&](Package& s, auto a, auto) { s.pkg->composition->nodes[a]->embedding = S::Embedding::PlanarInWorld; }),
      "is ordered by another object and is drawn in the 3D world");
}

/// A layer that acts on all it holds as one picture is not left by one of them; one that only fades or isolates is.
TEST(Order, WhatActsOnALayerAsOneKeepsWhatItHolds) {
  using Set = std::function<void(Package&, std::uint32_t, std::uint32_t)>;  // the layer, and the node named
  const auto among = [](const Set& set, bool inside = false) {
    Package s;
    const auto g = s.group(), a = s.path(g, unit_square());
    const auto b = s.path(inside ? g : 0, unit_square());
    s.pkg->composition->nodes[a]->order_by.emplace_back(b, S::OrderSide::InFront);
    set(s, g, b);
    s.t().root = s.frames(4);
    ir::Diagnostics d;
    return ir::build_package(s.wire(), d) ? "" : messages(d);
  };
  const auto child = [](S::Part p) -> Set {
    return [p](Package& s, std::uint32_t g, std::uint32_t) {
      const auto n = s.path(g, unit_square());
      s.pkg->composition->nodes[n]->part = p;
      if (p == S::Part::Mask) s.pkg->composition->nodes[g]->mask_kind = S::MaskKind::Alpha;
    };
  };
  const Set blends = [](Package& s, std::uint32_t g, std::uint32_t) {
    s.pkg->composition->nodes[g]->blend = S::BlendMode::Multiply;
  };
  const Set source = [](Package& s, std::uint32_t g, std::uint32_t) {
    s.pkg->composition->nodes[g]->part = S::Part::Source;
  };
  const auto has = [](const std::string& text, const std::string& what) {
    EXPECT_NE(text.find("ORDER_INVALID"), std::string::npos) << text;
    EXPECT_NE(text.find(what), std::string::npos) << text;
  };
  has(among(child(S::Part::Clip)), "whose clip can't follow it there");
  has(among(child(S::Part::Mask)), "whose mask can't follow it there");
  has(among(blends), "which blends by Multiply as one picture");
  has(among(source), "which is shown by the pictures of it alone");
  EXPECT_EQ(among(child(S::Part::Source)), "");
  for (const Set& set : {child(S::Part::Clip), child(S::Part::Mask), blends, source}) EXPECT_EQ(among(set, true), "");
  EXPECT_EQ(among([](Package& s, std::uint32_t g, std::uint32_t) {
              s.base(g, P::LayerOpacity, constant({0.5}));
              s.pkg->composition->nodes[g]->isolate = true;
            }),
            "");
  // A clip, a mask and a source are no place among what is painted.
  const auto named = [&](S::Part p) {
    return among([p](Package& s, std::uint32_t g, std::uint32_t b) {
      s.pkg->composition->nodes[b]->part = p;
      if (p == S::Part::Mask) s.pkg->composition->nodes[g]->mask_kind = S::MaskKind::Alpha;
    }, true);
  };
  has(named(S::Part::Clip), "is its group's clip");
  has(named(S::Part::Mask), "is its group's mask");
  has(named(S::Part::Source), "is shown by the pictures of it alone");
}

/// The circle a refusal names is one an author can follow.
TEST(Order, ACircleIsNamedAllTheWayRound) {
  Package s;
  const auto g = s.group();
  const auto in = s.path(g, unit_square());
  const auto a = s.path(0, unit_square());
  s.pkg->composition->nodes[g]->key = "hand";
  s.pkg->composition->nodes[in]->key = "thumb";
  s.pkg->composition->nodes[a]->key = "sword";
  s.pkg->composition->nodes[a]->order_by.emplace_back(in, S::OrderSide::Behind);
  s.pkg->composition->nodes[g]->order_by.emplace_back(a, S::OrderSide::InFront);
  s.t().root = s.frames(1);
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  EXPECT_NE(messages(d).find("Group[hand] (node 1) is ordered by Path[sword] (node 3), which is ordered by Path[thumb] "
                             "(node 2), which lies in Group[hand] (node 1): a circle"),
            std::string::npos)
      << messages(d);
}

/// The camera keeps one magnification in every direction, which a skew of it would not.
TEST(Skew, IsRefusedOnTheViewGroupAndWhatHoldsIt) {
  for (const bool above : {false, true})
    for (const bool moves : {false, true}) {
      Package s;
      const auto outer = s.group();
      const auto view = s.group(outer);
      s.pkg->composition->view_group = view;
      const auto shape = s.path(view, unit_square());
      s.base(shape, P::Skew, constant({1, 0, 0}));  // what it shows may be skewed
      const auto iv = s.frames(4);
      s.t().root = iv;
      const auto n = above ? outer : view;
      if (moves)
        s.tween(n, P::Skew, iv, constant({0, 0, 0}), constant({0.5, 0, 0}));
      else
        s.base(n, P::Skew, constant({0.5, 0, 0}));
      ir::Diagnostics d;
      EXPECT_FALSE(ir::build_package(s.wire(), d));
      EXPECT_NE(messages(d).find("has a Skew other than a constant 0"), std::string::npos) << messages(d);
    }
}

}  // namespace
}  // namespace palladion::eval::test
