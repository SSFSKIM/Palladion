// Layers that stand before the camera in ways of their own (package.fbs Node.world), in a scene: what an expression may
// read of them, and what a package or a frame with them is refused for.
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

#include "../src/frame_layers.h"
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

E s_read(Package& s, std::uint32_t node, P property) {
  auto r = std::make_unique<S::ReadT>();
  r->node = node, r->channel = C::Property, r->property = property;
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

/// The camera and the view group move over all 20 frames.
void move_the_camera(World& w) {
  w.s.tween(w.camera, P::Translation, w.whole, constant({0, 0, 20}), constant({2, 3, 15}));
  w.s.tween(w.camera, P::Angle, w.whole, constant({0}), constant({1}));
  w.s.tween(w.view, P::Translation, w.whole, constant({0, 0, 0}), constant({3, 1, 0}));
}

TEST(PlaceInRead, OfOneInTheWorldAndOneThatIsFlatIsTheLayoutsOwn) {
  World w;
  const auto l = w.layer(10), flat = w.at(w.view, {4, 1, 2}), part = w.at(l, {1, 0, 5});
  w.s.base(part, P::Scale, constant({2, 2, 1}));
  move_the_camera(w);
  const auto to = w.holder(flat, C::PlaceIn, part), back = w.holder(part, C::PlaceIn, flat);
  const Shown s(w);
  for (const int f : {0, 13}) {
    near(s.place(to, f), {1.5, 0.5, 1}, "a flat lamp; the part's Distance counts for nothing");
    near(s.place(back, f), {-3, -1, 5}, "a lamp in the world");
  }
  EXPECT_EQ(s.place(to, 0), s.place(to, 13)) << "to the bit, so that a picture lit by it is kept";
  EXPECT_EQ(s.place(back, 0), s.place(back, 13));
}

TEST(PlaceInRead, OfWhatIsFixedAndWhatIsNotGoesByTheirOwnCoordinates) {
  World w;
  const auto fixed = w.s.group(), flat = w.at(w.view, {1, 1, 0}), in_world = w.at(w.layer(40), {2, 0, 0});
  w.s.base(fixed, P::Translation, constant({0, 3, 1}));
  move_the_camera(w);
  const auto a = w.holder(fixed, C::PlaceIn, flat), b = w.holder(flat, C::PlaceIn, fixed), c = w.holder(fixed, C::PlaceIn, in_world);
  const Shown s(w);
  for (const int f : {0, 13}) {
    near(s.place(a, f), {-1, 2, 1});
    near(s.place(b, f), {1, -2, 0});
    near(s.place(c, f), {-2, 3, 1});
  }
}

/// A path under `parent` that a form paints, its one light from `lamp`.
std::uint32_t lit(World& w, std::uint32_t parent, std::uint32_t lamp) {
  using V = S::PathVerb;
  Package& s = w.s;
  const auto n = s.path(parent, path_data({V::MoveTo, V::LineTo, V::LineTo, V::Close}, {0, 0, 1, 0, 0, 1}));
  const E zero = s.b.constant(0), one = s.b.constant(1);
  const auto paint = s.form_paint(s.form({zero.id, zero.id, zero.id, one.id}, {S::FormPieceT{}}), {1, 0, 0});
  s.base(s.form_light(paint, lamp, s.stop_list({{0, {1, 1, 1}}, {1, {0, 0, 0}}})), P::LightShadowed, constant({1}));
  s.base(n, P::FillOpacity, constant({1}));
  s.paint_with(n, true, paint);
  return n;
}

TEST(PlaceInRead, IsWhereALampStandsForAFormInAnotherLayer) {
  World w;
  Package& s = w.s;
  // One layer laid down before a camera at rest, one after it has turned about the vertical and moved.
  const auto a = w.layer(10), b = s.group(w.view);
  w.entry(b, S::Stands::World, start(w.after(10, 1)));
  s.base(b, P::WorldChoice, constant({1}));
  s.base(b, P::Distance, constant({25}));
  s.tween(w.camera, P::Translation, w.whole, constant({0, 0, 20}), constant({6, 1, 18}));
  s.base(w.camera, P::Rotation, constant({0, std::sin(0.3), 0, std::cos(0.3)}));
  const auto held = w.at(a, {4, 0, 1});
  s.base(held, P::Scale, constant({3, 3, 1}));
  const auto lamp = s.form_lamp({1, 0.5, 2}, held), sun = s.form_lamp({3, 0, 4}, held, S::FormLampKind::Far), on_view = s.form_lamp({2, 1, 3}, w.view);
  s.base(lamp, P::LampReach, constant({2}));
  const auto part = w.at(b, {1, 0, 0});
  const auto by_lamp = lit(w, part, lamp), by_sun = lit(w, part, sun), by_flat = lit(w, part, on_view), beside = lit(w, held, sun);
  // A definition is no node that a read may ask of, so groups stand where the lamps do.
  const auto place = w.holder(w.at(held, {1, 0.5, 2}), C::PlaceIn, part), flat_place = w.holder(w.at(w.view, {2, 1, 3}), C::PlaceIn, part);
  // Two points of the space that the sun lies in: its direction, there.
  const auto from = w.at(held, {0, 0, 0}), to = w.at(held, {3, 0, 4});
  const auto at_from = w.holder(from, C::PlaceIn, part), at_to = w.holder(to, C::PlaceIn, part);
  // What shades a form lies as a lamp does: its origin, and a point one along its y.
  const auto cast = w.at(held, {1, 0.5, 2});
  const auto unit = s.form({s.b.constant(0).id, s.b.constant(0).id, s.b.constant(0).id, s.b.constant(1).id}, {S::FormPieceT{}});
  for (const auto to : {by_lamp, beside}) s.cast(s.pkg->composition->nodes[to]->kind.AsPath2D()->fill_paint->node, cast, unit);
  const auto along = w.holder(w.at(held, {1, 1.5, 2}), C::PlaceIn, part);
  const Shown shown(w);
  ASSERT_TRUE(shown.e);
  for (const int f : {0, 13}) {
    const auto sc = shown.e->evaluate(shown.e->grid().frame_start(f));
    const auto light = [&](std::uint32_t n) { return sc.nodes[n].paints->fill->form->lights.at(0); };
    near(light(by_lamp).lamp, shown.place(place, f), "near");
    EXPECT_NEAR(light(by_lamp).reach, 2 * 3 * 0.5 / 1.25, 1e-9);
    near(light(by_flat).lamp, shown.place(flat_place, f), "a flat one");
    const auto p = shown.place(at_from, f), q = shown.place(at_to, f);
    // A direction of 3 across and 4 up. Its z is in units of the node that it is under, of which `held` has 3.
    std::array<double, 3> d{q[0] - p[0], q[1] - p[1], q[2] - p[2]};
    const double x = std::hypot(d[0], d[1], d[2]);
    const auto far = light(by_sun).lamp;
    EXPECT_NEAR(std::hypot(far[0], far[1], far[2]), 5, 1e-9);
    for (double& v : d) v *= 5 / x;
    near(far, d, "far");
    near(light(beside).lamp, {3, 0, 4}, "in the same layer");
    const auto cast_on = [&](std::uint32_t n) { return sc.nodes[n].paints->fill->form->casters.at(0); };
    const auto shades = cast_on(by_lamp), here = cast_on(beside);
    const auto o = shown.place(place, f), y = shown.place(along, f);
    near({shades.place[4], shades.place[5], shades.rise}, o, "what shades it");
    EXPECT_NEAR(shades.place[2], y[0] - o[0], 1e-9);
    EXPECT_NEAR(shades.place[3], y[1] - o[1], 1e-9);
    near({here.place[4], here.place[5], here.rise}, {1, 0.5, 2}, "in the same layer");
  }
}

TEST(PlaceInRead, KeepsItsValueAsOneOfTheTwoPassesIntoTheWorld) {
  World w;
  const auto l = w.s.group(w.view), lamp = w.at(l, {4, 1, 2}), part = w.at(w.view, {1, 0, 0});
  w.s.base(l, P::Distance, constant({10}));
  w.entry(l, S::Stands::World, start(w.after(8, 1)));
  w.s.tween(l, P::WorldChoice, w.after(8, 0), constant({0}), constant({1}));
  move_the_camera(w);
  const auto h = w.holder(lamp, C::PlaceIn, part);
  const Shown s(w);
  for (const int f : {0, 7, 8, 15}) near(s.place(h, f), {3, 1, 2}, std::to_string(f));
}

TEST(PlaceInRead, OfALayerWhoseChoiceNamesNoEntryIsAsOfAFlatOne) {
  World w;  // a hidden lamp's; a layer that is shown is refused for it
  const auto l = w.s.group(w.view), lamp = w.at(l, {4, 1, 2}), part = w.at(w.view, {1, 0, 0});
  w.entry(l);
  w.s.base(l, P::Distance, constant({10}));
  w.s.base(l, P::Visible, constant({0}));
  w.s.tween(l, P::WorldChoice, w.whole, constant({0}), constant({1}));
  const auto h = w.holder(lamp, C::PlaceIn, part);
  near(Shown(w).place(h, 5), {3, 1, 2});
}

TEST(PlaceInRead, IsOfTwoThatAreDrawnIn2D) {
  {
    World w;  // a 3D node
    const auto l = w.layer(10);
    w.holder(w.camera, C::PlaceIn, l);
    EXPECT_NE(w.refused().find("not drawn in 2D"), std::string::npos);
  }
  World w;  // no part
  w.holder(w.view, C::PlaceIn);
  EXPECT_NE(w.refused().find("names no part"), std::string::npos);
}

TEST(PlaceInRead, APartWithoutASizeHasNoPlaceForAnything) {
  World w;
  const auto part = w.at(w.view, {1, 0, 0}), lamp = w.at(w.view, {1, 2, 3});
  w.s.base(part, P::Scale, constant({0, 1, 1}));
  const auto h = w.holder(lamp, C::PlaceIn, part);
  EXPECT_TRUE(std::isnan(Shown(w).place(h)[0]));
}

TEST(PlaceInRead, ACurveMayFollowItWhileTheCameraFollowsAnother) {
  // The layout needs the camera, which needs the box of a curve that is cut for a run of frames; the other curve needs the
  // layout, and would ask for it at the ends of a run of its own.
  World w;
  const auto near_one = w.layer(10), far = w.layer(25);
  const auto lamp = w.at(near_one, {4, 0, 1}), part = w.at(far, {1, 0, 0}), moves = w.s.group();
  w.s.tween(moves, P::Translation, w.whole, constant({0, 0, 0}), constant({2, 0, 0}));
  w.s.tween(near_one, P::Distance, w.whole, constant({10}), constant({12}));
  const E t = w.s.b.param(0), zero = w.s.b.constant(0);
  const auto followed = w.s.curve(0, t, sin(3.0 * t + s_read(w.s, moves, P::Translation)), 0, 2);
  const auto lit = w.s.curve(0, t, sin(3.0 * t + read(w.s, lamp, C::PlaceIn, 0, part)), 0, 2);
  std::erase_if(w.s.pkg->composition->nodes[w.camera]->properties, [](const auto& p) { return p->id == P::Translation; });
  w.s.base(w.camera, P::Translation, expr({read(w.s, followed, C::PointsBox, 4).id, zero.id, w.s.b.constant(20).id}));
  const Shown s(w);
  ASSERT_TRUE(s.e);
  for (int f = 0; f < 20; ++f) EXPECT_TRUE(s.e->evaluate(s.e->grid().frame_start(f)).nodes[lit].geometry.path) << f;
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

// ---- with steps ---------------------------------------------------------------------------------------------------------

/// The camera goes 0.1 to the side at each frame.
void step_camera(World& w) {
  const auto p = [&](std::uint32_t k) { return w.s.b.param(k); };
  w.s.step(w.camera, P::Translation, w.whole, {(p(1) + w.s.b.constant(0.1)).id, p(2).id, p(3).id}, 1);
}

TEST(LayersAndSteps, ALayerIsLaidOutInTheMiddleOfTheCamerasSteps) {
  World w;
  const auto l = w.s.group(w.view);
  w.entry(l, S::Stands::World, start(w.after(10, 1)));
  w.s.base(l, P::WorldChoice, constant({1}));
  w.s.base(l, P::Distance, constant({10}));
  step_camera(w);
  const auto h = w.holder(l, C::Seen, kWorldFrame, {4, 5, 6});
  const Shown s(w);
  near(s.place(h, 10), {0, 0, 10});
  near(s.place(h, 15), {-1, 0, 10}, "half a unit to the side, twice as near as the frame");
}

TEST(LayersAndSteps, AStepMayAskForALaterEntryOnceItIsInForce) {
  for (const std::int64_t from : {10, 5}) {  // the second entry's moment is 10
    World w;
    const auto l = w.layer(10);
    w.entry(l, S::Stands::World, start(w.after(10, 1)));
    w.s.pkg->composition->nodes[l]->properties.clear();
    w.s.base(l, P::Distance, constant({10}));
    w.s.base(l, P::WorldChoice, constant({1}));
    w.s.tween(l, P::WorldChoice, w.after(from, 0), constant({1}), constant({2}));
    step_camera(w);
    const auto h = w.s.group();
    w.s.step(h, P::Translation, w.whole, {read(w.s, l, C::Seen, 4).id, w.s.b.param(2).id, w.s.b.param(3).id}, 2);
    if (from < 10) {
      EXPECT_NE(w.refused().find("a step cannot know what the steps make later"), std::string::npos);
      continue;
    }
    const Shown s(w);
    near(s.place(h, 5), {-1, 0, 0}, "by the first, laid out for the camera at 0");
    near(s.place(h, 15), {-1, 0, 0}, "by the second, laid out for the camera at 1");
  }
}

TEST(LayersAndSteps, APlaceReachesTheCameraItsLayoutsAreMadeFor) {
  World w;
  const auto a = w.layer(10), b = w.layer(20), part = w.at(b, {0, 0, 0});
  w.s.base(part, P::Angle, expr({read(w.s, a, C::PlaceIn, 0, b).id}));
  w.s.t().root = w.s.par(w.roots);
  ir::Diagnostics d;
  const auto file = ir::build_package(w.s.wire(), d);
  ASSERT_TRUE(file) << messages(d);
  const auto c = ir::parse_container(file->file, ir::Verify::Full, d);
  ASSERT_TRUE(c);
  const auto reach = NodeReach::of(*c->package(), d);
  ASSERT_TRUE(reach);
  const auto reached = reach->reached(part, d);
  ASSERT_TRUE(reached);
  for (const std::uint32_t n : {w.camera, w.view, a}) EXPECT_TRUE(std::binary_search(reached->begin(), reached->end(), n)) << n;
}

// ---- what a frame uses --------------------------------------------------------------------------------------------------

std::string refusal(const Shown& s, std::int64_t frame) {
  ir::Diagnostics d;
  if (!s.e) return "no scene";
  return s.e->snapshot(frame, {}, d) ? "" : messages(d);
}
/// The value of `out` from the start of `iv` on, all the while.
void progress(World& w, std::uint32_t node, P property, std::uint32_t iv, E out) {
  S::ClipContentUnion u;
  S::ProgressClipT p;
  p.value = std::make_unique<S::ExprRefT>();
  p.value->outputs = {out.id};
  u.Set(std::move(p));
  w.s.clip(node, property, iv, std::move(u));
}
/// A group that passes from flat into the world at frame 8, and a layer that is there from the start.
struct Passing : World {
  std::uint32_t a = s.group(view), b = layer(10);
  Passing() {
    s.base(a, P::Distance, constant({10}));
    entry(a);
    s.tween(a, P::WorldChoice, after(8, 0), constant({0}), constant({1}));
  }
  std::uint32_t square() {
    const auto n = s.path(view, unit_square());
    s.base(n, P::FillOpacity, constant({1}));
    return n;
  }
};

TEST(PlaceInRead, ACaptureThroughAHiddenTrackerHasItsValueInWhatIsShown) {
  Passing w;
  const auto lamp = w.at(w.a, {0.25, 0, 0}), n = w.square();
  S::NodeKindUnion k;
  k.Set(S::TrackerT{});
  const auto tracker = w.s.add(std::move(k), 0, "ValueTracker");
  w.s.base(tracker, P::Value, expr({read(w.s, lamp, C::PlaceIn, 0, w.b).id, w.s.b.constant(0).id}));
  const E of = s_read(w.s, tracker, P::Value);
  w.s.pkg->composition->reads.back()->captured = true;
  progress(w, n, P::Opacity, w.after(4, 8), of);
  const Shown s(w);
  for (const std::int64_t f : {3, 5, 9, 15}) EXPECT_EQ(refusal(s, f), "") << f;
  ASSERT_TRUE(s.e);
  for (const std::int64_t f : {5, 9, 15})  // while it runs, once both stand in the world, and as its end holds
    EXPECT_EQ(s.e->evaluate(s.e->grid().frame_start(f)).nodes[n][P::Opacity][0], 0.25) << f;
}

TEST(PlaceInRead, OfALampThatIsTheLayerItselfCountsNoHeightAbove) {
  World w;
  const auto up = w.at(w.view, {0, 0, 3}), a = w.layer(20, up), b = w.layer(20), inside = w.at(a, {0, 0, 0});
  w.s.base(a, P::Translation, constant({0, 0, 2}));
  const auto of_layer = w.holder(a, C::PlaceIn, b), of_child = w.holder(inside, C::PlaceIn, b);
  const Shown s(w);
  near(s.place(of_layer), {0, 0, 2}, "its own height and not its group's");
  near(s.place(of_child), {0, 0, 0});
}

TEST(FrameLayers, TheFirstLayoutIsSoughtNoFurtherThanAFlatOne) {
  World w;
  const auto l = w.layer(20), n = w.s.path(l, unit_square());
  w.s.base(n, P::FillOpacity, constant({1}));
  w.entry(l, S::Stands::Flat, start(w.after(5, 1)), true);
  w.entry(l, S::Stands::World, start(w.after(10, 1)), true);
  w.s.pkg->composition->nodes[l]->properties.clear();
  w.s.base(l, P::Distance, constant({20}));
  w.s.base(l, P::WorldChoice, constant({1}));
  w.s.tween(l, P::WorldChoice, w.after(5, 0), constant({1}), constant({2}));
  w.s.tween(l, P::WorldChoice, w.after(10, 0), constant({2}), constant({3}));
  w.s.tween(w.view, P::Scale, w.after(6, 3), constant({1, 1, 1}), constant({2, 2, 1}));  // and its strokes as they were
  const Shown s(w);
  ASSERT_TRUE(s.e);
  FrameLayers frame(impl_of(*s.e), 12, {});
  const auto pictures = frame.pictures();
  ASSERT_EQ(pictures.size(), 1u);
  EXPECT_NEAR(pictures[0].laid.affine[0] / pictures[0].laid.stroke, 2, 1e-12);
}

TEST(FrameLayers, ALensThatIsNoNumberIsNamed) {
  for (const int how : {0, 1, 2}) {
    World w;
    const auto l = w.layer(20), n = w.s.path(l, unit_square());
    w.s.base(n, P::FillOpacity, constant({1}));
    const E huge = w.s.b.constant(1e300) * w.s.b.constant(1e300);
    w.s.base(w.camera, P::Aperture, how == 0 ? expr({huge.id}) : constant({how == 1 ? 0.1 : 0.0}));
    w.s.base(w.camera, P::FocusDistance, how == 0 ? constant({10}) : expr({(huge - huge).id}));
    const Shown s(w);
    if (how == 2)
      EXPECT_EQ(refusal(s, 0), "") << "a closed lens has no use for its focus";
    else
      EXPECT_NE(refusal(s, 0).find("its aperture or its focus_distance is not finite"), std::string::npos) << how;
  }
}

/// What an entry on a plane, or on another layer, is refused for, by name.
TEST(LayerPlanes, WhatIsNoPlaneIsRefusedByName) {
  const auto why = [](auto&& change) {
    World w;
    const auto ground = w.layer(10), other = w.layer(12);
    auto& nodes = w.s.pkg->composition->nodes;
    nodes[ground]->world[0]->plane = S::LayerPlane::InPlan;
    for (const auto l : {ground, other}) w.s.path(l, unit_square());
    change(w, ground, other, *nodes[ground]->world[0], *nodes[other]->world[0]);
    return w.refused();
  };
  const auto expect = [&](const std::string& what, auto&& change) {
    const std::string got = why(change);
    EXPECT_NE(got.find(what), std::string::npos) << what << "\nin: " << got;
  };
  using W = S::WorldLayerT&;
  using U = std::uint32_t;
  const auto on = [](W e, U ground, S::OnLayer as) { e.on = ground, e.on_as = as; };
  expect("doesn't stand in the world", [&](World&, U, U, W a, W) { a.stands = S::Stands::Fixed; });
  expect("names none", [&](World&, U, U, W, W b) { b.plane = S::LayerPlane::AsSeen, b.on_as = S::OnLayer::Lies; });
  expect("as seen or in plan", [&](World&, U g, U, W, W b) { on(b, g, S::OnLayer::Lies); });
  expect("what stands is upright", [&](World&, U g, U, W, W b) { on(b, g, S::OnLayer::Stands), b.plane = S::LayerPlane::InPlan; });
  expect("which is no other layer on a plane", [&](World&, U g, U o, W a, W) { on(a, o, S::OnLayer::Lies); (void)g; });
  expect("which is no other layer on a plane", [&](World&, U, U, W, W b) { on(b, 999, S::OnLayer::Stands); });
  expect("on a ground that is on it in turn", [&](World&, U g, U o, W a, W b) {
    b.plane = S::LayerPlane::InPlan;
    on(a, o, S::OnLayer::Lies), on(b, g, S::OnLayer::Lies);
  });
  expect("blends by Normal or Plus", [&](World& w, U g, U o, W, W b) {
    on(b, g, S::OnLayer::Stands);
    w.s.pkg->composition->nodes[o]->blend = S::BlendMode::Multiply;
  });
  for (const S::Stands as : {S::Stands::Flat, S::Stands::Fixed}) expect("leaves the world", [&](World& w, U g, U, W, W) { w.entry(g, as, start(w.after(5, 5)), true); });
  expect("or is seen from its edge", [&](World& w, U g, U, W, W) {
    w.entry(g, S::Stands::World, start(w.after(5, 5)), true);
    w.s.base(g, P::PlaneTurn, constant({0, std::sqrt(0.5), 0, std::sqrt(0.5)}));
  });
  expect("whose drawing is no plan", [&](World&, U g, U, W a, W b) {
    a.plane = S::LayerPlane::AsSeen;
    b.plane = S::LayerPlane::InPlan;
    on(b, g, S::OnLayer::Lies);
  });
  expect("is on no plane then", [&](World& w, U g, U, W, W b) {
    b.plane = S::LayerPlane::AsSeen;
    on(b, g, S::OnLayer::Lies);
    std::erase_if(w.s.pkg->composition->nodes[g]->properties, [](const auto& p) { return p->id == P::WorldChoice; });
  });
  expect("its plane goes through the eye", [&](World& w, U g, U, W a, W) {
    a.plane = S::LayerPlane::AsSeen;
    w.s.base(g, P::PlaneTurn, constant({0, std::sqrt(0.5), 0, std::sqrt(0.5)}));
    w.entry(g, S::Stands::World, start(w.after(5, 5)), true).plane = S::LayerPlane::AsSeen;
  });
  expect("is a layer's", [&](World& w, U, U, W, W) { w.s.base(w.s.group(w.view), P::PlaneTurn, constant({0, 0, 0, 1})); });
}

/// What a script reads of a thing on a plane is what is drawn, live: where it is seen, by nine numbers; and where a lamp stands
/// to it, across and along the plane's normal.
TEST(LayerPlanes, ReadsFollowThePlane) {
  World w;
  const auto floor = w.layer(10), cover = w.s.group(w.view), lamp = w.layer(12), painted = w.layer(10);
  auto& nodes = w.s.pkg->composition->nodes;
  const auto turn = [](double angle) { return constant({std::sin(angle / 2), 0, 0, std::cos(angle / 2)}); };
  w.entry(cover), w.s.base(cover, P::WorldChoice, constant({1}));
  nodes[floor]->world[0]->plane = nodes[cover]->world[0]->plane = S::LayerPlane::InPlan;
  nodes[painted]->world[0]->plane = S::LayerPlane::AsSeen;
  for (const auto l : {floor, painted}) {
    nodes[l]->world[0]->anchor = std::make_unique<S::Vec2>(0, -3);
    w.s.base(l, P::PlaneTurn, turn(-std::numbers::pi / 2));
    w.s.tween(l, P::PlaneTurn, w.after(4, 12), turn(-std::numbers::pi / 2), turn(-1));
  }
  nodes[cover]->world[0]->on = floor, nodes[cover]->world[0]->on_as = S::OnLayer::Lies;
  const auto light = w.at(lamp, {2, 1, 0.5}), stone = w.at(cover, {1, 1, 0});
  w.s.tween(w.camera, P::Translation, w.after(0, 16), constant({0, 0, 20}), constant({4, 0, 16}));
  std::array<std::array<std::uint32_t, 3>, 2> rows;  // of the floor and of what lies on it
  std::array<std::uint32_t, 2> on = {floor, cover};
  for (std::size_t k = 0; k < 2; ++k) rows[k] = {w.holder(on[k], C::Seen, kWorldFrame, {0, 2, 4}), w.holder(on[k], C::Seen, kWorldFrame, {1, 3, 5}), w.holder(on[k], C::Seen, kWorldFrame, {7, 8, 9})};
  const auto far = w.holder(floor, C::Seen, kWorldFrame, {6, 6, 6});
  const auto over = w.holder(light, C::PlaceIn, stone), as_card = w.holder(light, C::PlaceIn, painted), under = w.holder(stone, C::PlaceIn, light);
  const Shown s(w);
  for (const double f : {0., 9., 18.}) {
    const double t = std::min(1., f / 16), a = -std::numbers::pi / 2 + (std::numbers::pi / 2 - 1) * std::clamp((f - 4) / 12, 0., 1.);
    const auto place = [&](double x, double y) {  // of the plan, half a unit of the world for one
      return std::array<double, 3>{x / 2, -1.5 + (y + 3) / 2 * std::cos(a), 10 + (y + 3) / 2 * std::sin(a)};
    };
    for (const auto& r : rows)
      for (const std::array<double, 2> p : {std::array{0., -3.}, {2., 1.}, {-3., 4.}}) {
        const auto world = place(p[0], p[1]);
        const auto row = [&](std::size_t k) { const auto v = s.place(r[k], f); return v[0] * p[0] + v[1] * p[1] + v[2]; };
        const double z = 20 - 4 * t - world[2];
        EXPECT_NEAR(row(2), z, 1e-9);
        EXPECT_NEAR(row(0) / row(2), 20 * (world[0] - 4 * t) / z, 1e-9);
        EXPECT_NEAR(row(1) / row(2), 20 * world[1] / z, 1e-9);
      }
    EXPECT_NEAR(s.place(far, f)[0], 10 - 4 * t, 1e-9) << "at its anchor";
    // The lamp, half a unit before its card, whose units are 0.6 of the world's.
    const std::array<double, 3> at = {1.2, 0.6, 8 + 0.3}, foot = place(1, 1);
    const std::array<double, 3> off = {at[0] - foot[0], at[1] - foot[1], at[2] - foot[2]};
    const auto got = s.place(over, f);
    EXPECT_NEAR(got[0], off[0] * 2, 1e-9);
    EXPECT_NEAR(got[1], (off[1] * std::cos(a) + off[2] * std::sin(a)) * 2, 1e-9);
    EXPECT_NEAR(got[2], (-off[1] * std::sin(a) + off[2] * std::cos(a)) * 2, 1e-9);
    // One that is drawn as seen is lit as the card it is drawn from, however its plane is turned.
    const auto card = s.place(as_card, f);
    EXPECT_NEAR(card[0], 1.2 * 2, 1e-9);
    EXPECT_NEAR(card[1], (0.6 + 1.5) * 2 - 3, 1e-9);
    EXPECT_NEAR(card[2], (8.3 - 10) * 2, 1e-9);
    // And from the lamp's card back to the stone.
    const auto back = s.place(under, f);
    EXPECT_NEAR(back[0], -off[0] / 0.6, 1e-9);
    EXPECT_NEAR(back[1], -off[1] / 0.6, 1e-9);
    EXPECT_NEAR(back[2], (foot[2] - 8) / 0.6, 1e-9);
  }
}

/// A form that something in another layer lights, and shades, has it where a PlaceIn read says it is, on planes that turn and
/// that lie on one another. In scenes of their own, since a read would make the light wait for what it itself doesn't ask for.
TEST(LayerPlanes, WhatLightsAndShadesFollowsThePlanes) {
  const auto turn = [](double angle) { return constant({std::sin(angle / 2), 0, 0, std::cos(angle / 2)}); };
  const auto fill = [&](World& w, bool asked) {
    Package& s = w.s;
    const auto card = w.layer(14), cover = s.group(w.view);
    std::array<std::uint32_t, 2> out{};
    const std::array<double, 3> at{2, 1, 0.5};
    for (const int k : {0, 1}) {
      const auto from = k ? card : cover, user = w.at(k ? cover : card, {1, 0.5, 0}), there = w.at(from, at);
      if (asked) {
        out[std::size_t(k)] = w.holder(there, C::PlaceIn, user);
        continue;
      }
      const auto n = out[std::size_t(k)] = lit(w, user, s.form_lamp(at, from));
      const E zero = s.b.constant(0), large = s.b.constant(100);  // so that it comes near
      s.cast(s.pkg->composition->nodes[n]->kind.AsPath2D()->fill_paint->node, there, s.form({zero.id, zero.id, zero.id, large.id}, {S::FormPieceT{}}));
    }
    const auto floor = w.layer(10);  // stated last, after all that waits for how it stands
    auto& nodes = s.pkg->composition->nodes;
    w.entry(cover), s.base(cover, P::WorldChoice, constant({1}));
    nodes[floor]->world[0]->plane = nodes[cover]->world[0]->plane = S::LayerPlane::InPlan;
    nodes[floor]->world[0]->anchor = std::make_unique<S::Vec2>(0, -3);
    nodes[cover]->world[0]->on = floor, nodes[cover]->world[0]->on_as = S::OnLayer::Lies;
    s.base(floor, P::PlaneTurn, turn(-1.4));
    s.tween(floor, P::PlaneTurn, w.after(4, 12), turn(-1.4), turn(-0.8));
    return out;
  };
  World asks, lights;
  const auto places = fill(asks, true), parts = fill(lights, false);
  const Shown said(asks), shown(lights);
  ASSERT_TRUE(said.e && shown.e);
  for (const int f : {18, 9, 0}) {
    const auto sc = shown.e->evaluate(shown.e->grid().frame_start(f));
    for (const std::size_t k : {0, 1}) {
      const auto want = said.place(places[k], f);
      const auto& paints = sc.nodes[parts[k]].paints;
      ASSERT_TRUE(paints && paints->fill && paints->fill->form) << k << " at " << f;
      const auto& form = *paints->fill->form;
      ASSERT_TRUE(form.lights.size() == 1 && form.casters.size() == 1) << k << " at " << f << ": " << form.lights.size() << " lights, " << form.casters.size() << " shades";
      near(form.lights[0].lamp, want, "its lamp " + std::to_string(k) + " at " + std::to_string(f));
      const auto& by = form.casters[0];
      near({by.place[4], by.place[5], by.rise}, want, "what shades it " + std::to_string(k) + " at " + std::to_string(f));
    }
  }
}

/// What stands in one layer throws its shadow on what lies in another by the plane that it stands in: from a place of the lit plan towards the
/// lamp, the numbers of its sheet are where that way meets the thing's plane, in the thing's own drawing, as the world has it. The plan turns, the
/// thing goes away from it, and the camera is no part of it.
TEST(LayerPlanes, AShadowComesOffThePlaneThatItsThingStandsIn) {
  World w;
  Package& s = w.s;
  const auto turn = [](double angle) { return constant({std::sin(angle / 2), 0, 0, std::cos(angle / 2)}); };
  const auto figure = w.layer(14), arm = s.path(w.at(figure, {1, 2, 0}), unit_square());
  const auto lamp = s.form_lamp({2, 1, 0.5}, w.layer(12)), floor = w.layer(10), part = lit(w, floor, lamp);
  auto& nodes = s.pkg->composition->nodes;
  nodes[floor]->world[0]->plane = S::LayerPlane::InPlan;
  nodes[floor]->world[0]->anchor = std::make_unique<S::Vec2>(0, -3);
  s.base(floor, P::PlaneTurn, turn(-1.4));
  s.tween(floor, P::PlaneTurn, w.after(4, 12), turn(-1.4), turn(-0.8));
  s.tween(figure, P::Distance, w.after(0, 16), constant({14}), constant({12.5}));
  s.tween(w.camera, P::Translation, w.after(0, 16), constant({0, 0, 20}), constant({4, 1, 16}));
  s.base(arm, P::FillOpacity, constant({1}));
  const auto zero = s.b.constant(0).id, one = s.b.constant(1).id;
  S::FormPieceT plane;
  plane.shape = S::FormShape::Plane, plane.to = 1;
  const auto sheet = s.form({zero, zero, one, zero, one, zero, zero, zero, zero, one, zero, zero, zero, zero, zero, one, one, s.b.constant(0.25).id, zero, zero}, {plane}, figure);
  auto& c = s.cast(nodes[part]->kind.AsPath2D()->fill_paint->node, arm);
  c.stands = sheet, c.lamp = lamp, c.shadow = true, c.picture = s.soft_picture(arm, {0.1, 0.1}, true);
  const Shown shown(w);
  ASSERT_TRUE(shown.e);
  for (const int f : {18, 9, 0}) {
    const auto sc = shown.e->evaluate(shown.e->grid().frame_start(f));
    const auto& paints = sc.nodes[part].paints;
    ASSERT_TRUE(paints && paints->fill && paints->fill->form);
    const auto& form = *paints->fill->form;
    ASSERT_TRUE(form.lights.size() == 1 && form.casters.size() == 1 && form.casters[0].stands) << f;
    const auto& m = *form.casters[0].stands;
    const double t = std::min(1., f / 16.), a = -1.4 + 0.6 * std::clamp((f - 4) / 12., 0., 1.);
    const std::array<double, 3> light = {1.2, 0.6, 8.3}, to = {form.lights[0].lamp[0], form.lights[0].lamp[1], form.lights[0].lamp[2]};
    const double stands = 6 + 1.5 * t;  // where the world has the figure's plane
    for (const std::array<double, 2> p : {std::array{0., 17.}, {3., 21.}, {-4., 25.}}) {
      const auto row = [&](std::size_t k, const std::array<double, 3>& at) { return m[k] * at[0] + m[k + 1] * at[1] + m[k + 2] * at[2]; };
      const std::array<double, 3> from = {p[0], p[1], 0}, way = {to[0] - p[0], to[1] - p[1], to[2]};
      const double on = -(row(0, from) + m[3]) / row(0, way);
      const std::array<double, 3> meets = {from[0] + on * way[0], from[1] + on * way[1], on * way[2]};
      const double under = row(12, meets) + m[15];
      const std::array<double, 3> foot = {p[0] / 2, -1.5 + (p[1] + 3) / 2 * std::cos(a), 10 + (p[1] + 3) / 2 * std::sin(a)};
      const double share = (stands - foot[2]) / (light[2] - foot[2]);
      EXPECT_NEAR(on, share, 1e-9) << f;
      EXPECT_NEAR((row(4, meets) + m[7]) / under, (foot[0] + share * (light[0] - foot[0])) / 0.7, 1e-9) << f;
      EXPECT_NEAR((row(8, meets) + m[11]) / under, (foot[1] + share * (light[1] - foot[1])) / 0.7, 1e-9) << f;
    }
    EXPECT_NEAR(m[16], 1, 0);
    EXPECT_NEAR(m[17] / 0.25, 1.4, 1e-9) << "its softness, in the lengths of what is lit";
    const auto& drawn = form.casters[0].place;
    near({drawn[4], drawn[5], drawn[0] * drawn[3] - drawn[1] * drawn[2]}, {1, 2, 1}, "its drawing in its layer's own");
  }
}

/// A lamp far away shines from a side of the picture, on a plan too, and a plan that shows its back, a ceiling, is lit on the side that is seen.
TEST(LayerPlanes, APlanIsLitOnTheSideThatIsSeen) {
  World w;
  Package& s = w.s;
  const auto turn = [](double angle) { return constant({std::sin(angle / 2), 0, 0, std::cos(angle / 2)}); };
  const auto sun = s.form_lamp({0.3, 0.5, 0.9}, w.view, S::FormLampKind::Far), lamp = s.form_lamp({2, 1, 0.5}, w.layer(12));
  auto& nodes = s.pkg->composition->nodes;
  std::array<std::array<std::uint32_t, 2>, 2> parts;
  constexpr std::array<double, 2> turns = {-1.4, -1.5}, from = {-1.5, 1.5};
  for (const std::size_t k : {0, 1}) {
    const auto l = w.layer(10);
    nodes[l]->world[0]->plane = S::LayerPlane::InPlan;
    nodes[l]->world[0]->anchor = std::make_unique<S::Vec2>(0, k ? 3 : -3);
    s.base(l, P::PlaneTurn, turn(turns[k]));
    parts[k] = {lit(w, l, sun), lit(w, l, lamp)};
  }
  s.tween(w.camera, P::Translation, w.after(0, 16), constant({0, 0, 20}), constant({4, 1, 16}));
  const Shown shown(w);
  ASSERT_TRUE(shown.e);
  for (const int f : {9, 0}) {
    const auto sc = shown.e->evaluate(shown.e->grid().frame_start(f));
    for (const std::size_t k : {0, 1}) {
      const double c = std::cos(turns[k]), n = std::sin(turns[k]), side = k ? -1 : 1;
      const auto along = [&](double x, double y, double z) { return std::array<double, 3>{x, y * c + z * n, side * (z * c - y * n)}; };
      const auto light = [&](std::uint32_t part) {
        const auto& l = sc.nodes[part].paints->fill->form->lights[0].lamp;
        return std::array<double, 3>{l[0], l[1], l[2]};
      };
      auto far = light(parts[k][0]);
      const double size = std::hypot(far[0], far[1], far[2]), had = std::hypot(0.3, 0.5, 0.9);
      for (double& v : far) v *= had / size;
      near(far, along(0.3, 0.5, 0.9), "of the picture, on plan " + std::to_string(k));
      const auto at = along(1.2, 0.6 - from[k], 8.3 - 10);
      const double foot = k ? 3 : -3;
      near(light(parts[k][1]), {2 * at[0], 2 * at[1] + foot, 2 * at[2]}, "the near one, on plan " + std::to_string(k));
      EXPECT_GT(light(parts[k][1])[2], 0);
    }
  }
}

}  // namespace
}  // namespace palladion::eval::test
