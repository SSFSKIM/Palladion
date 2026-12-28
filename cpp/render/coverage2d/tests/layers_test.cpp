// Kept layers as the CPU's executor reads them: near their contents drawn on the frame's own pixels, and the same bytes
// whatever was drawn before.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <numbers>

#include "kept_scenes.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/soft.h"

namespace palladion::render::coverage2d {
namespace {

using testing::KeptScenes;
using Frame = std::shared_ptr<const scene::FrameDescription>;

struct Drawn {
  Overlay overlay;
  size_t parts = 0, views = 0;
};
// `cut`: into runs, about which its layers are laid; else each layer is a draw among the others.
Drawn draw(const Frame& f, int W, int H, std::shared_ptr<LayerCells> cells = {}, bool cut = true) {
  if (!cells) cells = std::make_shared<LayerCells>();
  SoftStore soft;
  const auto layers = frame_layers(*f, W, H, testing::scene_images, cells, cut);
  const CpuFrame frame(layers ? layers->drawn : f, W, H, testing::scene_images, kCurveTolerance, Keys::Write, nullptr, nullptr, &soft,
                       layers ? std::shared_ptr<const std::vector<StepLayers>>(layers, &layers->read) : nullptr);
  CpuExecutor by;
  if (!layers) return {frame.sizes(0, by).finish(), 0, 0};
  Drawn out{{}, layers->parts(), 0};
  std::vector<Overlay> runs;
  std::vector<const Overlay*> at;
  runs.reserve(layers->read.size());
  for (size_t k = 0; k < layers->read.size(); ++k) at.push_back(&runs.emplace_back(frame.sizes(k, by).finish())), out.views += layers->read[k].views.size();
  const FrameLayers::Step& s = layers->steps.at(0);
  out.views += s.laid.views.size();
  out.overlay = s.stack ? lay(*s.stack, at, W, H) : std::move(runs.at(0));
  return out;
}
float half(uint32_t h) {
  const uint32_t e = h >> 10 & 31, m = h & 1023;
  return e ? std::ldexp(float(1024 + m), int(e) - 25) : std::ldexp(float(m), -24);
}
struct Off {
  double rms = 0, most = 0, mean = 0;  // codes of 255
};
Off apart(const Overlay& a, const Overlay& b) {
  Off out;
  size_t n = 0;
  for (size_t i = 0; i < a.pixels.size(); ++i)
    for (size_t k = 0; k < 4; ++k, ++n) {
      const double d = (half(a.pixels[i][k / 2] >> (16 * (k % 2)) & 0xffff) - half(b.pixels[i][k / 2] >> (16 * (k % 2)) & 0xffff)) * 255;
      out.rms += d * d, out.mean += d, out.most = std::max(out.most, std::fabs(d));
    }
  out.rms = std::sqrt(out.rms / double(n)), out.mean /= double(n);
  return out;
}

// A gradient's tile away from its edges is nine values near its cells, however bright: at halves above .5 the overlay's own
// steps must not make it keep every cell.
TEST(Layers, ASmoothTileIsNineValues) {
  for (const float bright : {.15f, .5f, .8f, .95f}) {
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-200, -200}, {200, -200}, {200, 200}, {-200, 200}}));
    d.transform = {1, 0, 0, 1, 0, 0}, d.opacity = 1, d.color = {0, 0, 0, 1};
    scene::Gradient g;
    g.stops = scene::make_stop_list({{0, {bright, .9f * bright, .7f * bright, 1}}, {1, {.8f * bright, bright, .5f * bright, 1}}}, schema::Interpolation::Encoded, false);
    g.from = {-250, 230}, g.to = {210, -260};
    d.paint = scene::PaintKind::Linear, d.gradient = std::make_shared<scene::Gradient>(std::move(g));
    const auto content = scene::make_picture_content({d});
    const auto cells = std::make_shared<LayerCells>();
    const LayerName name{content->hash, {2, 2}, 0, 0};
    const auto place = layer_place(*cells->box(*content, testing::scene_images), name.cells, 0, 0);
    ASSERT_TRUE(place && place->x == 0 && place->y == 0);
    const auto words = cells->words(name, content, testing::scene_images);
    const LayerPlace& p = *place;
    for (uint32_t y = 0; y + 2 < p.down; ++y)
      for (uint32_t x = 0; x + 2 < p.across; ++x) EXPECT_EQ(words->at(y * p.across + x) & 7, uint32_t(LAYER_EIGHTH)) << x << " " << y << " at " << bright;
  }
}

