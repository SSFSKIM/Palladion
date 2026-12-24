// Layers in the world for the tests: drawings, one kept picture each, and a camera that stands `ahead` of where they were
// laid out for, 20 units from the frame's own plane.
#pragma once
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <numbers>
#include <random>

#include "../../coverage2d/tests/layer_wires.h"
#include "palladion/scene/frame_program.h"
#include "world_stage.h"

namespace palladion::render::world2d::test {

using scene::Affine2d;
using scene::Draw2;
using scene::Vec2;
using scene::Vec4;

inline Draw2 polygon(std::vector<Vec2> points, Vec4 colour) {
  std::vector<std::uint8_t> verbs(points.size(), 1);
  verbs[0] = 0, verbs.push_back(4);
  Draw2 d;
  d.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(verbs), std::move(points)));
  d.transform = {1, 0, 0, 1, 0, 0};
  d.color = colour, d.opacity = 1;
  return d;
}
inline Draw2 box(float x0, float y0, float x1, float y1, Vec4 colour) { return polygon({{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}, colour); }
inline Draw2 line(float x0, float y0, float x1, float y1, float width, Vec4 colour) {
  const float dx = x1 - x0, dy = y1 - y0, k = .5f * width / std::hypot(dx, dy);
  return polygon({{x0 - dy * k, y0 + dx * k}, {x1 - dy * k, y1 + dx * k}, {x1 + dy * k, y1 - dx * k}, {x0 + dy * k, y0 - dx * k}}, colour);
}
inline Draw2 round(float x, float y, float r, Vec4 colour, int n = 48) {
  std::vector<Vec2> p;
  for (int i = 0; i < n; ++i) p.push_back({x + r * float(std::cos(2 * std::numbers::pi * i / n)), y + r * float(std::sin(2 * std::numbers::pi * i / n))});
  return polygon(std::move(p), colour);
}
inline Draw2 ramp(Draw2 d, Vec4 low, Vec4 high, float y0, float y1) {
  scene::Gradient g;
  g.stops = scene::make_stop_list({{0, low}, {1, high}}, schema::Interpolation::Encoded, false);
  g.from = {0, y0}, g.to = {0, y1};
  d.paint = scene::PaintKind::Linear, d.color = {0, 0, 0, 1}, d.gradient = std::make_shared<scene::Gradient>(std::move(g));
  return d;
}

/// Ink lines, blots and dots over all of [-x, x] x [-y, y]; on a ground that shows everywhere there, or on nothing. `px`:
/// a pixel, units.
inline Content drawing(std::uint32_t seed, float x, float y, float px, bool ground, int marks = 160) {
  std::mt19937 rng(seed);
  const auto unit = [&] { return float(rng() >> 8) * 0x1p-24f; };
  const auto place = [&](float half) { return half * (2 * unit() - 1); };
  std::vector<Draw2> d;
  if (ground) d.push_back(ramp(box(-x, -y, x, y, {}), {.86f, .72f, .5f, 1}, {.35f, .55f, .8f, 1}, -y, y));
  for (int i = 0; i < marks; ++i) {
    const float u = place(x), v = place(y), a = 6.2832f * unit(), dark = .02f + .25f * unit();
    const Vec4 ink = unit() < .8f ? Vec4{dark, .8f * dark, dark + .05f, 1} : Vec4{unit(), unit(), unit(), .4f + .6f * unit()};
    if (i % 4 == 0) d.push_back(round(u, v, px * (2 + 30 * unit()), ink));
    else if (i % 4 == 1) d.push_back(box(u, v, u + px * (3 + 60 * unit()), v + px * (3 + 40 * unit()), ink));
    else d.push_back(line(u, v, u + px * 150 * std::cos(a), v + px * 150 * std::sin(a), px * (.6f + 2.4f * unit()), ink));
  }
  return scene::make_picture_content(std::move(d));
}

/// A layer that is one kept picture.
inline scene::SeenLayer standing(const Content& c, std::vector<Affine2d> seen, float z = 20, float blur = 0) {
  Draw2 d;
  d.geometry = scene::GeometryRef::whole();
  d.transform = {1, 0, 0, 1, 0, 0}, d.opacity = 1;
  scene::paint_with(d, scene::make_soft_picture(c, {0, 0}, schema::Interpolation::Encoded, false), {1, 0, 0, 1, 0, 0}, std::nullopt, 1, false, 1);
  scene::SeenLayer l;
  l.content = scene::own_overlay_step({d});
  for (const Affine2d& m : seen) l.seen.push_back({m, 1});
  l.z = z, l.blur = blur;
  return l;
}
/// The same drawn for the frame.
inline scene::SeenLayer changing(const Content& c, std::vector<Affine2d> seen, float blur = 0) {
  scene::SeenLayer l;
  l.content = scene::own_overlay_step(c->draws, c->groups);
  for (const Affine2d& m : seen) l.seen.push_back({m, 1});
  l.z = 20, l.blur = blur;
  return l;
}

struct Eye {
  double x = 0, y = 0, ahead = 0, turn = 0;
  /// Where a layer laid out `far` ahead of the first eye is seen.
  Affine2d sees(double far) const {
    const double k = far / (far - ahead), c = std::cos(turn), s = std::sin(turn), u = -20 * x / (far - ahead), v = -20 * y / (far - ahead);
    return {k * c, k * s, -k * s, k * c, c * u - s * v, s * u + c * v};
  }
};

inline Frame world(std::vector<scene::SeenLayer> layers, scene::Vec3 background = {}, std::vector<Draw2> flat = {}, std::array<float, 2> size = {128.f / 9, 8}) {
  scene::DescriptionBuilder db;
  scene::View view;
  view.background = background, view.frame_size = size;
  db.view(view);
  for (auto& l : layers) db.world_layer(std::move(l));
  db.overlay_step(std::move(flat));
  return db.finish();
}

/// A scene by its name, as its frames. With PLD_WORLD_ART=DIR the drawings of "busy" and "average" are the layers there
/// (*.wire, as pld-n5-layer-frames takes them), else ink and blots.
using Scene = std::function<Frame(int)>;
inline std::vector<Content> art(Stage& s, float px) {
  std::vector<Content> all;
  if (const char* dir = std::getenv("PLD_WORLD_ART")) {
    std::vector<std::string> files;
    for (const auto& f : std::filesystem::directory_iterator(dir))
      if (f.path().extension() == ".wire") files.push_back(f.path().string());
    std::ranges::sort(files);
    std::vector<coverage2d::testing::Layer> layers;
    for (const auto& f : files) layers.push_back(coverage2d::testing::read_layer(f)), all.push_back(scene::make_picture_content(layers.back().draws, layers.back().groups));
    s.resources = [layers = std::make_shared<const std::vector<coverage2d::testing::Layer>>(std::move(layers))](const ir::Hash& h) {
      for (const auto& l : *layers)
        if (const auto r = l.wire.scene->evaluator().resource(h)) return r.value();
      throw std::runtime_error("a resource that no layer has");
    };
    return all;
  }
  for (std::uint32_t k = 0; k < 14; ++k) all.push_back(drawing(k + 1, 9, k ? 6 : 6, px, k == 0, k < 4 ? 60 : 200));
  return all;
}

/// `count`: how many layers of the art lie one behind another, from 200 units to 6 before an eye that travels, the first of
/// them (which hides all) once; the nearest ones smear, and the last `wide` are far out of focus, the others at most a little.
inline Scene travel(std::vector<Content> art, int count, double speed, double aperture, int wide) {
  return [=](int f) {
    const double t = double(f) / 24, open = .5 / 24;
    std::vector<scene::SeenLayer> layers;
    for (int k = 0; k < count; ++k) {
      const double far = 200 * std::pow(6. / 200, double(k) / std::max(count - 1, 1));
      const auto seen = [&](double at) { return Eye{speed * at - .6, .1 * std::sin(at), 1.2 * speed * at}.sees(far); };
      const double z = far - 1.2 * speed * (t + .5 * open), focus = 30;
      const double blur = (k < count - wide ? aperture : .45) * 20 * std::fabs(z - focus) / (z * focus);
      layers.push_back(standing(art[k ? 1 + std::size_t(k - 1) % (art.size() - 1) : 0], {seen(t), seen(t + .5 * open), seen(t + open)}, float(z), float(blur)));
    }
    return world(std::move(layers), {.4f, .5f, .7f});
  };
}
/// Fourteen layers, or `count`, that all stand still and sharp.
inline Scene still(std::vector<Content> art, int count) {
  return [=](int f) {
    std::vector<scene::SeenLayer> layers;
    for (int k = 0; k < count; ++k) layers.push_back(standing(art[std::size_t(k) % art.size()], {{1, 0, 0, 1, .0031 * f * k, 0}}));
    return world(std::move(layers), {.4f, .5f, .7f});
  };
}

/// The frames of a package, under the real shutter.
inline Scene package_scene(const std::string& file, Stage& s) {
  ir::Diagnostics said;
  const std::shared_ptr<const scene::OpenedScene> opened = scene::OpenedScene::open_file(file, said);
  if (!opened) throw std::runtime_error("cannot open " + file);
  s.resources = [opened](const ir::Hash& h) { return opened->evaluator().resource(h).value(); };
  const auto worker = std::make_shared<scene::Worker>(opened);
  return [opened, worker](int f) {
    ir::Diagnostics d;
    auto out = worker->describe(f, eval::Shutter{8, 180}, d, true);
    if (!out || d.has_errors()) throw std::runtime_error("frame " + std::to_string(f) + (d.items().empty() ? "" : ": " + d.items()[0].message));
    return out;
  };
}

inline Scene scene_named(const std::string& name, Stage& s, float px) {
  if (name.ends_with(".pldn")) return package_scene(name, s);
  if (name == "still") return still(art(s, px), 14);
  if (name == "average") return travel(art(s, px), 6, 1.5, .02, 1);
  if (name == "busy") return travel(art(s, px), 18, 4, .02, 2);
  if (name == "smears") return travel(art(s, px), 14, 4, 0, 0);
  if (name == "pull") {  // four layers, all going out of focus by some percent a frame
    const auto a = art(s, px);
    return [=](int f) {
      std::vector<scene::SeenLayer> layers;
      for (int k = 0; k < 4; ++k)
        layers.push_back(standing(a[std::size_t(k ? 2 * k : 0) % a.size()], {{1, 0, 0, 1, 0, 0}}, float(40 - 8 * k), px * 12 * float(k + 1) * float(std::exp2(.05 * f - .5))));
      return world(std::move(layers), {.4f, .5f, .7f});
    };
  }
  if (name == "whip" || name == "passing") {  // a frame's width a frame: a pan, in which all move alike; or each its own way
    const auto a = art(s, px);
    return [=](int f) {
      std::vector<scene::SeenLayer> layers;
      for (int k = 0; k < 6; ++k) {
        const double way = 128. / 9 * (name == "whip" ? 1 : .4 + .12 * k);
        std::vector<Affine2d> m;
        for (const double t : {-.25, 0., .25}) m.push_back({1, 0, 0, 1, way * t + .01 * f, 0});
        layers.push_back(standing(a[std::size_t(k ? 2 * k : 0) % a.size()], m, float(40 - 5 * k)));
      }
      return world(std::move(layers), {.4f, .5f, .7f});
    };
  }
  if (name == "dolly") {  // the camera goes slowly ahead with an open lens: every layer's disc and size change with every frame
    const auto a = art(s, px);
    return [=](int f) {
      std::vector<scene::SeenLayer> layers;
      const double t = double(f) / 24, open = .5 / 24;
      for (int k = 0; k < 8; ++k) {
        const double far = 120 * std::pow(12. / 120, k / 7.), z = far - .8 * (t + .5 * open);
        const auto seen = [&](double at) { return Eye{.3 * at - .4, 0, .8 * at}.sees(far); };
        layers.push_back(standing(a[k ? 1 + std::size_t(k - 1) % (a.size() - 1) : 0], {seen(t), seen(t + .5 * open), seen(t + open)}, float(z), float(.06 * 20 * std::fabs(z - 40) / (z * 40))));
      }
      return world(std::move(layers), {.4f, .5f, .7f});
    };
  }
  if (name == "leaf") {  // a dark leaf that goes out of focus over bright squares
    std::vector<Vec2> p;
    for (int i = 0; i < 60; ++i) {
      const double a = 2 * std::numbers::pi * i / 60;
      p.push_back({float(4.2 * std::cos(a)), float(1.1 * std::sin(a) * (1.3 - std::cos(a)))});
    }
    const auto leaf = scene::make_picture_content({polygon(p, {.05f, .16f, .05f, 1}), line(-4, 0, 4, 0, .06f, {.3f, .45f, .2f, 1})});
    std::vector<Draw2> squares;
    for (int y = -6; y < 6; ++y)
      for (int x = -9; x < 9; ++x) squares.push_back(box(float(x), float(y), float(x + 1), float(y + 1), (x + y) & 1 ? Vec4{1, .97f, .9f, 1} : Vec4{.75f, .8f, .86f, 1}));
    const auto ground = scene::make_picture_content(squares);
    return [=](int f) { return world({standing(ground, {{1, 0, 0, 1, 0, 0}}), standing(leaf, {{1, 0, 0, 1, 0, 0}}, 6, float(f) * .06f)}); };
  }
  if (name == "lamp") {  // seventy times white, small, going out of focus over near black
    const auto lamp = scene::make_picture_content({round(-3, .5f, .05f, {1, 1, 1, 1}), round(2, -1, .12f, {1, .8f, .45f, 1}), line(1, 2, 5, 2.4f, .02f, {1, 1, 1, 1})});
    const auto wall = scene::make_picture_content({ramp(box(-9, -6, 9, 6, {}), {.02f, .02f, .04f, 1}, {.08f, .07f, .1f, 1}, -5, 5)});
    return [=](int f) {
      auto l = standing(lamp, {{1, 0, 0, 1, 0, 0}}, 12, float(f) * .02f);
      l.brightness = 70;
      return world({standing(wall, {{1, 0, 0, 1, 0, 0}}), l});
    };
  }
  if (name == "figure") {  // sharp, on ground that the camera's pan smears more from frame to frame
    const auto ground = drawing(7, 24, 6, px, true, 700);
    std::vector<Draw2> b{box(-.6f, -2.5f, -.2f, 0, {.12f, .1f, .2f, 1}), box(.2f, -2.5f, .6f, 0, {.12f, .1f, .2f, 1}), box(-.8f, 0, .8f, 2, {.7f, .2f, .15f, 1}),
                         round(0, 2.6f, .6f, {.9f, .7f, .55f, 1}), line(-.8f, 1.8f, -1.6f, .3f, .25f, {.7f, .2f, .15f, 1})};
    const auto figure = scene::make_picture_content(b);
    return [=](int f) {
      const auto at = [](double t) { return -.6 * t * t; };  // of the ground, faster and faster
      const double t = double(f) / 24, open = .5 / 24;
      std::vector<Affine2d> m;
      for (const double k : {0., .5, 1.}) m.push_back({1, 0, 0, 1, at(t + k * open) * 4, 0});
      return world({standing(ground, m), standing(figure, {{1, 0, 0, 1, 0, 0}})});
    };
  }
  if (name == "slow") {  // a pan that eases in through a pixel a frame, over ink
    const auto ground = drawing(9, 12, 6, px, true, 500);
    return [=](int f) {
      const auto at = [&](double t) { return double(px) * .02 * t * t; };  // px of a frame's time
      std::vector<Affine2d> m;
      for (const double k : {0., .25, .5}) m.push_back({1, 0, 0, 1, at(f + k), .3 * at(f + k)});
      return world({standing(ground, m)});
    };
  }
  throw std::invalid_argument("no scene " + name);
}

}  // namespace palladion::render::world2d::test
