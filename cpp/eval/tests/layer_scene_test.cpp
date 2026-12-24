// Layers that stand before the camera in ways of their own (package.fbs Node.world), in a scene: what an expression may
// read of them, and what a package or a frame with them is refused for.
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "palladion/eval/reads.h"
#include "palladion/eval/validate.h"
#include "scene_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using C = S::ReadChannel;
constexpr double kNan = std::numeric_limits<double>::quiet_NaN();

E read(Package& s, std::uint32_t node, C channel, std::uint32_t component, std::uint32_t frame = kWorldFrame, bool captured = false) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node, r->channel = channel, r->component = component, r->frame = frame, r->captured = captured;
  s.pkg->composition->reads.push_back(std::move(r));
  return s.b.read(std::uint32_t(s.pkg->composition->reads.size() - 1));
}

/// A camera 20 ahead of the origin's plane, on which a unit is one of the frame; a view group; 20 frames.
struct World {
  Package s;
  std::uint32_t camera, view, whole;
  std::vector<std::uint32_t> roots;
  World() {
    camera = s.camera();
    s.base(camera, P::VerticalFov, constant({2 * std::atan(4.0 / 20)}));
    s.base(camera, P::Translation, constant({0, 0, 20}));
    view = s.group();
    s.pkg->composition->view_group = view;
    whole = s.frames(20);
    roots = {whole};
  }
  std::uint32_t after(std::int64_t from, std::int64_t length) {
    const auto i = length ? s.frames(length) : s.elastic(0);
    roots.push_back(from ? s.seq({s.frames(from), i}) : i);
    return i;
  }
  S::WorldLayerT& entry(std::uint32_t i, S::Stands stands = S::Stands::World, std::optional<S::TimeAnchor> at = {}, bool as_seen = false) {
    auto e = std::make_unique<S::WorldLayerT>();
    e->stands = stands, e->as_seen = as_seen;
    e->laid_out_at = std::make_unique<S::TimeAnchor>(at.value_or(scene_start()));
    auto& world = s.pkg->composition->nodes[i]->world;
    world.push_back(std::move(e));
    return *world.back();
  }
  std::uint32_t layer(double distance, std::uint32_t parent) {
    const auto g = s.group(parent);
    entry(g);
    s.base(g, P::WorldChoice, constant({1}));
    s.base(g, P::Distance, constant({distance}));
    return g;
  }
  std::uint32_t layer(double distance) { return layer(distance, view); }
  std::uint32_t at(std::uint32_t parent, std::array<double, 3> place) {
    const auto g = s.group(parent);
    s.base(g, P::Translation, constant({place[0], place[1], place[2]}));
    return g;
  }
  /// A node that holds the read's first three components as its Translation.
  std::uint32_t holder(std::uint32_t node, C channel, std::uint32_t frame = kWorldFrame, std::array<std::uint32_t, 3> of = {0, 1, 2}) {
    const auto h = s.group();
    std::vector<std::uint32_t> out;
    for (const std::uint32_t k : of) out.push_back(read(s, node, channel, k, frame).id);
    s.base(h, P::Translation, expr(out));
    return h;
  }
  std::unique_ptr<Built> built() {
    s.t().root = s.par(roots);
    return build(s);
  }
  std::string refused() {
    s.t().root = s.par(roots);
    ir::Diagnostics d;
    const auto file = ir::build_package(s.wire(), d);
    if (file) {  // what only the evaluated scene says is said as it is opened
      const auto c = ir::parse_container(file->file, ir::Verify::Full, d);
      EXPECT_TRUE(c && !SceneEvaluator::create(*c, d));
    }
    return messages(d);
  }
};

struct Shown {
  std::unique_ptr<Built> built;
  std::optional<SceneEvaluator> e;
  explicit Shown(World& w) : built(w.built()) {
    ir::Diagnostics d;
    if (built) e = SceneEvaluator::create(*built->container, d);
    EXPECT_TRUE(e) << messages(d);
  }
  std::array<double, 3> place(std::uint32_t node, double frame = 0) const {
    if (!e) return {kNan, kNan, kNan};
    const auto sc = e->evaluate(std::int64_t(frame * double(e->grid().frame_start(1))));
    const auto& v = sc.nodes[node][P::Translation];
    return {v[0], v[1], v[2]};
  }
};
void near(const std::array<double, 3>& got, const std::array<double, 3>& want, const std::string& what = "") {
  for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(got[k], want[k], 1e-9) << what << " " << k;
}

