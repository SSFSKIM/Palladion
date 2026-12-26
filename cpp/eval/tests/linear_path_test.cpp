// An outline that is a sum, and a switch between sources (package.fbs LinearPath, PathSwitch; linear_path.h).
#include <bit>
#include <limits>
#include <random>

#include "palladion/curve/spline.h"
#include "palladion/eval/linear_path.h"
#include "palladion/eval/path_ops.h"
#include "palladion/eval/reads.h"
#include "../src/scene_impl.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;
using V = S::PathVerb;

std::uint64_t bits(double v) { return std::bit_cast<std::uint64_t>(v); }
bool same_bits(std::span<const double> a, std::span<const double> b) {
  if (a.size() != b.size()) return false;
  for (std::size_t k = 0; k < a.size(); ++k)
    if (bits(a[k]) != bits(b[k]) && !(std::isnan(a[k]) && std::isnan(b[k]))) return false;
  return true;
}

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, P property = P::Translation) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node;
  r->channel = channel;
  r->property = property;
  r->component = component;
  r->frame = kWorldFrame;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

std::uint32_t tracker(Package& s, std::array<double, 2> at = {0, 0}) {
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const std::uint32_t i = s.add(std::move(k), 0, "Tracker");
  s.base(i, P::Value, constant({at[0], at[1]}));
  return i;
}

/// The rule, one coordinate of one point at a time.
double by_the_rule(const std::vector<std::vector<double>>& columns, const std::vector<double>& values, std::size_t row,
                   std::size_t c) {
  std::optional<double> sum;
  for (std::size_t k = 0; k < columns.size(); ++k) {
    const double v = values[2 * k + c];
    if (v == 0) continue;
    const double x = columns[k][row] * v;
    sum = sum ? *sum + x : x;
  }
  return sum.value_or(0.0);
}

TEST(LinearPath, TheSumIsTheRuleToTheLastBit) {
  std::mt19937_64 rng(7);
  std::uniform_real_distribution<double> real(-20, 20);
  const double special[] = {0.0, -0.0, 1.0, -1.0, std::numeric_limits<double>::infinity(), std::nan(""), 0x1p-1070, 0x1p1000};
  for (std::size_t rows : {1u, 7u, 511u, 512u, 513u, 2000u})
    for (int round = 0; round < 6; ++round) {
      std::vector<std::vector<double>> columns;
      std::vector<std::vector<double>> wide;
      std::vector<std::vector<float>> narrow;
      std::vector<LinearColumns> terms;
      std::vector<double> values;
      const std::uint32_t counts[3] = {2, std::uint32_t(rng() % 9), 5};
      wide.reserve(3), narrow.reserve(3);
      for (int t = 0; t < 3; ++t) {
        const bool small = t != 0;
        std::vector<double> m;
        for (std::size_t i = 0; i < rows * counts[t]; ++i) {
          double x = rng() % 9 == 0 ? (rng() % 2 ? -0.0 : 0.0) : real(rng);
          m.push_back(small ? double(float(x)) : x);
        }
        for (std::uint32_t k = 0; k < counts[t]; ++k) {
          columns.emplace_back(m.begin() + std::ptrdiff_t(k * rows), m.begin() + std::ptrdiff_t((k + 1) * rows));
          for (int c = 0; c < 2; ++c) values.push_back(rng() % 2 ? special[rng() % (round < 4 ? 4 : 8)] : real(rng));
        }
        if (small)
          narrow.emplace_back(m.begin(), m.end()), terms.push_back({nullptr, narrow.back().data(), counts[t]});
        else
          wide.push_back(m), terms.push_back({wide.back().data(), nullptr, counts[t]});
      }
      std::vector<double> out(2 * rows), want(2 * rows);
      linear_sum(terms, values, rows, out);
      for (std::size_t i = 0; i < rows; ++i)
        for (std::size_t c = 0; c < 2; ++c) want[2 * i + c] = by_the_rule(columns, values, i, c);
      EXPECT_TRUE(same_bits(out, want)) << rows << " rows, round " << round;
    }
}

const std::vector<V> kSquare = {V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close};
const std::vector<double> kX = {-1, 1.1, 1, -0.0}, kY = {-0.3, -1, 1, 1};

std::vector<double> pair(const std::vector<double>& a, const std::vector<double>& b) {
  std::vector<double> out = a;
  out.insert(out.end(), b.begin(), b.end());
  return out;
}