TEST(Layers, OneIsNearItsContentWhereverItLies) {
  KeptScenes make(5);
  const int W = 200, H = 140;
  const auto c = make.content(90, 6, true, false);
  Off worst;
  for (const double turn : {0., std::numbers::pi / 2, .3})
    for (const double zoom : {1., 1.2, 1.7, 2.6})
      for (const double x : {0., .37, .5, 17.81}) {
        const auto m = KeptScenes::even(zoom, turn, x == .5, x, -.6 * x);
        const Drawn got = draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1)}, W, H), W, H);
        EXPECT_EQ(got.views, 1u);
        EXPECT_GE(got.parts, 1u);
        const Off off = apart(got.overlay, draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1, 1, false)}, W, H), W, H).overlay);
        std::printf("turned %.2f zoom %.1f at %.2f: rms %.3f most %.1f mean %.4f\n", turn, zoom, x, off.rms, off.most, off.mean);
        worst = {std::max(worst.rms, off.rms), std::max(worst.most, off.most), std::max(worst.mean, std::fabs(off.mean))};
      }
  EXPECT_LT(worst.rms, 1.6);
  EXPECT_LT(worst.most, 40);
  EXPECT_LT(worst.mean, .05);
}

// A frame of more pixels reads fewer cells for each, of the same ladder.
TEST(Layers, ALargeFrameTakesFewerCellsAPixel) {
  for (const double zoom : {.3, .5, 1., 1.2, std::numbers::sqrt2, 2., 5.1}) {
    const double fine = layer_cells(1, zoom) / zoom, few = layer_cells(1, zoom, false) / zoom;
    EXPECT_GE(fine, 2 - 1e-5);
    EXPECT_LT(fine, 2.8285);
    EXPECT_NEAR(few, fine / std::numbers::sqrt2, 1e-5);
  }
  KeptScenes make(5);
  const auto c = make.content(90, 6, true, false);
  const int W = 2880, H = 1620;
  const auto frame = [&](bool kept) { return KeptScenes::frame({KeptScenes::layer(c, KeptScenes::even(1, 0, false, .37, 0), 1, 1, 1, kept)}, W, H); };
  const Drawn got = draw(frame(true), W, H);
  EXPECT_EQ(got.views, 1u);
  EXPECT_LT(apart(got.overlay, draw(frame(false), W, H).overlay).rms, .5);
}

// A line one cell wide between two colours that are not its own: as it slides over the cells no pixel jumps.
TEST(Layers, AThinLineSlidesWithoutAJump) {
  std::vector<scene::Draw2> draws;
  for (const auto& [from, to, colour] : {std::tuple{-20.f, 0.f, scene::Vec4{0, 0, 0, 1}}, {0.f, 20.f, scene::Vec4{1, 1, 1, 1}}, {-.25f, .25f, scene::Vec4{.67f, .27f, .27f, 1}}}) {
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{from, -20}, {to, -20}, {to, 20}, {from, 20}}));
    d.transform = {1, 0, 0, 1, .25f, 0}, d.color = colour, d.opacity = 1;
    draws.push_back(d);
  }
  const auto c = scene::make_picture_content(std::move(draws));
  double most = 0;
  std::optional<Drawn> before;
  for (int k = 0; k <= 128; ++k) {
    const Drawn now = draw(KeptScenes::frame({KeptScenes::layer(c, {1, 0, 0, 1, k / 128., 0}, 1, 1)}, 48, 48), 48, 48);
    if (before) most = std::max(most, apart(now.overlay, before->overlay).most);
    before = now;
  }
  EXPECT_LT(most, 8);  // black and white are 2 apart for each step
}

