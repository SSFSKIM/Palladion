// The node's kernels on a GPU: every pixel and id they write against P's own
// finished ones, which equal the oracle's on the whole corpus
// (cpu_check.cpp). Run through cpp/gpu/testkit/run_battery.sh, never by
// ctest.
//
//   PLD_N5_PDL     capture files, by ':'; none: the made frames alone
//   PLD_N5_VIDEOS  the directory of packages.py's packages: the frames of
//                  video_frames.h at 1080p and 4K, and three at eight steps
//   PLD_N5_DRAWS   lists of draws (draws_file.h), by ':', at 1080p
//   PLD_N5_WIRES   packages that aren't built, by ':', their first frames or those said as `file@frame` (wire_file.h), at 1080p and 4K
//   PLD_N5_ONLY    of the made frames those with one of these, by '|', in their names
//   PLD_N5_SCALES  of the captures: 1 is 1080p (default "1,2")
//   PLD_N5_FRAMES  most frames of a capture, spread over it (default 2)
#include <chrono>
#include <cstdlib>
#include <cstdio>
#include <map>
#include <numbers>
#include <set>
#include <sstream>

#include "../../view3d/tests/store.h"
#include "../src/front_cost.h"
#include "cpu_corpus.h"
#include "draws_file.h"
#include "groups_fixture.h"
#include "kept_scenes.h"
#include "layers2d_fixture.h"
#include "node_fixture.h"
#include "paint_scenes.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/coverage2d/plane_draw.h"
#include "palladion/shaders/pld_coverage2d_control_shaders.h"
#include "palladion/shaders/pld_overlay2d_control_shaders.h"
#include "rest_scenes.h"
#include "video_frames.h"
#include "wire_file.h"