/// The square's outline and a bend of it by two marks, one of which a tracker moves over the film.
struct Bent {
  Package s;
  std::uint32_t t = 0, mark = 0, node = 0;
  Bent(bool with_time = false) {
    const auto iv = s.frames(10);
    s.t().root = iv;
    mark = tracker(s);
    s.tween(mark, P::Value, iv, constant({0, 0}), constant({0.5, -0.25}));
    const E zero = s.b.constant(0), one = s.b.constant(1);
    const E mx = read(s, mark, C::Property, 0, P::Value), my = read(s, mark, C::Property, 1, P::Value);
    const E still = with_time ? s.b.time() : s.b.constant(0.125);
    node = s.linear_path(0, path_verbs(kSquare),
                         {{linear_data(4, pair(kX, kY)), {one, zero, zero, one}},
                          {linear_data(4, {0.1, 0.9, 0.5, 0.25, 0.3, 0.2, 0.75, 0.6}, true), {mx, my, still, zero}}});
    s.base(node, P::FillOpacity, constant({1}));
  }
};

TEST(LinearPath, ItsPointsFollowItsValuesAndAnInstantAloneIsTheSame) {
  for (const bool time : {false, true}) {
    Bent b(time);
    const auto built = build(b.s);
    ASSERT_TRUE(built);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const std::vector<std::vector<double>> columns = {
        kX, kY, {float(0.1), float(0.9), 0.5, 0.25}, {float(0.3), float(0.2), 0.75, float(0.6)}};
    for (std::int64_t f = 9; f >= 0; --f) {
      const std::int64_t at = f * b.s.frame;
      const EvaluatedScene scene = e->evaluate(at);
      const auto& m = scene.nodes[b.mark][P::Value];
      const std::vector<double> values = {1, 0, 0, 1, m[0], m[1], time ? FrameGrid::seconds(at) : 0.125, 0};
      std::vector<double> want;
      for (std::size_t i = 0; i < 4; ++i)
        for (std::size_t c = 0; c < 2; ++c) want.push_back(by_the_rule(columns, values, i, c));
      const auto& path = scene.nodes[b.node].geometry.path;
      ASSERT_TRUE(path);
      EXPECT_TRUE(same_bits(path->points, want)) << "frame " << f;
      EXPECT_EQ(path->verbs.size(), kSquare.size());
    }
    // A key says what is drawn: other places of the mark, another key; one frame alone, the same bytes.
    EXPECT_NE(key_of(*e, 2), key_of(*e, 3));
    const auto alone = evaluator(*built);
    EXPECT_EQ(snapshot_of(*e, 7, 4), snapshot_of(*alone, 7, 4));
  }
}

TEST(LinearPath, AtRestItIsTheOutlinesOwnBitsAndIsMadeOnce) {
  Package s;
  s.t().root = s.frames(3);
  const E zero = s.b.constant(0), one = s.b.constant(1), minus = s.b.constant(-0.0);
  const auto n = s.linear_path(0, path_verbs(kSquare),
                               {{linear_data(4, pair(kX, kY)), {one, zero, minus, one}},
                                {linear_data(4, {0.1, 0.9, 0.5, 0.25}, true), {zero, minus}}});
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  const EvaluatedScene a = e->evaluate(0), b = e->evaluate(2 * s.frame);
  std::vector<double> want;
  for (std::size_t i = 0; i < 4; ++i) want.insert(want.end(), {kX[i], kY[i]});
  EXPECT_TRUE(same_bits(a.nodes[n].geometry.path->points, want));
  EXPECT_EQ(a.nodes[n].geometry.path, b.nodes[n].geometry.path);
}