// Whose edges lie along its cells, and which slides by less than a cell a frame: no edge of it breathes.
TEST(Layers, AnEdgeAlongTheCellsIsExactWhereverItLies) {
  std::vector<scene::Draw2> draws;
  for (int k = 0; k < 3; ++k) {
    scene::Draw2 d;
    const float s = float(40 - 13.3 * k), t = float(30 - 7.7 * k);
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-s, -t}, {s, -t}, {s, t}, {-s, t}}));
    d.transform = {1, 0, 0, 1, .21f, .43f}, d.color = {k == 0 ? 1.f : .2f, .5f, k == 1 ? .9f : .1f, 1}, d.opacity = 1;
    draws.push_back(d);
  }
  const auto c = scene::make_picture_content(std::move(draws));
  for (const double zoom : {1., 1.13, 1.41})
    for (int k = 0; k < 12; ++k) {
      const scene::Affine2d m{zoom, 0, 0, zoom, .083 * k, -.057 * k};
      const Off off = apart(draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1)}, 160, 120), 160, 120).overlay,
                            draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1, 1, false)}, 160, 120), 160, 120).overlay);
      EXPECT_LT(off.most, 2.5) << zoom << ' ' << k;
    }
}

TEST(Layers, OneMayBeSquashedAlongItsAxes) {
  KeptScenes make(5);
  const int W = 200, H = 140;
  const auto c = make.content(90, 6, true, false);
  for (const scene::Affine2d& m : {scene::Affine2d{1, 0, 0, .3, .37, .2}, {.4, 0, 0, -1.9, 3, 4}, {0, 1.3, -.5, 0, 0, .5}}) {
    const Drawn got = draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1)}, W, H), W, H);
    EXPECT_EQ(got.views, 1u);
    const Off off = apart(got.overlay, draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1, 1, false)}, W, H), W, H).overlay);
    std::printf("squashed %.1f %.1f: rms %.3f most %.1f mean %.4f\n", m[0] + m[1], m[2] + m[3], off.rms, off.most, off.mean);
    EXPECT_LT(off.rms, 1.6);
    EXPECT_LT(std::fabs(off.mean), .05);
  }
}

TEST(Layers, AFramesBytesAreItsOwn) {
  // In the middle of a move that a store has seen all of, forwards and back, and alone.
  KeptScenes make(6);
  const int W = 160, H = 100;
  const auto far = make.content(150, 5, true, false), near = make.content(50, 4, false, true);
  const auto at = [&](int k) {
    return KeptScenes::frame({KeptScenes::layer(far, KeptScenes::even(1, 0, false, .31 * k, 0), 1, 1),
                              KeptScenes::layer(near, KeptScenes::even(1 + .07 * k, .01 * k, false, 1.7 * k, -.4 * k), 1, 2, .8f)}, W, H);
  };
  const auto cells = std::make_shared<LayerCells>(), small = std::make_shared<LayerCells>(1);  // the second keeps nothing
  for (const int k : {0, 3, 9, 12, 9, 3, 0}) {
    const Overlay alone = draw(at(k), W, H).overlay;
    for (const auto& store : {cells, small}) {
      const Overlay got = draw(at(k), W, H, store).overlay;
      EXPECT_EQ(got.pixels, alone.pixels) << k;
      EXPECT_EQ(got.entity, alone.entity) << k;
    }
  }
}

TEST(Layers, APixelIsAnEntitysOnlyWhereItsLayerShows) {
  scene::Draw2 disc;
  std::vector<scene::Vec2> p;
  std::vector<uint8_t> v;
  for (int k = 0; k < 40; ++k) v.push_back(k ? 1 : 0), p.push_back({float(20 * std::cos(k * std::numbers::pi / 20)), float(20 * std::sin(k * std::numbers::pi / 20))});
  v.push_back(4);
  disc.geometry = scene::GeometryRef::generated(scene::make_path32(std::move(v), std::move(p)));
  disc.transform = {1, 0, 0, 1, 0, 0}, disc.color = {1, 0, 0, 1}, disc.opacity = 1;
  const auto c = scene::make_picture_content({disc});
  const Overlay o = draw(KeptScenes::frame({KeptScenes::layer(c, {1, 0, 0, 1, 0, 0}, 1, 7)}, 96, 96), 96, 96, {}, false).overlay;
  for (int y = 0; y < 96; ++y)
    for (int x = 0; x < 96; ++x) {
      const double r = std::hypot(x + .5 - 48, y + .5 - 48);
      if (r < 18 || r > 22) EXPECT_EQ(o.entity[size_t(y) * 96 + size_t(x)], r < 18 ? 7u : 0u) << x << ' ' << y;
    }
}

