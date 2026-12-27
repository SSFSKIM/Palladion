// Strands (package.fbs Lines.strand) as a film draws them: that a white one in a white sky is white, as energy has it; how much of a lamp's light is left behind
// them; and that a frame is the same whenever it is drawn.
#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <random>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/testkit.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/scene/frame_program.h"
#include "table_build.h"

namespace palladion::render::source::test {
namespace {

using namespace std::chrono_literals;
namespace S = schema;
using P = S::PropertyId;
using U = std::uint32_t;
using D3 = std::array<double, 3>;
using eval::test::constant;
using Kind = S::ColumnKind;
constexpr double kPi = std::numbers::pi;
double linear(double e) { return e <= .04045 ? e / 12.92 : std::pow((e + .055) / 1.055, 2.4); }

/// Strands of `each` points: three numbers a place, a full width and the way out of what they grow from, or nothing.
struct Coat {
  U each = 2;
  std::vector<float> places, widths, ground;
  D3 color{1, 1, 1};
  double roughness = .3, specular = 1;
  bool casts = false;
};
/// A square plate that faces the camera, white and dull.
struct Plate { D3 middle; double half; };
struct Shot {
  std::vector<Coat> coats;
  std::vector<Plate> plates;
  double sky = 0;    // white, from all sides alike
  D3 sun{};          // the way that it shines
  double lux = 0;
  double eye = 9, turns = 0;  // how far the camera is, and how far aside it goes in a frame
  U width = 320, height = 180;
};

struct Drawing : eval::test::Rows {
  explicit Drawing(const Shot& s) {
    t().root = frames(4);
    pkg->composition->frame_size = std::make_unique<S::Vec2>(8.0 * s.width / s.height, 8.0);
    pkg->composition->background = std::make_unique<S::Vec3>(0, 0, 0);
    const U cam = camera();
    if (s.turns == 0) base(cam, P::Translation, constant({0, 0, s.eye}));
    else tween(cam, P::Translation, frames(1), constant({0, 0, s.eye}), constant({s.turns, 0, s.eye}));
    base(cam, P::VerticalFov, constant({.9}));
    for (const Plate& p : s.plates) {
      const U n = mesh(0);
      const double x = p.middle[0], y = p.middle[1], z = p.middle[2], h = p.half;
      resources.back() = eval::test::mesh_data({x - h, y - h, z, x + h, y - h, z, x + h, y + h, z, x - h, y + h, z}, {0, 1, 2, 0, 2, 3});
      base(n, P::BaseColor, constant({1, 1, 1})), base(n, P::Roughness, constant({1})), base(n, P::Specular, constant({0}));
    }
    if (s.sky > 0) {
      const U n = light(0, S::LightKind::Sky);
      for (const P side : {P::LightColor, P::HorizonColor, P::GroundColor}) base(n, side, constant({1, 1, 1}));
      base(n, P::Illuminance, constant({s.sky}));
      pkg->composition->nodes[n]->kind.AsLight()->casts_shadows = true;
    }
    if (s.lux > 0) {
      const U n = light();
      pkg->composition->nodes[n]->kind.AsLight()->casts_shadows = true;
      base(n, P::Illuminance, constant({s.lux}));
      const double size = std::sqrt(s.sun[0] * s.sun[0] + s.sun[1] * s.sun[1] + s.sun[2] * s.sun[2]);  // it shines along its -z
      const D3 d{s.sun[0] / size, s.sun[1] / size, s.sun[2] / size};
      const double w = 1 - d[2], a = -d[1], b = d[0], one = std::sqrt(w * w + a * a + b * b);  // from -z onto it, by the shortest turn
      base(n, P::Rotation, constant({-a / one * -1, -b / one, 0, w / one}));
    }
    for (const Coat& c : s.coats) {
      const U rows = U(c.widths.size()), t = table(rows);
      constants(t, "at", Kind::Place, 3, c.places), constants(t, "w", Kind::Number, 1, c.widths);
      const U line = lines(t, 0);
      S::LinesT& k = of_lines(line);
      k.strand = c.each, k.width_in = S::LineWidth::Space, k.width = 1, k.casts_shadows = c.casts;
      if (!c.ground.empty()) constants(t, "ground", Kind::Place, 3, c.ground), k.ground = 2;
      base(line, P::StrokeWidth, constant({1})), base(line, P::BaseColor, constant({c.color[0], c.color[1], c.color[2]}));
      base(line, P::Roughness, constant({c.roughness})), base(line, P::Specular, constant({c.specular}));
    }
  }
};

class StrandsOnTheGpu : public ::testing::Test {
 protected:
  static void SetUpTestSuite() {
    gpu::DeviceOptions options;
    options.rays = true;
    device = gpu::testkit::open(options).release();
  }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device) {
      if (gpu::testkit::required()) FAIL() << "no device";
      GTEST_SKIP() << "no device";
    }
    if (device->deviceClass() != gpu::DeviceClass::VulkanCore || !device->facts().rays.enabled) GTEST_SKIP() << "drawn on Vulkan with rays alone so far";
  }
  /// The first frame, in RGB of 8 bits.
  static void draw(const Shot& s, std::vector<std::uint8_t>& out) {
    Drawing drawing(s);
    ir::Diagnostics d;
    std::shared_ptr<const scene::OpenedScene> scene;
    if (auto package = daemon::jobs::build_package(drawing.wire(), d)) scene = scene::OpenedScene::open(std::move(package->file), d);
    ASSERT_TRUE(scene) << eval::test::messages(d);
    const auto workers = std::make_shared<SceneWorkers>(scene);
    Parts parts;
    parts.rays = parts.lit = parts.two_views = true;
    auto registry = make_registry(device->deviceClass(), parts);
    if (workers->brought.rows) registry = add_rows(*registry, workers->brought.rows);
    const auto preset = make_preset("preview", *registry, *device, [&](S::PresetT& p) {
      p.settings->output_width = s.width, p.settings->output_height = s.height;
      p.settings->shutter_steps = 8, p.settings->shutter_angle = 180;
    });
    const std::uint64_t errors = device->errorCount();
    loop::Engine engine(*device, {});
    const std::vector<std::int64_t> frames{0};
    loop::EngineJob job;
    job.registry = registry, job.preset = preset;
    job.pipelines = begin_pipelines(*registry, *preset, *device);
    job.renderEpoch = render_epoch({}, *registry, *device);
    const auto source = std::make_shared<PackageSource>(workers, frames, registry, preset, engine.residents(), graph::TodayRoots{{graph::OutputKind::Rgba8}, false, false, true});
    job.spec.id = 1;
    job.spec.streams.push_back({source->positions(), 0});
    job.source = source;
    media::LoopRawSinkOptions raw;
    raw.format = {s.width, s.height, {30, 1}};
    raw.deliver = [&](U, std::span<const std::uint8_t> bytes) { return out.assign(bytes.begin(), bytes.end()), true; };
    std::string why;
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
    ASSERT_TRUE(job.sinks.back()) << why;
    engine.add(std::move(job));
    ASSERT_TRUE(engine.wait(1, 1800s) && engine.settle(900s)) << "the job did not end";
    for (const gpu::Incident& i : device->errors(errors).incidents) ADD_FAILURE() << i.codeName << ": " << i.text;
    ASSERT_EQ(engine.failure(1), loop::Failure::None) << engine.failureText(1);
    ASSERT_EQ(out.size() % (std::size_t(s.width) * s.height), 0u);
    ASSERT_FALSE(out.empty());
    if (const char* dir = std::getenv("PLD_STRANDS_PICTURES")) {
      const std::size_t channels = out.size() / (std::size_t(s.width) * s.height);
      std::FILE* f = std::fopen((std::string(dir) + "/" + ::testing::UnitTest::GetInstance()->current_test_info()->name() + "." + std::to_string(drawn++) + ".ppm").c_str(), "wb");
      std::fprintf(f, "P6\n%u %u\n255\n", s.width, s.height);
      for (std::size_t i = 0; i < out.size(); i += channels) std::fwrite(out.data() + i, 1, 3, f);
      std::fclose(f);
    }
  }
  /// The mean of a square of the picture round what the camera sees at a place, `half` px to each side, as light: 0 to 1, by the green.
  static double about(const Shot& s, const std::vector<std::uint8_t>& got, const D3& at, int half) {
    const std::size_t channels = got.size() / (std::size_t(s.width) * s.height);
    const double f = s.height / 2. / std::tan(.45), z = s.eye - at[2];
    const int x0 = int(s.width / 2. + at[0] * f / z), y0 = int(s.height / 2. - at[1] * f / z);
    double sum = 0;
    for (int y = y0 - half; y <= y0 + half; ++y)
      for (int x = x0 - half; x <= x0 + half; ++x) sum += linear(got.at((std::size_t(y) * s.width + std::size_t(x)) * channels + 1) / 255.);
    return sum / ((2 * half + 1) * (2 * half + 1));
  }
  static inline gpu::Device* device = nullptr;
  static inline int drawn = 0;
};

