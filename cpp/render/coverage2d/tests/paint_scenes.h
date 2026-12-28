// Frames of gradients and blends for the executors' tests: every kind, spread and mode, over edges, whole tiles and one
// another, squeezed below a pixel and stretched past the frame.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>
#include <random>
#include <span>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/scene/description.h"
#include "palladion/scene/pictures.h"
#include "palladion/scene/rest.h"

namespace palladion::render::coverage2d::testing {

// Images that the scenes name: noise, stripes and a disc with a soft edge, opaque and not, from one pixel to a few hundred.
inline std::span<const uint8_t> scene_images(const ir::Hash& hash) {
  static const auto all = [] {
    constexpr std::array<std::array<uint32_t, 2>, 8> sizes{{{1, 1}, {7, 5}, {64, 64}, {33, 90}, {200, 3}, {257, 129}, {300, 200}, {512, 400}}};
    std::vector<std::vector<uint8_t>> out;
    std::mt19937 rng(7);
    for (size_t n = 0; n < sizes.size(); ++n) {
      const auto [w, h] = sizes[n];
      std::vector<uint8_t> v(size_t(w) * h * 4);
      for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x) {
          uint8_t* p = v.data() + 4 * (size_t(y) * w + x);
          const double r = std::hypot((x + .5) / w - .5, (y + .5) / h - .5);
          const uint32_t noise = rng();
          for (size_t k = 0; k < 3; ++k) p[k] = uint8_t(n % 3 == 0 ? noise >> (8 * k) : (x / 3 + y / (k + 2)) % 2 ? 230 - 40 * k : 20 + 60 * k);
          p[3] = uint8_t(n % 2 ? std::clamp(255 * (6 - 14 * r), 0., 255.) : 255);
        }
      flatbuffers::FlatBufferBuilder b;
      b.Finish(schema::CreateImageData(b, w, h, b.CreateVector(v)));
      out.emplace_back(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    }
    return out;
  }();
  // Pictures of numbers: a hill whose slopes are about 1 in the picture's lengths, waves, and noise.
  static const auto numbers = [] {
    constexpr std::array<std::array<uint32_t, 3>, 6> sizes{{{3, 3, 1}, {12, 9, 2}, {40, 40, 2}, {25, 60, 4}, {130, 70, 3}, {200, 200, 2}}};
    std::vector<std::vector<uint8_t>> out;
    std::mt19937 rng(11);
    for (size_t n = 0; n < sizes.size(); ++n) {
      const auto [w, h, channels] = sizes[n];
      std::vector<uint16_t> v;
      for (uint32_t y = 0; y < h; ++y)
        for (uint32_t x = 0; x < w; ++x)
          for (uint32_t k = 0; k < channels; ++k) {
            const double a = (x + .5) / w, b = (y + .5) / h, r = std::hypot(a - .4 - .1 * k, b - .5);
            const double value = n == 1 ? double(rng() % 65536) / 65535 : k % 2 ? .5 + .5 * std::sin(6 * a + 4 * b) : n % 2 ? .5 + .3 * std::sin(9 * a) * std::cos(7 * b + k) : r;
            v.push_back(uint16_t(std::lround(std::clamp(value, 0., 1.) * 65535)));
          }
      flatbuffers::FlatBufferBuilder b;
      b.Finish(schema::CreateImageData(b, w, h, 0, b.CreateVector(v), uint8_t(channels)));
      out.emplace_back(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    }
    return out;
  }();
  constexpr uint8_t kMark = 0xa5, kNumbers = 0xa6;
  if (hash.bytes[1] == kNumbers) return hash.bytes[0] < numbers.size() ? std::span<const uint8_t>(numbers[hash.bytes[0]]) : std::span<const uint8_t>{};
  return hash.bytes[1] == kMark && hash.bytes[0] < all.size() ? std::span<const uint8_t>(all[hash.bytes[0]]) : std::span<const uint8_t>{};
}
inline ir::Hash scene_image(uint32_t n) {
  ir::Hash h{};
  h.bytes[0] = uint8_t(n), h.bytes[1] = 0xa5;
  return h;
}

inline ir::Hash scene_numbers(uint32_t n) {
  ir::Hash h{};
  h.bytes[0] = uint8_t(n), h.bytes[1] = 0xa6;
  return h;
}

struct PaintScene {
  std::string name;
  std::shared_ptr<const scene::FrameDescription> frame;
  int width, height;
};

// A shape as wide as anything here, painted by a form of about `size` whose lamps light it in strokes, and which other forms shade.
// Its strokes are of about a unit, three or nine; torn or not; its shadows hard, soft or softer with distance; and in half of the
// variants, 0 to 17, the strokes lie on a net that bends.
inline scene::Draw2 lit_strokes(uint32_t variant, double size) {
  using Shape = scene::FormPiece::Shape;
  const uint32_t strokes = variant % 3, torn = variant / 3 % 3;
  const auto capsule = [&](std::array<double, 4> a, std::array<double, 4> b, double flat) {
    scene::FormPiece p;
    p.shape = Shape::Capsule, p.flat = flat;
    for (size_t k = 0; k < 4; ++k) p.from[k] = size * a[k], p.to[k] = size * b[k];
    return p;
  };
  const auto stops = [](std::array<float, 4> a, std::array<float, 4> b) { return scene::make_stop_list({{0, a}, {1, b}}, schema::Interpolation::Encoded, false); };
  scene::FormUse f;
  f.form = scene::make_form(.1 * size, {capsule({-.8, -.3, 0, .4}, {.5, .3, .1, .3}, .8), capsule({.4, -.5, 0, .35}, {.4, -.5, 0, .35}, 1)});
  f.place = {.96, .28, -.28, .96, 3, -2}, f.base = {.45f, .3f, .25f, 1};
  scene::FormLight sun, lamp;
  sun.stops = stops({.95f, .8f, .55f, 0}, {.95f, .8f, .55f, .9f}), sun.far = true, sun.lamp = {.5, .6, .62}, sun.at = .3, sun.softness = .12, sun.grain = .8, sun.shadowed = 1;
  lamp.stops = stops({.2f, .35f, .6f, 0}, {.2f, .35f, .6f, .6f}), lamp.lamp = {-size, .7 * size, 1.1 * size}, lamp.at = .55, lamp.softness = .3, lamp.reach = 3 * size, lamp.gain = 1.4, lamp.add = true, lamp.grain = .3,
  lamp.shadowed = .7;
  f.lights = {sun, lamp};
  const double g = std::array{1., 3., 9.}[strokes];
  f.strokes = scene_image(6), f.strokes_u = f.strokes_v = schema::Spread::Repeat, f.strokes_place = {g, 0, .2 * g, -g, 5, 7};
  f.stroke_reach = 2 * g, f.stroke_share = .5, f.torn = std::array{0., .6, 1.}[torn];
  f.casters.push_back({scene::make_form(0, {capsule({-.5, .5, .75, .12}, {.7, .1, .6, .16}, 1)}), {1, 0, 0, 1, 0, 0}, 0, 1});
  f.casters.push_back({scene::make_form(0, {capsule({0, -.4, .6, .1}, {.1, -.9, .7, .1}, .7)}), {.8, .3, -.3, .8, 0, 0}, .1 * size, .6});
  f.shadow_reach = variant % 2 ? 2 * size : 0, f.shadow_softness = torn == 1 ? 0 : .04 * size, f.shadow_spread = variant % 4 ? .2 : 0, f.shadow_lift = .02 * size;
  scene::Draw2 d;
  const float w = 1000;
  d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-w, -w}, {w, -w}, {w, w}, {-w, w}}));
  d.transform = {1, 0, 0, 1, 0, 0}, d.color = {0, 0, 0, 1}, d.opacity = 1, d.entity = 3;
  d.paint = scene::PaintKind::Form, d.form = scene::make_form_use(std::move(f));
  if (variant >= 9) {
    constexpr uint32_t n = 24;
    const double wide = 6 * size;
    std::vector<scene::Vec2> rest, now;
    std::vector<uint32_t> triangles;
    for (uint32_t j = 0; j <= n; ++j)
      for (uint32_t i = 0; i <= n; ++i) {
        const double u = wide * (2. * i / n - 1), v = wide * (2. * j / n - 1);
        rest.push_back({float(u), float(v)}), now.push_back({float(u + .1 * size * std::sin(2 * v / size)), float(v * 1.15 + .1 * size * std::sin(1.5 * u / size))});
        if (i == n || j == n) continue;
        const uint32_t a = j * (n + 1) + i, b = a + 1, c = a + n + 1, e = c + 1;
        for (const uint32_t t : {a, b, c, b, e, c}) triangles.push_back(t);
      }
    d.rest = scene::make_rest(scene::make_rest_net(std::move(rest), std::move(triangles)), std::move(now), scene::Affine2d{1, 0, 0, 1, 0, 0});
  }
  return d;
}

