// Frames with layers in the world on a GPU: how far they are from sums by hand, what they look like, and what they cost.
//
//   pld-world2d check [HEIGHT [ONLY]]              each effect alone, on drawings of ink and blots, against the mean of many
//                                                  sharp frames: over the disc, over the shutter, or both
//   pld-world2d show SCENE HEIGHT FRAMES DIR       a scene's frames as PPM files (sRGB); SCENE: a name in world_scenes.h, or
//                                                  a package (*.pldn)
//   pld-world2d drive SCENE HEIGHT FIRST FRAMES    how long the GPU is busy with each of so many frames in a row, with what the
//                                                  frames before it left; and the memory of the copies that it reads
//   pld-world2d edge HEIGHT TILT [DIR]             a hard edge in a slow pan, against the reference, and its frames
//   pld-world2d times LAPS HEIGHT SCENE [FRAME]    the GPU's time by pass, the least of LAPS; meant for a machine of its own
//                                                  with its clocks held and without validation
//   pld-world2d layers LAPS HEIGHT SCENE [FRAME]   what of engine.world2d's time is each layer's: with it alone, and without it
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>

#include "world_judge.h"

using namespace palladion;
using namespace render::world2d;
using namespace render::world2d::test;

namespace {

void write(const Picture& p, const std::string& file) {
  std::ofstream out(file, std::ios::binary);
  out << "P6\n" << p.width << ' ' << p.height << "\n255\n";
  std::vector<char> row(std::size_t(p.width) * 3);
  for (int y = 0; y < p.height; ++y) {
    for (int x = 0; x < p.width; ++x)
      for (int c = 0; c < 3; ++c) row[std::size_t(3 * x + c)] = char(std::lround(255 * std::min(encoded(p(x, y)[c]), 1.f)));
    out.write(row.data(), std::streamsize(row.size()));
  }
  if (!out.flush()) throw std::runtime_error("cannot write " + file);
}

/// Places of a disc one across, spread evenly.
std::vector<Vec2> places(int n) {
  std::vector<Vec2> p;
  for (int i = 0; i < n; ++i) {
    const double r = .5 * std::sqrt((i + .5) / n), a = i * 2.399963229728653;
    p.push_back({float(r * std::cos(a)), float(r * std::sin(a))});
  }
  return p;
}

/// The mean of a layer's sharp frames, over the disc and the instants of its shutter.
Picture mean_of(Stage& s, const scene::SeenLayer& l, scene::Vec3 background, int W, int H, int discs, int instants) {
  Picture sum;
  const auto disc = l.blur > 0 ? places(discs) : std::vector<Vec2>{{0, 0}};
  const int n = l.seen.size() == 3 ? instants : 1;
  for (int k = 0; k < n; ++k)
    for (const Vec2& o : disc) {
      scene::SeenLayer one = l;
      Affine2d m = l.seen[l.seen.size() / 2].transform;
      if (n > 1) {
        const double t = (k + .5) / n, a = (2 * t - 1) * (t - 1), b = 4 * t * (1 - t), c = t * (2 * t - 1);
        for (std::size_t i = 0; i < 6; ++i) m[i] = a * l.seen[0].transform[i] + b * l.seen[1].transform[i] + c * l.seen[2].transform[i];
      }
      m[4] += double(l.blur) * double(o[0]), m[5] += double(l.blur) * double(o[1]);
      one.seen = {{m, 1}}, one.blur = 0;
      const Picture p = s.draw(world({one}, background), W, H);
      if (sum.at.empty()) sum = p;
      else
        for (std::size_t i = 0; i < sum.at.size(); ++i) sum.at[i] += p.at[i];
    }
  for (float& v : sum.at) v /= float(n * int(disc.size()));
  return sum;
}

/// With PLD_WORLD_PAIRS=DIR, both pictures of each comparison.
void keep(const std::string& what, const Picture& a, const Picture& b) {
  const char* dir = std::getenv("PLD_WORLD_PAIRS");
  if (!dir) return;
  std::filesystem::create_directories(dir);
  static int count = 0;
  std::string name = std::to_string(100 + count++) + "-" + what;
  std::ranges::replace_if(name, [](char c) { return !std::isalnum(static_cast<unsigned char>(c)) && c != '.'; }, '-');
  write(a, std::string(dir) + "/" + name + "-got.ppm"), write(b, std::string(dir) + "/" + name + "-sum.ppm");
}

int check(int H, const std::string& only) {
  Stage s(512);
  const int W = (H * 16 / 9 + 1) / 2 * 2;
  const float px = 8.f / float(H);
  const auto ground = drawing(3, 9, 6, px, true), marks = drawing(4, 7, 4, px, false);
  const scene::Vec3 light{.95f, .93f, .9f};
  int bad = 0;
  const auto asked = [&](const std::string& what) { return what.find(only) != std::string::npos; };
  const auto say = [&](const std::string& what, const Picture& a, const Picture& b, double mean = 2, double high = 6) {
    const Off o = apart(a, b);
    const bool ok = o.mean <= mean && o.high <= high;
    keep(what, a, b);
    std::printf("%-58s mean %6.3f  99.9%% %6.2f  most %6.1f  contrast %.3f%s\n", what.c_str(), o.mean, o.high, o.most, o.contrast, ok ? "" : "  <-- OFF");
    std::fflush(stdout), bad += !ok;
  };
  const Affine2d home{1, 0, 0, 1, 0, 0};
  const auto moved = [&](double dx, double dy, double zoom = 1, double turn = 0) {  // px, over the whole shutter
    std::vector<Affine2d> m;
    for (const double t : {-.5, 0., .5}) {
      const double k = std::pow(zoom, t), c = k * std::cos(turn * t), z = k * std::sin(turn * t);
      m.push_back({c, z, -z, c, dx * t * double(px) + .013, dy * t * double(px) + .007});
    }
    return m;
  };
  // A sharp one against its draws on the frame's own pixels.
  for (const Affine2d& m : {home, Affine2d{1, 0, 0, 1, .0113, .0047}, Affine2d{1.3, 0, 0, 1.3, .1, 0}, Affine2d{.96, .2, -.2, .96, 0, 0}})
    for (const auto& c : {ground, marks})
      if (asked("sharp, kept against drawn")) say("sharp, kept against drawn", s.draw(world({standing(c, {m})}, light), W, H), s.draw(world({changing(c, {m})}, light), W, H), 1, 1000);
  for (const double w : {.5, .8, 1., 1.3, 1.7, 2.5, 4., 7., 13., 24., 60.}) {
    const auto l = standing(marks, {{1, 0, 0, 1, .0113, .0047}}, 20, float(w) * px);
    const std::string name = "a disc " + std::to_string(w).substr(0, 4) + " px across";
    if (asked(name)) say(name, s.draw(world({l}, light), W, H), mean_of(s, l, light, W, H, w < 8 ? 200 : w < 30 ? 700 : 3000, 1));
  }
  const auto smear = [&](const std::string& name, const Content& c, std::vector<Affine2d> m, float blur = 0) {
    const auto l = standing(c, std::move(m), 20, blur * px);
    if (asked(name)) say(name + ", against its whole path", s.draw(world({l}, light), W, H), s.draw(world({l}, light), W, H, true));
  };
  for (const double v : {.3, .7, 1., 1.5, 2.2, 3., 4., 6., 10., 17., 30., 60., 120., 480., 960.}) {
    smear("a pan of " + std::to_string(v).substr(0, 4) + " px", marks, moved(v, 0));
    smear("a slanted one", marks, moved(v * .8, v * .6));
  }
  smear("a nearly level one of 20 px", marks, moved(20, .7));
  smear("a zoom of 5%", ground, moved(0, 0, 1.05));
  smear("a turn of 2 degrees", ground, moved(0, 0, 1, .035));
  smear("a pan of 25 px of a layer 5 px out of focus", marks, moved(25, 4), 5);
  smear("a pan of 25 px of a layer 1 px out of focus", marks, moved(25, 4), 1);
  // Against the CPU's reference, which shares no code with the passes but the 2D function.
  const auto judged = [&](const std::string& name, const Frame& f, double mean = 2, double high = 6) {
    if (!asked(name + ", judged")) return;
    say(name + ", judged", s.draw(f, W, H), reference(s, *f, W, H), mean, high);
  };
  const Vec4 night{.05f, .06f, .1f, 1};
  const auto left = scene::make_picture_content({box(-5, -4, .31f, 1, night)}), right = scene::make_picture_content({box(.31f, -4, 5, 2, night)});
  for (const double v : {0., 2., 12., 40.})
    judged("two pieces that meet, " + std::to_string(int(v)) + " px", world({standing(left, moved(v, 0)), standing(right, moved(v, 0))}, {1, 1, 1}));
  judged("two pieces that part, 30 px and 34", world({standing(left, moved(30, 0)), standing(right, moved(34, 3))}, {1, 1, 1}));
  judged("marks on marks, 20 px and 9", world({standing(ground, moved(9, 0)), standing(marks, moved(20, 2))}, light));
  judged("marks, 14 px, over a still ground", world({standing(ground, {home}), standing(marks, moved(14, 2))}, light));
  judged("marks, still", world({standing(ground, {home}), standing(marks, {home})}, light));
  for (const double w : {1., 3., 8., 30.}) judged("marks, a disc of " + std::to_string(int(w)) + " px", world({standing(ground, {home}), standing(marks, {home}, 20, float(w) * px)}, light));
  judged("drawn, still", world({changing(ground, {home}), changing(marks, {home})}, light));
  judged("drawn, 14 px", world({changing(ground, {home}), changing(marks, moved(14, 2))}, light));
  for (const double w : {1., 8., 40.}) judged("drawn, a disc of " + std::to_string(int(w)) + " px", world({changing(ground, {home}), changing(marks, {home}, float(w) * px)}, light));
  judged("drawn, a disc of 5 px and 14 px", world({standing(ground, {home}), changing(marks, moved(14, 2), 5 * px)}, light));
  auto shine = box(-3, -2, 3, 2, {.4f, .4f, 0, 1});
  shine.blend = schema::BlendMode::Plus;
  const auto glow = scene::make_picture_content({box(-3, -2, 3, 2, {.6f, 0, 0, .5f}), shine});
  judged("a glow", world({standing(glow, {home})}, {.3f, .3f, .3f}));
  judged("a glow, 14 px", world({standing(glow, moved(14, 3))}, {.3f, .3f, .3f}));
  judged("a glow, a disc of 9 px", world({standing(glow, {home}, 20, 9 * px)}, {.3f, .3f, .3f}));
  judged("a glow, a disc of 9 px and 14 px", world({standing(glow, moved(14, 3), 20, 9 * px)}, {.3f, .3f, .3f}));
  for (const double w : {1.6, 3., 7., 20.}) judged("marks 5 times as large as at rest, a disc of " + std::to_string(w).substr(0, 3) + " px", world({standing(marks, {{5, 0, 0, 5, .3, .2}}, 20, float(w) * px)}, light));
  if (const auto l = standing(marks, moved(18, 5)); asked("the whole path"))
    say("the whole path of 19 px, against 64 frames", s.draw(world({l}, light), W, H, true), mean_of(s, l, light, W, H, 1, 64));
  std::printf("%d off\n", bad);
  return bad != 0;
}

/// The slow pan of world_judge.h's edge, frame by frame. Kept, and drawn for each frame.
int edge(int H, double tilt, const std::string& dir) {
  Stage s;
  const int W = (H * 16 / 9 + 1) / 2 * 2, frames = 40;
  for (const bool kept : {true, false}) {
    std::vector<EdgeOff> all;
    for (int f = 0; f < frames; ++f) {
      Picture got;
      all.push_back(edge_off(s, W, H, tilt, f, kept, &got));
      if (dir.empty()) continue;
      std::filesystem::create_directories(dir);
      char file[48];
      std::snprintf(file, sizeof file, "/%s-%03d.ppm", kept ? "kept" : "drawn", f);
      write(got, dir + file);
    }
    const auto [a, b] = std::ranges::minmax(all, {}, &EdgeOff::mean);
    const auto [c, e] = std::ranges::minmax(all, {}, &EdgeOff::place);
    std::printf("%s, tilt %.3f: the cover's error in a pixel at the edge from %.4f to %.4f over the frames, at most %.3f; the edge stands off by %.4f to %.4f px; frame 0: %.4f\n",
                kept ? "kept " : "drawn", tilt, a.mean, b.mean, std::ranges::max(all, {}, &EdgeOff::most).most, c.place, e.place, all[0].mean);
  }
  return 0;
}

int show(const std::string& name, int H, int frames, const std::string& dir) {
  Stage s;
  std::filesystem::create_directories(dir);
  const int W = (H * 16 / 9 + 1) / 2 * 2;
  const auto scene = scene_named(name, s, 8.f / float(H));
  const std::string stem = dir + "/" + std::filesystem::path(name).stem().string() + "-";
  for (int f = 0; f < frames; ++f) {
    const std::string number = std::to_string(f);
    write(s.draw(scene(f), W, H), stem + std::string(3 - std::min<std::size_t>(number.size(), 3), '0') + number + ".ppm");
  }
  return 0;
}

int times(int laps, int H, const std::string& name, int f) {
  Stage s;
  const int W = (H * 16 / 9 + 1) / 2 * 2;
  const auto scene = scene_named(name, s, 8.f / float(H));
  const auto world = frame_world(*scene(f), W, H, s.resources, s.store->cells());
  std::uint64_t cells = 0;
  for (const auto& c : world->copies) cells += std::uint64_t(c.across()) * c.down();
  std::printf("{\"scene\": \"%s\", \"height\": %d, \"layers\": %u, \"screens\": %.1f, \"parts\": %zu, \"copies\": %zu, \"copies' cells, M\": %.2f", name.c_str(), H, world->layers,
              world->screens, world->read.size(), world->copies.size(), double(cells) / 1e6);
  // With the pictures and copies that an earlier frame made; then making the copies too, of which the device's queries
  // may time some only.
  for (const bool keep : {true, false}) {
    s.keep_copies = keep;
    if (!keep) s.forget();
    s.draw(scene(f), W, H);
    std::map<std::string, double> best;  // by pass, of all nodes of a kind
    std::size_t timed = 0;
    for (int lap = 0; lap < laps; ++lap) {
      s.draw(scene(f), W, H, false, true);
      std::map<std::string, double> now;
      timed = 0;
      for (const auto& [pass, us] : s.times) now[pass.substr(pass.rfind('.', pass.rfind('.') - 1) + 1)] += us, timed += pass.ends_with("lens2d.gather");
      for (const auto& [pass, us] : now) {
        auto& b = best.try_emplace(pass, 1e30).first->second;
        b = std::min(b, us);
      }
    }
    if (!keep) std::printf(", \"made and timed\": %zu", timed);
    for (const auto& [pass, us] : best)
      if (keep || pass.starts_with("lens2d")) std::printf(", \"%s\": %.0f", pass.c_str(), us);
    if (world->copies.empty()) break;
  }
  std::printf("}\n");
  return 0;
}

int layers(int laps, int H, const std::string& name, int f) {
  Stage s;
  const int W = (H * 16 / 9 + 1) / 2 * 2;
  const Frame all = scene_named(name, s, 8.f / float(H))(f);
  const auto lay = [&](const Frame& d) {
    s.forget();
    s.draw(d, W, H);
    double least = 1e30;
    for (int lap = 0; lap < laps; ++lap) {
      s.draw(d, W, H, false, true);
      double now = 0;
      for (const auto& [pass, us] : s.times) now += pass.ends_with("world2d.lay") ? us : 0;
      least = std::min(least, now);
    }
    return least;
  };
  const auto of = [&](auto&& keeps) {
    std::vector<scene::SeenLayer> some;
    for (std::size_t k = 0; k < all->world.size(); ++k)
      if (keeps(k)) some.push_back(all->world[k]);
    return world(std::move(some), all->view->background);
  };
  std::printf("all: %.0f us\n", lay(all));
  for (std::size_t k = 0; k < all->world.size(); ++k) {
    const Frame one = of([&](std::size_t i) { return i == k; });
    const auto w = frame_world(*one, W, H, s.resources, s.store->cells());
    if (!w) continue;
    std::uint64_t bytes = 0;
    for (const auto& c : w->copies) bytes += 4 * c.words();
    const std::uint32_t is = w->table[WORLD_FLAGS];
    const auto way = [&](std::size_t at) { return std::hypot(std::bit_cast<float>(w->table[at + 4]) + W / 2.f * std::bit_cast<float>(w->table[at]), std::bit_cast<float>(w->table[at + 5]) + W / 2.f * std::bit_cast<float>(w->table[at + 1])); };
    const auto& l = all->world[k];
    const double alone = lay(one), without = lay(of([&](std::size_t i) { return i != k; }));
    std::printf("%2zu, z %5.1f: disc %5.1f px, way %5.1f px%s, %.2f screens, copies %4.0f MB; alone %6.0f us, the rest without it %6.0f us\n", k, double(l.z), double(l.blur) * H / 8,
                double(is & WORLD_IS_SMEARED ? way(WORLD_BACK) + way(WORLD_ON) : 0), is & WORLD_IS_WITH ? " with the next" : "", w->screens, double(bytes) / 1e6, alone, without);
  }
  return 0;
}

int drive(const std::string& name, int H, int first, int frames) {
  Stage s;
  const int W = (H * 16 / 9 + 1) / 2 * 2;
  const auto scene = scene_named(name, s, 8.f / float(H));
  // What a frame takes with one small still layer, most of it the picture's copy.
  const Frame none = world({standing(scene::make_picture_content({box(0, 0, .1f, .1f, {1, 1, 1, 1}), box(0, 0, .05f, .05f, {1, 0, 0, 1})}), {{1, 0, 0, 1, 0, 0}})});
  double least = 1e30;
  for (int k = 0; k < 12; ++k) s.draw(none, W, H), least = std::min(least, s.whole);
  // Once for how much room its kept pictures need, which the stage learns by making everything again.
  for (int f = first - 1; f < first + frames; ++f) s.draw(scene(f), W, H);
  s.forget();
  double sum = 0, most = 0;
  std::string rows;
  for (int f = first - 1; f < first + frames; ++f) {  // one before, which makes what holds
    const Frame frame = scene(f);
    s.draw(frame, W, H);
    std::uint64_t bytes = 0;
    if (const auto w = frame_world(*frame, W, H, s.resources, s.store->cells()))
      for (const auto& c : w->copies) bytes += 4 * c.words();
    const double us = std::max(s.whole - least, 0.);
    if (f >= first) {
      sum += us, most = std::max(most, us);
      char row[160];
      std::snprintf(row, sizeof row, "%d: %.0f us, copies made %.1f M cells, read %.0f MB\n", f, us, double(s.made) / 1e6, double(bytes) / 1e6);
      rows += row;
    }
    s.forget_old();
  }
  std::printf("%s at %d: %.0f us a frame, at most %.0f, beside %.0f for a frame of nothing\n%s", name.c_str(), H, sum / frames, most, least, rows.c_str());
  return 0;
}

}  // namespace

