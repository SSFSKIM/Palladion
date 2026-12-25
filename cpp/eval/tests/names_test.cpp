// Names on things (package.fbs Names) from a package to the values that a frame reads: placed clear of each other and of
// the thing, gone while their places are hidden, and the same from one frame alone.
#include <gtest/gtest.h>

#include <cmath>
#include <numbers>
#include <string>
#include <vector>

#include "palladion/ir/self_check.h"
#include "table_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

/// Under the self-check every part of a scene that the plan looks at is held against the whole scene (sight.cpp, Takes).
class Names : public ::testing::Test {
 protected:
  void SetUp() override { ir::set_self_check(true); }
  void TearDown() override { ir::set_self_check(before_); }

 private:
  const bool before_ = ir::self_check();
};

struct Asked {
  std::uint32_t words, at, show, end, seen;
};

/// A cube of side 4 that turns once about the upright in `frames`, before a camera 20 away, with a name at each of `points`.
struct Turning : Package {
  std::uint32_t whole, cube, eye;
  std::vector<Asked> names;
  Turning(std::int64_t frames, const std::vector<std::array<double, 3>>& points, double turns = 1) : Package(30) {
    whole = t().root = this->frames(frames);
    eye = camera();
    base(eye, P::Translation, constant({0, 0, 20}));
    cube = box(0, 2);
    const E half = b.time() * b.constant(std::numbers::pi * turns / (double(frames) / 30));
    expr_clip(cube, P::Rotation, whole, {b.constant(0).id, b.op(ExprOp::Sin, half).id, b.constant(0).id, b.op(ExprOp::Cos, half).id});
    auto entry = std::make_unique<S::NamesT>();
    entry->around = {cube}, entry->area = {-6.8, -3.7, 6.8, 3.7}, entry->gap = .14, entry->buff = .35, entry->fade = .3;
    for (const auto& p : points) {
      entry->names.push_back(name());
      S::NamePlaceT& place = *entry->names.back()->places[0];
      place.node = cube, place.point = std::make_unique<S::Vec3>(p[0], p[1], p[2]);
    }
    pkg->composition->names.push_back(std::move(entry));
  }
  S::NamesT& entry() { return *pkg->composition->names[0]; }

  std::uint32_t box(std::uint32_t parent, double r) {
    std::vector<double> at;
    for (int k = 0; k < 8; ++k)
      for (int c = 0; c < 3; ++c) at.push_back(k >> c & 1 ? r : -r);
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(mesh_data(at, {0, 3, 1, 0, 2, 3, 4, 5, 7, 4, 7, 6, 0, 1, 5, 0, 5, 4,
                                                                 2, 7, 3, 2, 6, 7, 0, 6, 2, 0, 4, 6, 1, 3, 7, 1, 7, 5})));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    return add(std::move(k), parent, "Mesh");
  }
  std::uint32_t tracker() {
    S::NodeKindUnion k;
    k.Set(S::TrackerT{});
    return add(std::move(k), 0, "Tracker");
  }
  std::uint32_t planned() {
    const std::uint32_t n = tracker();
    S::ClipContentUnion u;
    S::StepClipT st;
    st.source = S::StepSource::Planned;
    u.Set(std::move(st));
    clip(n, P::Value, whole, std::move(u));
    return n;
  }
  std::unique_ptr<S::NameT> name() {
    auto n = std::make_unique<S::NameT>();
    n->words = path(0, unit_square());
    base(n->words, P::Scale, constant({.6, .17, 1}));
    base(n->words, P::FillOpacity, constant({1}));
    n->at = planned(), n->show = planned();
    n->places.push_back(std::make_unique<S::NamePlaceT>());
    n->places[0]->end = planned(), n->places[0]->seen = planned();
    names.push_back({n->words, n->at, n->show, n->places[0]->end, n->places[0]->seen});
    return n;
  }
};

E read(Package& s, std::uint32_t node, P property, std::uint32_t component) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node, r->channel = S::ReadChannel::Property, r->property = property, r->component = component;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

/// Why the build refuses it, or nothing.
std::string refusal(Package& s) {
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = s.wire();
  return ir::build_package(wire, d) ? "" : messages(d);
}