TEST(LinearPath, ABoxReadOfItAndALabelThatFollows) {
  Bent b;
  const E right = read(b.s, b.node, C::PointsBox, 3);
  const auto label = b.s.path(0, unit_square());
  const E zero = b.s.b.constant(0);
  S::ValueUnion v;
  S::ExprRefT ref;
  ref.outputs = {right.id, zero.id, zero.id};
  v.Set(std::move(ref));
  b.s.base(label, P::Translation, std::move(v));
  const auto built = build(b.s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  const EvaluatedScene scene = e->evaluate(6 * b.s.frame);
  double most = -10;
  const auto& points = scene.nodes[b.node].geometry.path->points;
  for (std::size_t k = 0; k < points.size(); k += 2) most = std::max(most, points[k]);
  EXPECT_EQ(scene.nodes[label][P::Translation][0], most);
}

TEST(LinearPath, WhatIsMalformedIsRefusedByName) {
  struct Case {
    const char* says;
    std::vector<std::uint8_t> verbs, data;
    int values;
  };
  const double inf = std::numeric_limits<double>::infinity();
  const std::vector<double> xy = pair(kX, kY);
  std::vector<double> bad = xy;
  bad[5] = inf;
  const std::vector<Case> cases = {
      {"has 3 rows, and the path has 4 points", path_verbs(kSquare), linear_data(3, {1, 2, 3, 4, 5, 6}), 2},
      {"has 2 columns, and its values hold 2 outputs", path_verbs(kSquare), linear_data(4, xy), 1},
      {"an entry that is not finite (row 1, column 1)", path_verbs(kSquare), linear_data(4, bad), 2},
      {"pieces that do not add up", path_verbs(kSquare, {1, 1}), linear_data(4, xy), 2},
      {"pieces that run over the end of a subpath", path_verbs(kSquare, {1, 3}), linear_data(4, xy), 2},
      {"does not start with MoveTo", path_verbs(std::vector<V>{V::LineTo, V::LineTo, V::LineTo, V::LineTo}), linear_data(4, xy), 2},
  };
  for (const Case& c : cases) {
    Package s;
    s.t().root = s.frames(3);
    const E one = s.b.constant(1);
    s.linear_path(0, c.verbs, {{c.data, std::vector<E>(std::size_t(2 * c.values), one)}});
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d)) << c.says;
    EXPECT_NE(messages(d).find(c.says), std::string::npos) << messages(d);
  }
}

/// An outline cut into pieces is trimmed, and dashed by proportion, as the outline before the cut.
TEST(LinearPath, ATrimCountsTheCurvesBeforeTheCut) {
  // A line and a cubic; then the same with the line in 2 pieces and the cubic in 3, equal parts of the parameter.
  const std::vector<double> whole = {0, 0, 3, 0, 4, 2, 5, -1, 6, 1};
  curve::PathD uncut{{0, 1, 3}, whole}, cut{{0}, {0, 0}};
  const auto spline = curve::Spline::of(uncut);
  const std::vector<std::uint32_t> pieces = {2, 3};
  for (std::size_t k = 0; k < 2; ++k)
    for (std::uint32_t j = 0; j < pieces[k]; ++j) {
      const auto part = curve::partial(spline.curves()[k], double(j) / pieces[k], double(j + 1) / pieces[k]);
      cut.verbs.push_back(k ? 3 : 1);
      for (int q = 1; q <= part.degree; ++q) cut.points.insert(cut.points.end(), {part.point(q)[0], part.point(q)[1]});
    }
  std::vector<V> verbs;
  for (std::uint8_t v : cut.verbs) verbs.push_back(V(v));
  std::vector<double> x, y;
  for (std::size_t i = 0; i < cut.points.size(); i += 2) x.push_back(cut.points[i]), y.push_back(cut.points[i + 1]);
  for (const auto& [a, b] : {std::pair{0.0, 0.25}, {0.1, 0.6}, {0.5, 0.5}, {0.3, 0.95}, {0.7, 1.0}}) {
    Package s;
    s.t().root = s.frames(3);
    const E zero = s.b.constant(0), one = s.b.constant(1);
    std::vector<std::uint32_t> nodes = {
        s.path(0, path_data({V::MoveTo, V::LineTo, V::CubicTo}, whole)),
        s.linear_path(0, path_verbs(verbs, pieces), {{linear_data(std::uint32_t(x.size()), pair(x, y)), {one, zero, zero, one}}})};
    for (std::uint32_t n : nodes) {
      s.base(n, P::TrimStart, constant({a}));
      s.base(n, P::TrimEnd, constant({b}));
    }
    const auto built = build(s);
    ASSERT_TRUE(built);
    const auto e = evaluator(*built);
    const EvaluatedScene scene = e->evaluate(0);
    const auto &p = *scene.nodes[nodes[0]].geometry.path, &q = *scene.nodes[nodes[1]].geometry.path;
    ASSERT_GE(p.points.size(), 4u);
    ASSERT_GE(q.points.size(), 4u);
    for (std::size_t c = 0; c < 2; ++c) {
      EXPECT_NEAR(p.points[c], q.points[c], 1e-12) << a << " to " << b;
      EXPECT_NEAR(p.points[p.points.size() - 2 + c], q.points[q.points.size() - 2 + c], 1e-12) << a << " to " << b;
    }
  }
  EXPECT_THROW(curve::Spline::of(cut, std::vector<std::uint32_t>{2, 2}), std::invalid_argument);
}

