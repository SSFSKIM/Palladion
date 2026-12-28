// The finish against the tables of C4's page (docs/doperpowers/specs/2026-12-26-c4-finish.md), and what a drawn frame gives to it
// against sums by hand.
#include <random>
#include <gtest/gtest.h>

#include "finish.h"
#include "frame.h"
#include "sample.h"
#include "world.h"

namespace palladion::reference::scene {
namespace {

constexpr int kThreads = 8;
constexpr double kPq = 1000.0 / 203;
Finish film() {
  Finish f;
  f.bloom = 0.14, f.bloom_from = 0.6, f.contrast = 1.175, f.contrast_around = 0.214, f.saturation = 1.075, f.corners = 0.4;
  return f;
}
void near(const Vec& got, const Vec& want, double off, const std::string& what) {
  EXPECT_LT(largest(got - want), off) << what << ": " << got.x << ", " << got.y << ", " << got.z << " for " << want.x << ", " << want.y << ", " << want.z;
}
/// A black frame before its finish, to be given light.
Unfinished black(int width, int height, const Finish& f) {
  Unfinished u{.width = width, .height = height, .cells = cells_for(height)};
  const std::size_t n = std::size_t(width) * std::size_t(height), parts = std::size_t(u.cells) * std::size_t(u.cells);
  u.value.assign(n * 3, 0), u.value_error = u.value;
  if (f.bloom > 0) u.taken = u.taken_error = u.bloom_error = u.bloom_off = u.value, u.bloom.assign(n * parts * 3, 0);
  if (f.halation > 0) u.halation.assign(n * parts, 0), u.halation_error.assign(n, 0), u.halation_off = u.halation_error;
  if (f.glare > 0) u.glare.assign(n * parts * 3, 0), u.glare_error = u.glare_off = u.value;
  return u;
}

/// A look's screens, as whoever finishes a frame has them.
Screens screens(const char* name, const Output& output = {}) {
  const Look look(name, "", Primaries::Rec2020), own = look.with(output.peak, 1, output.rec2020), bright = look.with(100, 1);
  const auto grey = [](Look of) { return [of = std::move(of)](double l) { return largest(of({l, l, l})); }; };
  return {Shoulder(grey(own), grey(bright), output.peak), [bright](const Vec& light) { return bright(to_rec2020(light)); }};
}

}  // namespace

TEST(ExactFinish, WhatAPlaceComesTo) {
  // The page's table: under film's bloom and look.
  struct Row {
    Vec light, comes, shows, after, on_pq, after_on_pq;
  };
  const Look look("film-2", "", Primaries::Rec2020);
  const Output pq = Output::pq(true);
  const Screens ordinary = screens("film-2"), bright = screens("film-2", pq);
  for (const Row& r : std::initializer_list<Row>{
           {{0, 0, 0}, {0.1, 0.05, 0.02}, {0.000000, 0.000000, 0.000000}, {0.100000, 0.050000, 0.020000}, {0.000000, 0.000000, 0.000000}, {0.100000, 0.050000, 0.020000}},
           {{0, 0, 0}, {2, 1, 0.3}, {0.000000, 0.000000, 0.000000}, {0.806144, 0.403072, 0.120922}, {0.000000, 0.000000, 0.000000}, {1.589811, 0.794906, 0.238472}},
           {{0.2, 0.2, 0.2}, {0.1, 0.05, 0.02}, {0.234392, 0.234392, 0.234392}, {0.321339, 0.273348, 0.244553}, {0.234746, 0.234746, 0.234746}, {0.333137, 0.283383, 0.253531}},
           {{2, 2, 2}, {0, 0, 0}, {0.759381, 0.759381, 0.759381}, {0.755145, 0.755145, 0.755145}, {1.357215, 1.357215, 1.357215}, {1.338508, 1.338508, 1.338508}},
           {{2, 2, 2}, {0.028884, 0.028884, 0.028884}, {0.759381, 0.759381, 0.759381}, {0.759381, 0.759381, 0.759381}, {1.357215, 1.357215, 1.357215}, {1.357214, 1.357214, 1.357214}},
           {{2, 2, 2}, {1, 0.7, 0.4}, {0.759381, 0.759381, 0.759381}, {0.854537, 0.758361, 0.662185}, {1.357215, 1.357215, 1.357215}, {1.899530, 1.685743, 1.471956}},
           {{16, 16, 16}, {0.5, 0.5, 0.5}, {0.953325, 0.953325, 0.953325}, {0.953325, 0.953325, 0.953325}, {3.466302, 3.466302, 3.466302}, {3.430797, 3.430797, 3.430797}},
           {{0.6, 0.25, 0.1}, {0.3, 0.2, 0.1}, {0.675649, 0.242470, 0.114344}, {0.734562, 0.309740, 0.148906}, {0.839565, 0.235902, 0.106199}, {1.069812, 0.402875, 0.190175}},
           {{0.05, 0.3, 0.16}, {0.05, 0.05, 0.05}, {0.000000, 0.369201, 0.174871}, {0.044738, 0.402316, 0.214103}, {-0.052332, 0.374892, 0.174740}, {-0.002736, 0.422523, 0.223292}},
           {{30, 10, 2}, {1, 0.4, 0.1}, {0.959428, 0.919156, 0.851692}, {0.959428, 0.919156, 0.851692}, {4.909104, 3.092971, 2.127441}, {4.906123, 3.091092, 2.126149}},
       }) {
    const std::string what = std::to_string(r.light.x) + " under " + std::to_string(r.comes.x);
    const Vec y = look.with(100, 1)(r.light), x = look(r.light), wide = look.with(pq.peak, 1, true)(r.light);
    near(x, r.shows, 2e-6, what), near(wide, r.on_pq, 2e-6, what + " on PQ");
    near(placed(ordinary.shoulder, film(), x, y, 0, r.comes), r.after, 3e-6, what + ", after"), near(placed(bright.shoulder, film(), wide, y, 0, r.comes), r.after_on_pq, 3e-6, what + ", after on PQ");
  }
  // From one screen to the other and back; and past what a lamp can show.
  for (const char* name : {"film-2", "vivid", "soft"})
    for (const Output& o : {Output{}, pq}) {
      const Screens s = screens(name, o);
      for (const double v : {-0.1, 0.0, 0.1, 0.3, 0.7, 0.9}) EXPECT_NEAR(s.shoulder.down(s.shoulder.up(v)), v, 1e-6) << name;
      EXPECT_GE(s.shoulder.up(200), 200);
    }
  EXPECT_NEAR(screens("vivid").shoulder.up(1), 100, 1e-9);
}

TEST(ExactFinish, PaperIsNoLamp) {
  EXPECT_EQ(drawn_part(0, 0, 0.3), 0);
  EXPECT_EQ(drawn_part(0, 0, 0), 0);
  EXPECT_NEAR(drawn_part(0, 0.7, 0), 1, 1e-12);
  EXPECT_NEAR(drawn_part(1, 0, 5), 1, 1e-12);
  EXPECT_NEAR(drawn_part(0.5, 0.2, 0.6), 0.5 + 0.5 / 4, 1e-12);
  // What is drawn gives from white on what lies above that; what is lit from the lower level, and slowly.
  const Vec h{3, 1.5, -0.3};
  near(gives_bloom(h, 0.6, 1), h * (2 / 3.0), 1e-12, "drawn");
  near(gives_bloom({0.9, 0.9, 0.9}, 0.6, 1), {}, 1e-12, "white paper");
  near(gives_bloom(h, 0.6, 0), h * (2.4 * 2.4 / 6.4 / 3), 1e-12, "lit");
  near(gives_bloom(h, 1.2, 0.5), h * (1.8 / 3 * 3.8 / 5.8), 1e-12, "half of either, from a level above white");
  near(gives_bloom(h, 0, 0.5), h * (2.5 / 3 * 4.5 / 6.5), 1e-12, "and from 0");
}

TEST(ExactFinish, ManyPlacesInAPixel) {
  // Each pixel's places have colours of their own, far more than are kept: what it comes to is off from the mean over all of them by
  // what it states.
  const Look look("film-2", "", Primaries::Rec2020);
  Finish f = film();
  f.corners = 0, f.contrast = 1, f.saturation = 1;
  constexpr int side = 16, many = 2000;
  for (const bool pq : {false, true}) {
    const Output output = pq ? Output::pq(true) : Output{};
    const Screens s = screens("film-2", output);
    const Look own = look.with(output.peak, 1, pq), bright = look.with(100, 1);
    Unfinished u = black(side, side, f);
    for (float& v : u.bloom) v = 0.5f / float(u.cells * u.cells);
    std::vector<std::vector<std::pair<Vec, Vec>>> places(side * side);
    u.seen_count.clear(), u.seen_from.clear();
    for (std::size_t p = 0; p < places.size(); ++p) {
      Places batches[2];
      Vec mean;
      for (std::uint32_t i = 0; i < many; ++i) {
        const Point at(p + 77, i);
        const Pair a = at.pair(0), b = at.pair(1);
        const Vec light = Vec{a.a, a.b, b.a} * (3 * b.b);
        const auto& [x, y] = places[p].emplace_back(own(light), bright(light));
        batches[i % 2].add({x, y, 0}), mean += x / many;
      }
      batches[0].add(batches[1]);
      const std::size_t before = u.seen.size();
      batches[0].write(u.seen);
      EXPECT_GT(u.seen.size(), before);
      EXPECT_LE(u.seen.size() - before, Places::kDrawn * Places::kNumbers);
      u.seen_count.push_back(float((u.seen.size() - before) / Places::kNumbers)), u.seen_from.push_back(float(many));
      for (int k = 0; k < 3; ++k) u.value[p * 3 + std::size_t(k)] = float(mean[k]);
    }
    const Added comes = added(u, f, kThreads, s.bright);
    const Finished out = finished(u, f, kThreads, &s, output);
    double squares = 0, stated = 0, most = 0;
    for (std::size_t p = 0; p < places.size(); ++p) {
      Vec mean;
      for (const auto& [x, y] : places[p]) mean += placed(s.shoulder, f, x, y, 0, comes.light[p]) / many;
      const Vec light = bent(pq ? to_rec2020(mean) : mean, output.peak);
      for (std::size_t k = 0; k < 3; ++k) {
        const double off = 255 * (double(out.value[p * 3 + k]) - encode(std::clamp(light[int(k)], 0.0, output.peak))), error = double(out.error[p * 3 + k]);
        squares += off * off, stated += error * error, most = std::max(most, std::fabs(off) / (error + 0.01));
        EXPECT_LT(std::fabs(off), 5 * error + 0.05) << pq << ": " << light.x << ", " << light.y << ", " << light.z << ", " << k << ", stated " << error;
      }
    }
    EXPECT_LT(squares, 1.5 * stated) << pq << ": off by " << std::sqrt(squares / (3 * side * side)) << " codes, stated " << std::sqrt(stated / (3 * side * side));
    EXPECT_GT(squares, 0.02 * stated) << pq;  // and it is no loose bound
    EXPECT_LT(stated / (3 * side * side), 1) << pq;
    EXPECT_LT(most, 5) << pq;
  }
}

TEST(ExactFinish, ACaptionOnPq) {
  // Over sRGB's primaries, over what the screen shows: under a black one that covers half a lamp at the peak keeps 0.995 of white.
  const Output pq = Output::pq(true);
  const auto over = [&](const Vec& below, const Fixed& caption) {
    const Vec c = to_rec2020(below);
    Finished f{.value = {float(encode(c.x)), float(encode(c.y)), float(encode(c.z))}, .error = {0, 0, 0}};
    lay_fixed(f, 0, std::span(&caption, 1), 0, pq);
    return from_rec2020(decode(Vec{f.value[0], f.value[1], f.value[2]}));
  };
  near(over(Vec{1, 1, 1} * pq.peak, {{}, 0.5}), Vec{0.994917, 0.994917, 0.994917}, 1e-3, "half a black");
  near(over({3, 2, 0.5}, {{1, 0.5, 0.25}, 1}), {1, decode(0.5), decode(0.25)}, 1e-5, "a caption's own colour");
  near(over({3, 0.5, 0.5}, {{1, 1, 1}, 0}), {3, 1, 1}, 1e-5, "light that is added");
  near(over({3, 2, 0.5}, {{}, 0}), {3, 2, 0.5}, 1e-5, "none");
}

TEST(ExactFinish, AWallKeepsItsLight) {
  // A frame filled by an even wall in twice the key light, and the same with a lamp before a part of it.
  const auto sheet = [](const Vec& middle, double half, double light) {
    auto s = std::make_shared<Shape>();
    s->points = {{-half, -half, 0}, {half, -half, 0}, {half, half, 0}, {-half, half, 0}}, s->triangles = {{0, 1, 2}, {0, 2, 3}};
    Body b{.name = "sheet", .shape = s, .double_sided = true};
    b.place.at = middle, b.color = {}, b.metalness = 0, b.emission = {light, light, light};
    return b;
  };
  World w;
  w.surfaces = Surfaces::Matte, w.primaries = Primaries::Rec2020, w.bodies = {sheet({}, 9, 2)};
  w.camera.place.at = {0, 0, 10}, w.camera.perspective = false, w.camera.height = 8, w.camera.pixel = 1.0 / 8, w.camera.far = 100, w.camera.ev100 = std::log2(1 / 1.2);
  Finish f = film();
  f.corners = 0, f.contrast = 1, f.saturation = 1;
  const Look look("film-2", "", Primaries::Rec2020);
  Ask ask{.width = 8, .height = 8, .tolerance = 0.25, .threads = kThreads};
  ask.glows = std::make_shared<const Glows>(Glows{f, look, look.with(100, 1), Look("none", "", Primaries::Rec2020)});
  const Screens s = screens("film-2");
  const Picture even = draw(Stage(w), look, ask);
  for (const float v : finished(*even.unfinished, f, kThreads, &s).value) ASSERT_NEAR(double(v), encode(0.759381), 1e-4);
  // The lamp covers a half of one column. What a pixel comes to is the mean of what its two kinds of places do.
  w.bodies.push_back(sheet({4.5, 0, 1}, 4, 16));
  const Picture lit = draw(Stage(w), look, ask);
  const Unfinished& u = *lit.unfinished;
  const Added comes = added(u, f, kThreads, s.bright);
  const Finished out = finished(u, f, kThreads, &s);
  const auto after = [&](double light, std::size_t p) { return placed(s.shoulder, f, look({light, light, light}), look.with(100, 1)({light, light, light}), 0, comes.light[p]); };
  for (std::size_t p = 32; p < 40; ++p) {
    const double lamp = p < 36 ? 0 : p == 36 ? 0.5 : 1;
    const Vec want = after(2, p) * (1 - lamp) + after(16, p) * lamp;
    EXPECT_NEAR(double(out.value[p * 3]), encode(std::min(1.0, want.x)), 1.5e-3) << p;
    EXPECT_LT(std::fabs(double(out.value[p * 3]) - encode(std::min(1.0, want.x))) * 255, 5 * double(out.error[p * 3]) + 0.02) << p;
  }
  EXPECT_LE(double(out.value[35 * 3]), encode(0.953325) + 3 * double(out.error[35 * 3]) / 255 + 1e-5);  // beside the lamp too it is no brighter than the look's own white
}

TEST(ExactFinish, TheLookForABrighterScreen) {
  const Look film("film-2", "");
  struct Row {
    Vec light, shows;
    double peak;
  };
  for (const auto& [light, shows, peak] : {
           Row{{0.18, 0.18, 0.18}, {0.214848, 0.214848, 0.214848}, 100}, Row{{0.5, 0.5, 0.5}, {0.507495, 0.507495, 0.507495}, 100}, Row{{1, 1, 1}, {0.907436, 0.907436, 0.907436}, 100},
           Row{{4, 4, 4}, {2.866883, 2.866883, 2.866883}, 100}, Row{{16, 16, 16}, {8.686505, 8.686505, 8.686505}, 100}, Row{{1, 1, 1}, {0.843203, 0.843203, 0.843203}, kPq},
           Row{{0.98, 0.04, 0.02}, {1.013807, 0.055247, 0.029644}, kPq}, Row{{40, 12, 2.5}, {4.595006, 3.252298, 2.208499}, kPq}, Row{{0.08, 0.24, 8}, {0.727564, 1.050825, 3.889132}, kPq},
           Row{{0.98, 0.04, 0.02}, {0.827294, 0.055355, 0.028665}, 1}})
    near(film.with(peak, 1)(light), shows, 2e-5, "film-2 at " + std::to_string(peak));
  near(film.with(1, 4)({0.25, 0.25, 0.25}), Vec{0.607044, 0.607044, 0.607044} / 4, 1e-6, "with an exposure");
  EXPECT_THROW((void)Look("film", PALLADION_AGX_OCIO).with(100, 1), std::runtime_error);
}

TEST(ExactFinish, CornersGradeAndBend) {
  for (const auto& [i, j, left] : {std::array{0.0, 0.0, 1.0}, {0.5, 0.3, 1.0}, {0.7, 0.5, 0.936773}, {1.0, 0.0, 0.847968}, {0.8, 0.8, 0.740800}, {1.0, 0.5, 0.752032}, {1.0, 1.0, 0.6}}) EXPECT_NEAR(corner(i, j, 0.4), left, 1e-6);
  Finish softer, tints;
  softer.contrast = 0.8, tints.darks = {-0.02, 0, 0.03}, tints.lights = {0.04, 0.01, -0.05};
  struct Row {
    Vec light, ordinary, pq, soft, tinted;
  };
  for (const Row& r : {Row{{0.001, 0.001, 0.001}, {0.000471, 0.000471, 0.000471}, {0.000504, 0.000504, 0.000504}, {0.002825, 0.002825, 0.002825}, {-0.000488, 0.001, 0.003235}},
                       Row{{0.18, 0.18, 0.18}, {0.174429, 0.174429, 0.174429}, {0.174580, 0.174580, 0.174580}, {0.18, 0.18, 0.18}, {0.184541, 0.181786, 0.175059}},
                       Row{{1, 1, 1}, {1, 1, 1}, {1.231772, 1.231772, 1.231772}, {0.709667, 0.709667, 0.709667}, {1.093422, 1.022900, 0.890005}},
                       Row{{0.8, 0.1, 0.05}, {0.904424, 0.074105, 0.021722}, {1.020012, 0.073464, 0.021237}, {0.752033, 0.094004, 0.047002}, {0.810691, 0.101263, 0.047702}},
                       Row{{1.5, 0.3, -0.05}, {1.571882, 0.299512, -0.094368}, {1.968528, 0.294934, -0.100415}, {1.208691, 0.241738, -0.040290}, {1.547268, 0.304836, -0.058343}},
                       Row{{6, 2, 0.5}, {6.244060, 1.944060, 0.387557}, {6.218296, 2.432431, 0.383646}, {3.480079, 1.160026, 0.290007}, {6.262049, 2.034254, 0.427418}}}) {
    near(graded(film(), r.light), r.ordinary, 1.5e-6, "film"), near(graded(film(), r.light, kPq), r.pq, 1.5e-6, "film on PQ");
    near(graded(softer, r.light), r.soft, 1.5e-6, "less contrast"), near(graded(tints, r.light), r.tinted, 1.5e-6, "tints");
  }
  struct Kept {
    Vec light, none, third, pq;
  };
  Finish none = film(), third = film();
  none.contrast_color = 0, third.contrast_color = 0.35;
  for (const Kept& k : {Kept{{0.5, 0.5, 0.5}, {0.552090, 0.552090, 0.552090}, {0.552090, 0.552090, 0.552090}, {0.572418, 0.572418, 0.572418}},
                        Kept{{0.8, 0.1, 0.05}, {0.807965, 0.099983, 0.049413}, {0.840680, 0.091209, 0.039995}, {0.886783, 0.109737, 0.054233}},
                        Kept{{0.02, 0.1, 0.6}, {0.018608, 0.094159, 0.566359}, {0.014106, 0.090813, 0.612760}, {0.019249, 0.097405, 0.585881}},
                        Kept{{0.9, 0.6, 0.045}, {0.942092, 0.653181, 0.118694}, {0.947658, 0.656024, 0.074143}, {1.068147, 0.711174, 0.050773}},
                        Kept{{0.9, -0.1, 0.2}, {0.935955, -0.103995, 0.207990}, {0.958099, -0.108981, 0.206030}, {1.085228, -0.120581, 0.241162}},
                        Kept{{6, 2, 0.5}, {6.020597, 1.999926, 0.492174}, {6.099232, 1.980349, 0.454554}, {6.039522, 2.417387, 1.059087}}}) {
    near(graded(none, k.light), k.none, 1.5e-6, "colours stay"), near(graded(third, k.light), k.third, 1.5e-6, "a third of it"), near(graded(none, k.light, kPq), k.pq, 1.5e-6, "colours stay, on PQ");
  }
  for (int i = 0; i <= 4096; ++i) {  // a grey stays that grey, though its brightness is a sum that rounds
    const double g = i / 4096.;
    const Vec all = graded(film(), {g, g, g});
    near(graded(none, {g, g, g}), all, 1e-12, "a grey"), near(graded(third, {g, g, g}), all, 1e-12, "a grey, a third of it");
  }
  struct Bent {
    Vec light, ordinary, pq;
  };
  for (const Bent& b : {Bent{{0.9, 0.5, 0.1}, {0.9, 0.5, 0.1}, {0.9, 0.5, 0.1}}, Bent{{1.5, 1.5, 1.5}, {1, 1, 1}, {1.509932, 1.509932, 1.509932}}, Bent{{20, 20, 20}, {1, 1, 1}, {4.924468, 4.924468, 4.924468}},
                        Bent{{1.2, 0.4, 0.1}, {1, 0.393606, 0.124899}, {1.2, 0.4, 0.1}}, Bent{{3, 1, 0.2}, {1, 0.915015, 0.335881}, {3.022544, 1.027667, 0.227888}},
                        Bent{{0.2, 0.4, 6}, {0.399539, 0.581198, 1}, {0.420053, 0.555705, 4.975352}}, Bent{{1.4, -0.1, 0.1}, {1, 0.064963, 0.148377}, {1.4, -0.1, 0.1}}}) {
    near(bent(b.light), b.ordinary, 1.5e-6, "bent"), near(from_rec2020(bent(to_rec2020(b.light), kPq)), b.pq, 3e-5, "bent on PQ");
  }
}

TEST(ExactFinish, GlowAndVeilOfASquare) {
  // The page's frame at 1100 lines: an even square of 11 pixels in its middle, and what it adds along the row to its right.
  Finish f;
  f.bloom = 0.28, f.halation = 0.15;
  constexpr int w = 1761, h = 1100, x0 = 880, y0 = 550;
  Unfinished u = black(w, h, f);
  ASSERT_EQ(u.cells, 1);
  const auto square = [&](auto&& give) {
    for (int y = y0 - 5; y <= y0 + 5; ++y)
      for (int x = x0 - 5; x <= x0 + 5; ++x) give(std::size_t(y) * w + std::size_t(x));
  };
  const auto put = [](std::vector<float>& to, std::size_t at, const Vec& v) { to[at * 3] = float(v.x), to[at * 3 + 1] = float(v.y), to[at * 3 + 2] = float(v.z); };
  const Vec lamp{12, 8, 3};
  square([&](std::size_t at) { put(u.bloom, at, gives_bloom(lamp, 1)), u.halation[at] = float(gives_halation(lamp, 1)); });
  const Added glow = added(u, f, kThreads);
  for (const auto& [distance, light] : {std::pair{0.0, Vec{1.062384, 0.536715, 0.184946}}, {0.01, {0.314451, 0.140354, 0.046041}}, {0.02, {0.045348, 0.021599, 0.007278}}, {0.05, {0.004086, 0.002439, 0.000888}},
                                        {0.1, {0.000896, 0.000598, 0.000224}}, {0.2, {0.000129, 0.000086, 0.000032}}})
    near(glow.light[std::size_t(y0) * w + std::size_t(x0 + std::lround(distance * h))], light, 0.006 * light.x + 1e-6, "glow at " + std::to_string(distance));
  Finish glare;
  glare.glare = 1;
  Unfinished v = black(w, h, glare);
  square([&](std::size_t at) { put(v.glare, at, gives_glare({400, 300, 100}, {400, 300, 100})); });
  const Added veil = added(v, glare, kThreads);
  for (const auto& [degrees, light] : {std::pair{0.0, Vec{0.901462, 0.676096, 0.225365}}, {0.5, {0.207596, 0.155697, 0.051899}}, {1.0, {0.060520, 0.045390, 0.015130}}, {2.0, {0.015747, 0.011810, 0.003937}}, {5.0, {0.002548, 0.001911, 0.000637}}, {10.0, {0.000638, 0.000479, 0.000160}}})
    near(veil.light[std::size_t(y0) * w + std::size_t(x0 + std::lround(std::tan(degrees * kPi / 180) / 0.4 * h))], light, 0.01 * light.x + 1e-6, "veil at " + std::to_string(degrees));
}

TEST(ExactFinish, WhatIsEvenStaysEvenAndErrorsSpread) {
  Finish f = film();
  f.corners = 0, f.contrast = 1, f.saturation = 1;
  constexpr int w = 60, h = 40;
  Unfinished u = black(w, h, f);
  const std::size_t parts = std::size_t(u.cells) * std::size_t(u.cells);
  EXPECT_EQ(u.cells, 27);
  for (float& v : u.value) v = 0.9f;
  for (float& v : u.taken) v = 0.3f;
  for (float& v : u.bloom) v = 0.3f / float(parts);
  Finished even = finished(u, f, kThreads);
  for (const float v : even.value) ASSERT_NEAR(double(v), encode(0.9), 1e-6);
  // What is off at one pixel by itself comes to its neighbours by the shares that its light does.
  u.bloom_error[(20 * w + 30) * 3] = 1;
  even = finished(u, f, kThreads);
  Unfinished one = black(w, h, f);
  for (std::size_t k = 0; k < parts; ++k) one.bloom[((20 * w + 30) * parts + k) * 3] = 1 / float(parts);
  const Added light = added(one, f, kThreads);
  for (const std::size_t p : {std::size_t(20 * w + 30), std::size_t(20 * w + 31), std::size_t(24 * w + 33), std::size_t(2 * w + 5)}) {
    const double slope = (code(0.9 + 1e-5) - code(0.9 - 1e-5)) / 2e-5;
    EXPECT_NEAR(double(even.error[p * 3]), slope * light.light[p].x, 0.03 * slope * light.light[p].x + 1e-6) << p;
  }
  // What is off alike everywhere is as much off after it is spread.
  u.bloom_error = u.value_error, u.bloom_off.assign(u.value.size(), 0.1f);
  for (const Vec& v : added(u, f, kThreads).error) ASSERT_NEAR(v.x, f.bloom * 0.1, 1e-6);
  // As text and back.
  f.lights = {0.1, -1.0 / 3, 1e-7}, f.exposure = std::exp2(-1.3);
  EXPECT_EQ(read_finish(written_out(f)), f);
  EXPECT_THROW((void)read_finish("finish-0"), std::runtime_error);
}

TEST(ExactFinish, AVeilOverWidePixels) {
  // Through a wide lens a pixel of 270 lines is wider than the veil's middle: it gets what its sixteen get of 1080 lines.
  Finish glare;
  glare.glare = 1;
  Unfinished wide = black(40, 270, glare), narrow = black(160, 1080, glare);
  wide.half_tan = narrow.half_tan = 1;
  const std::size_t parts = std::size_t(wide.cells) * std::size_t(wide.cells);
  ASSERT_EQ(parts, 16u);
  ASSERT_EQ(narrow.cells, 1);
  constexpr std::size_t at = 135 * 40 + 20;
  for (std::size_t k = 0; k < parts; ++k) wide.glare[(at * parts + k) * 3] = 100;
  for (std::size_t y = 540; y < 544; ++y)
    for (std::size_t x = 80; x < 84; ++x) narrow.glare[(y * 160 + x) * 3] = 1600;
  const Added a = added(wide, glare, kThreads), b = added(narrow, glare, kThreads);
  for (const std::size_t over : {0u, 1u, 3u, 9u, 15u}) {
    double mean = 0;
    for (std::size_t y = 540; y < 544; ++y)
      for (std::size_t x = 0; x < 4; ++x) mean += b.light[y * 160 + 80 + over * 4 + x].x / 16;
    EXPECT_NEAR(a.light[at + over].x, mean, 0.006 * mean) << over;
  }
}

TEST(ExactFinish, ACaptionThatComesWithinTheShutter) {
  // Black but for one instant in 64: what is left open is little light, and its codes are off by far more than a 64th of what is below.
  Finished f{.value = {0.5f, 0.5f, 0.5f}, .error = {1, 1, 1}};
  std::vector<Fixed> instants(64, Fixed{{}, 1});
  instants[7] = Fixed{};
  lay_fixed(f, 0, instants, 0.25);
  EXPECT_NEAR(double(f.value[0]), encode(decode(0.5) / 64), 1e-6);
  EXPECT_NEAR(double(f.error[0]), 0.25 + 255 * (encode(decode(0.5 + 1.0 / 255) / 64) - encode(decode(0.5) / 64)), 1e-3);
}

TEST(ExactFinish, EffectsOfAnAuthorsOwn) {
  constexpr int w = 64, h = 36;
  constexpr std::size_t n = std::size_t(w) * h;
  Unfinished u;
  u.width = w, u.height = h, u.cells = cells_for(h);
  std::mt19937 random(5);
  std::uniform_real_distribution<float> any(0.05f, 0.9f);
  for (std::size_t i = 0; i < n * 3; ++i) u.value.push_back(any(random)), u.value_error.push_back(0.002f * any(random));
  // One that changes nothing leaves the picture as it was, and what it is off by about so.
  const Finish finish{.exposure = 1, .corners = 0.4, .contrast = 1.2, .saturation = 1.1};
  const Finished plain = finished(u, finish, 2), same = finished(u, finish, 2, nullptr, {}, [](const std::vector<float>& light) { return light; });
  std::size_t more = 0;
  for (std::size_t i = 0; i < n * 3; ++i) {
    ASSERT_NEAR(plain.value[i], same.value[i], 2e-6);
    ASSERT_GE(same.error[i], 0.99 * plain.error[i]);
    more += same.error[i] > 2.5 * plain.error[i] + 1e-3;  // of channels that are off alike, and not each by itself
  }
  EXPECT_LE(more, n * 3 / 100);  // where a trial goes past an end of the screen by more than the error alone
  // What two channels that are off by as much would hide shows, since they are off by different shares too.
  Unfinished grey = u;
  std::ranges::fill(grey.value, 0.5f), std::ranges::fill(grey.value_error, 1.f / 256);
  const Finished apart = finished(grey, {}, 2, nullptr, {}, [](std::vector<float> light) {
    for (std::size_t p = 0; p < n; ++p) light[p * 3] = light[p * 3 + 1] = light[p * 3 + 2] = std::fabs(std::fabs(light[p * 3] - .5f) - std::fabs(light[p * 3 + 1] - .5f));
    return light;
  });
  for (std::size_t i = 0; i < n * 3; ++i) ASSERT_GT(apart.error[i], 1) << i;
  // It is given light that nothing holds, before the bend: twice as bright, and brighter than white is bent.
  const Finished twice = finished(u, {}, 2, nullptr, {}, [](std::vector<float> light) {
    for (float& v : light) v *= 2;
    return light;
  });
  for (std::size_t p = 0; p < n; ++p) {
    const Vec c = bent(Vec{u.value[p * 3], u.value[p * 3 + 1], u.value[p * 3 + 2]} * 2);
    ASSERT_NEAR(twice.value[p * 3], encode(std::clamp(c.x, 0.0, 1.0)), 1e-5);
  }
  // One that sharpens, and one that takes its colours from elsewhere: what a pixel is off by comes from others. Of pictures that are off by chance as they
  // say, most are within twice what the finished one states.
  const Effects sharpens = [](const std::vector<float>& light) {
    std::vector<float> out(light.size());
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x)
        for (int k = 0; k < 3; ++k) {
          const auto at = [&](int a, int b) { return light[std::size_t(std::clamp(b, 0, h - 1) * w + std::clamp(a, 0, w - 1)) * 3 + std::size_t(k)]; };
          out[std::size_t(y * w + x) * 3 + std::size_t(k)] = 9 * at(x, y) - 2 * (at(x - 1, y) + at(x + 1, y) + at(x, y - 1) + at(x, y + 1));
        }
    return out;
  };
  const Effects moves = [](const std::vector<float>& light) {
    std::vector<float> out(light.size());
    for (std::size_t p = 0; p < n; ++p) std::copy_n(&light[(p * 37 % n) * 3], 3, &out[p * 3]);
    return out;
  };
  for (const Effects& effect : {sharpens, moves}) {
    const Finished stated = finished(u, {}, 2, nullptr, {}, effect);
    std::normal_distribution<float> chance;
    std::size_t over = 0, all = 0;
    double most = 0;
    for (int k = 0; k < 6; ++k) {
      Unfinished other = u;
      for (std::size_t i = 0; i < n * 3; ++i) other.value[i] += chance(random) * u.value_error[i];
      const Finished then = finished(other, {}, 2, nullptr, {}, effect);
      for (std::size_t i = 0; i < n * 3; ++i) {
        const double off = 255 * std::fabs(double(then.value[i]) - stated.value[i]);
        if (stated.error[i] > 1e-3) ++all, over += off > 2 * stated.error[i], most = std::max(most, off / stated.error[i]);
      }
    }
    EXPECT_GT(all, n) << "nothing is stated";
    EXPECT_LT(double(over), 0.05 * double(all)) << most;
  }
}

