// A small film with all of its light, through the frame loop: a frame is the same bytes however its sum is cut, whatever comes
// between and wherever it was stopped; and white things in even light can't be told from it.
#include <algorithm>
#include <cmath>
#include <set>
#include <thread>

#include "frames.h"
#include "palladion/gpu/testkit.h"
#include "table_build.h"

namespace palladion::render::traced::test {
namespace {
namespace tk = gpu::testkit;
namespace S = schema;
using eval::test::constant;
S::ValueUnion scene_expr(std::vector<std::uint32_t> of) { return eval::test::expr(std::move(of)); }
using P = schema::PropertyId;
using U = std::uint32_t;

struct Film : eval::test::Rows {
  U block(std::array<double, 3> at, std::array<double, 3> half, std::array<double, 3> color, double opacity = 1, U parent = 0) {
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? 1 : -1);
    const std::vector<U> t{0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(p, t)));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const auto n = add(std::move(k), parent, "Mesh", S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    base(n, P::Translation, constant({at[0], at[1], at[2]}));
    base(n, P::Scale, constant({half[0], half[1], half[2]}));
    base(n, P::BaseColor, constant({color[0], color[1], color[2]}));
    if (opacity < 1) base(n, P::Opacity, constant({opacity}));
    return n;
  }
  /// A block whose corners are where it stands, so that those of one frame lie in one structure.
  U slab(std::array<double, 3> at, std::array<double, 3> half, std::array<double, 3> color, bool casts) {
    const U n = block({0, 0, 0}, {1, 1, 1}, color);
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (int a = 0; a < 3; ++a) p.push_back(at[a] + ((k >> a & 1) ? half[a] : -half[a]));
    const std::vector<U> t{0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(p, t)));
    auto& surface = *pkg->composition->nodes[n]->kind.AsSurface();
    surface.source.Set(std::move(m)), surface.casts_shadows = casts;
    return n;
  }
  std::shared_ptr<const scene::OpenedScene> done() {
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
  /// A sun, a sky and a fill, which all the light stands for; a floor, a wall, something seen through, something that slides.
  std::shared_ptr<const scene::OpenedScene> room() {
    const auto eye = camera();
    base(eye, P::Translation, constant({-1, 0, 9}));
    base(eye, P::ExposureEv100, constant({0}));
    base(light(), P::Illuminance, constant({2}));
    const auto sky = light(0, S::LightKind::Sky), fill = light(0, S::LightKind::Fill);
    base(sky, P::LightColor, constant({.4, .6, 1})), base(sky, P::HorizonColor, constant({.7, .8, 1})), base(sky, P::GroundColor, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({1})), base(fill, P::Illuminance, constant({.3}));
    block({0, 0, -.5}, {8, 6, .5}, {.7, .7, .7});
    block({0, 2, 1}, {6, .2, 1}, {.5, .6, .7});
    block({2, .6, .6}, {.4, .5, .6}, {.3, .5, .8}, .5);
    const auto mover = block({-1, .4, .7}, {.6, .6, .7}, {.8, .4, .2});
    const auto slide = frames(12);
    t().root = par({slide});
    tween(mover, P::Translation, slide, constant({-1, .4, .7}), constant({.6, .2, .7}));
    return done();
  }
  /// Rough white things under light that is the same from every side: one, many that light each other, or a room about the eye, which
  /// lets that light in by a twentieth of what bounds it.
  enum class Even { One, Many, Room };
  std::shared_ptr<const scene::OpenedScene> even(Even what) {
    const auto eye = camera();
    base(eye, P::Translation, constant({0, 0, what == Even::Room ? 2.9 : 9.}));
    base(eye, P::ExposureEv100, constant({0}));
    const auto sky = light(0, S::LightKind::Sky);
    for (const P p : {P::LightColor, P::HorizonColor, P::GroundColor}) base(sky, p, constant({.2, .3, .4}));
    base(sky, P::Illuminance, constant({1}));
    std::vector<U> things{block({0, 0, -.5}, {12, 9, .5}, {1, 1, 1})};
    if (what == Even::Room)
      for (const double side : {-1., 1.})
        for (const auto& [at, half] : {std::pair<std::array<double, 3>, std::array<double, 3>>{{2.1 * side, 0, 1.5}, {.1, 2.2, 1.6}}, {{0, 2.1 * side, 1.5}, {2.2, .1, 1.6}}, {{1.35 * side, 0, 3.1}, {.85, 2.2, .1}}})
          things.push_back(block(at, half, {1, 1, 1}));
    if (what == Even::Many)
      for (int k = 0; k < 6; ++k) things.push_back(block({-3.5 + 1.4 * k, .4 * (k % 3) - .4, .5 + .1 * k}, {.45, .6, .5 + .1 * k}, {1, 1, 1}));
    for (const U n : things) base(n, P::Roughness, constant({1}));
    if (what == Even::Room)  // gloss gives back a thousandth more than all, and twenty times that here
      for (const U n : things) base(n, P::Specular, constant({0}));
    t().root = par({frames(2)});
    return done();
  }
  /// Two blocks over a floor, seen from above, under a sun that leans by half a right angle and has nothing to do with the left one.
  std::shared_ptr<const scene::OpenedScene> sided() {
    eye_above();
    const auto sun = light();
    base(sun, P::Illuminance, constant({3}));
    base(sun, P::Rotation, constant({std::sin(M_PI / 8), 0, 0, std::cos(M_PI / 8)}));
    block({0, 0, -.5}, {12, 9, .5}, {.7, .7, .7});
    const U left = block({-2, 0, 1}, {.6, .6, .2}, {.7, .7, .7});
    block({2, 0, 1}, {.6, .6, .2}, {.7, .7, .7});
    auto& of = *pkg->composition->nodes[sun]->kind.AsLight();
    of.lights = std::make_unique<S::ThingsT>(), of.lights->but = {left};
    t().root = par({frames(2)});
    return done();
  }
  /// Three blocks in a row over a floor, of one structure as an eye sees them: the middle one throws no shadow and isn't in the sun's way.
  std::shared_ptr<const scene::OpenedScene> grouped() {
    eye_above();
    const auto sun = light();
    base(sun, P::Illuminance, constant({3}));
    base(sun, P::Rotation, constant({std::sin(M_PI / 8), 0, 0, std::cos(M_PI / 8)}));
    slab({0, 0, -.5}, {12, 9, .5}, {.7, .7, .7}, false);
    slab({-3, 0, 1}, {.6, .6, .2}, {.7, .7, .7}, true);
    const U middle = slab({0, 0, 1}, {.6, .6, .2}, {.7, .7, .7}, false);
    slab({3, 0, 1}, {.6, .6, .2}, {.7, .7, .7}, true);
    auto& of = *pkg->composition->nodes[sun]->kind.AsLight();
    of.casts = std::make_unique<S::ThingsT>(), of.casts->but = {middle};
    t().root = par({frames(2)});
    return done();
  }
  /// Before a black wall a thing that glows and goes from left to right by six metres while half a frame is open.
  std::shared_ptr<const scene::OpenedScene> glides(double light = .8) {
    eye_above();
    base(block({0, 0, -1.5}, {12, 9, .5}, {0, 0, 0}), P::Specular, constant({0}));
    const U glows = block({-6, 0, 0}, {.5, 2, .1}, {0, 0, 0});
    base(glows, P::Emission, constant({light, light, light}));
    const auto way = frames(1);
    t().root = par({way, frames(2)});
    tween(glows, P::Translation, way, constant({-6, 0, 0}), constant({6, 0, 0}));
    return done();
  }
  /// A sheet over a floor that turns while the shutter is open, as a thing does or by its own formula, under a sun that it turns to.
  std::shared_ptr<const scene::OpenedScene> turns(bool formula, double fast) {
    eye_above();
    const auto sun = light();
    base(sun, P::Illuminance, constant({4})), base(sun, P::Rotation, constant({0, std::sin(.7), 0, std::cos(.7)}));
    block({0, 0, -4.5}, {12, 9, .5}, {.7, .7, .7});
    const auto x = b.param(0) * 6.0 - 3.0, y = b.param(1) * 2.0 - 2.0, angle = b.time() * fast;
    const U sheet = formula ? surface(0, x * eval::cos(angle), y, x * eval::sin(angle) * -1.0, 2) : surface(0, x, y, b.constant(0), 2);
    pkg->composition->nodes[sheet]->kind.AsSurface()->double_sided = true;
    base(sheet, P::BaseColor, constant({.8, .5, .3}));
    if (!formula) base(sheet, P::Rotation, scene_expr({b.constant(0).id, eval::sin(angle * .5).id, b.constant(0).id, eval::cos(angle * .5).id}));
    t().root = par({frames(2)});
    return done();
  }
  /// A lamp within a closed box over a floor, which it stands in or not.
  std::shared_ptr<const scene::OpenedScene> boxed(bool stands) {
    eye_above();
    const auto bulb = light(0, S::LightKind::Ball);
    base(bulb, P::Translation, constant({0, 0, 1})), base(bulb, P::LampRadius, constant({.05})), base(bulb, P::Power, constant({200}));
    block({0, 0, -.5}, {12, 9, .5}, {.7, .7, .7});
    const U box = block({0, 0, 1}, {.3, .3, .3}, {.7, .7, .7});
    if (stands) pkg->composition->nodes[bulb]->kind.AsLight()->stands_in = box;
    t().root = par({frames(2)});
    return done();
  }
  /// A lamp to the left of a wall that a higher one faces: the floor between them has light from that one alone. `sends`: what a scene says of
  /// how much surfaces send on (Scene.fill_light), below 0 nothing.
  std::shared_ptr<const scene::OpenedScene> between(double sends, double power) {
    eye_above();
    const auto lamp = light(0, S::LightKind::Ball);
    base(lamp, P::Translation, constant({-3, 0, 2.5})), base(lamp, P::LampRadius, constant({.05})), base(lamp, P::Power, constant({power}));
    if (sends >= 0) {
      const auto fill = light(0, S::LightKind::Fill);
      auto& of = *pkg->composition->nodes[fill]->kind.AsLight();
      of.automatic = true, of.mean_color = std::make_unique<S::Vec3>(.5, .5, .5), of.area = 200, of.middle = std::make_unique<S::Vec3>(0, 0, 0), of.reach = 15;
      base(fill, P::Illuminance, constant({sends}));
    }
    // Without gloss: what is mirrored counts as it is.
    for (const U n : {block({0, 0, -.5}, {12, 9, .5}, {.8, .8, .8}), block({0, 0, .6}, {.1, 4, .6}, {.8, .8, .8}), block({4, 0, 1.5}, {.1, 4, 1.5}, {.8, .8, .8})}) base(n, P::Specular, constant({0}));
    t().root = par({frames(2)});
    return done();
  }
  /// A plate that glows over a floor in the dark, and lights that by so many times what is seen of it.
  std::shared_ptr<const scene::OpenedScene> glowing(double light, double others) {
    eye_above();
    base(block({0, 0, -.5}, {12, 9, .5}, {.8, .8, .8}), P::Specular, constant({0}));
    const U plate = block({0, 0, 1}, {1, 1, .1}, {0, 0, 0});
    base(plate, P::Emission, constant({light, light, light}));
    pkg->composition->nodes[plate]->kind.AsSurface()->lights_others = others;
    t().root = par({frames(2)});
    return done();
  }
  /// A floor under a sky, and between them a black plate that keeps light out, one that doesn't, a white one that keeps its own colour, or none.
  enum class Plate { None, Casts, Doesnt, Shown };
  std::shared_ptr<const scene::OpenedScene> under(Plate what) {
    eye_above();
    const auto sky = light(0, S::LightKind::Sky);
    for (const P p : {P::LightColor, P::HorizonColor, P::GroundColor}) base(sky, p, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({1}));
    base(block({0, 0, -.5}, {12, 9, .5}, {.8, .8, .8}), P::Specular, constant({0}));
    if (what != Plate::None) {
      const double paint = what == Plate::Shown ? .9 : 0;
      const U plate = block({0, 0, 1}, {2, 2, .05}, {paint, paint, paint});
      base(plate, P::Specular, constant({0})), base(plate, P::Roughness, constant({1}));
      pkg->composition->nodes[plate]->kind.AsSurface()->casts_shadows = what == Plate::Casts;
      if (what == Plate::Shown) pkg->composition->nodes[plate]->domain = S::RadiometricDomain::DisplayReferred;
    }
    t().root = par({frames(2)});
    return done();
  }
  /// On the left a thing that only mirrors, on the right one that only scatters, under a ball or a sky that gives each part its own share.
  std::shared_ptr<const scene::OpenedScene> parted(bool sky, double matte, double mirrored) {
    eye_above();
    const auto lamp = light(0, sky ? S::LightKind::Sky : S::LightKind::Ball);
    if (sky) {
      for (const P p : {P::LightColor, P::HorizonColor, P::GroundColor}) base(lamp, p, constant({.3, .3, .3}));
      base(lamp, P::Illuminance, constant({1}));
    } else {
      base(lamp, P::Translation, constant({0, 0, 12})), base(lamp, P::LampRadius, constant({2})), base(lamp, P::Power, constant({4000}));
    }
    base(lamp, P::LightDiffuse, constant({matte})), base(lamp, P::LightSpecular, constant({mirrored}));
    const U metal = block({-2, 0, 0}, {1.2, 1.2, .1}, {.7, .7, .7}), chalk = block({2, 0, 0}, {1.2, 1.2, .1}, {.7, .7, .7});
    base(metal, P::Metalness, constant({1})), base(metal, P::Roughness, constant({.6}));
    base(chalk, P::Roughness, constant({.6})), base(chalk, P::Specular, constant({0}));
    t().root = par({frames(2)});
    return done();
  }
  /// Before a black wall a pane that glows, of which an eighth is met, a plate that glows as much as is seen of the pane, and a line that glows, a fifth of a
  /// pixel wide where a metre is ten.
  std::shared_ptr<const scene::OpenedScene> bright() {
    eye_above();
    const auto glows = [&](U n, double light) { base(n, P::Specular, constant({0})), base(n, P::Emission, constant({light, light, light})); };
    glows(block({0, 0, -1.5}, {12, 9, .5}, {0, 0, 0}), 0);
    glows(block({-3, 0, 0}, {1, 1, .01}, {0, 0, 0}, .125), 6.4);
    glows(block({3, 0, 0}, {1, 1, .01}, {0, 0, 0}), .125 * 6.4 * (1 + .875));  // the pane has two sides
    glows(block({.05, 0, -.01}, {.01, 2, .01}, {0, 0, 0}), 50);
    t().root = par({frames(2)});
    return done();
  }
  /// Three blocks over a floor, each with a colour, a metalness, a roughness and a glow of its own: as three things, or as copies of one.
  std::shared_ptr<const scene::OpenedScene> three(bool copies) {
    using eval::test::Kind;
    eye_above();
    const auto sun = light();
    base(sun, P::Illuminance, constant({2})), base(sun, P::Rotation, constant({std::sin(.3), 0, 0, std::cos(.3)}));
    block({0, 0, -.5}, {12, 9, .5}, {.7, .7, .7});
    const std::vector<double> places{-2.5, 0, .75, 0, .5, .75, 2.5, -.5, .75};
    const std::vector<float> colours{.8f, .1f, .1f, .2f, .7f, .2f, .3f, .3f, .9f}, metal{0, .5f, 1}, rough{1, .6f, .3f}, glow{0, 0, 0, .6f, .2f, 0, 0, 0, .1f};
    const std::array<double, 3> half{.6, .8, .3};
    if (!copies) {
      for (std::size_t k = 0; k < 3; ++k) {
        const U n = block({places[3 * k], places[3 * k + 1], places[3 * k + 2]}, half, {colours[3 * k], colours[3 * k + 1], colours[3 * k + 2]});
        base(n, P::Metalness, constant({metal[k]})), base(n, P::Roughness, constant({rough[k]}));
        base(n, P::Emission, constant({glow[3 * k], glow[3 * k + 1], glow[3 * k + 2]}));
      }
    } else {
      const U rows = table(3);
      column(rows, "at", Kind::Place, 3, S::ColumnSource::Sampled);
      constants(rows, "tint", Kind::Color, 3, colours), constants(rows, "metal", Kind::Number, 1, metal);
      constants(rows, "rough", Kind::Number, 1, rough), constants(rows, "glow", Kind::Color, 3, glow);
      for (int k = 0; k < 4; ++k) samples(rows, {places});
      S::CopiesT c;
      c.table = rows, c.place = 0;
      S::NodeKindUnion k;
      k.Set(std::move(c));
      const U n = block({0, 0, 0}, half, {1, 1, 1}, 1, add(std::move(k), 0, "Copies"));
      const auto read = [&](U of, U part = 0) { return b.column(reads(rows, of, part)).id; };
      auto& has = pkg->composition->nodes[n]->properties;
      std::erase_if(has, [](const auto& p) { return p->id == P::BaseColor; });
      base(n, P::BaseColor, scene_expr({read(1, 0), read(1, 1), read(1, 2)})), base(n, P::Metalness, scene_expr({read(2)})), base(n, P::Roughness, scene_expr({read(3)}));
      base(n, P::Emission, scene_expr({read(4, 0), read(4, 1), read(4, 2)}));
    }
    t().root = par({frames(2)});
    return done();
  }
  /// Grey things over a floor that go across much of the picture in the time that a shutter is open, or in `held` frames, a moment of it each: one
  /// carried by its matrix, which turns; the copies of another; and a surface that a formula makes, and changes a little; or a camera that turns, and a
  /// lamp that goes. `most`: what so much of all that is.
  enum class Goes { Things, World };
  std::shared_ptr<const scene::OpenedScene> crosses(Goes what, U held, double most = 1) {
    using eval::test::Kind;
    const auto part = (held ? (b.time() * 60.0 + .5) * (1. / held) : b.time() * 120.0) * most;  // of the way
    const auto zero = b.constant(0);
    const auto eye = camera();
    base(eye, P::Translation, constant({0, 0, 9})), base(eye, P::VerticalFov, constant({2 * std::atan(.5)})), base(eye, P::ExposureEv100, constant({0}));
    const auto sky = light(0, S::LightKind::Sky);
    for (const P p : {P::LightColor, P::HorizonColor, P::GroundColor}) base(sky, p, constant({.3, .3, .3}));
    base(sky, P::Illuminance, constant({1}));
    const auto along_x = [&](const auto& x, double y, double z) { return scene_expr({x.id, b.constant(y).id, b.constant(z).id}); };
    const auto about_z = [&](const auto& angle) { return scene_expr({zero.id, zero.id, eval::sin(angle * .5).id, eval::cos(angle * .5).id}); };
    block({0, 0, -.5}, {12, 9, .5}, {.1, .1, .1});
    if (what == Goes::World) {
      base(eye, P::Rotation, about_z(part * 1.6));
      for (int k = 0; k < 5; ++k) block({-6. + 3 * k, k % 2 ? 2.4 : -2.2, .3}, {.1, .9, .3}, {.9, .9, .9});
      const auto bulb = light(0, S::LightKind::Ball);
      base(bulb, P::LampRadius, constant({.05})), base(bulb, P::Power, constant({300})), base(bulb, P::Translation, along_x(part * 6.0 - 3.0, 0, 2));
    } else {
      const auto sun = light();
      base(sun, P::Illuminance, constant({2})), base(sun, P::Rotation, constant({std::sin(.3), 0, 0, std::cos(.3)}));
      const U thing = block({0, 0, 0}, {.25, .8, .1}, {.9, .9, .9});
      pkg->composition->nodes[thing]->properties.clear();
      for (const auto& [p, v] : {std::pair{P::Scale, std::array{.25, .8, .1}}, {P::BaseColor, std::array{.9, .9, .9}}}) base(thing, p, constant({v[0], v[1], v[2]}));
      base(thing, P::Translation, along_x(part * 9.6 - 5.0, 2.8, 1)), base(thing, P::Rotation, about_z(part * 1.5));
      const U rows = table(3);
      const auto row = b.param(0);
      formula(rows, "at", {part * -9.6 + 4.4 + row * .4, row * .9 - 1.0, b.constant(.8)}, Kind::Place);
      formula(rows, "turn", {zero, zero, eval::sin(part * 1.0), eval::cos(part * 1.0)}, Kind::Turn);
      S::CopiesT c;
      c.table = rows, c.place = 0, c.turn = 1;
      S::NodeKindUnion k;
      k.Set(std::move(c));
      block({0, 0, 0}, {.2, .3, .1}, {.7, .7, .7}, 1, add(std::move(k), 0, "Copies"));
      const auto u = b.param(0), v = b.param(1);
      const U sheet = surface(0, u * .6 - .3, v * .7 - .7, eval::sin(u * 3.0 + part * .3) * .2);
      pkg->composition->nodes[sheet]->kind.AsSurface()->double_sided = true;
      base(sheet, P::BaseColor, constant({.8, .8, .8})), base(sheet, P::Translation, along_x(part * 9.0 - 4.5, -3.1, .9));
    }
    t().root = par({frames(held ? held : 2)});
    return done();
  }
  /// A plate before the whole picture that glows a little more in every frame.
  static double glow(U frame) { return 3 * std::pow((frame + .5) / 64, 2); }
  std::shared_ptr<const scene::OpenedScene> brightens() {
    eye_above();
    const auto n = b.time() * 60.0 + .5, much = n * n * (3. / 4096);
    base(block({0, 0, 0}, {20, 20, .1}, {0, 0, 0}), P::Emission, scene_expr({much.id, much.id, much.id}));
    t().root = par({frames(64)});
    return done();
  }

 private:
  void eye_above() {  // a metre of the floor is a ninth of the picture's height
    const auto eye = camera();
    base(eye, P::Translation, constant({0, 0, 9}));
    base(eye, P::VerticalFov, constant({2 * std::atan(.5)}));
    base(eye, P::ExposureEv100, constant({0}));
  }
};

struct Pixels {
  std::vector<std::uint8_t> bytes;
  void keep(FramesAsk& ask) {
    ask.deliver = [this](U, std::span<const std::uint8_t> b) { bytes.assign(b.begin(), b.end()); };
  }
};

TEST(TracedFrames, TheSameBytesHoweverASumIsMade) {
  const auto scene = Film().room();
  ASSERT_TRUE(scene);
  const auto workers = std::make_shared<source::SceneWorkers>(scene);
  const std::vector<std::int64_t> two{3, 9};
  FramesAsk ask;
  ask.enough = {0, 512}, ask.steps = 2;
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  std::vector<ir::Hash> want, longer;
  std::vector<U> each;  // how many sums a frame took
  FramesMade made;
  FramesAsk more = ask;  // for what has to last a while
  more.enough.samples *= 4;
  {
    PLD_GPU_OPEN(dev, options);
    if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "paths are followed on VulkanCore alone so far";
    {
      Frames engine(*dev, workers);
      made = engine.draw(1, two, ask);
      ASSERT_EQ(made.failure, "");
      want = made.bytes;
      EXPECT_NE(want[0], want[1]);
      ASSERT_EQ(made.states.size(), 2u);
      for (const State& s : made.states) {
        each.push_back(s.parts);
        EXPECT_GE(s.samples, 512);
      }
      ASSERT_GE(each[0], 5u);
      EXPECT_LE(engine.sums(1), each[0] + each[1] + 2) << "a sum did not go on from the one before";  // two that begin at once may both make the first
      made = engine.draw(2, two, ask);
      EXPECT_EQ(made.bytes, want) << "again";
      EXPECT_EQ(engine.sums(2), 0u);
      made = engine.draw(3, two, more);
      EXPECT_EQ(made.failure, "");
      longer = made.bytes;
      ASSERT_EQ(made.states.size(), 2u);
      EXPECT_LE(engine.sums(3), made.states[0].parts - each[0] + made.states[1].parts - each[1]) << "a better picture did not go on from the good one";
      made = engine.draw(4, two, ask);
      EXPECT_EQ(made.bytes, want) << "after a better one, whose sums are what the store has";
    }
    for (U k = 0; k < 2; ++k) {
      Frames engine(*dev, workers);
      FramesAsk whole = ask;
      whole.at_once = each[k];
      made = engine.draw(1, {two[k]}, whole);
      ASSERT_EQ(made.failure, "");
      EXPECT_EQ(engine.sums(1), each[k]);
      EXPECT_EQ(made.bytes[0], want[k]) << "as one work";
    }
    // Something else asked for while a sum is on its way.
    {
      FramesAsk plain = ask;
      plain.enough = {}, plain.cls = loop::Class::Edit;
      const auto alone = make_frames(*dev, workers, {5}, plain);
      ASSERT_EQ(alone.failure, "");
      Frames engine(*dev, workers);
      std::atomic<bool> under{false};
      engine.on_sums = [&](loop::JobId, U) { under = true; };
      FramesMade edit;
      engine.begin(1, two, more, made);
      while (!under) std::this_thread::yield();
      engine.begin(2, {5}, plain, edit), engine.end(2, edit);
      const U at = engine.sums(1);
      engine.end(1, made);
      EXPECT_EQ(edit.bytes, alone.bytes) << "drawn beside a sum";
      EXPECT_EQ(made.bytes, longer) << "with something drawn in between, and from the beginning";
      EXPECT_LT(at, engine.sums(1)) << "the edit waited for the whole of both frames";
    }
    // Stopped, and asked for again.
    {
      Frames engine(*dev, workers);
      engine.on_sums = [&](loop::JobId job, U at) {
        if (job == 1 && at == 3) engine.engine().cancel(1);
      };
      engine.begin(1, {two[0]}, ask, made), engine.end(1, made);
      EXPECT_NE(made.failure, "");
      made = engine.draw(2, {two[0]}, ask);
      EXPECT_EQ(made.bytes[0], want[0]) << "stopped and asked for again";
      EXPECT_LE(engine.sums(2), each[0] - 2) << "it did not go on from where it was";
    }
    EXPECT_TRUE(tk::noErrors(*dev));
  }
  // With room for two sums and little else: older ones go, and a stopped one still goes on from the last.
  {
    gpu::DeviceOptions small = options;
    small.budgets.derived = std::uint64_t(ask.width) * ask.height * 144;
    while (at_once(ask.width, ask.height, small.budgets.derived) == 0) small.budgets.derived += small.budgets.derived / 32;
    PLD_GPU_OPEN(dev, small);
    Frames engine(*dev, workers);
    engine.on_sums = [&](loop::JobId job, U at) {
      if (job == 1 && at == 3) engine.engine().cancel(1);
    };
    engine.begin(1, {two[0]}, ask, made), engine.end(1, made);
    EXPECT_NE(made.failure, "");
    made = engine.draw(2, two, ask);
    EXPECT_EQ(made.bytes, want) << "with room for two sums";
    EXPECT_LE(engine.sums(2), each[0] + each[1] - 2) << "it did not go on from where it was";
    EXPECT_TRUE(tk::noErrors(*dev));
  }
  // Whatever the memory held before.
  {
    gpu::DeviceOptions poisoned = options;
    poisoned.poison = true, poisoned.poisonPattern = 0x7f7fffffu;
    PLD_GPU_OPEN(dev, poisoned);
    EXPECT_EQ(make_frames(*dev, workers, two, ask).bytes, want) << "poisoned";
    EXPECT_TRUE(tk::noErrors(*dev));
  }
}

// A picture says by how much it may be off, and is off by about that much: held against one of far more samples, place by place.
TEST(TracedFrames, APictureIsOffByWhatItSays) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  const auto scene = Film().room();
  ASSERT_TRUE(scene);
  Frames engine(*dev, std::make_shared<source::SceneWorkers>(scene));
  FramesAsk ask;
  ask.enough = {4, 0}, ask.steps = 2;
  Pixels seen;
  seen.keep(ask);
  const auto made = engine.draw(1, {3}, ask);
  ASSERT_EQ(made.failure, "");
  ASSERT_EQ(made.states.size(), 1u);
  const State says = made.states[0];
  EXPECT_LE(says.worst, 4);
  const std::vector<std::uint8_t> picture = seen.bytes;
  ask.enough = {.4f, 0};
  const auto exact = engine.draw(2, {3}, ask);
  ASSERT_EQ(exact.failure, "");
  ASSERT_EQ(picture.size(), seen.bytes.size());
  double all = 0;
  U places = 0, beyond = 0;
  for (U y = 0; y < ask.height; y += 8)
    for (U x = 0; x < ask.width; x += 8) {
      double sum = 0;
      U n = 0;
      for (U j = y; j < std::min(y + 8, ask.height); ++j)
        for (U i = x; i < std::min(x + 8, ask.width); ++i, ++n) {
          const std::size_t at = 4 * (std::size_t(j) * ask.width + i);
          double by = 0;
          for (const auto& [c, part] : {std::pair{0, .2126}, std::pair{1, .7152}, std::pair{2, .0722}}) by += part * (picture[at + c] - double(seen.bytes[at + c]));
          sum += by * by;
        }
      const double off = sum / n;
      all += off, ++places, beyond += off > 1.25 * 1.25 * 16;
    }
  const double whole = std::sqrt(all / says.places);
  std::printf("[traced] %.1f samples a pixel: it says %.2f at worst and %.2f in all, and is off by %.2f in all, by more than 5 at %u of %u places; the exact one had %.0f samples\n",
              says.samples, says.worst, says.whole, whole, beyond, places, exact.states.at(0).samples);
  EXPECT_NEAR(whole / says.whole, 1, .25);
  EXPECT_LE(beyond, places / 200);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A white thing gives back all that comes to it, what it doesn't mirror it scatters, and that is the same from every side however
// often it goes from one to another, and by whichever ways it is looked for: the light of the sky, which the look's page (2026-12-25-c4-film-look.md) makes these codes of.
TEST(TracedFrames, WhiteThingsInEvenLightAreNotSeen) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "paths are followed on VulkanCore alone so far";
  constexpr std::array<double, 3> kSky{120.81, 144.03, 161.44};  // tests/reference/film_look.py, of (.2, .3, .4) at EV100 0
  for (const Film::Even what : {Film::Even::One, Film::Even::Many, Film::Even::Room}) {
    const auto scene = Film().even(what);
    ASSERT_TRUE(scene);
    FramesAsk ask;
    ask.width = 160, ask.height = 90, ask.enough = {0, 1024};
    if (what == Film::Even::Room) ask.width = 320, ask.height = 180, ask.enough = {0, 4096};
    Pixels seen;
    seen.keep(ask);
    const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, ask);
    ASSERT_EQ(made.failure, "");
    ASSERT_EQ(seen.bytes.size(), std::size_t(ask.width) * ask.height * 4);
    std::array<double, 3> sum{};
    std::array<int, 3> least{255, 255, 255}, most{};
    for (std::size_t at = 0; at < seen.bytes.size(); at += 4)
      for (int c = 0; c < 3; ++c) {
        const int v = seen.bytes[at + c];
        sum[c] += v, least[c] = std::min(least[c], v), most[c] = std::max(most[c], v);
      }
    const double pixels = ask.width * ask.height;
    std::printf("[traced] %s: %.2f (%d-%d), %.2f (%d-%d), %.2f (%d-%d)\n", what == Film::Even::One ? "one" : what == Film::Even::Many ? "seven" : "a room", sum[0] / pixels, least[0], most[0], sum[1] / pixels, least[1], most[1],
                sum[2] / pixels, least[2], most[2]);
    for (int c = 0; c < 3; ++c) {
      const double mean = sum[c] / pixels;
      // Light off by one in two hundred; in the room by one in a hundred: after so few samples it lacks what few paths bring, half of that since
      // places that seem to be good enough, as they have met none of it, get fewer samples.
      EXPECT_NEAR(mean, kSky[c], what == Film::Even::Room ? .6 : .25) << "channel " << c;
      EXPECT_LE(most[c] - least[c], what == Film::Even::One ? 6 : what == Film::Even::Many ? 12 : 48) << "channel " << c;  // a path in the room goes twenty times from wall to wall
    }
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// A lamp lights what its author says, and is stopped by what they say; the thing that it stands in is not in its way.
TEST(TracedFrames, ALampIsForSomeThingsAlone) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "paths are followed on VulkanCore alone so far";
  FramesAsk ask;
  ask.width = 160, ask.height = 90, ask.enough = {0, 256};
  Pixels seen;
  seen.keep(ask);
  const auto draw = [&](const std::shared_ptr<const scene::OpenedScene>& scene) {
    ASSERT_TRUE(scene);
    const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, ask);
    ASSERT_EQ(made.failure, "");
    ASSERT_EQ(seen.bytes.size(), std::size_t(ask.width) * ask.height * 4);
  };
  // The mean green about a place of the plane at height `z`.
  const auto at = [&](double x, double y, double z = 0) {
    const double metre = 90. / (9 - z);
    const int column = int(80 + x * metre), row = int(45 - y * metre);
    double sum = 0;
    for (int j = -2; j <= 2; ++j)
      for (int i = -2; i <= 2; ++i) sum += seen.bytes.at(std::size_t((row + j) * 160 + column + i) * 4 + 1);
    return sum / 25;
  };
  ASSERT_NO_FATAL_FAILURE(draw(Film().sided()));
  const double floor = at(0, -3);
  EXPECT_GT(floor, 60);
  EXPECT_NEAR(at(-2, 1.3), floor, 3) << "what the lamp does not light throws its shadow";
  EXPECT_LT(at(2, 1.3), floor / 2) << "what it lights throws none";
  EXPECT_LT(at(-2, 0, 1.2), 3) << "it lights what it is not for";
  EXPECT_NEAR(at(2, 0, 1.2), floor, 6);
  ASSERT_NO_FATAL_FAILURE(draw(Film().grouped()));
  EXPECT_LT(at(-3, 1.3), at(0, -3) / 2);
  EXPECT_NEAR(at(0, 1.3), at(0, -3), 3) << "what throws no shadow throws one";
  EXPECT_LT(at(3, 1.3), at(0, -3) / 2) << "a thing's shadow goes by what is said of another one";
  ASSERT_NO_FATAL_FAILURE(draw(Film().boxed(true)));
  EXPECT_GT(at(1, 0), 30) << "a lamp's own bulb is in its way";
  ASSERT_NO_FATAL_FAILURE(draw(Film().boxed(false)));
  EXPECT_LT(at(1, 0), 3) << "light goes through a closed box";
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What a scene's author takes out of the light, or adds to it, all the light has too: how much of what surfaces send on counts, how much of
// a glow lights others, and that a thing without a shadow keeps no light out, the sky's either.
TEST(TracedFrames, AnAuthorsWordsHoldInAllTheLight) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "paths are followed on VulkanCore alone so far";
  FramesAsk ask;
  ask.width = 160, ask.height = 90, ask.enough = {0, 2048};
  Pixels seen;
  seen.keep(ask);
  // The mean green about two places of planes at heights of their own.
  using Spot = std::array<double, 3>;
  const auto draw = [&](const std::shared_ptr<const scene::OpenedScene>& scene, const char* what, Spot a, Spot b) {
    std::array<double, 2> out{};
    EXPECT_TRUE(scene);
    if (!scene) return out;
    EXPECT_EQ(make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, ask).failure, "");
    for (int k = 0; k < 2; ++k) {
      const auto [x, y, z] = k ? b : a;
      const double metre = 90. / (9 - z);
      for (int j = -2; j <= 2; ++j)
        for (int i = -2; i <= 2; ++i) out[std::size_t(k)] += seen.bytes.at(std::size_t((int(45 - y * metre) + j) * 160 + int(80 + x * metre) + i) * 4 + 1) / 25.;
    }
    std::printf("[traced] %s: %.2f, %.2f\n", what, out[0], out[1]);
    return out;
  };
  const Spot shade{1.4, 0, 0}, lit{-1.5, 0, 0};
  const auto all = draw(Film().between(-1, 800), "between two walls and before them", shade, lit), one = draw(Film().between(1, 800), "said as it is", shade, lit);
  const auto half = draw(Film().between(.5, 800), "half of what is sent on", shade, lit), weak = draw(Film().between(1, 400), "half the lamp", shade, lit);
  const auto none = draw(Film().between(0, 800), "nothing sent on", shade, lit);
  EXPECT_GT(all[0], 40);
  EXPECT_NEAR(one[0], all[0], 1.5);
  EXPECT_NEAR(half[0], weak[0], 1.5);
  EXPECT_LT(half[0], all[0] - 10);
  EXPECT_LT(none[0], 1);
  EXPECT_GT(none[1], 40);
  EXPECT_LT(none[1], all[1]);

  const Spot floor{1.6, 0, 0}, plate{0, 0, 1.1};
  const auto seen_alone = draw(Film().glowing(1, 0), "a glow that lights nothing", floor, plate), twice = draw(Film().glowing(1, 2), "one that lights twice as much", floor, plate);
  const auto strong = draw(Film().glowing(2, 1), "twice the glow", floor, plate);
  EXPECT_LT(seen_alone[0], 1);
  EXPECT_GT(twice[0], 30);
  EXPECT_NEAR(twice[0], strong[0], 1.5);
  EXPECT_NEAR(twice[1], seen_alone[1], .5);
  EXPECT_GT(strong[1], twice[1] + 5);

  using Plate = Film::Plate;
  const Spot beside{2.6, 0, 0}, far{6, 0, 0};
  const auto open = draw(Film().under(Plate::None), "under a sky", beside, far), shut = draw(Film().under(Plate::Casts), "beside a plate", beside, far);
  const auto past = draw(Film().under(Plate::Doesnt), "beside one without a shadow", beside, far);
  const auto shown = draw(Film().under(Plate::Shown), "beside one that keeps its own colour", beside, far);
  EXPECT_LT(shut[0], open[0] - 5);
  EXPECT_NEAR(shown[0], open[0], 1.5);
  EXPECT_NEAR(past[0], open[0], 1.5);
  EXPECT_NEAR(past[1], open[1], 1.5);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What is scattered of a light and what is mirrored are its author's to say apart, and a surface may mirror nothing.