TEST(Layers, WhatNoLayerHoldsIsDrawnAsItIs) {
  KeptScenes make(8);
  const auto c = make.content(40, 3, false, false);
  for (const scene::Affine2d& m : {scene::Affine2d{1, 0, .2, 1, 0, 0}, {.8, .6, -.4, .3 * 16 / 9, 3, 4}}) {  // sheared; turned and squashed
    const Drawn got = draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1)}, 100, 80), 100, 80);
    EXPECT_EQ(got.views, 0u);
    EXPECT_EQ(got.overlay.pixels, draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1, 1, false)}, 100, 80), 100, 80).overlay.pixels);
  }
}

// Laid about the runs of the other draws they show as one draw after another does, but for the rounding to halves between,
// whether draws lie on them, add light, or multiply what is below.
TEST(Layers, OnesAboutTheRunsOfOtherDrawsShowAsInTheirPlaces) {
  size_t laid = 0, between = 0, about = 0, groups = 0, shades = 0;
  for (const auto& scene : KeptScenes::all()) {
    const auto cells = std::make_shared<LayerCells>();
    const auto layers = frame_layers(*scene.frame, scene.width, scene.height, testing::scene_images, cells);
    ASSERT_TRUE(layers) << scene.name;
    if (const auto& s = layers->steps.at(0).stack) laid += s->paints.size(), about += !s->pieces.empty(), between += s->pieces.size() > 1, groups += s->groups, shades += s->shades;
    const Overlay a = draw(scene.frame, scene.width, scene.height, cells).overlay, b = draw(scene.frame, scene.width, scene.height, cells, false).overlay;
    // Where more than six fragments meet in a pixel some are taken together, by their colours, which differ here.
    const Off off = apart(a, b);
    if (scene.name == "kept, about others 4") continue;  // light past white, which is cut off later here
    const bool many = scene.name == "kept, in shade 12";  // twenty edges
    EXPECT_LT(off.rms, many ? .2 : .1) << scene.name;
    EXPECT_LT(off.most, many ? 8 : layers->steps[0].runs ? 6 : .2) << scene.name;
  }
  EXPECT_GT(laid, 60u);
  EXPECT_GT(about, 5u);
  EXPECT_GT(between, 5u);
  EXPECT_GT(groups, 5u);
  EXPECT_EQ(shades, 13u) << "all but the one in which light is added below the last";
}

// On a colour a run that multiplies is drawn once, over white, and one that screens once, over black; what is more mixed is
// drawn over both. And on nothing they take the layers below among their draws.
TEST(Layers, ShadesAreLaidOnTheLayersBelow) {
  using enum schema::BlendMode;
  KeptScenes make(14);
  const auto ground = KeptScenes::layer(make.content(200, 2, true, false), KeptScenes::even(1, 0, false, 3, 0), 1, 1);
  const auto cut = [&](std::initializer_list<schema::BlendMode> blends, std::optional<scene::Vec3> base = scene::Vec3{1, 1, 1}) {
    std::vector<scene::Draw2> all{ground};
    for (const schema::BlendMode b : blends) {
      scene::Draw2 d;
      d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 4}, {{-9, -9}, {9, -9}, {0, 9}}));
      d.color = {.2f, .4f, .6f, 1}, d.opacity = 1, d.transform = {1, 0, 0, 1, 5, 5}, d.blend = b;
      all.push_back(d);
    }
    const auto layers = frame_layers(*KeptScenes::frame(std::move(all), 160, 96, {}, base), 160, 96, testing::scene_images, std::make_shared<LayerCells>());
    return std::pair(layers->steps.at(0).runs, layers->steps[0].stack ? layers->steps[0].stack->pieces.size() : 0);
  };
  const std::pair<uint32_t, size_t> once{1, 1}, twice{2, 2}, both{2, 1}, none{1, 0};
  EXPECT_EQ(cut({Multiply, Multiply}), once);
  EXPECT_EQ(cut({Screen}), once);
  EXPECT_EQ(cut({Normal, Multiply}), both);
  EXPECT_EQ(cut({Multiply, Plus}), twice);
  EXPECT_EQ(cut({Exclusion}), both);
  EXPECT_EQ(cut({Multiply, Normal, Multiply}), both);
  EXPECT_EQ(cut({Plus, Multiply}), none) << "cut off at white before it is multiplied";
  EXPECT_EQ(cut({Darken}), none);
  EXPECT_EQ(cut({Multiply}, std::nullopt), none);
}