/// A warp raises its lines and writes out the line of a close: the pieces follow, a close of nothing aside.
TEST(LinearPath, AWarpKeepsThePiecesOfWhatItRaises) {
  EvaluatedPath p{{0, 1, 1, 4, 4, 0, 1, 1, 1}, {0, 0, 1, 0, 2, 1, 5, 5, 6, 5, 7, 5, 8, 6}};
  p.pieces = std::make_shared<const std::vector<std::uint32_t>>(std::vector<std::uint32_t>{2, 1, 2});
  const Mat4 at = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  const EvaluatedPath q = apply_warp(p, at, [](double x, double y) { return std::array{x + y, y}; }, false);
  ASSERT_TRUE(q.pieces);
  EXPECT_EQ(*q.pieces, (std::vector<std::uint32_t>{2, 1, 1, 2}));
  EXPECT_NO_THROW(curve::Spline::of({q.verbs, q.points}, *q.pieces));
}

// ------------------------------------------------------------------ the switch

template <class T>
S::PathSourceUnion source(T t) {
  S::PathSourceUnion u;
  u.Set(std::move(t));
  return u;
}
S::PathResourceT resource(Package& s, std::vector<std::uint8_t> data) {
  S::PathResourceT r;
  r.data = std::make_unique<S::ResourceRef>(s.ref(std::move(data)));
  return r;
}

/// Three drawings of three kinds: a resource, a sum that follows a mark, a curve that follows another mark.
struct Drawings {
  Package s;
  std::uint32_t iv = 0, m1 = 0, m2 = 0, node = 0;
  std::vector<std::uint32_t> own;  // the same three sources, each a node's own
  Drawings() {
    iv = s.frames(12);
    s.t().root = iv;
    m1 = tracker(s), m2 = tracker(s);
    s.tween(m1, P::Value, iv, constant({0, 0}), constant({1, 1}));
    s.tween(m2, P::Value, iv, constant({1, 0}), constant({2, 1}));
    for (const bool alone : {true, false}) {
      const E zero = s.b.constant(0), one = s.b.constant(1);
      const E a = read(s, m1, C::Property, 0, P::Value), r = read(s, m2, C::Property, 0, P::Value);
      std::vector<S::PathSourceUnion> k;
      k.push_back(source(resource(s, unit_square())));
      k.push_back(source(s.linear(path_verbs(kSquare),
                                  {{linear_data(4, pair(kX, kY)), {one, zero, zero, one}}, {linear_data(4, {0, 1, 2, 3}), {a, a}}})));
      S::ParametricCurveT c;
      const E t = s.b.param(0);
      c.x = (r * cos(t)).id, c.y = (r * sin(t)).id, c.t_min = 0, c.t_max = 3;
      k.push_back(source(std::move(c)));
      if (alone)
        for (auto& x : k) own.push_back(s.path2d(0, std::move(x), "Own"));
      else
        node = s.path_switch(0, std::move(k));
    }
  }
};

TEST(PathSwitch, ItDrawsTheChosenSourceAsTheNodesOwn) {
  Drawings x;
  // One trim on all of them.
  for (std::uint32_t i : {x.own[0], x.own[1], x.own[2], x.node}) {
    x.s.base(i, P::TrimStart, constant({0.2}));
    x.s.base(i, P::TrimEnd, constant({0.7}));
  }
  // Instants set the choice: 1 at frame 2, 2 at 4, 3 at 6, 0 at 8.
  std::vector<std::uint32_t> parts;
  for (double k : {1.0, 2.0, 3.0, 0.0}) {
    parts.push_back(x.s.frames(2));
    const auto now = x.s.frames(0);
    parts.push_back(now);
    x.s.tween(x.node, P::Choice, now, from_current(), constant({k}));
  }
  x.s.t().root = x.s.par({x.iv, x.s.seq(parts)});
  const auto built = build(x.s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 11; f >= 0; --f) {
    const EvaluatedScene scene = e->evaluate(f * x.s.frame + 1000);
    const std::uint32_t k = f < 2 ? 0 : f < 4 ? 1 : f < 6 ? 2 : f < 8 ? 3 : 0;
    const EvaluatedNode& n = scene.nodes[x.node];
    if (k == 0) {
      EXPECT_EQ(n.geometry.kind, NodeGeometry::Kind::None) << f;
      EXPECT_TRUE(n.local_bounds.empty());
      continue;
    }
    const EvaluatedNode& own = scene.nodes[x.own[k - 1]];
    ASSERT_TRUE(n.geometry.path && own.geometry.path) << f;
    EXPECT_TRUE(same_bits(n.geometry.path->points, own.geometry.path->points)) << "frame " << f << " choice " << k;
    EXPECT_EQ(n.local_bounds.max[0], own.local_bounds.max[0]);
  }
}