// ---- Seen -------------------------------------------------------------------------------------------------------------

TEST(SeenRead, IsWhereTheLayerThatHoldsTheNodeIsSeen) {
  World w;
  const auto l = w.layer(10), inside = w.at(l, {3, 0, 0}), flat = w.at(w.view, {1, 1, 0});
  w.s.tween(w.camera, P::Translation, w.whole, constant({0, 0, 20}), constant({2, 0, 15}));
  w.s.tween(w.view, P::Translation, w.whole, constant({0, 0, 0}), constant({0, 1, 0}));
  const auto a = w.holder(l, C::Seen, kWorldFrame, {0, 4, 6}), b = w.holder(inside, C::Seen, kWorldFrame, {0, 4, 6}),
             c = w.holder(flat, C::Seen, kWorldFrame, {0, 5, 6});
  const Shown s(w);
  near(s.place(a, 0), {1, 0, 10});
  // Halfway: 2.5 nearer, 1 to the side; the frame's own move is one across the picture and not in x.
  near(s.place(a, 10), {10 / 7.5, -20 / 7.5, 7.5});
  near(s.place(b, 10), {10 / 7.5, -20 / 7.5, 7.5}, "the map is the layer's, whoever in it is asked of");
  near(s.place(c, 10), {1, 0.5, 20}, "plain flat");
}

TEST(SeenRead, AFocusOnALayerFollowsItsDepth) {
  World w;
  const auto l = w.layer(10);
  w.s.base(w.camera, P::FocusDistance, expr({read(w.s, l, C::Seen, 6).id}));
  w.s.tween(w.camera, P::Translation, w.whole, constant({0, 0, 20}), constant({0, 0, 15}));
  const Shown s(w);
  ASSERT_TRUE(s.e);
  EXPECT_NEAR(s.e->evaluate(s.e->grid().frame_start(10)).nodes[w.camera][P::FocusDistance][0], 7.5, 1e-12);
}

TEST(SeenRead, WhatItFollowsMayNotFollowIt) {
  for (const P by : {P::Translation, P::VerticalFov, P::LensShift}) {
    World w;
    const auto l = w.layer(10);
    std::vector<std::uint32_t> out(by == P::Translation ? 3 : by == P::LensShift ? 2 : 1, read(w.s, l, C::Seen, 6).id);
    auto& props = w.s.pkg->composition->nodes[w.camera]->properties;
    std::erase_if(props, [&](const auto& p) { return p->id == by; });
    w.s.base(w.camera, by, expr(out));
    EXPECT_NE(w.refused().find("EXPR_READ_CYCLE"), std::string::npos) << S::EnumNamePropertyId(by);
  }
  World w;  // its own Distance too
  const auto l = w.s.group(w.view);
  w.entry(l);
  w.s.base(l, P::WorldChoice, constant({1}));
  w.s.base(l, P::Distance, expr({read(w.s, l, C::Seen, 6).id}));
  EXPECT_NE(w.refused().find("EXPR_READ_CYCLE"), std::string::npos);
}

// ---- PlaceIn ----------------------------------------------------------------------------------------------------------

TEST(PlaceInRead, OfTwoThatLieFlatIsTheLayoutsOwn) {
  World w;
  Package& s = w.s;
  const auto arm = w.at(w.view, {4, 1, 0});
  s.base(arm, P::Scale, constant({2, 2, 1}));
  const auto part = w.at(arm, {1, 0, 7});  // at (6, 1), half a unit to one of its own; how high it lies counts for nothing
  const auto up = w.at(w.view, {0, 0, 1});
  s.base(up, P::Scale, constant({3, 3, 1}));
  const auto lamp = w.at(up, {1, 0, 2});  // at (3, 0), 1 + 3 * 2 before the layout
  s.tween(w.view, P::Translation, w.whole, constant({0, 0, 0}), constant({5, 5, 0}));
  const auto a = w.holder(lamp, C::PlaceIn, part);
  const Shown shown(w);
  for (const int f : {0, 10}) near(shown.place(a, f), {-1.5, -0.5, 3.5}, "no camera is in it");
}

