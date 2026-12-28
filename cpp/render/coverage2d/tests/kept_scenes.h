// Frames of kept layers (layer_view.h) for the executors' tests: contents of paint_scenes.h's draws, that slide, turn,
// mirror and scale, over and under one another and draws of the frame's own, in groups, beside one that no layer can hold.
#pragma once
#include "paint_scenes.h"

namespace palladion::render::coverage2d::testing {

class KeptScenes {
 public:
  explicit KeptScenes(uint32_t seed) : rng_(seed), paints_(seed ^ 0x9e37) {}

  using Content = std::shared_ptr<const scene::PictureContent>;
  // `half`: how far its draws lie from its middle, about. `ground`: one that shows everywhere within that is first.
  Content content(float half, int draws, bool ground, bool folds) {
    std::vector<scene::Draw2> all;
    if (ground) {
      scene::Draw2 d;
      d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-half, -half}, {half, -half}, {half, half}, {-half, half}}));
      d.transform = {1, 0, 0, 1, 0, 0};
      d.color = {float(unit()), float(unit()), float(unit()), 1}, d.opacity = 1;
      if (pick(2)) {
        scene::Gradient g;
        g.stops = scene::make_stop_list({{0, {.1f, .2f, .5f, 1}}, {1, {1, .7f, .3f, 1}}}, schema::Interpolation::OkLab, false);
        g.from = {0, half}, g.to = {.3f * half, -half};
        d.paint = scene::PaintKind::Linear, d.color = {0, 0, 0, 1}, d.gradient = std::make_shared<scene::Gradient>(std::move(g));
      }
      all.push_back(d);
    }
    for (int i = 0; i < draws; ++i) all.push_back(paints_.draw(half * .6f, false));
    std::vector<scene::DrawGroup> groups;
    if (folds && all.size() > 1) groups.push_back({.first = 0, .last = uint32_t(all.size()), .opacity = .7f});
    return scene::make_picture_content(std::move(all), std::move(groups));
  }
  // A lamp with a glow that adds light, three times as wide, in a group of their own.
  static Content lamp(float half) {
    std::vector<scene::Draw2> all;
    for (const float r : {half / 3, half}) {
      scene::Draw2 d;
      d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 1, 1, 4}, {{r, 0}, {.5f * r, .8f * r}, {-.5f * r, .8f * r}, {-r, 0}, {-.5f * r, -.8f * r}, {.5f * r, -.8f * r}}));
      d.transform = {1, 0, 0, 1, 0, 0}, d.opacity = 1;
      d.color = r == half ? std::array<float, 4>{.6f, .3f, .1f, .8f} : std::array<float, 4>{.2f, .2f, .3f, 1};
      if (r == half) d.blend = schema::BlendMode::Plus;
      all.push_back(d);
    }
    return scene::make_picture_content(std::move(all), {{.first = 0, .last = 2, .isolate = true}});
  }
  // `m` takes its space to the frame's, y up, a pixel a unit; it rests at `rest`.
  static scene::Draw2 layer(const Content& c, const scene::Affine2d& m, float rest, uint32_t entity, float alpha = 1, bool kept = true) {
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::whole();
    d.transform = {1, 0, 0, 1, 0, 0};
    d.opacity = 1, d.entity = entity;
    scene::paint_with(d, scene::make_soft_picture(c, {0, 0}, schema::Interpolation::Encoded, false), m, std::nullopt, alpha, false, kept ? rest : 0);
    return d;
  }
  static scene::Affine2d even(double scale, double turn, bool mirrored, double x, double y) {
    const double c = scale * std::cos(turn), s = scale * std::sin(turn);
    return mirrored ? scene::Affine2d{c, s, s, -c, x, y} : scene::Affine2d{c, s, -s, c, x, y};
  }
  static std::shared_ptr<const scene::FrameDescription> frame(std::vector<scene::Draw2> draws, int width, int height, std::vector<scene::DrawGroup> groups = {},
                                                              std::optional<scene::Vec3> base = {}) {
    scene::DescriptionBuilder db;
    scene::View view;
    view.background = {.1f, .3f, .2f};
    view.frame_size = {float(width), float(height)};
    db.view(view);
    db.overlay_step(std::move(draws), std::nullopt, base, std::move(groups));
    return db.finish();
  }

  PaintScene scene(std::string name, int width, int height, int layers, bool mixed) {
    std::vector<scene::Draw2> all;
    const float half = .5f * float(std::max(width, height));
    std::vector<Content> made;
    uint32_t entity = 100;
    for (int i = 0; i < layers; ++i) {
      const bool ground = i == 0 || !pick(5);
      const auto& c = made.empty() || pick(4) ? made.emplace_back(content(half * (ground ? 1.4f : .3f + .6f * float(unit())), 1 + int(pick(4)), ground, !pick(3))) : made[pick(uint32_t(made.size()))];
      const double scale = std::exp2(signed_(1.5)), turn = !pick(3) ? signed_(3) : !pick(3) ? std::numbers::pi / 2 : 0;
      auto m = even(scale, turn, !pick(4), signed_(half), signed_(half));
      if (turn == 0 && !pick(3)) m[3] *= std::exp2(signed_(2));  // squashed
      all.push_back(layer(c, m, float(scale * std::exp2(signed_(1))), ++entity, pick(3) ? 1 : float(unit())));
      if (mixed && pick(2)) all.push_back(paints_.draw(half * .5f, false));
    }
    if (mixed) all.push_back(layer(made[0], {.5, 0, .3, .7, 0, 0}, 1, ++entity));  // sheared, so drawn on the frame's own pixels
    std::vector<scene::DrawGroup> groups;
    if (mixed && !pick(2)) groups.push_back({.first = 1, .last = uint32_t(all.size()), .opacity = .8f});
    return {std::move(name), frame(std::move(all), width, height, std::move(groups)), width, height};
  }

  static std::vector<PaintScene> all() {
    std::vector<PaintScene> out;
    for (uint32_t i = 0; i < 24; ++i)
      out.push_back(KeptScenes(i + 1).scene("kept " + std::to_string(i), 90 + 11 * int(i), 70 + 5 * int(i), i % 6 == 5 ? 20 : 1 + int(i % 5), i % 2));
    // So wide that the frame looks at the corner where four of its parts meet; and on a frame of many tiles.
    KeptScenes wide(77);
    const auto c = wide.content(2100, 9, true, false);
    out.push_back({"kept, four parts", frame({layer(c, even(1, 0, false, 10.3, -7.8), 1, 1), layer(c, even(1, .02, true, 30, 5), 1, 2, .5f)}, 320, 200), 320, 200});
    {  // and where a blurred picture lies over that corner, which all four read
      const auto box = [](float half, std::array<float, 4> color) {
        scene::Draw2 d;
        d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-half, -half}, {half, -.7f * half}, {half, half}, {-half, .8f * half}}));
        d.transform = {1, 0, 0, 1, 0, 0}, d.color = color, d.opacity = 1;
        return d;
      };
      scene::Draw2 glow = box(1900, {1, 1, 1, 1});
      scene::paint_with(glow, scene::make_soft_picture(scene::make_picture_content({box(70, {.9f, .4f, .2f, .8f})}, {}), {11, 6}, schema::Interpolation::Linear, false), even(1.1, .3, false, 4, -9), std::nullopt, .9f, false);
      out.push_back({"kept, blurred", frame({layer(scene::make_picture_content({box(2100, {.1f, .3f, .5f, 1}), glow}, {}), even(1, 0, false, 10.3, -7.8), 1, 1)}, 320, 200), 320, 200});
    }
    // One that the front passes can't take, with too many draws in one place, so that the CPU makes it; on one that they can.
    KeptScenes deep(79);
    std::vector<scene::Draw2> heap;
    for (int i = 0; i < 600; ++i) {
      scene::Draw2 d;
      const float x = float(deep.signed_(9)), y = float(deep.signed_(9));
      d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 4}, {{x - 9, y - 7}, {x + 9, y - 6}, {x, y + 8}}));
      d.transform = {1, 0, 0, 1, 0, 0};
      d.color = {float(deep.unit()), float(deep.unit()), float(deep.unit()), .02f}, d.opacity = 1;
      heap.push_back(d);
    }
    out.push_back({"kept, by the CPU", frame({layer(deep.content(60, 2, true, false), even(1, 0, false, 3.4, 1), 1, 1),
                                             layer(scene::make_picture_content(std::move(heap), {}), even(1, .1, false, 5.2, -3.3), 1, 2)}, 96, 64), 96, 64});
    {  // light that is brighter than what it lies on: laid, and among draws that multiply
      const auto c = lamp(40);
      scene::Draw2 shade = layer(wide.content(50, 2, true, false), even(1, 0, false, 9, 4), 1, 2);
      shade.blend = schema::BlendMode::Multiply;
      out.push_back({"kept, a lamp", frame({layer(c, even(1, 0, false, .3, 2), 1, 1), layer(c, even(1.2, .3, false, 20, -9), 1, 3, .7f)}, 120, 90), 120, 90});
      out.push_back({"kept, a lamp in shade", frame({layer(c, even(1, 0, false, .3, 2), 1, 1), shade, layer(c, even(1.2, .3, false, 20, -9), 1, 3)}, 120, 90), 120, 90});
    }
    // Other draws between layers, as a film's figures between its ground and what stands before them: solids alone, any paint,
    // light, and one that multiplies, under which no layer may lie; on a colour, and in a group of their own.
    for (uint32_t i = 0; i < 12; ++i) {
      KeptScenes film(90 + i);
      std::vector<scene::Draw2> all;
      std::vector<scene::DrawGroup> groups;
      const auto put = [&](int n, uint32_t entity) {
        for (int k = 0; k < n; ++k) all.push_back(layer(film.content(k || i % 3 == 1 ? 45 : 120, 2, i % 3 != 1, k), even(1, i % 4 == 3 ? .2 : 0, false, film.signed_(30), film.signed_(30)), 1, entity + uint32_t(k), i % 5 ? 1 : .6f));
      };
      put(2, 1);
      const uint32_t first = uint32_t(all.size());
      for (int k = 0; k < 5; ++k) {
        scene::Draw2 d = film.paints_.draw(40, false);
        if (i < 6) d.paint = scene::PaintKind::Solid, d.gradient = nullptr, d.color = {.2f * float(k), .4f, .7f, k % 2 ? .5f : 1}, d.opacity = 1;
        if (i == 7 && k == 2) put(1, 30);
        d.entity = 20 + uint32_t(k);
        if (i == 8 || (i == 4 && k == 4)) d.blend = schema::BlendMode::Plus;
        if (i == 9 && k == 1) d.blend = schema::BlendMode::Multiply;
        all.push_back(d);
      }
      if (i % 4 == 2) groups.push_back({.first = first, .last = uint32_t(all.size()), .opacity = .7f});
      if (i != 5) put(2, 40);
      out.push_back({"kept, about others " + std::to_string(i), frame(std::move(all), 150, 100, std::move(groups), i % 3 == 1 ? std::optional(scene::Vec3{.9f, .8f, .6f}) : std::nullopt), 150, 100});
    }
    // On a colour, layers under draws, groups and clips that multiply or screen, as a film's shadows and shafts of light, and
    // layers that do; beside such as add light, and modes that take other factors, or none.
    for (uint32_t i = 0; i < 14; ++i) {
      using enum schema::BlendMode;
      KeptScenes film(150 + i);
      std::vector<scene::Draw2> all;
      std::vector<scene::DrawGroup> groups;
      const auto put = [&](schema::BlendMode blend, uint32_t entity) {
        all.push_back(layer(film.content(blend == Normal ? 110 : 45, 2, blend == Normal && entity == 1, entity), even(1, i % 4 == 3 ? .2 : 0, false, film.signed_(30), film.signed_(30)), 1, entity, .85f));
        all.back().blend = blend;
      };
      const auto draws = [&](std::initializer_list<schema::BlendMode> blends) {
        for (const schema::BlendMode b : blends) {
          scene::Draw2 d = film.paints_.draw(40, false);
          if (i % 2) d.paint = scene::PaintKind::Solid, d.gradient = nullptr, d.color = {.3f, .5f, .8f, 1}, d.opacity = .8f;
          d.blend = b, d.entity = 100 + uint32_t(all.size());
          all.push_back(d);
        }
      };
      const auto group = [&](scene::DrawGroup g, std::initializer_list<schema::BlendMode> blends) {
        g.first = uint32_t(all.size());
        draws(blends);
        g.last = uint32_t(all.size());
        groups.push_back(g);
      };
      put(Normal, 1), put(Normal, 2);
      if (i == 0 || i == 1) draws({Multiply, Multiply});
      if (i == 2 || i == 3) draws({Screen, Screen}), put(Normal, 3), draws({Multiply});
      if (i == 4 || i == 5) draws({Normal, Multiply, Screen, Normal, Exclusion, HardLight, Atop});
      if (i == 6) draws({Multiply, Plus, Screen});
      if (i == 7) group({.blend = Multiply, .opacity = .6f}, {Normal, Normal}), put(Normal, 3), group({.clipped = true}, {Normal, Multiply, Multiply});
      if (i == 8 || i == 9) put(Multiply, 3), put(Normal, 4), put(Screen, 5);
      if (i == 10) group({.clipped = true}, {Normal, Plus, Multiply}), put(Normal, 3), draws({Multiply});
      if (i == 11) draws({SoftLight}), put(Normal, 3), draws({Normal, Multiply});
      if (i == 12)
        for (uint32_t k = 0; k < 5; ++k) draws({Multiply, Screen, Normal}), put(k % 2 ? Normal : Multiply, 10 + k);
      if (i == 13) put(Multiply, 3), draws({Multiply});
      out.push_back({"kept, in shade " + std::to_string(i), frame(std::move(all), 150, 100, std::move(groups), scene::Vec3{.9f, .8f, .6f}), 150, 100});
    }
    // Layers inside groups, as a shot of several planes has them that an iris opens on, or that fades or is masked: beside a
    // draw of the frame's own, in a clip, under a mask of a layer, in a group of a mode, in one group and in one inside it.
    for (uint32_t i = 0; i < 8; ++i) {
      KeptScenes shot(110 + i);
      std::vector<scene::Draw2> all;
      const auto put = [&](float half, bool ground, uint32_t entity) {
        all.push_back(layer(shot.content(half, 2, ground, entity == 3), even(1, i % 4 == 3 ? .2 : 0, false, shot.signed_(20), shot.signed_(20)), 1, entity, i == 5 ? .6f : 1));
      };
      put(120, true, 1);
      const bool clipped = i % 2, masked = i >= 4;
      if (clipped) {
        scene::Draw2 d;
        d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 1, 4}, {{-50.3f, -20}, {10, -41.5f}, {52, 3}, {8, 39}, {-44, 22}}));
        d.transform = {1, 0, 0, 1, 0, 0}, d.color = {0, 0, 0, 1}, d.opacity = 1;
        all.push_back(d);
      }
      put(120, true, 2);
      const uint32_t inner = uint32_t(all.size());
      put(60, false, 3);
      all.push_back(shot.paints_.draw(40, false));
      put(60, false, 4);
      const uint32_t held = uint32_t(all.size());
      if (masked) put(70, i % 2, 5);
      const uint32_t last = uint32_t(all.size());
      std::vector<scene::DrawGroup> groups{{.first = 1, .last = last, .mask_first = masked ? held : 0, .mask = !masked ? schema::MaskKind::None : i % 3 ? schema::MaskKind::Alpha : schema::MaskKind::Luminance,
                                            .clipped = clipped, .isolate = i % 3 == 1, .opacity = i % 4 == 2 ? 1 : .7f}};
      if (i % 3 != 2) groups.push_back({.first = inner, .last = held, .blend = i % 3 ? schema::BlendMode::Screen : schema::BlendMode::Normal, .opacity = .8f});
      put(40, false, 6);
      out.push_back({"kept, in groups " + std::to_string(i), frame(std::move(all), 150, 100, std::move(groups)), 150, 100});
    }
    // A hundred of them on one another, half of what they show of nothing.
    KeptScenes many(78);
    std::vector<scene::Draw2> all;
    std::vector<Content> made;
    for (int i = 0; i < 7; ++i) made.push_back(many.content(40, 2, false, i % 2));
    for (uint32_t i = 0; i < 100; ++i) all.push_back(layer(made[i % 7], even(.8 + .004 * i, 0, false, many.signed_(60), many.signed_(40)), 1, i + 1, .7f));
    out.push_back({"kept, a hundred", frame(std::move(all), 160, 100), 160, 100});
    return out;
  }

 private:
  uint32_t pick(uint32_t n) { return rng_() % n; }
  double unit() { return double(rng_() >> 8) * 0x1p-24; }
  double signed_(double k) { return k * (2 * unit() - 1); }
  std::mt19937 rng_;
  PaintScenes paints_;
};

}  // namespace palladion::render::coverage2d::testing