namespace palladion::render::coverage2d::test {
namespace {

namespace tk = gpu::testkit;

struct Input {
  std::string name;
  Frame frame;
  uint32_t steps = 1;
  Size size;
  regions::ResourceFn resources;
};

// Frames made for the paths captures reach seldom: more than six fragments
// in a pixel, a stack deeper than any tile of a video, and tiles cut by the
// frame's right and lower edges.
std::vector<Input> made() {
  static PathStore paths;
  std::vector<Input> out;
  for (Fixture& f : fixtures(paths))
    out.push_back({"fixture " + f.name, f.d, f.steps, {171, 90}, std::cref(paths)});
  const auto star = [](float r, float turn, float x, float y, scene::Vec4 c, uint32_t e) {
    return overlay2d::test::fill(overlay2d::test::star(r), {std::cos(turn), std::sin(turn), -std::sin(turn), std::cos(turn), x, y},
                                 c, 1, e, e % 3 ? schema::FillRule::NonZero : schema::FillRule::EvenOdd);
  };
  const auto one = [&](const char* name, std::vector<scene::Draw2> draws, Size size) {
    scene::DescriptionBuilder b;
    b.view(overlay2d::test::view(float(size.width), float(size.height)));  // a pixel a unit
    b.overlay_step(std::move(draws));
    out.push_back({name, b.finish(), 1, size, std::cref(paths)});
  };
  for (bool tinted : {false, true}) {
    auto d = star(140, .2f, 0, 0, {1, 1, 1, 1}, 4);
    auto content = scene::make_picture_content({star(18, .5f, 0, 0, {1, .2f, .3f, .8f}, 1), star(10, .2f, -5, 2, {0, 0, 1, 1}, 2)});
    scene::paint_with(d, scene::make_soft_picture(content, {}, schema::Interpolation::Encoded, tinted),
                      {1, 0, 0, 1, 0, 0}, tinted ? std::optional(scene::Vec4{.2f, .9f, .6f, 1.f}) : std::nullopt, .9f, false);
    d.rest = testing::grid(8, 30, [](const testing::Point& p) {
      return testing::Point{p[0] * (1.7 + .035 * p[0]) + .2 * p[1], p[1] * (.9 + .01 * p[0])};
    });
    one(tinted ? "sharp sheet, tinted" : "sharp sheet, coloured", {d}, {106, 76});
    // Folded over itself both ways: squeezed to nothing along the folds, and up to three parts in a pixel.
    d.rest = testing::grid(6, 60, [](const testing::Point& p) { return testing::Point{24 * std::sin(.07 * p[0]) + .3 * p[1], .8 * p[1] + .25 * p[0]}; });
    one(tinted ? "folded sheet, tinted" : "folded sheet, coloured", {d}, {106, 76});
  }
  // Blurred along one axis of the picture alone or more along one than along the other, evenly and so that it grows, on a net that bends.
  for (const auto& [sx, sy, grows] : {std::tuple{3., 0., false}, {0., 3., false}, {4., .7, false}, {.7, 4., false}, {2., 0., true}, {0., 2., true}, {3., .6, true}})
    for (bool tinted : {false, true}) {
      auto d = star(140, .2f, 0, 0, {1, 1, 1, 1}, 4);
      auto content = scene::make_picture_content({star(18, .5f, 0, 0, {1, .2f, .3f, .8f}, 1), star(10, .2f, -5, 2, {0, 0, 1, 1}, 2)});
      const ir::Growth growth = grows ? ir::Growth{{1, .02, .01}, {0, 0}} : ir::Growth{};
      scene::paint_with(d, scene::make_soft_picture(content, {sx, sy}, schema::Interpolation::Encoded, tinted, false, false, growth), {1, 0, 0, 1, 0, 0},
                        tinted ? std::optional(scene::Vec4{.2f, .9f, .6f, 1.f}) : std::nullopt, .9f, false);
      d.rest = testing::grid(8, 30, [](const testing::Point& p) { return testing::Point{p[0] * (1.7 + .035 * p[0]) + .2 * p[1], p[1] * (.9 + .01 * p[0])}; });
      std::ostringstream name;
      name << "sheet blurred " << sx << " by " << sy << (grows ? " and growing" : "") << (tinted ? ", tinted" : ", coloured");
      one(name.str().c_str(), {d}, {106, 76});
    }
  std::vector<scene::Draw2> crowd;
  for (uint32_t i = 0; i < 48; ++i) {
    const float t = float(i);
    crowd.push_back(star(20.f + .3f * t, .13f * t, 6.f * std::sin(t), 4.f * std::cos(1.7f * t),
                         {.5f + .5f * std::sin(t), .5f + .5f * std::sin(2 * t), .5f + .5f * std::sin(3 * t),
                          i % 5 == 0 ? 1.f : .1f + .017f * t},
                         i + 1));
  }
  one("crowd", std::move(crowd), {67, 53});
  // An edge in the frame's first pixel, where the kernels' faults are.
  one("corner", {star(.7f, 0, -16.f, 15.5f, {1, .5f, .25f, 1}, 1), star(9.f, .4f, 3, -4, {.2f, .5f, .7f, .5f}, 2)}, {33, 32});
  // Tiles of solids alone, more than the record pass takes by itself, and
  // edges below an opaque one.
  for (const bool opaque : {false, true}) {
    std::vector<scene::Draw2> veils{star(14.f, .2f, 0, 0, {.9f, .3f, .1f, 1}, 1)};
    if (!opaque) veils.clear();
    for (uint32_t i = 0; i < 40; ++i)
      veils.push_back(star(400.f, .1f * float(i), 0, 0, {.02f * float(i), .5f, .9f, opaque && i == 7 ? 1.f : .06f}, i + 2));
    one(opaque ? "covered" : "veils", std::move(veils), {50, 40});
  }
  // Draws outside the frame, by the hundred between two that show a tile each.
  std::vector<scene::Draw2> away;
  for (uint32_t i = 0; i < 900; ++i)
    away.push_back(star(5.f, .1f * float(i), i % 150 < 3 ? float(i % 40) - 20 : 4000.f, i % 150 < 3 ? 6.f - float(i % 13) : -900.f,
                        {.3f, float(i % 7) / 7, .8f, .6f}, i + 1));
  one("draws outside the frame", std::move(away), {50, 40});
  // More segments in a tile than the fast kernels take, and in its pixels.
  out.push_back({"knot", knots(1500), 1, {1920, 1080}, std::cref(paths)});
  std::vector<scene::Draw2> deep;
  for (uint32_t i = 0; i < 700; ++i)
    deep.push_back(star(i % 7 ? 60.f : 9.f, .01f * float(i), i % 2 ? .25f : -.4f, 0,
                        {float(i % 11) / 11, float(i % 13) / 13, float(i % 17) / 17, i % 2 ? .01f : .3f}, i + 1));
  one("deep", std::move(deep), {33, 32});
  for (auto& s : testing::PaintScenes::all()) {
    const Size size{uint32_t(s.width), uint32_t(s.height)};
    out.push_back({s.name, s.frame, 1, size, testing::scene_images});
    if (s.name != "pools of light" && s.name != "stripes of four pixels" && s.name != "ramps on one another") continue;
    std::vector<scene::Draw2> draws;  // in a group too: only then is a tile laid from all of its paints together
    for (const scene::Draw2* d : s.frame->overlay.at(0)->draws) draws.push_back(*d);
    scene::DrawGroup fade;
    fade.first = 1, fade.last = uint32_t(draws.size()), fade.opacity = .9f;
    scene::DescriptionBuilder b;
    b.view(*s.frame->view);
    b.overlay_step(std::move(draws), std::nullopt, std::nullopt, {fade});
    out.push_back({"groups, " + s.name, b.finish(), 1, size, testing::scene_images});
  }
  for (auto& s : testing::KeptScenes::all())
    out.push_back({s.name, s.frame, 1, {uint32_t(s.width), uint32_t(s.height)}, testing::scene_images});
  for (uint32_t seed = 0; seed < 80; ++seed) {
    const testing::Scene s = testing::random_scene(seed);
    out.push_back({"groups " + std::to_string(seed), testing::frame_of(s, seed % 2), 1, {uint32_t(s.width), uint32_t(s.height)}, std::cref(paths)});
  }
  for (const int kind : {0, 1, 2, 3}) out.push_back({"groups, a blend " + std::to_string(kind), testing::frame_of(testing::stacked(kind)), 1, {90, 70}, std::cref(paths)});
  out.push_back({"groups, loops of one curve", testing::frame_of(testing::loops()), 1, {48, 40}, std::cref(paths)});
  {  // eight levels at once
    testing::Scene s(40, 40);
    s.draw(testing::box(-9, -9, 60, 60), {.2f, .4f, .9f, 1});
    for (int k = 0; k < 7; ++k) {
      s.open({.blend = k % 2 ? BLEND_OVERLAY : BLEND_NORMAL, .opacity = .9f});
      s.draw(testing::poly({{2.f + k, 3}, {38, 5.f + k}, {21.f - k, 37}}), {.9f, .1f * k, .3f, .8f});
    }
    for (int k = 0; k < 7; ++k) {
      s.draw(testing::poly({{4, 30.f - k}, {36, 26}, {30, 38}}), {.1f, .9f, .1f * k, .5f});
      s.close();
    }
    out.push_back({"groups, deep", testing::frame_of(s), 1, {40, 40}, std::cref(paths)});
  }
  // What the small fold and the small cover pass leave to the deep ones: groups too deep for the first, as levels and as
  // clips; too many draws; and paths of many segments in a tile, with some crowded into a pixel.
  for (const bool clips : {false, true}) {
    testing::Scene s(40, 40);
    s.draw(testing::box(-9, -9, 60, 60), {.2f, .4f, .9f, 1});
    for (int k = 0; k < 11; ++k) {
      if (clips) s.open({.clipped = true}, testing::poly({{1.f + k, 2.3f}, {39, 4.f + k}, {22.f - k, 38}}));
      else s.open({.blend = k % 2 ? BLEND_OVERLAY : BLEND_NORMAL, .opacity = .9f});
      s.draw(testing::poly({{2.f + k, 3}, {38, 5.f + k}, {21.f - k, 37}}), {.9f, .09f * k, .3f, .8f});
      s.draw(testing::poly({{3, 21.f + k}, {30.f + .5f * k, 11}, {33, 36}}), {.1f * k, .3f, .6f, .4f});
    }
    for (int k = 0; k < 11; ++k) {
      s.draw(testing::poly({{4, 30.f - k}, {36, 26}, {30, 38}}), {.1f, .9f, .09f * k, .5f});
      s.close();
    }
    out.push_back({clips ? "groups, many clips in one another" : "groups, deeper", testing::frame_of(s), 1, {40, 40}, std::cref(paths)});
  }
  {
    const auto comb = [](float x, float y, float wide, int teeth) {
      std::vector<curve::Point> p{{x, y + 9}};
      for (int k = 0; k < teeth; ++k) p.push_back({x + wide * k / teeth, y + (k % 2 ? 5.2f : .3f * (k % 7))});
      p.push_back({x + wide, y + 9});
      return testing::poly(p);
    };
    testing::Scene s(60, 50);
    s.draw(testing::box(-9, -9, 80, 80), {.9f, .8f, .6f, 1});
    s.open({.opacity = .6f});
    for (int k = 0; k < 90; ++k)
      s.draw(testing::poly({{2.f + .3f * k, 3}, {55, 5.f + .4f * k}, {21.f - .2f * k, 47}}), {.01f * k, .9f - .01f * k, .3f, .1f});
    s.close();
    s.open({.clipped = true, .opacity = .8f}, comb(3.2f, 4.1f, 40, 120));
    s.draw(testing::box(1, 1, 50, 40), {.2f, .9f, .4f, 1});
    s.draw(comb(8.4f, 6.3f, 3.5f, 60), {.7f, .1f, .4f, .7f});
    s.close();
    s.open({.opacity = .5f});
    s.draw(comb(20.4f, 26.3f, 14, 34), {.1f, .1f, .8f, 1});
    s.draw(comb(17.6f, 24.9f, .8f, 12), {.8f, .1f, .1f, 1});
    s.close();
    out.push_back({"groups, many draws and segments", testing::frame_of(s), 1, {60, 50}, std::cref(paths)});
  }
  {  // a fade over an opaque ground, in solid colours alone
    testing::Scene s(40, 40);
    s.draw(testing::box(-9, -9, 60, 60), {.2f, .4f, .9f, 1});
    s.open({.opacity = .5f});
    s.draw(testing::poly({{3, 4}, {36, 9}, {20, 37}}), {.9f, .5f, .3f, 1});
    s.draw(testing::poly({{30, 3}, {36, 33}, {5, 26}}), {.1f, .8f, .3f, 1});
    s.close();
    out.push_back({"groups, a fade", testing::frame_of(s), 1, {40, 40}, std::cref(paths)});
  }
  {  // groups of every blend that cover whole tiles in one colour
    testing::Scene s(60, 50);
    s.draw(testing::box(-9, -9, 80, 80), {.2f, .5f, .9f, 1});
    for (const uint32_t blend : {BLEND_MULTIPLY, BLEND_SCREEN, BLEND_OVERLAY, BLEND_SOFT_LIGHT, BLEND_DARKEN, BLEND_LIGHTEN, BLEND_COLOR_DODGE, BLEND_COLOR_BURN,
                                 BLEND_HARD_LIGHT, BLEND_DIFFERENCE, BLEND_EXCLUSION, BLEND_HUE, BLEND_SATURATION, BLEND_COLOR, BLEND_LUMINOSITY, BLEND_PLUS_LIGHTER}) {
      s.open({.blend = blend, .opacity = .9f});
      s.draw(testing::box(-9, -9, 80, 80), {.7f, .05f * blend, .4f, .8f});
      s.draw(testing::poly({{3, 4.f + blend}, {20, 9}, {11, 27}}), {.3f, .8f, .05f * blend, .6f});
      s.close();
    }
    out.push_back({"groups, blends of whole tiles", testing::frame_of(s), 1, {60, 50}, std::cref(paths)});
  }
  {  // alphas that add up over nothing, of draws and groups, in whole tiles and at edges
    testing::Scene s(60, 50);
    s.draw(testing::box(-9, -9, 25, 80), {.7f, .3f, .2f, .3f}, BLEND_PLUS_LIGHTER);
    s.draw(testing::box(-9, -9, 80, 80), {.2f, .5f, .9f, .4f}, BLEND_PLUS_LIGHTER);
    s.draw(testing::poly({{3, 4}, {50, 9}, {20, 44}}), {.9f, .5f, .3f, .5f}, BLEND_PLUS_LIGHTER);
    s.open({.blend = BLEND_PLUS_LIGHTER, .opacity = .6f});
    s.draw(testing::poly({{9, 2}, {57, 21}, {12, 47}}), {.1f, .8f, .3f, .7f});
    s.draw(testing::poly({{30, 3}, {56, 33}, {5, 26}}), {.6f, .2f, .3f, .5f}, BLEND_PLUS_LIGHTER);
    s.close();
    out.push_back({"groups, alphas that add up", testing::frame_of(s), 1, {60, 50}, std::cref(paths)});
  }
  {  // a group that adds light over 3D, and a mask, half of it white, where more draws meet in a pixel than it has fragments
    testing::Scene s(40, 40);
    const auto fan = [&](float x, float y) {
      for (int k = 0; k < 9; ++k)
        s.draw(testing::poly({{x, y}, {x + 18, y - 9 + 2.2f * k}, {x + 17, y - 6 + 2.2f * k}}), {.1f * k, .9f, .5f, .3f + .07f * k});
    };
    s.draw(testing::box(3, 3, 30, 30), {.2f, .3f, .4f, .5f});
    s.open({.blend = BLEND_PLUS, .opacity = .8f});
    fan(2.3f, 12.6f);
    s.close();
    s.open({.mask = MaskKind::Luminance});
    fan(4.4f, 26.7f);
    s.masks();
    s.draw(testing::poly({{4.6f, 20}, {30, 21}, {29, 39}, {4.2f, 38}}), {1, 1, 1, 1});
    s.draw(testing::poly({{4.3f, 26}, {30, 31}, {12, 39}}), {.4f, .2f, .7f, .8f});
    s.close();
    out.push_back({"groups, light and a mask", testing::frame_of(s), 1, {40, 40}, std::cref(paths)});
  }
  {  // groups that let nothing through, clips in clips, one along pixel borders, and one whose edges crowd a pixel
    testing::Scene s(60, 50);
    s.draw(testing::box(-9, -9, 80, 80), {.9f, .8f, .6f, 1});
    s.open({.opacity = 0});
    s.draw(testing::box(1, 1, 50, 40), {1, 0, 0, 1});
    s.close();
    s.open({.clipped = true}, {});
    s.draw(testing::box(1, 1, 50, 40), {0, 1, 0, 1});
    s.close();
    s.open({.clipped = true, .opacity = .7f}, testing::poly({{3.3f, 2}, {41, 9}, {30, 44}}));
    s.draw(testing::poly({{2, 6}, {50, 11}, {9, 40}}), {.2f, .3f, .9f, 1});
    s.open({.clipped = true}, testing::box(8, 5, 37, 29));
    s.draw(testing::poly({{5, 4}, {50, 18}, {12, 33}}), {.1f, .9f, .4f, .6f});
    s.open({.clipped = true}, testing::poly({{6, 30}, {20, 3}, {34, 31}}));
    s.draw(testing::box(-5, -5, 70, 70), {.9f, .1f, .4f, .5f});
    s.close(), s.close(), s.close();
    std::vector<curve::Point> comb;
    for (int k = 0; k < 40; ++k) comb.push_back({44 + .02f * float(k), k % 2 ? 3.f : 46.f});
    s.open({.clipped = true}, testing::poly(comb));
    s.draw(testing::box(40, 0, 60, 50), {.1f, .1f, .1f, 1});
    s.draw(testing::poly({{40, 9}, {60, 20}, {40, 33}}), {.8f, .1f, .1f, .5f});
    s.close();
    out.push_back({"groups, clips", testing::frame_of(s), 1, {60, 50}, std::cref(paths)});
  }
  for (const bool grouped : {false, true}) {  // edges of 12,000 px both ways, longer than a mask's 32 bits take
    testing::Scene s(4080, 4096);
    if (grouped) s.open({.clipped = true, .opacity = .5f}, testing::poly({{4900, -800}, {-800, 4920}, {-1000, 4900}, {4700, -1010}}));
    for (int k = 0; k < 3; ++k) {
      const float x = 4700.f + 100.3f * float(k);
      s.draw(testing::poly({{x, -1000}, {x - 5700, 4710}, {x - 5660, 4730}}), {.2f * k, .9f, .3f, k ? .5f : 1});
    }
    if (grouped) s.close();
    out.push_back({grouped ? "groups, long edges" : "long edges", testing::frame_of(s), 1, {4080, 4096}, std::cref(paths)});
  }
  if (const char* only = std::getenv("PLD_N5_ONLY"))
    std::erase_if(out, [&](const Input& in) {
      std::stringstream names(only);
      for (std::string name; std::getline(names, name, '|');)
        if (in.name.find(name) != std::string::npos) return false;
      return true;
    });
  return out;
}

template <class F>
void each_word(const char* name, const char* fallback, char by, F&& f) {
  const char* v = std::getenv(name);
  std::stringstream in(v ? v : fallback);
  for (std::string w; std::getline(in, w, by);)
    if (!w.empty()) f(w);
}

// Captures are read one frame at a time: 60,000 draws each.
template <class F>
void each_capture(F&& f) {
  each_word("PLD_N5_PDL", "", ':', [&](const std::string& file) {
    const corpus::Corpus input(file);
    const uint32_t count = input.source.frame_count;
    ASSERT_GT(count, 0u) << file;
    uint32_t most = 2;
    each_word("PLD_N5_FRAMES", "", ',', [&](const std::string& w) { most = uint32_t(std::stoul(w)); });
    const uint32_t take = std::min(std::max(most, 1u), count);
    const std::string name = file.substr(file.rfind('/') + 1);
    each_word("PLD_N5_SCALES", "1,2", ',', [&](const std::string& w) {
      for (uint32_t k = 0; k < take; ++k) {
        const uint32_t i = uint32_t(uint64_t(k) * count / take);
        const auto p = input.picture(i, std::stof(w));
        f(Input{name + " x" + w + " frame " + std::to_string(i), p.frame, 1, {uint32_t(p.list.width), uint32_t(p.list.height)},
                [](const ir::Hash&) { return std::span<const uint8_t>{}; }});
      }
    });
  });
}

template <class F>
void each_video_frame(F&& f) {
  const char* packages = std::getenv("PLD_N5_VIDEOS");
  if (!packages || !*packages) return;
  for (const auto& p : testing::kPairs) {
    testing::Video video(packages, p.scene);
    const std::string name = std::string(p.scene) + " frame " + std::to_string(p.frame);
    for (const Size size : {Size{1920, 1080}, Size{3840, 2160}})
      f(Input{name + " x" + std::to_string(size.height), video.frame(p.frame), 1, size, video.resources()});
    if (std::string_view(p.rank) == "median")
      f(Input{name + " in 8 steps", video.frame(p.frame, 8), 8, {1920, 1080}, video.resources()});
  }
}
template <class F>
void each_real(F&& f) {
  each_capture(f);
  each_video_frame(f);
  each_word("PLD_N5_WIRES", "", ':', [&](const std::string& file) {
    const auto wire = testing::read_wire(file);
    for (const int height : {1080, 2160})
      f(Input{file.substr(file.rfind('/') + 1) + " x" + std::to_string(height), wire.frame, 1, {uint32_t(wire.width(height)), uint32_t(height)}, wire.resources()});
  });
  each_word("PLD_N5_DRAWS", "", ':', [&](const std::string& file) {
    f(Input{file.substr(file.rfind('/') + 1), testing::read_draws(file, 1920, 1080), 1, {1920, 1080},
            [](const ir::Hash&) { return std::span<const uint8_t>{}; }});
  });
}

// A painted pixel is worked out in binary32, whose operations the kernels ask to be rounded each by itself (NoContraction).
// KosmicKrisp, the Vulkan driver over Metal that no film is made on, does not keep to that: a half float may be one off, and
// near 0, where half floats lie closer together than those sums are rounded, off by 2^-16, a 250th of the least step of a screen.
bool rounds_alike(uint32_t a, uint32_t b) {
  if (a == b) return true;
  static const bool loose = gpu::testkit::executor() == "kosmickrisp";
  const auto near = [](uint32_t x, uint32_t y) {
    if (x + 1 >= y && y + 1 >= x) return true;
    const auto units = [](uint32_t h) {  // of 2^-24
      const uint32_t e = h >> 10 & 31, m = h & 1023;
      const int64_t v = e ? int64_t(1024 + m) << (e - 1) : m;
      return h & 0x8000 ? -v : v;
    };
    return std::abs(units(x) - units(y)) <= 256;
  };
  return loose && near(a & 0xffffu, b & 0xffffu) && near(a >> 16, b >> 16);
}

struct Differences {
  uint64_t frames = 0, fronted = 0, stacked = 0, parts = 0, makers = 0, colour = 0, points = 0, records = 0, ids = 0;
  std::string first;
  uint64_t roomed = 0;  // Bench's
  uint64_t all() const { return colour + points + records + ids; }
};
void compare(const std::string& name, const Pixels& got, const Pixels& want, Differences& d) {
  ++d.frames;
  const uint64_t before = d.all();
  ASSERT_EQ(got.y5.size(), want.y5.size()) << name;
  const auto miss = [&](const char* what, uint64_t pixel, uint32_t a, uint32_t b) {
    if (!d.first.empty()) return;
    const uint64_t plane = uint64_t(got.width) * got.height;
    char s[256];
    std::snprintf(s, sizeof s, "%s: %s at %llu,%llu step %llu: 0x%08x for 0x%08x", name.c_str(), what,
                  (unsigned long long)(pixel % plane % got.width), (unsigned long long)(pixel % plane / got.width),
                  (unsigned long long)(pixel / plane), a, b);
    d.first = s;
  };
  for (uint64_t i = 0; i < got.y5.size(); ++i)
    if (!rounds_alike(got.y5[i], want.y5[i])) ++(i % 4 < 2 ? d.colour : d.points), miss(i % 4 < 2 ? "colour" : "point alpha", i / 4, got.y5[i], want.y5[i]);
  if (got.records.empty()) ++d.stacked;
  else ASSERT_EQ(got.records.size(), want.records.size()) << name;
  for (uint64_t i = 0; i < got.records.size(); ++i)
    if (got.records[i] != want.records[i]) {
      ++d.records;
      if (d.first.empty())
        d.first = name + ": word " + std::to_string(i % 4) + " of record " + std::to_string(i / 4) + " is " +
                  std::to_string(got.records[i]) + " for " + std::to_string(want.records[i]);
    }
  for (uint64_t i = 0; i < got.ids.size(); ++i)
    if (got.ids[i] != want.ids[i]) ++d.ids, miss("id", i, got.ids[i], want.ids[i]);
  if (d.all() != before) std::printf("{\"differs\": \"%s\", \"words\": %llu}\n", name.c_str(), (unsigned long long)(d.all() - before));
}

// Both members, the front passes drawing steps on every class: on apple_tile, where production leaves those to the other, what
// cards, kept layers and pictures are drawn by is seen here on many frames.
Options everywhere(Options o = {}) {
  o = fronted(std::move(o));
  o.steps_everywhere = true;
  return o;
}

struct Arm {
  Options options = records();
  Tuning tuning;
  bool stepped = false;  // the stepped capture, which has no ids
  bool resident = false;  // the pictures lie in resident memory
  bool alone = false;     // the frame makes what it reads of kept layers by itself
  bool ids = true;
  bool soft = false;  // with `resident`: the blurred pictures change with every frame, and it draws them for itself
};

// One registry and its pipelines on a device, for many frames.
struct Bench {
  gpu::Device& device;
  std::shared_ptr<const graph::RegistrySnapshot> reg;
  std::shared_ptr<const graph::Pipelines> pipelines;
  Tuning tuning;
  bool stepped, alone, ids, soft;
  std::string error;
  std::optional<view3d::TestStore> store;
  uint64_t roomed = 0;  // runs again for a step's room