/// A ball of a metre and more that strands stand on, leaning any way, so dense that nobody sees through them.
Coat ball(U strands, double wide, U each = 5) {
  std::mt19937 rng(3);
  std::normal_distribution<double> n(0, 1);
  std::uniform_real_distribution<double> u(0, 1);
  Coat c;
  c.each = each;
  for (U i = 0; i < strands; ++i) {
    D3 d{n(rng), n(rng), n(rng)}, lean{n(rng), n(rng), n(rng)};
    const double size = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]), tall = .2 + .2 * u(rng);
    for (double& x : d) x /= size;
    for (U k = 0; k < each; ++k) {
      const double t = double(k) / (each - 1);
      for (int a = 0; a < 3; ++a) c.places.push_back(float(d[a] * (1 + tall * t) + lean[a] * .1 * t * t)), c.ground.push_back(float(d[a] * 2));
      c.widths.push_back(float(wide));
    }
  }
  return c;
}

TEST_F(StrandsOnTheGpu, WhiteOnesInAWhiteSkyAreWhite) {
  Shot s;
  s.coats = {ball(120000, .006)}, s.plates = {{{3.6, 0, 0}, .8}}, s.sky = 1;
  std::vector<std::uint8_t> got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  const double plate = about(s, got, {3.6, 0, 0}, 6);
  EXPECT_GT(plate, .05);
  for (const D3& at : {D3{0, 0, 1.2}, D3{.6, 0, 1}, D3{-.6, .5, .9}, D3{0, -.9, .8}}) EXPECT_NEAR(about(s, got, at, 5) / plate, 1, .08) << at[0] << ' ' << at[1];
}

