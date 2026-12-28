// A sharp frame's edges by the area of each surface (view.h, kClean), through the frame loop: against the same frame drawn
// eight times as fine, and the same bytes whoever draws it.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>

#include "../../sky/tests/frames.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/view3d/meter.h"
#include "scene_build.h"

namespace palladion::render::view3d::test {
namespace {
namespace tk = gpu::testkit;
namespace S = schema;
using eval::test::constant;
using P = schema::PropertyId;
using U = std::uint32_t;
using Three = std::array<double, 3>;

struct Things : eval::test::Package {
  S::RadiometricDomain domain = S::RadiometricDomain::DisplayReferred;
  U mesh(const std::vector<double>& p, const std::vector<U>& t, Three color, double opacity = 1) {
    S::MeshResourceT m;
    m.data = std::make_unique<S::ResourceRef>(ref(eval::test::mesh_data(p, t)));
    S::SurfaceT s;
    s.source.Set(std::move(m));
    s.double_sided = true;
    S::NodeKindUnion k;
    k.Set(std::move(s));
    const U n = add(std::move(k), 0, "Mesh", S::Embedding::Inherit, domain);
    base(n, P::BaseColor, constant({color[0], color[1], color[2]}));
    if (opacity < 1) base(n, P::Opacity, constant({opacity}));
    return n;
  }
  /// A parallelogram from a corner along two sides.
  U sheet(Three at, Three a, Three b, Three color, double opacity = 1) {
    std::vector<double> p;
    for (int k = 0; k < 4; ++k)
      for (int i = 0; i < 3; ++i) p.push_back(at[i] + (k & 1 ? a[i] : 0) + (k & 2 ? b[i] : 0));
    return mesh(p, {0, 1, 2, 1, 3, 2}, color, opacity);
  }
  static void rounded(Three at, double r, U rows, std::vector<double>& p, std::vector<U>& t) {
    for (U y = 0; y <= rows; ++y)
      for (U x = 0; x <= 2 * rows; ++x) {
        const double a = M_PI * y / rows, b = M_PI * x / rows;
        p.insert(p.end(), {at[0] + r * std::sin(a) * std::cos(b), at[1] + r * std::sin(a) * std::sin(b), at[2] + r * std::cos(a)});
      }
    for (U y = 0; y < rows; ++y)
      for (U x = 0; x < 2 * rows; ++x) {
        const U i = y * (2 * rows + 1) + x, j = i + 2 * rows + 1;
        t.insert(t.end(), {i, j, i + 1, i + 1, j, j + 1});
      }
  }
  U ball(Three at, double r, U rows, Three color) {
    std::vector<double> p;
    std::vector<U> t;
    rounded(at, r, rows, p, t);
    return mesh(p, t, color);
  }
  void eye() {
    const U c = camera();
    base(c, P::Translation, constant({0, 0, 9}));
    base(c, P::ExposureEv100, constant({0}));
  }
  std::shared_ptr<const scene::OpenedScene> open() {
    const auto built = eval::test::build(*this);
    EXPECT_TRUE(built);
    ir::Diagnostics d;
    auto o = built ? scene::OpenedScene::open(built->file, d) : nullptr;
    EXPECT_TRUE(o) << eval::test::messages(d);
    return o;
  }
};

using Picture = std::vector<std::uint8_t>;
double light(double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); }
double shown(double v) { return v <= .0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - .055; }

constexpr U kWidth = 320, kHeight = 176, kFine = 8;

// To look at: $PLD_KEEP/<which>.rgba.
void keep(const Picture& p, const std::string& name) {
  const char* to = std::getenv("PLD_KEEP");
  std::FILE* f = to ? std::fopen((std::string(to) + "/" + name + ".rgba").c_str(), "wb") : nullptr;
  if (f) std::fwrite(p.data(), 1, p.size(), f), std::fclose(f);
}

class Edges : public ::testing::Test {
 protected:
  void draw(const std::shared_ptr<const scene::OpenedScene>& scene, const gpu::DeviceOptions& options, sky::test::FramesAsk ask, const std::vector<std::int64_t>& frames,
            std::vector<Picture>& out, bool rays = false) {
    gpu::DeviceOptions o = options;
    o.rays = true;
    PLD_GPU_OPEN(dev, o);
    if (rays && !dev->facts().rays.enabled) GTEST_SKIP() << gpu::rayRefusal(dev->facts());
    if (ask.edges > 0 && dev->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "edges are cleaned by area on VulkanCore alone so far";
    out.assign(frames.size(), {});
    ask.deliver = [&](U at, std::span<const std::uint8_t> b) { out[at].assign(b.begin(), b.end()); };
    const auto made = sky::test::make_frames(*dev, std::make_shared<source::SceneWorkers>(scene), frames, ask);
    EXPECT_TRUE(tk::noErrors(*dev)) << (dev->errorCount() ? dev->errors(0).incidents.at(0).text : "");
    ASSERT_EQ(made.failure, "");
  }
  struct Error { double rms = 0, worst = 0; U pixels = 0, x = 0, y = 0; std::vector<double> each; };
  // Of the samples alone, and of the areas from 16 and from 2 on, against the frame drawn finer, its light averaged: everywhere that the
  // picture has an edge, and at the worst pixel.
  void errors(const std::shared_ptr<const scene::OpenedScene>& scene, std::vector<Error>& got) {
    std::vector<Picture> fine, now;
    ASSERT_NO_FATAL_FAILURE(draw(scene, tk::options(), {.width = kWidth * kFine, .height = kHeight * kFine, .edges = 0.f}, {0}, fine));
    if (IsSkipped()) return;
    std::vector<double> truth(std::size_t(kWidth) * kHeight * 3);
    for (U y = 0; y < kHeight * kFine; ++y)
      for (U x = 0; x < kWidth * kFine; ++x)
        for (U c = 0; c < 3; ++c) truth[(std::size_t(y / kFine) * kWidth + x / kFine) * 3 + c] += light(fine[0][(std::size_t(y) * kWidth * kFine + x) * 4 + c] / 255.) / (kFine * kFine);
    for (double& v : truth) v = 255 * shown(v);
    const auto off = [&](U x, U y, U c, U u, U v) { return std::abs(truth[(std::size_t(y) * kWidth + x) * 3 + c] - truth[(std::size_t(v) * kWidth + u) * 3 + c]); };
    const auto error = [&](const Picture& p) {
      Error e;
      double sum = 0;
      for (U y = 1; y + 1 < kHeight; ++y)
        for (U x = 1; x + 1 < kWidth; ++x) {
          double most = 0, step = 0;
          for (U c = 0; c < 3; ++c) {
            most = std::max({most, off(x, y, c, x + 1, y), off(x, y, c, x - 1, y), off(x, y, c, x, y + 1), off(x, y, c, x, y - 1)});
            step = std::max(step, std::abs(truth[(std::size_t(y) * kWidth + x) * 3 + c] - p[(std::size_t(y) * kWidth + x) * 4 + c]));
          }
          e.each.push_back(step);
          if (step > e.worst) e.worst = step, e.x = x, e.y = y;
          if (most > 16) sum += step * step, ++e.pixels;
        }
      e.rms = std::sqrt(sum / std::max(e.pixels, 1u));
      return e;
    };
    keep(fine[0], "truth");
    for (const float contrast : {0.f, 16.f, 2.f}) {
      ASSERT_NO_FATAL_FAILURE(draw(scene, tk::options(), {.width = kWidth, .height = kHeight, .edges = contrast}, {0}, now));
      got.push_back(error(now[0]));
      keep(now[0], edge_group(contrast));
      std::printf("[edges] %-9s %5.2f steps of 255 at %u pixels with an edge, at most %5.1f at (%u, %u)\n", edge_group(contrast).c_str(), got.back().rms, got.back().pixels,
                  got.back().worst, got.back().x, got.back().y);
    }
  }
};

TEST_F(Edges, AreAsExactAsManySamples) {
  Things t;
  t.eye();
  const double px = 9. * 2 * std::tan(.5 * 50 * M_PI / 180) / kHeight;  // about a pixel's side at z = 0
  t.sheet({-12, -8, -1}, {24, 0, 0}, {0, 16, 0}, {.9, .88, .8});
  // Sheets that lean, cut through each other and lie behind one another.
  t.sheet({-6, -2.5, 0}, {2.6, .7, .6}, {-.4, 3.1, 0}, {.1, .12, .3});
  t.sheet({-5, -1.5, .5}, {3.1, .4, -1.2}, {.3, 2.2, .2}, {.9, .3, .1});
  // Narrower than a pixel, and near the others' edges.
  for (int k = 0; k < 5; ++k) t.sheet({-1.5 + .5 * k, -3, .2}, {(.25 + .3 * k) * px, 0, 0}, {.8, 5.6, .1 * k}, {.15, .05 + .1 * k, .2});
  // Two in one plane: the later drawn is seen.
  t.sheet({2, -3, 0}, {1.6, .3, 0}, {-.2, 1.7, 0}, {.2, .5, .9});
  t.sheet({2.7, -2.4, 0}, {1.6, -.3, 0}, {.3, 1.5, 0}, {.95, .8, .2});
  // Many triangles to a pixel, in a small ball and at a larger one's rim.
  t.ball({3, 1, .3}, 2.2 * px, 24, {.7, .1, .2});
  t.ball({5, 1.8, .3}, 24 * px, 60, {.1, .5, .4});
  // And what lets light through lies over them all.
  t.sheet({-4, .6, 2}, {8, .5, 0}, {.1, .9, 0}, {.2, .3, .9}, .4);
  const U all = t.frames(1);
  t.t().root = all;
  const auto scene = t.open();
  ASSERT_TRUE(scene);

  std::vector<Error> got;
  ASSERT_NO_FATAL_FAILURE(errors(scene, got));
  if (IsSkipped()) return;
  EXPECT_LT(got[1].rms, .33 * got[0].rms);
  EXPECT_LT(got[2].rms, .28 * got[0].rms);
  U worse = 0;  // and nowhere further off than the samples were: the small ball's pixels are too crowded, and stay as they were
  for (std::size_t k = 0; k < got[2].each.size(); ++k) worse += got[2].each[k] > got[0].each[k] + 8;
  EXPECT_EQ(worse, 0u);
}

// A round thing whose triangles are each of one of many meshes, as one is that has a mesh for each of its colours: at its rim a pixel's
// samples miss most of the pieces, and none leads to another. Then the pixels are about what the samples made of them, and what lies behind
// doesn't show through.
TEST_F(Edges, AThingOfManyPiecesKeepsItsRim) {
  Things t;
  t.eye();
  const double px = 9. * 2 * std::tan(.5 * 50 * M_PI / 180) / kHeight;
  t.sheet({-12, -8, -1}, {24, 0, 0}, {0, 16, 0}, {.05, .05, .08});
  constexpr U kMeshes = 24;
  std::vector<double> p;
  std::vector<U> all;
  t.rounded({0, 0, .3}, 70 * px, 90, p, all);
  std::array<std::vector<U>, kMeshes> each;
  for (std::size_t k = 0; k < all.size(); k += 3) {
    auto& to = each[(U(k / 3) * 2654435761u >> 8) % kMeshes];
    to.insert(to.end(), {all[k], all[k + 1], all[k + 2]});
  }
  for (U k = 0; k < kMeshes; ++k) t.mesh(p, each[k], {.7 + .01 * k, .5, .3});
  t.t().root = t.frames(1);
  const auto scene = t.open();
  ASSERT_TRUE(scene);
  std::vector<Error> got;
  ASSERT_NO_FATAL_FAILURE(errors(scene, got));
  if (IsSkipped()) return;
  for (std::size_t k = 1; k < got.size(); ++k) EXPECT_LT(got[k].rms, 1.05 * got[0].rms);
}

// A solid of a few pixels whose triangles are far smaller than one: no sample sees most of them, and hundreds lie in a pixel.
// They are found from those that a sample sees, so that it keeps its light.
TEST_F(Edges, ASmallSolidOfManyTrianglesKeepsItsLight) {
  Things t;
  t.eye();
  const double px = 9. * 2 * std::tan(.5 * 45 * M_PI / 180) / kHeight;  // at z = 0, by a camera's own lens: each ball is where its pixels are counted
  t.sheet({-12, -8, -1}, {24, 0, 0}, {0, 16, 0}, {.05, .05, .08});
  constexpr std::array radii{.5, .75, 1., 1.5, 2., 3.};  // pixels
  constexpr U kEach = 12, kApart = 20;
  const auto at = [&](U row, U k) {
    return std::pair{(kApart * (k + .5) + 24) + .29 * k + .13 * row, (kApart * (row + .5) + 20) + .17 * k + .31 * row};  // in the picture, each elsewhere within its pixel
  };
  for (U row = 0; row < radii.size(); ++row)
    for (U k = 0; k < kEach; ++k) {
      const auto [x, y] = at(row, k);
      t.ball({(x - kWidth / 2.) * px, (kHeight / 2. - y) * px, 0}, radii[row] * px, 24, {.9, .85, .8});
    }
  const U all = t.frames(1);
  t.t().root = all;
  const auto scene = t.open();
  ASSERT_TRUE(scene);
  const auto lights = [&](float contrast) {
    std::array<double, radii.size()> out{};
    std::vector<Picture> p;
    draw(scene, tk::options(), {.width = kWidth, .height = kHeight, .edges = contrast}, {0}, p);
    if (IsSkipped() || p.empty() || p[0].empty()) return out;
    const auto green = [&](U x, U y) { return light(p[0][(std::size_t(y) * kWidth + x) * 4 + 1] / 255.); };
    for (U row = 0; row < radii.size(); ++row)
      for (U k = 0; k < kEach; ++k) {
        const auto [x, y] = at(row, k);
        for (U v = U(y) - 7; v <= U(y) + 7; ++v)
          for (U u = U(x) - 7; u <= U(x) + 7; ++u) out[row] += green(u, v) - green(U(x) - 8, U(y) - 8);
      }
    return out;
  };
  const auto samples = lights(0);
  if (IsSkipped()) return;
  for (const float contrast : {16.f, 2.f}) {
    const auto now = lights(contrast);
    if (IsSkipped()) return;
    for (U row = 0; row < radii.size(); ++row) {
      std::printf("[edges] %-9s balls of %.1f pixels: %.3f of the light that the samples have\n", edge_group(contrast).c_str(), 2 * radii[row], now[row] / samples[row]);
      EXPECT_NEAR(now[row] / samples[row], 1, .1) << radii[row] << " pixels, " << edge_group(contrast);
    }
  }
}

// A line narrower than the samples lie apart goes through pixels that no sample near sees it in. By areas it has in each column of the picture
// the light of its width, with no gap, down to a fifth of a pixel (one of an eighth that lies nearly along the rows passes by the samples of more
// pixels in a row than are looked at, and has some); and where things thinner than about two pixels are asked for alone a broad one stays as its samples have it.
TEST_F(Edges, AFineLineHasNoGap) {
  Things t;
  t.eye();
  const double px = 9. * 2 * std::tan(.5 * 45 * M_PI / 180) / kHeight;  // at z = 0, by a camera's own lens
  const auto at = [&](double x, double y, double z) { return Three{(x - kWidth / 2.) * px * (9 - z) / 9, (kHeight / 2. - y) * px * (9 - z) / 9, z}; };
  constexpr std::array widths{.2, .3, .5, .9, 1.6};  // pixels, down the picture
  constexpr double kSlope = .22, kFrom = 20.3, kLong = 180;
  constexpr U kBroad = 220;  // from this column on nothing is thin
  const auto top = [&](U row, double x) { return 12.4 + 22.3 * row + kSlope * (x - kFrom); };
  t.sheet({-12, -8, -1}, {24, 0, 0}, {0, 16, 0}, {.05, .05, .08});
  for (U row = 0; row < widths.size(); ++row)
    t.sheet(at(kFrom, top(row, kFrom), 0), {kLong * px, -kSlope * kLong * px, 0}, {0, -widths[row] * px, 0}, {.9, .85, .8});
  t.sheet(at(240.4, 40.2, 0), {55 * px, 9 * px, 0}, {-7 * px, -80 * px, 0}, {.9, .85, .8});
  t.t().root = t.frames(1);
  const auto scene = t.open();
  ASSERT_TRUE(scene);
  std::array<Picture, 4> got;
  constexpr std::array<float, 4> ways{0, kThinEdges, 16, 2};
  for (std::size_t k = 0; k < ways.size(); ++k) {
    std::vector<Picture> p;
    ASSERT_NO_FATAL_FAILURE(draw(scene, tk::options(), {.width = kWidth, .height = kHeight, .edges = ways[k]}, {0}, p));
    if (IsSkipped()) return;
    got[k] = std::move(p[0]);
    keep(got[k], "fine." + edge_group(ways[k]));
    const auto green = [&](U x, U y) { return light(got[k][(std::size_t(y) * kWidth + x) * 4 + 1] / 255.); };
    const double ground = green(5, 5), full = green(260, 80) - ground;
    for (U row = 0; row < widths.size(); ++row) {
      double least = 1e9, most = 0;
      for (U x = U(kFrom) + 4; x < U(kFrom + kLong) - 4; ++x) {
        double sum = 0;
        const int middle = int(top(row, x + .5));
        for (int y = middle - 5; y <= middle + 6; ++y) sum += (green(x, U(y)) - ground) / full;
        least = std::min(least, sum), most = std::max(most, sum);
      }
      std::printf("[edges] %-10s a line of %.2f pixels: %.3f to %.3f in a column\n", edge_group(ways[k]).c_str(), widths[row], least, most);
      if (ways[k] == 0) {
        EXPECT_TRUE(row > 0 || least < .01) << "it has no gap to begin with";
        continue;
      }
      const double near = .05 + .1 * widths[row];
      EXPECT_NEAR(least, widths[row], near) << edge_group(ways[k]);
      EXPECT_NEAR(most, widths[row], near) << edge_group(ways[k]);
    }
  }
  U other = 0;
  for (U y = 0; y < kHeight; ++y)
    for (U x = kBroad; x < kWidth; ++x) other += !std::equal(&got[0][(std::size_t(y) * kWidth + x) * 4], &got[0][(std::size_t(y) * kWidth + x) * 4] + 4, &got[1][(std::size_t(y) * kWidth + x) * 4]);
  EXPECT_LT(other, 12u) << "but at a corner or two";
}

// Who reads a pixel's light and not its picture reads the areas too: the meter, as the glow and the lens do. A bright sheet with leaning sides before
// a dark ground, whose light is known at every pixel; and over half of the picture, ending in the middle of pixels, a pane that takes some of it
// or a film that takes next to nothing and glows.
TEST_F(Edges, TheirLightIsTheAreasToWhoeverReadsIt) {
  const double px = 9. * 2 * std::tan(.5 * 45 * M_PI / 180) / kHeight;  // at z = 0, by a camera's own lens
  const auto at = [&](double x, double y, double z) { return Three{(x - kWidth / 2.) * px * (9 - z) / 9, (kHeight / 2. - y) * px * (9 - z) / 9, z}; };  // of a place in the picture
  const auto between = [](Three a, Three b) { return Three{b[0] - a[0], b[1] - a[1], b[2] - a[2]}; };
  using Point = std::array<double, 2>;
  const std::array<Point, 4> bright{{{40.3, 30.7}, {270.6, 52.2}, {52.1, 140.9}, {282.4, 162.4}}};
  enum Over { Nothing, Pane, Film };
  for (const Over over : {Nothing, Pane, Film}) {
    const double through = over == Pane ? .5 : over == Film ? .99 : 1;
    Things t;
    t.domain = S::RadiometricDomain::SceneReferred;
    t.eye();
    const auto glows = [&](U n, double light) {
      t.base(n, P::Emission, constant({light, light, light}));
      t.pkg->composition->nodes[n]->kind.AsSurface()->lights_others = 0;  // or the ground's light would change beside the sheet
    };
    const auto sheet = [&](const std::array<Point, 4>& p, double z, double opacity = 1) {
      const Three a = at(p[0][0], p[0][1], z);
      return t.sheet(a, between(a, at(p[1][0], p[1][1], z)), between(a, at(p[2][0], p[2][1], z)), {0, 0, 0}, opacity);
    };
    glows(sheet({{{-20, -20}, {340, -20}, {-20, 200}, {340, 200}}}, -1), .05);
    glows(sheet(bright, 0), 6);
    constexpr double kPane = 161.37;
    if (over) {
      const U n = sheet({{{-20, -20}, {kPane, -20}, {-20, 200}, {kPane, 200}}}, 1, 1 - through);
      if (over == Film) glows(n, 200);
    }
    t.t().root = t.frames(1);
    const auto scene = t.open();
    ASSERT_TRUE(scene);
    // How much of a pixel the sheet has: 32 x 32 places.
    const auto side = [&](U a, U b, double x, double y) { return (bright[b][0] - bright[a][0]) * (y - bright[a][1]) - (bright[b][1] - bright[a][1]) * (x - bright[a][0]); };
    const auto share = [&](U x, U y) {
      U in = 0;
      for (U k = 0; k < 1024; ++k) {
        const double u = x + (k % 32 + .5) / 32, v = y + (k / 32 + .5) / 32;
        in += side(0, 1, u, v) > 0 && side(1, 3, u, v) > 0 && side(3, 2, u, v) > 0 && side(2, 0, u, v) > 0;
      }
      return in / 1024.;
    };
    std::array<double, 2> rms{};
    double ground = 0, sheet_light = 0;
    for (const float contrast : {0.f, 2.f}) {  // what the film adds takes contrast away
      std::vector<Picture> p;
      ASSERT_NO_FATAL_FAILURE(draw(scene, tk::options(), {.width = kWidth, .height = kHeight, .edges = contrast, .measured = true}, {0}, p));
      if (IsSkipped()) return;
      const auto light_at = [&](U x, U y) { return double(unpack(&p[0][(std::size_t(y) * kWidth + x) * 4]).light); };
      ground = light_at(300, 10), sheet_light = light_at(200, 100);
      const double laid = over ? light_at(30, 10) - through * ground : 0;  // what the film adds
      EXPECT_GT(sheet_light, 50 * ground);
      double sum = 0;
      U n = 0;
      for (U y = 1; y + 1 < kHeight; ++y)
        for (U x = 1; x + 1 < kWidth; ++x) {
          const double s = share(x, y);
          if (s == 0 || s == 1) continue;
          // Of the pane's and the film's own end the samples tell.
          if (over && x < kPane && x + 1 > kPane) continue;
          const double open = s * sheet_light + (1 - s) * ground, off = (light_at(x, y) - (over && x < kPane ? through * open + laid : open)) / sheet_light;
          sum += off * off, ++n;
        }
      rms[contrast > 0] = std::sqrt(sum / n);
      std::printf("[edges] %-9s %s the light at %u pixels of an edge is off by %.4f of the sheet's\n", edge_group(contrast).c_str(), over == Pane ? "half under a pane," : over == Film ? "half under a film," : "", n, rms[contrast > 0]);
    }
    EXPECT_LT(rms[1], .015);  // a 64th at most, of a pixel's places
    EXPECT_GT(rms[0], 4 * rms[1]);  // and the samples are off by far more
  }
}

// While things move, with a frame of many edges after one of few: each picture is the same whatever was drawn before it,
// how many at once, and what its memory held.
TEST_F(Edges, TheSameBytesWhoeverDraws) {
  for (const bool lit : {false, true}) {
    Things t;
    t.eye();
    if (lit) t.domain = S::RadiometricDomain::SceneReferred, t.base(t.light(), P::Illuminance, constant({4}));
    t.sheet({-12, -8, -1}, {24, 0, 0}, {0, 16, 0}, {.7, .7, .7});
    const U all = t.frames(16), late = t.frames(8);
    t.t().root = t.par({all, late});
    for (int k = 0; k < 24; ++k) {
      const U n = k % 6 ? t.sheet({-1, -.3, 0}, {2, .1 * (k % 5), .3}, {.2, .02 * (1 + k % 4), 0}, {.1 + .03 * k, .5, .9 - .03 * k}, k % 5 ? 1 : .5)
                        : t.ball({0, 0, 0}, .1 + .1 * k / 6, 20 + 10 * k / 6, {.9, .2 + .02 * k, .1});
      const double x = -5 + .45 * k, y = 2 - .17 * k;
      t.base(n, P::Translation, constant({40, y, .05 * k}));  // out of the picture until it comes
      t.tween(n, P::Translation, k % 2 ? late : all, constant({k % 2 ? 40 : x, y, .05 * k}), constant({x + 1, y + .4, .05 * k}));
    }
    const auto scene = t.open();
    ASSERT_TRUE(scene);
    std::vector<std::int64_t> order;
    for (std::int64_t f = 0; f < 16; ++f) order.push_back(f);
    for (const float contrast : {16.f, 2.f}) {
      std::vector<Picture> want, now;
      const auto same = [&](const char* how, gpu::DeviceOptions options, const std::vector<std::int64_t>& frames, U threads, U window) {
        ASSERT_NO_FATAL_FAILURE(draw(scene, options, {.width = 640, .height = 360, .workers = threads, .window = window, .edges = contrast}, frames, now, lit));
        if (IsSkipped()) return;
        std::string other;
        for (std::size_t k = 0; k < frames.size(); ++k)
          if (now[k] != want[std::size_t(frames[k])]) other += " " + std::to_string(frames[k]);
        EXPECT_EQ(other, "") << how << ", " << edge_group(contrast) << (lit ? ", lit" : "");
      };
      const gpu::DeviceOptions plain = tk::options();
      ASSERT_NO_FATAL_FAILURE(draw(scene, plain, {.width = 640, .height = 360, .edges = contrast}, order, want, lit));
      if (IsSkipped()) return;
      EXPECT_EQ(std::set<Picture>(want.begin(), want.end()).size(), order.size());
      ASSERT_NO_FATAL_FAILURE(same("one at a time", plain, order, 1, 1));
      ASSERT_NO_FATAL_FAILURE(same("backwards", plain, {order.rbegin(), order.rend()}, 0, 0));
      ASSERT_NO_FATAL_FAILURE(same("alone", plain, {13}, 0, 0));
      for (const U pattern : {0x7f7fffffu, ~0u}) {
        gpu::DeviceOptions poisoned = plain;
        poisoned.poison = true, poisoned.poisonPattern = pattern;
        ASSERT_NO_FATAL_FAILURE(same("poisoned", poisoned, order, 0, 0));
      }
    }
  }
}

// A card that hides them, over many outlines that cross its border: a pixel wholly under it shows it alone, one beside it what
// is there without it, and one on its border as much of each as it has of them.
TEST_F(Edges, ACardTakesNoLightFromWhatItHides) {
  const double w = 100.1, h = 60.1;  // half its sides in pixels: a tenth of one more than whole ones
  const auto drawn = [&](bool with, float contrast, Picture& out) {
    Things t;
    t.eye();
    t.domain = S::RadiometricDomain::SceneReferred;
    t.base(t.light(), P::Illuminance, constant({4}));
    for (int k = 0; k < 60; ++k) t.sheet({-7. + .23 * k, -4, 0}, {.11, .013 * (k % 7), 0}, {1.1 - .037 * k, 8, 0}, {.95, .95, .95});
    if (with) {
      const double px = 8 * 2 * std::tan(.5 * 45 * M_PI / 180) / kHeight;  // at z = 1
      const U card = t.group(0, S::Embedding::PlanarInWorld), square = t.path(card, eval::test::unit_square());
      t.base(square, P::FillOpacity, constant({1})), t.base(square, P::StrokeOpacity, constant({0}));
      t.base(square, P::FillColor, constant({1, 0, 0}));
      t.base(card, P::Translation, constant({0, 0, 1})), t.base(card, P::Scale, constant({w * px, h * px, 1}));
    }
    t.t().root = t.frames(1);
    const auto scene = t.open();
    ASSERT_TRUE(scene);
    std::vector<Picture> now;
    ASSERT_NO_FATAL_FAILURE(draw(scene, tk::options(), {.width = kWidth, .height = kHeight, .edges = contrast, .pictures = true}, {0}, now, true));
    if (IsSkipped()) return;
    out = std::move(now[0]);
    keep(out, (with ? "card." : "none.") + edge_group(contrast));
  };
  const auto cover = [](U at, U all, double half) { return std::clamp(half + .5 - std::abs(at + .5 - all / 2.), 0., 1.); };
  for (const float contrast : {16.f, 2.f}) {
    Picture card, none;
    ASSERT_NO_FATAL_FAILURE(drawn(true, contrast, card));
    if (IsSkipped()) return;
    ASSERT_NO_FATAL_FAILURE(drawn(false, contrast, none));
    struct { double most = 0; U x = 0, y = 0, off = 0; } of[3];  // beside the card, on its border and under it
    for (U y = 0; y < kHeight; ++y)
      for (U x = 0; x < kWidth; ++x) {
        const double a = cover(x, kWidth, w) * cover(y, kHeight, h);
        auto& its = of[a == 0 ? 0 : a < 1 ? 1 : 2];
        double by = 0;
        for (U c = 0; c < 3; ++c) {
          const std::size_t at = (std::size_t(y) * kWidth + x) * 4 + c;
          by = std::max(by, std::abs(card[at] - 255 * shown(a * (c == 0) + (1 - a) * light(none[at] / 255.))));
        }
        its.off += by > 8;
        if (by > its.most) its.most = by, its.x = x, its.y = y;
      }
    for (U k = 0; k < 3; ++k) {
      const char* where = std::array{"beside", "on the border of", "under"}[k];
      std::printf("[edges] %-9s %s a card: %u pixels off, at most %.0f of 255 at (%u, %u)\n", edge_group(contrast).c_str(), where, of[k].off, of[k].most, of[k].x, of[k].y);
      EXPECT_EQ(of[k].off, 0u) << where << ", " << edge_group(contrast);
    }
  }
}

}  // namespace
}  // namespace palladion::render::view3d::test