  Bench(gpu::Device& d, const Arm& arm) : device(d), reg(registry(arm.options, arm.stepped)), tuning(arm.tuning), stepped(arm.stepped), alone(arm.alone), ids(arm.ids && !arm.stepped), soft(arm.soft) {
    if (arm.resident) store.emplace(device);
    pipelines = graph::Pipelines::warm(*reg, device, nullptr, &error);
  }
  // Runs one frame; `after` sees the frame's data too.
  template <class F>
  void frame(const Input& in, F&& after) {
    ASSERT_TRUE(pipelines) << error;
    NodeFrame f(device, reg, in.frame, in.resources, in.size, in.steps, tuning, nullptr, pipelines, ids, LightSteps::Cpu, store ? &*store : nullptr, {}, alone, soft);
    ASSERT_TRUE(f.error.empty()) << in.name << ": " << f.error;
    if (f.data->fields()) f.share_fields();
    auto made = graph::instantiate(f.ic);
    ASSERT_TRUE(made.instance) << in.name << ": " << made.error;
    std::string why;
    Pixels got = run(f, *made.instance, why);
    if (got.layer_words) {
      room_for_layers(f, got.layer_words);
      made = graph::instantiate(f.ic), why.clear();
      ASSERT_TRUE(made.instance) << in.name << ": " << made.error;
      got = run(f, *made.instance, why);
    }
    for (int k = 0; k < 3 && (got.rooms[0] || got.rooms[1]); ++k) {
      room_for_step(f, got.rooms), ++roomed;
      made = graph::instantiate(f.ic), why.clear();
      ASSERT_TRUE(made.instance) << in.name << ": " << made.error;
      got = run(f, *made.instance, why);
    }
    ASSERT_TRUE(why.empty()) << in.name << ": " << why;
    if (f.data->fields()) {
      auto next=graph::instantiate(f.ic);
      ASSERT_TRUE(next.instance) << next.error;
      ASSERT_EQ(next.instance->units.size(),1u);
      EXPECT_TRUE(node_passes(next.instance->units[0],"coverage2d.gather").empty());
      const auto repeat=run(f,*next.instance,why);
      ASSERT_TRUE(why.empty()) << why;
      EXPECT_TRUE(repeat==got) << in.name << ": reading a kept field changed the frame";
    }
    after(f, *made.instance, got);
  }
};

void say(const char* arm, const Differences& d, double seconds) {
  std::printf("{\"arm\": \"%s\", \"frames\": %llu, \"fronted\": %llu, \"stacked\": %llu, \"layer_parts\": %llu, \"makers\": %llu, \"colour_words\": %llu, \"point_words\": %llu, \"record_words\": %llu, \"ids\": %llu, \"seconds\": %.1f}\n",
              arm, (unsigned long long)d.frames, (unsigned long long)d.fronted, (unsigned long long)d.stacked, (unsigned long long)d.parts, (unsigned long long)d.makers, (unsigned long long)d.colour, (unsigned long long)d.points,
              (unsigned long long)d.records,
              (unsigned long long)d.ids, seconds);
  if (!d.first.empty()) std::printf("{\"arm\": \"%s\", \"first\": \"%s\"}\n", arm, d.first.c_str());
  std::fflush(stdout);
}

Differences against_cpu(gpu::Device& device, const char* name, const Arm& arm, bool real) {
  Bench bench(device, arm);
  Differences d;
  const auto start = std::chrono::steady_clock::now();
  const auto one = [&](const Input& in) {
    bench.frame(in, [&](const NodeFrame& f, const graph::Instance& in_, const Pixels& got) {
      compare(in.name, got, finished(f), d);
      d.fronted += f.fronted(in_), d.parts += f.parts, d.makers += f.makers;
      if (arm.options.members != Options::Members::Both || !arm.options.costs.empty()) return;
      for (const auto& step : in.frame->overlay)
        if (const FrontData* front = step ? f.data->find_front(step->hash) : nullptr)  // none for a step that draws nothing
          // On apple_tile a tile of hundreds of paints would last too long, and the step is the other's.
          EXPECT_EQ(front->upload.refusal.empty() && !(device.deviceClass() == gpu::DeviceClass::AppleTile && parts::too_long(front->upload)), f.fronted(in_)) << in.name;
    });
  };
  for (const Input& in : made()) one(in);
  if (real) each_real(one);
  d.roomed = bench.roomed;
  say(name, d, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  return d;
}

TEST(CoverageCompose, EveryPixelAndIdIsTheCpus) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  EXPECT_EQ(against_cpu(*d, "records", {}, true).all(), 0u);
  EXPECT_TRUE(tk::noErrors(*d));
}

// The front passes draw every frame they do not refuse.
TEST(CoverageCompose, TheFrontPassesGiveTheCpusPixelsAndIds) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  Arm arm;
  arm.options = everywhere();
  const Differences diff = against_cpu(*d, "front", arm, true);
  EXPECT_EQ(diff.all(), 0u);
  EXPECT_NE(diff.fronted, 0u);
  EXPECT_TRUE(tk::noErrors(*d));
}

// And in several dispatches a list, which apple_tile is given for a long one (front_cost.h): every group is one part's.
TEST(CoverageCompose, ListsDrawnInPartsGiveTheSameBytes) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  Arm arm;
  arm.options = everywhere();
  arm.options.front_parts = 7;
  const Differences diff = against_cpu(*d, "parts", arm, false);
  EXPECT_EQ(diff.all(), 0u) << diff.first;
  EXPECT_GT(diff.fronted, 100u);
  EXPECT_GT(diff.parts, 50u);
  EXPECT_TRUE(tk::noErrors(*d));
}

