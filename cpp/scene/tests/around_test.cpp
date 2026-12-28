// Which key views a frame's light from all round is found in (src/around.h): where they stand in time, and that a frame
// says the same of them whoever describes it.
#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <random>

#include "around.h"
#include "corpus.h"
#include "palladion/ir/self_check.h"
#include "palladion/scene/bridge.h"
#include "palladion/scene/cutting.h"
#include "palladion/scene/light_keys.h"
#include "palladion/scene/light_scene.h"

namespace palladion::scene::test {
namespace {

/// A floor, a camera above it that looks down, and a sky.
struct Room : Package {
  Spans span{*this, {}};
  std::uint32_t eye, floor, sky = 0;
  explicit Room(bool under_a_sky = true) {
    eye = camera();
    base(eye, P::Translation, constant({0, 0, 10}));
    if (under_a_sky) base(sky = light(0, S::LightKind::Sky), P::Illuminance, constant({1000}));
    floor = thing(0, 0, 0, 20);
  }
  std::uint32_t thing(double x, double y, double z, double size = 1) {
    const auto g = add(solid(), 0, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(g, P::Translation, constant({x, y, z}));
    base(g, P::Scale, constant({size, size, 1}));
    return g;
  }
  S::NodeKindUnion solid() {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(mesh_data({-1, -1, 0, 1, -1, 0, 0, 1, 0}, {0, 1, 2})));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    return k;
  }
  void slide(std::uint32_t n, std::int64_t from, std::int64_t length, std::array<double, 3> a, std::array<double, 3> b) {
    tween(n, P::Translation, span(from, length), constant({a[0], a[1], a[2]}), constant({b[0], b[1], b[2]}));
  }
  std::shared_ptr<const OpenedScene> open(std::int64_t frames) {
    span.finish(frames);
    const auto b = build(*this);
    EXPECT_TRUE(b);
    ir::Diagnostics d;
    auto o = b ? OpenedScene::open(b->file, d) : nullptr;
    EXPECT_TRUE(o) << messages(d);
    return o;
  }
};
std::vector<ir::Hash> keys_of(const Around& a) {
  std::vector<ir::Hash> out;
  for (const KeyView& k : a.keys) out.push_back(k.seen->digest);
  return out;
}
std::vector<std::shared_ptr<const FrameDescription>> all(const std::shared_ptr<const OpenedScene>& o) {
  Worker w(o);
  std::vector<std::shared_ptr<const FrameDescription>> out;
  for (std::int64_t f = 0; f < o->duration(); ++f) {
    ir::Diagnostics d;
    out.push_back(w.describe(f, {1}, d));
    EXPECT_TRUE(out.back() && out.back()->around) << messages(d);
  }
  return out;
}

TEST(SceneAround, ASkyThatCastsNoShadowsIsDarkenedOnlyBesideAFill) {
  for (const bool filled : {false, true}) {
    Room r;
    r.pkg->composition->nodes[r.sky]->kind.AsLight()->casts_shadows = false;
    if (filled) r.light(0, S::LightKind::Fill);
    const auto o = r.open(2);
    ASSERT_TRUE(o);
    ir::Diagnostics d;
    const auto f = Worker(o).describe(0, {}, d);
    ASSERT_TRUE(f) << messages(d);
    EXPECT_EQ(f->around != nullptr, filled);
  }
}

// What glows lights the things beside it with no lamp, no sky and no fill in the scene, by what the build measured: light from all
// round, which things keep off. `late`: from the frame on that it is there.
TEST(SceneAround, AGlowAloneIsLightFromAllRound) {
  for (const bool late : {false, true}) {
    Room r(false);
    const auto panel = r.thing(0, 0, 3, 4);
    r.base(panel, P::Emission, constant({10, 5, 1}));
    if (late) {
      r.base(panel, P::Visible, constant({0}));
      r.tween(panel, P::Visible, r.span(5, 0), constant({1}), constant({1}));
    }
    const auto o = r.open(10);
    ASSERT_TRUE(o);
    Worker w(o);
    for (const std::int64_t f : {0, 4, 5, 9}) {
      ir::Diagnostics d;
      const auto one = w.describe(f, {1}, d);
      ASSERT_TRUE(one) << f << ": " << messages(d);
      const bool lit = !late || f >= 5;
      EXPECT_EQ(one->scene3->sent.places.empty(), !lit) << f;
      ASSERT_EQ(one->around != nullptr, lit) << f;
      if (lit) EXPECT_EQ(one->around->still.size(), 2u) << f;
      const auto whole = w.describe_oracle(f, {1});
      ASSERT_TRUE(whole) << f;
      EXPECT_EQ(whole->digest, one->digest) << f;
    }
    // And with a shutter that opens before the panel is there.
    ir::Diagnostics d;
    EXPECT_TRUE(w.describe(5, {4, 180}, d)) << messages(d);
  }
}

// What a light's own factors make of it: of a lamp the two stand beside its light, and its matte part is what an automatic fill
// sends on; of a sky and a fill the matte part gets its light times the one, what is mirrored times the other, each less what
// the room sends on of the first.
TEST(SceneAround, ALightsPartsAreItsLightTimesEach) {
  const auto described = [](const std::function<void(Room&)>& with) {
    Room r;
    with(r);
    const auto o = r.open(2);
    ir::Diagnostics x;
    auto d = o ? Worker(o).describe(0, {}, x) : nullptr;
    EXPECT_TRUE(d) << messages(x);
    return d;
  };
  const auto times = [](double specular, double diffuse, bool filled) {
    return [=](Room& r) {
      const auto sun = r.light();
      r.base(sun, P::Illuminance, constant({8}));
      for (const auto n : {sun, r.sky}) r.base(n, P::LightSpecular, constant({specular})), r.base(n, P::LightDiffuse, constant({diffuse}));
      r.base(r.sky, P::GroundColor, constant({.2, .5, .6}));
      if (!filled) return;
      auto& l = *r.pkg->composition->nodes[r.light(0, S::LightKind::Fill)]->kind.AsLight();
      l.automatic = true, l.mean_color = std::make_unique<S::Vec3>(.5, .4, .3), l.area = 12, l.middle = std::make_unique<S::Vec3>(0, 0, 1), l.reach = 2;
    };
  };
  for (const bool filled : {false, true}) {
    const auto plain = described(times(1, 1, filled)), parted = described(times(.75, .5, filled)), dark = described(times(0, -1, filled));
    ASSERT_TRUE(plain && parted && dark);
    EXPECT_NE(plain->scene3->hash, parted->scene3->hash);
    EXPECT_EQ(parted->scene3->lamps.at(0).value.at(0).specular, .75f);
    EXPECT_EQ(parted->scene3->lamps.at(0).value.at(0).diffuse, .5f);
    EXPECT_TRUE(dark->scene3->lamps.empty() && dark->scene3->sky.dark() && dark->scene3->fill.dark()) << "of which nothing glints and nothing is matte";
    const SkyValue &all = plain->scene3->sky.at(0), &some = parted->scene3->sky.at(0);
    const FillValue &sent = plain->scene3->fill.at(0), &less = parted->scene3->fill.at(0);
    const std::array<Vec3, 3> whole{all.overhead, all.horizon, all.ground}, matte{some.overhead, some.horizon, some.ground};
    EXPECT_EQ(all.apart, 1) << "told apart wherever it is stated, so that nothing jumps where it starts to move";
    EXPECT_EQ(all.mirrored, whole);
    EXPECT_EQ(sent.mirrored, sent.color);
    for (std::size_t k = 0; k < 3; ++k) {
      // Half of the matte light, so half of what things send on, of which both parts get as much.
      EXPECT_FLOAT_EQ(less.color[k], sent.color[k] / 2);
      EXPECT_EQ(less.mirrored[k], less.color[k]);
      for (std::size_t side = 0; side < 3; ++side) {
        EXPECT_FLOAT_EQ(matte[side][k], whole[side][k] / 2);
        if (filled || whole[side][k] == 0) continue;  // else all of the fill is the sky's
        const double open = double(whole[side][k]) + sent.color[k];
        EXPECT_NEAR(some.mirrored[side][k], std::max(.75 * open - .5 * sent.color[k], 0.), 1e-4 * open);
      }
    }
  }
}

// A surface's gloss is what no snapshot holds: under the self-check such a frame is compared with the description's oracle alone.
TEST(SceneAround, AFrameWithAGlossOfItsOwnIsDescribedUnderTheSelfCheck) {
  ASSERT_TRUE(ir::self_check()) << "ctest sets it";
  for (const P id : {P::Specular, P::Coat, P::Sheen})
    for (const bool moves : {false, true}) {
      Room r;
      const auto as = [&](double v) { return id == P::Sheen ? constant({v, v, v}) : constant({v}); };
      if (moves) r.tween(r.floor, id, r.span(0, 2), as(1), as(.25));
      else r.base(r.floor, id, as(.25));
      const auto o = r.open(3);
      ASSERT_TRUE(o);
      for (std::int64_t f = 0; f < 3; ++f) {
        ir::Diagnostics d;
        EXPECT_TRUE(Worker(o).describe(f, {}, d)) << messages(d);
      }
    }
}

// Of a scene that rests, one key view, whatever else its frames show.
TEST(SceneAround, ARestIsLitOnce) {
  Room s;
  const auto o = s.open(200);
  const auto d = all(o);
  for (const auto& f : d) {
    ASSERT_EQ(f->around->keys.size(), 1u);
    EXPECT_EQ(f->around->hash, d[0]->around->hash);
    EXPECT_EQ(f->digest, d[0]->digest);
  }
}

// A key view where the camera sets off and where it stops, and between them the nearer the faster it goes. A frame stands
// between two by its time.
TEST(SceneAround, KeyViewsStandWhereTheCameraIs) {
  std::size_t before = 0;
  for (const double far : {4., 16.}) {
    Room s;
    s.slide(s.eye, 50, 100, {0, 0, 10}, {far, 0, 10});
    const auto o = s.open(200);
    const auto d = all(o);
    EXPECT_EQ(keys_of(*d[0]->around), keys_of(*d[50]->around));
    EXPECT_EQ(keys_of(*d[151]->around), keys_of(*d[199]->around));
    std::vector<std::int64_t> at;
    for (std::int64_t f = 0; f < 200; ++f) {
      const Around& a = *d[std::size_t(f)]->around;
      EXPECT_EQ(a.keys.size() == 2, a.weight > 0) << f;
      if (a.keys.size() == 1) at.push_back(f);
      if (a.keys.size() == 1 || at.empty()) continue;
      const auto next = std::ranges::find_if(d.begin() + f, d.end(), [&](const auto& e) { return e->around->keys.size() == 1; }) - d.begin();
      EXPECT_FLOAT_EQ(a.weight, float(f - at.back()) / float(next - at.back())) << f;
      EXPECT_EQ(a.keys[0].seen->digest, d[std::size_t(at.back())]->around->keys[0].seen->digest) << f;
      EXPECT_EQ(a.keys[1].seen->digest, d[std::size_t(next)]->around->keys[0].seen->digest) << f;
    }
    const auto moving = std::size_t(std::ranges::count_if(at, [](std::int64_t f) { return f > 50 && f < 150; }));
    EXPECT_GT(moving, before) << far;
    before = moving;
  }
}

// The key frames of its light (light_keys.h) stand anew where a thing starts and stops, and on both sides of what happens at once.
TEST(SceneLightKeys, TheyFollowWhatTheSceneDoes) {
  Room s;
  const auto n = s.thing(-3, 0, 1), lamp = s.light();
  s.slide(n, 60, 60, {-3, 0, 1}, {3, 0, 1});
  s.slide(s.eye, 200, 0, {0, 0, 10}, {9, 0, 10});
  s.tween(lamp, P::Visible, s.span(250, 0), constant({1}), constant({0}));
  const auto o = s.open(300);
  ASSERT_TRUE(o);
  const LightKeys k = LightKeys::of_scene(*o);
  EXPECT_EQ(k.coarsest(), (std::vector<std::int64_t>{0, 75, 91, 107, 120, 200, 250}));
  for (const auto& [frame, key] : {std::pair{59, 0}, {199, 120}, {249, 200}, {299, 250}}) {
    const LightKeysOf of = k.of(frame);
    EXPECT_EQ(of.levels, 1u) << frame;
    EXPECT_EQ(of.at[0], (LightKeysOf::Pair{key, key, 0})) << frame;
  }
}

// Another colour, or another picture over the 3D, is no movement: its light is that of a rest.
TEST(SceneLightKeys, AnotherColourIsARest) {
  Room s;
  s.tween(s.floor, P::BaseColor, s.span(20, 60), constant({1, 0, 0}), constant({0, 0, 1}));
  s.tween(s.light(), P::Illuminance, s.span(20, 60), constant({1}), constant({9}));
  const auto o = s.open(100);
  ASSERT_TRUE(o);
  EXPECT_EQ(LightKeys::of_scene(*o).coarsest(), (std::vector<std::int64_t>{0}));
}

// What is kept of a lamp is how much of it arrives: neither its colour nor its strength, nor what the things look like, is in
// a key, and a lamp that comes on within a key's reach is asked about before it does.
TEST(SceneLightScene, ALampIsInItWhereAFrameNearbyMayBeInItsLight) {
  Room s;
  const auto n = s.thing(-3, 0, 1), lamp = s.light(), bare = s.light();
  s.slide(n, 0, 200, {-3, 0, 1}, {3, 0, 1});
  s.base(lamp, P::Illuminance, constant({0}));
  s.tween(lamp, P::Illuminance, s.span(100, 20), constant({0}), constant({9}));
  s.base(bare, P::Illuminance, constant({0}));
  const auto o = s.open(200);
  ASSERT_TRUE(o);
  LightScenes scenes(o, {1});
  const auto lamps = [&](std::int64_t f) {
    const auto at = scenes.at(f);
    EXPECT_TRUE(at) << f;
    return at ? at->seen->scene3->lamps.size() : 0;
  };
  for (const auto& [frame, many] : {std::pair{0, 0u}, {80, 0u}, {84, 1u}, {96, 1u}, {110, 1u}, {120, 1u}, {190, 1u}}) EXPECT_EQ(lamps(frame), many) << frame;
  const auto &dark = scenes.at(96)->seen->scene3->lamps[0], &lit = scenes.at(190)->seen->scene3->lamps[0];
  EXPECT_TRUE(ir::same_light(dark.value.values[0], lit.value.values[0]));
  EXPECT_EQ(dark.entity, lit.entity);
  EXPECT_NE(dark.entity, 0u);
}

TEST(SceneLightScene, ItHoldsWhatRaysMeetAndNothingElse) {
  Room s;
  s.slide(s.thing(-3, 0, 1), 0, 100, {-3, 0, 1}, {3, 0, 1});
  s.tween(s.floor, P::BaseColor, s.span(20, 60), constant({1, 0, 0}), constant({0, 0, 1}));
  s.tween(s.light(), P::Illuminance, s.span(20, 60), constant({1}), constant({9}));
  Room plain;
  plain.slide(plain.thing(-3, 0, 1), 0, 100, {-3, 0, 1}, {3, 0, 1});
  plain.light();
  const auto o = s.open(100), p = plain.open(100);
  ASSERT_TRUE(o && p);
  LightScenes a(o, {1}), b(p, {1});
  Worker w(o);
  for (const std::int64_t f : {0, 48, 90}) {
    const auto x = a.at(f), y = b.at(f);
    ASSERT_TRUE(x && y) << f;
    EXPECT_EQ(x->seen->digest, y->seen->digest) << f;
    EXPECT_EQ(x->seen->scene3->hash, y->seen->scene3->hash) << f;
    ir::Diagnostics d;
    const auto frame = w.describe(f, {1}, d);
    ASSERT_TRUE(frame);
    EXPECT_EQ(x->seen->scene3->draw_count, frame->scene3->draw_count);
    EXPECT_TRUE(x->seen->around->keys.empty() && x->seen->around->moving.empty()) << f;
    EXPECT_EQ(x->seen->around->still, std::vector<std::uint8_t>(x->seen->scene3->draw_count, 1)) << f;
    EXPECT_EQ(x->seen->scene3->draw(1).entity, frame->scene3->draw(1).entity);
    EXPECT_EQ(a.at(f), x) << "described once";
  }
  EXPECT_EQ(a.made(), 3u);
}

TEST(SceneLightScene, ItIsOfTheMiddleOfAnOpenShutter) {
  Room s;
  s.slide(s.thing(-3, 0, 1), 0, 100, {-3, 0, 1}, {3, 0, 1});
  const auto o = s.open(100);
  ASSERT_TRUE(o);
  const LightScenes open(o, {8, 180}), sharp(o, {1});
  const auto x = [&](const LightScenes& of, std::int64_t f) { return of.at(f)->seen->scene3->draw(1).model.at(0).at[0]; };
  EXPECT_NEAR(x(open, 40), x(sharp, 40) + .25 * (x(sharp, 41) - x(sharp, 40)), 1e-9);
}

// What goes and what comes back between two key frames, whatever these show; and what rests isn't told of.
TEST(SceneLightScene, ItTellsWhatStraysBetweenTwoKeys) {
  Room s;
  const auto slides = s.thing(-3, 0, 1), turns = s.thing(4, 0, 1), blinks = s.thing(0, 4, 1), comes = s.thing(0, -4, 1), sun = s.light();
  s.thing(0, 0, 2);
  const double turn = 2 * std::numbers::pi;
  s.slide(slides, 0, 16, {-3, 0, 1}, {3, 0, 1});
  s.tween(turns, P::Angle, s.span(32, 16), constant({0}), constant({turn}));
  s.base(blinks, P::Visible, constant({0}));
  s.tween(blinks, P::Visible, s.span(70, 0), constant({0}), constant({1}));
  s.tween(blinks, P::Visible, s.span(74, 0), constant({1}), constant({0}));
  s.base(comes, P::Visible, constant({0}));
  s.tween(comes, P::Visible, s.span(88, 0), constant({0}), constant({1}));
  s.tween(sun, P::Rotation, s.span(96, 16), constant({0, 0, 0, 1}), constant({std::sin(turn / 8), 0, 0, std::cos(turn / 8)}));
  const auto o = s.open(200);
  ASSERT_TRUE(o);
  const LightScenes scenes(o, {1});
  const auto one = [&](std::int64_t from, std::int64_t to) {
    const auto all = scenes.between(from, to);
    EXPECT_EQ(all, scenes.between(from, to)) << "worked out once";
    EXPECT_EQ(all->all.size(), 1u) << from;
    return all->all.empty() ? Strays::One{} : all->all[0];
  };
  const Strays::One slid = one(0, 16), turned = one(32, 48), blinked = one(64, 80), swung = one(96, 112);
  EXPECT_EQ(slid.node, slides);
  EXPECT_GE(slid.astray, 3 - 1e-9);  // the middle of its way, or more by as much as the rules over intervals add
  EXPECT_LT(slid.astray, 4.5);
  EXPECT_EQ(turned.node, turns);
  EXPECT_GE(turned.astray, 2 * std::sqrt(2) - 1e-9) << "its ends show it at one place, and its far corner went about it";
  EXPECT_LT(turned.astray, 6);
  EXPECT_EQ(blinked.node, blinks);
  EXPECT_TRUE(std::isinf(blinked.astray));
  EXPECT_FALSE(blinked.why.empty());
  EXPECT_TRUE(scenes.between(80, 95)->all.empty()) << "what comes and rests is where the second end shows it";
  EXPECT_TRUE(swung.lamp);
  EXPECT_GE(swung.astray, 2 * std::sin(turn / 16) - 1e-9);
  EXPECT_TRUE(scenes.between(120, 136)->all.empty());
  EXPECT_EQ(scenes.between(120, 136)->most(), 0);
}

// A frame's picture is made from its key instants too, so they are in its name: by what they show, for an edit to leave all others.
TEST(SceneLightScene, AFrameIsNamedByWhatItReadsOfOthers) {
  const double turn = 2 * std::numbers::pi;
  const auto film = [&](double turned, double swung) {
    Room s;
    const auto slides = s.thing(-3, 0, 1), turns = s.thing(4, 0, 1), later = s.thing(0, 4, 1), sun = s.light();
    s.slide(slides, 0, 64, {-3, 0, 1}, {3, 0, 1});
    s.tween(turns, P::Angle, s.span(32, 16), constant({0}), constant({turned}));
    s.slide(later, 128, 32, {0, 4, 1}, {0, 5, 1});
    // A lamp and no thing: how far a surface asks round itself goes by where things are in the whole film.
    s.tween(sun, P::Rotation, s.span(128, 32), constant({0, 0, 0, 1}), constant({std::sin(swung / 2), 0, 0, std::cos(swung / 2)}));
    return s.open(240);
  };
  const auto o = film(0, .5), farther = film(0, .8), round = film(turn, .5);
  ASSERT_TRUE(o && farther && round);
  const auto a = LightScenes::of(o, {1}), b = LightScenes::of(farther, {1}), c = LightScenes::of(round, {1});
  EXPECT_EQ(a, LightScenes::of(o, {1})) << "one for all who hold it";
  EXPECT_NE(a, LightScenes::of(o, {8, 180}));
  for (const std::int64_t f : {0, 5, 40, 63, 100}) EXPECT_EQ(a->name(f), b->name(f)) << f << ": what is edited is seconds away";
  for (const std::int64_t f : {130, 150, 200}) EXPECT_NE(a->name(f), b->name(f)) << f;
  EXPECT_EQ(a->name(5), c->name(5));
  EXPECT_EQ(a->at(32)->seen->digest, c->at(32)->seen->digest);
  EXPECT_NE(a->name(33), c->name(33)) << "both of its keys may show the same: something went by between them";
  EXPECT_NE(a->name(5), a->name(6)) << "the same two keys, not as far between them";
  EXPECT_EQ(a->name(180), a->name(230)) << "a rest";
  EXPECT_NE(a->name(100), a->name(230));
}

// What moves for a while is still before and after: the key views of the rests hold it, those of its move do not, and a
// frame of the move says where it is.
TEST(SceneAround, AThingIsStillWhileItRests) {
  Room s;
  const auto n = s.thing(-3, 0, 1);
  s.slide(n, 60, 60, {-3, 0, 1}, {3, 0, 1});
  const auto d = all(s.open(180));
  const auto held = [&](std::size_t f) { return d[f]->around->keys.at(0).seen->scene3->draw_count; };
  EXPECT_EQ(held(0), 2u);
  EXPECT_EQ(held(90), 1u);
  EXPECT_EQ(held(179), 2u);
  EXPECT_TRUE(d[0]->around->moving.empty());
  ASSERT_EQ(d[90]->around->moving.size(), 1u);
  EXPECT_EQ(d[90]->around->still, (std::vector<std::uint8_t>{1, 0}));
  EXPECT_LT(d[60]->around->moving.at(0).loose, .05) << "it was still a frame ago";
  EXPECT_LT(d[119]->around->moving[0].loose, .05) << "and is in a frame";
  EXPECT_EQ(d[90]->around->moving[0].loose, 1);
  EXPECT_NE(d[0]->around->keys[0].seen->digest, d[179]->around->keys[0].seen->digest) << "it stands elsewhere";
}

enum class Moves { Nothing, Place, Picture };
/// A floor and a thing with an image on it, all of whose texels say `value`, which goes over it from frame 60 to 120; or with a video
/// that plays then (Moves::Picture).
std::vector<std::shared_ptr<const FrameDescription>> with_image(S::SurfaceMapKind kind, std::uint8_t value, Moves moves) {
  Room s;
  const auto n = s.thing(-3, 0, 1);
  flatbuffers::FlatBufferBuilder fb;
  const std::vector<double> p{-1, -1, 0, 1, -1, 0, 0, 1, 0}, uv{0, 0, 1, 0, 0, 1};
  const std::vector<std::uint32_t> at{0, 1, 2};
  fb.Finish(S::CreateMeshDataDirect(fb, &p, nullptr, &uv, &at));
  S::MeshResourceT m;
  m.data = std::make_unique<S::ResourceRef>(s.ref({fb.GetBufferPointer(), fb.GetBufferPointer() + fb.GetSize()}));
  s.pkg->composition->nodes[n]->kind.AsSurface()->source.Set(std::move(m));
  S::ImagePaintT i;
  if (moves == Moves::Picture) i.footage = s.footage();
  else i.data = std::make_unique<S::ResourceRef>(s.ref(image_data(2, 1, std::vector<std::uint8_t>(8, value))));
  const auto video = i.footage;
  S::NodeKindUnion q;
  q.Set(std::move(i));
  auto map = std::make_unique<S::SurfaceMapT>();
  map->kind = kind;
  map->paint = std::make_unique<S::PaintUseT>();
  map->paint->node = s.add(std::move(q), 0, "ImagePaint");
  const auto image = map->paint->node;
  auto& to = *s.pkg->composition->nodes[n]->kind.AsSurface();
  to.maps.push_back(std::move(map));
  if (kind == S::SurfaceMapKind::Cut) to.cut = .5;
  if (moves == Moves::Place) s.slide(image, 60, 60, {0, 0, 0}, {1, 0, 0});
  if (moves == Moves::Picture) s.base(video, P::SampleTime, constant({0})), s.tween(video, P::SampleTime, s.span(60, 60), constant({0}), constant({1}));
  return all(s.open(180));
}

// A thing is still where what lets light through it is: holes that wander over it move it, another picture does not.
TEST(SceneAround, HolesThatWanderMoveAThing) {
  for (const auto kind : {S::SurfaceMapKind::Cut, S::SurfaceMapKind::Color}) {
    const auto d = with_image(kind, 200, Moves::Place);
    EXPECT_EQ(d[0]->around->still, (std::vector<std::uint8_t>{1, 1}));
    EXPECT_EQ(d[90]->around->still, (std::vector<std::uint8_t>{1, kind == S::SurfaceMapKind::Color}));
    if (kind == S::SurfaceMapKind::Color) EXPECT_EQ(keys_of(*d[90]->around), keys_of(*d[0]->around)) << "a colour that wanders is another key view";
  }
}

// So does a video whose alpha cuts the thing out, while it plays: each of its frames is another shape.
TEST(SceneAround, AVideoOfHolesMovesAThingWhileItPlays) {
  for (const auto kind : {S::SurfaceMapKind::Cut, S::SurfaceMapKind::Color}) {
    const auto d = with_image(kind, 200, Moves::Picture);
    for (const std::size_t f : {0u, 179u}) EXPECT_EQ(d[f]->around->still, (std::vector<std::uint8_t>{1, 1})) << f;
    EXPECT_EQ(d[90]->around->still, (std::vector<std::uint8_t>{1, kind == S::SurfaceMapKind::Color}));
  }
}

// Nor is a body still while its cutter moves, for it changes its shape; where both rest, a key view has them. A frame drawn
// alone says what the film's does (AFrameSaysTheSameWhoeverDescribesIt).
TEST(SceneAround, ACutterThatSweepsMovesItsBody) {
  for (const bool names : {true, false}) {
    Room s;
    const auto n = s.thing(-3, 0, 1);
    S::NodeKindUnion k;
    k.Set(S::CutterT{});
    const auto cutter = s.add(std::move(k), 0, "HalfSpace");
    s.base(cutter, P::Translation, constant({0, 0, 3}));
    s.slide(cutter, 60, 60, {0, 0, 3}, {0, 0, 1});
    if (names) s.pkg->composition->nodes[n]->cut_by = {cutter};
    const auto o = s.open(180);
    const auto d = all(o);
    EXPECT_EQ(d[0]->around->still, (std::vector<std::uint8_t>{1, 1}));
    EXPECT_EQ(d[90]->around->still, (std::vector<std::uint8_t>{1, !names}));
    EXPECT_EQ(d[179]->around->still, (std::vector<std::uint8_t>{1, 1}));
    EXPECT_EQ(keys_of(*d[0]->around) == keys_of(*d[179]->around), !names);
    const auto& seen = *d[0]->around->keys.at(0).seen->scene3;
    ASSERT_EQ(seen.cutters.size(), 1u);
    EXPECT_EQ(seen.draw(1).cut_by, names ? std::vector<std::uint32_t>{0} : std::vector<std::uint32_t>{});
    ir::Diagnostics why;
    EXPECT_EQ(Worker(o).describe(90, {1}, why)->digest, d[90]->digest);
  }
}

// A cutter that goes along with its body, through a tree that turns and moves, lies in it the same in every frame, to far less
// than binary32 tells; one that slides ever so slowly is seen to.
TEST(SceneCutters, WhatGoesAlongLiesTheSame) {
  for (const bool slides : {false, true}) {
    Room s;
    const auto car = s.group(), n = s.thing(300, 20, 1);
    auto& nodes = s.pkg->composition->nodes;
    nodes[n]->parent = std::int32_t(car);
    s.base(car, P::Scale, constant({.37, .37, .37}));
    s.tween(car, P::Rotation, s.span(0, 60), constant({0, 0, 0, 1}), constant({0, 0, 1, 0}));
    s.tween(car, P::Translation, s.span(60, 60), constant({0, 0, 0}), constant({900, 5, 0}));
    S::NodeKindUnion k;
    k.Set(S::CutterT{});
    const auto cutter = s.add(std::move(k), n, "HalfSpace");
    s.base(cutter, P::Rotation, constant({.5, .5, .5, .5}));
    if (slides) s.slide(cutter, 0, 120, {0, 0, 0}, {.0001, 0, 0});
    nodes[n]->cut_by = {cutter};
    const auto o = s.open(120);
    Worker w(o);
    std::optional<CutterPlace> first;
    for (std::int64_t f = 0; f < 120; f += 7) {
      ir::Diagnostics why;
      const auto d = w.describe(f, {2}, why);
      ASSERT_TRUE(d) << messages(why);
      const Draw3& body = d->scene3->draw(1);
      const auto now = into_cutter(d->scene3->cutters[0], body, 0);
      ASSERT_TRUE(now);
      if (!first) first = now;
      EXPECT_EQ(cutters_slide(*d), slides) << f;
      for (std::size_t i = 0; i < 12 && !slides; ++i) EXPECT_NEAR((*now)[i], (*first)[i], 1e-12) << f << ", " << i;
    }
  }
}

// Of a body that several surfaces bound each changes the cut faces that the first has.
TEST(SceneAround, APartThatMovesMovesItsBody) {
  for (const bool joined : {true, false}) {
    Room s;
    const auto first = s.thing(-3, 0, 1), second = s.thing(-3, 0, 2);
    S::NodeKindUnion k;
    k.Set(S::CutterT{});
    const auto cutter = s.add(std::move(k), 0, "HalfSpace");
    auto& nodes = s.pkg->composition->nodes;
    for (const auto n : {first, second}) nodes[n]->cut_by = {cutter}, nodes[n]->kind.AsSurface()->double_sided = false;
    nodes[first]->kind.AsSurface()->body = true;
    if (joined) nodes[second]->kind.AsSurface()->body_with = first;
    s.slide(second, 60, 60, {-3, 0, 2}, {-3, 0, 3});
    const auto d = all(s.open(180));
    EXPECT_EQ(d[90]->around->still, (std::vector<std::uint8_t>{1, !joined, 0}));
    EXPECT_EQ(d[179]->around->still, (std::vector<std::uint8_t>{1, 1, 1}));
    // What has no face where it is cut shows its inside, whatever its material says.
    for (const std::uint32_t n : {1u, 2u}) EXPECT_EQ(d[90]->scene3->draw(n).double_sided, n == 2 && !joined);
  }
}

// An edit of a colour lights no key view again; one of a hole does.
TEST(SceneAround, AnotherColourIsNoOtherKeyView) {
  for (const auto kind : {S::SurfaceMapKind::Cut, S::SurfaceMapKind::Color}) {
    const auto a = with_image(kind, 200, Moves::Nothing), b = with_image(kind, 60, Moves::Nothing);
    EXPECT_NE(a[0]->digest, b[0]->digest);
    EXPECT_EQ(keys_of(*a[0]->around) == keys_of(*b[0]->around), kind == S::SurfaceMapKind::Color);
  }
}

// A key view costs many frames' time, so whatever changes, however often, there is none for each frame of it: things that come
// one after another, a book whose leaf is another surface in every frame, a camera that goes in jerks, one that leaps about.
TEST(SceneAround, NothingAsksForAKeyViewInEveryFrame) {
  for (const int what : {0, 1, 2, 3}) {
    Room s;
    for (std::int64_t k = 0; k < 90; ++k) {
      if (what == 0) s.slide(s.thing(double(k % 10), double(k / 10), 1), 30 + k, 20, {double(k % 10), 0, -5}, {double(k % 10), 0, 1});
      if (what == 1)
        for (int i = 0; i < 4; ++i) {
          const auto n = s.thing(i, 0, 1);
          s.base(n, P::Visible, constant({0}));
          s.tween(n, P::Visible, s.span(30 + k, 1), constant({1}), constant({1}));
          s.tween(n, P::Visible, s.span(31 + k, 1), constant({0}), constant({0}));
        }
      if (what == 2 && k % 2 == 0) s.slide(s.eye, 30 + k, 1, {double(k), 0, 10}, {double(k + 2), 0, 10});
      if (what == 3) s.slide(s.eye, 30 + k, 1, {k % 2 ? 0. : 40., 0, 10}, {k % 2 ? 40. : 0., 0, 10});
    }
    const auto d = all(s.open(150));
    std::size_t made = 0;
    std::vector<ir::Hash> had;
    for (const auto& f : d) {
      const auto now = keys_of(*f->around);
      for (const ir::Hash& h : now) made += std::ranges::find(had, h) == had.end();
      had = now;
    }
    EXPECT_GE(made, 1u) << what;
    EXPECT_LE(made, 150u / 12 + (what == 3 ? 150u / 12 : 0) + 3) << what;
  }
}

// A cut costs key views, so what moves in many short parts, one after another, does not cut the scene at each.
TEST(SceneAround, ShortRestsAreNotStretchesOfTheirOwn) {
  Room s;
  const auto n = s.thing(0, 0, 1);
  for (std::int64_t k = 0; k < 20; ++k) s.slide(n, 60 + 6 * k, 3, {double(k), 0, 1}, {double(k + 1), 0, 1});
  const auto d = all(s.open(240));
  std::vector<ir::Hash> seen;
  for (const auto& f : d)
    for (const ir::Hash& h : keys_of(*f->around))
      if (std::ranges::find(seen, h) == seen.end()) seen.push_back(h);
  EXPECT_LE(seen.size(), 4u);
}

// Frames that follow one another and are alike say the same, so that it is all one which of them is drawn for all: in the
// middle of a rest too short to be a stretch of its own, and at a stretch's end.
TEST(SceneAround, FramesThatAreAlikeSayTheSame) {
  Room s;
  const auto n = s.thing(-3, 0, 1);
  for (std::int64_t k = 0; k < 4; ++k) s.slide(n, 60 + 50 * k, 40, {double(k), 0, 1}, {double(k + 1), 0, 1});
  s.slide(s.eye, 20, 20, {0, 0, 10}, {2, 0, 10});
  const auto o = s.open(300);
  for (const int steps : {1, 8}) {
    eval::Shutter shutter;
    shutter.steps = steps;
    Worker w(o);
    std::size_t rests = 0;
    for (const auto& run : o->runs(0, 300, shutter)) {
      ir::Diagnostics x;
      const auto first = w.describe(run.first, shutter, x);
      ASSERT_TRUE(first && first->around) << messages(x);
      rests += run.length > 5 && !first->around->moving.empty();
      for (std::int64_t f = run.first; f < run.first + run.length; ++f) EXPECT_EQ(w.describe(f, shutter, x)->digest, first->digest) << f << ", " << steps;
    }
    EXPECT_GT(rests, 0u) << "a thing rests in a stretch in which it moves";
  }
}

// The same words from every worker, in any order, and from the evaluator's own snapshots.
TEST(SceneAround, AFrameSaysTheSameWhoeverDescribesIt) {
  Room s;
  s.slide(s.eye, 20, 100, {0, 0, 10}, {9, 4, 8});
  s.slide(s.thing(-3, 0, 1), 70, 40, {-3, 0, 1}, {3, 0, 1});
  const auto o = s.open(150);
  const auto d = all(o);
  std::vector<std::int64_t> order(150);
  for (std::size_t k = 0; k < order.size(); ++k) order[k] = std::int64_t(k);
  std::ranges::shuffle(order, std::mt19937(5));
  Worker w(o);
  for (const std::int64_t f : order) {
    ir::Diagnostics x;
    const auto again = w.describe(f, {1}, x);
    ASSERT_TRUE(again && again->around);
    EXPECT_EQ(again->around->hash, d[std::size_t(f)]->around->hash) << f;
    EXPECT_EQ(again->digest, d[std::size_t(f)]->digest) << f;
    EXPECT_EQ(keys_of(*again->around), keys_of(*d[std::size_t(f)]->around)) << f;
    if (f % 10 == 0) EXPECT_EQ(w.describe_oracle(f, {1})->digest, again->digest) << f;
  }
}

// Glass is what is never opaque, however it comes and goes; a thing that only fades is not, and nothing opaque is.
TEST(SceneAround, GlassIsWhatIsNeverOpaque) {
  Room s;
  const auto fades = [&](std::uint32_t n, double to) { s.tween(n, P::Opacity, s.span(20, 40), constant({0}), constant({to})); };
  std::map<std::uint32_t, bool> want;  // by entity, one more than the node
  const auto pane = s.thing(0, 0, 1), late = s.thing(0, 0, 2), solid = s.thing(0, 0, 3), inside = s.thing(0, 0, 4), covered = s.thing(0, 0, 5);
  s.base(pane, P::Opacity, constant({.3})), want[pane + 1] = true;
  fades(late, .4), s.base(late, P::Opacity, constant({.4})), want[late + 1] = true;
  fades(solid, 1.25), want[solid + 1] = false;  // past one, as an overshooting ease goes: opaque there
  // Below one that fades, by its own.
  s.pkg->composition->nodes[inside]->parent = std::int32_t(solid), s.base(inside, P::Opacity, constant({.5})), want[inside + 1] = true;
  s.pkg->composition->nodes[covered]->parent = std::int32_t(solid), want[covered + 1] = false;
  const auto o = s.open(80);
  Worker w(o);
  for (const std::int64_t f : {40, 70}) {
    ir::Diagnostics x;
    const auto d = w.describe(f, {1}, x);
    ASSERT_TRUE(d) << messages(x);
    std::size_t clear = 0;
    d->scene3->each_draw([&](std::uint32_t, const Draw3& draw) {
      clear += draw.translucent;
      EXPECT_EQ(draw.translucent, draw.material.base_color[3] < 1) << f << ": " << draw.entity;
      EXPECT_LE(draw.material.base_color[3], 1) << f << ": " << draw.entity;
      EXPECT_EQ(draw.glass, draw.translucent && want.at(draw.entity)) << f << ": " << draw.entity;
    });
    EXPECT_EQ(clear, f == 40 ? 5u : 3u);
    const auto back = describe_snapshot(to_snapshot(*d), x);
    ASSERT_TRUE(back) << messages(x);
    ASSERT_EQ(back->scene3->draw_count, d->scene3->draw_count);
    d->scene3->each_draw([&](std::uint32_t i, const Draw3& draw) { EXPECT_EQ(back->scene3->draw(i).glass, draw.glass) << f << ": " << draw.entity; });
  }
}

}  // namespace
}  // namespace palladion::scene::test
