// What the pictures of planes cost: the GPU's time by pass, the least of so many laps, and the CPU's for what a frame reads.
//   pld-world2d-planes LAPS HEIGHT [SCENE]
// Meant for a machine of its own.
#include <cstdio>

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

int run(int laps, int height, const std::string& only) {
  const std::vector<Scenery> all{
      {"nothing on a plane", [](Town& t) { t.box(t.layer(14), 0, 0, 2, 3, kRed); }},
      {"a street", [](Town& t) { street(t); }},
      {"a soft street", [](Town& t) { street(t), lens(t, .25, 14); }},
      {"a very soft street", [](Town& t) { street(t), lens(t, 1, 8); }},
      {"a street in a travel", [](Town& t) { street(t), travels(t); }, 10, 8},
      {"a soft street in a travel", [](Town& t) { street(t), travels(t), lens(t, .25, 14); }, 10, 8},
      {"a market", market},
      {"a soft market", [](Town& t) { market(t), lens(t, .25, 14); }},
      {"a soft market in a travel", [](Town& t) { market(t), travels(t), lens(t, .25, 14); }, 10, 8},
  };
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
    stage.draw(d, width, height);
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
  return palladion::render::world2d::test::run(std::stoi(argv[1]), std::stoi(argv[2]), argc > 3 ? argv[3] : "");
}