// Without Options::exact a paint that is even in a tile is taken from 25 of its points, and what is dear is made before its tile
// is laid, in sixteen bits a channel (paint_layout.h, MADE_BY). What that changes no eye sees, no alpha at a point, and no id but
// where such a paint begins, a few pixels off; and it is the same to the bit whether ids are asked for or not.
TEST(CoverageCompose, PaintsFromAFewPointsAreTheSamePicture) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  const auto real = [](uint32_t half) {
    const uint32_t e = half >> 10 & 31, m = half & 1023;
    return (half >> 15 ? -1. : 1.) * (e ? std::ldexp(1024. + m, int(e) - 25) : std::ldexp(double(m), -24));
  };
  Options parted = fronted();
  parted.front_parts = 3;  // each list in so many dispatches
  for (Options options : {fronted(), records(), parted}) {
    options.exact = false;
    Arm arm;
    arm.options = options;
    Bench bench(*d, arm);
    arm.ids = false;
    Bench without(*d, arm);
    size_t differ = 0, all = 0;
    uint64_t dear = 0;
    double most = 0;
    for (const Input& in : made())
      if (!options.front_parts || in.name.starts_with("groups") || in.name.starts_with("forms")) bench.frame(in, [&](const NodeFrame& f, const graph::Instance&, const Pixels& got) {
        const auto want = finished(f);
        ASSERT_EQ(got.y5.size(), want.y5.size()) << in.name;
        dear += got.dear;
        double off = 0;
        for (size_t i = 0; i < got.y5.size(); ++i)
          for (const uint32_t at : {0u, 16u}) {
            const double by = std::fabs(real(got.y5[i] >> at & 0xffff) - real(want.y5[i] >> at & 0xffff));
            ++all, differ += by != 0, off = std::max(off, by);
          }
        // Where twenty paints lie over one another and multiply and screen, what each is off by adds up.
        EXPECT_LE(off, (in.name == "kept, in shade 12" ? 2. : 1.) / 1023) << in.name;
        most = std::max(most, off);
        size_t others = 0;
        for (size_t i = 0; i < got.ids.size(); ++i) others += got.ids[i] != want.ids[i];
        EXPECT_LE(others, got.ids.size() / (in.name == "groups, pools of light" ? 50 : 500)) << in.name;
        without.frame(in, [&](const NodeFrame&, const graph::Instance&, const Pixels& other) { EXPECT_TRUE(other.y5 == got.y5) << in.name << ", without ids"; });
      });
    std::printf("{\"arm\": \"%s\", \"values\": %zu, \"differ\": %zu, \"most\": %.6f, \"made\": %llu}\n", options.front_parts ? "front, in parts" : options.members == Options::Members::Both ? "front" : "records", all, differ, most, (unsigned long long)dear);
    if (!std::getenv("PLD_N5_ONLY")) EXPECT_GT(differ, 1000u);  // it was tried
    if (!std::getenv("PLD_N5_ONLY") && options.members == Options::Members::Both && d->deviceClass() == gpu::DeviceClass::VulkanCore) EXPECT_GT(dear, options.front_parts ? 0u : 1000u);
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// So they do where every step's draws are bounded by what can be seen of them (src/seen.h), and not deep ones alone.
TEST(CoverageCompose, WhatCannotBeSeenIsLeftOut) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  Arm arm;
  arm.options = fronted();
  bin::see_as = bin::See::Always;
  const Differences diff = against_cpu(*d, "front, what is seen", arm, true);
  bin::see_as = bin::See::Auto;
  EXPECT_EQ(diff.all(), 0u);
  EXPECT_EQ(diff.fronted != 0, d->deviceClass() == gpu::DeviceClass::VulkanCore);
  EXPECT_TRUE(tk::noErrors(*d));
}

