// Copies of flat pictures that let light through and whose author's shader says what they show (strokes of paint): laid over a frame
// with one answer for each of their texels (engine.crowd.marks), held against the same shutter drawn at 64 moments, the shader asked
// at each. How far the usual eight are from those says how near is near enough.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "drawn_frames.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/view3d/crowd.h"
#include "scene_build.h"
#include "table_build.h"

namespace palladion::render::source::test {
namespace {

using P = schema::PropertyId;
using U = std::uint32_t;
using eval::test::constant;
using eval::test::Kind;

constexpr U kWide = 320, kHigh = 180, kParts = 8;

const std::string kLook = R"(import palladion.shader;
// Bristles across it, and thinner towards its sides.
float covers(float2 uv) {
    const float2 off = abs(uv - 0.5) * 2.0;
    return saturate((1.0 - off.x) * 4.0) * saturate((1.0 - off.y) * 3.0) * (0.6 + 0.4 * sin(uv.y * 31.0 + 3.0 * sin(uv.x * 5.0)));
}
struct Stroke : IPaintedSurface {
    struct Params { float3 ink; float share; };
    static const uint reads = kReadsUv;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        return shown(p.ink * (0.75 + 0.25 * sin(at.uv.x * 12.0))).withOpacity(p.share * covers(at.uv));
    }
};
struct Spark : IPaintedSurface {
    struct Params { float3 ink; float share; };
    static const uint reads = kReadsUv;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return asLight(0.4 * p.ink).withOpacity(p.share * covers(at.uv)); }
};
// One light for all of it, that of its middle.
struct Daub : ILitAtPlace {
    struct Params { float3 ink; float share; };
    static const uint reads = kReadsUv;
    static const uint lamps = 1u;
    static LightPlace place(Params p, PlacePoint at) {
        LightPlace o;
        o.own = 0.0, o.normal = at.normal, o.clear = 0.0;
        return o;
    }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float lit = light.lamps[0].arrives.value * (0.4 + 0.6 * light.lamps[0].facing.value);
        return shown(lerp(0.15 * p.ink.zxy, p.ink, lit)).withOpacity(p.share * covers(at.uv));
    }
};
// It looks at the light of its own points, which its texels are not told.
struct Shaded : IPaintedSurface {
    struct Params { float3 ink; float share; };
    static const uint reads = kReadsUv;
    static const uint lamps = 1u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(p.ink * light.lamps[0].arrives.value).withOpacity(p.share * covers(at.uv)); }
};
)";

struct Ask {
  std::vector<std::string> looks{"Stroke"};  // a child each, which the rows show in turn
  bool moves = true;
  bool shade = false;  // a sheet between the lamp and half of them
  bool bar = false;    // something opaque goes by among them
  U rows = 60;
};

