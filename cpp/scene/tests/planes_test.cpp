// Layers on planes fixed in the world (package.fbs WorldLayer.plane), as frames are described with them: where each of
// their places is seen at each step of the shutter, against a point of the world put through the camera by hand, and how
// they stand to one another. The arithmetic itself is judged in cpp/eval/tests/world_layers_test.cpp.
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <random>
#include <ranges>
#include <set>

#include "hand_glyphs.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/planes.h"
#include "palladion/scene/testing/planes_reference.h"
#include "world_scene.h"

namespace palladion::scene::test {
namespace {

using Point = std::array<double, 2>;
constexpr double kRight = std::numbers::pi / 2;

/// A turn about one of the layout's camera's axes, right, up and back.
S::ValueUnion turn(std::size_t axis, double angle) {
  std::vector<double> q(4);
  q[axis] = std::sin(angle / 2), q[3] = std::cos(angle / 2);
  return constant(q);
}
struct Planes : World {
  /// Layer i's entry `k` is on a plane.
  void on_plane(std::uint32_t i, S::LayerPlane how, std::size_t k = 0, Point anchor = {}) {
    node(i).world[k]->plane = how;
    node(i).world[k]->anchor = std::make_unique<S::Vec2>(anchor[0], anchor[1]);
  }
  /// A plan laid flat, its anchor `below` units of the frame under its middle and `distance` ahead; up on it is away.
  std::uint32_t floor(double distance, double below = 3) {
    const auto l = layer(distance);
    on_plane(l, S::LayerPlane::InPlan, 0, {0, -below});
    s.base(l, P::PlaneTurn, turn(0, -kRight));
    return l;
  }
  void on(std::uint32_t i, std::uint32_t ground, bool lies, std::size_t k = 0) {
    node(i).world[k]->on = ground;
    node(i).world[k]->on_as = lies ? S::OnLayer::Lies : S::OnLayer::Stands;
  }
};

/// Where a point of a card's content is seen at a step, in the frame's units, and how far ahead of the eye.
struct Seen {
  Point at{};
  double z = 0, third = 0;
};
Seen seen(const FrameDescription& d, const Card& c, Point p, std::size_t step = 0) {
  const Mat4& m = c.plane[std::min(step, c.plane.size() - 1)];
  const CameraStep& eye = d.view->steps[std::min(step, d.view->steps.size() - 1)];
  std::array<double, 4> x{}, v{};
  for (std::size_t k = 0; k < 4; ++k) x[k] = double(m[k]) * p[0] + double(m[4 + k]) * p[1] + double(m[12 + k]);
  for (std::size_t k = 0; k < 4; ++k)
    for (std::size_t j = 0; j < 4; ++j) v[k] += double(eye.view_from_world[4 * j + k]) * x[j];
  const double z = -v[2] / v[3], height = d.view->frame_size[1], lens = height / 2 / std::tan(double(eye.vertical_fov) / 2);
  return {{lens * v[0] / v[3] / z + double(eye.shift[0]) * height, lens * v[1] / v[3] / z + double(eye.shift[1]) * height}, z, x[3]};
}
void expect_at(const Seen& got, Point want, double z, double by = 2e-5) {
  EXPECT_NEAR(got.at[0], want[0], by * (1 + std::fabs(want[0])));
  EXPECT_NEAR(got.at[1], want[1], by * (1 + std::fabs(want[1])));
  EXPECT_NEAR(got.z, z, by * (1 + std::fabs(z)));
  EXPECT_GT(got.third, 0);
}

/// The camera looks along -z from (at, 20), its lens 20 frame units wide for one across at one ahead.
Point project(std::array<double, 3> p, std::array<double, 3> eye, Point shift = {}) {
  const double z = eye[2] - p[2];
  return {20 * (p[0] - eye[0]) / z + shift[0], 20 * (p[1] - eye[1]) / z + shift[1]};
}

TEST(ScenePlanes, AFloorInPlanUnderACameraThatGoesOverIt) {
  Planes w;
  const auto l = w.floor(10);
  const auto stone = w.square(l, 0.2);
  w.s.base(stone, P::Translation, constant({1, 1, 0}));
  w.s.base(w.camera, P::LensShift, constant({0.5, -0.25}));
  w.s.base(l, P::LayerOpacity, constant({0.5}));
  w.s.tween(w.camera, P::Translation, w.span(0, 10), constant({0, 0, 20}), constant({3, 1, 17}));
  const Opened o = opened(w, 20);
  for (const std::int64_t f : {0, 4, 15}) {
    const auto d = described(o, f);
    if (!d) return;
    EXPECT_TRUE(d->world.empty());
    ASSERT_EQ(d->scene3->cards.size(), 1u);
    const Card& c = d->scene3->cards[0];
    ASSERT_TRUE(c.layer);
    EXPECT_EQ(c.layer->rank, 1u);
    EXPECT_EQ(c.layer->ground, 1u);
    EXPECT_EQ(c.layer->opacity, 0.5f);
    EXPECT_EQ(c.domain, S::RadiometricDomain::DisplayReferred);
    ASSERT_EQ(c.content->draws.size(), 2u);
    // Half a unit of the world for one of the layout; a stroke's width stays one of the drawing.
    EXPECT_FLOAT_EQ(c.content->draws[1].stroke->width, 0.2f);
    const double t = std::min(1.0, double(f) / 10);
    const std::array<double, 3> eye = {3 * t, t, 20 - 3 * t};
    // The anchor is where the shifted lens had it: (0, -3) as seen, ten units ahead.
    const double ax = (0 - 0.5) / 2, ay = (-3 + 0.25) / 2;
    for (const Point p : {Point{0, -3}, {1, 1}, {-4, 20}, {6, -2}}) {
      const std::array<double, 3> at = {ax + p[0] / 2, ay, 10 - (p[1] + 3) / 2};
      expect_at(seen(*d, c, p), project(at, eye, {0.5, -0.25}), eye[2] - at[2]);
    }
  }
}

TEST(ScenePlanes, APaintedFloorIsAsDrawnUntilTheCameraMoves) {
  Planes w;
  const auto l = w.layer(10);
  w.on_plane(l, S::LayerPlane::AsSeen, 0, {0, -3});
  w.s.base(l, P::PlaneTurn, turn(0, -kRight));
  w.square(l);
  w.s.base(w.view, P::Scale, constant({2, 2, 1}));
  w.s.base(w.view, P::Translation, constant({1, 0.5, 0}));
  w.s.tween(w.camera, P::Translation, w.span(2, 10), constant({0, 0, 20}), constant({5, 0, 20}));
  const Opened o = opened(w, 20);
  const auto still = described(o, 1), moved = described(o, 15);
  if (!still || !moved) return;
  const Card &a = still->scene3->cards.at(0), &b = moved->scene3->cards.at(0);
  EXPECT_EQ(a.content->hash, b.content->hash);
  // Under the frame's zoom the eye is ten ahead and half the way across; (0, -3) is seen at (1, -5.5).
  for (const Point p : {Point{0, -3}, {2, -1}, {-3, -4}}) {
    const Point shown = {1 + 2 * p[0], 0.5 + 2 * p[1]};
    // The floor goes through its anchor, ten ahead of the eye: at its own height it is as far as that height is low.
    const double z = 10 * -5.5 / shown[1];
    expect_at(seen(*still, a, p), shown, z);
    expect_at(seen(*moved, b, p), {shown[0] - 5 * 20 / z, shown[1]}, z);
  }
  EXPECT_LE(seen(*still, a, {0, 1}).third, 0) << "above the horizon the rays of the layout don't meet it";
}

TEST(ScenePlanes, OverAShutterASmearedPlaneGoesByItsMomentsAndASharpOneStays) {
  Planes w;
  const auto floor = w.floor(10), door = w.layer(15);
  w.on_plane(door, S::LayerPlane::InPlan, 0, {2, 0});
  w.node(door).world[0]->shutter = S::LayerShutter::Sharp;
  w.square(floor), w.square(door);
  w.s.tween(door, P::PlaneTurn, w.span(0, 10), turn(1, 0), turn(1, -1));
  w.s.tween(w.camera, P::Translation, w.span(0, 10), constant({0, 0, 20}), constant({10, 0, 20}));
  w.s.tween(w.camera, P::VerticalFov, w.span(0, 10), constant({0.5}), constant({0.3}));
  w.s.tween(w.camera, P::LensShift, w.span(0, 10), constant({0, 0}), constant({3, 1}));
  const Opened o = opened(w, 20);
  const auto d = described(o, 4, 8), once = described(o, 4, 1);
  if (!d || !once) return;
  ASSERT_EQ(d->view->steps.size(), 8u);
  EXPECT_EQ(d->overlay.size(), 1u);
  ASSERT_EQ(d->scene3->cards.size(), 2u);
  const Card &f = d->scene3->cards[0], &s = d->scene3->cards[1];
  ASSERT_EQ(f.plane.size(), 1u) << "the floor itself stands still";
  ASSERT_EQ(s.plane.size(), 8u);
  const double turned = -0.425, half = 0.5 / 2;
  for (std::size_t k = 0; k < 8; ++k) {
    const double t = (4 + (k + 0.5) / 16) / 10;
    const CameraStep& eye = d->view->steps[k];
    EXPECT_NEAR(eye.vertical_fov, 0.5 - 0.2 * t, 1e-6);
    EXPECT_NEAR(eye.shift[0], 3 * t / 8, 1e-6);
    const double lens = 4 / std::tan(double(eye.vertical_fov) / 2), first = 4 / std::tan(half);
    const double unit = 10 / first;
    const std::array<double, 3> at = {unit * 1, unit * -3, 10 - unit * 4};
    const double z = 20 - at[2];
    expect_at(seen(*d, f, {1, 1}, k), {lens * (at[0] - 10 * t) / z + 3 * t, lens * at[1] / z + t}, z, 5e-5);
    // The door as the middle's eye saw it as it stood then.
    const double middle = 0.425, wide = 4 / std::tan((0.5 - 0.2 * middle) / 2), u = 15 / first;
    const std::array<double, 3> edge = {u * 2 + std::cos(turned) * u, u * 1, 5 - std::sin(turned) * u};
    const double far = 20 - edge[2];
    expect_at(seen(*d, s, {3, 1}, k), {wide * (edge[0] - 10 * middle) / far + 3 * middle, wide * edge[1] / far + middle}, far, 5e-5);
  }
  EXPECT_EQ(once->view->steps.size(), 1u);
  // Nothing on a plane is smeared: one eye, the middle's.
  w.node(floor).world[0]->shutter = S::LayerShutter::Sharp;
  Planes quiet;
  const auto l = quiet.floor(10);
  quiet.node(l).world[0]->shutter = S::LayerShutter::Sharp;
  quiet.square(l);
  quiet.s.tween(quiet.camera, P::Translation, quiet.span(0, 10), constant({0, 0, 20}), constant({10, 0, 20}));
  const Opened q = opened(quiet, 20);
  const auto one = described(q, 4, 8);
  if (!one) return;
  EXPECT_EQ(one->view->steps.size(), 1u);
  EXPECT_EQ(one->scene3->cards.at(0).plane.size(), 1u);
}

/// A worker keeps the scenes its layers are read from, one for each moment of the shutter, and moves them on: a frame is
/// the same whichever were asked before, where a layer's place goes by its parent, by a value that another node holds, or by
/// one that is worked out from both, and where the film cuts.
TEST(ScenePlanes, AFrameIsTheSameInWhateverOrderTheyAreAskedFor) {
  Planes w;
  Package& s = w.s;
  const auto held = tracker(s, w.view), far = tracker(s, w.view);
  s.tween(held, P::Value, w.span(3, 15), constant({0, 0}), constant({4, 0}));
  s.base(far, P::Value, constant({9, 0}));
  s.tween(far, P::Value, w.span(8, 9), constant({9, 0}), constant({15, 0}));
  const E at = read(s, held, C::Property, 0, P::Value), off = read(s, far, C::Property, 0, P::Value);
  const auto floor = w.floor(10);
  w.square(floor, 0, 6);
  const auto carried = s.group(w.view);  // goes by the value, and with it all below
  s.base(carried, P::Translation, expr({at.id, s.b.constant(0).id, s.b.constant(0).id}));
  const auto below = w.layer(12, carried);
  w.square(below, 0.1);
  const auto worked = s.group(w.view);
  w.entry(worked);
  s.base(worked, P::WorldChoice, constant({1}));
  s.base(worked, P::Distance, expr({(off + 0.25 * at).id}));
  const auto part = w.square(worked);
  s.base(part, P::Translation, expr({(0.5 * at).id, (0.1 * off).id, s.b.constant(0).id}));
  const auto standing = w.layer(10);
  w.on(standing, floor, false), w.square(standing);
  s.tween(standing, P::Translation, w.span(0, 20), constant({-3, 0, 0}), constant({3, 0, 0}));
  const auto lies = w.layer(10);
  w.on_plane(lies, S::LayerPlane::InPlan), w.on(lies, floor, true), w.square(lies, 0.05);
  s.tween(lies, P::Visible, w.span(14, 0), constant({1}), constant({0}));  // a cut
  s.tween(w.camera, P::Translation, w.span(0, 14), constant({0, 0, 20}), constant({6, 1, 18}));
  s.tween(w.camera, P::Translation, w.span(14, 0), constant({6, 1, 18}), constant({-2, 0, 21}));
  const Opened o = opened(w, 24);
  ASSERT_TRUE(o.scene);
  expect_same("in turn", *o.built);
  Worker walks(o.scene), jumps(o.scene);
  const auto digest = [](Worker& by, std::int64_t f, std::uint32_t steps) {
    ir::Diagnostics d;
    const auto y = by.describe(f, {steps, steps > 1 ? 180u : 360u}, d, true);
    EXPECT_TRUE(y) << "frame " << f << ": " << messages(d);
    return y ? y->digest : ir::Hash{};
  };
  std::map<std::pair<std::int64_t, std::uint32_t>, ir::Hash> in_turn;
  for (const std::uint32_t steps : {8u, 1u})
    for (std::int64_t f = 0; f < 24; ++f) in_turn[{f, steps}] = digest(walks, f, steps);
  EXPECT_NE(in_turn.at({5, 8}), in_turn.at({6, 8}));
  std::mt19937 rng(7);
  for (int k = 0; k < (kSanitized ? 40 : 400); ++k) {
    const std::int64_t f = std::int64_t(rng() % 24);
    const std::uint32_t steps = rng() % 4 ? 8 : 1;
    EXPECT_EQ(digest(jumps, f, steps), in_turn.at({f, steps})) << "frame " << f << " of " << steps << " steps, as number " << k;
  }
  for (const std::int64_t f : {0, 7, 13, 14, 23}) EXPECT_EQ(described(o, f, 8, true)->digest, in_turn.at({f, 8})) << "a worker of its own, frame " << f;
}

/// The place that a layout gives a letter is in no step, and one drawing of it is read without the letter's own transform; and
/// two may read one value, of which the layer's stands under a clip.
TEST(ScenePlanes, ALayerFollowsWhatALayoutMovesAndAReadItNoLongerTakes) {
  World w;
  Package& s = w.s;
  const eval::test::HandEquation text = eval::test::three_items(s, true);
  const std::uint32_t moved = text.glyphs[1];
  const auto held = tracker(s, w.view);
  s.tween(held, P::Value, w.span(0, 20), constant({0, 0}), constant({1, 0}));
  const E x = read(s, moved, C::PointsBox, 0);
  s.pkg->composition->reads.back()->drawing = 0;
  const E v = read(s, held, C::Property, 0, P::Value);
  std::uint32_t l = 0;
  for (const E d : {12 + x, 9 + v}) {
    l = s.group(w.view);
    w.entry(l), w.square(l);
    s.base(l, P::WorldChoice, constant({1}));
    s.base(l, P::Distance, expr({d.id}));
  }
  s.tween(l, P::Distance, w.span(6, 14), constant({9}), constant({9}));
  s.base(w.square(w.view), P::Brightness, expr({v.id}));
  s.tween(w.camera, P::Translation, w.span(0, 20), constant({0, 0, 20}), constant({2, 0, 20}));
  w.span.finish(24);
  Opened o;
  o.built = eval::test::build_typeset(s, [&](ir::PackageBuild& pb) {
    text.typeset(pb);
    auto travel = std::make_unique<S::LayoutTravelT>();
    travel->node = moved, travel->start = 4, travel->end = travel->until = 12;
    travel->from = std::make_unique<S::Vec2>(0, 0), travel->to = std::make_unique<S::Vec2>(3, 1);
    pb.object().baked->layout_travel.push_back(std::move(travel));
  });
  ASSERT_TRUE(o.built);
  ir::Diagnostics d;
  o.scene = OpenedScene::open(o.built->file, d);
  ASSERT_TRUE(o.scene) << messages(d);
  Worker walks(o.scene);
  std::set<float> far;
  for (std::int64_t f = 0; f < 24; ++f) {
    ir::Diagnostics said;
    const auto y = walks.describe(f, {8, 180}, said, true);
    ASSERT_TRUE(y) << "frame " << f << ": " << messages(said);
    EXPECT_EQ(y->digest, described(o, f, 8, true)->digest) << "frame " << f;
    far.insert(y->world.at(0).z);
  }
  EXPECT_GE(far.size(), 8u) << "it goes away with what the layout moves";
}

/// A lettered card on a plane that turns, whose move is written on each of its parts, goes through the open shutter as the
/// same drawing does that moves as one; so does a group that lies on a ground, by the ground's shutter.
TEST(ScenePlanes, AGroupThatMovesAsOneIsSmearedAsOneObjectIs) {
  const auto frame = [](bool one, bool lies, bool stretched, bool apart = false) {
    Planes w;
    const auto door = w.layer(15), sheet = lies ? w.layer(15) : door;
    w.on_plane(door, S::LayerPlane::InPlan, 0, {2, 0});
    if (lies) w.square(door), w.on_plane(sheet, S::LayerPlane::InPlan), w.on(sheet, door, true), w.node(sheet).world[0]->shutter = S::LayerShutter::Sharp;
    const double x = stretched ? 2 : 1, y = stretched ? 0.5 : 1;
    w.s.base(sheet, P::Scale, constant({x, y, 1}));
    const auto card = w.square(sheet), inner = w.s.group(sheet);
    w.square(inner, 0, 0.5);
    w.s.tween(door, P::PlaneTurn, w.span(0, 10), turn(1, 0), turn(1, -1));
    const auto moved = [&](std::uint32_t n, double by_x, double by_y) {
      w.s.tween(n, P::Translation, w.span(0, 10), constant({0, 0, 0}), constant({by_x, by_y, 0}));
      if (!stretched) w.s.tween(n, P::Angle, w.span(0, 10), constant({0}), constant({2}));
    };
    if (one) moved(sheet, 5 * x, y);
    else moved(card, apart ? 4 : 5, 1), moved(inner, 5, 1);
    const Opened o = opened(w, 20);
    const auto d = described(o, 4, 8);
    std::vector<std::vector<Seen>> out;  // a corner of the card and of its letter, at each step
    if (d && d->scene3 && d->scene3->cards.size() == (lies ? 2u : 1u)) {
      const Card& c = d->scene3->cards.back();
      EXPECT_EQ(c.plane.size(), 8u);
      for (const auto& draw : c.content->draws) {
        out.emplace_back();
        const auto& t = draw.transform;
        for (std::size_t k = 0; k < c.plane.size(); ++k) out.back().push_back(seen(*d, c, {t[0] + t[2] + t[4], t[1] + t[3] + t[5]}, k));
      }
    }
    return out;
  };
  for (const int way_of : {0, 1, 2, 3}) {
    SCOPED_TRACE(way_of);
    const bool lies = way_of & 1, stretched = way_of & 2;
    const auto one = frame(true, lies, stretched), parts = frame(false, lies, stretched), apart = frame(false, lies, stretched, true);
    ASSERT_EQ(one.size(), 2u);
    ASSERT_EQ(parts.size(), 2u);
    ASSERT_EQ(apart.size(), 2u);
    double way = 0;
    for (std::size_t i = 0; i < 2; ++i) {
      ASSERT_EQ(one[i].size(), parts[i].size());
      for (std::size_t k = 0; k < one[i].size(); ++k) {
        expect_at(parts[i][k], one[i][k].at, one[i][k].z, 1e-4);
        way = std::max(way, std::fabs(apart[i][k].at[0] - parts[i][k].at[0]));
      }
    }
    EXPECT_GT(way, 0.01) << "those that part are sharp in themselves";
  }
}

/// What lies on a ground is where the ground's plan has its places, or where it was seen from its own camera, wherever the
/// ground has gone since and whether it shows or not; what stands on it is told of it.
TEST(ScenePlanes, WhatLiesOnAGroundGoesWithIt) {
  for (const bool shown : {true, false}) {
    Planes w;
    const auto cover = w.s.group(w.view), ground = w.floor(10), shadow = w.s.group(w.view), boy = w.layer(12), tree = w.layer(40);
    const auto late = w.span(5, 5);
    for (const auto l : {cover, shadow}) w.entry(l, S::Stands::World, late), w.s.base(l, P::WorldChoice, constant({1}));
    w.on_plane(cover, S::LayerPlane::InPlan), w.on(cover, ground, true);
    w.on_plane(shadow, S::LayerPlane::AsSeen), w.on(shadow, cover, true);  // on what lies on the ground: on the ground
    w.on(boy, cover, false);
    for (const auto l : {cover, ground, shadow, boy, tree}) w.square(l);
    w.s.tween(w.camera, P::Translation, w.span(0, 10), constant({0, 0, 20}), constant({4, 0, 18}));
    w.s.tween(ground, P::Distance, w.span(10, 5), constant({10}), constant({13}));
    w.s.tween(ground, P::PlaneTurn, w.span(10, 5), turn(0, -kRight), turn(0, -1));
    if (!shown) w.s.base(ground, P::Visible, constant({0}));
    const Opened o = opened(w, 20);
    const auto at_moment = described(o, 5), later = described(o, 15);
    if (!at_moment || !later) return;
    const std::size_t cards = shown ? 3 : 2;
    ASSERT_EQ(later->scene3->cards.size(), cards);
    // In paint order, but the ground first, whose place is counted whether it shows or not.
    for (std::size_t k = 0; k < cards; ++k) {
      EXPECT_EQ(later->scene3->cards[k].layer->rank, shown ? k + 1 : k + 2);
      EXPECT_EQ(later->scene3->cards[k].layer->ground, 1u);
    }
    ASSERT_EQ(later->world.size(), 2u);
    EXPECT_EQ(later->world[0].rank, 5u);  // the tree, farther off
    EXPECT_EQ(later->world[0].ground, 0u);
    EXPECT_EQ(later->world[1].rank, 4u);
    EXPECT_EQ(later->world[1].ground, 1u);
    // At its layout the shadow is as drawn.
    const Card &first = at_moment->scene3->cards[cards - 1], &last = later->scene3->cards[cards - 1];
    const Seen now = seen(*at_moment, first, {1, -2});
    EXPECT_NEAR(now.at[0], 1, 1e-4);
    EXPECT_NEAR(now.at[1], -2, 1e-4);
    // The plan's place (2, 5) is one unit right of the anchor and four beyond it, on the plane as it stands now.
    const double c = std::cos(1), s = std::sin(1);
    const std::array<double, 3> at = {1, -1.5 + 4 * c, 7 - 4 * s};
    expect_at(seen(*later, later->scene3->cards[0], {2, 5}), project(at, {4, 0, 18}), 18 - at[2], 1e-4);
    if (shown) expect_at(seen(*later, later->scene3->cards[1], {2, 5}), project(at, {4, 0, 18}), 18 - at[2], 1e-4);
    // And the shadow's (1, -2), from the eye at (2, 0, 19): 20 (x - 2) / z = 1, 20 y / z = -2 at y = -1.5, so z = 15 ahead.
    const double across = 2.75, beyond = 10 - 4;  // of the anchor (0, -1.5, 10)
    const std::array<double, 3> on = {across, -1.5 + beyond * c, 7 - beyond * s};
    expect_at(seen(*later, last, {1, -2}), project(on, {4, 0, 18}), 18 - on[2], 1e-4);
  }
}

/// The camera rests, and a ground that is not shown moves, or its place in the paint order does: so does what lies on it.
TEST(ScenePlanes, AFrameHoldsNoLongerThanTheHiddenGroundOfWhatItShows) {
  for (const int what : {0, 1, 2, 3}) {
    SCOPED_TRACE(what);
    Planes w;
    const auto within = w.s.group(w.view);
    const auto ground = w.layer(10, within);
    w.on_plane(ground, S::LayerPlane::InPlan, 0, {0, -3}), w.s.base(ground, P::PlaneTurn, turn(0, -kRight));
    const auto cover = w.s.group(w.view), patch = w.s.group(w.view), other = w.floor(10);
    for (const auto& [l, on] : {std::pair{cover, ground}, {patch, cover}}) {
      w.entry(l), w.s.base(l, P::WorldChoice, constant({1}));
      w.on_plane(l, S::LayerPlane::InPlan), w.on(l, on, true);
    }
    for (const auto l : {ground, cover, patch, other}) w.square(l);
    w.s.base(within, P::Visible, constant({0})), w.s.base(cover, P::Visible, constant({0}));
    if (what == 0) w.s.tween(ground, P::PlaneTurn, w.span(5, 5), turn(0, -kRight), turn(0, -1));
    if (what == 1) w.s.tween(ground, P::Distance, w.span(5, 5), constant({10}), constant({13}));
    if (what == 2) w.s.tween(within, P::ZIndex, w.span(7, 0), constant({0}), constant({5}));
    if (what == 3) w.s.tween(cover, P::Opacity, w.span(5, 5), constant({1}), constant({0.5}));  // which nothing reads
    const Opened o = opened(w, 20);
    if (!o.scene) return;
    int changed = 0;
    for (std::int64_t f = 0; f + 1 < 20; ++f) {
      const auto a = described(o, f), b = described(o, f + 1);
      if (!a || !b) return;
      ASSERT_EQ(a->scene3->cards.size(), 2u);
      const bool holds = o.scene->holds_between(f, f + 1, {1});
      if (f == 4) EXPECT_TRUE(!holds || a->digest == b->digest);  // it may take where something starts as a change
      else EXPECT_EQ(holds, a->digest == b->digest) << f;
      changed += a->digest != b->digest;
    }
    EXPECT_EQ(changed, what < 2 ? 5 : what == 2 ? 1 : 0);
  }
}

/// What lies on a ground that has left its plane is nowhere, and the frame says so.
TEST(ScenePlanes, AGroundThatLeavesItsPlaneIsMissed) {
  for (const double choice : {0., 2., 7.}) {
    Planes w;
    const auto ground = w.floor(10), patch = w.s.group(w.view);
    w.entry(ground), w.entry(patch), w.s.base(patch, P::WorldChoice, constant({1}));
    w.on_plane(patch, S::LayerPlane::InPlan), w.on(patch, ground, true);
    w.square(ground), w.square(patch);
    w.s.base(ground, P::Visible, constant({0}));
    w.s.tween(ground, P::WorldChoice, w.span(5, 0), constant({1}), constant({choice}));
    const Opened o = opened(w, 10);
    EXPECT_TRUE(described(o, 4));
    EXPECT_NE(refusal(o, 5).find("node " + std::to_string(patch) + ": its ground, node " + std::to_string(ground) + ", is on no plane then"), std::string::npos)
        << refusal(o, 5);
  }
}

/// Grounds in one plane are one, by the numbers of the scene and not by the description's: in it at each step of the shutter.
TEST(ScenePlanes, WhatIsInOnePlaneSharesItsNumber) {
  Planes w;
  const double far = 1.5 * 20 / 1.7;
  const auto road = w.floor(10), wall = w.layer(12), pavement = w.layer(far), boy = w.layer(11), door = w.layer(12), sharp = w.floor(10);
  w.on_plane(pavement, S::LayerPlane::InPlan), w.on_plane(wall, S::LayerPlane::InPlan), w.on_plane(door, S::LayerPlane::InPlan);
  // Laid out by a place that is seen elsewhere on the floor 1.5 under the eye, and turned about its normal.
  w.node(pavement).world[0]->anchor = std::make_unique<S::Vec2>(3, -1.7);
  const double a = -kRight / 2, b = 0.35;  // about the normal of the plane after it was laid flat
  w.s.base(pavement, P::PlaneTurn, constant({std::sin(a) * std::cos(b), -std::sin(a) * std::sin(b), std::cos(a) * std::sin(b), std::cos(a) * std::cos(b)}));
  w.on(boy, pavement, false);
  w.node(sharp).world[0]->shutter = S::LayerShutter::Sharp;
  for (const auto l : {road, wall, pavement, boy, door, sharp}) w.square(l);
  // The door swings through the wall's plane, in which it is at the middle of frame 5's shutter.
  w.s.tween(door, P::PlaneTurn, w.span(0, 10), turn(1, 0.525), turn(1, -0.475));
  w.s.tween(w.camera, P::Translation, w.span(0, 10), constant({0, 0, 20}), constant({4, 1, 18}));
  const Opened o = opened(w, 12);
  const auto numbers = [&](const FrameDescription& d) {
    std::vector<std::uint32_t> out;
    for (const Card& c : d.scene3->cards) out.push_back(c.layer->ground);
    out.push_back(d.world.at(0).ground);
    return out;
  };
  using Numbers = std::vector<std::uint32_t>;
  const auto still = described(o, 11, 8), moves = described(o, 5, 8), once = described(o, 5, 1);
  if (!still || !moves || !once) return;
  // Road, wall, pavement, door, sharp, and the boy.
  EXPECT_EQ(numbers(*still), (Numbers{1, 2, 1, 5, 1, 1}));
  EXPECT_EQ(numbers(*moves), (Numbers{1, 2, 1, 5, 6, 1})) << "the sharp one goes with the eye";
  EXPECT_EQ(moves->world[0].rank, 4u);
}

/// Where a ground did not go from one plane right to the next, nothing is taken along, and the frame says why.
TEST(ScenePlanes, OnlyAGroundThatGoesFromOnePlaneToTheNextTakesAnythingAlong) {
  struct Case {
    std::vector<std::pair<int, double>> choices;  // of the ground, whose second entry is laid out at frame 8
    int laid;                                     // of the patch
    const char* why;
  };
  for (const Case& c : {Case{{{8, 2}}, 0, ""},
                        Case{{{8, 2}, {10, 1}, {12, 2}}, 0, ""},
                        Case{{{12, 2}}, 0, "went to its entry 2 by choice 1.000000 and then 1.000000 about frame 8"},
                        Case{{{6, 0}, {8, 2}}, 0, "went to its entry 2 by choice 0.000000"},
                        Case{{{8, 2}, {10, 1}, {14, 2}}, 12, "had its entry 2 at frame 8, before"}}) {
    Planes w;
    const auto ground = w.floor(10), patch = w.s.group(w.view);
    w.entry(ground, S::Stands::World, w.span(8, 0)), w.on_plane(ground, S::LayerPlane::InPlan, 1, {0, -2});
    w.entry(patch, S::Stands::World, w.span(c.laid, 0)), w.s.base(patch, P::WorldChoice, constant({1}));
    w.on_plane(patch, S::LayerPlane::InPlan), w.on(patch, ground, true);
    w.square(ground), w.square(patch);
    double now = 1;
    for (const auto& [at, to] : c.choices) w.s.tween(ground, P::WorldChoice, w.span(at, 0), constant({now}), constant({to})), now = to;
    if (c.choices[0].second == 0) w.s.tween(patch, P::Visible, w.span(6, 2), constant({0}), constant({0})), w.s.tween(patch, P::Visible, w.span(8, 0), constant({0}), constant({1}));
    const Opened o = opened(w, 20);
    if (!*c.why) EXPECT_TRUE(described(o, 16));
    else EXPECT_NE(refusal(o, 16).find(c.why), std::string::npos) << refusal(o, 16);
  }
}

/// A ground, or a card that turns, gets another entry: nothing on it moves then, and all goes on with the new plane.
TEST(ScenePlanes, WhatLiesInPlanComesToTheGroundsPlaces) {
  // Laid there while the frame is zoomed, moved and turned, which its ground was not laid out with.
  Planes w;
  const auto ground = w.floor(10), cover = w.s.group(w.view);
  w.entry(cover, S::Stands::World, w.span(6, 5)), w.s.base(cover, P::WorldChoice, constant({1}));
  w.on_plane(cover, S::LayerPlane::InPlan, 0, {1, 1}), w.on(cover, ground, true);
  for (const auto l : {ground, cover}) w.square(l);
  const auto change = w.span(0, 5);
  w.s.tween(w.view, P::Scale, change, constant({1, 1, 1}), constant({2, 2, 1}));
  w.s.tween(w.view, P::Translation, change, constant({0, 0, 0}), constant({1, 2, 0}));
  w.s.tween(w.view, P::Angle, change, constant({0}), constant({0.5}));
  w.s.tween(w.camera, P::Translation, w.span(8, 5), constant({0, 0, 20}), constant({3, 0, 18}));
  const Opened o = opened(w, 20);
  const auto d = described(o, 15);
  if (!d) return;
  ASSERT_EQ(d->scene3->cards.size(), 2u);
  for (const Point p : {Point{0, -3}, {2, 5}, {-3, 1}}) {
    const Seen on = seen(*d, d->scene3->cards[0], p);
    expect_at(seen(*d, d->scene3->cards[1], p), on.at, on.z);
  }
}

/// Four on one another, of which the first three are laid out again, on another plane or as they are: under a camera that
/// rests, all that lies above stays where it was seen, whatever the order.
TEST(ScenePlanes, EveryGroundBelowCarriesWhatLiesOnIt) {
  for (const auto& [a, b, c] : {std::array{6, 9, 12}, {12, 9, 6}, {9, 12, 6}, {6, 12, 9}, {8, 8, 8}, {8, 8, 12}, {12, 8, 8}, {8, 12, 8}}) {
    SCOPED_TRACE(std::to_string(a) + " " + std::to_string(b) + " " + std::to_string(c));
    Planes w;
    std::vector<std::uint32_t> all{w.floor(10)};
    for (int k = 0; k < 3; ++k) {
      const auto l = w.s.group(w.view);
      w.entry(l, S::Stands::World, w.span(1 + k, 0)), w.s.base(l, P::WorldChoice, constant({1}));
      w.on_plane(l, S::LayerPlane::AsSeen, 0, {0, -3}), w.on(l, all.back(), true);
      all.push_back(l);
    }
    const std::array moments{a, b, c};
    for (std::size_t k = 0; k < 3; ++k) {
      const auto at = w.span(moments[k], 0);
      w.entry(all[k], S::Stands::World, at, k > 0);
      w.on_plane(all[k], S::LayerPlane::AsSeen, 1, {0, -2});
      if (k) w.on(all[k], all[k - 1], true, 1);
      w.s.tween(all[k], P::WorldChoice, at, constant({1}), constant({2}));
    }
    w.s.tween(all[0], P::Distance, w.span(a, 0), constant({10}), constant({15}));
    w.s.tween(all[0], P::PlaneTurn, w.span(a, 0), turn(0, -kRight), turn(0, -1));
    for (const auto l : all) w.square(l);
    w.s.tween(w.camera, P::Translation, w.span(0, 4), constant({0, 0, 20}), constant({2, 1, 18}));
    const Opened o = opened(w, 20);
    const auto before = described(o, 5), after = described(o, 15);
    if (!before || !after) return;
    ASSERT_EQ(before->scene3->cards.size(), 4u);
    ASSERT_EQ(after->scene3->cards.size(), 4u);
    for (std::size_t k = 1; k < 4; ++k)
      for (const Point p : {Point{0, -3}, {2, -2}, {-3, -5}}) {
        const Seen then = seen(*before, before->scene3->cards[k], p), now = seen(*after, after->scene3->cards[k], p);
        EXPECT_NEAR(now.at[0], then.at[0], 1e-4) << k;
        EXPECT_NEAR(now.at[1], then.at[1], 1e-4) << k;
        EXPECT_GT(std::fabs(now.z - then.z), 0.1) << k;
      }
  }
}

TEST(ScenePlanes, ANewEntryBeginsAsTheOneBeforeIsSeen) {
  Planes w;
  const auto ground = w.floor(10), cover = w.s.group(w.view);
  w.entry(cover), w.s.base(cover, P::WorldChoice, constant({1}));
  w.on_plane(cover, S::LayerPlane::InPlan), w.on(cover, ground, true);
  w.square(ground, 0.1), w.square(cover, 0.1);
  const auto then = w.span(8, 4);
  w.entry(ground, S::Stands::World, then, true);
  w.on_plane(ground, S::LayerPlane::AsSeen, 1, {0, 2});
  w.choose(ground, 8, 2);
  // From the new entry on a wall, 12 ahead.
  w.s.tween(ground, P::Distance, w.span(8, 0), constant({10}), constant({12}));
  w.s.tween(ground, P::PlaneTurn, w.span(8, 0), turn(0, -kRight), turn(1, 0.4));
  w.s.tween(w.camera, P::Translation, w.span(0, 16), constant({0, 0, 20}), constant({4, 0.5, 18}));
  const Opened o = opened(w, 20);
  const auto before = described(o, 7), after = described(o, 8), later = described(o, 16);
  if (!before || !after || !later) return;
  for (const auto& d : {before, after, later}) ASSERT_EQ(d->scene3->cards.size(), 2u);
  for (const Point p : {Point{0, 2}, {1, 1}, {-3, 8}}) {
    // Frame 8's camera sees the floor's place, now on the wall, where it would have seen the floor.
    const std::array<double, 3> at = {p[0] / 2, -1.5, 10 - (p[1] + 3) / 2};
    for (const Card& c : after->scene3->cards) {
      const Seen got = seen(*after, c, p);
      const Point want = project(at, {2, 0.25, 19});
      EXPECT_NEAR(got.at[0], want[0], 2e-4);
      EXPECT_NEAR(got.at[1], want[1], 2e-4);
    }
    const Seen a = seen(*later, later->scene3->cards[0], p), b = seen(*later, later->scene3->cards[1], p);
    EXPECT_NEAR(a.at[0], b.at[0], 2e-4);
    EXPECT_NEAR(a.at[1], b.at[1], 2e-4);
    EXPECT_NEAR(a.z, b.z, 2e-4);
  }
  // The width of a stroke stays one of the drawing, though L is no turn and scale any more.
  for (const Card& c : later->scene3->cards) EXPECT_FLOAT_EQ(c.content->draws[1].stroke->width, 0.1f);
}

/// A sign taken off its wall as it was seen there: a card that faces the camera, which shows the wall's perspective for ever, and
/// in the order an upright layer like any other. It is one again to whatever begins as it is seen.
TEST(ScenePlanes, WhatIsTakenOffItsWallFacesTheCameraAsItWasSeen) {
  Planes w;
  const auto floor = w.floor(12), sign = w.layer(10), boy = w.layer(14);
  w.on_plane(sign, S::LayerPlane::InPlan, 0, {0, 1});
  w.s.base(sign, P::PlaneTurn, turn(1, 0.9));
  w.square(floor), w.square(sign, 0.1), w.square(boy);
  w.entry(sign, S::Stands::World, w.span(8, 4), true).anchor = std::make_unique<S::Vec2>(1, 1);
  w.on(sign, floor, false, 1);
  w.entry(sign, S::Stands::World, w.span(14, 1), true).anchor = std::make_unique<S::Vec2>(-1, 0);  // and as that is seen
  w.choose(sign, 8, 2), w.choose(sign, 14, 3);
  w.s.tween(w.camera, P::Translation, w.span(0, 16), constant({0, 0, 20}), constant({4, 0.5, 16}));
  const Opened o = opened(w, 20);
  const auto wall = [&](Point p) {  // where the wall has it, half a unit of the world for one
    return std::array<double, 3>{p[0] / 2 * std::cos(0.9), 0.5 + (p[1] - 1) / 2, 10 - p[0] / 2 * std::sin(0.9)};
  };
  const auto eye = [](double f) { return std::array<double, 3>{4 * f / 16, 0.5 * f / 16, 20 - 4 * f / 16}; };
  const auto card = [](const FrameDescription& d) -> const Card& { return *std::ranges::find_if(d.scene3->cards, [](const Card& c) { return !c.layer->ground; }); };
  const auto anchored = [&](double f, double at, Point p, double ahead) {  // of a card laid out at frame f, seen at `at`, p's place in the frame then
    const auto e = eye(f);
    return project({(p[0] / 20) * ahead + e[0], (p[1] / 20) * ahead + e[1], e[2] - ahead}, eye(at));
  };
  for (const double f : {8., 11., 14., 16.}) {
    const auto d = described(o, std::int64_t(f));
    ASSERT_TRUE(d);
    ASSERT_EQ(d->scene3->cards.size(), 2u);
    ASSERT_EQ(d->world.size(), 2u);
    const Card& c = card(*d);
    const SeenLayer &back = d->world[0], &front = d->world[1];
    EXPECT_FALSE(back.leans);
    ASSERT_TRUE(front.leans);
    EXPECT_FALSE(front.content);
    EXPECT_EQ(messages(validate_description(*d, 1)), "") << f;
    EXPECT_EQ(front.rank, c.layer->rank);
    EXPECT_EQ(front.ground, f < 14 ? std::ranges::max(d->scene3->cards, {}, [](const Card& c) { return c.layer->ground; }).layer->ground : 0);
    EXPECT_FLOAT_EQ(front.opacity, 1);
    EXPECT_FLOAT_EQ(c.content->draws[1].stroke->width, 0.1f);
    const double ahead = f < 14 ? 10 - (f - 8) / 4 : 10 - (f - 14) / 4;  // of what stands 10 from its layout's camera
    EXPECT_NEAR(front.z, ahead, 1e-5);
    for (const Point p : {Point{1, 1}, {-1, 0}, {3, 4}}) {
      // As the wall was seen at frame 8, and that picture's places on the first card; then as that is seen at 14.
      Point want = project(wall(p), eye(8));
      want = anchored(8, std::min(f, 14.), want, 10);
      if (f > 14) want = anchored(14, f, want, 10);
      const Seen got = seen(*d, c, p);
      EXPECT_NEAR(got.at[0], want[0], 2e-4) << f << " " << p[0];
      EXPECT_NEAR(got.at[1], want[1], 2e-4) << f << " " << p[0];
      EXPECT_NEAR(got.z, ahead, 1e-4);
    }
  }
  // It has its shutter as others do.
  const auto open = described(o, 10, 4);
  ASSERT_TRUE(open);
  EXPECT_EQ(open->view->steps.size(), 4u);  // by which its card, which stands still while the camera doesn't turn, is seen
  EXPECT_NEAR(open->world[1].ends[0], 9.5, 2e-3);
}

TEST(ScenePlanes, WhatIsStretchedUnevenlyKeepsTheWidthOfItsStrokes) {
  Planes w;
  const auto even = w.floor(10), wide = w.floor(10), flat = w.floor(10);
  for (const auto l : {even, wide, flat}) w.square(l, 0.2);
  w.s.base(even, P::Scale, constant({4, 4, 1}));
  w.s.base(wide, P::Scale, constant({4, 0.5, 1}));
  w.s.base(flat, P::Scale, constant({4, 0, 1}));
  const Opened o = opened(w, 4);
  const auto d = described(o, 0);
  if (!d) return;
  ASSERT_EQ(d->scene3->cards.size(), 2u) << "one that is stretched to nothing isn't there";
  const Card &a = d->scene3->cards[0], &b = d->scene3->cards[1];
  EXPECT_FLOAT_EQ(a.content->draws[1].stroke->width, 0.05f);  // in units that are four of the layout's
  EXPECT_EQ(a.content->draws[1].transform, (Affine2{1, 0, 0, 1, 0, 0}));
  EXPECT_FLOAT_EQ(b.content->draws[1].stroke->width, 0.2f);
  EXPECT_EQ(b.content->draws[1].transform, (Affine2{4, 0, 0, 0.5f, 0, 0}));
  expect_at(seen(*d, a, {1, 1}), project({2, -1.5, 10 - 3.5}, {0, 0, 20}), 13.5);
  expect_at(seen(*d, b, {4, 0.5}), project({2, -1.5, 10 - 1.75}, {0, 0, 20}), 11.75);
}

/// What a pass reads of a plane, and what its place in the frame's key follows.
TEST(ScenePlanes, WhatIsWrittenHoldsAndEachNumberIsInTheKey) {
  Planes w;
  const auto floor = w.floor(10), boy = w.layer(12);
  w.on(boy, floor, false);
  w.square(floor, 0.1), w.square(boy);
  w.s.tween(w.camera, P::Translation, w.span(0, 10), constant({0, 0, 20}), constant({4, 0, 18}));
  w.s.tween(boy, P::Distance, w.span(0, 10), constant({12}), constant({9}));
  const Opened o = opened(w, 12);
  const auto d = described(o, 5, 8);
  if (!d) return;
  const auto wrong = [](const FrameDescription& x) { return messages(validate_description(x, 8)); };
  EXPECT_EQ(wrong(*d), "");
  // As it opens and closes: 12 to 9 over ten frames, the camera going two ahead meanwhile.
  EXPECT_FLOAT_EQ(d->world.at(0).z, float(12 - 5 * 0.525));
  EXPECT_FLOAT_EQ(d->world[0].ends[0], float(12 - 5 * 0.5));
  EXPECT_NEAR(d->world[0].ends[1], 12 - 5 * 0.55, 1e-5);
  const Card& c = d->scene3->cards.at(0);
  EXPECT_FLOAT_EQ(c.layer->nearest, 0.5f);
  std::vector<Hash> leaves{c.leaf};
  const auto changed = [&](auto&& change) {
    Card x = c;
    change(*x.layer);
    leaves.push_back(card_leaf(x));
  };
  changed([](CardLayer& l) { l.opacity = 0.5f; });
  changed([](CardLayer& l) { l.brightness = 0.5f; });
  changed([](CardLayer& l) { l.blend = S::BlendMode::Plus; });
  changed([](CardLayer& l) { l.nearest = 1; });
  changed([](CardLayer& l) { l.rank = 9; });
  changed([](CardLayer& l) { l.ground = 9; });
  Card none = c;
  none.layer.reset();
  leaves.push_back(card_leaf(none));
  DrawGroup g;
  g.last = 2, g.opacity = 0.5f;
  const auto grouped = make_card_content(c.content->draws, {g});
  leaves.push_back(grouped->hash), leaves.push_back(c.content->hash);
  std::ranges::sort(leaves, {}, &Hash::bytes);
  EXPECT_TRUE(std::ranges::adjacent_find(leaves) == leaves.end());
  // Groups are a layer's alone, and a layer has a place among the others.
  auto broken = std::make_shared<FrameDescription>(*d);
  auto scene = std::make_shared<Scene3>(*d->scene3);
  scene->cards[0].content = grouped;
  scene->cards[0].leaf = card_leaf(scene->cards[0]);
  scene->hash = scene3_hash(*scene);
  broken->scene3 = scene;
  seal(*broken);
  EXPECT_EQ(wrong(*broken), "");
  scene->cards[0].layer->rank = 0;
  scene->cards[0].leaf = card_leaf(scene->cards[0]);
  scene->hash = scene3_hash(*scene);
  seal(*broken);
  EXPECT_NE(wrong(*broken).find("without a rank"), std::string::npos);
}

/// Without a plane that is shown a frame is what it was: upright layers alone need no eye.
TEST(ScenePlanes, AHiddenPlaneLeavesTheFrameAsItWas) {
  const auto frame = [](bool plane) {
    Planes w;
    w.square(w.layer(12)), w.square(w.layer(30));
    if (plane) {
      const auto l = w.floor(10);
      w.square(l);
      w.s.base(l, P::Visible, constant({0}));
    }
    w.s.base(w.camera, P::LensShift, constant({1, 0}));
    w.s.tween(w.camera, P::Translation, w.span(0, 8), constant({0, 0, 20}), constant({4, 0, 18}));
    const Opened o = opened(w, 10);
    const auto d = described(o, 5, 8);
    EXPECT_TRUE(d->scene3->cards.empty());
    EXPECT_FALSE(d->view->steps[0].lens());
    EXPECT_EQ(d->world[0].rank, 0u);
    return d->digest;
  };
  EXPECT_EQ(frame(true), frame(false));
}

TEST(ScenePlanes, AFrameHoldsSoManyPlanes) {
  Planes w;
  for (int k = 0; k < 1025; ++k) w.square(w.floor(10 + k));
  const Opened o = opened(w, 2);
  EXPECT_NE(refusal(o, 0).find("shows 1024"), std::string::npos);
}

// -- how a plane is seen, and what covers what (planes.h)

/// Rays through a lens as wide as its aperture, from a place of it through what is sharp, meet the plane where the formula
/// says that they do.
TEST(PlanesSeen, EachPlaceOfTheLensSeesThePlaneWhereItsRayMeetsIt) {
  std::mt19937_64 rng{20261225};
  const auto in = [&](double a, double b) { return std::uniform_real_distribution<double>(a, b)(rng); };
  int met = 0;
  for (int trial = 0; trial < 3000; ++trial) {
    View view;
    view.frame_size = {14.f, 8.f};
    CameraStep eye;  // at the origin, looking along -z
    for (std::size_t k = 0; k < 4; ++k) eye.view_from_world[5 * k] = 1;
    eye.vertical_fov = float(in(0.2, 1.2)), eye.aperture = float(in(0.05, 0.6)), eye.focus = float(in(4, 30));
    eye.shift = {float(in(-0.3, 0.3)), float(in(-0.3, 0.3))};
    view.steps = {eye};
    Card c;
    Mat4 m{};
    for (std::size_t k : {0, 1, 2, 4, 5, 6}) m[k] = float(in(-1, 1));
    m[3] = float(in(-0.05, 0.05)), m[7] = float(in(-0.05, 0.05)), m[15] = 1;
    m[12] = float(in(-3, 3)), m[13] = float(in(-3, 3)), m[14] = float(in(-30, -5));
    c.plane = {m};
    const auto plane = plane_seen(c, view, 0);
    ASSERT_TRUE(plane);
    const LayerLens lens = layer_lens(view);
    const double wide = 4 / std::tan(double(eye.vertical_fov) / 2);
    for (int n = 0; n < 5; ++n) {
      const double x = in(-4, 4), y = in(-4, 4), a = in(0, 7), r = std::sqrt(in(0, 1));
      const Point from = {r * std::cos(a), r * std::sin(a)};
      const double w = double(m[3]) * x + double(m[7]) * y + 1;
      const auto of = [&](std::size_t k) { return (double(m[k]) * x + double(m[4 + k]) * y + double(m[12 + k])) / w; };
      const std::array<double, 3> at = {of(0), of(1), -of(2)};  // the last ahead
      if (!(w > 0.1 && at[2] > 1)) continue;
      EXPECT_NEAR(plane->nearness.at(wide * at[0] / at[2] + double(eye.shift[0]) * 8, wide * at[1] / at[2] + double(eye.shift[1]) * 8), 1 / at[2], 1e-6);
      if (std::hypot(plane->nearness.x, plane->nearness.y) * lens.spread > 0.9 || std::fabs(lens.radius(1 / at[2])) > lens.widest) continue;
      ++met;
      // From the lens's place to it, and where that ray passes the plane that is sharp.
      const double focus = eye.focus, t = focus / at[2];
      Point q{};
      for (std::size_t k = 0; k < 2; ++k) {
        const double start = double(eye.aperture) / 2 * from[k];
        q[k] = wide * (start + (at[k] - start) * t) / focus + double(eye.shift[k]) * 8;
      }
      const Point p = place_behind(*plane, lens, from, q);
      const Map3& b = plane->from_picture;
      const double third = b[6] * p[0] + b[7] * p[1] + b[8];
      EXPECT_GT(third, 0);
      EXPECT_NEAR((b[0] * p[0] + b[1] * p[1] + b[2]) / third, x, 1e-4);
      EXPECT_NEAR((b[3] * p[0] + b[4] * p[1] + b[5]) / third, y, 1e-4);
    }
  }
  EXPECT_GT(met, 3000);
}

TEST(PlanesSeen, NearTheEyeItsBlurIsHeldAndItsFocusStays) {
  Planes w;
  const auto l = w.floor(10);
  w.square(l);
  w.s.base(w.camera, P::Aperture, constant({2}));
  w.s.base(w.camera, P::FocusDistance, constant({12}));
  const Opened o = opened(w, 2);
  const auto d = described(o, 0);
  if (!d) return;
  const LayerLens lens = layer_lens(*d->view);
  EXPECT_NEAR(lens.spread, 20, 1e-5);
  EXPECT_NEAR(lens.widest, 1.28, 1e-6);
  const auto plane = plane_seen(d->scene3->cards.at(0), *d->view, 0);
  ASSERT_TRUE(plane);
  // 1.5 under the eye: 1 / z is y / -30, and the lens would grow by 20 / 30 of a way; sharp at 12 ahead.
  EXPECT_NEAR(plane->nearness.y, -1. / 30, 1e-6);
  EXPECT_NEAR(plane->blur.y, 2. / 3, 1e-5);
  EXPECT_NEAR(plane->blur.at(3, -2.5), 0, 1e-5);
  Card low = d->scene3->cards[0];  // half as far under it
  for (Mat4& m : low.plane) m[13] /= 2;
  const auto near = plane_seen(low, *d->view, 0);
  ASSERT_TRUE(near);
  EXPECT_NEAR(near->blur.y, 0.9, 1e-5);
  EXPECT_NEAR(near->blur.at(3, -1.25), 0, 1e-5);
  // Seen edge-on there is nothing to see.
  Card edge = low;
  for (Mat4& m : edge.plane) m[13] = 0;
  EXPECT_FALSE(plane_seen(edge, *d->view, 0));
  const CardLayer fade = *low.layer;
  EXPECT_EQ(near_share(fade, 1 / 0.5), 0);
  EXPECT_NEAR(near_share(fade, 1 / 0.75), 0.5, 1e-9);
  EXPECT_EQ(near_share(fade, 1), 1);
  EXPECT_EQ(near_share(fade, -0.1), 0);
}

LayerShare share(double light, double alpha, double nearness, std::uint32_t rank, std::uint32_t plane = 0, std::uint32_t stands = 0,
                 S::BlendMode blend = S::BlendMode::Normal) {
  return {{light * alpha, light * alpha, light * alpha}, alpha, blend, nearness, rank, plane, stands};
}
double shown(const std::vector<LayerShare>& layers, double behind = 0) {
  const Laid laid = lay_down(layers, order_along(layers));
  return laid.light[0] + laid.left[0] * behind;
}

TEST(PlanesSeen, APlaneGoesBehindTheFirstThatIsNearer) {
  using Order = std::vector<std::uint32_t>;
  // The upright ones keep their order, though a smeared one has passed another.
  std::vector<LayerShare> l = {share(1, 1, 0.05, 1), share(1, 1, 0.12, 2), share(1, 1, 0.1, 3), share(1, 1, 0.11, 4, 4), share(1, 1, 0.11, 5, 4)};
  EXPECT_EQ(order_along(l), (Order{0, 3, 4, 1, 2}));
  l[3].nearness = l[4].nearness = 0.2;
  EXPECT_EQ(order_along(l), (Order{0, 1, 2, 3, 4}));
  l[3].nearness = l[4].nearness = -0.2;  // far beyond its horizon
  EXPECT_EQ(order_along(l), (Order{3, 4, 0, 1, 2}));
  l[3].nearness = l[4].nearness = 0.05 * (1 + 1e-10);  // at one distance the paint order counts
  EXPECT_EQ(order_along(l), (Order{0, 3, 4, 1, 2}));
  l[0].rank = 6;
  EXPECT_EQ(order_along(l), (Order{3, 4, 0, 1, 2}));
  // Two planes at one place among them go by their own distances.
  l = {share(1, 1, 0.1, 1), share(1, 1, 0.08, 2, 2), share(1, 1, 0.07, 3, 3), share(1, 1, 0.08, 4, 2)};
  EXPECT_EQ(order_along(l), (Order{2, 1, 3, 0}));
  // At one distance each has its ground's place in paint order, though that one is hidden.
  l = {share(1, 1, 0.1, 5, 2), share(1, 1, 0.1, 4, 3), share(1, 1, 0.1, 3, 3)};
  EXPECT_EQ(order_along(l), (Order{0, 2, 1}));
}

/// Of all in one plane whose ground is there already, or that have none, the one painted first comes next: over all of it, and
/// not one ground with what is on it after the other.
TEST(ScenePlanes, OnePlaneIsPaintedAsOne) {
  Planes w;
  const auto road = w.floor(10), pavement = w.floor(10), rug = w.s.group(w.view);
  w.entry(rug), w.s.base(rug, P::WorldChoice, constant({1}));
  w.on_plane(rug, S::LayerPlane::InPlan), w.on(rug, road, true);
  for (const auto l : {road, pavement, rug}) w.square(l);
  const Opened o = opened(w, 2);
  const auto d = described(o, 0);
  if (!d) return;
  std::vector<LayerShare> shares;
  for (const Card& c : d->scene3->cards) shares.push_back({.nearness = 0.1, .rank = c.layer->rank, .plane = c.layer->ground});
  std::ranges::reverse(shares);  // rug, pavement, road
  EXPECT_EQ(order_along(shares), (std::vector<std::uint32_t>{2, 1, 0}));
}

TEST(PlanesSeen, NoGroundCutsWhatStandsOnIt) {
  // A figure of alpha a on a ground that is nearer at this pixel: whole, and what is left of it shows the ground.
  for (const double a : {0., 0.25, 1.}) {
    EXPECT_NEAR(shown({share(3, a, 0.1, 2, 0, 1), share(0.5, 1, 0.2, 1, 1)}), a * 3 + (1 - a) * 0.5, 1e-12);
    EXPECT_NEAR(shown({share(3, a, 0.1, 2, 0, 0), share(0.5, 1, 0.2, 1, 1)}), 0.5, 1e-12) << "one that doesn't stand on it is covered";
    // Before its ground nothing is special.
    EXPECT_NEAR(shown({share(3, a, 0.2, 2, 0, 1), share(0.5, 0.5, 0.1, 1, 1)}, 1), a * 3 + (1 - a) * 0.75, 1e-12);
  }
  // A wall between him and the ground still covers him; what lies on the ground doesn't.
  EXPECT_NEAR(shown({share(3, 1, 0.1, 3, 0, 1), share(0.5, 1, 0.3, 1, 1), share(0.1, 1, 0.3, 2, 1), share(7, 0.5, 0.2, 4, 2)}), 3.5 + 1.5, 1e-12);
  // The light of a lamp counts once, whatever the ground does to it.
  EXPECT_NEAR(shown({share(3, 1, 0.1, 2, 0, 1, S::BlendMode::Plus), share(0.5, 1, 0.2, 1, 1)}), 3.5, 1e-12);
  // Two on one ground, the nearer first; and each on a ground of his own.
  EXPECT_NEAR(shown({share(1, 0.5, 0.1, 2, 0, 1), share(2, 0.5, 0.15, 3, 0, 1), share(4, 1, 0.2, 1, 1)}), 0.5 * 2 + 0.5 * (0.5 * 1 + 0.5 * 4), 1e-12);
  EXPECT_NEAR(shown({share(1, 0.5, 0.1, 2, 0, 1), share(2, 0.5, 0.15, 3, 0, 2), share(4, 1, 0.2, 1, 1), share(8, 1, 0.3, 4, 2)}),
              // With the second his ground goes, and what is before him is the first's ground, whole; without him his ground covers all.
              0.5 * 4 + 0.5 * 8, 1e-12);
}

double light_of(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }

TEST(PlanesReference, AFloorStaysEvenAndALampOnItKeepsItsLight) {
  for (const double aperture : {0., 0.7}) {
    Planes w;
    const auto floor = w.floor(10), lamp = w.s.group(w.view);
    w.entry(lamp), w.s.base(lamp, P::WorldChoice, constant({1}));
    w.on_plane(lamp, S::LayerPlane::InPlan), w.on(lamp, floor, true);
    w.node(lamp).blend = S::BlendMode::Plus;
    w.square(floor), w.square(lamp);
    w.s.base(w.camera, P::Aperture, constant({aperture}));
    w.s.base(w.camera, P::FocusDistance, constant({30}));
    const Opened o = opened(w, 2);
    const auto d = described(o, 0);
    if (!d) return;
    ASSERT_EQ(d->scene3->cards.size(), 2u);
    const std::uint32_t lit = d->scene3->cards[1].entity;
    double lamps[2] = {};
    const PlanesReference settings = aperture > 0 ? PlanesReference{56, 32, 4, 96} : PlanesReference{56, 32, 24, 2};
    for (const bool on : {false, true}) {
      const auto picture = planes_reference(*d, [&](std::uint32_t entity, double x, double y) -> std::array<double, 4> {
        if (entity != lit) return {0.5, 0.25, 0.75, 1};
        return {1, 1, 1, on && std::hypot(x, y - 6) < 1 ? 1. : 0.};
      }, settings);
      if (!on)
        for (std::uint32_t row = 0; row < 32; ++row) {
          const auto& p = picture[row * 56 + 28];
          const double y = 4 - (row + 0.5) / 4;
          if (y < -0.5) EXPECT_NEAR(p[0], light_of(0.5), 1e-9) << row;
          if (y > 0.5) EXPECT_EQ(p[0], 0) << row;
        }
      for (const auto& p : picture) lamps[on] += p[1];
    }
    // A circle of the plan, whose picture is so large: its area over the third power of its distance, twice by the lens.
    double area = 0;
    for (int k = 0; k < 400; ++k)
      for (int j = 0; j < 400; ++j) {
        const double x = (k + 0.5) / 200 - 1, y = (j + 0.5) / 200 - 1;
        if (x * x + y * y < 1) area += 2.5e-5 / 4 * 20 * 20 * 1.5 / std::pow(10 + (6 + y + 3) / 2, 3);
      }
    EXPECT_NEAR((lamps[1] - lamps[0]) / 16, area, 0.04 * area) << aperture;
  }
}

/// A boy whose toes are drawn below the line where he stands: whole on his ground, sharp or soft, solid or half there; cut
/// by it where nobody said that he stands on it; and behind a wall.
TEST(PlanesReference, ARunnersToesAreNotCutByTheGroundUnderHim) {
  for (const double aperture : {0., 0.3})
    for (const double opacity : {1., 0.5})
      for (const bool stands : {true, false}) {
        Planes w;
        const auto floor = w.floor(10), boy = w.layer(12), wall = w.layer(8);
        if (stands) w.on(boy, floor, false);
        w.on_plane(wall, S::LayerPlane::InPlan);
        w.s.base(boy, P::LayerOpacity, constant({opacity}));
        w.s.base(w.camera, P::Aperture, constant({aperture}));
        w.s.base(w.camera, P::FocusDistance, constant({12}));
        for (const auto l : {floor, boy, wall}) w.square(l);
        const Opened o = opened(w, 2);
        const auto d = described(o, 0);
        if (!d) return;
        const std::uint32_t him = d->world.at(0).entity, ground = d->scene3->cards.at(0).entity;
        const auto picture = planes_reference(*d, [&](std::uint32_t entity, double x, double y) -> std::array<double, 4> {
          if (entity == ground) return {0, 1, 0, 1};
          if (entity == him) return {1, 0, 0, std::fabs(x) < 1.5 && y > -3.5 && y < 2 ? 1. : 0.};
          return {0, 0, 1, x > 0.75 ? 1. : 0.};
        }, {56, 32, 2, 32});
        const auto at = [&](double x, double y) { return picture[std::size_t((4 - y) * 4) * 56 + std::size_t((x + 7) * 4)]; };
        // He stands at y = -2.5; his toes reach down to -3.5.
        EXPECT_NEAR(at(0.1, -3)[0], stands ? opacity : 0, 1e-9) << aperture;
        EXPECT_NEAR(at(0.1, -3)[1], stands ? 1 - opacity : 1, 1e-9);
        EXPECT_NEAR(at(0.1, -1)[0], opacity, 1e-9);
        EXPECT_NEAR(at(0.1, -1)[1], 1 - opacity, 1e-9);
        EXPECT_NEAR(at(1.2, -1)[2], 1, 1e-9);
        EXPECT_NEAR(at(1.2, -1)[0], 0, 1e-9);
        EXPECT_NEAR(at(-4, -3)[1], 1, 1e-9);
      }
}

/// Whether a unit square's draw covers a point of the frame.
bool covers(const Draw2& d, Point at) {
  const Affine2& t = d.transform;
  const double x = at[0] - t[4], y = at[1] - t[5], area = double(t[0]) * t[3] - double(t[1]) * t[2];
  return std::fabs((t[3] * x - t[2] * y) / area) < 1 && std::fabs((t[0] * y - t[1] * x) / area) < 1;
}
/// The entity of the topmost draw there, 0 for none.
std::uint32_t topmost(const FrameDescription& flat, Point at) {
  EXPECT_TRUE(flat.world.empty() && flat.scene3 && !flat.scene3->shows() && flat.scene3->cards.empty());
  EXPECT_TRUE(validate_description(flat, 1).items().empty()) << messages(validate_description(flat, 1));
  for (const Draw2* c : flat.overlay.at(0)->draws | std::views::reverse)
    if (covers(*c, at)) return c->entity;
  return 0;
}
std::uint32_t found_at(const FrameDescription& d, Point at) {
  const auto standing = standing_at(d, at);
  return topmost(*laid_flat_at(d, at, standing ? topmost(*standing, at) : 0), at);
}
/// Every pixel's own by the reference's picture, in which each square has a colour of its own.
void expect_found(const FrameDescription& d) {
  std::map<std::uint32_t, std::vector<const Draw2*>> of;  // by the layer's entity
  for (const SeenLayer& l : d.world)
    if (!l.leans) of[l.entity].assign(l.content->draws.begin(), l.content->draws.end());
  for (const Card& c : d.scene3->cards)
    for (const Draw2& draw : c.content->draws) of[c.entity].push_back(&draw);
  const auto colour = [](std::uint32_t entity) { return 0.1 + entity / 64.; };
  const auto picture = planes_reference(d, [&](std::uint32_t entity, double x, double y) -> std::array<double, 4> {
    const auto& draws = of.at(entity);
    for (const Draw2* c : draws | std::views::reverse)
      if (covers(*c, {x, y})) return {colour(c->entity), 0, 0, 1};
    return {};
  }, {56, 32, 1, 2});
  int seen = 0;
  for (std::uint32_t row = 0; row < 32; ++row)
    for (std::uint32_t column = 0; column < 56; ++column) {
      const std::uint32_t got = found_at(d, {(column + 0.5 - 28) / 4, (16 - (row + 0.5)) / 4});
      ASSERT_NEAR(picture[row * 56 + column][0], got ? light_of(colour(got)) : 0, 1e-6) << row << " " << column << ": " << got;
      seen += got != 0;
    }
  EXPECT_GT(seen, 100);
}

/// Which draw is seen at a place, found of a flat picture for that place alone, is the one that the reference shows there.
TEST(ScenePlanes, AtOnePlaceTheyLieFlatAsTheyAreSeen) {
  std::mt19937 random(7);
  const auto some = [&](double lo, double hi) { return std::uniform_real_distribution(lo, hi)(random); };
  for (int round = 0; round < 24; ++round) {
    SCOPED_TRACE(round);
    Planes w;
    const auto drawn = [&](std::uint32_t l, double x, double y, double wide, double high) {
      const auto n = w.s.path(l, unit_square());
      styled(w.s, n, 0);
      w.s.base(n, P::Translation, constant({x, y, 0}));
      w.s.base(n, P::Scale, constant({wide, high, 1}));
      w.s.base(n, P::Angle, constant({some(-0.6, 0.6)}));
    };
    const auto road = w.floor(10, some(2, 3.5)), pavement = w.floor(some(8, 12), some(1.5, 3.5)), shadow = w.s.group(w.view);
    w.entry(shadow), w.s.base(shadow, P::WorldChoice, constant({1}));
    w.on_plane(shadow, S::LayerPlane::InPlan), w.on(shadow, road, true);
    for (const auto l : {road, pavement}) drawn(l, some(-3, 3), some(0, 9), some(2, 8), some(3, 9));
    for (int k = 0; k < 3; ++k) drawn(shadow, some(-4, 4), some(-2, 9), some(0.5, 2), some(0.5, 2));
    const auto wall = w.layer(some(9, 16));
    w.on_plane(wall, S::LayerPlane::InPlan, 0, {some(-3, 3), 0}), w.s.base(wall, P::PlaneTurn, turn(1, some(-1.3, 1.3)));
    for (int k = 0; k < 2; ++k) drawn(wall, some(-3, 3), some(-2, 3), some(0.5, 2), some(0.5, 2));
    for (int k = 0; k < 4; ++k) {
      const auto boy = w.layer(some(7, 25));
      if (k < 3) w.on(boy, k == 1 ? pavement : road, false);
      drawn(boy, some(-5, 5), some(-3, 0), some(0.4, 1.5), some(1, 3));
    }
    w.s.tween(w.camera, P::Translation, w.span(0, 10), constant({0, 0, 20}), constant({some(-3, 3), some(-0.2, 1), some(12, 20)}));
    const Opened o = opened(w, 12);
    const auto d = described(o, 10);
    if (!d) return;
    expect_found(*d);
  }
}

/// His toes, drawn below the line where he stands, are his; not where nobody said that he stands there, nor where he only
/// adds light.
TEST(ScenePlanes, AtOnePlaceTheGroundUnderAFigureIsAway) {
  for (const int how : {0, 1, 2}) {
    Planes w;
    const auto floor = w.floor(10), boy = w.layer(12);
    if (how != 1) w.on(boy, floor, false);
    if (how == 2) w.node(boy).blend = S::BlendMode::Plus;
    const auto road = w.square(floor, 0, 6), him = w.square(boy, 0, 3.5);
    const Opened o = opened(w, 2);
    const auto d = described(o, 0);
    if (!d) return;
    const std::uint32_t of_road = o.scene->evaluator().entity(road), of_him = o.scene->evaluator().entity(him);
    EXPECT_EQ(found_at(*d, {0, -3}), how ? of_road : of_him) << how;
    EXPECT_EQ(found_at(*d, {0, -1}), of_him) << how;
    EXPECT_EQ(found_at(*d, {-5, -3}), of_road) << how;
    // Only where the ground passes before him is he asked for alone.
    EXPECT_EQ(standing_at(*d, {0, -3}) != nullptr, how != 1) << how;
    EXPECT_EQ(standing_at(*d, {0, -1}), nullptr) << how;
  }
}

/// So is what leans and faces the camera; what fades before the lens is there until nothing is left of it; and a drawing's
/// strokes and groups go with it.
TEST(ScenePlanes, AtOnePlaceWhatLeansAndWhatIsNearLieFlatToo) {
  Planes w;
  const auto floor = w.floor(12), sign = w.layer(10), post = w.layer(14);
  w.on_plane(sign, S::LayerPlane::InPlan, 0, {0, 1});
  w.s.base(sign, P::PlaneTurn, turn(1, 0.9));
  w.square(floor, 0, 6), w.square(sign, 0, 2), w.square(post);
  const auto faded = w.s.group(floor);
  w.square(faded, 0.3, 0.5);
  w.node(faded).isolate = true, w.s.base(faded, P::Opacity, constant({0.5}));
  w.entry(sign, S::Stands::World, w.span(4, 4), true).anchor = std::make_unique<S::Vec2>(1, 1);
  w.choose(sign, 4, 2);
  w.s.tween(w.camera, P::Translation, w.span(0, 10), constant({0, 0, 20}), constant({2, 0.5, 12}));
  const Opened o = opened(w, 12);
  for (const std::int64_t f : {0, 9}) {
    const auto d = described(o, f);
    if (!d) return;
    EXPECT_EQ(std::ranges::any_of(d->world, [](const SeenLayer& l) { return l.leans; }), f == 9);
    const Card& ground = *std::ranges::max_element(d->scene3->cards, {}, [&](const Card& c) { return c.content->draws.size(); });
    ASSERT_GE(ground.content->draws.size(), 2u);
    for (const Point place : {Point{1, 1}, {-2, 4}, {0.5, 9}}) {
      const Seen at = seen(*d, ground, place);
      const auto flat = laid_flat_at(*d, at.at);
      EXPECT_EQ(flat->overlay[0]->groups.size(), 1u);
      // Its stroke, which lies on its fill.
      const auto draws = flat->overlay[0]->draws | std::views::reverse;
      const auto draw = std::ranges::find_if(draws, [&](const Draw2* c) { return c->entity == ground.content->draws.back().entity; });
      ASSERT_NE(draw, draws.end());
      // The largest that a small way over the drawing is seen, by going all round.
      double most = 0;
      for (int k = 0; k < 720; ++k) {
        const double a = k * std::numbers::pi / 720, by = 1e-2;
        const Seen one = seen(*d, ground, {place[0] + by * std::cos(a), place[1] + by * std::sin(a)}), other = seen(*d, ground, {place[0] - by * std::cos(a), place[1] - by * std::sin(a)});
        most = std::max(most, std::hypot(one.at[0] - other.at[0], one.at[1] - other.at[1]) / (2 * by));
      }
      const Affine2 &t = (*draw)->transform, &own = ground.content->draws.back().transform;
      EXPECT_NEAR(t[0], own[0] * most, 1e-3 * most);
      EXPECT_NEAR(t[3], own[3] * most, 1e-3 * most);
      EXPECT_NEAR(t[4], at.at[0] + most * (own[4] - place[0]), 1e-3 * (1 + most));
      EXPECT_NEAR(t[5], at.at[1] + most * (own[5] - place[1]), 1e-3 * (1 + most));
      ASSERT_TRUE((*draw)->stroke);
      EXPECT_NEAR((*draw)->stroke->width, 0.3 * most, 1e-3 * most);
    }
  }
}

}  // namespace
}  // namespace palladion::scene::test
