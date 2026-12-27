// Scenes with layers on planes for the tests: whole packages, so that the exact renderer (tests/reference/paint) draws the
// same frame from the evaluator's values, and shares nothing with the passes but those.
#pragma once
#include <functional>
#include <map>
#include <numbers>
#include <random>

#include "../../../scene/tests/world_scene.h"
#include "palladion/reference/flat_frame.h"
#include "palladion/scene/testing/planes_reference.h"
#include "world_judge.h"

namespace palladion::render::world2d::test {

namespace kit = scene::test;
using kit::P;
namespace S = schema;
using Point = std::array<double, 2>;
using Rgb = std::array<double, 3>;

inline S::ValueUnion turned(std::size_t axis, double angle) {
  std::vector<double> q(4);
  q[axis] = std::sin(angle / 2), q[3] = std::cos(angle / 2);
  return kit::constant(q);
}
constexpr double kDown = -std::numbers::pi / 2;  // about the first axis: a plan lies flat, its up away from the camera

/// The camera is 20 units before the origin's plane, whose frame is 8 high there (world_scene.h).
struct Town : kit::World {
  struct Box {
    double x, y, wide, high, opacity, angle;
    Rgb of;
  };
  std::map<std::uint32_t, std::vector<Box>> boxes;  // by layer
  Town() { s.pkg->composition->background = std::make_unique<S::Vec3>(.2, .3, .5); }
  /// In plan, laid through what is seen at `anchor`, `distance` ahead.
  std::uint32_t plane(double distance, Point anchor, S::ValueUnion turn, S::LayerPlane as = S::LayerPlane::InPlan) {
    const auto l = layer(distance);
    set(l, as, anchor);
    s.base(l, P::PlaneTurn, std::move(turn));
    return l;
  }
  /// `below` units of the world under the eye.
  std::uint32_t floor(double below = 1.5) { return plane(20 * below / 3, {0, -3}, turned(0, kDown)); }
  std::uint32_t lies(std::uint32_t on, S::LayerPlane as = S::LayerPlane::InPlan) {
    const auto l = s.group(view);
    entry(l), s.base(l, P::WorldChoice, kit::constant({1}));
    set(l, as, {});
    put(l, on, true);
    return l;
  }
  std::uint32_t stands(double distance, std::uint32_t on) {
    const auto l = layer(distance);
    put(l, on, false);
    return l;
  }
  void set(std::uint32_t l, S::LayerPlane as, Point anchor) {
    node(l).world[0]->plane = as, node(l).world[0]->anchor = std::make_unique<S::Vec2>(anchor[0], anchor[1]);
  }
  void put(std::uint32_t l, std::uint32_t on, bool lies) {
    node(l).world[0]->on = on, node(l).world[0]->on_as = lies ? S::OnLayer::Lies : S::OnLayer::Stands;
  }
  void sharp(std::uint32_t l) { node(l).world[0]->shutter = S::LayerShutter::Sharp; }
  std::uint32_t box(std::uint32_t in, double x, double y, double wide, double high, Rgb c, double opacity = 1, double angle = 0) {
    const auto n = s.path(in, kit::unit_square());
    boxes[in].push_back({x, y, wide, high, opacity, angle, c});
    s.base(n, P::Translation, kit::constant({x, y, 0}));
    s.base(n, P::Scale, kit::constant({wide / 2, high / 2, 1}));
    if (angle != 0) s.base(n, P::Angle, kit::constant({angle}));
    s.base(n, P::Opacity, kit::constant({opacity}));
    s.base(n, P::FillColor, kit::constant({c[0], c[1], c[2]}));
    s.base(n, P::FillOpacity, kit::constant({1}));
    s.base(n, P::StrokeOpacity, kit::constant({0}));
    return n;
  }
  /// A box of `paint`, whose own place is the box's: (-1, -1) to (1, 1), or an image's (0, 0) to (1, 1).
  std::uint32_t painted(std::uint32_t in, double x, double y, double wide, double high, std::uint32_t paint, bool image = false, double opacity = 1) {
    const auto n = box(in, x, y, wide, high, {1, 1, 1}, opacity);
    s.paint_with(n, true, paint, S::PaintUnit::User, image ? std::optional(std::array<double, 6>{2, 0, 0, 2, -1, -1}) : std::nullopt);
    return n;
  }
  /// A picture of tiles, each with a mark in it, over a slow change of light: what is laid the wrong way round or beside its place shows.
  std::uint32_t tiles(std::uint32_t side = 256, std::uint32_t across = 8) {
    std::vector<std::uint8_t> at;
    const std::uint32_t one = side / across;
    for (std::uint32_t y = 0; y < side; ++y)
      for (std::uint32_t x = 0; x < side; ++x) {
        const bool dark = (x / one + y / one) % 2, mark = x % one < one / 3 && y % one < one / 2;
        const double light = .55 + .45 * double(x + y) / (2 * side);
        const Rgb c = mark ? Rgb{.85, .25, .15} : dark ? Rgb{.25, .3, .4} : Rgb{.85, .8, .7};
        for (const double v : c) at.push_back(std::uint8_t(std::lround(255 * v * light)));
        at.push_back(255);
      }
    return s.image_paint(eval::test::image_data(side, side, at));
  }
  /// Flags of two colours over all of [x0, x1] x [y0, y1], `size` wide.
  void flags(std::uint32_t in, double x0, double y0, double x1, double y1, double size, Rgb a, Rgb b) {
    box(in, (x0 + x1) / 2, (y0 + y1) / 2, x1 - x0, y1 - y0, a);
    int j = 0;
    for (double y = y0; y < y1 - 1e-9; y += size, ++j)
      for (double x = x0 + (j % 2) * size; x < x1 - 1e-9; x += 2 * size) box(in, x + size / 2, y + size / 2, size, size, b);
  }
};

struct Scenery {
  const char* name;
  std::function<void(Town&)> make;
  std::int64_t frame = 10;
  std::uint32_t steps = 1;  // of a shutter open for half of the frame
};
/// A frame of it from the evaluator, and the same by the exact renderer. `drawn` with a stage: by the passes.
struct Filmed {
  kit::Opened scene;
  std::int64_t frame;
  std::uint32_t steps;
  std::map<std::uint32_t, std::vector<Town::Box>> boxes;  // by entity
  explicit Filmed(const Scenery& s) : frame(s.frame), steps(s.steps) {
    Town t;
    s.make(t);
    scene = kit::opened(t, 20);
    const auto& entities = *scene.built->container->package()->entities();
    for (std::uint32_t k = 1; k < entities.size(); ++k)
      if (const auto of = t.boxes.find(entities.Get(k)->node()); of != t.boxes.end()) boxes[k] = std::move(of->second);
  }
  Frame described() const { return kit::described(scene, frame, steps, true); }
  coverage2d::CpuResources resources() const {
    return [scene = scene.scene](const ir::Hash& h) {
      if (const auto r = scene->evaluator().resource(h)) return r.value();
      throw std::runtime_error("a resource that the scene doesn't have");
    };
  }
  /// As a camera would take it: every ray with its own order and its own cover.
  Picture by_rays(int width, int height, std::uint32_t rays = 600) const {
    const Frame d = described();
    const auto light = scene::planes_by_rays(*d, [&](std::uint32_t entity, double x, double y) -> std::array<double, 4> {
      std::array<double, 4> v{};  // multiplied
      const auto of = boxes.find(entity);
      if (of == boxes.end()) throw std::logic_error("no layer of that entity");
      for (const Town::Box& b : of->second) {
        const double dx = x - b.x, dy = y - b.y, c = std::cos(b.angle), s = std::sin(b.angle);
        if (std::fabs(c * dx + s * dy) > b.wide / 2 || std::fabs(c * dy - s * dx) > b.high / 2) continue;
        for (std::size_t k = 0; k < 3; ++k) v[k] = v[k] * (1 - b.opacity) + b.of[k] * b.opacity;
        v[3] = v[3] * (1 - b.opacity) + b.opacity;
      }
      if (v[3] > 0)
        for (std::size_t k = 0; k < 3; ++k) v[k] /= v[3];
      return v;
    }, std::uint32_t(width), std::uint32_t(height), rays);
    Picture p{width, height, std::vector<float>(std::size_t(width) * std::size_t(height) * 4, 1.f), {}};
    for (std::size_t i = 0; i < light.size(); ++i)
      for (std::size_t c = 0; c < 3; ++c) p.at[4 * i + c] = float(light[i][c]);
    return p;
  }
  Picture exact(int width, int height, double codes = .1) const {
    ir::Diagnostics d;
    const auto evaluator = eval::SceneEvaluator::create(*scene.built->container, d);
    if (!evaluator) throw std::runtime_error("no evaluator");
    const auto f = reference::draw_flat(*scene.built->container, *evaluator, frame, {steps, steps > 1 ? 180u : 360u}, width, height, codes);
    Picture p{width, height, std::vector<float>(std::size_t(width) * std::size_t(height) * 4, 1.f), {}};
    for (std::size_t i = 0; i < std::size_t(width) * std::size_t(height); ++i)
      for (std::size_t c = 0; c < 3; ++c) p.at[4 * i + c] = decoded(f.rgb[3 * i + c]);
    return p;
  }
};

/// An exact picture takes a processor seconds to minutes. With PLD_PLANES_EXACT naming a directory it is made once and read from
/// there, by its name, as for a run on a machine whose card others wait for. Empty it when a scene or the arithmetic changes.
template <class Make>
Picture kept(const std::string& name, int width, int height, Make&& make) {
  const char* dir = std::getenv("PLD_PLANES_EXACT");
  const std::string path = dir ? std::string(dir) + "/" + name + ".f32" : "";
  Picture p{width, height, std::vector<float>(std::size_t(width) * std::size_t(height) * 4), {}};
  if (std::FILE* f = dir ? std::fopen(path.c_str(), "rb") : nullptr) {
    const bool whole = std::fread(p.at.data(), sizeof(float), p.at.size(), f) == p.at.size() && std::fgetc(f) == EOF;
    std::fclose(f);
    if (whole) return p;
  }
  p = make();
  if (std::FILE* f = dir ? std::fopen(path.c_str(), "wb") : nullptr) {
    std::fwrite(p.at.data(), sizeof(float), p.at.size(), f);
    std::fclose(f);
  }
  return p;
}

/// PNG-less: a PPM of a picture, where PLD_PLANES_OUT names a directory.
inline void keep(const std::string& name, const Picture& p) {
  const char* dir = std::getenv("PLD_PLANES_OUT");
  if (!dir) return;
  std::FILE* f = std::fopen((std::string(dir) + "/" + name + ".ppm").c_str(), "wb");
  if (!f) return;
  std::fprintf(f, "P6 %d %d 255\n", p.width, p.height);
  for (int y = 0; y < p.height; ++y)
    for (int x = 0; x < p.width; ++x)
      for (int c = 0; c < 3; ++c) std::fputc(int(std::lround(255 * std::min(encoded(p(x, y)[c]), 1.f))), f);
  std::fclose(f);
}

}  // namespace palladion::render::world2d::test