// What lies on layers as a shade gives what it does among them: where edges lie on one another, where a group that shades
// holds added light, where a shade lies on light past white, and beside groups of nothing.
TEST(Layers, ShadesGiveWhatTheyDoAmongTheLayers) {
  using enum schema::BlendMode;
  const auto sheet = [](float half, scene::Vec4 color, schema::BlendMode blend) {
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, {{-half, -half}, {half, -half * .9f}, {half, half}, {-half * .8f, half}}));
    d.transform = {1, 0, 0, 1, .3f, .4f}, d.color = color, d.opacity = 1, d.blend = blend;
    return d;
  };
  for (const float ground : {0.f, .5f, 1.f}) {
    const auto under = KeptScenes::layer(scene::make_picture_content({sheet(300, {ground, ground, ground, 1}, Normal)}), KeptScenes::even(1, 0, false, 0, 0), 1, 1);
    const auto same = [&](const char* what, std::vector<scene::Draw2> over, std::vector<scene::DrawGroup> groups = {}) {
      over.insert(over.begin(), under);
      const auto frame = KeptScenes::frame(std::move(over), 96, 80, std::move(groups), scene::Vec3{1, 1, 1});
      const Off off = apart(draw(frame, 96, 80).overlay, draw(frame, 96, 80, {}, false).overlay);
      EXPECT_LT(off.most, 1) << what << " on " << ground;
    };
    same("two of one outline", {sheet(20, {1, 1, 1, 1}, Normal), sheet(20, {0, 0, 0, 1}, Multiply)});
    same("light in a shade", {sheet(20, {.5f, .5f, .5f, 1}, Plus)}, {{.first = 1, .last = 2, .blend = Multiply}});
    same("a shade on light", {sheet(30, {1, 1, 1, 1}, Plus), sheet(20, {1, 1, 1, 1}, Exclusion), sheet(10, {1, 1, 1, .5f}, Normal)});
    same("two shades on light", {sheet(30, {1, 1, 1, 1}, Plus), sheet(20, {0, 0, 0, 1}, Multiply), sheet(20, {0, 0, 0, 1}, Multiply),
                                 KeptScenes::layer(scene::make_picture_content({sheet(8, {.2f, .6f, .4f, 1}, Normal)}), KeptScenes::even(1, 0, false, 0, 0), 1, 9)});
    same("nothing between", {sheet(20, {.5f, .4f, .3f, 1}, Multiply), sheet(10, {.2f, .4f, .3f, .5f}, Normal)}, {{.first = 2, .last = 2, .isolate = true}});
    same("nothing after", {sheet(20, {.5f, .4f, .3f, 1}, Multiply)}, {{.first = 2, .last = 2, .isolate = true}});
  }
}

// A run's name is of its own draws: not of the layers about it, nor, where none of its draws is in the camera's view, of
// the camera.
TEST(Layers, ARunThatStaysHasItsName) {
  KeptScenes make(12);
  const auto ground = make.content(200, 2, true, false);
  scene::Draw2 seen, caption;
  caption.geometry = seen.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 4}, {{-9, -9}, {9, -9}, {0, 9}}));
  caption.color = seen.color = {1, 1, 1, 1}, caption.opacity = seen.opacity = 1;
  caption.transform = {1, 0, 0, 1, 5, 5};
  seen.place = scene::Place::InView, seen.placement = {1, 0, 0, 1, 0, 0};
  const auto runs = [&](double x) {
    const auto layer = [&](double at, uint32_t entity) { return KeptScenes::layer(ground, KeptScenes::even(1, 0, false, at, 0), 1, entity, .5f); };
    scene::DescriptionBuilder db;
    scene::View view;
    view.frame_size = {160, 96};
    db.view(view);
    db.overlay_step({layer(x, 1), seen, layer(-x, 2), caption}, scene::OverlayHeader{{1, 0, 0, 1, x, 0}, 1});
    const auto layers = frame_layers(*db.finish(), 160, 96, testing::scene_images, std::make_shared<LayerCells>());
    std::vector<ir::Hash> out;
    for (const auto& s : layers->drawn->overlay) out.push_back(s->hash);
    return out;
  };
  const auto a = runs(3), b = runs(4.5);
  ASSERT_EQ(a.size(), 2u);
  EXPECT_NE(a[0], b.at(0));
  EXPECT_EQ(a[1], b.at(1));
}