// Strokes that lie about, each going its way and turning, in the part `part` of `parts` of the frame's shutter.
struct Flight : eval::test::Rows {
  std::shared_ptr<const scene::OpenedScene> open(const Ask& ask, U part, U parts) {
    t().root = frames(2);
    base(camera(), P::Translation, constant({0, 0, 7}));
    const U lamp = light(0, schema::LightKind::Rectangle);
    auto& panel = *pkg->composition->nodes[lamp]->kind.AsLight();
    panel.width = panel.height = 0.4, panel.casts_shadows = ask.shade;
    base(lamp, P::Power, constant({120})), base(lamp, P::LightColor, constant({1, 1, 1})), base(lamp, P::Translation, constant({0.4, 0.3, 5}));
    // From 0 to 1 over the shutter of the first frame, at 30 a second.
    const eval::E when = ask.moves ? (b.time() * 30. + double(part)) / double(parts) : b.constant(0.5);

    std::mt19937 random(7);
    const auto any = [&](double from, double to) { return from + (to - from) * double(random() >> 8) / double(1u << 24); };
    const U of = table(ask.rows);
    const auto numbers = [&](const char* name, std::uint8_t width, auto&& value) {
      std::vector<float> all;
      for (U k = 0; k < ask.rows; ++k)
        for (U c = 0; c < width; ++c) all.push_back(float(value(k, c)));
      constants(of, name, Kind::Number, width, all);
      return U(this->of(of).columns.size() - 1);
    };
    const U start = numbers("start", 3, [&](U, U c) { return c == 0 ? any(-3, 3) : c == 1 ? any(-1.6, 1.6) : any(-1, 2); });
    const U way = numbers("way", 3, [&](U, U c) { return c == 2 ? any(-.2, .2) : any(-.5, .5); });
    const U roll = numbers("roll", 3, [&](U, U c) { return c == 0 ? any(0, 6.28) : c == 1 ? any(-.6, .6) : any(-.9, .9); });
    const U size = numbers("size", 1, [&](U, U) { return any(.2, .5); });
    const U ink = numbers("ink", 3, [&](U, U) { return any(.05, .95); });
    const U share = numbers("share", 1, [&](U, U) { return any(.4, 1); });
    const U which = numbers("which", 1, [&](U k, U) { return double(k % ask.looks.size()); });
    const auto at = [&](U c) { return b.column(reads(of, start, c)) + b.column(reads(of, way, c)) * when; };
    schema::CopiesT c;
    c.table = of, c.size = size, c.which = which;
    c.place = U(this->of(of).columns.size());
    formula(of, "place", {at(0), at(1), at(2)}, Kind::Place);
    const auto half = .5 * (b.column(reads(of, roll, 0)) + b.column(reads(of, roll, 1)) * when), lean = .5 * b.column(reads(of, roll, 2));
    c.turn = U(this->of(of).columns.size());
    formula(of, "turn", {cos(half) * sin(lean), sin(half) * sin(lean), sin(half) * cos(lean), cos(half) * cos(lean)}, Kind::Turn);
    schema::NodeKindUnion kind;
    kind.Set(std::move(c));
    const U copies = add(std::move(kind), 0, "Copies");
    for (const std::string& look : ask.looks) {
      const U shader = this->shader(schema::ShaderPoint::PaintedSurface, look, kLook);
      if (look == "Daub" || look == "Shaded") shader_of(shader).lamps = {lamp};
      const auto by_row = [&](const char* field, U column, U width) {
        const U v = shader_value(shader, field, std::vector<double>(width, 0));
        pkg->composition->nodes[v]->properties.clear();
        std::vector<U> out;
        for (U k = 0; k < width; ++k) out.push_back(b.column(reads(of, column, k)).id);
        while (out.size() < 4) out.push_back(b.constant(0).id);
        base(v, P::ShaderElement, eval::test::expr(out));
      };
      by_row("ink", ink, 3), by_row("share", share, 1);
      const U n = flat(copies, {-1, -.4, 0, 1, -.4, 0, 1, .4, 0, -1, .4, 0});
      auto& card = *pkg->composition->nodes[n]->kind.AsSurface();
      card.shader = shader, card.casts_shadows = false, card.double_sided = true;
    }
    if (ask.shade) flat(0, {-6, -6, 2.6, .1, -6, 2.6, .1, 6, 2.6, -6, 6, 2.6});
    if (ask.bar) {
      const U bar = flat(0, {-.15, -3, 0, .15, -3, 0, .15, 3, 0, -.15, 3, 0});
      base(bar, P::Translation, eval::test::expr({(-1. + 1.2 * when).id, b.constant(0).id, b.constant(.6).id, b.constant(0).id}));
      base(bar, P::BaseColor, constant({.1, .5, .2}));
    }
    base(flat(0, {-8, -5, -1.6, 8, -5, -1.6, 8, 5, -1.6, -8, 5, -1.6}), P::BaseColor, constant({.3, .3, .35}));

    ir::Diagnostics d;
    std::shared_ptr<const scene::OpenedScene> out;
    if (auto package = daemon::jobs::build_package(wire(), d)) out = scene::OpenedScene::open(std::move(package->file), d);
    EXPECT_TRUE(out) << eval::test::messages(d);
    return out;
  }
  U flat(U parent, std::vector<double> corners) {
    schema::MeshDataT m;
    m.positions = std::move(corners), m.indices = {0, 1, 2, 0, 2, 3}, m.uvs = {0, 0, 1, 0, 1, 1, 0, 1};
    flatbuffers::FlatBufferBuilder fb;
    fb.ForceDefaults(true);
    const U n = mesh(parent);
    resources.back() = eval::test::finish(fb, schema::MeshData::Pack(fb, &m));
    return n;
  }
};

double light(double code) { return code <= .04045 ? code / 12.92 : std::pow((code + .055) / 1.055, 2.4); }
double code(double light) { return light <= .0031308 ? 12.92 * light : 1.055 * std::pow(light, 1 / 2.4) - .055; }