TEST(TracedFrames, EachPartOfALightHasItsOwnShare) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "paths are followed on VulkanCore alone so far";
  FramesAsk ask;
  ask.width = 160, ask.height = 90, ask.enough = {0, 1024};
  Pixels seen;
  seen.keep(ask);
  for (const bool sky : {false, true}) {
    std::array<std::array<double, 2>, 3> bright{};  // of the metal and of the chalk: with both parts, the scattered one, the mirrored one
    for (U k = 0; k < 3; ++k) {
      const auto scene = Film().parted(sky, k != 2, k != 1);
      ASSERT_TRUE(scene);
      const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, ask);
      ASSERT_EQ(made.failure, "");
      for (U side = 0; side < 2; ++side) {
        for (int j = -4; j <= 4; ++j)
          for (int i = -4; i <= 4; ++i) bright[k][side] += seen.bytes.at(std::size_t((45 + j) * 160 + (side ? 100 : 60) + i) * 4 + 1) / 81.;
      }
      std::printf("[traced] %s, %s: metal %.2f, chalk %.2f\n", sky ? "a sky" : "a ball", k == 0 ? "both parts" : k == 1 ? "scattered" : "mirrored", bright[k][0], bright[k][1]);
    }
    EXPECT_GT(bright[0][0], 40);
    EXPECT_GT(bright[0][1], 40);
    EXPECT_LT(bright[1][0], 1) << "metal mirrors a light that gives it nothing to mirror";
    EXPECT_NEAR(bright[1][1], bright[0][1], 1);
    EXPECT_NEAR(bright[2][0], bright[0][0], 1);
    EXPECT_LT(bright[2][1], 1) << "chalk is lit by a light that gives it nothing to scatter";
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What is seen of a place goes through the look before it is averaged with the places beside it: a line thinner than a pixel is no brighter than
// white for its share of that, whatever it sends. But a see-through thing is at the same places as what is behind it, however bright it is
// where a sample happens to meet it.
TEST(TracedFrames, ALineIsHeldToWhiteAndAPaneIsNot) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "paths are followed on VulkanCore alone so far";
  const auto scene = Film().bright();
  ASSERT_TRUE(scene);
  FramesAsk ask;
  ask.width = 160, ask.height = 90, ask.enough = {0, 1024};
  Pixels seen;
  seen.keep(ask);
  const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, ask);
  ASSERT_EQ(made.failure, "");
  const auto mean = [&](int left, int right) {
    double sum = 0;
    for (int y = 40; y < 50; ++y)
      for (int x = left; x < right; ++x) sum += seen.bytes.at(std::size_t(y * 160 + x) * 4 + 1);
    return sum / (10 * (right - left));
  };
  const double pane = mean(45, 55), plate = mean(105, 115), line = mean(80, 81);
  std::printf("[traced] a pane %.2f, a plate as bright %.2f, a line of white a fifth of a pixel wide %.2f\n", pane, plate, line);
  EXPECT_GT(plate, 150);
  EXPECT_NEAR(pane, plate, 1.5);
  EXPECT_NEAR(line, 121, 2);  // a fifth of what the look makes of that light, .95, as sRGB encodes it
  EXPECT_TRUE(tk::noErrors(*dev));
}

