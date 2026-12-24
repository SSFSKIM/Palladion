// Frames with layers in the world on a GPU: how far they are from sums by hand, what they look like, and what they cost.
//
//   pld-world2d check [HEIGHT [ONLY]]              each effect alone, on drawings of ink and blots, against the mean of many
//                                                  sharp frames: over the disc, over the shutter, or both
//   pld-world2d show SCENE HEIGHT FRAMES DIR       a scene's frames as PPM files (sRGB)
//   pld-world2d edge HEIGHT TILT [DIR]             a hard edge in a slow pan, against the reference, and its frames
//   pld-world2d times LAPS HEIGHT SCENE            the GPU's time by pass, the least of LAPS; meant for a machine of its own
//                                                  with its clocks held and without validation
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>

#include "../../coverage2d/testing/world_reference.h"
#include "world_scenes.h"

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
}

struct Off {
  double mean = 0, most = 0, high = 0, contrast = 1;  // codes of 255; the 99.9th percentile; of neighbours, over the other's
};
Off apart(const Picture& a, const Picture& b, int edge = 0) {
  std::vector<float> all;
  double ca = 0, cb = 0;
  Off o;
  const auto code = [](const Picture& p, int x, int y, int c) { return 255 * std::min(encoded(p(x, y)[c]), 1.f); };
  for (int y = edge; y < a.height - edge; ++y)
    for (int x = edge; x < a.width - edge; ++x)
      for (int c = 0; c < 3; ++c) {
        const float d = std::fabs(code(a, x, y, c) - code(b, x, y, c));
        all.push_back(d), o.mean += double(d);
        if (x + 1 < a.width - edge) ca += std::fabs(double(code(a, x, y, c) - code(a, x + 1, y, c))), cb += std::fabs(double(code(b, x, y, c) - code(b, x + 1, y, c)));
        if (y + 1 < a.height - edge) ca += std::fabs(double(code(a, x, y, c) - code(a, x, y + 1, c))), cb += std::fabs(double(code(b, x, y, c) - code(b, x, y + 1, c)));
      }
  o.mean /= double(all.size()), o.contrast = ca / std::max(cb, 1e-9);
  const auto at = all.begin() + std::ptrdiff_t(double(all.size()) * .999);
  std::nth_element(all.begin(), at, all.end());
  o.high = double(*at), o.most = double(*std::max_element(all.begin(), all.end()));
  return o;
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
  Stage s;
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
  for (const double v : {.3, .7, 1., 1.5, 2.2, 3., 4., 6., 10., 17., 30., 60., 120.}) {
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
    const auto sum = render::coverage2d::draw_world(*f, W, H, s.resources);
    Picture p{W, H, std::vector<float>(std::size_t(W) * std::size_t(H) * 4, 1.f), {}};
    for (std::size_t i = 0; i < sum.light.size(); ++i)
      for (std::size_t c = 0; c < 3; ++c) p.at[4 * i + c] = float(sum.light[i][c]);
    say(name + ", judged", s.draw(f, W, H), p, mean, high);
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
  if (const auto l = standing(marks, moved(18, 5)); asked("the whole path"))
    say("the whole path of 19 px, against 64 frames", s.draw(world({l}, light), W, H, true), mean_of(s, l, light, W, H, 1, 64));
  std::printf("%d off\n", bad);
  return bad != 0;
}

/// A hard dark edge, slightly tilted, on white, that pans by a tenth of a pixel a frame: how far its cover is from the
/// reference's in the pixels beside it, frame by frame. Kept, and drawn for each frame.
int edge(int H, double tilt, const std::string& dir) {
  Stage s;
  const int W = (H * 16 / 9 + 1) / 2 * 2, frames = 40;
  const double px = 8. / H;
  const Vec4 ink{.05f, .06f, .1f, 1};
  const auto piece = scene::make_picture_content({polygon({{-4, -3}, {4, -3}, {4, float(1 + 4 * tilt)}, {-4, float(1 - 4 * tilt)}}, ink)});
  const double dark = double(decoded(ink[1]));
  for (const bool kept : {true, false}) {
    std::vector<double> mean, moved, most;
    for (int f = 0; f < frames; ++f) {
      const Affine2d m{1, 0, 0, 1, 0, -.1 * f * px};
      const Frame d = world({kept ? standing(piece, {m}) : changing(piece, {m})}, {1, 1, 1});
      const Picture got = s.draw(d, W, H);
      const auto sum = render::coverage2d::draw_world(*d, W, H, s.resources);
      double off = 0, whole = 0, worst = 0;
      int n = 0, columns = 0;
      for (int x = W / 2 - W / 5; x < W / 2 + W / 5; ++x, ++columns)
        for (int y = 0; y < H * 2 / 3; ++y) {
          const double at = H / 2. - ((1 + tilt * (x + .5 - W / 2.) * px) / px - .1 * f) - (y + .5);
          if (std::fabs(at) > 3) continue;
          const double e = (sum.at(x, y)[1] - double(got(x, y)[1])) / (1 - dark);
          off += std::fabs(e), whole += e, worst = std::max(worst, std::fabs(e)), n += std::fabs(at) < 1;
        }
      mean.push_back(off / n), moved.push_back(whole / columns), most.push_back(worst);
      if (!dir.empty()) {
        std::filesystem::create_directories(dir);
        char file[48];
        std::snprintf(file, sizeof file, "/%s-%03d.ppm", kept ? "kept" : "drawn", f);
        write(got, dir + file);
      }
    }
    const auto [a, b] = std::ranges::minmax(mean);
    const auto [c, e] = std::ranges::minmax(moved);
    double all = 0;
    for (const double v : mean) all += v / frames;
    std::printf("%s, tilt %.3f: the cover's error in a pixel at the edge %.4f, from %.4f to %.4f over the frames, at most %.3f; the edge stands off by %.4f to %.4f px; frame 0: %.4f\n",
                kept ? "kept " : "drawn", tilt, all, a, b, *std::ranges::max_element(most), c, e, mean[0]);
  }
  return 0;
}

int show(const std::string& name, int H, int frames, const std::string& dir) {
  Stage s;
  std::filesystem::create_directories(dir);
  const int W = (H * 16 / 9 + 1) / 2 * 2;
  const auto scene = scene_named(name, s, 8.f / float(H));
  for (int f = 0; f < frames; ++f) {
    char file[32];
    std::snprintf(file, sizeof file, "/%s-%03d.ppm", name.c_str(), f);
    write(s.draw(scene(f), W, H), dir + file);
  }
  return 0;
}

int times(int laps, int H, const std::string& name) {
  Stage s;
  const int W = (H * 16 / 9 + 1) / 2 * 2;
  const auto scene = scene_named(name, s, 8.f / float(H));
  const auto world = frame_world(*scene(10), W, H, s.resources, s.store->cells());
  std::uint64_t cells = 0;
  for (const auto& c : world->copies) cells += std::uint64_t(c.across()) * c.down();
  std::printf("{\"scene\": \"%s\", \"height\": %d, \"layers\": %u, \"screens\": %.1f, \"parts\": %zu, \"copies\": %zu, \"copies' cells, M\": %.2f", name.c_str(), H, world->layers,
              world->screens, world->read.size(), world->copies.size(), double(cells) / 1e6);
  // With the pictures and copies that an earlier frame made; then making the copies too, of which the device's queries
  // may time some only.
  for (const bool keep : {true, false}) {
    s.keep_copies = keep;
    if (!keep) s.forget();
    s.draw(scene(10), W, H);
    std::map<std::string, double> best;  // by pass, of all nodes of a kind
    std::size_t timed = 0;
    for (int lap = 0; lap < laps; ++lap) {
      s.draw(scene(10), W, H, false, true);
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

}  // namespace

int main(int argc, char** argv) try {
  const std::string what = argc > 1 ? argv[1] : "";
  if (what == "check") return check(argc > 2 ? std::stoi(argv[2]) : 270, argc > 3 ? argv[3] : "");
  if (what == "show" && argc == 6) return show(argv[2], std::stoi(argv[3]), std::stoi(argv[4]), argv[5]);
  if (what == "edge" && argc >= 4) return edge(std::stoi(argv[2]), std::stod(argv[3]), argc > 4 ? argv[4] : "");
  if (what == "times" && argc == 5) return times(std::stoi(argv[2]), std::stoi(argv[3]), argv[4]);
  std::fprintf(stderr, "usage: check [HEIGHT [ONLY]] | show SCENE HEIGHT FRAMES DIR | edge HEIGHT TILT [DIR] | times LAPS HEIGHT SCENE\n");
  return 2;
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