// Light that a content adds inside a group of its own shows about what it is added to, where nothing else does.
TEST(Layers, LightIsKeptWhereNothingLiesUnderIt) {
  const auto c = KeptScenes::lamp(30);
  for (const auto& m : {KeptScenes::even(1, 0, false, .3, 0), KeptScenes::even(1.3, .2, false, 4, 2)}) {
    const Overlay plain = draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1, 1, false)}, 96, 80), 96, 80).overlay;
    size_t light = 0;
    for (const Y5& p : plain.pixels) light += half(p[0] & 0xffff) > half(p[1] >> 16) + .1f;
    EXPECT_GT(light, 100u);
    for (const bool cut : {true, false}) {
      const Off off = apart(draw(KeptScenes::frame({KeptScenes::layer(c, m, 1, 1)}, 96, 80), 96, 80, {}, cut).overlay, plain);
      EXPECT_LT(off.rms, 1.6);
      EXPECT_LT(std::fabs(off.mean), .05);
    }
  }
}

// An author's colours are 8 bits a channel. A tile of many, two in each of its blocks, keeps each as itself, also as an
// overlay's halves have it.
TEST(Layers, ATileKeepsTheColoursOfAnAuthor) {
  constexpr uint32_t T = LAYER_TILE, W = 3 * T;
  LayerPlace at;  // the middle one of nine
  at.across = at.down = at.skip_x = at.skip_y = 1, at.drawn_across = at.drawn_down = 3;
  Cells cells;
  cells.width = cells.height = W, cells.colour = true;
  cells.words.resize(size_t(cells.pitch()) * W);
  for (const uint32_t span : {255u, 223u, 200u, 129u, 128u, 90u, 60u, 34u, 5u}) {
    const auto code = [&](uint32_t x, uint32_t y, uint32_t k) { return 255 - ((((y + 3) / 4 * 13 + (x + 3) / 4) * 2 + (x + y) % 2) * 37 + k * 11) % (span + 1); };
    for (uint32_t y = 0; y < W; ++y)
      for (uint32_t x = 0; x < W; ++x)
        for (uint32_t k = 0; k < 4; ++k) {
          const int off = int((x + 5 * y) % 33) - 16;  // of 65535, as far as halves are
          const auto v = uint32_t(std::clamp(int(code(x, y, k) * 257) + off, 0, 65535));
          uint32_t& w = cells.words[size_t(y) * cells.pitch() + 2 * x + k / 2];
          w = (w & (k % 2 ? 0xffffu : 0xffff0000u)) | v << (16 * (k % 2));
        }
    const LayerWords words = pack_layer(cells, at);
    ASSERT_EQ(words.at(0) & 7, uint32_t(LAYER_PAIRS));
    const uint32_t* const v = words.data() + (words[0] >> 4);
    for (uint32_t y = 0; y < T; ++y)
      for (uint32_t x = 0; x < T; ++x)
        for (uint32_t k = 0; k < 4; ++k) {
          const auto wide = [&](uint32_t from) { return double(v[from + k / 2] >> (16 * (k % 2)) & 0xffff); };
          const uint32_t byte = layer_cell(words[0], v, x + LAYER_BORDER, y + LAYER_BORDER) >> (8 * k) & 255;
          ASSERT_NEAR((wide(0) + wide(2) * byte / 255) / 257, double(code(T + x, T + y, k)), .2) << span << ' ' << x << ' ' << y << ' ' << k;
        }
  }
}

