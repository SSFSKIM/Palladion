// Lamps on layers in the world on a GPU (light.h), against the light worked out here at every pixel.
#include <gtest/gtest.h>

#include "palladion/scene/hashes.h"
#include "planes_scenes.h"

namespace palladion::render::world2d::test {
namespace {

constexpr int kWide = 480, kHigh = 270;
constexpr double kPx = 8. / kHigh;  // a pixel, units
using Place = std::array<double, 3>;
using scene::WorldLamp;
using scene::WorldLight;

/// An opaque rectangle that throws shadows, `far` ahead: x0, y0, x1, y1 of that plane, x to the right and z up.
struct Board {
  std::array<double, 4> box{};
  double far = 0;
  std::uint32_t lamps = 0xFFFFFFFF;
};
/// How much of a lamp is seen from a place past them all, by many points of it.
double seen_past(const WorldLamp& l, std::uint32_t bit, const Place& p, const Place& way, std::span<const Board> boards) {
  const double d = std::hypot(way[0], way[1], way[2]);
  if (boards.empty()) return 1;
  const Place z{way[0] / d, way[1] / d, way[2] / d};
  Place x = std::fabs(z[2]) < .9 ? Place{z[1], -z[0], 0} : Place{0, z[2], -z[1]};
  const double size = std::hypot(x[0], x[1], x[2]);
  for (double& v : x) v /= size;
  const Place y{z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0]};
  constexpr int kMany = 400;
  int past = 0;
  for (int i = 0; i < kMany; ++i) {
    const double r = double(l.radius) * std::sqrt((i + .5) / kMany), a = i * 2.399963229728653;
    Place to;
    for (std::size_t k = 0; k < 3; ++k) to[k] = way[k] + r * (std::cos(a) * x[k] + std::sin(a) * y[k]);
    past += std::ranges::none_of(boards, [&](const Board& b) {
      const double t = (b.far - p[1]) / to[1];
      if (!(b.lamps & bit) || !(t > 1e-6) || (!l.far && t >= 1)) return false;
      const double u = p[0] + t * to[0], v = p[2] + t * to[2];
      return u > b.box[0] && u < b.box[2] && v > b.box[1] && v < b.box[3];
    });
  }
  return double(past) / kMany;
}

/// The light at a place (scene::WorldLight).
Place light_at(const WorldLight& w, const scene::Lit& lit, const Place& n, const Place& p, std::span<const Board> boards = {}) {
  Place out{double(w.fill[0]), double(w.fill[1]), double(w.fill[2])};
  for (std::size_t k = 0; k < w.lamps.size(); ++k) {
    if (!(lit.lamps >> k & 1)) continue;
    const WorldLamp& l = w.lamps[k];
    Place way = l.at;
    if (!l.far)
      for (std::size_t i = 0; i < 3; ++i) way[i] -= p[i];
    const double d = std::hypot(way[0], way[1], way[2]), c = (way[0] * n[0] + way[1] * n[1] + way[2] * n[2]) / d;
    const double falls = l.far || l.reach == 0 ? 1 : 1 / (1 + d * d / (double(l.reach) * double(l.reach)));
    const double share = seen_past(l, 1u << k, p, way, boards);
    for (std::size_t i = 0; i < 3; ++i) out[i] += double(l.colour[i]) * falls * share * (lit.body ? (1 + c) / 2 : std::max(c, 0.));
  }
  return out;
}

struct LightGpu : ::testing::Test {
  static inline std::unique_ptr<Stage> stage;
  void SetUp() override {
    if (!stage) {
      try {
        stage = std::make_unique<Stage>(64);
      } catch (const std::exception& e) {
        if (gpu::testkit::required()) FAIL() << e.what();
        GTEST_SKIP() << e.what();
      }
    }
    PLD_GPU_COMPARES_KERNEL_BYTES(*stage->device);
    stage->forget();
  }
  static void TearDownTestSuite() { stage.reset(); }
  void TearDown() override {
    if (stage) EXPECT_TRUE(gpu::testkit::noErrors(*stage->device));
  }
  static void near(const std::string& what, const Picture& got, const Picture& want, double mean, double high) {
    keep(what + "-got", got), keep(what + "-want", want);
    const Off o = apart(got, want);
    std::printf("%-60s mean %6.3f  99.9%% %6.2f  most %6.1f  contrast %.3f\\n", what.c_str(), o.mean, o.high, o.most, o.contrast);
    EXPECT_LE(o.mean, mean) << what;
    EXPECT_LE(o.high, high) << what;
  }
};

Frame lit_world(std::vector<scene::SeenLayer> layers, WorldLight light, scene::Vec3 background = {}) {
  scene::DescriptionBuilder db;
  scene::View view;
  view.background = background, view.frame_size = {128.f / 9, 8};
  db.view(view);
  for (auto& l : layers) db.world_layer(std::move(l));
  db.world_light(std::move(light));
  db.overlay_step({});
  return db.finish();
}
/// The frame at `far` in the world: x to the right, y ahead, z up, the eye at (0, 0, 1.5), 20 units before the frame's plane.
scene::Lit::Plane upright(double far) { return {{{{far / 20, 0, 0}, {0, 0, far / 20}, {0, far, 1.5}}}, {0, -1, 0}}; }
Content white() { return scene::make_picture_content({box(-20, -20, 20, 20, {1, 1, 1, 1}), box(-20, -20, -19.9f, -19.9f, {.99f, 1, 1, 1})}); }

const WorldLight kRoom{{.1f, .12f, .2f}, {{false, {1, 5.7, 2.2}, {1, .7f, .4f}, 1.7f}, {true, {-.3, -.8, .52}, {.2f, .3f, .6f}, 0}, {false, {-1.5, 9, 1}, {.5f, .5f, .5f}, 0}}};
WorldLight room() {
  WorldLight w = kRoom;
  auto& a = w.lamps[1].at;
  const double s = std::hypot(a[0], a[1], a[2]);
  for (double& v : a) v /= s;
  return w;
}

TEST_F(LightGpu, ALayerHasTheLampsLightAtEveryPixel) {
  const WorldLight w = room();
  const Affine2d m{.8, .3, -.3, .8, .4, -.2};
  for (const bool body : {false, true})
    for (const bool kept : {false, true})
      for (const double far : {6., 5.71}) {  // the second just behind the lamp, which lights a small place of it
        // The layer's space is turned in the frame, and its plane goes with it.
        const auto p = upright(far);
        scene::Lit lit{5u | 2u * body, body, scene::Lit::Plane{{}, p.toward}};
        for (std::size_t k = 0; k < 3; ++k) {
          lit.plane->place[0][k] = p.place[0][k] * m[0] + p.place[1][k] * m[1];
          lit.plane->place[1][k] = p.place[0][k] * m[2] + p.place[1][k] * m[3];
          lit.plane->place[2][k] = p.place[0][k] * m[4] + p.place[1][k] * m[5] + p.place[2][k];
        }
        auto l = kept ? standing(white(), {m}) : changing(white(), {m});
        l.lit = lit;
        Picture want{kWide, kHigh, std::vector<float>(std::size_t(kWide) * kHigh * 4, 1.f), {}};
        for (int y = 0; y < kHigh; ++y)
          for (int x = 0; x < kWide; ++x) {
            const double u = (x + .5 - kWide / 2.) * kPx, v = (kHigh / 2. - y - .5) * kPx;
            Place at;
            for (std::size_t k = 0; k < 3; ++k) at[k] = p.place[0][k] * u + p.place[1][k] * v + p.place[2][k];
            const Place c = light_at(w, lit, p.toward, at);
            for (std::size_t k = 0; k < 3; ++k) want(x, y)[k] = float(c[k]);
          }
        near(std::string(kept ? "kept" : "drawn") + (body ? ", a body, " : ", a surface, ") + std::to_string(far).substr(0, 4), stage->draw(lit_world({l}, w), kWide, kHigh), want, .3, 1.01);
      }
}

TEST_F(LightGpu, TheLensSpreadsWhatIsLit) {
  const auto marks = drawing(4, 7, 4, float(kPx), true);
  for (const float disc : {1.1f, 3.f, 9.f, 40.f})
    for (const auto& [kept, lit] : {std::pair{false, false}, {false, true}, {true, false}, {true, true}}) {
      const WorldLight w = lit ? room() : WorldLight{{1, 1, 1}, {}};  // the second beside what the lens does without light
      auto l = kept ? standing(marks, {{1, 0, 0, 1, .011, .004}}, 20, disc * float(kPx)) : changing(marks, {{1, 0, 0, 1, .011, .004}}, disc * float(kPx));
      l.lit = scene::Lit{lit ? 7u : 0u, false, upright(5.72)};
      Picture sum;
      const int n = disc < 5 ? 100 : 400;
      for (int i = 0; i < n; ++i) {
        const double r = .5 * std::sqrt((i + .5) / n) * double(disc) * kPx, a = i * 2.399963229728653;
        auto one = l;
        one.blur = 0, one.seen[0].transform[4] += r * std::cos(a), one.seen[0].transform[5] += r * std::sin(a);
        const Picture p = stage->draw(lit_world({one}, w), kWide, kHigh);
        if (sum.at.empty()) sum = p;
        else
          for (std::size_t k = 0; k < sum.at.size(); ++k) sum.at[k] += p.at[k];
      }
      for (float& v : sum.at) v /= float(n);
      near(std::string(kept ? "kept" : "drawn") + (lit ? ", lit" : "") + ", a disc of " + std::to_string(disc).substr(0, 3), stage->draw(lit_world({l}, w), kWide, kHigh), sum, 1, disc < 5 ? 25 : 8);
    }
}

TEST_F(LightGpu, WhatMovesTakesTheLightWithIt) {
  const WorldLight w = room();
  const auto marks = drawing(4, 7, 4, float(kPx), false);
  for (const double px : {1.5, 12., 60.})
    for (const float disc : {0.f, 6.f}) {
      std::vector<Affine2d> m;
      for (const double t : {-.5, 0., .5}) m.push_back({1, 0, 0, 1, px * t * kPx, .2 * px * t * kPx});
      auto ground = standing(drawing(3, 9, 6, float(kPx), true), {{1, 0, 0, 1, 0, 0}}), l = standing(marks, m, 20, disc * float(kPx));
      ground.lit = scene::Lit{7, false, upright(6)}, l.lit = scene::Lit{7, true, upright(5.72)};
      const Frame f = lit_world({ground, l}, w);
      near(std::to_string(px).substr(0, 4) + " px, a disc of " + std::to_string(disc).substr(0, 3), stage->draw(f, kWide, kHigh), stage->draw(f, kWide, kHigh, true), 1, 6);
    }
}

TEST_F(LightGpu, WhatStandsInTheWayThrowsItsShadow) {
  WorldLight w{{.1f, .12f, .2f}, {{false, {1, 3.7, 2.2}, {1, .7f, .4f}, 2.5f, .06f}, {true, {-.3, -.8, .52}, {.3f, .45f, .9f}, 0, .02f}}};
  auto& a = w.lamps[1].at;
  const double s = std::hypot(a[0], a[1], a[2]);
  for (double& v : a) v /= s;
  const std::vector<std::pair<std::string, std::vector<Board>>> cases{
      {"a board", {{{-.4, .8, .5, 1.7}, 5}}},
      {"thin bars", {{{-1, 1.2, 2, 1.215}, 5}, {{.4, .2, .42, 2.4}, 5.2}}},
      // Two leaves that overlap, one behind the other: what a product of both would let through.
      {"a shutter", {{{-3, -1, .55, 4}, 4.9}, {{.5, -1, 3, 4}, 5.1}}},
      {"a gap", {{{-3, -1, .5, 4}, 4.9}, {{.55, -1, 3, 4}, 5}}},
      {"for one lamp alone", {{{-.4, .8, .5, 1.7}, 5, 2}}}};
  for (const auto& [name, boards] : cases)
    for (const int way : {0, 1, 2}) {  // a picture that keeps, one that a layer has kept, and one drawn for the frame
      if (way && name != "a board") continue;
      w.casters.clear();
      for (const Board& b : boards) {
        const Content c = scene::make_picture_content({box(float(b.box[0]), float(b.box[1]), float(b.box[2]), float(b.box[3]), {.2f, .3f, 1, 1})});
        scene::WorldCaster x;
        x.content = way == 1 ? standing(c, {{1, 0, 0, 1, 0, 0}}).content : scene::own_overlay_step(c->draws, c->groups);
        if (way == 0) x.picture = c;
        x.place = {1, 0, 0, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, b.far, 0, 1};
        x.lamps = b.lamps & 3;
        w.casters.push_back(std::move(x));
      }
      auto wall = standing(white(), {{1, 0, 0, 1, 0, 0}});
      wall.lit = scene::Lit{3, false, upright(6)};
      Picture want{kWide, kHigh, std::vector<float>(std::size_t(kWide) * kHigh * 4, 1.f), {}};
      for (int y = 0; y < kHigh; ++y)
        for (int x = 0; x < kWide; ++x) {
          const Place c = light_at(w, *wall.lit, {0, -1, 0}, {(x + .5 - kWide / 2.) * kPx * .3, 6, (kHigh / 2. - y - .5) * kPx * .3 + 1.5}, boards);
          for (std::size_t k = 0; k < 3; ++k) want(x, y)[k] = float(c[k]);
        }
      // Edges sharper than a pixel's, all of them: a parabola's instead of a disc's, a tenth of what the edge steps by at the most.
      near(name + ", " + std::to_string(way), stage->draw(lit_world({wall}, w), kWide, kHigh), want, .3, 12);
    }
}

/// The same with its layers on planes lit, all by all lamps.
Frame with_light(const Frame& of, const WorldLight& w, bool body = false) {
  auto d = std::make_shared<scene::FrameDescription>(*of);
  auto s = std::make_shared<scene::Scene3>(*of->scene3);
  for (auto& c : s->cards)
    if (c.layer) c.layer->lit = scene::Lit{(1u << w.lamps.size()) - 1, body, {}};
  for (std::size_t k = 0; k < 3; ++k) s->origin[k] = (k == 2 ? 20 : 0) + double(d->view->steps[0].view_from_world[12 + k]);  // of an eye that isn't turned
  s->hash = scene::scene3_hash(*s);
  d->scene3 = s, d->world_light = std::make_shared<const WorldLight>(w);
  d->digest = scene::digest_with(scene::sections_digest(d->view->hash, s->hash, std::array{d->overlay[0]->hash}, nullptr, d->view->look, d->effects, d->world, d->finish.get(), d->above_white), w);
  return d;
}
TEST_F(LightGpu, WhatLiesOnAPlaneHasItsLight) {
  // As world_scene.h has it: x to the right, y up, the eye at (0, 0, 20) and the frame's plane at z = 0.
  WorldLight w{{.1f, .12f, .2f}, {{false, {1, -.4, 9}, {1, .7f, .4f}, 1.7f}, {true, {0, 1, 0}, {.1f, .15f, .3f}, 0}}};
  const Filmed film({"", [](Town& t) {
                       const auto floor = t.floor();
                       t.box(floor, 0, 24, 90, 60, {1, 1, 1});
                       t.box(t.lies(floor), 1, 4, 3, 3, {.5, .5, .5});
                     }});
  stage->resources = film.resources();
  const Frame plain = film.described();
  ASSERT_EQ(plain->scene3->cards.size(), 2u);
  const Picture before = stage->draw(plain, kWide, kHigh), got = stage->draw(with_light(plain, w), kWide, kHigh);
  Picture want = before;
  for (int y = 0; y < kHigh; ++y)
    for (int x = 0; x < kWide; ++x) {
      const double u = (x + .5 - kWide / 2.) * kPx, v = (kHigh / 2. - y - .5) * kPx;
      const double t = -1.5 / v;
      const Place at{t * u, -1.5, 20 - 20 * t};
      if (v >= 0 || before(x, y)[0] < .1f) continue;
      bool edge = false;  // a pixel that shows two things
      for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) edge = edge || std::abs(before(std::clamp(x + dx, 0, kWide - 1), std::clamp(y + dy, 0, kHigh - 1))[0] - before(x, y)[0]) > .02f;
      if (edge) {
        std::copy_n(got(x, y), 4, want(x, y));
        continue;
      }
      const Place c = light_at(w, {3, false, {}}, {0, 1, 0}, at);
      for (std::size_t k = 0; k < 3; ++k) want(x, y)[k] *= float(c[k]);
    }
  near("a floor", got, want, .3, 6);
}

}  // namespace
}  // namespace palladion::render::world2d::test