// However many steps the shutter has, each is open as long as the others.
TEST(TracedFrames, EachStepOfTheShutterIsOpenAsLong) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "paths are followed on VulkanCore alone so far";
  // Along the middle row, where a step's thing lies over no other step's.
  std::vector<double> bright;
  const auto draw = [&](double light, U steps) {
    const auto scene = Film().glides(light);
    ASSERT_TRUE(scene);
    FramesAsk ask;
    ask.width = 160, ask.height = 90, ask.enough = {0, 1024}, ask.steps = steps;
    Pixels seen;
    seen.keep(ask);
    const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), {0}, ask);
    ASSERT_EQ(made.failure, "");
    bright.clear();
    for (U k = 0; k < steps; ++k) {
      const double x = steps == 1 ? -6 : -6 + 6 * (k + .5) / steps;  // with one step it stands where it is as the shutter opens
      bright.push_back(seen.bytes.at(std::size_t(45 * 160 + int(80 + 10 * x)) * 4 + 1));
    }
  };
  for (const U steps : {2u, 3u, 5u}) {
    ASSERT_NO_FATAL_FAILURE(draw(.8, steps));
    const auto [least, most] = std::ranges::minmax(bright);
    EXPECT_GT(least, 20) << steps;
    EXPECT_LE(most - least, 4) << steps;
  }
  // What reaches a place is averaged as light before the look: five times as bright for a fifth of the time is as bright, however far over white it is.
  ASSERT_NO_FATAL_FAILURE(draw(.8, 1));
  const double still = bright.at(0);
  ASSERT_NO_FATAL_FAILURE(draw(4, 5));
  for (const double one : bright) EXPECT_NEAR(one, still, 5);
  EXPECT_TRUE(tk::noErrors(*dev));
}