std::array<double, 2> value(const EvaluatedScene& s, std::uint32_t node) { return {s.nodes[node][P::Value][0], s.nodes[node][P::Value][1]}; }

const std::vector<std::array<double, 3>> kPoints{{0, 0, 2}, {1, 1, 2}, {0, 0, -2}, {2, .5, 0}, {-2, -1, 1}, {1.9, 1.9, 2}};

/// Whether a side of the cube that the point lies on, or as near to as the cube's own skin is, faces the camera in a frame
/// within `near_by` of `f` of a turn in 300.
bool faces(const std::array<double, 3>& p, double f, int near_by) {
  for (int d = -near_by; d <= near_by; ++d) {
    const double a = 2 * std::numbers::pi * (f + d) / 300;
    const std::array<double, 3> eye{-20 * std::sin(a), 0, 20 * std::cos(a)};
    for (int c = 0; c < 3; ++c)
      if (std::fabs(p[c]) > 1.85 && eye[c] * p[c] > 2 * std::fabs(p[c])) return true;
  }
  return false;
}

TEST_F(Names, StandClearAndGoWithTheirPlaces) {
  Turning s(300, kPoints);
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto e = evaluator(*b);
  ASSERT_TRUE(e);
  int shown = 0;
  for (std::int64_t f = 0; f < 300; ++f) {
    const EvaluatedScene now = e->evaluate(e->grid().frame_start(f));
    std::vector<std::array<double, 3>> boxes;  // of those on the left, and on the right
    for (std::size_t k = 0; k < s.names.size(); ++k) {
      const auto [x, y] = value(now, s.names[k].at);
      const auto [side, show] = value(now, s.names[k].show);
      const auto [px, py] = value(now, s.names[k].end);
      if (show <= .02) continue;
      ++shown;
      EXPECT_EQ(std::fabs(side), 1);
      EXPECT_GT(std::fabs(x) - .6, 2 * std::sqrt(2.) * 9.65 / 20) << "clear of the cube's corners";
      EXPECT_LE(std::fabs(x) + .6, 6.81);
      EXPECT_LE(std::fabs(y) + .17, 3.71);
      for (const auto& other : boxes)
        if (other[0] * x > 0) EXPECT_GE(std::fabs(other[1] - y), .34) << "two names touch in frame " << f;
      boxes.push_back({x, y, show});
      // Its leader ends where the point is, and that faces the camera, or does within a few frames.
      const double a = 2 * std::numbers::pi * double(f) / 300;
      const auto& p = kPoints[k];
      const double qx = p[0] * std::cos(a) + p[2] * std::sin(a), qz = -p[0] * std::sin(a) + p[2] * std::cos(a);
      const double lens = 4 / std::tan(std::numbers::pi / 8) / (20 - qz);
      EXPECT_NEAR(px, qx * lens, 1e-6);
      EXPECT_NEAR(py, p[1] * lens, 1e-6);
      EXPECT_TRUE(faces(p, double(f), 10)) << "name " << k << " in frame " << f;
    }
  }
  EXPECT_GT(shown, 600);
}

TEST_F(Names, AFrameAloneIsTheFilms) {
  Turning s(120, kPoints);
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto one = evaluator(*b), two = evaluator(*b);
  ASSERT_TRUE(one && two);
  for (std::int64_t f = 0; f < 120; ++f) one->evaluate(one->grid().frame_start(f));
  for (const std::int64_t f : {97, 3, 60})
    for (const Asked& n : s.names)
      for (const std::uint32_t t : {n.at, n.show, n.end, n.seen})
        EXPECT_EQ(value(one->evaluate(one->grid().frame_start(f)), t), value(two->evaluate(two->grid().frame_start(f)), t));
}