TEST(ExactFinish, WhatADrawnFrameGives) {
  // A glowing sheet whose edge lies within a pixel, a drawing over it that covers half of some pixels, and a lamp that is somewhere
  // else at each of two moments.
  const auto sheet = [](const Vec& middle, double half_x, double half_y, const Vec& light) {
    auto s = std::make_shared<Shape>();
    s->points = {{-half_x, -half_y, 0}, {half_x, -half_y, 0}, {half_x, half_y, 0}, {-half_x, half_y, 0}};
    s->triangles = {{0, 1, 2}, {0, 2, 3}};
    Body b{.name = "sheet", .shape = s, .double_sided = true};
    b.place.at = middle, b.color = {}, b.metalness = 0, b.emission = light;
    return b;
  };
  const auto world = [&](std::vector<Body> bodies) {
    World w;
    w.surfaces = Surfaces::Matte, w.bodies = std::move(bodies);
    w.camera.place.at = {0, 0, 10}, w.camera.perspective = false, w.camera.height = 8, w.camera.pixel = 1.0 / 8, w.camera.far = 100, w.camera.ev100 = std::log2(1 / 1.2);  // a pixel is a metre, the exposure 1
    return w;
  };
  Finish f;
  f.bloom = 0.28, f.bloom_from = 0.6, f.halation = 0.1, f.glare = 1, f.exposure = 2;
  const Look none("none", "");
  Ask ask{.width = 8, .height = 8, .tolerance = 0.5, .threads = kThreads};
  ask.glows = std::make_shared<const Glows>(Glows{f, none.with(1, 2), none.with(100, 2), none});
  const auto total = [](const std::vector<float>& v, std::size_t each, std::size_t k) {
    double sum = 0;
    for (std::size_t i = k; i < v.size(); i += each) sum += double(v[i]);
    return sum;
  };
  // From -2.3 to 1.6 across and 2 to each side: light 1.5 0.5 0.1, twice that with the exposure.
  const Stage lit(world({sheet({-0.35, 0, 0}, 1.95, 2, {1.5, 0.5, 0.1})}));
  Picture p = draw(lit, ask.glows->own, ask);
  ASSERT_TRUE(p.unfinished);
  const Unfinished& u = *p.unfinished;
  const Vec h{3, 1, 0.2}, g = h * (2.4 / 3 * 2.4 / 6.4);  // all of it lit
  const double area = 3.9 * 4;
  for (std::size_t k = 0; k < 3; ++k) {
    EXPECT_NEAR(total(u.value, 3, k), area * h[int(k)], 0.01 * h[int(k)]) << k;
    EXPECT_NEAR(total(u.taken, 3, k), area * g[int(k)], 0.02 * g[int(k)]) << k;
    EXPECT_NEAR(total(u.bloom, 3, k), area * g[int(k)], 0.02 * g[int(k)]) << k;
    EXPECT_NEAR(total(u.glare, 3, k), area * h[int(k)] * (2.0 / 3), 0.02 * h[int(k)]) << k;
  }
  EXPECT_NEAR(total(u.halation, 1, 0), area * 2, 0.02);
  // Its pixel at the edge: 0.6 of it, on its left.
  const std::size_t at = 4 * 8 + 5, parts = std::size_t(u.cells) * std::size_t(u.cells);
  EXPECT_NEAR(double(u.taken[at * 3]), 0.6 * g.x, 0.02);
  double left = 0;
  for (std::size_t k = 0; k < parts; ++k)
    if (k % std::size_t(u.cells) < std::size_t(0.59 * u.cells)) left += double(u.bloom[(at * parts + k) * 3]);
  EXPECT_NEAR(left, double(std::size_t(0.59 * u.cells)) / u.cells * g.x, 0.03);

  // White paper over the left half of each pixel, and a grey over the right half of a third of its cover.
  struct Paper : Over {
    Paint at(double x, double) const override { return x - std::floor(x) < 0.5 ? Paint{{1, 1, 1}, 1} : Paint{{0.1, 0.1, 0.1}, 0.4}; }
    Paint mean(int, int) const override { return {{0.55, 0.55, 0.55}, 0.7}; }
    double error(int, int) const override { return 0; }
    double alpha(double x, double y) const override { return at(x, y).alpha; }
  } paper;
  ask.over = {&paper};
  p = draw(lit, ask.glows->own, ask);
  // On the light the exposure comes after the two are mixed.
  const Vec over = Vec{decode(0.1 + 0.6 * encode(1.5)), decode(0.1 + 0.6 * encode(0.5)), decode(0.1 + 0.6 * encode(0.1))} * 2, both = (gives_bloom({2, 2, 2}, 1) + gives_bloom(over, 0.6, 0.4)) * 0.5;  // by its cover each is a drawing, which glows from white on
  const std::size_t inside = 4 * 8 + 3;
  for (std::size_t k = 0; k < 3; ++k) EXPECT_NEAR(double(p.unfinished->taken[inside * 3 + k]), both[int(k)], 0.03) << k;
  // A drawing three times white, over a half of each pixel, is so before and after: nothing holds it.
  struct Lamp : Over {
    Paint at(double x, double) const override { return x - std::floor(x) < 0.5 ? Paint{Vec{1, 1, 1} * encode(3), 1, true} : Paint{{}, 0, true}; }
    Paint mean(int, int) const override { return {Vec{1, 1, 1} * (encode(3) / 2), 0.5, true}; }
    double error(int, int) const override { return 0; }
    double alpha(double x, double y) const override { return at(x, y).alpha; }
  } lamps;
  ask.over = {&lamps};
  p = draw(lit, ask.glows->own, ask);
  EXPECT_NEAR(double(p.unfinished->value[inside * 3]), 2 * decode((encode(3) + encode(1.5)) / 2), 0.02);
  EXPECT_NEAR(double(p.unfinished->taken[inside * 3]), (5 + g.x) / 2, 0.03);
  EXPECT_NEAR(double(p.unfinished->value[2]), 2 * decode(encode(3) / 2), 1e-4);  // where nothing is behind it
  ask.over.clear();

  // At each moment the light is four times what it is on average at the two places: what is above the level is not that of the mean.
  std::vector<std::unique_ptr<const Stage>> moments;
  for (const double x : {-1.5, 1.5}) moments.push_back(std::make_unique<const Stage>(world({sheet({x, 0, 0}, 1, 1, {1, 1, 1})})));
  p = draw(moments, ask.glows->own, ask);
  const std::size_t lamp = 4 * 8 + 2;
  EXPECT_NEAR(double(p.unfinished->value[lamp * 3]), 1, 0.01);
  const double given = 1.4 * 1.4 / 5.4;
  EXPECT_NEAR(double(p.unfinished->taken[lamp * 3]), given / 2, 5 * double(p.unfinished->taken_error[lamp * 3]) + 1e-3);
  EXPECT_NEAR(total(p.unfinished->bloom, 3, 0), 4 * given, 0.05);

  // Eight times the light at an eighth of the exposure is the same picture, off by as much: a spark that few points meet.
  std::vector<Picture> same;
  for (const double e : {1.0, 1.0 / 8}) {
    Ask few{.width = 8, .height = 8, .tolerance = 0.5, .threads = kThreads};
    few.glows = std::make_shared<const Glows>(Glows{{.exposure = e, .contrast = 1.2}, none.with(1, e), none.with(100, e), none});
    same.push_back(draw(Stage(world({sheet({-0.4, 0.4, 0}, 0.02, 0.02, Vec{40, 40, 40} / e), sheet({0, 0, -1}, 4, 4, Vec{0.1, 0.1, 0.1} / e)})), few.glows->own, few));
  }
  double most = 0;
  for (std::size_t k = 0; k < same[0].unfinished->value.size(); ++k) {
    const double off = double(same[0].unfinished->value_error[k]);
    most = std::max(most, off);
    ASSERT_NEAR(double(same[1].unfinished->value[k]), double(same[0].unfinished->value[k]), 1e-5) << k;
    ASSERT_NEAR(double(same[1].unfinished->value_error[k]), off, 1e-3 * off + 1e-6) << k;
  }
  EXPECT_GT(most, 1e-4);
}

}  // namespace palladion::reference::scene