// Where a tile's cells lie between two of their block's they are kept as that: the two as they are, the others within
// three 255ths. A block where they don't, as about a corner of three colours, keeps each.
TEST(Layers, ATileOfFewColoursIsKeptByPairs) {
  constexpr uint32_t T = LAYER_TILE, W = 3 * T;
  LayerPlace at;
  at.across = at.down = at.skip_x = at.skip_y = 1, at.drawn_across = at.drawn_down = 3;
  const std::array<std::array<int, 4>, 3> colours{{{112, 100, 90, 255}, {130, 41, 47, 255}, {60, 60, 220, 255}}};
  for (const bool corner : {false, true}) {
    // The edge leans; past it, from the row 24 on, the third colour.
    const auto value = [&](uint32_t x, uint32_t y, uint32_t k) {
      const double in = std::clamp(double(x) - 20.3 - .37 * double(y - T) + .5, 0., 1.);
      const auto& past = colours[corner && y >= 24 ? 2 : 1];
      return colours[0][k] + in * (past[k] - colours[0][k]);
    };
    Cells cells;
    cells.width = cells.height = W, cells.colour = true;
    cells.words.resize(size_t(cells.pitch()) * W);
    for (uint32_t y = 0; y < W; ++y)
      for (uint32_t x = 0; x < W; ++x)
        for (uint32_t k = 0; k < 4; ++k) cells.words[size_t(y) * cells.pitch() + 2 * x + k / 2] |= uint32_t(value(x, y, k) * 257 + .5) << (16 * (k % 2));
    const LayerWords words = pack_layer(cells, at);
    ASSERT_EQ(words.at(0) & 7, uint32_t(LAYER_PAIRS));
    const uint32_t* const v = words.data() + (words[0] >> 4);
    const uint32_t takes = layer_tile_words(words[0], v);
    EXPECT_EQ(words.size(), (words[0] >> 4) + takes);
    if (corner) EXPECT_GT(takes, uint32_t(LAYER_PAIRS_WORDS));
    else EXPECT_EQ(takes, uint32_t(LAYER_PAIRS_WORDS));
    EXPECT_LT(takes, uint32_t(LAYER_FULL_WORDS) / 2);
    for (uint32_t y = 0; y < LAYER_PITCH; ++y)
      for (uint32_t x = 0; x < LAYER_PITCH; ++x)
        for (uint32_t k = 0; k < 4; ++k) {
          const auto wide = [&](uint32_t from) { return double(v[from + k / 2] >> (16 * (k % 2)) & 0xffff); };
          const double got = (wide(0) + wide(2) * (layer_cell(words[0], v, x, y) >> (8 * k) & 255) / 255) / 257;
          const double want = value(T + x - LAYER_BORDER, T + y - LAYER_BORDER, k);
          ASSERT_NEAR(got, want, want == std::floor(want) ? .08 : 3.6) << corner << ' ' << x << ' ' << y << ' ' << k;
        }
  }
}

TEST(Layers, OnlyWhatTheFrameSeesIsNamed) {
  KeptScenes make(9);
  const auto c = make.content(60, 3, true, false);
  // Beside the frame, in a part that it sees some of; and dived into, where its parts would be a hundred million.
  const auto beside = KeptScenes::layer(c, {1, 0, 0, 1, 150, 0}, 1, 1), deep = KeptScenes::layer(c, {4e5, 0, 0, 4e5, 1e5, 7e4}, 1, 2);
  Drawn got = draw(KeptScenes::frame({beside}, 100, 80), 100, 80);
  EXPECT_EQ(got.views, 1u);
  EXPECT_EQ(got.parts, 0u);
  got = draw(KeptScenes::frame({beside, deep}, 100, 80), 100, 80);
  EXPECT_GE(got.parts, 1u);
  EXPECT_LE(got.parts, 4u);
}

TEST(Layers, ABoxIsItsContentsHoweverManyAreAsked) {
  LayerCells cells;
  std::vector<std::shared_ptr<const scene::PictureContent>> all;
  for (int i = 0; i < 4500; ++i) {
    scene::Draw2 d;
    d.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 4}, {{0, 0}, {float(i + 1), 0}, {0, 1}}));
    d.transform = {1, 0, 0, 1, 0, 0}, d.color = {1, 0, 0, 1}, d.opacity = 1;
    all.push_back(scene::make_picture_content({d}));
  }
  for (int turn = 0; turn < 3; ++turn)  // the later ones move from the full table to the next
    for (size_t i = 0; i < all.size(); ++i) {
      const auto box = cells.box(*all[i], testing::scene_images);
      ASSERT_TRUE(box);
      ASSERT_NEAR((*box)[2], double(i + 1), 1e-3) << turn << ' ' << i;
    }
}

}  // namespace
}  // namespace palladion::render::coverage2d