TEST_F(Names, WhatHasTimeOfItsOwnIsWhereItIsDrawn) {
  const auto of = [](E e) {
    auto r = std::make_unique<S::ExprRefT>();
    r->outputs = {e.id};
    return r;
  };
  Turning s(300, {{0, 0, 2}});
  s.pkg->composition->nodes[s.cube]->shown_frame = of(floor(s.b.param(0) / 6.) * 6.);
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto e = evaluator(*b);
  int shown = 0;
  for (std::int64_t f = 0; f < 300; ++f) {
    const EvaluatedScene now = e->evaluate(e->grid().frame_start(f));
    if (value(now, s.names[0].show)[1] <= .02) continue;
    const double a = 2 * std::numbers::pi * double(f / 6 * 6) / 300;
    EXPECT_NEAR(value(now, s.names[0].end)[0], 2 * std::sin(a) * 4 / std::tan(std::numbers::pi / 8) / (20 - 2 * std::cos(a)), 1e-6) << f;
    ++shown;
  }
  EXPECT_GT(shown, 100);

  // A wall by a formula, which leaves by the time and whose own time stands still.
  for (const bool stands : {false, true}) {
    Turning t(60, {{0, 0, 2}}, 0);
    const std::uint32_t wall = t.surface(0, t.b.param(0) * 2. - 1. + t.b.time() * 20., t.b.param(1) - 1., t.b.constant(6));
    if (stands) t.pkg->composition->nodes[wall]->own_time = of(t.b.constant(0));
    const auto built = build(t);
    ASSERT_TRUE(built && built->container);
    const auto ev = evaluator(*built);
    EXPECT_EQ(value(ev->evaluate(ev->grid().frame_start(45)), t.names[0].seen)[0], stands ? 0 : 1);
  }
}

TEST_F(Names, WhatIsSeenThroughHidesNothing) {
  for (const double opacity : {1., .7, .3}) {
    Turning s(60, {{0, 0, 2}}, 0);
    const std::uint32_t front = s.box(0, 1);
    s.base(front, P::Translation, constant({0, 0, 6}));
    s.base(front, P::Opacity, constant({opacity}));
    const auto b = build(s);
    ASSERT_TRUE(b && b->container);
    const auto e = evaluator(*b);
    const EvaluatedScene now = e->evaluate(e->grid().frame_start(30));
    EXPECT_EQ(value(now, s.names[0].show)[1], opacity > .6 ? 0 : 1) << opacity;
    EXPECT_EQ(value(now, s.names[0].seen)[0], opacity > .6 ? 0 : 1) << opacity;
  }
}

TEST_F(Names, APartHasAPointThatTheEyeMeets) {
  Turning s(60, {{0, 0, 2}}, 0);
  s.entry().names[0]->places[0]->point = nullptr;
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto e = evaluator(*b);
  const EvaluatedScene now = e->evaluate(e->grid().frame_start(30));
  const auto [x, y] = value(now, s.names[0].end);
  EXPECT_EQ(value(now, s.names[0].show)[1], 1);
  EXPECT_LT(std::fabs(x), .6) << "near the middle of the side that is seen";
  EXPECT_LT(std::fabs(y), .6);
}

TEST_F(Names, ThinSkinOverAPartHidesIt) {
  Turning s(60, {{0, 0, 2}}, 0);
  s.box(0, 2.03);  // far less than a fiftieth of the cube's size away
  s.entry().names[0]->places[0]->point.reset();
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto e = evaluator(*b);
  for (const int f : {0, 30, 59}) EXPECT_EQ(value(e->evaluate(e->grid().frame_start(f)), s.names[0].seen)[0], 0) << f;
}

TEST_F(Names, ALeaderEndsOnTheMiddleOfAPartThatIsSeenThere) {
  Turning s(300, {{0, 0, 2}});
  s.box(s.cube, 1);  // in it, and before its middle: hidden by the cube's own side
  s.entry().names[0]->places[0]->point.reset();
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto e = evaluator(*b);
  for (const int f : {0, 40, 150, 299}) {
    const EvaluatedScene scene = e->evaluate(e->grid().frame_start(f));
    EXPECT_EQ(value(scene, s.names[0].seen)[0], 1) << f;
    EXPECT_NEAR(value(scene, s.names[0].end)[0], 0, 1e-6) << f;
    EXPECT_NEAR(value(scene, s.names[0].end)[1], 0, 1e-6) << f;
  }
}