// How far two pictures of the same places are apart. The numbers of a path are its pixel's, so it goes the same way in both but where a rounding
// turns it: noise, and a small one.
void alike(const std::vector<std::uint8_t>& one, const std::vector<std::uint8_t>& other, const char* which) {
  ASSERT_EQ(one.size(), other.size());
  std::size_t off = 0;
  double apart = 0, more = 0;
  for (std::size_t at = 0; at < one.size(); ++at) {
    const int by = int(other[at]) - int(one[at]);
    apart += std::abs(by), more += by, off += std::abs(by) > 8;
  }
  const double codes = double(one.size());
  std::printf("[traced] %s: %.4f codes apart, %.4f in the mean, %zu of %.0f by more than 8\n", which, apart / codes, more / codes, off, codes);
  EXPECT_LT(apart / codes, .4);
  EXPECT_LT(std::abs(more / codes), .05);
  EXPECT_LT(off, one.size() / 300);
}

// A surface whose formula turns it is seen at each moment in the shape that it has there, as a thing that turns is seen where it stands.
TEST(TracedFrames, AShapeThatChangesIsMetAsItIsAtEachMoment) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "paths are followed on VulkanCore alone so far";
  FramesAsk ask;
  ask.width = 160, ask.height = 90, ask.enough = {0, 256};
  Pixels seen;
  seen.keep(ask);
  for (const U steps : {1u, 5u, 8u}) {
    // Of eight steps a thing that turns fast is seen at more moments than those, and what its formula turns in eight shapes.
    const double fast = steps == 8 ? 25 : 100;
    const std::array scenes{Film().turns(false, fast), Film().turns(true, fast)};
    ASSERT_TRUE(scenes[0] && scenes[1]);
    ask.steps = steps;
    std::array<std::vector<std::uint8_t>, 2> pictures;
    for (const bool formula : {false, true}) {
      const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scenes[formula]), {0}, ask);
      ASSERT_EQ(made.failure, "");
      pictures[formula] = seen.bytes;
    }
    ASSERT_NO_FATAL_FAILURE(alike(pictures[0], pictures[1], ("a formula's turn beside a thing's, steps " + std::to_string(steps)).c_str()));
  }
  EXPECT_TRUE(tk::noErrors(*dev));
}