TEST(PlaceInRead, TurnsAndUnevenSizesAreUndone) {
  World w;
  const auto part = w.at(w.view, {1, 0, 0}), lamp = w.at(w.view, {1, 2, 3});
  w.s.base(part, P::Angle, constant({std::numbers::pi / 2}));
  w.s.base(part, P::Scale, constant({1, 4, 1}));
  const auto a = w.holder(lamp, C::PlaceIn, part);
  near(Shown(w).place(a), {2, 0, 1.5});
}

TEST(PlaceInRead, OfTwoInTheWorldGoesByTheirPlanesAndByNoCamera) {
  World w;
  const auto near_one = w.layer(10), far = w.layer(25);
  const auto lamp = w.at(near_one, {4, 0, 1}), part = w.at(far, {1, 0, 0});
  w.s.tween(w.camera, P::Translation, w.whole, constant({0, 0, 20}), constant({2, 3, 15}));
  w.s.tween(w.camera, P::Angle, w.whole, constant({0}), constant({1}));
  const auto to = w.holder(lamp, C::PlaceIn, part), back = w.holder(part, C::PlaceIn, lamp), own = w.holder(lamp, C::PlaceIn, near_one);
  const Shown s(w);
  // A unit of a layout is half a metre on a plane 10 away and 1.25 on one 25 away.
  const std::array<double, 3> want{(4 * 0.5 - 1.25) / 1.25, 0, (15 + 0.5) / 1.25};
  for (const int f : {0, 10}) {
    near(s.place(to, f), want);
    near(s.place(back, f), {(1.25 - 2) / 0.5, 0, -15 / 0.5}, "of the other way round");
    near(s.place(own, f), {4, 0, 1}, "in one layer");
  }
  const auto a = s.place(to, 0), b = s.place(to, 13);
  EXPECT_EQ(a, b) << "to the bit, so that a picture lit by it is kept";
}

TEST(PlaceInRead, FollowsTheDistancesAndTheLayouts) {
  World w;
  const auto a = w.s.group(w.view), b = w.layer(20);
  w.s.tween(w.camera, P::Translation, w.whole, constant({0, 0, 20}), constant({4, 0, 20}));
  w.entry(a, S::Stands::World, start(w.after(10, 2)));  // laid out where the camera has come 2 to the side
  w.s.base(a, P::WorldChoice, constant({1}));
  w.s.tween(a, P::Distance, w.after(0, 10), constant({20}), constant({10}));
  const auto h = w.holder(a, C::PlaceIn, b);
  const Shown s(w);
  near(s.place(h, 10), {2, 0, 10});
  near(s.place(h, 5), {2, 0, 5}, "it keeps its true size and its place across");
}

TEST(PlaceInRead, OfWhatDoesNotStandAlikeIsRefusedByName) {
  {
    World w;  // never alike
    const auto l = w.layer(10), out = w.s.group();
    w.holder(l, C::PlaceIn, out);
    EXPECT_NE(w.refused().find("never stand alike"), std::string::npos);
  }
  {
    World w;  // a 3D node
    const auto l = w.layer(10);
    w.holder(w.camera, C::PlaceIn, l);
    EXPECT_NE(w.refused().find("not drawn in 2D"), std::string::npos);
  }
  {
    World w;  // no part
    w.holder(w.view, C::PlaceIn);
    EXPECT_NE(w.refused().find("names no part"), std::string::npos);
  }
  World w;  // one passes into the world and the other stays: named in the frames that use it
  const auto a = w.s.group(w.view), b = w.layer(10), h = w.s.group();
  w.s.base(a, P::Distance, constant({10}));
  w.entry(a);
  w.s.tween(a, P::WorldChoice, w.after(8, 0), constant({0}), constant({1}));
  S::ClipContentUnion u;
  S::ExprClipT c;
  c.value = std::make_unique<S::ExprRefT>();
  c.value->outputs = {read(w.s, a, C::PlaceIn, 0, b).id};
  u.Set(std::move(c));
  w.s.clip(h, P::Angle, w.after(4, 10), std::move(u));
  const Shown s(w);
  ASSERT_TRUE(s.e);
  const auto shown = [&](std::int64_t f) {
    ir::Diagnostics d;
    return s.e->snapshot(f, {}, d) ? "" : messages(d);
  };
  EXPECT_EQ(shown(3), "") << "not used yet";
  EXPECT_NE(shown(5).find("one is flat and the other in the world"), std::string::npos) << "\"" << shown(5) << "\"";
  EXPECT_EQ(shown(9), "");
}