/// Whether each name shows in the middle of a shot in which nothing moves.
std::vector<bool> shown(Turning& s) {
  const auto b = build(s);
  if (!b || !b->container) return {};
  const auto e = evaluator(*b);
  if (!e) return {};
  const EvaluatedScene now = e->evaluate(e->grid().frame_start(30));
  std::vector<bool> out;
  for (const Asked& n : s.names) out.push_back(value(now, n.show)[1] > .5);
  return out;
}

TEST_F(Names, WhatACutterTookHidesNothingAndTheFaceItLeavesDoes) {
  const auto with = [](double from, bool body, bool acts) {
    Turning s(60, {{0, 0, 2}, {0, 0, 0}, {1.9, 0, -1.9}}, 0);
    const std::uint32_t inner = s.box(0, .5);
    s.entry().names[1]->places[0]->node = inner, s.entry().names[1]->places[0]->point = nullptr;
    S::NodeKindUnion c;
    c.Set(S::CutterT{});  // takes what lies nearer to the eye than that
    const std::uint32_t cutter = s.add(std::move(c), 0, "HalfSpace");
    s.base(cutter, P::Translation, constant({0, 0, from}));
    if (!acts) s.base(cutter, P::Visible, constant({0}));
    s.pkg->composition->nodes[s.cube]->cut_by = {cutter};
    s.pkg->composition->nodes[s.cube]->kind.AsSurface()->body = body;
    return shown(s);
  };
  EXPECT_EQ(with(-1, true, true), (std::vector<bool>{false, true, false})) << "its front is gone, and what was in it stands free";
  EXPECT_EQ(with(1.5, true, true), (std::vector<bool>{false, false, false})) << "behind the face";
  EXPECT_EQ(with(1.5, false, true), (std::vector<bool>{false, true, true})) << "a sheet has none";
  EXPECT_EQ(with(1.5, true, false), (std::vector<bool>{true, false, false})) << "a hidden cutter takes nothing";
}

TEST_F(Names, ALeaderEndsOnTheFaceOfWhatIsCut) {
  // The cube's right half goes: from the right only the face is seen, and what is left of the skin lies edge on.
  Turning s(60, {{0, 0, 0}}, 0);
  s.entry().names[0]->places[0]->point = nullptr;
  S::NodeKindUnion c;
  c.Set(S::CutterT{});
  const std::uint32_t cutter = s.add(std::move(c), 0, "HalfSpace");
  s.base(cutter, P::Translation, constant({0, 0, -1}));
  s.pkg->composition->nodes[s.cube]->cut_by = {cutter};
  s.pkg->composition->nodes[s.cube]->kind.AsSurface()->body = true;
  EXPECT_EQ(shown(s), std::vector<bool>{true});
}

TEST_F(Names, ACutFaceIsThatOfTheSmallestBodyThere) {
  // A cube in a cube, both cut through their middles: the leader of the outer one ends on the frame that is left to it.
  Turning s(60, {{0, 0, 0}, {0, 0, 0}}, 0);
  const std::uint32_t inner = s.box(0, 1.2);
  s.entry().names[1]->places[0]->node = inner;
  S::NodeKindUnion c;
  c.Set(S::CutterT{});
  const std::uint32_t cutter = s.add(std::move(c), 0, "HalfSpace");
  for (const std::uint32_t n : {s.cube, inner}) {
    s.pkg->composition->nodes[n]->cut_by = {cutter};
    s.pkg->composition->nodes[n]->kind.AsSurface()->body = true;
  }
  for (const auto& n : s.entry().names) n->places[0]->point = nullptr;
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto e = evaluator(*b);
  const EvaluatedScene now = e->evaluate(e->grid().frame_start(30));
  const double unit = 9.65 / 20;  // of the plane that they are cut in, in the frame
  const auto reach = [&](std::size_t n) {
    const auto [x, y] = value(now, s.names[n].end);
    return std::max(std::fabs(x), std::fabs(y)) / unit;
  };
  EXPECT_EQ(value(now, s.names[0].show)[1], 1);
  EXPECT_EQ(value(now, s.names[1].show)[1], 1);
  EXPECT_GT(reach(0), 1.2);
  EXPECT_LT(reach(0), 2.01);
  EXPECT_LT(reach(1), 1.2);
}

