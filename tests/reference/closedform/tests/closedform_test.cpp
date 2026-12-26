// The closed-form runner (C1 K4.b): the resolve against figures derived by hand from FD10, the
// fixtures' inputs against K1's validator, and the judge against renders that are right and
// renders that make the mistakes the fixtures exist to catch.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>

#include "palladion/reference/closedform.h"
#include "palladion/reference/closedform_kit.h"

namespace palladion::reference::closedform {
namespace {

namespace S = palladion::schema;
namespace fs = std::filesystem;

const Fixture& find(const std::string& name) {
  for (const Fixture& f : fixtures())
    if (f.name == name) return f;
  throw std::runtime_error("no fixture " + name);
}

std::map<std::string, Built>& cache() {
  static std::map<std::string, Built> c;
  return c;
}

const Built& built(const std::string& name) {
  auto it = cache().find(name);
  if (it == cache().end()) it = cache().emplace(name, find(name).build()).first;
  return it->second;
}

double code(double linear) { return 255.0 * srgb_encode(std::clamp(linear, 0.0, 1.0)); }

const Rgb& at(const Expectation& e, std::uint32_t x, std::uint32_t y) { return e.linear[size_t(y) * e.width + x]; }

// A render that is exactly the expectation, rounded to codes.
Rendered ideal(const Built& b) {
  Rendered r;
  r.width = b.expect.width;
  r.height = b.expect.height;
  r.rgba8.resize(size_t(r.width) * r.height * 4);
  for (size_t i = 0; i < b.expect.linear.size(); ++i) {
    for (int c = 0; c < 3; ++c) r.rgba8[i * 4 + size_t(c)] = std::uint8_t(std::lround(code(b.expect.linear[i][c])));
    r.rgba8[i * 4 + 3] = 255;
  }
  if (!b.expect.entity.empty()) {
    r.entity = b.expect.entity;
    for (auto& id : *r.entity)
      if (id == kAnyEntity) id = 0;
  }
  return r;
}

Rgb tm_unit(const Rgb& L) { return {reinhard_w4(L[0]), reinhard_w4(L[1]), reinhard_w4(L[2])}; }

// ---- the resolve ------------------------------------------------------------------------

TEST(Resolve, ToneMapAndEncoding) {
  EXPECT_DOUBLE_EQ(reinhard_w4(4.0), 1.0);
  EXPECT_DOUBLE_EQ(reinhard_w4(2.0), 0.75);
  EXPECT_NEAR(0.5 * (reinhard_w4(0.2) + reinhard_w4(3.8)), 0.574, 5e-4);  // S3's "mean of the tone-mapped steps"
  EXPECT_NEAR(code(0.5), 187.5, 0.05);
  EXPECT_NEAR(code(srgb_decode(0.5)), 127.5, 1e-9);
  EXPECT_NEAR(srgb_decode(srgb_encode(0.3)), 0.3, 1e-15);
  EXPECT_NEAR(exposure_scale(kit::Scene::unit_exposure_ev100()), 1.0, 1e-7);
}

TEST(Resolve, IdentitiesOfFD10) {
  // a = 0: the run contributes B itself; a = 1: dec(o_hat), whatever lies under it.
  const Sample lit{{0, 0, 0}, 0, {2, 2, 2}};
  EXPECT_DOUBLE_EQ(resolve({Step{{lit}, {}}}, tm_unit)[0], 0.75);
  Overlay opaque;
  opaque.o_hat = {0.5, 0.5, 0.5};
  opaque.a = 1;
  opaque.b = {1};
  EXPECT_DOUBLE_EQ(resolve({Step{{lit}, opaque}}, tm_unit)[0], srgb_decode(0.5));
  // Steps with an equal overlay state are one run: the tone map sees their mean radiance.
  const Sample dim{{0, 0, 0}, 0, {0.2, 0.2, 0.2}}, bright{{0, 0, 0}, 0, {3.8, 3.8, 3.8}};
  EXPECT_DOUBLE_EQ(resolve({Step{{dim}, {}}, Step{{bright}, {}}}, tm_unit)[0], 0.75);
  // Different states are separate runs, tone-mapped apart and weighted by their steps.
  Overlay faint;
  faint.o_hat = {0.1, 0.1, 0.1};
  faint.a = 0.1;
  faint.b = {0.1};
  const double two_runs = resolve({Step{{dim}, {}}, Step{{bright}, faint}}, tm_unit)[0];
  EXPECT_NEAR(two_runs, 0.5 * reinhard_w4(0.2) + 0.5 * srgb_decode(0.1 + 0.9 * srgb_encode(reinhard_w4(3.8))), 1e-12);
}

// Root I4, "The picture at a place of the pixel", by its own sentences.
TEST(Resolve, WhatIsThereForAPartOfTheShutter) {
  const auto at = [](const Sample& there, const Sample& rest) {  // a fifth of the shutter
    return resolve({Step{{rest}, {}}, Step{{there}, {}}, Step{{rest}, {}}, Step{{rest}, {}}, Step{{rest}, {}}}, tm_unit)[0];
  };
  const Sample lamp{{}, 0, {12, 12, 12}}, wall{{}, 0, {}};
  const auto shown = [](double v) { return Sample{{v, v, v}, 1, {}}; };
  const double before_a_wall = at(lamp, wall);
  EXPECT_NEAR(before_a_wall, reinhard_w4(2.4), 1e-12);
  EXPECT_NEAR(at(lamp, shown(0)), before_a_wall, 1e-12);             // over black, what a black wall gives
  EXPECT_NEAR(at({{}, 0, {}}, shown(1)), 0.8, 1e-12);                // over white, what covers the page for its share
  EXPECT_NEAR(at(lamp, shown(1)), 0.8 + 0.2 * reinhard_w4(12), 1e-12);
  EXPECT_NEAR(at(lamp, shown(3)), 2.4 + 0.2 * reinhard_w4(12), 1e-12);  // a layer brighter than white keeps its share whole
  // Behind a shown card that lets half through its light counts by half; behind a lit pane it is the pane's and its own.
  EXPECT_NEAR(at({{0.1, 0.1, 0.1}, 0.5, {12, 12, 12}}, {{0.1, 0.1, 0.1}, 1, {}}), 0.1 + (1 - 0.1 / 0.9) * 0.5 * reinhard_w4(2.4) + 0.1 / 0.9 * 0.1 * reinhard_w4(12), 1e-12);
  const double L = 0.5 * 0.4 + 0.5 * 12, pane = 0.5 * 0.4;  // at the lamp's instant the sample is covered, at the others half
  const double S = 0.2 * L + 0.8 * pane, o = (0.2 * L + 0.8 * 0.5 * pane) / S;
  EXPECT_NEAR(at({{}, 0, {L, L, L}}, {{}, 0.5, {0.4, 0.4, 0.4}}), o * reinhard_w4(S / o), 1e-12);
  // Opacity stays opacity: a half-opaque surface that holds still.
  const Sample half{{0.2, 0.2, 0.2}, 0.5, {2, 2, 2}};
  EXPECT_NEAR(at(half, half), 0.2 + 0.5 * reinhard_w4(2), 1e-12);
}

TEST(Resolve, APixelIsAMeanOfPictures) {
  const Sample lamp{{}, 0, {24, 24, 24}}, wall{{}, 0, {0.05, 0.05, 0.05}};
  EXPECT_NEAR(resolve({Step{{lamp, wall, wall, wall}, {}}}, tm_unit)[0], 0.25 * reinhard_w4(24) + 0.75 * reinhard_w4(0.05), 1e-12);
}

TEST(Resolve, SwapPixelHoldsForAnySplitOfTheSamples) {
  const Sample white{{0, 0, 0}, 0, {4, 4, 4}}, black{{0, 0, 0}, 1, {0, 0, 0}};
  for (int left = 1; left < 4; ++left) {
    std::vector<Sample> s;
    std::vector<bool> under_a, under_b;
    for (int i = 0; i < 4; ++i) {
      s.push_back(i < left ? white : black);
      under_a.push_back(i < left);
      under_b.push_back(i >= left);
    }
    const Rgb a = resolve({Step{s, kit::solid_overlay({1, 1, 1}, 1, 0.5, under_a)}}, tm_unit);
    const Rgb b = resolve({Step{s, kit::solid_overlay({1, 1, 1}, 1, 0.5, under_b)}}, tm_unit);
    EXPECT_NEAR(code(a[0]), 127.5, 1e-9) << left;
    EXPECT_NEAR(code(b[0]), 255.0, 1e-9) << left;
  }
}

TEST(Kit, CompositeOfAStack) {
  using kit::Layer;
  // Translucent scene radiance over the background: c TM(R / c) + (1 - c) dec(background) (FD10).
  const Sample s = kit::composite({{false, {2, 2, 2}, 0.5}}, {0.5, 0.5, 0.5});
  EXPECT_NEAR(resolve({Step{{s}, {}}}, tm_unit)[0], 0.5 * reinhard_w4(2.0) + 0.5 * srgb_decode(0.5), 1e-12);
  // A display layer in front: its colour, then what lies behind it at its transmittance.
  const Sample d = kit::composite({{true, {0.8, 0.8, 0.8}, 0.25}, {false, {2, 2, 2}, 1}}, {0, 0, 0});
  EXPECT_NEAR(resolve({Step{{d}, {}}}, tm_unit)[0], 0.25 * 0.8 + 0.75 * 0.75, 1e-12);
  EXPECT_THROW(kit::composite({{false, {1, 1, 1}, 0.5}, {true, {1, 1, 1}, 1}}, {0, 0, 0}), std::invalid_argument);
}

TEST(Resolve, OcioViewTransform) {
  const ToneMap aces = tone_map("ACES 2.1", kit::Scene::unit_exposure_ev100());
  const Rgb lo = aces({0.18, 0.18, 0.18}), hi = aces({2, 2, 2});
  EXPECT_GT(lo[0], 0.0);
  EXPECT_LT(lo[0], hi[0]);
  EXPECT_LE(hi[0], 1.0 + 1e-6);
  EXPECT_TRUE(known_view_transform("ACES 2.1"));
  // K6's AgX config (cpp/render/frame/colour/agx.ocio): monotone on grey, black near zero, white below one.
  const ToneMap agx = tone_map("AgX", kit::Scene::unit_exposure_ev100());
  const Rgb a0 = agx({0, 0, 0}), a1 = agx({0.18, 0.18, 0.18}), a2 = agx({16, 16, 16});
  EXPECT_LT(a0[0], 1e-4);
  EXPECT_LT(a0[0], a1[0]);
  EXPECT_LT(a1[0], a2[0]);
  EXPECT_LT(a2[0], 1.0);
  EXPECT_TRUE(known_view_transform("AgX"));
  // The looks (palladion/ir/look.h). Film turns about middle grey: the plain view's 0.18, darker below, lighter above.
  const ToneMap film = tone_map("AgX film", kit::Scene::unit_exposure_ev100());
  EXPECT_NEAR(film({0.18, 0.18, 0.18})[0], a1[0], 2e-5);
  EXPECT_LT(film({0.02, 0.02, 0.02})[0], agx({0.02, 0.02, 0.02})[0]);
  EXPECT_GT(film({1, 1, 1})[0], agx({1, 1, 1})[0]);
  // Its second version is the first in greys and in the darks, and keeps a scarlet scarlet in the light.
  const ToneMap film2 = tone_map("film 2", kit::Scene::unit_exposure_ev100());
  for (const Rgb& c : {Rgb{.18, .18, .18}, Rgb{1, 1, 1}, Rgb{9, 9, 9}, Rgb{.05, .004, .002}})
    for (int i = 0; i < 3; ++i) EXPECT_NEAR(film2(c)[i], film(c)[i], 2e-5);
  EXPECT_NEAR(film2({.98, .04, .02})[1], .055355, 1e-6);
  EXPECT_GT(film({.98, .04, .02})[1], .1);
  EXPECT_TRUE(known_view_transform("film 2"));
  // Vivid takes a dielectric's 4% off and shows the rest as it is, below its shoulder.
  const Rgb red = tone_map("Khronos PBR Neutral", kit::Scene::unit_exposure_ev100())({0.64, 0.14, 0.14});
  EXPECT_NEAR(red[0], 0.60, 1e-6);
  EXPECT_NEAR(red[1], 0.10, 1e-6);
  EXPECT_FALSE(known_view_transform("no-such-view"));
  EXPECT_THROW(tone_map("no-such-view", 0), std::runtime_error);
}

// The page's own numbers, both displays'.
TEST(Resolve, FilmIsWhatItsPageSays) {
  std::ifstream page(PLD_FILM_LOOK_PAGE);
  ASSERT_TRUE(page);
  int rows = 0;
  for (std::string line; std::getline(page, line);) {
    std::vector<std::string> cells;
    std::istringstream in(line);
    for (std::string c; std::getline(in, c, '|');) cells.push_back(c);
    const auto rgb = [&](std::size_t i) -> std::optional<Rgb> {
      if (cells.size() < 6) return {};
      std::istringstream v(cells[i]);
      Rgb r{};
      return v >> r[0] >> r[1] >> r[2] ? std::optional(r) : std::nullopt;
    };
    const auto light = rgb(3), ordinary = rgb(4), pq = rgb(5);
    if (!light || !ordinary || !pq) continue;
    ++rows;
    const Rgb a = film2(*light, 1, false), b = film2(*light, 1000. / 203, true);
    for (int i = 0; i < 3; ++i) {
      EXPECT_NEAR(a[i], (*ordinary)[i], 6e-7) << cells[1];
      EXPECT_NEAR(b[i], (*pq)[i], 6e-7) << cells[1];
    }
  }
  EXPECT_EQ(rows, 28);
}

// ---- the fixtures -----------------------------------------------------------------------

TEST(Fixtures, RegisteredAndValid) {
  std::vector<std::string> names;
  for (const Fixture& f : fixtures()) names.push_back(f.name);
  for (const char* n : {"f12", "tm-mean", "swap-steps-a", "swap-steps-b", "swap-pixel-a", "swap-pixel-b"})
    EXPECT_NE(std::find(names.begin(), names.end(), n), names.end()) << n;
  for (const Fixture& f : fixtures()) {
    const Result r = prepare(f, built(f.name));
    EXPECT_EQ(r.error, "") << f.name;
    for (const std::string& d : r.snapshot_diagnostics) ADD_FAILURE() << f.name << ": " << d;
  }
}

TEST(Fixtures, ExpectationsMatchTheFiguresDerivedByHand) {
  // tm-mean: TM(2.0) = 0.75, code 225, everywhere.
  for (const Rgb& p : built("tm-mean").expect.linear) ASSERT_NEAR(p[0], 0.75, 1e-6);
  EXPECT_EQ(std::lround(code(0.75)), 225);
  for (const char* variant : {"", "-display"}) {
    const std::string sfx = variant;
    for (const Rgb& p : built("swap-steps-a" + sfx).expect.linear) ASSERT_NEAR(p[0], 0.5, 1e-6);
    for (const Rgb& p : built("swap-steps-b" + sfx).expect.linear) ASSERT_NEAR(p[0], 1.0, 1e-6);
    const Expectation& a = built("swap-pixel-a" + sfx).expect;
    const Expectation& b = built("swap-pixel-b" + sfx).expect;
    for (std::uint32_t y : {0u, 539u, 1079u}) {
      EXPECT_NEAR(code(at(a, 959, y)[0]), 255.0, 1e-3);
      EXPECT_NEAR(code(at(a, 960, y)[0]), 127.5, 1e-3);  // code 128 within the tolerance
      EXPECT_NEAR(code(at(a, 961, y)[0]), 0.0, 1e-3);
      for (std::uint32_t x : {0u, 959u, 960u, 961u, 1919u}) EXPECT_NEAR(code(at(b, x, y)[0]), 255.0, 1e-3);
    }
  }
}

TEST(Fixtures, F12AgainstAnIndependentReading) {
  const Expectation& e = built("f12").expect;
  // The backdrop alone (top-left corner) and the wall alone (top-right): TM of their radiance.
  EXPECT_NEAR(at(e, 5, 5)[0], reinhard_w4(0.30), 1e-6);
  EXPECT_NEAR(at(e, 5, 5)[2], reinhard_w4(0.20), 1e-6);
  EXPECT_NEAR(at(e, 1915, 5)[1], reinhard_w4(0.60), 1e-6);
  EXPECT_EQ(e.entity[5 * 1920 + 5], 1u);
  EXPECT_EQ(e.entity[5 * 1920 + 1915], 2u);
  // At (500.5, 210.5), front to back: layer 1 (z 0.80); layers 6, 5, 4 (z 0.70, one mesh, the
  // later draw in front); layer 2 (z 0.55); layer 0 (z 0.30); the backdrop. Composed by hand.
  {
    const double stack[][4] = {{0.10, 0.80, 0.20, 0.35}, {0.05, 0.05, 1.00, 0.50}, {0.05, 1.00, 0.05, 0.50},
                               {1.00, 0.05, 0.05, 0.50}, {0.20, 0.30, 0.95, 0.50}, {0.90, 0.20, 0.10, 0.40}};
    double L[3] = {0.30, 0.25, 0.20};  // the backdrop, then the layers back to front
    for (int k = 5; k >= 0; --k)
      for (int c = 0; c < 3; ++c) L[c] = stack[k][3] * stack[k][c] + (1 - stack[k][3]) * L[c];
    for (int c = 0; c < 3; ++c) EXPECT_NEAR(at(e, 500, 210)[c], reinhard_w4(L[c]), 1e-6) << c;
    EXPECT_EQ(e.entity[210 * 1920 + 500], 4u);  // layer 1 is draw 3
  }
  // At (730.5, 330.5) the DisplayReferred layer 8 (z 0.90, 0.9 grey at 0.4) is in front of the
  // scene stack 1 (0.80); 6, 5, 4 (0.70); 10 (0.60); 2 (0.55); 7 (0.40); 0 (0.30); 3 (0.20);
  // the backdrop. Expected: 0.4 * 0.9 + 0.6 * TM(L), the overlay-free form of FD10's B.
  {
    const double stack[][4] = {{0.10, 0.80, 0.20, 0.35}, {0.05, 0.05, 1.00, 0.50}, {0.05, 1.00, 0.05, 0.50},
                               {1.00, 0.05, 0.05, 0.50}, {2.50, 1.20, 0.30, 0.25}, {0.20, 0.30, 0.95, 0.50},
                               {0.80, 0.10, 0.80, 0.30}, {0.90, 0.20, 0.10, 0.40}, {0.95, 0.85, 0.10, 0.45}};
    double L[3] = {0.30, 0.25, 0.20};
    for (int k = 8; k >= 0; --k)
      for (int c = 0; c < 3; ++c) L[c] = stack[k][3] * stack[k][c] + (1 - stack[k][3]) * L[c];
    for (int c = 0; c < 3; ++c) EXPECT_NEAR(at(e, 730, 330)[c], 0.4 * 0.9 + 0.6 * reinhard_w4(L[c]), 1e-6) << c;
    EXPECT_EQ(e.entity[330 * 1920 + 730], 11u);  // layer 8 is draw 10
  }
}

// ---- the judge --------------------------------------------------------------------------

// ---- C9's fixtures: a second derivation of chosen pixels ----------------------------------

TEST(C9Fixtures, EdgesByHand) {
  auto red = [](const char* name, std::uint32_t x, std::uint32_t y) { return code(at(built(name).expect, x, y)[0]); };
  // A label (red 0.1) of coverage f over B shows 0.1 f + (1 - f) enc(B). Rows are 40 pixels apart from 12,
  // columns 38; the right edge of column c's rectangle stands at (2 c + 1) / 16 of pixel 36 + 38 c.
  const char* edge = "c9-edge-along-outline";
  EXPECT_NEAR(red(edge, 36 + 38 * 3, 20), 255 * 0.1 * 7 / 16, 1e-3);  // B from the samples the label leaves: black
  EXPECT_NEAR(red(edge, 36 + 38 * 7, 20), 255 * (0.1 * 15 / 16 + 1 / 16.0), 1e-3);  // it covers all four: B is bright
  EXPECT_NEAR(red(edge, 12, 20), 255 * (0.1 * 15 / 16 + 1 / 16.0), 1e-3);           // the same at a left edge
  EXPECT_NEAR(red(edge, 36 + 38 * 2, 60), 255 * 0.1 * 7 / 16, 1e-3);                // an eighth larger hides it
  // An eighth smaller: the label to 5/16 covers the sample at 1/8, and one of the other three is lit.
  EXPECT_NEAR(red(edge, 36 + 38 * 3, 100), 255 * (0.1 * 5 / 16 + 11 / 16.0 * srgb_encode(1 / 3.0)), 1e-3);
  // Beside it: the two samples the label leaves are both lit. (That rectangle is 12 wide.)
  EXPECT_NEAR(red(edge, 24 + 38 * 3, 140), 255 * (0.1 * 9 / 16 + 7 / 16.0), 1e-3);

  const char* ninety = "c9-overlay-over-90";
  for (std::uint32_t k = 0; k < 4; ++k) {  // no sample is exposed: 10.2% of the bright shape shows
    EXPECT_NEAR(red(ninety, 40 + 48 * k, 50), 255 * (0.1 * 230 / 256 + 26 / 256.0), 1e-3) << k;
    EXPECT_NEAR(red(ninety, 40 + 48 * k, 110), 255, 1e-3) << k;
  }
  const double corner = 66.0 * 198 / 65536 / 2;  // sample 1 is exposed and shows the background, 0.25
  EXPECT_NEAR(red(ninety, 40 + 48 * 4, 50), 255 * (0.1 * (1 - corner) + 0.25 * corner), 1e-3);
  EXPECT_NEAR(red(ninety, 40 + 48 * 4, 110), 226.288, 1e-3);  // enc(3/4 + dec(0.25) / 4)
  // The same five pixels on shapes 8 by 6: at the right, left, lower and upper side, and at the slanted one's top.
  const std::uint32_t at_edge[5][2] = {{47, 52}, {88, 52}, {140, 55}, {188, 50}, {239, 50}};
  for (std::uint32_t k = 0; k < 5; ++k) {
    const auto [x, y] = at_edge[k];
    EXPECT_NEAR(red("c4-edge-over-90", x, y), red(ninety, 40 + 48 * k, 50), 1e-3) << k;
    EXPECT_NEAR(red("c4-edge-over-90", x, y + 60), red(ninety, 40 + 48 * k, 110), 1e-3) << k;
  }

  // Inside the emitter throughout, under the label in the first two of four steps: TM(3) = 0.890625.
  EXPECT_NEAR(at(built("c9-label-on-emitter").expect, 95, 72)[0], (2 * srgb_decode(0.9) + 2 * 0.890625) / 4, 1e-6);
  EXPECT_EQ(red("c9-label-on-emitter", 59, 49), 0.0);
}

TEST(C9Fixtures, NothingShowsOutsideTheLabelAndTheTrail) {
  const Fixture& f = find("c9-label-on-emitter");
  const Built& b = built(f.name);
  // One code more in one channel: allowed on the trail, refused beside it (the first emitter starts in column 60).
  for (const auto& [x, beyond] : {std::pair{95u, 0u}, {60u, 0u}, {59u, 1u}, {0u, 1u}}) {
    Rendered r = ideal(b);
    ++r.rgba8[(size_t(72) * b.expect.width + x) * 4];
    EXPECT_EQ(judge(prepare(f, b), b.expect, r).pixels_beyond_tolerance, beyond) << x;
  }
}

TEST(C9Fixtures, SphereByASecondDerivation) {
  // The same model written with Smith's Lambda and D in its tangent form, and its two integrals summed over 3000 by 3000
  // directions, apart from this code (numpy, float64): red, green and blue codes at a highlight, on its flank, below, and
  // beyond the terminator.
  const Expectation& e = built("c9-lit-sphere").expect;
  const struct { std::uint32_t x, y; Rgb codes; } by_hand[] = {{184, 61, {228.165, 203.874, 187.877}},
                                                               {190, 50, {215.716, 174.687, 135.416}},
                                                               {130, 120, {144.298, 99.972, 62.626}},
                                                               {100, 130, {77.669, 51.141, 33.193}}};
  for (const auto& p : by_hand)
    for (size_t c = 0; c < 3; ++c) EXPECT_NEAR(code(at(e, p.x, p.y)[c]), p.codes[c], 5e-3) << p.x << "," << p.y;
  // White furnace: TM(1.3) = 1.3 (1 + 1.3/16) / 2.3 everywhere.
  for (const Rgb& v : built("c9-white-furnace").expect.linear) ASSERT_NEAR(v[0], 1.3 * 1.08125 / 2.3, 1e-6);
}

// A3 asks that the error against the true area fall as samples are added. The renderer has 4 samples
// only, so this holds the resolve itself to it: an opaque dark label exactly over a bright shape, its
// edge anywhere in the pixel. The truth shows none of the shape.
TEST(C9Fixtures, ErrorOfALabelOverABrightEdgeFallsWithTheSamples) {
  const std::vector<std::vector<int>> x16 = {{6, 14, 2, 10}, {9, 7, 13, 5, 3, 1, 11, 15}};  // the standard 4x and 8x, in sixteenths of a pixel
  double last = 1;
  for (const auto& xs : x16) {
    double error = 0;
    for (int i = 0; i < 1000; ++i) {
      const double edge = (i + 0.5) / 1000;
      Step st;
      std::vector<bool> under;
      for (int x : xs) {
        under.push_back(x / 16.0 < edge);
        st.samples.push_back(kit::composite(under.back() ? std::vector<kit::Layer>{{false, {4, 4, 4}, 1}} : std::vector<kit::Layer>{}, {0, 0, 0}));
      }
      st.overlay = kit::solid_overlay({0.1, 0.1, 0.1}, 1, edge, under);
      error += std::abs(srgb_encode(resolve({st}, tm_unit)[0]) - 0.1 * edge) / 1000;
    }
    EXPECT_LT(error, 0.6 * last) << xs.size();
    last = error;
  }
}

TEST(Judge, AcceptsTheExpectationAndRejectsAnOffPixel) {
  for (const char* n : {"f12", "swap-pixel-a"}) {
    const Built& b = built(n);
    Rendered r = ideal(b);
    Result ok = judge(prepare(find(n), b), b.expect, r);
    EXPECT_TRUE(ok.pass) << n << " " << ok.error;
    EXPECT_EQ(ok.max_code_diff, 0.0);
    r.rgba8[(size_t(17) * b.expect.width + 960) * 4 + 1] += 2;
    Result bad = judge(prepare(find(n), b), b.expect, r);
    EXPECT_FALSE(bad.pass);
    EXPECT_EQ(bad.pixels_beyond_tolerance, 1u);
    ASSERT_FALSE(bad.worst.empty());
    EXPECT_EQ(bad.worst[0].x, 960u);
    EXPECT_EQ(bad.worst[0].y, 17u);
    EXPECT_EQ(bad.worst[0].channel, 1);
  }
}

TEST(Judge, ToleranceCountsWholeCodesFromTheRoundedExpectation) {
  // swap-pixel-a's column 960 expects 127.5, code 128: 127 and 129 are within one code, 130 is not.
  const Built& b = built("swap-pixel-a");
  for (int got : {127, 128, 129, 130}) {
    Rendered r = ideal(b);
    for (std::uint32_t y = 0; y < 1080; ++y)
      for (int c = 0; c < 3; ++c) r.rgba8[(size_t(y) * 1920 + 960) * 4 + size_t(c)] = std::uint8_t(got);
    const Result res = judge(prepare(find("swap-pixel-a"), b), b.expect, r);
    EXPECT_EQ(res.pass, got != 130) << got;
  }
}

TEST(Judge, MultiStepEntitiesAreStepZeros) {
  EXPECT_EQ(built("tm-mean").expect.entity.at(12345), 1u);
  EXPECT_EQ(built("swap-steps-a").expect.entity.at(12345), 100u);
  EXPECT_EQ(built("swap-steps-b").expect.entity.at(12345), 1u);
  EXPECT_EQ(built("swap-steps-a-display").expect.entity.at(12345), 100u);
  // Column 960, whose first sample the overlay of pair b is not over: it is over two of the others.
  EXPECT_EQ(built("swap-pixel-b").expect.entity.at(959), 1u);
  EXPECT_EQ(built("swap-pixel-b").expect.entity.at(960), 100u);
  EXPECT_EQ(built("swap-pixel-a").expect.entity.at(961), 0u);
}

TEST(Judge, SwapPixelEntitiesFollowSampleZero) {
  const Expectation& a = built("swap-pixel-a").expect;
  const Expectation& b = built("swap-pixel-b").expect;
  EXPECT_EQ(a.entity[100 * 1920 + 959], 100u);   // overlay
  EXPECT_EQ(a.entity[100 * 1920 + 960], 100u);   // sample 0 is under the overlay's half
  EXPECT_EQ(a.entity[100 * 1920 + 961], 0u);     // the background
  EXPECT_EQ(b.entity[100 * 1920 + 959], 1u);     // the quad
  EXPECT_EQ(b.entity[100 * 1920 + 960], 1u);     // sample 0 is on the quad's half
  EXPECT_EQ(b.entity[100 * 1920 + 961], 100u);   // overlay over the background
  // A renderer that never writes overlay ids fails swap-pixel-b although its colours are right.
  Rendered r = ideal(built("swap-pixel-b"));
  for (auto& id : *r.entity)
    if (id == 100) id = 0;
  EXPECT_FALSE(judge(prepare(find("swap-pixel-b"), built("swap-pixel-b")), b, r).pass);
}

TEST(Judge, Entities) {
  const Built& b = built("f12");
  Rendered r = ideal(b);
  (*r.entity)[1000] = 99;
  Result res = judge(prepare(find("f12"), b), b.expect, r);
  EXPECT_FALSE(res.pass);
  EXPECT_EQ(res.entity_mismatches, 1u);
  EXPECT_EQ(res.entity_checked, size_t(1920) * 1080);
  r.entity.reset();
  res = judge(prepare(find("f12"), b), b.expect, r);
  EXPECT_FALSE(res.pass);
  EXPECT_TRUE(res.entity_missing);
}

// A resolve that composites the overlay over the pixel's already-resolved backdrop, uncorrelated
// (what root I4 rules out), differs from the expectation only where the fixtures look: 0.875
// (code 240) over the whole frame for both swap-steps fixtures, dec(0.5 + 0.5 enc(0.5)) (code
// 221) in column 960 for both swap-pixel ones. The runner fails exactly those pixels.
TEST(Judge, RejectsAnUncorrelatedResolve) {
  auto uncorrelated = [](const RenderInput& in) {
    Rendered r = ideal(built(in.name));
    const bool pixel = in.name.rfind("swap-pixel", 0) == 0;
    const double v = pixel ? srgb_decode(0.5 + 0.5 * srgb_encode(0.5)) : 0.5 * 1.0 + 0.5 * 0.75;
    const auto c = std::uint8_t(std::lround(code(v)));
    for (size_t i = 0; i < size_t(1920) * 1080; ++i)
      if (!pixel || i % 1920 == 960)
        for (int k = 0; k < 3; ++k) r.rgba8[i * 4 + size_t(k)] = c;
    return r;
  };
  for (const Result& res : run(uncorrelated, {"swap-steps-a", "swap-steps-b", "swap-pixel-a", "swap-pixel-b"})) {
    EXPECT_EQ(res.error, "") << res.name;
    EXPECT_FALSE(res.pass) << res.name;
    EXPECT_EQ(res.pixels_beyond_tolerance, res.name.rfind("swap-pixel", 0) == 0 ? 1080u : 1920u * 1080u) << res.name;
  }
}

TEST(Run, AnIdealRendererPassesEveryFixture) {
  const std::vector<Result> results = run([](const RenderInput& in) { return ideal(built(in.name)); });
  EXPECT_EQ(results.size(), fixtures().size());
  for (const Result& r : results) EXPECT_TRUE(r.pass) << r.name << ": " << r.error;
  const std::string json = to_json(results);
  for (const char* key : {"\"fixtures\"", "\"passed\"", "\"failed\"", "\"max_code_diff\"", "\"pixels_beyond_tolerance\"",
                          "\"entity\"", "\"worst\"", "\"expected_values\"", "\"snapshot_diagnostics\""})
    EXPECT_NE(json.find(key), std::string::npos) << key;
}

TEST(Run, AnUnknownNameIsAnErrorNotAnEmptyPass) {
  const auto results = run([](const RenderInput& in) { return ideal(built(in.name)); }, {"no-such-fixture"});
  ASSERT_EQ(results.size(), 1u);
  EXPECT_FALSE(results[0].pass);
  EXPECT_NE(results[0].error, "");
}

TEST(Run, RenderFailureIsAnError) {
  const auto results = run([](const RenderInput&) -> Rendered { throw std::runtime_error("no device"); }, {"tm-mean"});
  ASSERT_EQ(results.size(), 1u);
  EXPECT_FALSE(results[0].pass);
  EXPECT_EQ(results[0].error, "render failed: no device");
}

// ---- prepare refuses what cannot be judged ----------------------------------------------

Fixture custom(std::function<void(kit::Scene&)> edit, std::string view = "test:reinhard-w4", bool drop_resources = false) {
  return {"custom", "", [=] {
            kit::Scene s(64, 32, 2);
            s.draw(s.quad_mesh({0, 0, 64, 32}, 5), 1, S::RadiometricDomain::SceneReferred, false, {0, 0, 0}, 1, {1, 1, 1},
                   {true, false});
            edit(s);
            Built b;
            s.finish(b, view, 4);
            if (drop_resources) b.resources.clear();
            b.expect.width = 64;
            b.expect.height = 32;
            b.expect.linear.assign(64 * 32, Rgb{});
            return b;
          }};
}

TEST(Prepare, RefusesWhatCannotBeJudged) {
  auto error = [](const Fixture& f) { return prepare(f, f.build()).error; };
  // An overlay-only scene carries the sentinel camera and zero exposure, and validates.
  const Fixture overlay_only{"overlay-only", "", [] {
                               kit::Scene s(64, 32, 1);
                               s.overlay_rect(0, {0, 0, 32, 32}, {1, 1, 1}, 0.5, 7);
                               Built b;
                               s.finish(b, "test:reinhard-w4", 4);
                               b.expect.width = 64;
                               b.expect.height = 32;
                               b.expect.linear.assign(64 * 32, Rgb{});
                               return b;
                             }};
  EXPECT_EQ(error(overlay_only), "");
  // Steps that differ only below float32 precision as stored serialize equal and collapse.
  const Fixture near_equal{"near-equal", "", [] {
                             kit::Scene s(64, 32, 2);
                             s.overlay_rect(0, {0, 0, 32, 32}, {1, 1, 1}, 0.5, 7);
                             s.overlay_rect(1, {1e-6, 0, 32, 32}, {1, 1, 1}, 0.500000001, 7);
                             Built b;
                             s.finish(b, "test:reinhard-w4", 2);
                             b.expect.width = 64;
                             b.expect.height = 32;
                             b.expect.linear.assign(64 * 32, Rgb{});
                             return b;
                           }};
  EXPECT_EQ(error(near_equal), "");
  Fixture nan = custom([](kit::Scene&) {});
  nan.build = [inner = nan.build] {
    Built b = inner();
    b.expect.linear[5][1] = std::nan("");
    return b;
  };
  EXPECT_NE(error(nan).find("not finite"), std::string::npos);
  EXPECT_EQ(error(custom([](kit::Scene&) {})), "");
  EXPECT_NE(error(custom([](kit::Scene&) {}, "no-such-view")).find("has no tone map"), std::string::npos);
  EXPECT_NE(error(custom([](kit::Scene&) {}, "test:reinhard-w4", true)).find("is not among the resources"), std::string::npos);
  // Two equal per-step entries are not the one encoding: the validator refuses them.
  const Fixture twice = custom([](kit::Scene& s) {
    auto& m = s.snapshot().tier1->draws[0]->model;
    m[1] = m[0];
  });
  const Result r = prepare(twice, twice.build());
  EXPECT_EQ(r.error, "the snapshot fails validate_snapshot");
  ASSERT_FALSE(r.snapshot_diagnostics.empty());
  EXPECT_EQ(r.snapshot_diagnostics[0].rfind("tier1.draws[0].model", 0), 0u) << r.snapshot_diagnostics[0];
}

// ---- the command line -------------------------------------------------------------------

int cli(std::vector<std::string> args) {
  args.insert(args.begin(), "pld-closedform");
  std::vector<char*> argv;
  for (auto& a : args) argv.push_back(a.data());
  return cli_main(int(argv.size()), argv.data());
}

TEST(Cli, ExportAndCheck) {
  const fs::path dir = fs::temp_directory_path() / ("pld-closedform-" + std::to_string(::getpid()));
  fs::remove_all(dir);
  ASSERT_EQ(cli({"export", (dir / "in").string(), "tm-mean", "f12"}), 0);
  EXPECT_TRUE(fs::exists(dir / "in" / "tm-mean.snapshot.bin"));
  EXPECT_TRUE(fs::exists(dir / "in" / "f12.preset.bin"));
  EXPECT_EQ(std::distance(fs::directory_iterator(dir / "in" / "resources"), fs::directory_iterator{}), 13);  // f12's 12 meshes (layers 4-6 share one) and tm-mean's
  fs::create_directories(dir / "out");
  auto write = [&](const std::string& name, const Rendered& r) {
    std::ofstream(dir / "out" / (name + ".rgba8"), std::ios::binary).write(reinterpret_cast<const char*>(r.rgba8.data()), std::streamsize(r.rgba8.size()));
    if (r.entity)
      std::ofstream(dir / "out" / (name + ".entity.u32"), std::ios::binary)
          .write(reinterpret_cast<const char*>(r.entity->data()), std::streamsize(r.entity->size() * 4));
  };
  write("tm-mean", ideal(built("tm-mean")));
  write("f12", ideal(built("f12")));
  EXPECT_EQ(cli({"check", (dir / "out").string(), "--json", (dir / "r.json").string(), "tm-mean", "f12"}), 0);
  EXPECT_TRUE(fs::exists(dir / "r.json"));
  Rendered off = ideal(built("tm-mean"));
  off.rgba8[0] = 200;
  write("tm-mean", off);
  EXPECT_EQ(cli({"check", (dir / "out").string(), "--json", (dir / "r.json").string(), "tm-mean"}), 1);
  EXPECT_EQ(cli({"check", (dir / "out").string(), "--json", (dir / "r.json").string(), "swap-steps-a"}), 2);  // not rendered
  EXPECT_EQ(cli({"check", (dir / "out").string(), "no-such-fixture"}), 2);
  fs::remove_all(dir);
}

}  // namespace
}  // namespace palladion::reference::closedform
