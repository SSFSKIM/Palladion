// What the pictures of planes cost: the GPU's time by pass, the least of so many laps, and the CPU's for what a frame reads.
//   pld-world2d-planes LAPS HEIGHT [SCENE]
//   pld-world2d-planes pack DIR      the scenes as packages of 20 frames, for the whole engine (palladion frame, render)
// Meant for a machine of its own.
#include <cstdio>
#include <fstream>

#include "planes_scenes.h"

namespace palladion::render::world2d::test {
namespace {

const Rgb kStone{.75, .7, .6}, kDark{.25, .22, .3}, kRed{.8, .15, .1}, kBlue{.15, .25, .8};

void lens(Town& t, double aperture, double focus) {
  t.s.base(t.camera, P::Aperture, kit::constant({aperture})), t.s.base(t.camera, P::FocusDistance, kit::constant({focus}));
}
void travels(Town& t) { t.s.tween(t.camera, P::Translation, t.span(0, 20), kit::constant({-1, 0, 20}), kit::constant({1, 0, 18})); }
/// Paving to the horizon with a shadow and a patch.
std::uint32_t street(Town& t) {
  const auto floor = t.floor(), shadow = t.lies(floor);
  t.flags(floor, -14, -6, 14, 44, 1, kStone, kDark);
  t.box(shadow, 0, 4, 6, 6, {.05, .05, .08}, .5, .4);
  t.s.pkg->composition->nodes[shadow]->blend = S::BlendMode::Multiply;
  return floor;
}
/// Stalls on both sides of a street, each a wall that goes away from the camera, and people on it.
void market(Town& t) {
  const auto floor = street(t);
  for (int k = 0; k < 3; ++k)
    for (const double side : {-1., 1.}) t.flags(t.plane(9 + 4 * k, {side * 6, 0}, turned(1, side * 1.2)), -2, -4, 2, 2, .5, side < 0 ? kRed : kBlue, kStone);
  for (int k = 0; k < 8; ++k) t.box(t.stands(8 + 2 * k, floor), -4 + 1.1 * k, -1.8, .7, 2.6, k % 2 ? kRed : kBlue);
}

/// A floor, and as many walls about it as make so many planes: to the left, at the back, to the right.
void room(Town& t, int planes) {
  street(t);
  for (int k = 0; k < planes - 1; ++k) {
    const double x = k == 0 ? -7 : k == 1 ? 0 : 7, turn = k == 0 ? 1.45 : k == 1 ? 0 : -1.45;
    t.flags(t.plane(18, {x, 0}, turned(1, turn)), k == 1 ? -8 : -14, -1.5 / .9, k == 1 ? 8 : 14, 5, 1, k == 0 ? kRed : kBlue, kStone);
  }
}

int run(int laps, int height, const std::string& only, const std::string& into = {}) {
  std::vector<Scenery> all{{"nothing on a plane", [](Town& t) { t.box(t.layer(14), 0, 0, 2, 3, kRed); }}};
  static const char* const kNames[4][4] = {{"one plane", "one plane, soft", "one plane, in a travel", "one plane, soft, in a travel"},
                                           {"two planes", "two planes, soft", "two planes, in a travel", "two planes, soft, in a travel"},
                                           {"four planes", "four planes, soft", "four planes, in a travel", "four planes, soft, in a travel"},
                                           {"a market", "a market, soft", "a market, in a travel", "a market, soft, in a travel"}};
  for (int n = 0; n < 4; ++n)
    for (int how = 0; how < 4; ++how)
      all.push_back({kNames[n][how], [n, how](Town& t) {
                       if (n == 3) market(t);
                       else room(t, 1 << n);
                       if (how & 1) lens(t, .25, 14);
                       if (how & 2) travels(t);
                     }, 10, how & 2 ? 8u : 1u});
  // What it costs where planes meet: six walls that go through one another in steps, all soft, and the same without crossing.
  for (const bool meet : {true, false})
    all.push_back({meet ? "six walls that meet, soft" : "six walls apart, soft", [meet](Town& t) {
                     for (int k = 0; k < 3; ++k)
                       for (const double side : {-1., 1.})
                         t.box(t.plane(meet || side < 0 ? 14 : 22, {5. * k - 5, 0}, turned(1, side * .8)), 0, 0, 5, 8, side < 0 ? kRed : kBlue);
                     lens(t, 1, 30);
                   }});
  // A frame full of cards that lean, each painted with a sharp picture of a drawing.
  all.push_back({"cards with pictures", [](Town& t) {
                   t.box(t.layer(30), 0, 0, 40, 24, kDark);
                   using V = S::PathVerb;
                   const std::vector<V> four{V::MoveTo, V::LineTo, V::LineTo, V::LineTo, V::Close};
                   const auto filled = [&](std::uint32_t in, double x, double y, double wide, double high, Rgb c) {
                     const auto n = t.s.path(in, kit::path_data(four, {x, y, x + wide, y, x + wide, y + high, x, y + high}));
                     t.s.base(n, P::FillColor, kit::constant({c[0], c[1], c[2]})), t.s.base(n, P::FillOpacity, kit::constant({1})), t.s.base(n, P::StrokeOpacity, kit::constant({0}));
                     return n;
                   };
                   const auto drawing = t.s.group();
                   t.s.base(drawing, P::Translation, kit::constant({64, 0, 0}));  // itself out of sight
                   for (int k = 0; k < 72; ++k) filled(drawing, -1.7 + .29 * (k % 12), 1.1 * (k / 12) - 3.2, .17, 1. - .03 * (k % 12), k % 3 ? kRed : kStone);
                   const auto picture = t.s.soft_picture(drawing, {0, 0});
                   for (int k = -2; k <= 2; ++k) t.s.paint_with(filled(t.plane(12, {2.4 * k, 0}, turned(1, .8)), -1.8, -3.4, 3.6, 6.8, {1, 1, 1}), true, picture, S::PaintUnit::User, std::array<double, 6>{1, 0, 0, 1, -64, 0});
                 }});
  if (!into.empty()) {
    for (const Scenery& s : all) {
      const Filmed film(s);
      std::ofstream out(into + "/" + s.name + ".pldn", std::ios::binary);
      out.write(reinterpret_cast<const char*>(film.scene.built->file.data()), std::streamsize(film.scene.built->file.size()));
      if (!out) return 1;
    }
    return 0;
  }
  Stage stage;
  const int width = (height * 16 / 9 + 1) / 2 * 2;
  for (const Scenery& s : all) {
    if (!only.empty() && only != s.name) continue;
    const Filmed film(s);
    const Frame d = film.described();
    if (!d) return 1;
    stage.resources = film.resources();
    stage.forget();
    double cpu = 1e30;
    std::shared_ptr<const FrameWorld> world;
    for (int k = 0; k < 5; ++k) {
      const auto begin = std::chrono::steady_clock::now();
      world = frame_world(*d, width, height, stage.resources, stage.store->cells());
      cpu = std::min(cpu, std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - begin).count());
    }
    std::uint64_t bytes = 0;
    for (const PlanePicture& p : world->planes.pictures) bytes += 4 * (p.words() + (p.blurred ? p.shown_words() : 0));
    keep(s.name, stage.draw(d, width, height));
    std::map<std::string, double> best;
    for (int lap = 0; lap < laps; ++lap) {
      stage.draw(d, width, height, false, true);
      std::map<std::string, double> now;
      for (const auto& [pass, us] : stage.times) now[pass.substr(pass.rfind('.', pass.rfind('.') - 1) + 1)] += us;
      for (const auto& [pass, us] : now) {
        auto& b = best.try_emplace(pass, 1e30).first->second;
        b = std::min(b, us);
      }
    }
    std::printf("%-28s %d: pictures %zu, %.0f MB, cpu %.0f us;", s.name, height, world->planes.pictures.size(), double(bytes) / 1e6, cpu);
    for (const auto& [pass, us] : best) std::printf(" %s %.0f", pass.c_str(), us);
    std::printf("\n");
    std::fflush(stdout);
  }
  return 0;
}

}  // namespace
}  // namespace palladion::render::world2d::test

int main(int argc, char** argv) {
  if (argc < 3) return std::fprintf(stderr, "usage: LAPS HEIGHT [SCENE]\n"), 2;
  if (std::string(argv[1]) == "pack") return palladion::render::world2d::test::run(0, 0, "", argv[2]);
  return palladion::render::world2d::test::run(std::stoi(argv[1]), std::stoi(argv[2]), argc > 3 ? argv[3] : "");
}