class PaintedCopies : public ::testing::Test {
 protected:
  static void SetUpTestSuite() {
    gpu::DeviceOptions options = gpu::testkit::options();
    options.rays = true;  // for the shadows, where it has them
    device = gpu::testkit::open(options).release();
  }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device) GTEST_SKIP() << "no device";
    if (device->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on Vulkan alone so far";
  }

  // In codes.
  using Picture = std::vector<double>;
  static void draw(const Ask& ask, U part, U parts, U steps, bool two_views, Picture& out) {
    const auto scene = Flight().open(ask, part, parts);
    ASSERT_TRUE(scene);
    Pictures all;
    ASSERT_NO_FATAL_FAILURE(draw_frames(*device, scene, {.width = kWide, .height = kHigh, .steps = steps, .two_views = two_views}, all));
    ASSERT_EQ(all.size(), 1u);
    out.assign(all[0].begin(), all[0].end());
  }
  /// The mean of 64 moments of the shutter.
  static void draw_truth(const Ask& ask, Picture& out) {
    std::vector<double> sum;
    for (U k = 0; k < kParts; ++k) {
      Picture part;
      ASSERT_NO_FATAL_FAILURE(draw(ask, k, kParts, 8, false, part));
      sum.resize(part.size());
      for (std::size_t i = 0; i < part.size(); ++i) sum[i] += light(part[i] / 255) / kParts;
    }
    out.clear();
    for (const double v : sum) out.push_back(255 * code(v));
  }
  static double rms(const Picture& a, const Picture& b) {
    double sum = 0;
    for (std::size_t k = 0; k < a.size(); ++k) sum += (a[k] - b[k]) * (a[k] - b[k]);
    return a.size() == b.size() ? std::sqrt(sum / double(a.size()) * 4 / 3) : 999;  // its opacity is the same everywhere
  }
  /// How the frame that a film shows is described: how many copies stand apart from its view, of all.
  static std::pair<U, U> apart_in(const Ask& ask) {
    const auto scene = Flight().open(ask, 0, 1);
    const auto workers = std::make_shared<SceneWorkers>(scene);
    Parts parts;
    parts.rays = device->facts().rays.enabled, parts.two_views = true;
    auto registry = make_registry(device->deviceClass(), parts);
    registry = add_rows(*add_shaders(*registry, workers->brought.shaders), workers->brought.rows);
    const auto preset = make_preset("preview", *registry, *device, [](schema::PresetT& p) {
      p.settings->output_width = kWide, p.settings->output_height = kHigh, p.settings->shutter_steps = 8, p.settings->shutter_angle = 360;
    });
    loop::Engine engine(*device, {});
    graph::TodayRoots roots{{graph::OutputKind::Rgba8}, false, false, true};
    PackageSource source(workers, {0}, registry, preset, engine.residents(), roots);
    const auto described = source.describe(0, 0);
    EXPECT_TRUE(described && described->refusal.empty()) << (described ? described->refusal : "nothing");
    std::pair<U, U> out{};
    if (!described || described->contexts.empty()) return out;
    described->contexts[0]->description->scene3->each_draw([&](U, const scene::Draw3& d) {
      if (d.copied) ++out.second, out.first += d.apart();
    });
    return out;
  }
  /// `slack`: how much further from the 64 moments than the eight of today they may be, at most.
  static void expect_as_near(const Ask& ask, double slack = 1.15) {
    const auto [apart, all] = apart_in(ask);
    EXPECT_EQ(apart, all) << "a view draws them";
    EXPECT_EQ(all, ask.looks.size());
    Picture truth, eight, one;
    ASSERT_NO_FATAL_FAILURE(draw_truth(ask, truth));
    ASSERT_NO_FATAL_FAILURE(draw(ask, 0, 1, 8, false, eight));
    ASSERT_NO_FATAL_FAILURE(draw(ask, 0, 1, 8, true, one));
    const double today = rms(eight, truth), now = rms(one, truth);
    std::printf("one view: rms %.2f codes; eight steps: %.2f\n", now, today);
    const auto [least, most] = std::ranges::minmax_element(truth);
    EXPECT_GT(*most - *least, 100) << "there is nothing to see";
    EXPECT_LT(now, slack * today);
  }

  static inline gpu::Device* device = nullptr;
};

TEST_F(PaintedCopies, StrokesThatMoveAreWorkedOutOnceAFrame) { expect_as_near({}); }
TEST_F(PaintedCopies, StrokesBehindAndBeforeAnOpaqueThingThatMoves) { expect_as_near({.bar = true}); }
TEST_F(PaintedCopies, StrokesThatGiveLightAmongThoseThatAreShown) { expect_as_near({.looks = {"Stroke", "Spark"}}); }
TEST_F(PaintedCopies, ADaubKeepsTheLightOfItsPlace) {
  if (!device->facts().rays.enabled) GTEST_SKIP() << "no shadows without rays";
  expect_as_near({.looks = {"Daub"}, .shade = true});
}

// Where nothing moves there is one moment, which the usual view shows right.
TEST_F(PaintedCopies, StrokesAtRestLookAsTheViewsDo) {
  for (const auto& looks : {std::vector<std::string>{"Stroke"}, {"Spark", "Stroke"}}) {
    const Ask ask{.looks = looks, .moves = false};
    EXPECT_EQ(apart_in(ask), std::pair(U(looks.size()), U(looks.size())));
    Picture view, one;
    ASSERT_NO_FATAL_FAILURE(draw(ask, 0, 1, 1, false, view));
    ASSERT_NO_FATAL_FAILURE(draw(ask, 0, 1, 8, true, one));
    const double off = rms(one, view);
    std::printf("at rest: rms %.2f codes\n", off);
    EXPECT_LT(off, 2.5);
  }
}

// What a tile of texels isn't told stays with the views.
TEST_F(PaintedCopies, OneThatLooksAtTheLightOfItsOwnPointsIsAViews) { EXPECT_EQ(apart_in({.looks = {"Shaded"}, .shade = true}).first, 0u); }

}  // namespace
}  // namespace palladion::render::source::test