int main(int argc, char** argv) try {
  const std::string what = argc > 1 ? argv[1] : "";
  if (what == "check") return check(argc > 2 ? std::stoi(argv[2]) : 270, argc > 3 ? argv[3] : "");
  if (what == "show" && argc == 6) return show(argv[2], std::stoi(argv[3]), std::stoi(argv[4]), argv[5]);
  if (what == "edge" && argc >= 4) return edge(std::stoi(argv[2]), std::stod(argv[3]), argc > 4 ? argv[4] : "");
  if (what == "times" && argc >= 5) return times(std::stoi(argv[2]), std::stoi(argv[3]), argv[4], argc > 5 ? std::stoi(argv[5]) : 10);
  if (what == "layers" && argc >= 5) return layers(std::stoi(argv[2]), std::stoi(argv[3]), argv[4], argc > 5 ? std::stoi(argv[5]) : 10);
  if (what == "drive" && argc == 6) return drive(argv[2], std::stoi(argv[3]), std::stoi(argv[4]), std::stoi(argv[5]));
  std::fprintf(stderr, "usage: check [HEIGHT [ONLY]] | show SCENE HEIGHT FRAMES DIR | edge HEIGHT TILT [DIR] | times LAPS HEIGHT SCENE [FRAME] | layers LAPS HEIGHT SCENE [FRAME] | drive SCENE HEIGHT FIRST FRAMES\n");
  return 2;
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