/// A stroke's widths are those of the source it draws, and its reach is by the widest any of them gets (C2).
TEST(PathSwitch, ASourceBringsItsWidths) {
  Package s;
  const auto brush = path_data({V::MoveTo, V::LineTo, V::LineTo}, {0, 0, 4, 0, 4, 4}, {0, 3, 0.5f});
  std::vector<S::PathSourceUnion> k;
  k.push_back(source(resource(s, unit_square())));
  k.push_back(source(resource(s, brush)));
  const auto own = s.path(0, brush), node = s.path_switch(0, std::move(k)), plain = s.path(0, unit_square());
  for (const auto i : {own, node, plain}) {
    s.base(i, P::StrokeWidth, constant({0.1})), s.base(i, P::StrokeOpacity, constant({1}));
    s.base(i, P::TrimEnd, constant({0.75}));
  }
  const auto now = s.frames(0);
  s.t().root = s.seq({s.frames(2), now, s.frames(2)});
  s.base(node, P::Choice, constant({1}));
  s.tween(node, P::Choice, now, from_current(), constant({2}));
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 4; ++f) {
    const EvaluatedScene at = e->evaluate(f * s.frame);
    const EvaluatedNode &n = at.nodes[node], &as = at.nodes[f < 2 ? plain : own];
    ASSERT_TRUE(n.geometry.path && as.geometry.path) << f;
    EXPECT_EQ(n.geometry.path->widths, as.geometry.path->widths) << f;
    EXPECT_EQ(n.geometry.path->widths.empty(), f < 2);
    EXPECT_EQ(stroke_reach(impl_of(*e), n, node), stroke_reach(impl_of(*e), at.nodes[own], own));
  }
}