TEST_F(Names, CopiesHideAndAreNamed) {
  Turning s(60, {{0, 0, 2}, {0, 0, 2}, {0, 0, 2}, {0, 0, 2}}, 0);
  s.base(s.cube, P::Visible, constant({0}));
  S::TableT t;
  t.rows = 3, t.sample_step = kStep;
  auto at = std::make_unique<S::ColumnT>();
  at->name = "at", at->kind = Kind::Place, at->width = 3, at->source = S::ColumnSource::Constant;
  at->data = std::make_unique<S::ResourceRef>(s.ref(numbers({-3, 0, 0, 0, 0, 0, 3, 0, 0})));
  t.columns.push_back(std::move(at));
  S::NodeKindUnion k, l;
  k.Set(std::move(t));
  const std::uint32_t table = s.add(std::move(k), 0, "Table");
  S::CopiesT c;
  c.table = table, c.place = 0;
  l.Set(std::move(c));
  const std::uint32_t copies = s.add(std::move(l), 0, "Copies");
  s.box(copies, .5);
  s.entry().around = {copies};
  const std::vector<std::array<double, 3>> points{{0, .1, -3}, {1.5, 0, -3}};
  for (std::size_t n = 0; n < 4; ++n) {
    S::NamePlaceT& p = *s.entry().names[n]->places[0];
    p.node = copies, p.point = nullptr;
    if (n == 2) p.copy = 2;
    if (n > 1) continue;
    S::NodeKindUnion g;
    g.Set(S::GroupT{});
    p.node = s.add(std::move(g), 0, "Spot"), p.point = std::make_unique<S::Vec3>(0, 0, 0);
    s.base(p.node, P::Translation, constant({points[n][0], points[n][1], points[n][2]}));
  }
  EXPECT_EQ(shown(s), (std::vector<bool>{false, true, true, true})) << "behind one, between two, a copy itself, and all of them";
  const auto b = build(s);
  const auto e = evaluator(*b);
  EXPECT_NEAR(value(e->evaluate(e->grid().frame_start(30)), s.names[2].end)[0], 3 * 9.65 / 20, .1) << "the third";
  s.entry().names[2]->places[0]->point = std::make_unique<S::Vec3>(0, 0, 0);
  EXPECT_NE(refusal(s).find("one copy"), std::string::npos);
}

TEST_F(Names, APlaceByFormula) {
  Turning s(120, {{0, 0, 2}}, 0);
  const std::uint32_t at = s.tracker(), there = s.tracker();
  const E t = s.b.time();
  s.base(at, P::Value, expr({s.b.constant(1).id, t.id}));
  s.base(there, P::Value, expr({(s.b.constant(2) - t).id, s.b.constant(0).id}));
  S::NamePlaceT& p = *s.entry().names[0]->places[0];
  p.node = 0xFFFFFFFF, p.point = nullptr, p.at = at, p.there = there;
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto e = evaluator(*b);
  const EvaluatedScene early = e->evaluate(e->grid().frame_start(30)), late = e->evaluate(e->grid().frame_start(90));
  EXPECT_EQ(value(early, s.names[0].show)[1], 1);
  EXPECT_NEAR(value(early, s.names[0].end)[1], 1, 1e-9);
  EXPECT_EQ(value(late, s.names[0].show)[1], 0);
}

TEST_F(Names, WhereACutFallsDecidesNothingAboutTheSeatsAfterIt) {
  const auto seats = [](double when) {
    Turning s(120, {{0, 0, 2}, {1, 1, 2}, {-1, -1.5, 2}}, 0);
    s.entry().stand = S::NameStand::Beside;
    s.expr_clip(s.eye, P::Translation, s.whole, {s.b.op(ExprOp::Select, s.b.op(ExprOp::Le, s.b.constant(when), s.b.time()), s.b.constant(6), s.b.constant(0)).id, s.b.constant(0).id, s.b.constant(20).id});
    const auto b = build(s);
    const auto e = evaluator(*b);
    const EvaluatedScene now = e->evaluate(e->grid().frame_start(110));
    std::vector<double> out;
    for (const Asked& n : s.names)
      for (const double v : value(now, n.at)) out.push_back(v);
    return out;
  };
  const auto one = seats(1.5), other = seats(1.5 + 1 / 30.);
  for (std::size_t k = 0; k < one.size(); ++k) EXPECT_NEAR(one[k], other[k], 1e-6) << k;
}

