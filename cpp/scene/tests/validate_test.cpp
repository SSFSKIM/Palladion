// validate_description: the snapshot's one encoding, as validate_snapshot states it, and hashes
// that are their records'.
#include <gtest/gtest.h>

#include <limits>

#include "palladion/scene/bridge.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/testing/key_contract.h"

namespace palladion::scene {
namespace {

namespace S = palladion::schema;

std::shared_ptr<const FrameDescription> rich() {
  ir::Diagnostics r;
  return describe_snapshot(testing::rich_snapshot(), r);
}

bool names(const ir::Diagnostics& d, const std::string& prefix) {
  for (const auto& item : d.items())
    if (item.code->code == "SNAPSHOT_INVALID" && item.message.starts_with(prefix)) return true;
  return false;
}

std::string messages(const ir::Diagnostics& d) {
  std::string out;
  for (const auto& item : d.items()) out += item.message + "\n";
  return out;
}

View sentinel_view() {
  View v;
  v.frame_size = {16, 9};
  CameraStep c;
  c.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  v.steps.push_back(c);
  return v;
}

Draw2 square(float tx) {
  Draw2 d;
  d.geometry = GeometryRef::generated(make_path32({0, 1, 1, 1, 4}, {{0, 0}, {1, 0}, {1, 1}, {0, 1}, {0, 0}}));
  d.transform = {1, 0, 0, 1, tx, 0};
  d.color = {1, 1, 1, 1};
  d.opacity = 1;
  return d;
}

/// A copy of `d` whose overlay step `k` holds `draws` as given, under `header`; `after`, when
/// given, changes the records once the step's hashes are made.
std::shared_ptr<FrameDescription> with_step(const FrameDescription& d, std::size_t k, std::vector<Draw2> draws,
                                            std::optional<OverlayHeader> header = std::nullopt,
                                            void (*after)(std::vector<Draw2>&) = nullptr) {
  auto out = std::make_shared<FrameDescription>(d);
  auto block = std::make_shared<std::vector<Draw2>>(std::move(draws));
  std::vector<const Draw2*> order;
  for (const Draw2& x : *block) order.push_back(&x);
  out->overlay[k] = make_overlay_step(std::move(order), {block}, header);
  if (after) after(*block);
  std::vector<Hash> steps;
  for (const auto& s : out->overlay) steps.push_back(s->hash);
  out->digest = sections_digest(out->view->hash, out->scene3->hash, steps);
  return out;
}

TEST(SceneValidate, TheRichDescriptionIsValidAtItsStepCountOnly) {
  const auto d = rich();
  ASSERT_TRUE(d);
  const ir::Diagnostics two = validate_description(*d, 2);
  EXPECT_TRUE(two.items().empty()) << messages(two);
  const ir::Diagnostics three = validate_description(*d, 3);
  EXPECT_TRUE(names(three, "view.steps: 2 entries")) << messages(three);
  EXPECT_TRUE(names(three, "overlay.steps: 2 entries")) << messages(three);
}

TEST(SceneValidate, EqualStepsAreStoredOnce) {
  DescriptionBuilder b;
  b.view(sentinel_view());
  b.overlay_step({square(0)});
  b.overlay_step({square(0)});
  const ir::Diagnostics v = validate_description(*b.finish(), 2);
  EXPECT_TRUE(names(v, "overlay.steps: 2 bit-identical entries")) << messages(v);

  b.view(sentinel_view());
  b.overlay_step({square(0)});
  b.overlay_step({square(1)});
  const ir::Diagnostics ok = validate_description(*b.finish(), 2);
  EXPECT_TRUE(ok.items().empty()) << messages(ok);
}

/// A fill in view (D18): placed by `placement`, its transform composed from the step's header.
Draw2 square_in_view() {
  Draw2 d = square(0);
  d.place = Place::InView;
  d.transform = Affine2{};
  d.placement = {1, 0, 0, 1, 0.5, 0};
  return d;
}

// The step count and the stored-once rule are the description's, judged on its step hashes before
// composing: composing stores once the steps it makes equal, so judged after it, neither would show.
TEST(SceneValidate, TheStepCountAndStoredOnceAreJudgedBeforeComposing) {
  const OverlayHeader h{{1, 0, 0, 1, 0, 0}, 1};
  OverlayHeader h_near = h;  // differs below float32: composes to the same values as h
  h_near.transform[4] = 0x1p-60;

  DescriptionBuilder b;
  b.view(sentinel_view());
  b.overlay_step({square_in_view()}, h);
  b.overlay_step({square_in_view()}, h);
  const ir::Diagnostics same = validate_description(*b.finish(), 2);
  EXPECT_TRUE(names(same, "overlay.steps: 2 bit-identical entries")) << messages(same);

  b.view(sentinel_view());
  for (int k = 0; k < 3; ++k) b.overlay_step({square_in_view()}, k == 1 ? h_near : h);
  const ir::Diagnostics three = validate_description(*b.finish(), 2);
  EXPECT_TRUE(names(three, "overlay.steps: 3 entries")) << messages(three);

  // Distinct headers that compose to one snapshot are distinct steps: valid as written.
  b.view(sentinel_view());
  b.overlay_step({square_in_view()}, h);
  b.overlay_step({square_in_view()}, h_near);
  const ir::Diagnostics ok = validate_description(*b.finish(), 2);
  EXPECT_TRUE(ok.items().empty()) << messages(ok);
}

/// A square painted by a gradient of these stops.
Draw2 graded(std::vector<GradientStop> stops) {
  Draw2 d = square(0);
  d.paint = PaintKind::Linear;
  d.color = {0, 0, 0, 1};
  auto g = std::make_shared<Gradient>();
  g->stops = make_stop_list(std::move(stops), S::Interpolation::Encoded, false);
  g->to = {1, 0};
  d.gradient = std::move(g);
  return d;
}

TEST(SceneValidate, AGradientHasStopsInOrderAndNoColourOfItsOwn) {
  const auto of = [](Draw2 d) {
    DescriptionBuilder b;
    b.view(sentinel_view());
    b.overlay_step({std::move(d)});
    return validate_description(*b.finish(), 1);
  };
  const std::vector<GradientStop> two = {{0, {1, 0, 0, 1}}, {1, {0, 0, 1, 1}}};
  const std::string at = "overlay.steps[0].draws[0]";
  EXPECT_EQ(messages(of(graded(two))), "");
  Draw2 d = graded(two);
  d.paint = PaintKind::Solid;
  EXPECT_TRUE(names(of(d), at + ".gradient: present")) << messages(of(d));
  d = square(0);
  d.paint = PaintKind::Radial;
  EXPECT_TRUE(names(of(d), at + ".gradient: absent")) << messages(of(d));
  d = graded(two);
  d.color = {1, 0, 0, 1};
  EXPECT_TRUE(names(of(d), at + ".color")) << messages(of(d));
  d = graded({{1, {1, 0, 0, 1}}, {0, {0, 0, 1, 1}}});
  EXPECT_TRUE(names(of(d), at + ".gradient.stops")) << messages(of(d));
  d = graded({});
  EXPECT_TRUE(names(of(d), at + ".gradient.stops: absent or empty")) << messages(of(d));
  d = graded(two);
  auto g = std::make_shared<Gradient>(*d.gradient);
  g->to_radius = 1;
  d.gradient = g;
  EXPECT_TRUE(names(of(d), at + ".gradient: a radius")) << messages(of(d));
  auto l = std::make_shared<StopList>(*d.gradient->stops);
  l->stops[1].color[1] = 0.5f;  // its hash stays the old one's
  g = std::make_shared<Gradient>(*d.gradient);
  g->to_radius = 0;
  g->stops = l;
  d.gradient = g;
  EXPECT_TRUE(names(of(d), at + ".gradient.stops: its stored hash")) << messages(of(d));
}

TEST(SceneValidate, AFrameWithout3DThatBlendsLiesOnItsBackground) {
  Draw2 screen = square(1);
  screen.blend = S::BlendMode::Screen;
  const auto of = [&](Draw2 d, std::optional<Vec3> base, bool card = false) {
    DescriptionBuilder b;
    View v = sentinel_view();
    v.background = {0.25f, 0.5f, 0.75f};
    b.view(std::move(v));
    if (card) b.card({{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -5, 1}}, S::RadiometricDomain::DisplayReferred, {square(2)});
    b.overlay_step({std::move(d)}, std::nullopt, base);
    return validate_description(*b.finish(), 1);
  };
  const Vec3 background = {0.25f, 0.5f, 0.75f};
  EXPECT_EQ(messages(of(screen, background)), "");
  EXPECT_TRUE(names(of(screen, std::nullopt), "overlay.steps[0].base: absent"));
  EXPECT_TRUE(names(of(screen, Vec3{0.25f, 0.5f, 0}), "overlay.steps[0].base: is not the view's background"));
  EXPECT_TRUE(names(of(square(0), background), "overlay.steps[0].base: present"));
  EXPECT_TRUE(names(of(screen, background, true), "overlay.steps[0].base: present"));
}

TEST(SceneValidate, GroupsNestAndLieOnTheirOwnBase) {
  const Vec3 background = {0.25f, 0.5f, 0.75f};
  Draw2 screen = square(1);
  screen.blend = S::BlendMode::Screen;
  const auto of = [&](std::vector<DrawGroup> groups, std::optional<Vec3> base = std::nullopt, Draw2 fourth = square(3)) {
    DescriptionBuilder b;
    View v = sentinel_view();
    v.background = background;
    b.view(std::move(v));
    b.overlay_step({square(0), square(1), square(2), std::move(fourth), square(4)}, std::nullopt, base, std::move(groups));
    return validate_description(*b.finish(), 1);
  };
  const DrawGroup outer{.first = 1, .last = 5, .clipped = true}, masked{.first = 2, .last = 5, .mask_first = 4, .mask = MaskKind::Alpha};
  EXPECT_EQ(messages(of({outer, masked, {.first = 4, .last = 5, .opacity = 0.5f}})), "");
  EXPECT_TRUE(names(of({masked, outer}), "overlay.steps[0].groups[1]: not a run"));
  EXPECT_TRUE(names(of({{.first = 1, .last = 6}}), "overlay.steps[0].groups[0]: not a run"));
  EXPECT_TRUE(names(of({outer, {.first = 1, .last = 3}}), "overlay.steps[0].groups[1]: crosses groups[0]"));
  EXPECT_TRUE(names(of({{.first = 0, .last = 3}, {.first = 2, .last = 4}}), "overlay.steps[0].groups[1]: crosses groups[0]"));
  EXPECT_TRUE(names(of({masked, {.first = 3, .last = 5}}), "overlay.steps[0].groups[1]: crosses groups[0]"));
  EXPECT_TRUE(names(of({{.first = 1, .last = 1, .clipped = true}}), "overlay.steps[0].groups[0].clipped: a clip without"));
  EXPECT_TRUE(names(of({{.first = 1, .last = 3, .opacity = 1.5f}}), "overlay.steps[0].groups[0].opacity"));
  EXPECT_TRUE(names(of({{.first = 1, .last = 3, .mask_first = 2}}), "overlay.steps[0].groups[0].mask_first"));
  // What blends in an isolated group never meets what the group lies on; a clip alone doesn't isolate.
  EXPECT_EQ(messages(of({{.first = 2, .last = 5, .isolate = true}}, std::nullopt, screen)), "");
  EXPECT_TRUE(names(of({{.first = 2, .last = 5, .isolate = true}}, background, screen), "overlay.steps[0].base: present"));
  EXPECT_TRUE(names(of({{.first = 2, .last = 5, .clipped = true}}, std::nullopt, screen), "overlay.steps[0].base: absent"));
  EXPECT_EQ(messages(of({{.first = 2, .last = 5, .blend = S::BlendMode::Screen}}, background)), "");
  EXPECT_TRUE(names(of({{.first = 1, .last = 5, .opacity = 0.5f}, {.first = 2, .last = 5, .blend = S::BlendMode::Screen}}, background),
                    "overlay.steps[0].base: present"));
}

// A card's draws are placed by the card's plane: direct, and no other place (D18).
TEST(SceneValidate, ACardsDrawsAreDirect) {
  const Mat4 identity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  Draw2 own = square(0);
  own.place = Place::Own;
  own.scene_map = Affine2{1, 0, 0, 1, 0, 0};
  DescriptionBuilder b;
  b.view(sentinel_view());
  b.card({identity}, S::RadiometricDomain::DisplayReferred, {square(0), own, square_in_view()});
  const ir::Diagnostics v = validate_description(*b.finish(), 1);
  EXPECT_FALSE(names(v, "tier1.cards[0].draws[0].place")) << messages(v);
  EXPECT_TRUE(names(v, "tier1.cards[0].draws[1].place: a card's draw is direct")) << messages(v);
  EXPECT_TRUE(names(v, "tier1.cards[0].draws[2].place: a card's draw is direct")) << messages(v);
}

TEST(SceneValidate, ATransformIsFinite) {
  DescriptionBuilder b;
  b.view(sentinel_view());
  Draw2 d = square(0);
  d.transform[4] = std::numeric_limits<float>::infinity();
  b.overlay_step({d});
  const ir::Diagnostics v = validate_description(*b.finish(), 1);
  EXPECT_TRUE(names(v, "overlay.steps[0].draws[0].transform: holds a non-finite entry")) << messages(v);
}

TEST(SceneValidate, EveryHashIsItsRecords) {
  DescriptionBuilder b;
  b.view(sentinel_view());
  b.overlay_step({square(0), square(2)});
  const auto d = b.finish();
  ASSERT_TRUE(validate_description(*d, 1).items().empty());

  // A record changed after its step's hashes were made: the step's list hash is stale.
  const std::vector<Draw2> two_draws = {*d->overlay[0]->draws[0], *d->overlay[0]->draws[1]};
  const ir::Diagnostics v =
      validate_description(*with_step(*d, 0, two_draws, std::nullopt, [](std::vector<Draw2>& x) { x[1].opacity = 0.5f; }), 1);
  EXPECT_TRUE(names(v, "overlay.steps[0].list: its stored list hash")) << messages(v);

  // Each place's fields and no other (D18), and a draw in view only under a header.
  std::vector<Draw2> placed = two_draws;
  placed[0].place = Place::Own;  // an own draw with no scene map
  placed[0].scene_map.reset();
  placed[1].place = Place::InView;  // in view, its transform set, in a step with no header
  placed[1].transform = {1, 0, 0, 1, 0, 0};
  const ir::Diagnostics p = validate_description(*with_step(*d, 0, placed), 1);
  EXPECT_TRUE(names(p, "overlay.steps[0].draws[0].scene_map: absent on an own draw")) << messages(p);
  EXPECT_TRUE(names(p, "overlay.steps[0].draws[1].transform: set on a draw in view")) << messages(p);
  EXPECT_TRUE(names(p, "overlay.steps[0].draws[1]: a draw in view in a step with no header")) << messages(p);
  const ir::Diagnostics h = validate_description(*with_step(*d, 0, placed, OverlayHeader{}), 1);
  EXPECT_FALSE(names(h, "overlay.steps[0].draws[1]: a draw in view")) << messages(h);
  EXPECT_FALSE(names(h, "overlay.steps[0].header")) << messages(h);
  // And the converse: a header only over a step holding a draw in view, so a step the camera cannot
  // change (HUD only, or everything culled) has one key whatever the camera.
  const ir::Diagnostics hud = validate_description(*with_step(*d, 0, two_draws, OverlayHeader{}), 1);
  EXPECT_TRUE(names(hud, "overlay.steps[0].header: a header over a step with no draw in view")) << messages(hud);

  // Generated geometry named by a hash that is not its Path32's.
  std::vector<Draw2> misnamed = {*d->overlay[0]->draws[0]};
  misnamed[0].geometry.hash.bytes[0] ^= 1;
  const ir::Diagnostics w = validate_description(*with_step(*d, 0, misnamed), 1);
  EXPECT_TRUE(names(w, "overlay.steps[0].draws[0].geometry: names a hash other than its Path32's")) << messages(w);

  // A stale section hash and a stale digest.
  auto e = std::make_shared<FrameDescription>(*d);
  auto view = std::make_shared<View>(*d->view);
  view->exposure_ev100 = 1;
  e->view = view;
  const ir::Diagnostics x = validate_description(*e, 1);
  EXPECT_TRUE(names(x, "view: its stored hash")) << messages(x);
  e = std::make_shared<FrameDescription>(*d);
  e->digest.bytes[31] ^= 1;
  const ir::Diagnostics y = validate_description(*e, 1);
  EXPECT_TRUE(names(y, "digest: its stored sections digest")) << messages(y);
}

TEST(SceneValidate, LightsOfTwoShuttersAreRefusedBeforeTheirHash) {
  DescriptionBuilder b;
  b.view(sentinel_view());
  const auto given = b.finish();
  const LampValue on{{0, 0, 1}, {}, {1, 1, 1}, 5};
  for (const auto& [lamp, sky, fill] :
       {std::tuple<std::vector<std::uint16_t>, std::vector<std::uint16_t>, std::vector<std::uint16_t>>{{0, 1, 1}, {0, 1}, {}},
        {{0, 1}, {}, {0, 1, 0}}, {{0}, {0, 1}, {}}, {{0, 2}, {}, {}}}) {
    auto d = std::make_shared<FrameDescription>(*given);
    auto s = std::make_shared<Scene3>(*given->scene3);
    s->lamps = {{.value = {{on, {}}, lamp}}};
    if (!sky.empty()) s->sky = {{{{1, 1, 1}, {1, 1, 1}, {1, 1, 1}}, {}}, sky};
    if (!fill.empty()) s->fill = {{{1, 1, 1}, {}}, fill};
    d->scene3 = s;
    EXPECT_EQ(light_steps(*s), std::nullopt);
    const ir::Diagnostics v = validate_description(*d, 2);
    EXPECT_TRUE(names(v, "tier1: its lights do not name their values at the same shutter steps")) << messages(v);
  }
}

TEST(SceneSteps, LightOnlyDimsWhereEveryLampKeepsItsDirectionAndPlace) {
  const LampValue on{{0, 0, 1}, {}, {1, 1, 1}, 5}, dim{{0, 0, 1}, {}, {1, 0, 0}, 2}, turned{{0, 1, 0}, {}, {1, 1, 1}, 5};
  LampValue panel{{}, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}, {1, 1, 1}, 5}, moved = panel;
  moved.place[12] = 1;
  const auto dims = [](std::vector<LampValue> values) {
    Scene3 s;
    s.lamps = {{.value = {std::move(values), {}}}};
    return only_dims(s);
  };
  EXPECT_TRUE(only_dims({}));
  EXPECT_TRUE(dims({on, {}, dim}));
  EXPECT_TRUE(dims({{}, on}));
  EXPECT_FALSE(dims({on, {}, turned}));
  EXPECT_FALSE(dims({panel, moved}));
}

TEST(SceneSteps, TheDistinct3DStepsAreOneUnlessAPerStepVectorHoldsMore) {
  const Mat4 identity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  Mat4 moved = identity;
  moved[12] = 1;
  {
    DescriptionBuilder b;
    b.view(sentinel_view());
    EXPECT_EQ(scene3_steps(*b.finish()), 1u);
  }
  {  // a camera that moves over the frame's 4 steps
    DescriptionBuilder b;
    View v = sentinel_view();
    for (int k = 0; k < 3; ++k) v.steps.push_back(v.steps[0]);
    v.steps[3].view_from_world = moved;
    b.view(v);
    EXPECT_EQ(scene3_steps(*b.finish()), 4u);
  }
  {  // a still camera, one Draw3 that moves
    DescriptionBuilder b;
    b.view(sentinel_view());
    Draw3 d;
    d.model = {identity, moved};
    b.draw3(d);
    EXPECT_EQ(scene3_steps(*b.finish()), 2u);
  }
  {  // a still camera and a kernel surface whose model holds and whose params differ per step
    DescriptionBuilder b;
    b.view(sentinel_view());
    Draw3 d;
    d.kind = Draw3::Kind::Kernel;
    d.kernel.leaf_count = 2;
    d.kernel.params = {0, 1, 0.5f, 1};  // two slices of two leaves
    d.model = {identity};
    b.draw3(d);
    EXPECT_EQ(scene3_steps(*b.finish()), 2u);
  }
  {  // one slice: the params held
    DescriptionBuilder b;
    b.view(sentinel_view());
    Draw3 d;
    d.kind = Draw3::Kind::Kernel;
    d.kernel.leaf_count = 2;
    d.kernel.params = {0, 1};
    d.model = {identity};
    b.draw3(d);
    EXPECT_EQ(scene3_steps(*b.finish()), 1u);
  }
  {  // a card that moves
    DescriptionBuilder b;
    b.view(sentinel_view());
    b.card({identity, moved, identity}, S::RadiometricDomain::DisplayReferred, {});
    EXPECT_EQ(scene3_steps(*b.finish()), 3u);
  }
  {  // a lamp that dims, beside a sky that holds
    DescriptionBuilder b;
    b.view(sentinel_view());
    b.environment({1, 1, 1});
    b.lamp({.value = {{{{0, 0, 1}, {}, {1, 1, 1}, 5}, {}}, {0, 1, 1}}});
    const auto d = b.finish();
    EXPECT_EQ(scene3_steps(*d), 3u);
    EXPECT_EQ(moving_steps(*d), 1u);
  }
  // The rich snapshot holds two steps everywhere.
  EXPECT_EQ(scene3_steps(*rich()), 2u);
}

}  // namespace
}  // namespace palladion::scene