// A step that has less room than it takes says how much that is, and is the same picture once it has it.
TEST(CoverageCompose, AStepIsDrawnAgainWithTheRoomItAskedFor) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  if (d->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "no front passes here";
  Arm arm;
  arm.options = fronted();
  bin::see_as = bin::See::Always, bin::rough_always = true;
  const Differences diff = against_cpu(*d, "front, little room", arm, false);
  bin::see_as = bin::See::Auto, bin::rough_always = false;
  EXPECT_EQ(diff.all(), 0u);
  EXPECT_GT(diff.roomed, 50u);
  EXPECT_LE(diff.roomed, 2 * diff.fronted);  // once a pool
  EXPECT_TRUE(tk::noErrors(*d));
}

// A frame that nothing is drawn with makes what it reads of its kept layers by itself, and is the same picture.
TEST(CoverageCompose, AFrameAloneIsTheSamePicture) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  for (const Options& options : {everywhere(), records()}) {
    Arm arm;
    arm.options = options, arm.alone = true;
    const Differences diff = against_cpu(*d, "alone", arm, false);
    EXPECT_EQ(diff.all(), 0u) << diff.first;
    EXPECT_GT(diff.makers, 40u);
    EXPECT_GT(diff.parts, 2 * diff.makers);
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// Pictures that lie in the device's resident memory are read as those that come with the frame.
TEST(CoverageCompose, TheResidentPicturesGiveTheSameBytes) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  for (const Options& options : {records(), everywhere()}) {
    Arm arm;
    arm.options = options;
    arm.resident = true;
    Bench bench(*d, arm);
    Differences diff;
    size_t ranges = 0, of_layers = 0;
    for (const Input& in : made())
      if (std::ranges::any_of(in.frame->overlay, [](const auto& o) { return o && std::ranges::any_of(o->draws, [](const auto& x) { return bool(x->picture); }); }))
        bench.frame(in, [&](const NodeFrame& f, const graph::Instance&, const Pixels& got) {
          compare(in.name, got, finished(f), diff);
          if (const auto& set = f.data->residents()) ranges += set->size();
          of_layers += f.layer_ranges;
        });
    EXPECT_GT(of_layers, 0u);  // on apple_tile too, where the front passes make kept layers
    EXPECT_GT(diff.frames, 20u);
    EXPECT_GT(ranges, 20u);
    EXPECT_EQ(diff.all(), 0u) << diff.first;
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// Blurred pictures that a frame draws for itself have the cells that the CPU gives them, all of them.
TEST(CoverageCompose, TheBlurredPicturesDrawnHereAreTheCpus) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  if (d->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "no front passes here";
  for (const Options& options : {records(), fronted()}) {
    Arm arm;
    arm.options = options;
    arm.resident = arm.soft = true;
    Bench bench(*d, arm);
    Differences diff;
    size_t frames = 0, pictures = 0, colours = 0, alphas = 0, inside = 0, narrow = 0, uneven = 0, shared = 0, halved = 0;
    for (const Input& in : made())
      if (std::ranges::any_of(in.frame->overlay, [](const auto& o) { return o && std::ranges::any_of(o->draws, [](const auto& x) { return scene::needs_pictures(*x); }); }))
        bench.frame(in, [&](const NodeFrame& f, const graph::Instance&, const Pixels& got) {
          compare(in.name, got, finished(f), diff);
          if (const auto& soft = f.data->soft()) {
            ++frames, pictures += soft->pictures().size();
            for (const auto& m : soft->makers()) inside += m.reads ? m.pictures.size() : 0;
            for (const auto& p : soft->pictures())
              for (const auto& made : p.made) {
                const CellsJob& job = made.of->job;
                ++(job.mean.colour ? colours : alphas), narrow += !job.kept, uneven += job.kept && job.along.size() != job.across.size(), shared += p.made.size() > 1, halved += job.drawn && job.drawn->halvings;
              }
          }
        });
    std::cout << pictures << " pictures in " << frames << " frames, " << colours << " in colour, " << inside << " painted by others, " << narrow << " on the frame's pixels, " << uneven << " blurred more along one axis, " << shared << " that share a drawing, "
              << halved << " of means of its cells\n";
    EXPECT_GT(frames, 20u);
    EXPECT_GT(colours, 20u);
    EXPECT_GT(alphas, 20u);
    EXPECT_GT(inside, 5u);
    EXPECT_GT(narrow, 20u);
    EXPECT_GE(uneven, 4u);
    EXPECT_GT(shared, 20u);
    EXPECT_GT(halved, 5u);
    EXPECT_EQ(diff.all(), 0u) << diff.first;
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

// A window's hard light that fills a frame at 4K: a picture larger than a node takes of others.
TEST(CoverageCompose, AHardLightAt4KIsTheCpus) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  if (d->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "no front passes here";
  const Size size{3840, 2160};
  const auto shape = [](std::vector<std::array<float, 2>> p) {
    scene::Draw2 one;
    one.geometry = scene::GeometryRef::generated(scene::make_path32({0, 1, 1, 1, 4}, std::move(p)));
    one.transform = {1, 0, 0, 1, 0, 0}, one.color = {.8f, .7f, .5f, 1}, one.opacity = 1, one.entity = 1;
    return one;
  };
  std::vector<scene::Draw2> slats;
  for (int i = -10; i < 10; ++i) slats.push_back(shape({{-1900, 100.f * i}, {1900, 100.f * i + 30}, {1900, 100.f * i + 91}, {-1900, 100.f * i + 61}}));
  auto pic = std::make_shared<scene::PictureUse>();
  pic->soft = scene::make_soft_picture(scene::make_picture_content(std::move(slats)), {0, 0}, schema::Interpolation::Encoded, true).picture, pic->tinted = true;
  scene::FormUse f;
  scene::FormPiece wall;
  wall.shape = scene::FormPiece::Shape::Plane, wall.from = {0, 0, 1, 0};
  f.form = scene::make_form(0, {wall}), f.base = {.1f, .1f, .2f, 1};
  scene::FormCaster c;
  c.picture = pic, c.rise = 20, c.lamp = 0, c.inverse = true;
  f.casters = {c};
  scene::FormLight l;
  l.stops = scene::make_stop_list({{0, {1, .8f, .5f, 1}}, {1, {.4f, .2f, .1f, 1}}}, schema::Interpolation::Encoded, false);
  l.far = true, l.lamp = {.3, .2, .93}, l.softness = 1;
  f.lights = {l};
  scene::Draw2 page = shape({{-1920, -1080}, {1920, -1080}, {1920, 1080}, {-1920, 1080}});
  page.paint = scene::PaintKind::Form, page.form = scene::make_form_use(std::move(f));
  scene::DescriptionBuilder b;
  b.view(overlay2d::test::view(float(size.width), float(size.height)));
  b.overlay_step({page});
  Arm arm;
  arm.options = fronted();
  arm.resident = arm.soft = true;
  Bench bench(*d, arm);
  Differences diff;
  uint64_t cells = 0;
  bench.frame({"hard light", b.finish(), 1, size, testing::scene_images}, [&](const NodeFrame& of, const graph::Instance&, const Pixels& got) {
    compare("hard light", got, finished(of), diff);
    if (const auto& soft = of.data->soft())
      for (const auto& p : soft->pictures()) cells += uint64_t(p.width) * p.height;
  });
  EXPECT_GT(cells, 1u << 23);  // it was drawn there
  EXPECT_EQ(diff.all(), 0u) << diff.first;
  EXPECT_TRUE(tk::noErrors(*d));
}

// A drawing on a plane is a card's, whose kernels alone know what a pixel covers there. The others would take the plane's numbers for a net's
// counts and addresses, and a card not come back: no node is made of such a step.
TEST(CoverageCompose, ADrawingOnAPlaneIsRefusedInAFlatStep) {
  static PathStore paths;
  auto d = overlay2d::test::fill(overlay2d::test::star(70), {1, 0, 0, 1, 0, 0}, {1, 1, 1, 1}, 1, 4, schema::FillRule::NonZero);
  scene::paint_with(d, scene::make_soft_picture(scene::make_picture_content({d}), {1, 0}, schema::Interpolation::Encoded, false), {1, 0, 0, 1, 0, 0}, {}, 1, false);
  const double f = 130, c = std::cos(.9), s = std::sin(.9);
  const auto on = plane_drawing(*scene::make_picture_content({d}), {{f, 0, 0}, {0, f * c, 0}, {0, s, f}, {{0, s, f - 1}}}, {-60, -45, 60, 45}, std::cref(paths));
  ASSERT_TRUE(on);
  scene::DescriptionBuilder b;
  b.view(overlay2d::test::view(106, 76));
  b.overlay_step(on->content->draws);
  EXPECT_THROW(FrameData::make(b.finish()), std::invalid_argument);
}

// Many pictures of many sizes by one node, each as the CPU draws it alone: by the front passes, where they take all of the
// pictures, and by the CPU's records.
TEST(CoverageCompose, TheLayersPicturesAreTheCpus) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  std::vector<Input> all = made();
  std::erase_if(all, [](const Input& in) { return in.steps != 1 || in.frame->overlay.size() != 1 || !in.frame->overlay[0] || in.size.width > 1920; });
  // Lit ones have draws of every brightness up to 40 times white, and of every blend; the first of those drawn together one over white.
  const auto lit = [](const Input& in, bool first) {
    const scene::OverlayStep& s = *in.frame->overlay[0];
    auto draws = std::make_shared<std::vector<scene::Draw2>>();
    draws->reserve(s.draws.size());
    std::vector<const scene::Draw2*> order;
    std::mt19937 rng(uint32_t(s.draws.size()));
    for (const scene::Draw2* from : s.draws) {
      scene::Draw2& to = draws->emplace_back(*from);
      order.push_back(&to);
      if (rng() % 3 == 0) to.brightness = std::array{.3f, 1.5f, 4.f, 40.f}[rng() % 4];
      if (first && order.size() == 1) to.brightness = 4.f;
      if (rng() % 3 == 0) to.blend = schema::BlendMode(rng() % 19);
    }
    auto step = scene::make_overlay_step(std::move(order), {draws, in.frame}, s.header);
    if (s.base) step = scene::with_base(std::move(step), *s.base);
    return s.groups.empty() ? step : scene::with_groups(std::move(step), s.groups);
  };
  for (const auto [front, bright] : {std::pair{true, false}, {false, false}, {true, true}, {false, true}}) {
    test::PicturesWorld world(*d, front ? fronted() : records());
    std::map<std::string, size_t> by;
    size_t pictures = 0, parts = 0, wrong = 0, above = 0;
    std::string first;
    for (size_t at = 0; at < all.size(); at += 7) {
      const std::span<const Input> some = std::span(all).subspan(at, std::min<size_t>(7, all.size() - at));
      std::vector<LayerPicture> list;
      for (const Input& in : some) list.push_back({bright ? lit(in, &in == &some.front()) : in.frame->overlay[0], in.size.width, in.size.height, float(in.size.width) / in.frame->view->frame_size[0]});
      const regions::ResourceFn any = [&](const ir::Hash& h) {
        for (const Input& in : some)
          try {
            if (const auto found = in.resources(h); !found.empty()) return found;
          } catch (const std::exception&) {
          }
        return std::span<const uint8_t>{};
      };
      const auto store = std::make_shared<LayerStore>();
      const auto drawn = DrawnLayers::make(list, any, store->cells());
      above += drawn->above();
      const auto got = test::run_pictures(world, drawn, any, store);
      ASSERT_EQ(got.error, "") << some[0].name;
      ++by[got.member], parts += drawn->names().size();
      for (size_t i = 0; i < list.size(); ++i, ++pictures) {
        const auto have = got.picture(drawn->pictures()[i]);
        ASSERT_EQ(have.size(), got.want[i].size());
        const auto* a = reinterpret_cast<const uint32_t*>(have.data());
        const auto* b = reinterpret_cast<const uint32_t*>(got.want[i].data());
        size_t off = 0, at0 = 0;
        for (size_t k = 0; k < 4 * have.size(); ++k)
          if (!rounds_alike(a[k], b[k]) && !off++) at0 = k;
        if (off && first.size() < 2000) {
          char s[160];
          std::snprintf(s, sizeof s, ": %zu words, word %zu of %zu,%zu is 0x%08x for 0x%08x; ", off, at0 % 4, at0 / 4 % some[i].size.width,
                        at0 / 4 / some[i].size.width, a[at0], b[at0]);
          first += some[i].name + s;
        }
        wrong += off;
      }
    }
    std::printf("{\"arm\": \"layers2d %s%s\", \"pictures\": %zu, \"layer_parts\": %zu, \"words\": %zu", front ? "front" : "records", bright ? " lit" : "", pictures, parts, wrong);
    for (const auto& [name, n] : by) std::printf(", \"%s\": %zu", name.c_str(), n);
    std::printf("}\n");
    EXPECT_EQ(wrong, 0u) << first;
    if (bright) EXPECT_GT(above, 30u);  // a run whose frames have one draw each may have none past white
    EXPECT_GT(pictures, 60u);
    EXPECT_GT(parts, 0u);
    if (!front) EXPECT_GT(by["coverage2d.layers.records"], 0u);
    if (front) EXPECT_GT(by["coverage2d.layers.groups"], 10u);
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(CoverageCompose, OneTileADispatchGivesTheSameBytes) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  Arm arm;
  arm.tuning = finest_bound();
  arm.options = finest();
  EXPECT_EQ(against_cpu(*d, "finest", arm, false).all(), 0u);
  arm.options = everywhere(finest());  // 64 lanes a dispatch
  EXPECT_EQ(against_cpu(*d, "finest front", arm, false).all(), 0u);
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(CoverageCompose, ChunksOfAnyLengthGiveTheSameBytes) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  Arm arm;
  arm.tuning = {{"dispatch_ns", d->deviceClass() == gpu::DeviceClass::VulkanCore ? 14'000 : 160'000}};  // several tiles by the class's prices
  Bench bench(*d, arm);
  Differences diff;
  uint64_t uneven = 0;  // works whose chunks have three lengths and more
  for (const Input& in : made()) {
    // The light a room gives is cut between its probes, and one of them alone is longer than so short a dispatch.
    bench.tuning = in.name.starts_with("forms wide") ? Tuning{{"dispatch_ns", 160'000}} : arm.tuning;
    bench.frame(in, [&](const NodeFrame& f, const graph::Instance& instance, const Pixels& got) {
      compare(in.name, got, finished(f), diff);
      for (const graph::Work& w : instance.works)
        for (size_t p = 0; w.implementation == kRecords && p < w.cuts.size(); ++p) {
          std::set<uint64_t> lengths;
          for (uint64_t k = 0; w.fragment->passes[p].name == kComposePass && k < w.cuts[p].chunks(); ++k) lengths.insert(w.cuts[p].chunk(k).end - w.cuts[p].chunk(k).begin);
          uneven += lengths.size() > 2;
        }
    });
  }
  EXPECT_GT(uneven, 5u);
  EXPECT_EQ(diff.all(), 0u) << diff.first;
  EXPECT_TRUE(tk::noErrors(*d));
}

// The order this moves is checked in node_test.cpp.
TEST(CoverageCompose, SteppedRecordingGivesTheSameBytes) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  for (const uint64_t k : {0u, 1u, 2u, 3u}) {
    const uint64_t stream = k % 2;
    Arm arm;
    if (k > 1) arm.options = everywhere();
    arm.stepped = true;
    arm.tuning = {{"stream_steps", stream}};
    Bench bench(*d, arm);
    Differences diff;
    const auto one = [&](const Input& in) {
      if (in.steps != 8 || in.frame->overlay.size() != 8 ||
          !std::ranges::all_of(in.frame->overlay, [](const auto& o) { return o && !o->draws.empty(); }))
        return;
      bench.frame(in, [&](const NodeFrame& f, const graph::Instance&, const Pixels& got) { compare(in.name, got, finished(f), diff); });
    };
    for (const Input& in : made()) one(in);
    each_video_frame(one);
    EXPECT_GT(diff.frames, 1u);
    EXPECT_EQ(diff.all(), 0u) << diff.first;
  }
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(CoverageCompose, ARetriedFrameGivesTheSameBytes) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  Differences diff;
  for (const Options& options : {records(), everywhere()}) {
  Arm arm;
  arm.options = options;
  Bench bench(*d, arm);
  for (const Input& in : made()) {
    NodeFrame f(*d, bench.reg, in.frame, in.resources, in.size, in.steps, {}, nullptr, bench.pipelines);
    ASSERT_TRUE(f.error.empty()) << f.error;
    auto first = graph::instantiate(f.ic);
    ASSERT_TRUE(first.instance) << first.error;
    std::string why;
    std::shared_ptr<gpu::Frame> held;
    if (const uint64_t words = run(f, *first.instance, why, &held).layer_words) {
      held->release(), held.reset(), why.clear();
      room_for_layers(f, words);
      first = graph::instantiate(f.ic);
      ASSERT_TRUE(first.instance) << first.error;
      run(f, *first.instance, why, &held);
    }
    ASSERT_TRUE(why.empty()) << why;
    graph::UnitOutcome out(first.instance->units[0].graph.segments.size());
    out.at(0).verdict.retry = true;
    const auto again = graph::retry(*first.instance, std::span(&out, 1), f.ic);
    ASSERT_TRUE(again.instance) << again.error;
    const Pixels got = run(f, *again.instance, why, &held);
    held->release();
    ASSERT_TRUE(why.empty()) << why;
    compare(in.name, got, finished(f), diff);
  }
  }
  EXPECT_EQ(diff.all(), 0u) << diff.first;
  EXPECT_TRUE(tk::noErrors(*d));
}

// The pass is priced by counts the CPU made from the records. The check
// build counts again in the kernels' own loops; tile by tile they are the
// CPU's, and summed they are the terms the instance was cut by.
TEST(CoverageCompose, TheKernelsLoopAsOftenAsThePassWasPriced) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  Arm arm;
  arm.options.module = controls::coverage2d_compose_found();
  arm.options.paint_module = controls::coverage2d_compose_paint_found();
  arm.options.found = true;
  Bench bench(*d, arm);
  Differences diff;
  uint64_t tiles = 0, priced = 0;
  std::map<std::string, graph::Count> greatest;
  const auto one = [&](const Input& in) {
    bench.frame(in, [&](const NodeFrame& f, const graph::Instance& instance, const Pixels& got) {
      compare(in.name, got, finished(f), diff);
      if (in.steps != 1 || f.data->cut(in.frame->overlay[0]->hash)) return;  // which slot is which step's or run's is not known here
      ASSERT_EQ(got.found.size(), 1u) << in.name;
      const StepData& s = *f.data->find(in.frame->overlay[0]->hash);
      std::map<std::string, graph::Count> counts;
      const auto add = [&](const char* name, uint64_t n) {
        auto& c = counts.try_emplace(name, graph::Count{name, 0, 0}).first->second;
        c.total += n, c.worst = std::max(*c.worst, n);
      };
      std::set<uint32_t> leveled;  // drawn by the kernels of levels: with some, or with a rare paint
      for (const TileList* l : {&s.lists.few, &s.lists.many, &s.lists.drawn, &s.lists.lit, &s.lists.brush, &s.lists.creased})
        for (uint32_t k = 0; k < l->count; ++k) leveled.insert(s.lists.tiles[l->first + 2 * k]);
      const uint32_t* w = got.found[0].data();
      uint64_t walk = 0;  // a lane's longest in a complex tile, whose batches have a group each; only the check build's have one for all
      for (size_t t = 0; t < got.found[0].size() / kFoundWords; ++t, w += kFoundWords) {
        const TileWork e = edged_work(*s.drawn, t), x = complex_work(*s.drawn, t);
        const TileCounts& c = s.drawn->counts()[t];
        const bool flat = one_value(*s.drawn, t);
        std::array<uint64_t, kFoundWords> want{};
        if (!flat)
          want = {e.entries, e.payload, e.pixel_payload, 0, x.batch_entries, x.payload, x.pixel_payload, x.batches};
        // The edged pass goes over a wholly complex tile, whose pixels all leave it before the loop.
        if (c.complex == 256) want[0] = 0;
        ASSERT_TRUE(std::equal(want.begin(), want.end(), w)) << in.name << " tile " << t << ": " << w[0] << " trips, "
            << w[1] << " words; complex " << w[4] << " trips, " << w[5] << " words, " << w[7] << " batches";
        ++tiles;
        if (flat) continue;
        add(kEdgedTiles, 1);
        if (c.complex) add(kComplexTiles, 1);
        if (leveled.contains(uint32_t(t))) add(kLevelEntries, std::max(uint32_t(c.levels), kFewLevels) * (e.entries + x.batch_entries));
        add(kEdgedEntries, c.complex == 256 ? e.entries : w[0]), add(kEdgedPayload, w[1]);
        if (w[7]) add(kComplexEntries, w[4]), add(kComplexMasks, w[5]), walk = std::max<uint64_t>(walk, w[4] / w[7]);
      }
      if (const auto at = counts.find(kEdgedEntries); at != counts.end()) counts[kEdgedDepth] = {kEdgedDepth, *at->second.worst, *at->second.worst, true};
      if (walk) counts[kComplexDepth] = {kComplexDepth, walk, walk, true};
      for (const auto& [name, c] : counts)
        if (auto& g = greatest[name]; c.total > g.total) g = c;
      const CostRow* row = nullptr;
      for (const CostRow& each : cost_rows())
        if (each.device_class == d->deviceClass()) row = &each;
      ASSERT_NE(row, nullptr);
      for (const auto& work : instance.works)
        for (size_t p = 0; p < work.fragment->passes.size() && p < work.cuts.size(); ++p) {
          if (work.fragment->passes[p].name != kComposePass) continue;
          const auto& prices = row->compose.counts;
          const auto& terms = work.cuts[p].terms;
          ASSERT_EQ(terms.size(), prices.size());
          for (size_t k = 0; k < terms.size(); ++k) {
            const auto at = counts.find(prices[k].name);
            const graph::Count want = at == counts.end() ? graph::Count{"", 0, 0, terms[k].per_dispatch} : at->second;
            EXPECT_EQ(terms[k].total, want.total) << in.name << " " << prices[k].name;
            EXPECT_EQ(terms[k].per_unit, *want.worst) << in.name << " " << prices[k].name;
            EXPECT_EQ(terms[k].per_dispatch, want.per_dispatch) << in.name << " " << prices[k].name;
            ++priced;
          }
        }
    });
  };
  for (const Input& in : made()) one(in);
  each_real(one);
  EXPECT_GT(priced, 0u);
  std::printf("{\"arm\": \"found\", \"tiles\": %llu", (unsigned long long)tiles);
  for (const auto& [name, c] : greatest)
    std::printf(", \"%s\": [%llu, %llu]", name.c_str(), (unsigned long long)c.total, (unsigned long long)*c.worst);
  std::printf("}\n");
  EXPECT_EQ(diff.all(), 0u) << diff.first;
  EXPECT_TRUE(tk::noErrors(*d));
}

TEST(CoverageCompose, EveryByteIsWritten) {
  {
    PLD_GPU_OPEN(probe, tk::options());
    PLD_GPU_COMPARES_KERNEL_BYTES(*probe);
  }
  struct Case {
    const char* name;
    std::shared_ptr<const gpu::ShaderModule> module;
    bool equal;
  };
  const auto inputs = made();
  for (const Case& c : {Case{"records", nullptr, true},
                        Case{"an empty tile skipped", controls::coverage2d_empty_skipped(), false},
                        Case{"a complex pixel skipped", controls::coverage2d_complex_skipped(), false}})
    for (const Input& in : inputs) {
      if (in.name != "fixture one-step" && in.name != "fixture absent-opening-and-middle") continue;
      int call = 0;
      bool equal = false;
      const tk::Case twice = [&](gpu::Device& device) {
        Arm arm;
        arm.options.module = c.module;
        arm.options.prefill = overlay2d::controls::overlay2d_prefill_ids();
        arm.options.prefill_pattern = call++ == 0 ? 0xA5A5A5A5u : 0x5A5A5A5Au;
        Bench bench(device, arm);
        tk::Captures out(3);
        bench.frame(in, [&](const NodeFrame&, const graph::Instance&, const Pixels& got) {
          const auto put = [](auto& to, const std::vector<uint32_t>& from) {
            to.resize(from.size() * 4);
            std::memcpy(to.data(), from.data(), to.size());
          };
          put(out[0], got.y5), put(out[1], got.ids), put(out[2], got.records);
        });
        return out;
      };
      EXPECT_TRUE(tk::poisonRuns(twice, equal)) << c.name << ", " << in.name;
      EXPECT_EQ(equal, c.equal) << c.name << ", " << in.name;
    }
}

TEST(CoverageCompose, EachFaultIsSeen) {
  PLD_GPU_OPEN(d, tk::options());
  PLD_GPU_COMPARES_KERNEL_BYTES(*d);
  Arm colour, ids;
  colour.options.module = controls::coverage2d_colour_step();
  ids.options.module = controls::coverage2d_id_shifted();
  const Differences c = against_cpu(*d, "fault: colour", colour, false);
  EXPECT_GT(c.colour, 0u);
  EXPECT_EQ(c.points + c.ids, 0u);
  const Differences i = against_cpu(*d, "fault: ids", ids, false);
  EXPECT_GT(i.ids, 0u);
  EXPECT_EQ(i.colour + i.points, 0u);
  if (d->deviceClass() == gpu::DeviceClass::VulkanCore)
    for (const uint32_t fault : {1u, 2u, 3u}) {
      Arm front;
      front.options = everywhere();
      front.options.front_fault = fault;
      EXPECT_GT(against_cpu(*d, ("fault: front " + std::to_string(fault)).c_str(), front, false).all(), 0u);
    }
  EXPECT_TRUE(tk::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::coverage2d::test