/// So is that of a stroke whose points follow values, however these are said, in a node of its own and in a switch.
TEST(PathSwitch, AStrokeWhosePointsMoveReachesByItsWidestToo) {
  Package s;
  const std::vector<V> line{V::MoveTo, V::LineTo};
  const auto verbs = verbs_with_widths(line, {0.5f, 3});
  const std::uint32_t by = tracker(s, {4, 0});
  const E x = read(s, by, C::Property, 0, P::Value), zero = s.b.constant(0);
  const std::vector<Package::Term> terms{{linear_data(2, {0, 1}), {x, zero}}};
  const auto fixed = s.path(0, path_data(line, {0, 0, 4, 0}, {0.5f, 3}));
  const auto each = s.expr_path(0, verbs, {zero, zero, x, zero}), sum = s.linear_path(0, verbs, terms);
  std::vector<S::PathSourceUnion> k(1);
  k[0].Set(s.linear(verbs, terms));
  const auto chosen = s.path_switch(0, std::move(k));
  s.base(chosen, P::Choice, constant({1}));
  for (const auto i : {fixed, each, sum, chosen}) s.base(i, P::StrokeWidth, constant({0.1})), s.base(i, P::StrokeOpacity, constant({1}));
  s.t().root = s.frames(1);
  const auto built = build(s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  const EvaluatedScene at = e->evaluate(0);
  const double want = stroke_reach(impl_of(*e), at.nodes[fixed], fixed);
  EXPECT_GE(want, 0.15 - 1e-6);
  for (const auto i : {each, sum, chosen}) {
    ASSERT_TRUE(at.nodes[i].geometry.path);
    EXPECT_EQ(at.nodes[i].geometry.path->widths, (std::vector<double>{0.5, 3}));
    EXPECT_EQ(stroke_reach(impl_of(*e), at.nodes[i], i), want);
  }
}

TEST(PathSwitch, AChoiceThatFollowsAValueIsSteppedAndAnInstantGivesItsFirstFrame) {
  Drawings x;
  const auto now = x.s.frames(0);
  x.s.t().root = x.s.seq({now, x.iv});
  // floor(m1.x * 2.999) + 1, from the first frame on.
  const E pick = floor(read(x.s, x.m1, C::Property, 0, P::Value) * 2.999) + 1.0;
  S::ValueUnion v;
  S::ExprRefT ref;
  ref.outputs = {pick.id};
  v.Set(std::move(ref));
  x.s.tween(x.node, P::Choice, now, from_current(), std::move(v));
  x.s.step(x.node, P::Choice, x.iv, {pick.id});
  const auto built = build(x.s);
  ASSERT_TRUE(built);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (std::int64_t f = 0; f < 12; ++f) {
    const EvaluatedScene at = e->evaluate(f * x.s.frame), late = e->evaluate(f * x.s.frame + x.s.frame - 1);
    const double want = std::floor(at.nodes[x.m1][P::Value][0] * 2.999) + 1;
    EXPECT_EQ(at.nodes[x.node][P::Choice][0], want) << f;
    EXPECT_EQ(late.nodes[x.node][P::Choice][0], want) << f;  // held through the shutter
  }
}

TEST(PathSwitch, WhatIsNotAChoiceIsRefusedByName) {
  const auto why = [](const std::function<void(Drawings&)>& with) {
    Drawings x;
    with(x);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(x.s.wire(), d));
    return messages(d);
  };
  const auto has = [](const std::string& text, const char* part) { return text.find(part) != std::string::npos; };
  std::string m = why([](Drawings& x) { x.s.base(x.node, P::Choice, constant({4})); });
  EXPECT_TRUE(has(m, "an integer from 0 (nothing drawn) to 3")) << m;
  m = why([](Drawings& x) { x.s.expr_clip(x.node, P::Choice, x.iv, {x.s.b.constant(1).id}); });
  EXPECT_TRUE(has(m, "is a ExprClip; a choice holds for whole frames")) << m;
  m = why([](Drawings& x) { x.s.tween(x.node, P::Choice, x.iv, constant({1}), constant({2})); });
  EXPECT_TRUE(has(m, "a Tween with a length")) << m;
  m = why([](Drawings& x) { x.s.step(x.node, P::Choice, x.iv, {(x.s.b.param(1) + 0.75).id}); });
  EXPECT_TRUE(has(m, "at frame 1: a choice is an integer from 0")) << m;
  m = why([](Drawings& x) {
    x.s.step(x.node, P::Choice, x.iv, {x.s.b.param(1).id});
    S::WarpClipT w;
    w.map = std::make_unique<S::ExprRefT>();
    w.map->outputs = {x.s.b.param(1).id, x.s.b.param(2).id};
    S::ClipContentUnion u;
    u.Set(std::move(w));
    x.s.clip(x.node, P::Geometry, x.iv, std::move(u));
  });
  EXPECT_TRUE(has(m, "a warp takes the points at its start")) << m;
  m = why([](Drawings& x) {
    S::ValueUnion v;
    S::ExprRefT ref;
    ref.outputs = {floor(read(x.s, x.m1, C::Property, 0, P::Value)).id};
    v.Set(std::move(ref));
    const auto now = x.s.frames(0);
    x.s.t().root = x.s.seq({now, x.iv});
    x.s.tween(x.node, P::Choice, now, from_current(), std::move(v));
  });
  EXPECT_TRUE(has(m, "sets it to an expression where no StepClip starts")) << m;
  m = why([](Drawings& x) {  // an outline cut to bend, as a morph's end
    const E one = x.s.b.constant(1), zero = x.s.b.constant(0);
    S::MorphT morph;
    morph.source = x.s.linear_path(0, path_verbs(kSquare, {2, 1}), {{linear_data(4, pair(kX, kY)), {one, zero, zero, one}}});
    morph.target = x.s.path(0, unit_square());
    morph.interval = x.iv;
    x.s.path2d(0, source(std::move(morph)), "Morph");
  });
  EXPECT_TRUE(has(m, "cut into pieces to bend")) << m;
  m = why([](Drawings& x) { x.s.path_switch(0, [] { std::vector<S::PathSourceUnion> k(1); k[0].Set(S::StepTrailT{}); return k; }()); });
  EXPECT_TRUE(has(m, "alternate 1 is a StepTrail")) << m;
}

}  // namespace
}  // namespace palladion::eval::test