class PaintScenes {
 public:
  explicit PaintScenes(uint32_t seed) : rng_(seed) {}

  std::shared_ptr<const scene::StopList> list() {
    std::vector<scene::GradientStop> stops;
    const int n = 1 + int(pick(5));
    std::vector<float> places;
    for (int i = 0; i < n; ++i) places.push_back(i && !pick(3) ? places.back() : float(unit()));  // a third are hard
    std::ranges::sort(places);
    const bool opaque = pick(2);
    for (const float p : places) stops.push_back({p, colour(opaque)});
    return scene::make_stop_list(std::move(stops), schema::Interpolation(pick(3)), pick(2));
  }
  scene::Grain grain(double pixel, double size) {
    scene::Grain g;
    g.image = scene_image(pick(8)), g.strength = pick(3) ? unit() : 1, g.place = {pixel, 0, .2 * pixel, -pixel, signed_(size), signed_(size)};
    g.wrap_u = g.wrap_v = pick(2) ? schema::Spread::Repeat : schema::Spread::Pad;
    return scene::make_grain(g);
  }
  std::shared_ptr<const scene::Gradient> gradient(bool radial, float size) {
    auto g = std::make_shared<scene::Gradient>();
    g->stops = !lists_.empty() && !pick(3) ? lists_[pick(uint32_t(lists_.size()))] : lists_.emplace_back(list());
    g->spread = schema::Spread(pick(3));
    g->from = {signed_(size), signed_(size)}, g->to = {signed_(size), signed_(size)};
    if (radial) {
      g->to_radius = size * unit(), g->from_radius = pick(3) ? 0 : size * unit();
      if (!pick(3)) g->from = g->to;
    }
    // Now and then so small that a period is less than a pixel, or far larger than the frame.
    const double s = !pick(4) ? std::exp2(signed_(8)) : 1, turn = unit() * 6;
    g->place = {s * std::cos(turn), s * std::sin(turn), -.7 * s * std::sin(turn), .7 * s * std::cos(turn), signed_(size), signed_(size)};
    return g;
  }
  scene::Draw2 draw(float half_width, bool blends) {
    scene::Draw2 d;
    std::vector<scene::Vec2> p;
    std::vector<uint8_t> v;
    const float r = half_width * float(.1 + 1.3 * unit()), turn = float(unit() * 6);
    const int n = 3 + int(pick(9));
    for (int i = 0; i < n; ++i) {
      const float a = turn + float(i * 2 * std::numbers::pi / n), k = i % 2 && pick(2) ? .5f * r : r;
      v.push_back(i ? 1 : 0), p.push_back({k * std::cos(a), k * std::sin(a)});
    }
    v.push_back(4);
    d.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(v), std::move(p)));
    d.transform = {1, 0, 0, 1, float(signed_(half_width)), float(signed_(half_width))};
    d.fill_rule = schema::FillRule(pick(2));
    if (!pick(4)) d.fill_rule = schema::FillRule::NonZero, d.stroke = scene::Stroke{r * .3f, schema::LineJoin::Round, schema::LineCap::Round, 4};
    d.opacity = pick(2) ? 1 : float(.2 + .8 * unit());
    d.entity = ++entity_;
    if (pick(4)) {
      d.paint = pick(2) ? scene::PaintKind::Linear : scene::PaintKind::Radial;
      d.gradient = gradient(d.paint == scene::PaintKind::Radial, r);
      d.color = {0, 0, 0, pick(3) ? 1 : float(unit())};
    } else d.color = colour(pick(2));
    if (blends && pick(2)) d.blend = schema::BlendMode(1 + pick(int(schema::BlendMode::MAX)));
    return d;
  }
  // One of six of the blurs grows, one way or in perspective; told apart from the rest, so that the scenes are the ones they were.
  bool pick_growing() { return growing_() % 6 == 0; }
  scene::SoftPaint growing(const scene::SoftPaint& even, float half_width) {
    const auto one = [&] { return double(growing_() % 2001) / 1000 - 1; };
    const double by = 1.5 / half_width;
    ir::Growth g{{one(), by * one(), by * one()}, {0, 0}};
    if (growing_() % 2) g.horizon = {.6 / half_width * one(), .6 / half_width * one()};
    scene::SoftPaint out = even;
    const scene::SoftPicture& p = *even.picture;
    out.picture = scene::make_soft_picture(p.content, p.sigma, p.light, p.alpha, false, false, g).picture;
    return out;
  }
  // Paints `d` with a blurred picture of a few draws, now and then with one inside: from far below a pixel to a third of
  // the frame, round, oblong or along one axis alone, in either light, its own colours, a tint or an inverse, turned,
  // sheared and squeezed.
  void soften(scene::Draw2& d, float half_width, int deep = 0) {
    std::vector<scene::Draw2> content;
    for (int i = 0, n = 1 + int(pick(3)); i < n; ++i) {
      content.push_back(draw(half_width * .6f, deep == 0));
      if (deep < 2 && !pick(4)) soften(content.back(), half_width * .5f, deep + 1);
      else if (images_ && pick(2)) image(content.back(), half_width * .5f);
    }
    const bool tinted = pick(2), inverse = tinted && !pick(4);
    const double sigma = half_width * std::exp2(-9 * unit()), other = !pick(4) ? 0 : pick(2) ? sigma : sigma * std::exp2(signed_(5));
    const auto even = scene::make_soft_picture(scene::make_picture_content(std::move(content)), {sigma, other},
                                               pick(2) ? schema::Interpolation::Linear : schema::Interpolation::Encoded, tinted);
    const auto soft = pick_growing() ? growing(even, half_width) : even;
    const double turn = pick(2) ? unit() * 6 : 0, squeeze = pick(3) ? .5 + unit() : unit() * .02;
    if (!inverse && !pick(3)) d.geometry = scene::GeometryRef::whole(), d.stroke.reset();
    d.gradient = nullptr;
    scene::paint_with(d, soft, {std::cos(turn), std::sin(turn), -squeeze * std::sin(turn), squeeze * std::cos(turn), signed_(half_width) * .3, signed_(half_width) * .3},
                      tinted ? std::optional(colour(pick(2))) : std::nullopt, pick(2) ? 1.f : float(unit()), inverse);
  }
  // Paints `d` with an image, from a pixel as large as a part of the frame to one of a hundredth of the frame's, turned,
  // sheared, squeezed and mirrored, now and then again and again, its alpha alone, its pixels as squares, or just as large as the frame's.
  void image(scene::Draw2& d, float half_width) {
    auto u = std::make_shared<scene::PictureUse>();
    const uint32_t n = pick(8);
    u->image = scene_image(n);
    const double s = pick(4) ? std::exp2(-7 + 10 * unit()) : 1, turn = pick(2) ? unit() * 6 : 0, squeeze = !pick(3) ? std::exp2(-6 * unit()) : 1;
    u->place = {s * std::cos(turn), s * std::sin(turn), s * squeeze * std::sin(turn), -s * squeeze * std::cos(turn), signed_(half_width), signed_(half_width)};
    if (!pick(4)) u->place[4] = std::round(u->place[4]), u->place[5] = std::round(u->place[5]);
    if (pick(2)) u->wrap_u = schema::Spread(pick(3)), u->wrap_v = schema::Spread(pick(3));
    u->tinted = !pick(4), u->inverse = u->tinted && pick(2), u->pixelated = !pick(3);
    const float alpha = pick(2) ? 1.f : float(unit());
    d.color = u->tinted ? colour(pick(2)) : scene::Vec4{0, 0, 0, alpha};
    d.gradient = nullptr, d.paint = scene::PaintKind::Picture, d.picture = std::move(u);
  }
  // Paints `d` with the light between one to five sets of distances: hard and soft, wide and narrow, with and without grain.
  void field(scene::Draw2& d, float half_width) {
    scene::FieldUse f;
    f.stops = !lists_.empty() && pick(2) ? lists_[pick(uint32_t(lists_.size()))] : lists_.emplace_back(list());
    if (!pick(3)) f.from = -1, f.to = .4 + unit();
    const double size = half_width * std::exp2(signed_(1.5)), turn = pick(2) ? unit() * 6 : 0, squeeze = pick(3) ? .6 + unit() : .05;
    const bool own = pick(2);  // the paint's lengths are the drawing's, or some of its own
    const double s = own ? 1 : size / 7;
    f.width = own ? size : 7, f.height = f.width * (.5 + unit());
    f.place = {s * std::cos(turn), s * std::sin(turn), -s * squeeze * std::sin(turn), s * squeeze * std::cos(turn), signed_(half_width), signed_(half_width)};
    constexpr std::array<uint8_t, 6> kChannels{1, 2, 2, 4, 3, 2};
    const bool hard = !pick(3);
    for (int k = 0, n = pick(3) ? 1 + int(pick(3)) : 1 + int(pick(5)); k < n; ++k) {
      scene::FieldSet set;
      const uint32_t picture = pick(6);
      set.picture = scene_numbers(picture), set.distance = uint8_t(pick(kChannels[picture]));
      if (!hard && pick(3)) set.softness = uint8_t(pick(kChannels[picture])), set.softness_high = f.width * .5 * unit();
      set.weight = pick(5) ? unit() : -.2 * unit();
      set.low = -f.width * (.2 + .3 * unit()), set.high = f.width * (.2 + .5 * unit());
      f.sets.push_back(set);
    }
    f.keeps_width = pick(4);
    f.offset = pick(2) ? 0 : signed_(f.width * .2);
    f.softness = hard ? 0 : pick(2) ? f.width * .3 * unit() : -f.width * .05 * unit();
    if (!pick(3)) {
      f.grain = scene_image(2 * pick(4)), f.grain_strength = signed_(1);
      const double g = std::exp2(signed_(2));
      f.grain_place = {g, 0, .2 * g, -g, signed_(half_width), signed_(half_width)};
      if (pick(2)) f.grain_u = schema::Spread(pick(3)), f.grain_v = schema::Spread(pick(3));
    }
    d.color = {0, 0, 0, pick(2) ? 1.f : float(unit())};
    d.gradient = nullptr, d.picture = nullptr, d.paint = scene::PaintKind::Field, d.field = scene::make_field(std::move(f));
  }
  // Paints `d` with a form under lights: capsules in a chain, balls, swells and heights at rest, melted or not, small and large,
  // lit from near and far, with and without strokes.
  void form(scene::Draw2& d, float half_width) {
    using Shape = scene::FormPiece::Shape;
    const double size = half_width * std::exp2(signed_(1.5)), s = pick(2) ? 1 : size / 5, unit_ = size / s;
    const auto mark = [&]() -> std::array<double, 4> { return {signed_(unit_), signed_(unit_), signed_(.4 * unit_), pick(12) ? unit_ * (.05 + .5 * unit()) : 0}; };
    std::vector<scene::FormPiece> pieces;
    auto last = mark();
    for (int k = 0, n = 1 + int(pick(pick(4) ? 6 : 30)); k < n; ++k) {
      scene::FormPiece p;
      const uint32_t of = pick(8);
      p.shape = of == 0 ? Shape::Swell : of == 1 && k < 3 ? Shape::Picture : Shape::Capsule;
      p.from = pick(3) ? last : mark(), p.to = pick(4) ? mark() : p.from, p.flat = pick(2) ? 1 : .3 + unit();
      last = p.to;
      if (p.shape == Shape::Picture) {
        constexpr std::array<uint8_t, 6> kChannels{1, 2, 2, 4, 3, 2};
        const uint32_t picture = pick(6);
        p.picture = scene_numbers(picture), p.channel = uint8_t(pick(kChannels[picture]));
        p.width = 2 * unit_, p.height = p.width * (.5 + unit()), p.low = -.3 * unit_ * unit(), p.high = unit_ * unit();
        p.place = {1, .1, -.1, 1, -unit_, -unit_};
      }
      pieces.push_back(p);
    }
    scene::FormUse f;
    f.form = scene::make_form(pick(3) ? unit_ * .3 * unit() : 0, std::move(pieces));
    const double turn = pick(2) ? unit() * 6 : 0, squeeze = pick(3) ? .6 + unit() : .05;
    f.place = {s * std::cos(turn), s * std::sin(turn), -s * squeeze * std::sin(turn), s * squeeze * std::cos(turn), signed_(.5 * half_width), signed_(.5 * half_width)};
    if (pick(4)) f.base = colour(pick(2));
    for (int k = 0, n = pick(6) ? 1 + int(pick(6)) : 0; k < n; ++k) {
      scene::FormLight l;
      l.stops = !lists_.empty() && pick(2) ? lists_[pick(uint32_t(lists_.size()))] : lists_.emplace_back(list());
      l.far = !pick(3), l.add = !pick(5);
      l.lamp = l.far ? std::array{signed_(1), signed_(1), signed_(1)} : std::array{signed_(3 * unit_), signed_(3 * unit_), unit_ * 2 * unit()};
      l.at = signed_(.8), l.softness = pick(3) ? .6 * unit() : 0;
      if (pick(2)) l.reach = unit_ * 3 * unit(), l.gain = .5 + 2 * unit(), l.cut = .6 * unit();
      if (!pick(4)) l.rim_from = .2 * unit(), l.rim_to = l.rim_from + .1 + .6 * unit();
      if (pick(2)) l.grain = signed_(1);
      if (!pick(3)) l.from = -1, l.to = .4 + unit();
      f.lights.push_back(std::move(l));
    }
    if (pick(2)) {
      f.strokes = scene_image(2 * pick(4)), f.stroke_reach = half_width * .3 * unit(), f.stroke_share = unit();
      const double g = std::exp2(signed_(2));
      f.strokes_place = {g, 0, .2 * g, -g, signed_(half_width), signed_(half_width)};
      if (pick(2)) f.strokes_u = schema::Spread(pick(3)), f.strokes_v = schema::Spread(pick(3));
    }
    if (!pick(3)) {  // over another paint
      scene::Draw2 under = d;
      under.gradient = nullptr, under.picture = nullptr, under.field = nullptr;
      const uint32_t of = pick(3);
      if (of == 0) image(under, half_width);
      else if (of == 1) field(under, half_width);
      else {
        under.paint = pick(2) ? scene::PaintKind::Linear : scene::PaintKind::Radial;
        under.gradient = gradient(under.paint == scene::PaintKind::Radial, half_width), under.color = {0, 0, 0, pick(3) ? 1 : float(unit())};
        if (pick(2)) {
          auto grained = std::make_shared<scene::Gradient>(*under.gradient);
          grained->grain = grain(.02 * half_width * std::exp2(signed_(3)), half_width);
          under.gradient = std::move(grained);
        }
      }
      f.base = {}, f.surface = std::make_shared<const scene::FormSurface>(scene::FormSurface{under.paint, under.color, under.gradient, under.picture, under.field});
      const auto factor = [&] { return std::array{3 * unit(), 3 * unit(), 3 * unit()}; };
      f.shade = factor(), f.shade_sheen = .3 * unit();
      for (scene::FormLight& l : f.lights)
        if (pick(4)) l.on_base = true, l.factor = factor(), l.sheen = unit();
    }
    d.color = {0, 0, 0, pick(2) ? 1.f : float(unit())};
    const auto kept = rng_;  // so that the scenes after it are the ones they were
    const size_t lists = lists_.size();
    if (!f.lights.empty() && pick(2)) {
      for (int k = 0, n = 1 + int(pick(4)); k < n; ++k) {
        std::vector<scene::FormPiece> bodies;
        for (int i = 0, m = 1 + int(pick(pick(8) ? 6 : 40)); i < m; ++i) {
          scene::FormPiece p;
          p.from = mark(), p.to = pick(4) ? mark() : p.from, p.flat = pick(2) ? 1 : .3 + unit();
          for (auto* at : {&p.from, &p.to}) (*at)[2] += .5 * unit_;
          bodies.push_back(p);
        }
        const double a = unit() * 6, g = std::exp2(signed_(1)), h = pick(2) ? g : .1 + unit();
        f.casters.push_back({scene::make_form(0, std::move(bodies)), {g * std::cos(a), g * std::sin(a), -h * std::sin(a), h * std::cos(a), signed_(.5 * unit_), signed_(.5 * unit_)}, signed_(.3 * unit_),
                             pick(3) ? 1 : .1 + .9 * unit()});
      }
      f.shadow_reach = pick(3) ? 2 * unit_ * unit() : 0, f.shadow_softness = pick(3) ? .2 * unit_ * unit() : 0, f.shadow_lift = pick(2) ? .1 * unit_ * unit() : 0, f.shadow_spread = pick(2) ? .4 * unit() : 0;
      for (scene::FormLight& l : f.lights) l.shadowed = pick(3) ? unit() : 0;
      if (pick(2)) f.lights.back().shadowed = 1, f.lights.back().lamp = f.lights.front().lamp, f.lights.back().far = f.lights.front().far;
    }
    if (!f.strokes.is_zero() && pick(2)) f.torn = pick(3) ? unit() : 1;
    if (!f.lights.empty() && !pick(3)) {  // what is flat
      if (f.casters.empty()) f.shadow_reach = pick(3) ? 3 * unit_ * unit() : 0, f.shadow_softness = .1 * unit_ * unit(), f.lights.front().shadowed = 1;
      for (uint32_t k = 1 + pick(3); k; --k) {
        const uint32_t entities = entity_;
        scene::Draw2 by = d;
        soften(by, half_width, 1);
        entity_ = entities;
        auto shown = std::make_shared<scene::PictureUse>(*by.picture);
        if (!shown->tinted || shown->inverse || !shown->soft->growth.even()) shown->soft = scene::make_soft_picture(shown->soft->content, shown->soft->sigma, schema::Interpolation::Encoded, true).picture, shown->tinted = true, shown->inverse = false;
        const auto own = by.picture->soft;
        const double a = unit() * 6, g = std::exp2(signed_(1));
        const bool lies = pick(2), inverse = !pick(3);
        if (inverse && !pick(4)) shown->soft = scene::make_soft_picture(scene::make_picture_content({}), shown->soft->sigma, schema::Interpolation::Encoded, true).picture;  // of nothing
        f.casters.push_back({nullptr, {g * std::cos(a), g * std::sin(a), -g * std::sin(a), g * std::cos(a), signed_(.5 * unit_), signed_(.5 * unit_)}, lies ? .4 * unit_ * unit() : unit_ * unit(), pick(3) ? 1 : .1 + .9 * unit(), std::move(shown), lies, pick(2) ? .5 * unit_ * unit() : 0, inverse, pick(3) ? -1 : int32_t(pick(uint32_t(f.lights.size())))});
        scene::FormCaster& made = f.casters.back();
        if (made.lamp < 0 && pick(2)) made.lamp = int32_t(pick(uint32_t(f.lights.size()))), made.inverse = true;
        if (made.lamp < 0) continue;
        made.over_all = !lies && pick(2);
        if (!made.inverse || !pick(4)) continue;
        auto glass = std::make_shared<scene::PictureUse>(*made.picture);  // by its colours, one or many, blurred in either light
        glass->tinted = false, glass->soft = scene::make_soft_picture(own->content, own->sigma, pick(2) ? schema::Interpolation::Linear : schema::Interpolation::Encoded, false, false, true).picture;
        made.picture = std::move(glass);
      }
      // Each lamp by the first light that it gives, which those that take it alone name.
      for (size_t k = 0; k < f.lights.size(); ++k)
        f.lights[k].which = uint32_t(std::ranges::find_if(f.lights, [&](const auto& l) { return l.far == f.lights[k].far && l.lamp == f.lights[k].lamp; }) - f.lights.begin());
      for (auto& c : f.casters)
        if (c.lamp >= 0) c.lamp = int32_t(f.lights[size_t(c.lamp)].which);
      if (std::ranges::all_of(f.casters, [](const auto& c) { return c.lamp >= 0; }))
        for (auto& l : f.lights) l.shadowed = 0;
    }
    rng_ = kept, lists_.erase(lists_.begin() + ptrdiff_t(lists), lists_.end());
    d.gradient = nullptr, d.picture = nullptr, d.field = nullptr, d.paint = scene::PaintKind::Form, d.form = scene::make_form_use(std::move(f));
  }
  // Makes the edge of `d` soft: everywhere alike or by places, wider than the shape or hard, in colours by the depth, broken by
  // grain; and some shapes with a hole or crossing themselves.
  void soften_edge(scene::Draw2& d, float half_width) {
    if (d.stroke || d.geometry.kind == scene::GeometryRef::Kind::Whole) return;
    if (d.picture && d.picture->soft && !pick(2)) return;
    scene::EdgeUse e;
    const double size = half_width / std::max(1e-6, std::hypot(double(d.transform[0]), double(d.transform[1])));
    e.softness = pick(6) ? size * std::exp2(-4 * unit()) * (pick(6) ? .6 : 3) : 0;
    if (pick(3))
      for (uint32_t k = 1 + pick(5); k; --k) e.places.push_back({{signed_(size), signed_(size)}, pick(3) ? unit() : 0});
    if (!pick(3)) {
      std::vector<scene::GradientStop> stops;
      for (uint32_t k = 0, n = 1 + pick(5); k < n; ++k) stops.push_back({float(k) / float(n), {float(unit()), float(unit()), float(unit()), pick(2) ? 1.f : float(unit())}});
      e.stops = scene::make_stop_list(std::move(stops), schema::Interpolation::Encoded, pick(2));
      if (pick(2)) e.from = -.4 * unit(), e.to = e.from + (pick(4) ? unit() : 1e-3) + 1e-3;
    }
    if (pick(2)) {
      const double g = .02 * size * std::exp2(signed_(2));
      e.grain = grain(g, size);
    }
    d.edge = scene::make_edge(std::move(e));
    const auto kept = rng_;  // so that the scenes after it are the ones they were
    if (d.gradient && pick(3)) {
      auto g = std::make_shared<scene::Gradient>(*d.gradient);
      g->grain = grain(.02 * size * std::exp2(signed_(3)), size);
      d.gradient = std::move(g);
      if (pick(2)) d.edge = nullptr;
    }
    rng_ = kept;
  }
  // Lays the paint of `d` on a net: whole, bent, folded over itself, squeezed flat, with corners that are nowhere, off the
  // frame, smaller than what it paints, or so fine that its triangles are below a pixel.
  void bend(scene::Draw2& d, float half_width) {
    if ((d.paint == scene::PaintKind::Solid && !d.edge) || d.geometry.kind == scene::GeometryRef::Kind::Whole) return;
    if (d.picture && d.picture->soft && !(d.picture->soft->sigma[0] > 0 && d.picture->soft->sigma[1] > 0)) return;  // not drawn yet
    const uint32_t kind = pick(6), n = kind == 5 ? 40 : 1 + pick(9), m = kind == 5 ? 60 : 1 + pick(9);
    const double wide = half_width * (pick(3) ? 1.5 : .3), turn = unit() * 6, squeeze = std::exp2(signed_(2)), waves = unit() * 4;
    const double ox = pick(8) ? 0 : 5 * half_width, oy = signed_(half_width);
    std::vector<scene::Vec2> rest, now;
    for (uint32_t j = 0; j <= m; ++j)
      for (uint32_t i = 0; i <= n; ++i) {
        const double u = wide * (2. * i / n - 1), v = wide * (2. * j / m - 1);
        rest.push_back({float(u), float(v)});
        double x = u, y = v * squeeze;
        if (kind >= 2) {  // round an axis
          const double a = waves * v / wide;
          x = (u + 1.4 * wide) * std::cos(a) - 1.4 * wide, y = (u + 1.4 * wide) * std::sin(a);
        }
        if (kind == 3) x += signed_(.6 * wide / n), y += signed_(.6 * wide / m);
        if (kind == 4 && !pick(6)) x = pick(2) ? NAN : 0, y = 0;
        now.push_back({float(x * std::cos(turn) - y * std::sin(turn) + ox), float(x * std::sin(turn) + y * std::cos(turn) + oy)});
      }
    std::vector<uint32_t> triangles;
    for (uint32_t j = 0; j < m; ++j)
      for (uint32_t i = 0; i < n; ++i) {
        const uint32_t a = j * (n + 1) + i, b = a + 1, c = a + n + 1, e = c + 1;
        for (const uint32_t t : {a, b, c, b, e, c}) triangles.push_back(t);
      }
    d.rest = scene::make_rest(scene::make_rest_net(std::move(rest), std::move(triangles)), std::move(now), pick(2) ? scene::Affine2d{1, 0, 0, 1, 0, 0} : scene::Affine2d{.7, .3, -.2, 1.1, 3, -2});
    if (d.form && d.form->surface && pick(3)) {
      auto f = *d.form;
      auto s = *f.surface;
      s.at_rest = true, f.surface = std::make_shared<const scene::FormSurface>(std::move(s)), d.form = scene::make_form_use(std::move(f));
    }
  }
  // `three`: as over a 3D scene, plus alone and no base. `soft`: two draws of three are painted by blurred pictures;
  // `images`: by images, and some of those blurred; `fields`: by light between sets of distances; `nets`: two of three lie on
  // a drawing at rest; `forms`: two of three by a form under lights; `edges`: two of three have a soft edge.
  PaintScene scene(std::string name, int width, int height, int draws, bool blends, bool three = false, bool soft = false, bool images = false, bool fields = false,
                   bool nets = false, bool forms = false, bool edges = false) {
    std::vector<scene::Draw2> all;
    bool any = false;
    images_ = images;
    for (int i = 0; i < draws; ++i) {
      all.push_back(draw(.5f * float(width), blends));
      if (soft && pick(3)) soften(all.back(), .5f * float(width));
      if (images && pick(3)) image(all.back(), .5f * float(width));
      if (fields && (nets ? !pick(3) : pick(3) > 0)) all.back().geometry.kind == scene::GeometryRef::Kind::Whole ? void() : field(all.back(), .5f * float(width));
      if (forms && pick(3) && all.back().geometry.kind != scene::GeometryRef::Kind::Whole) form(all.back(), .5f * float(width));
      if (edges && pick(3)) soften_edge(all.back(), .5f * float(width));
      if (nets && pick(3)) bend(all.back(), .5f * float(width));
      auto& b = all.back().blend;
      if (three && b != schema::BlendMode::Normal) b = schema::BlendMode::Plus;
      any |= b != schema::BlendMode::Normal;
    }
    scene::DescriptionBuilder db;
    scene::View view;
    view.background = {.1f, .3f, .2f};
    view.frame_size = {float(width), float(height)};
    db.view(view);
    db.overlay_step(std::move(all), std::nullopt, any && !three ? std::optional(view.background) : std::nullopt, {}, three);
    return {std::move(name), db.finish(), width, height};
  }

  // For timing: "sky", one linear gradient over the frame; "sun", a radial one; "oklab", one of many entries; "hills",
  // a sky and forty large shapes in gradients; "glows", the same shapes adding light; "groups", "clips" and "masks",
  // the hills with their shapes in tens at 0.6, under a clip or a luminance mask. `solid`: with one colour each, no groups.
  std::shared_ptr<const scene::FrameDescription> timed(const std::string& name, int width, int height, bool solid) {
    const float w = .5f * float(width), h = .5f * float(height);
    std::vector<scene::Draw2> all;
    const bool sun = name == "sun", many = name == "oklab", hills = name == "hills", glows = name == "glows";
    const bool clips = name == "clips", masks = name == "masks", groups = clips || masks || name == "groups";
    if (!sun && !many && !hills && !glows && !groups && name != "sky") return nullptr;
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-w - 9, -h - 9}, {w + 9, -h - 9}, {w + 9, h + 9}, {-w - 9, h + 9}}));
    d.transform = {1, 0, 0, 1, 0, 0};
    d.color = {0, 0, 0, 1}, d.opacity = 1, d.entity = 1;
    scene::Gradient g;
    g.stops = scene::make_stop_list({{0, {.05f, .08f, .3f, 1}}, {.35f, {.4f, .2f, .5f, 1}}, {.7f, {.9f, .5f, .4f, 1}}, {1, {1, .85f, .5f, 1}}},
                                    many ? schema::Interpolation::OkLab : schema::Interpolation::Encoded, false);
    g.from = {0, h}, g.to = {many ? .5 * w : 0, -h};
    if (sun) g.from = g.to = {0, -.3 * h}, g.to_radius = 2 * h;
    d.paint = sun ? scene::PaintKind::Radial : scene::PaintKind::Linear;
    d.gradient = std::make_shared<scene::Gradient>(g);
    all.push_back(d);
    std::vector<scene::DrawGroup> in;
    for (int i = 0; i < (hills || glows || groups ? 40 : 0); ++i) {
      auto s = draw(h * .5f, false);
      if (!s.gradient) s.gradient = gradient(i % 2, h * .4f), s.paint = i % 2 ? scene::PaintKind::Radial : scene::PaintKind::Linear;
      s.color = {0, 0, 0, 1};
      s.transform[4] *= w / h;
      if (glows) s.blend = schema::BlendMode::Plus;
      all.push_back(s);
      if (!groups) continue;
      if (i % 10 == 0) in.push_back({.first = uint32_t(all.size() - 1), .clipped = clips, .opacity = .6f});
      auto& last = in.back();
      last.last = uint32_t(all.size());
      if (masks && i % 10 == 9) last.mask = scene::MaskKind::Luminance, last.mask_first = last.last - 1;
    }
    if (solid)
      for (auto& s : all) s.gradient = nullptr, s.paint = scene::PaintKind::Solid, s.blend = schema::BlendMode::Normal, s.color = {.3f, .5f, .7f, s.color[3]};
    scene::DescriptionBuilder db;
    scene::View view;
    view.frame_size = {float(width), float(height)};
    db.view(view);
    if (solid) in.clear();
    db.overlay_step(std::move(all), std::nullopt, glows && !solid ? std::optional(view.background) : std::nullopt, std::move(in));
    return db.finish();
  }

  static std::vector<PaintScene> all() {
    std::vector<PaintScene> out;
    for (uint32_t i = 0; i < 24; ++i)
      out.push_back(PaintScenes(i + 1).scene("paints " + std::to_string(i), 90 + 7 * int(i), 70 + 3 * int(i), i % 4 == 3 ? 60 : 9, i % 3 != 0, i % 3 == 1));
    out.push_back(PaintScenes(99).scene("paints, deep", 60, 50, 400, true));
    for (uint32_t i = 0; i < 16; ++i)
      out.push_back(PaintScenes(200 + i).scene("soft " + std::to_string(i), 100 + 9 * int(i), 80 + 5 * int(i), i % 4 == 3 ? 24 : 6, i % 3 != 0, i % 3 == 1, true));
    for (uint32_t i = 0; i < 20; ++i)
      out.push_back(PaintScenes(300 + i).scene("images " + std::to_string(i), 100 + 9 * int(i), 80 + 5 * int(i), i % 4 == 3 ? 24 : 6, i % 3 != 0, i % 3 == 1, i % 5 == 4, true));
    for (uint32_t i = 0; i < 16; ++i)
      out.push_back(PaintScenes(400 + i).scene("fields " + std::to_string(i), 100 + 9 * int(i), 80 + 5 * int(i), i % 4 == 3 ? 24 : 6, i % 3 != 0, i % 3 == 1, false, false, true));
    for (uint32_t i = 0; i < 24; ++i)
      out.push_back(PaintScenes(500 + i).scene("at rest " + std::to_string(i), 100 + 9 * int(i), 80 + 5 * int(i), i % 4 == 3 ? 24 : 6, i % 3 != 0, i % 3 == 1, i % 3 == 0, i % 2, true, true));
    for (uint32_t i = 0; i < 32; ++i)
      out.push_back(PaintScenes(600 + i).scene("forms " + std::to_string(i), 100 + 7 * int(i), 80 + 4 * int(i), i % 4 == 3 ? 24 : 6, i % 3 != 0, i % 3 == 1, i % 8 == 5, false, false, i % 2, true));
    for (uint32_t i = 0; i < 12; ++i)
      out.push_back(PaintScenes(700 + i).scene("edges " + std::to_string(i), 100 + 9 * int(i), 80 + 5 * int(i), i % 4 == 3 ? 24 : 6, i % 3 != 0, i % 3 == 1, i % 6 == 5, i % 4 == 2, false, i % 2, i % 5 == 4, true));
    // A screen seen from either side, over a receding floor or turned wall. One light
    // comes from behind, one is near. A shadow shares its lamp with the round limb.
    // The last three have a hard edge: a sheet's, one that lies over the page, and a colour's.
    for (int i = 0; i < 7; ++i) {
      const bool hard = i >= 4, page = i == 5;
      scene::Draw2 d;
      d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-105, -65}, {105, -65}, {105, 65}, {-105, 65}}));
      d.transform = {1, 0, 0, 1, 0, 0};
      d.color = {.8f, .2f, .1f, 1}, d.opacity = 1, d.entity = 1;
      auto pane = d;
      pane.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-36, -38}, {42, -26}, {38, 45}, {-45, 38}}));
      const auto content = scene::make_picture_content({pane});
      const bool tinted = i % 2 == 0;
      const auto blurred = [&](double width) {
        auto p = std::make_shared<scene::PictureUse>();
        p->tinted = tinted;
        p->soft = scene::make_soft_picture(content, {width, width}, schema::Interpolation::Encoded, tinted, false, !tinted).picture;
        return p;
      };
      scene::FormCaster c;
      if (hard) c.picture = blurred(0), c.softer = {blurred(.02), blurred(.05)};
      else c.picture = blurred(.5), c.softer = {blurred(1), blurred(2), blurred(4), blurred(8)};
      c.stands = std::make_shared<const std::array<double, 20>>(std::array<double, 20>{
          .6, 0, .8, -5, 1, 0, 0, 0, 0, 1, -.2, 0, 0, 0, -.005, 1, .9, .5, .04, .7});
      c.lamp = 0, c.shadow = tinted, c.inverse = i == 3 || page, c.over_all = i == 3;
      if (page) c.stands = nullptr, c.softer.clear(), c.shadow = false, c.rise = 20;
      scene::FormUse f;
      scene::FormPiece surface, ball;
      surface.shape = scene::FormPiece::Shape::Plane;
      surface.from = page ? std::array{0., 0., 1., 0.} : i < 2 ? std::array{0., 1., 0., 33.} : std::array{.6, 0., .8, 25.};
      surface.to = {0, 40, .005, 0};
      f.form = scene::make_form(0, {surface}), f.base = {.1f, .2f, .3f, 1};
      ball.from = {30, 0, 10, 10}, ball.to = {-5, 5, 15, 4};
      f.casters = {c, {scene::make_form(0, {ball})}};
      f.shadow_softness = 2, f.shadow_spread = .08;
      scene::FormLight l;
      l.stops = scene::make_stop_list({{0, {1, .8f, .5f, 1}}, {1, {.4f, .2f, .1f, .2f}}}, schema::Interpolation::Encoded, false);
      l.far = i % 2, l.lamp = l.far ? std::array{.1, .8, i == 1 ? -.6 : .6} : std::array{38., 80., 44.};
      l.shadowed = .7, l.at = .4, l.softness = 1.2;
      f.lights = {l};
      d.paint = scene::PaintKind::Form, d.form = scene::make_form_use(std::move(f));
      scene::DescriptionBuilder db;
      scene::View view;
      view.frame_size = {200, 120};
      db.view(view);
      db.overlay_step({d});
      out.push_back({"forms ground " + std::to_string(i), db.finish(), 200, 120});
    }
    // A red panel on a round form and a plane, under a blue sky. The two readers
    // must agree not just on the field, but on how it meets strokes and direct light.
    for (bool plane : {false, true}) {
      scene::Draw2 d;
      d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-3, -2}, {3, -2}, {3, 2}, {-3, 2}}));
      d.transform = {1, 0, 0, 1, 0, 0};
      d.color = {.9f, .2f, .1f, 1}, d.opacity = 1, d.entity = 1;
      auto room = std::make_shared<scene::WideRoom>();
      room->skies.push_back({{0, 1, 0, .03, .05, .25}});
      auto& panel = room->sheets.emplace_back();
      panel.kind = scene::WideSheet::Kind::Picture;
      panel.picture = scene::make_picture_content({d}, {}, {}, true);
      panel.sheet = {0,0,1,-3, 1,0,0,-2, 0,1,0,0, 0,0,0,1, 1,0,0,0};
      scene::FormUse f;
      scene::FormPiece part;
      part.shape = plane ? scene::FormPiece::Shape::Plane : scene::FormPiece::Shape::Capsule;
      part.from = plane ? std::array{0.,0.,1.,0.} : std::array{0.,0.,0.,2.};
      if (!plane) part.to = part.from;
      f.form = scene::make_form(0,{part});
      f.surface = std::make_shared<const scene::FormSurface>(scene::FormSurface{scene::PaintKind::Solid,{.8f,.67f,.81f,1}});
      f.shade = {.1,.08,.02};
      if (plane) {
        // A far lamp can prepare its border, not the varying light below it.
        // A lamp tinted by the underpaint needs the factor as well.
        scene::FormLight light;
        light.far = true, light.lamp = {0.,.8,.6}, light.at = .55, light.softness = .2;
        light.stops = scene::make_stop_list({{0,{1,.4f,.1f,.35f}},{1,{.1f,.3f,.7f,.25f}}},schema::Interpolation::Encoded,false);
        f.lights.push_back(light);
        light.on_base = true, light.factor = {.2,.4,.7};
        f.lights.push_back(light);
      }
      f.wide = std::make_shared<const scene::WideUse>(scene::WideUse{room,{1,0,0,1,0,0},{0,0,0,1}});
      d.paint = scene::PaintKind::Form, d.color = {0,0,0,1}, d.form = scene::make_form_use(std::move(f));
      scene::DescriptionBuilder db;
      scene::View view;
      view.frame_size = {6,4};
      db.view(view);
      db.overlay_step({d});
      out.push_back({plane ? "forms wide plane" : "forms wide figure", db.finish(), 162, 108});
      if (!plane) {
        auto brushed = *d.form;
        brushed.strokes = scene_image(2);
        brushed.strokes_place = {1.7,0,.2,-1.5,-3,2};
        brushed.stroke_reach = .4, brushed.stroke_share = .7;
        d.form = scene::make_form_use(std::move(brushed));
        scene::DescriptionBuilder mixed;
        mixed.view(view);
        mixed.overlay_step({d});
        out.push_back({"forms wide brush", mixed.finish(), 162, 108});
      }
    }
    // Alone over the whole frame, and nothing but a blend above an empty rest.
    for (const auto kind : {scene::PaintKind::Linear, scene::PaintKind::Radial}) {
      scene::Draw2 d;
      d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-300, -300}, {300, -300}, {300, 300}, {-300, 300}}));
      d.transform = {1, 0, 0, 1, 0, 0};
      d.color = {0, 0, 0, 1}, d.opacity = 1, d.entity = 5, d.paint = kind;
      scene::Gradient g;
      g.stops = scene::make_stop_list({{0, {.1f, .2f, .5f, 1}}, {1, {1, .7f, .3f, 1}}}, schema::Interpolation::OkLab, false);
      g.from = {0, 70}, g.to = {0, -70}, g.to_radius = kind == scene::PaintKind::Radial ? 200 : 0;
      d.gradient = std::make_shared<scene::Gradient>(g);
      scene::DescriptionBuilder db;
      scene::View view;
      view.frame_size = {200, 120};
      db.view(view);
      db.overlay_step({d});
      out.push_back({kind == scene::PaintKind::Linear ? "a sky" : "a sun", db.finish(), 200, 120});
    }
    {  // light in pools and soft shadows, wide enough for a tile's points to say what it is
      const auto box = [](float x, float y, float half) { return scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{x - half, y - half}, {x + half, y - half}, {x + half, y + half}, {x - half, y + half}})); };
      std::vector<scene::Draw2> all;
      const auto add = [&]() -> scene::Draw2& {
        scene::Draw2& d = all.emplace_back();
        d.geometry = box(0, 0, 900), d.transform = {1, 0, 0, 1, 0, 0}, d.color = {0, 0, 0, 1}, d.opacity = 1, d.entity = uint32_t(all.size());
        return d;
      };
      const auto light = [&](bool radial, std::array<double, 2> from, std::array<double, 2> to, double reach, scene::Vec4 first, scene::Vec4 last, schema::BlendMode blend) {
        scene::Draw2& d = add();
        scene::Gradient g;
        g.stops = scene::make_stop_list({{0, first}, {.45f, {.5f * (first[0] + last[0]), .5f * (first[1] + last[1]), .5f * (first[2] + last[2]), .4f * first[3] + .6f * last[3]}}, {1, last}}, schema::Interpolation::OkLab, true);
        g.from = {from[0], from[1]}, g.to = {to[0], to[1]}, g.to_radius = reach;
        d.paint = radial ? scene::PaintKind::Radial : scene::PaintKind::Linear, d.blend = blend, d.gradient = std::make_shared<scene::Gradient>(g);
      };
      light(false, {-90, 300}, {40, -280}, 0, {.1f, .15f, .4f, 1}, {.9f, .5f, .3f, 1}, schema::BlendMode::Normal);
      for (const float at : {-1.f, 0.f, 1.f}) light(true, {170. * at, 40}, {170. * at, 40}, 430 + 50 * at, {1, .8f, .5f, .5f}, {1, .5f, .2f, 0}, at ? schema::BlendMode::Screen : schema::BlendMode::Normal);
      for (const double at : {-210., -70., 60., 190.}) {  // veils that begin so slightly that a tile's points may miss by how much
        light(false, {at - 260, 0}, {at + 260, 40 + .3 * at}, 0, {1, .9f, .8f, 0}, {1, .9f, .8f, .1f}, schema::BlendMode::Normal);
        auto g = std::make_shared<scene::Gradient>(*all.back().gradient);
        g->stops = scene::make_stop_list({{0, {1, .9f, .8f, 0}}, {.5f, {1, .9f, .8f, 0}}, {1, {1, .9f, .8f, .08f}}}, schema::Interpolation::Encoded, true);
        all.back().gradient = std::move(g);
      }
      for (const bool tinted : {false, true}) {
        scene::Draw2 inner;
        inner.geometry = box(tinted ? 90.f : -60.f, 10, 120), inner.transform = {1, 0, 0, 1, 0, 0}, inner.color = {.8f, .3f, .2f, 1}, inner.opacity = 1;
        scene::Draw2& d = add();
        d.geometry = scene::GeometryRef::whole();
        scene::paint_with(d, scene::make_soft_picture(scene::make_picture_content({inner}), {tinted ? 50. : 34., tinted ? 50. : 34.}, schema::Interpolation::Encoded, tinted), {1, 0, 0, 1, 0, 0},
                          tinted ? std::optional(scene::Vec4{.05f, 0, .1f, .6f}) : std::nullopt, 1.f, false);
        if (tinted) d.blend = schema::BlendMode::Multiply;
      }
      scene::DescriptionBuilder db;
      scene::View view;
      view.frame_size = {640, 400};
      db.view(view);
      db.overlay_step(std::move(all));
      out.push_back({"pools of light", db.finish(), 640, 400});
    }
    // What pixels 0, 4, 8, 12 and 16 of a tile do not show: stripes of as many pixels, and what ramps come to on one another.
    for (const bool ramps : {false, true}) {
      std::vector<scene::Draw2> all;
      for (uint32_t i = 0; i < (ramps ? 8u : 3u); ++i) {
        scene::Draw2 d;
        d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-90, -90}, {90, -90}, {90, 90}, {-90, 90}}));
        d.transform = {1, 0, 0, 1, 0, 0};
        d.color = {0, 0, 0, 1}, d.opacity = 1, d.entity = i + 1, d.paint = scene::PaintKind::Linear;
        std::vector<scene::GradientStop> stops{{0, {1, 1, 1, 0}}, {1, {1, 1, 1, .9f}}};
        if (!ramps) stops.clear();
        for (uint32_t k = 0; !ramps && k <= 8; ++k) stops.push_back({float(k) / 8, {1, 1, 1, k % 2 ? 0 : i ? .02f : .4f}});
        scene::Gradient g;
        g.stops = scene::make_stop_list(std::move(stops), schema::Interpolation::Encoded, true);
        g.spread = ramps ? schema::Spread::Pad : schema::Spread::Repeat;
        const double x = ramps ? -40 : -49.5 + i, y = i == 2 ? 32 : 0;  // the first two of its pixels are two before a tile
        g.from = {x, 0}, g.to = {x + (ramps ? 64 : 32), y};
        d.gradient = std::make_shared<scene::Gradient>(g);
        all.push_back(std::move(d));
      }
      scene::DescriptionBuilder db;
      scene::View view;
      view.frame_size = {96, 64};
      db.view(view);
      db.overlay_step(std::move(all));
      out.push_back({ramps ? "ramps on one another" : "stripes of four pixels", db.finish(), 96, 64});
    }
    {  // forms and solids, and no paint but these; whole tiles lie in a form
      std::vector<scene::Draw2> all;
      for (uint32_t i = 0; i < 4; ++i) {
        scene::Draw2 d;
        const float x = 30.f * float(i) - 60, r = i % 2 ? 20 : 45;
        d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{x - r, -r}, {x + r, -r}, {x + r, r}, {x - r, r}}));
        d.transform = {1, 0, 0, 1, 0, 0};
        d.color = {.2f, .3f * float(i % 3), .7f, 1}, d.opacity = 1, d.entity = 10 + i;
        if (i % 2 == 0) {
          scene::FormUse f;
          scene::FormPiece limb, ball;
          limb.from = {x - 20, -10, 0, 25}, limb.to = {x + 20, 15, 10, 15}, ball.from = ball.to = limb.to;
          f.form = scene::make_form(4, {limb, ball});
          f.base = {.3f, .2f, .5f, 1};
          scene::FormLight l;
          l.stops = scene::make_stop_list({{.4f, {1, .8f, .5f, 1}}, {.6f, {1, .8f, .5f, 0}}}, schema::Interpolation::Encoded, false);
          l.lamp = {x + 40, 50, 60}, l.at = .3, l.softness = .2;
          f.lights = {l};
          d.paint = scene::PaintKind::Form, d.form = scene::make_form_use(std::move(f));
        }
        all.push_back(d);
      }
      scene::DescriptionBuilder db;
      scene::View view;
      view.frame_size = {200, 120};
      db.view(view);
      db.overlay_step(all);
      out.push_back({"forms alone", db.finish(), 200, 120});
      // The same frame with a net and torn strokes, and a plane of one colour beneath the other draws.
      // Tiles crossed by a solid or the edge of the form still take the general path.
      auto brushed = *all[0].form, level = *all[2].form;
      brushed.strokes = scene_image(2), brushed.stroke_reach = 7, brushed.torn = .7;
      brushed.strokes_place = {1.7, 0, .2, -1.5, -100, 45};
      brushed.lights[0].grain = .7;
      all[0].form = scene::make_form_use(std::move(brushed));
      PaintScenes(84).bend(all[0], 100);
      scene::FormPiece plane;
      plane.shape = scene::FormPiece::Shape::Plane, plane.from = {0, 1, 0, 33}, plane.to = {0, 40, .005, 0};
      level.form = scene::make_form(0, {plane});
      level.lights[0].far = true, level.lights[0].lamp = {.5, .3, -.4};
      all[2].form = scene::make_form_use(std::move(level));
      scene::DescriptionBuilder mixed;
      mixed.view(view);
      mixed.overlay_step(all);
      out.push_back({"forms brush and plane", mixed.finish(), 200, 120});
      // And the plane in a group that hands itself to it: still of one colour, and no longer opaque.
      scene::DescriptionBuilder faded;
      faded.view(view);
      faded.overlay_step(std::move(all), std::nullopt, std::nullopt, {{.first = 2, .last = 3, .opacity = .6f}});
      out.push_back({"forms brush and plane in a group", faded.finish(), 200, 120});
    }
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 4}, {{-20, -20}, {20, -20}, {0, 25}}));
    d.transform = {1, 0, 0, 1, 40, 0};
    d.color = {.9f, .8f, .5f, .5f}, d.opacity = 1, d.entity = 6, d.blend = schema::BlendMode::Multiply;
    scene::DescriptionBuilder db;
    scene::View view;
    view.background = {.4f, .5f, .6f};
    view.frame_size = {200, 120};
    db.view(view);
    db.overlay_step({d}, std::nullopt, view.background);
    out.push_back({"a lone shade", db.finish(), 200, 120});
    return out;
  }

 private:
  uint32_t pick(uint32_t n) { return rng_() % n; }
  double unit() { return double(rng_() >> 8) * 0x1p-24; }
  double signed_(double k) { return k * (2 * unit() - 1); }
  scene::Vec4 colour(bool opaque) { return {float(unit()), float(unit()), float(unit()), opaque ? 1 : float(unit())}; }
  std::mt19937 rng_, growing_{20261227};
  std::vector<std::shared_ptr<const scene::StopList>> lists_;
  uint32_t entity_ = 0;
  bool images_ = false;
};

}  // namespace palladion::render::coverage2d::testing