TEST_F(StrandsOnTheGpu, SoAreThoseOfAWideMeadow) {
  // As wide as forty times its height: its cells are flat (BodyHead::per).
  std::mt19937 rng(5);
  std::uniform_real_distribution<double> u(-1, 1);
  Coat c;
  c.each = 4;
  for (U i = 0; i < 400000; ++i) {
    const double x = 6 * u(rng), y = 6 * u(rng), tall = .2 + .1 * u(rng), a = .15 * u(rng), b = .15 * u(rng);
    for (U k = 0; k < c.each; ++k) {
      const double t = double(k) / (c.each - 1);
      for (const double v : {x + a * t * t, y + b * t * t, tall * t}) c.places.push_back(float(v));
      for (const double v : {0., 0., 1.}) c.ground.push_back(float(v));
      c.widths.push_back(.01f);
    }
  }
  Shot s;
  s.coats = {c}, s.plates = {{{0, 0, 1.5}, .4}}, s.sky = 1;
  std::vector<std::uint8_t> got;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  const double plate = about(s, got, {0, 0, 1.5}, 6);
  EXPECT_GT(plate, .05);
  for (const D3& at : {D3{3, 0, .2}, D3{-3, 1, .2}, D3{0, 2.5, .2}, D3{4, -2.5, .2}}) EXPECT_NEAR(about(s, got, at, 6) / plate, 1, .1) << at[0] << ' ' << at[1];
}

TEST_F(StrandsOnTheGpu, ALampIsAsDarkBehindThemAsTheyCover) {
  // Black ones that lie flat, every way alike, in a sheet over a plate; the sun comes over the camera's shoulder at 45 degrees, so that their shade lies beside them.
  std::mt19937 rng(4);
  std::uniform_real_distribution<double> u(0, 1);
  constexpr U kMany = 60000;
  constexpr double kLong = .2, kWide = .0012, kHalf = 1.2, kUp = 2.4;
  Coat c;
  c.color = {0, 0, 0}, c.specular = 0, c.casts = true;
  for (U i = 0; i < kMany; ++i) {
    const double a = 2 * kPi * u(rng), x = kHalf * (2 * u(rng) - 1) - 2.4, y = kHalf * (2 * u(rng) - 1), z = kUp + .1 * u(rng);
    for (const double e : {-.5, .5}) {
      for (const double v : {x + e * kLong * std::cos(a), y + e * kLong * std::sin(a), z}) c.places.push_back(float(v));
      c.widths.push_back(float(kWide));
    }
  }
  Shot s;
  s.coats = {c}, s.plates = {{{0, 0, 0}, 4}}, s.lux = 3, s.sun = {1, 0, -1};
  // How much of the light they stop: each as wide as it is across the light's way, over the sheet as that sees it.
  double seen = 0;
  for (int k = 0; k < 64; ++k) seen += std::sqrt(1 - .5 * std::pow(std::cos(kPi * (k + .5) / 64), 2)) / 64;
  const double through = std::exp(-kLong * kMany * kWide / (4 * kHalf * kHalf) * seen * std::sqrt(2.));
  std::vector<std::uint8_t> got, plain;
  ASSERT_NO_FATAL_FAILURE(draw(s, got));
  const D3 behind{0, 0, 0}, beside{3, 0, 0};
  for (float& x : s.coats[0].places) x += 200;  // out of sight
  s.lux *= through;
  ASSERT_NO_FATAL_FAILURE(draw(s, plain));
  EXPECT_NEAR(about(s, got, behind, 8) / about(s, plain, behind, 8), 1, .06) << "of which " << through << " is to come through";
  EXPECT_GT(about(s, got, beside, 4), about(s, plain, beside, 4));
}

TEST_F(StrandsOnTheGpu, AFrameIsTheSameWheneverItIsDrawn) {
  Shot s;
  s.coats = {ball(40000, .008)}, s.plates = {{{0, 0, -1.5}, 3}}, s.sky = .3, s.lux = 2, s.sun = {1, -.6, -1}, s.turns = .3;
  s.coats[0].casts = true, s.coats[0].color = {.4, .2, .1};
  std::vector<std::uint8_t> one, two;
  ASSERT_NO_FATAL_FAILURE(draw(s, one));
  ASSERT_NO_FATAL_FAILURE(draw(s, two));
  EXPECT_EQ(one, two);
}

}  // namespace
}  // namespace palladion::render::source::test