TEST(PlaceInRead, APartWithoutASizeHasNoPlaceForAnything) {
  World w;
  const auto part = w.at(w.view, {1, 0, 0}), lamp = w.at(w.view, {1, 2, 3});
  w.s.base(part, P::Scale, constant({0, 1, 1}));
  const auto h = w.holder(lamp, C::PlaceIn, part);
  EXPECT_TRUE(std::isnan(Shown(w).place(h)[0]));
}

TEST(PlaceInRead, IsNoPartOfWhatItFollows) {
  World w;
  const auto a = w.layer(10), b = w.layer(20), inside = w.at(a, {1, 0, 0});
  w.s.pkg->composition->nodes[inside]->properties.clear();
  w.s.base(inside, P::Translation, expr({read(w.s, inside, C::PlaceIn, 0, b).id, w.s.b.constant(0).id, w.s.b.constant(0).id}));
  EXPECT_NE(w.refused().find("EXPR_READ_CYCLE"), std::string::npos);
}

TEST(PlaceInRead, ACaptureTakesItAtItsClipsStart) {
  World w;
  const auto a = w.layer(20), b = w.layer(20), h = w.s.group();
  w.s.tween(a, P::Translation, w.whole, constant({0, 0, 0}), constant({10, 0, 0}));
  S::ClipContentUnion u;
  S::ProgressClipT p;
  p.value = std::make_unique<S::ExprRefT>();
  p.value->outputs = {read(w.s, a, C::PlaceIn, 0, b, true).id};
  u.Set(std::move(p));
  w.s.clip(h, P::Angle, w.after(6, 10), std::move(u));
  const Shown s(w);
  ASSERT_TRUE(s.e);
  EXPECT_NEAR(s.e->evaluate(s.e->grid().frame_start(12)).nodes[h][P::Angle][0], 3, 1e-9);
}

// ---- layouts ------------------------------------------------------------------------------------------------------------

TEST(LayerLayout, IsMadeOnceForTheMomentItNames) {
  World w;
  const auto l = w.s.group(w.view);
  w.s.tween(w.camera, P::Translation, w.whole, constant({0, 0, 20}), constant({4, 0, 20}));
  w.entry(l, S::Stands::World, start(w.after(10, 1)));
  w.s.base(l, P::WorldChoice, constant({1}));
  w.s.base(l, P::Distance, constant({10}));
  const auto h = w.holder(l, C::Seen, kWorldFrame, {4, 5, 6});
  const Shown s(w);
  near(s.place(h, 10), {0, 0, 10}, "at its moment it lies as laid out");
  near(s.place(h, 0), {4, 0, 10}, "and before it, where that has it");
  near(s.place(h, 15), {-2, 0, 10});
}

TEST(LayerLayout, AsSeenNeedsTheEntryBeforeItOnTheFrameBefore) {
  World w;
  const auto l = w.layer(10);
  w.entry(l, S::Stands::Fixed, start(w.after(10, 1)), true);
  w.s.pkg->composition->nodes[l]->properties.clear();
  w.s.base(l, P::Distance, constant({10}));
  w.s.tween(l, P::WorldChoice, w.after(10, 0), constant({0}), constant({2}));
  EXPECT_NE(w.refused().find("begins as the one before it is seen"), std::string::npos);
}

TEST(LayerLayout, AnUnevenFrameShowsNoLayer) {
  World w;
  w.layer(10);
  w.s.base(w.view, P::Scale, constant({1, 2, 1}));
  EXPECT_NE(w.refused().find("uneven"), std::string::npos);
}

TEST(Lens, AnOrthographicCameraHasNoneToOpen) {
  const auto parallel = [](World& w) { w.s.pkg->composition->nodes[w.camera]->kind.AsCamera()->projection = S::Projection::Orthographic; };
  World shut, stated, moved;
  for (World* w : {&shut, &stated, &moved}) parallel(*w);
  shut.s.base(shut.camera, P::Aperture, constant({0}));
  EXPECT_TRUE(shut.built());
  stated.s.base(stated.camera, P::Aperture, constant({0.1}));
  EXPECT_NE(stated.refused().find("is orthographic and has an aperture of 0.1"), std::string::npos);
  moved.s.tween(moved.camera, P::Aperture, moved.whole, constant({0}), constant({0.1}));
  EXPECT_NE(moved.refused().find("is orthographic and has its aperture animated"), std::string::npos);
}

}  // namespace
}  // namespace palladion::eval::test