// The copies of a thing that have a look of their own are met with it, as so many things would be.
TEST(TracedFrames, EachCopyIsMetWithItsOwnLook) {
  const std::array scenes{Film().three(false), Film().three(true)};
  ASSERT_TRUE(scenes[0] && scenes[1]);
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "paths are followed on VulkanCore alone so far";
  FramesAsk ask;
  ask.width = 160, ask.height = 90, ask.enough = {0, 256};
  Pixels seen;
  seen.keep(ask);
  std::array<std::vector<std::uint8_t>, 2> pictures;
  for (const bool copies : {false, true}) {
    const auto made = make_frames(*dev, std::make_shared<source::SceneWorkers>(scenes[copies]), {0}, ask);
    ASSERT_EQ(made.failure, "");
    pictures[copies] = seen.bytes;
  }
  ASSERT_EQ(pictures[0].size(), std::size_t(ask.width) * ask.height * 4);
  ASSERT_NO_FATAL_FAILURE(alike(pictures[0], pictures[1], "copies beside things"));
  EXPECT_TRUE(tk::noErrors(*dev));
}

// What crosses much of the picture while the shutter is open is seen as a streak, whatever carries it, and its shadow too: as so many still moments
// are together. Of eight of them it would be eight things.
TEST(TracedFrames, WhatCrossesThePictureIsAStreak) {
  gpu::DeviceOptions options = tk::options();
  options.rays = true;
  PLD_GPU_OPEN(dev, options);
  if (!dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
  if (dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "paths are followed on VulkanCore alone so far";
  constexpr U kHeld = 128, kPixels = 160 * 90;
  FramesAsk ask;
  ask.width = 160, ask.height = 90, ask.enough = {0, 64};
  // The green of each pixel, by frames.
  std::vector<std::vector<std::uint8_t>> seen;
  ask.deliver = [&](U at, std::span<const std::uint8_t> bytes) {
    seen.resize(std::max<std::size_t>(seen.size(), at + 1));
    for (std::size_t k = 1; k < bytes.size(); k += 4) seen[at].push_back(bytes[k]);
  };
  const auto draw = [&](const std::shared_ptr<const scene::OpenedScene>& scene, U frames, std::size_t* scenes = nullptr) {
    seen.clear();
    if (!scene) return std::string("no scene");
    std::vector<std::int64_t> all(frames);
    for (U k = 0; k < frames; ++k) all[k] = k;
    Frames engine(*dev, std::make_shared<source::SceneWorkers>(scene));
    const std::string failure = engine.draw(1, all, ask).failure;
    if (scenes) *scenes = engine.scenes(1);
    return failure.empty() && seen.size() != frames ? "frames are missing" : failure;
  };
  // Which light a code is of.
  ASSERT_EQ(draw(Film().brightens(), 64), "");
  std::vector<double> codes;
  for (const auto& frame : seen) codes.push_back(frame[kPixels / 2 + 80]);
  const auto light = [&](double code) {
    const std::size_t k = std::clamp<std::size_t>(std::size_t(std::ranges::upper_bound(codes, code) - codes.begin()), 1, codes.size() - 1);
    return codes[k] == codes[k - 1] ? Film::glow(U(k)) : std::max(0., std::lerp(Film::glow(U(k - 1)), Film::glow(U(k)), (code - codes[k - 1]) / (codes[k] - codes[k - 1])));
  };
  const auto code = [&](double l) {
    U k = 1;
    while (k + 1 < codes.size() && Film::glow(k) < l) ++k;
    return std::lerp(codes[k - 1], codes[k], (l - Film::glow(k - 1)) / (Film::glow(k) - Film::glow(k - 1)));
  };
  for (const Film::Goes what : {Film::Goes::Things, Film::Goes::World}) {
    ask.steps = 1, ask.enough = {0, 64};
    ASSERT_EQ(draw(Film().crosses(what, kHeld), kHeld), "");
    std::vector<double> want(kPixels), eight(kPixels);
    for (U k = 0; k < kHeld; ++k)
      for (U p = 0; p < kPixels; ++p) {
        const double l = light(seen[k][p]);
        want[p] += l / kHeld;
        if (k % (kHeld / 8) == kHeld / 16) eight[p] += l / 8;
      }
    ask.steps = 8, ask.enough = {0, 4096};
    std::size_t scenes = 0;
    ASSERT_EQ(draw(Film().crosses(what, 0), 1, &scenes), "");
    double off = 0, apart = 0;
    U far = 0, copies = 0;
    for (U p = 0; p < kPixels; ++p) {
      const double is = seen[0][p], as = code(want[p]);
      off += std::fabs(is - as) / kPixels, apart += std::fabs(code(eight[p]) - as) / kPixels;
      far += std::fabs(is - as) > 6, copies += std::fabs(code(eight[p]) - as) > 6;
    }
    std::printf("[traced] %s: %.3f codes off %u still moments, %u pixels by more than 6; eight of them are %.3f off, %u pixels; %zu scenes for rays\n", what == Film::Goes::Things ? "things that cross" : "a camera and a lamp that go", off,
                kHeld, far, apart, copies, scenes);
    EXPECT_LT(off, 1);
    EXPECT_LT(far, kPixels / 200);
    EXPECT_GT(apart, 3 * off);
    EXPECT_GT(copies, 10 * (far + 1));
    EXPECT_EQ(scenes, what == Film::Goes::Things ? 16u : 1u) << "one for each set, and where the things stand still they all have the same";
  }
  // What goes four hundredths of that, less than eight pixels, is seen at its eight steps as ever.
  std::size_t scenes = 0;
  ASSERT_EQ(draw(Film().crosses(Film::Goes::Things, 0, .04), 1, &scenes), "");
  EXPECT_EQ(scenes, 1u);
  EXPECT_TRUE(tk::noErrors(*dev));
}

}  // namespace
}  // namespace palladion::render::traced::test