TEST_F(Names, APartOutOfTheFrameHasNoLeader) {
  Turning s(60, {{0, 0, 2}}, 0);
  s.entry().keeps_hidden = true;
  s.entry().names[0]->places.push_back(std::make_unique<S::NamePlaceT>());
  S::NamePlaceT& p = *s.entry().names[0]->places[1];
  p.node = s.cube, p.point = std::make_unique<S::Vec3>(40, 0, 0), p.end = s.planned(), p.seen = s.planned();
  const std::uint32_t there = p.seen;
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const EvaluatedScene now = evaluator(*b)->evaluate(kFlicksPerSecond);
  EXPECT_EQ(value(now, s.names[0].seen), (std::array<double, 2>{1, 1}));
  EXPECT_EQ(value(now, there), (std::array<double, 2>{0, 0}));
}

TEST_F(Names, ACutIsNeverDrawnHalfway) {
  Turning s(120, {{0, 0, 2}, {1, 1, 2}}, 0);
  // The camera steps aside between two frames.
  s.expr_clip(s.eye, P::Translation, s.whole, {(s.b.op(ExprOp::Select, s.b.op(ExprOp::Le, s.b.constant(2), s.b.time()), s.b.constant(6), s.b.constant(0))).id, s.b.constant(0).id, s.b.constant(20).id});
  const auto b = build(s);
  ASSERT_TRUE(b && b->container);
  const auto e = evaluator(*b);
  const std::int64_t before = e->grid().frame_start(59), half = before + s.frame / 2, after = e->grid().frame_start(60);
  for (const Asked& n : s.names)
    for (const std::uint32_t t : {n.at, n.show, n.end}) {
      EXPECT_EQ(value(e->evaluate(before), t), value(e->evaluate(half), t));
      if (t == n.end) EXPECT_GT(std::fabs(value(e->evaluate(after), t)[0] - value(e->evaluate(before), t)[0]), 1);
    }
  EXPECT_EQ(value(e->evaluate(before), s.names[0].show)[1], 1);
  EXPECT_EQ(value(e->evaluate(after), s.names[0].show)[1], 1);
}

TEST_F(Names, ACameraThatFollowsANameIsRefusedAndAnOpacityMay) {
  {
    Turning s(60, {{0, 0, 2}});
    s.base(s.cube, P::Opacity, expr({(s.b.constant(1) - read(s, s.names[0].seen, P::Value, 0) * s.b.constant(.5)).id}));
    const auto b = build(s);
    EXPECT_TRUE(b && b->container);
  }
  Turning s(60, {{0, 0, 2}});
  s.pkg->composition->nodes[s.eye]->properties.clear();
  s.base(s.eye, P::Translation, expr({read(s, s.names[0].at, P::Value, 0).id, s.b.constant(0).id, s.b.constant(20).id}));
  EXPECT_NE(refusal(s).find("names are placed when all else is known"), std::string::npos) << refusal(s);
}

TEST_F(Names, WhatIsNoNameIsRefused) {
  const auto refused = [](const std::function<void(Turning&)>& change) {
    Turning s(30, {{0, 0, 2}});
    change(s);
    return refusal(s).find("NAMES_INVALID") != std::string::npos;
  };
  EXPECT_TRUE(refused([](Turning& s) { s.entry().names[0]->words = 999; }));
  EXPECT_TRUE(refused([](Turning& s) { s.entry().names[0]->places.clear(); }));
  EXPECT_TRUE(refused([](Turning& s) { s.entry().names[0]->places[0]->at = s.tracker(); }));
  EXPECT_TRUE(refused([](Turning& s) { s.entry().names[0]->at = s.names[0].show; }));
  EXPECT_TRUE(refused([](Turning& s) { s.entry().area = {1, 1, 0, 0}; }));
  EXPECT_TRUE(refused([](Turning& s) { s.planned(); }));
}

}  // namespace
}  // namespace palladion::eval::test
