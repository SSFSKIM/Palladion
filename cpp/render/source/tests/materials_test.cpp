// A surface's material by an author's shader (C12 N6, M7), drawn through the loop as a film is: one that gives what the
// surface had is the picture without it, and each part of the point it is given is what the interface says.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <numbers>
#include <string>
#include <vector>

#include "palladion/daemon/jobs/build.h"
#include "palladion/gpu/testkit.h"
#include "palladion/media/loop_sinks.h"
#include "palladion/render/source/package.h"
#include "palladion/render/source/setup.h"
#include "palladion/scene/frame_program.h"
#include "scene_build.h"

namespace palladion::render::source::test {
namespace {

using namespace std::chrono_literals;
using P = schema::PropertyId;
using At = schema::ShaderPoint;
using U = std::uint32_t;
using eval::test::constant;
using Surface = schema::SurfaceT;
using Pictures = std::vector<std::vector<std::uint8_t>>;

constexpr U kWide = 160, kHigh = 90;
constexpr double kCamera = 7;  // its height over the scene's middle

// Same is a material of constants. Told is that too, wherever every part of the point holds what it should of a surface that
// `turn`, `size` and `at` place; elsewhere it is bright.
const std::string kLook = R"(import palladion.shader;
struct Same : ISurfaceMaterial {
    struct Params { float3 base; float metal, rough; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.base, p.metal, p.rough); }
};
struct Told : ISurfaceMaterial {
    struct Params { float rough; float3 base; float metal; float2 turn; float3 at; float size, eye; bool formula; };
    static const uint reads = kReadsUv;
    static float3 placed(Params p, float3 q) { return float3(p.turn.x * q.x - p.turn.y * q.y, p.turn.y * q.x + p.turn.x * q.y, q.z) * p.size; }
    static bool near(float3 a, float3 b, float off) { return all(abs(a - b) <= off); }
    static Material eval(Params p, MaterialPoint at) {
        // `own` is held to its triangle, and a pixel's place in the picture may lie past a small one's edge.
        bool good = near(at.position, placed(p, at.own) + p.at, 2e-4 + length(at.positionX) + length(at.positionY));
        good = good && near(at.positionX, placed(p, at.ownX), 2e-3) && near(at.positionY, placed(p, at.ownY), 2e-3);
        good = good && near(at.toEye, normalize(float3(0.0, 0.0, p.eye) - at.position), 1e-3);
        good = good && dot(at.flatNormal, at.toEye) >= 0.0 && abs(length(at.normal) - 1.0) < 1e-3 && dot(at.normal, at.flatNormal) > 0.8;
        // The change to the next pixel lies in the triangle's plane, and goes right and down in the picture.
        good = good && abs(dot(at.positionX, at.flatNormal)) < 1e-3 && abs(dot(at.positionY, at.flatNormal)) < 1e-3;
        good = good && at.positionX.x > 0.0 && at.positionY.y < 0.0;
        // Both kinds of surface have u and v as their own x and y, told by a scale.
        good = good && near(float3(at.uv * 4.0 - 2.0, 0.0), float3(at.own.xy, 0.0), 2e-3);
        // (Along the card's fold a pixel's surface leans as its two triangles do together.)
        good = good && near(float3(at.uvX * 4.0, 0.0), float3(at.ownX.xy, 0.0), 4e-3 + 0.1 * length(at.ownX));
        good = good && near(float3(at.uvY * 4.0, 0.0), float3(at.ownY.xy, 0.0), 4e-3 + 0.1 * length(at.ownY));
        return good ? metalRough(p.base, p.metal, p.rough) : metalRough(float3(1.0, 0.0, 1.0), 0.0, 1.0).emitting(20.0);
    }
};
// `ink`, wherever all that it is told of the light holds: of a sun it names, of one that gives none, and of a third.
struct Painter : IPaintedSurface {
    struct Params { float3 ink; float3 sun, other; float lux, less; };
    static const uint reads = 0u;
    static const uint lamps = 2u;
    static bool near(float a, float b, float off) { return abs(a - b) <= off; }
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const ArrivingLamp sun = light.lamps[0], dark = light.lamps[1];
        const float white = p.lux / 3.14159265, falls = max(dot(at.normal, p.sun), 0.0), beside = max(dot(at.normal, p.other), 0.0);
        bool good = all(abs(sun.toLamp - p.sun) < 1e-3) && near(sun.facing.value, dot(at.normal, p.sun), 2e-3) && near(sun.facing.slope.x, dot(at.normalX, p.sun), 2e-3);
        good = good && near(sun.light.x, white, 0.01 * white) && near(sun.light.z, white, 0.01 * white) && sun.arrives.value == 1.0 && near(sun.lit.value, falls, 2e-3);
        good = good && dark.arrives.value == 0.0 && dark.light.x == 0.0;
        good = good && near(light.rest.y, p.less / 3.14159265 * beside, 0.01 * white) && near(light.together.value, falls + beside * p.less / p.lux, 5e-3);
        good = good && near(light.open.value, 1.0, 1e-3) && light.highlight.x >= 0.0 && light.highlight.x < 1e4;
        good = good && near(light.unshaded.y, p.less / 3.14159265, 0.01 * white);
        const float mirrors = dot(light.highlight, float3(0.2126, 0.7152, 0.0722)) / white;
        good = good && mirrors > 0.0 && near(light.shine.value, mirrors, 1e-3 + 0.01 * mirrors);
        return good ? shown(p.ink) : shown(float3(1.0, 0.0, 1.0));
    }
};
// Green before a lamp that shines the other way.
struct Behind : IPaintedSurface {
    struct Params { float least; };
    static const uint reads = 0u;
    static const uint lamps = 1u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const ArrivingLamp panel = light.lamps[0];
        return panel.arrives.value == 0.0 && panel.facing.value > p.least && panel.light.x == 0.0 ? shown(float3(0.0, 1.0, 0.0)) : shown(float3(1.0, 0.0, 1.0));
    }
};
struct Glows : IPaintedSurface {
    struct Params { float3 light; };
    static const uint reads = 0u;
    static const uint lamps = 0u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return asLight(p.light); }
};
struct Shines : ISurfaceMaterial {
    struct Params { float3 light; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return Material::lightOnly(p.light); }
};
struct Stripes : ISurfaceMaterial {
    struct Params { float3 base; Tex2D paper; Sampler s; float amount; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) {
        return metalRough(p.base * lerp(1.0, at.sample(p.paper, p.s).x, p.amount), 0.0, 0.5).occluded(0.7);
    }
};
// A picture, brighter upwards, that lies upright over (u, v).
struct Ramp : IDataTexel {
    struct Params { float none; };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) { return 1.0 - (float(xy.y) + 0.5) / float(extent.y); }
};
struct Upright : IPaintedSurface {
    struct Params { Tex2D ramp; Sampler s; };
    static const uint reads = kReadsUv;
    static const uint lamps = 0;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const float2 uv = at.uv;
        const bool inside = all(uv > 0.1) && all(uv < 0.9);
        return shown(!inside ? float3(0.0, 0.0, 1.0) : abs(at.sample(p.ramp, p.s).x - uv.y) < 0.05 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0));
    }
};
struct Paper : IDataTexel {
    struct Params { float cells; };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) { return 0.2 + 0.8 * random(seed, 0, int3(int2(float2(xy) / p.cells), 0)); }
};
)";

/// What the record holds exactly, so that nothing is lost on the way: 10 bits of a root, and 8.
double root10(int k) { return double(k) / 1023 * (double(k) / 1023); }
struct Look {
  std::vector<double> base;
  double metal, rough;
};
const Look kClay{{root10(800), root10(500), root10(300)}, 0, 153. / 255}, kBrass{{root10(900), root10(760), root10(420)}, 1, 51. / 255};

enum class By { Own, Same, Told };
struct Ask {
  By by = By::Own;
  bool moves = false;
  U steps = 1, frames = 1;
  std::uint64_t dispatch_ns = 0;
  std::function<void(eval::test::Package&, U hills, U card)> more = {};
};

std::vector<std::uint8_t> card_mesh() {
  schema::MeshDataT m;
  // Two triangles that meet at an edge and lean from each other, of one side each.
  m.positions = {-2, -2, 0, 2, -2, 0.4, 2, 2, 0, -2, 2, 0.4};
  m.indices = {0, 1, 2, 0, 2, 3};
  for (int k = 0; k < 4; ++k) m.uvs.push_back((m.positions[3 * k] + 2) / 4), m.uvs.push_back((m.positions[3 * k + 1] + 2) / 4);
  flatbuffers::FlatBufferBuilder b;
  b.ForceDefaults(true);
  return eval::test::finish(b, schema::MeshData::Pack(b, &m));
}

/// Hills given as a formula and a bent card given as a mesh, turned, stretched and placed, over a plain floor under one
/// lamp. The card's look is brass and the hills' clay, by their own numbers or by a shader's.
std::shared_ptr<const scene::OpenedScene> built(const Ask& ask) {
  eval::test::Package s;
  const U span = s.frames(std::max(ask.frames, 2u));
  s.t().root = span;
  const U camera = s.camera();
  s.base(camera, P::Translation, constant({0, 0, kCamera}));
  const U lamp = s.light();
  s.base(lamp, P::Rotation, constant({std::sin(0.3), 0.1, 0, std::cos(0.3)}));
  const auto u = s.b.param(0), v = s.b.param(1);
  const U floor = s.surface(0, u * 14.0 - 7.0, v * 5.0 - 5.0, s.b.constant(-1.5), 2);
  s.base(floor, P::BaseColor, constant({0.4, 0.4, 0.45}));
  const auto x = u * 4.0 - 2.0, y = v * 2.0 - 2.0;
  const U hills = s.surface(0, x, y, eval::sin(x * 3.0) * eval::sin(y * 2.0) * 0.2, 40);
  const U card = s.mesh(0);
  s.resources.back() = card_mesh();
  const auto place = [&](U n, double angle, double size, std::vector<double> at, const Look& look, bool formula) {
    s.base(n, P::Rotation, constant({0, 0, std::sin(angle / 2), std::cos(angle / 2)}));
    s.base(n, P::Scale, constant({size, size, size}));
    if (ask.moves) s.tween(n, P::Translation, span, constant(at), constant({at[0] + 0.7, at[1] + 0.2, at[2]}));
    else s.base(n, P::Translation, constant(at));
    Surface& of = *s.pkg->composition->nodes[n]->kind.AsSurface();
    of.double_sided = true;
    if (ask.by == By::Own) {
      s.base(n, P::BaseColor, constant(look.base));
      s.base(n, P::Metalness, constant({look.metal}));
      s.base(n, P::Roughness, constant({look.rough}));
      return;
    }
    const U shader = s.shader(At::SurfaceMaterial, ask.by == By::Same ? "Same" : "Told", kLook);
    of.shader = shader;
    s.shader_value(shader, "base", look.base);
    s.shader_value(shader, "metal", {look.metal});
    s.shader_value(shader, "rough", {look.rough});
    if (ask.by == By::Same) return;
    s.shader_value(shader, "turn", {std::cos(angle), std::sin(angle)});
    s.shader_value(shader, "size", {size});
    s.shader_value(shader, "at", at);
    s.shader_value(shader, "eye", {kCamera});
    s.shader_value(shader, "formula", {double(formula)});
  };
  place(hills, 0.4, 0.8, {-1.8, 0.2, 0}, kClay, true);
  place(card, -0.3, 0.6, {1.9, -0.1, 0.3}, kBrass, false);
  if (ask.more) ask.more(s, hills, card);
  ir::Diagnostics d;
  std::shared_ptr<const scene::OpenedScene> out;
  if (auto package = daemon::jobs::build_package(s.wire(), d)) out = scene::OpenedScene::open(std::move(package->file), d);
  EXPECT_TRUE(out) << eval::test::messages(d);
  return out;
}

class Materials : public ::testing::Test {
 protected:
  static void SetUpTestSuite() {
    device = gpu::testkit::open().release();
  }
  static void TearDownTestSuite() { delete std::exchange(device, nullptr); }
  void SetUp() override {
    if (!device) GTEST_SKIP() << "no device";
    if (device->deviceClass() != gpu::DeviceClass::VulkanCore) GTEST_SKIP() << "drawn on Vulkan alone so far";
  }

  /// The frames that `ask` says, 8 bits a channel, or why there are none.
  static void draw(const Ask& ask, Pictures& out, std::string* refused = nullptr) {
    const auto scene = built(ask);
    ASSERT_TRUE(scene);
    const auto workers = std::make_shared<SceneWorkers>(scene);
    Parts parts;
    parts.rays = device->facts().rays.enabled;
    auto registry = make_registry(device->deviceClass(), parts);
    if (workers->brought.shaders) registry = add_shaders(*registry, workers->brought.shaders);
    const auto preset = make_preset("preview", *registry, *device, [&](schema::PresetT& p) {
      p.settings->output_width = kWide, p.settings->output_height = kHigh, p.settings->shutter_steps = ask.steps, p.settings->shutter_angle = 360;
      if (!ask.dispatch_ns) return;
      std::erase_if(p.tuning->entries, [](const auto& e) { return e->name == "dispatch_ns"; });
      auto t = std::make_unique<schema::TuningEntryT>();
      t->name = "dispatch_ns", t->value = ask.dispatch_ns;
      p.tuning->entries.push_back(std::move(t));
    });
    const std::uint64_t errors = device->errorCount();
    loop::Engine engine(*device, {});
    std::vector<std::int64_t> frames(ask.frames);
    for (U k = 0; k < ask.frames; ++k) frames[k] = k;
    loop::EngineJob job;
    job.registry = registry, job.preset = preset;
    job.pipelines = begin_pipelines(*registry, *preset, *device);
    job.renderEpoch = render_epoch({}, *registry, *device);
    const auto source = std::make_shared<PackageSource>(workers, frames, registry, preset, engine.residents());
    job.spec.id = 1;
    job.spec.streams.push_back({source->positions(), 0});
    job.source = source;
    media::LoopRawSinkOptions raw;
    raw.format = {kWide, kHigh, {30, 1}};
    out.clear();
    raw.deliver = [&](U, std::span<const std::uint8_t> bytes) { return out.emplace_back(bytes.begin(), bytes.end()), true; };
    std::string why;
    job.sinks.push_back(media::createLoopRawSink(raw, &why));
    ASSERT_TRUE(job.sinks.back()) << why;
    engine.add(std::move(job));
    ASSERT_TRUE(engine.wait(1, 1200s) && engine.settle(60s)) << "the job did not end";
    for (const gpu::Incident& i : device->errors(errors).incidents) ADD_FAILURE() << i.codeName << ": " << i.text;
    if (refused) *refused = engine.failureText(1);
    else ASSERT_EQ(engine.failure(1), loop::Failure::None) << engine.failureText(1);
  }

  static inline gpu::Device* device = nullptr;
};

/// The most two pictures are apart in a channel, and how many channels are apart by more than one code.
std::pair<int, std::size_t> apart(const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
  int most = a.size() == b.size() ? 0 : 999;
  std::size_t many = 0;
  for (std::size_t k = 0; k < std::min(a.size(), b.size()); ++k) {
    const int off = std::abs(int(a[k]) - int(b[k]));
    most = std::max(most, off), many += off > 1;
  }
  return {most, many};
}
void expect_alike(const Pictures& a, const Pictures& b) {
  ASSERT_EQ(a.size(), b.size());
  for (std::size_t k = 0; k < a.size(); ++k) {
    const auto [most, many] = apart(a[k], b[k]);
    EXPECT_LE(most, 1) << "frame " << k << ": " << many << " channels of " << a[k].size() << " by more than one code";
  }
}

TEST_F(Materials, OneOfConstantsIsTheSurfacesOwn) {
  Pictures own, same;
  ASSERT_NO_FATAL_FAILURE(draw({}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same}, same));
  expect_alike(own, same);
  // There is something to see: the picture has the lamp's light and dark.
  EXPECT_GT(*std::ranges::max_element(own.at(0)) - *std::ranges::min_element(own.at(0)), 100);
}

TEST_F(Materials, APointHoldsWhatTheInterfaceSays) {
  Pictures own, told;
  ASSERT_NO_FATAL_FAILURE(draw({}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Told}, told));
  expect_alike(own, told);
}

TEST_F(Materials, AMovingFrameIsBlurredAsItsOwn) {
  Pictures own, same;
  ASSERT_NO_FATAL_FAILURE(draw({.moves = true, .steps = 4, .frames = 2}, own));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same, .moves = true, .steps = 4, .frames = 2}, same));
  expect_alike(own, same);
}

TEST_F(Materials, APictureIsTheSameDrawnInParts) {
  Pictures whole, parts;
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same}, whole));
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same, .dispatch_ns = 300'000}, parts));
  EXPECT_EQ(whole, parts);
}

TEST_F(Materials, SurfacesOfOneShaderHaveTheirOwnValuesAndTextures) {
  // The hills and the card wear one type with other values and another picture each: each is drawn as in a scene where the
  // other is as plain.
  const auto wear = [](bool first, bool second) {
    return [=](eval::test::Package& s, U hills, U card) {
      const auto dress = [&](U n, bool on, std::vector<double> base, double cells) {
        const U shader = s.shader(At::SurfaceMaterial, "Stripes", kLook), paper = s.shader(At::DataTexel, "Paper", kLook);
        s.shader_value(paper, "cells", {cells});
        s.shader_value(shader, "base", base);
        s.shader_value(shader, "amount", {double(on)});
        s.shader_texture(shader, "paper", {}, paper);
        s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
      };
      dress(hills, first, {0.6, 0.2, 0.1}, 4);
      dress(card, second, {0.1, 0.3, 0.7}, 9);
    };
  };
  Pictures both, first, second, plain;
  ASSERT_NO_FATAL_FAILURE(draw({.more = wear(true, true)}, both));
  ASSERT_NO_FATAL_FAILURE(draw({.more = wear(true, false)}, first));
  ASSERT_NO_FATAL_FAILURE(draw({.more = wear(false, true)}, second));
  ASSERT_NO_FATAL_FAILURE(draw({.more = wear(false, false)}, plain));
  std::size_t left = 0, right = 0, off = 0;
  for (std::size_t k = 0; k < both.at(0).size(); ++k) {
    const bool l = first[0][k] != plain[0][k], r = second[0][k] != plain[0][k];
    left += l, right += r;
    if (l && !r) off += both[0][k] != first[0][k];
    if (r && !l) off += both[0][k] != second[0][k];
    if (!l && !r) off += both[0][k] != plain[0][k];
  }
  EXPECT_GT(left, 1000u);
  EXPECT_GT(right, 1000u);
  EXPECT_LT(off, 40u);  // where the two lie in one pixel
}

// Of the hills and the card, whose rotations are of their own.
const auto kPaint = [](const std::string& type, const auto& values, std::vector<U> (*lamps)(eval::test::Package&), double exposure = 0) {
  return [=](eval::test::Package& s, U hills, U card) {
    for (U n = 0; n < s.pkg->composition->nodes.size(); ++n)
      if (auto* light = s.pkg->composition->nodes[n]->kind.AsLight()) light->casts_shadows = false;
      else if (s.pkg->composition->nodes[n]->kind.AsCamera()) s.base(n, P::ExposureEv100, constant({exposure}));
    const std::vector<U> named = lamps(s);
    for (const U n : {hills, card}) {
      const U shader = s.shader(type == "Shines" ? At::SurfaceMaterial : At::PaintedSurface, type, kLook);
      s.shader_of(shader).lamps = named;
      for (const auto& [name, value] : values) s.shader_value(shader, name, value);
      s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
    }
  };
};
using Values = std::vector<std::pair<std::string, std::vector<double>>>;

TEST_F(Materials, APaintedSurfaceShowsItsColourWhateverTheExposure) {
  // A sun turned by 0.5 about x and one by 0.7 about y; both shine along their own -z.
  static constexpr double kLux = 6, kLess = 2, kA = 0.5, kB = 0.7;
  const auto lamps = [](eval::test::Package& s) -> std::vector<U> {
    for (U n = 0; n < s.pkg->composition->nodes.size(); ++n)
      if (s.pkg->composition->nodes[n]->kind.AsLight()) s.base(n, P::Illuminance, constant({0}));
    std::vector<U> all;
    for (const auto& [lux, turn] : {std::pair{kLux, std::vector<double>{std::sin(kA / 2), 0, 0, std::cos(kA / 2)}}, {0.0, {0, 0, 0, 1}}, {kLess, {0, std::sin(kB / 2), 0, std::cos(kB / 2)}}}) {
      all.push_back(s.light());
      s.pkg->composition->nodes[all.back()]->kind.AsLight()->casts_shadows = false;
      s.base(all.back(), P::Illuminance, constant({lux})), s.base(all.back(), P::LightColor, constant({1, 1, 1})), s.base(all.back(), P::Rotation, constant(turn));
    }
    all.pop_back();
    return all;
  };
  const Values values = {{"ink", {0.2159, 0.7157, 0.0331}}, {"sun", {0, -std::sin(kA), std::cos(kA)}}, {"other", {std::sin(kB), 0, std::cos(kB)}}, {"lux", {kLux}}, {"less", {kLess}}};
  for (const double exposure : {0.0, 2.0}) {
    Pictures out;
    ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Painter", values, +lamps, exposure)}, out));
    std::size_t ink = 0, wrong = 0;
    for (std::size_t k = 0; k + 2 < out.at(0).size(); k += out[0].size() / (kWide * kHigh)) {
      const std::uint8_t* c = out[0].data() + k;
      ink += std::abs(c[0] - 128) <= 1 && std::abs(c[1] - 219) <= 1 && std::abs(c[2] - 51) <= 1;
      wrong += c[0] > 180 && c[1] < 120 && c[2] > 180;
    }
    EXPECT_GT(ink, 1500u) << exposure;
    EXPECT_EQ(wrong, 0u) << exposure;
  }
}

TEST_F(Materials, APictureLiesUpright) {
  Pictures out;
  const Ask upright{.more = [](eval::test::Package& s, U hills, U card) {
    for (const U n : {hills, card}) {
      const U shader = s.shader(At::PaintedSurface, "Upright", kLook), ramp = s.shader(At::DataTexel, "Ramp", kLook);
      s.shader_value(ramp, "none", {0});
      s.shader_texture(shader, "ramp", {}, ramp);
      s.pkg->composition->nodes[n]->kind.AsSurface()->shader = shader;
    }
  }};
  ASSERT_NO_FATAL_FAILURE(draw(upright, out));
  std::size_t right = 0, wrong = 0;
  for (std::size_t k = 0; k + 2 < out.at(0).size(); k += out[0].size() / (kWide * kHigh)) {
    const std::uint8_t* c = out[0].data() + k;
    right += c[1] > 250 && c[0] < 5 && c[2] < 5;
    wrong += c[0] > 250 && c[1] < 5 && c[2] < 5;
  }
  EXPECT_GT(right, 1000u);
  EXPECT_LT(wrong, 20u);
}

TEST_F(Materials, NothingArrivesOfAPanelSeenFromBehind) {
  const auto lamps = [](eval::test::Package& s) -> std::vector<U> {
    const U n = s.light(0, schema::LightKind::Rectangle);  // above everything, and it shines up
    auto& panel = *s.pkg->composition->nodes[n]->kind.AsLight();
    panel.width = panel.height = 1, panel.casts_shadows = false;
    s.base(n, P::Power, constant({100})), s.base(n, P::LightColor, constant({1, 1, 1})), s.base(n, P::Translation, constant({0, 0, 50})), s.base(n, P::Rotation, constant({1, 0, 0, 0}));
    return {n};
  };
  Pictures out;
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Behind", Values{{"least", {0.0}}}, +lamps)}, out));
  std::size_t green = 0, wrong = 0;
  for (std::size_t k = 0; k + 2 < out.at(0).size(); k += out[0].size() / (kWide * kHigh)) {
    const std::uint8_t* c = out[0].data() + k;
    green += c[1] > 250 && c[0] < 5 && c[2] < 5;
    wrong += c[0] > 180 && c[1] < 120 && c[2] > 180;
  }
  EXPECT_GT(green, 1000u);
  EXPECT_EQ(wrong, 0u);
}

TEST_F(Materials, AnAnswerOfLightIsLight) {
  const auto none = [](eval::test::Package&) -> std::vector<U> { return {}; };
  const Values light = {{"light", {0.8, 0.2, 0.05}}};
  Pictures glows, shines, brighter;
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Glows", light, +none)}, glows));
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Shines", light, +none)}, shines));
  ASSERT_NO_FATAL_FAILURE(draw({.more = kPaint("Glows", light, +none, -1.0)}, brighter));
  expect_alike(glows, shines);
  EXPECT_GT(apart(glows.at(0), brighter.at(0)).second, 1000u);
}

// Things in space. Mist lets through what its thickness leaves, by a formula or by a march; `cut` is the height above which it is,
// in its own space. Line is `ink`, wherever the ray is what the interface says of a box that `turn`, `size` and `at` place.
const std::string kSpace = R"(import palladion.space;
struct Mist : IAlongRay {
    struct Params { float3 ink; float thick, cut; bool walks, parts; };
    static Along eval(Params p, Ray ray, uint seed) {
        const Ray in = ray.inBox(float3(-9.0, -9.0, p.cut), 9.0);
        if (p.parts) {  // in two marches one behind the other, of twice the light, and halved after
            const float middle = 0.4 * in.near + 0.6 * in.far;
            March a = march(in.within(in.near, middle), 32), b;
            for (int i = 0; i < 32 && a.goes; ++i) a.add(2.0 * p.ink * p.thick, p.thick);
            b = march(in.within(middle, in.far), 32);
            for (int i = 0; i < 32 && b.goes; ++i) b.add(2.0 * p.ink * p.thick, p.thick);
            const Along all = a.along.over(b.along);
            return Along(0.5 * all.light, all.through);
        }
        if (p.walks) {
            March m = march(in, 64);
            for (int i = 0; i < 64 && m.goes; ++i) m.add(p.ink * p.thick, p.thick);
            return m.along;
        }
        if (in.empty) return Along();
        const float left = exp(-p.thick * (in.far - in.near));
        return Along(p.ink * (1.0 - left), left);
    }
};
struct Glow : IAlongRay {  // the engine's Ball of light alone
    struct Params { float3 ink; };
    static Along eval(Params p, Ray ray, uint seed) {
        March m = march(ray.inBall(0.0, 1.0), 64);
        for (int i = 0; i < 64 && m.goes; ++i) {
            const float inside = saturate(1.0 - dot(m.place, m.place));
            m.add(p.ink * (15.0 / 16.0) * inside * inside, 0.0);
        }
        return m.along;
    }
};
struct Line : IAlongRay {
    struct Params { float3 ink; float2 turn; float3 at; float size, eye, side; };
    static Along eval(Params p, Ray ray, uint seed) {
        const float3 q = ray.from * p.size, eye = float3(p.turn.x * q.x - p.turn.y * q.y, p.turn.y * q.x + p.turn.x * q.y, q.z) + p.at;
        const float3 first = ray.at(ray.near), last = ray.at(ray.far);
        bool good = all(abs(eye - float3(0.0, 0.0, p.eye)) < 1e-3) && abs(length(ray.towards) - 1.0) < 1e-4;
        good = good && ray.near > 0.0 && ray.near < ray.far && all(abs(first) < 1.0005) && all(abs(last) < 1.0005);
        // A pixel is as wide there as one of the picture's middle, but for how the ray leans.
        good = good && ray.width == 0.0 && abs(ray.pixel(p.eye / p.size) * p.size / p.side - 1.0) < 0.1 && ray.lens(ray.near) == 0.0;
        return ray.empty ? Along() : Along(good ? p.ink : float3(1.0, 0.0, 1.0), 0.0);
    }
};
)";
/// A gas of that type in the box -1 to 1, scaled and turned, beside what stands there.
struct Gas {
  std::string type = "Mist";
  std::vector<std::pair<std::string, std::vector<double>>> values;
  double size = 1, angle = 0;
  std::vector<double> at{0, 0, 0};
  bool shown = false;
  float detail = 1;
};
auto with(const Gas& g) {
  return [=](eval::test::Package& s, U, U) {
    const U n = s.density(schema::DensityKind::Shader, true), of = s.shader(At::AlongRay, g.type, kSpace);
    for (const auto& [name, value] : g.values) s.shader_value(of, name, value);
    schema::DensityT& d = *s.pkg->composition->nodes[n]->kind.AsDensity();
    d.shader = of, d.detail = g.detail, d.low = std::make_unique<schema::Vec3>(-1, -1, -1), d.high = std::make_unique<schema::Vec3>(1, 1, 1);
    s.base(n, P::Translation, constant(g.at)), s.base(n, P::Scale, constant({g.size, g.size, g.size}));
    s.base(n, P::Rotation, constant({0, 0, std::sin(g.angle / 2), std::cos(g.angle / 2)}));
    if (g.shown) s.pkg->composition->nodes[n]->domain = schema::RadiometricDomain::DisplayReferred;
  };
}
Gas mist(bool walks, std::vector<double> at, double cut = -9, bool parts = false) {
  return {.values = {{"ink", {0.8, 0.5, 0.2}}, {"thick", {1.1}}, {"cut", {cut}}, {"walks", {double(walks)}}, {"parts", {double(parts)}}}, .at = std::move(at)};
}

TEST_F(Materials, ARayIsWhatTheInterfaceSaysAndItsColourIsShownAsWritten) {
  constexpr double angle = 0.5, size = 0.7;
  const double side = 2 * std::tan(std::numbers::pi / 8) * kCamera / kHigh;  // Package::camera's
  Gas g{.type = "Line", .values = {{"ink", {0.0, 0.5, 0.0}}, {"turn", {std::cos(angle), std::sin(angle)}}, {"at", {0.3, -0.2, 0.4}}, {"size", {size}}, {"eye", {kCamera}}, {"side", {side}}}, .size = size, .angle = angle, .at = {0.3, -0.2, 0.4}, .shown = true};
  Pictures plain, out;
  ASSERT_NO_FATAL_FAILURE(draw({}, plain));
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(g)}, out));
  std::size_t ink = 0, wrong = 0;
  for (std::size_t k = 0; k + 2 < out.at(0).size(); k += out[0].size() / (kWide * kHigh)) {
    const auto* c = &out[0][k];
    ink += c[0] == 0 && std::abs(int(c[1]) - 188) <= 1 && c[2] == 0;  // 0.5 of linear light
    wrong += c[0] > 200 && c[1] < 60 && c[2] > 200;
  }
  EXPECT_GT(ink, 500u);
  EXPECT_EQ(wrong, 0u);
}

TEST_F(Materials, AMarchIsTheFormulaRoundWhatStandsInIt) {
  for (const bool shown : {false, true}) {  // the hills lie half in it
    Gas formula = mist(false, {-1.2, 0.1, 0.3}), walk = mist(true, {-1.2, 0.1, 0.3});
    formula.shown = walk.shown = shown;
    Pictures plain, a, b;
    ASSERT_NO_FATAL_FAILURE(draw({}, plain));
    ASSERT_NO_FATAL_FAILURE(draw({.more = with(formula)}, a));
    ASSERT_NO_FATAL_FAILURE(draw({.more = with(walk)}, b));
    const auto [most, many] = apart(a.at(0), b.at(0));
    EXPECT_LE(most, 3) << many << " channels by more than one code";
    EXPECT_GT(apart(plain.at(0), a.at(0)).second, 3000u);
  }
}

TEST_F(Materials, WhatIsMadeOfMarchesIsPlacedAsTheyWent) {
  Pictures walk, parts;
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(mist(true, {-1.2, 0.1, 0.3}))}, walk));
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(mist(true, {-1.2, 0.1, 0.3}, -9, true))}, parts));
  const auto [most, many] = apart(walk.at(0), parts.at(0));
  EXPECT_LE(most, 3) << many << " channels by more than one code";
}

TEST_F(Materials, AGlowThatCoversNothingLiesInMistWhereItsLightIs) {
  const auto scene = [](bool own) {
    return [=](eval::test::Package& s, U hills, U card) {
      const U haze = s.density(schema::DensityKind::Haze, true);
      s.base(haze, P::Strength, constant({0.25})), s.base(haze, P::LightColor, constant({0.05, 0.1, 0.2}));
      const std::vector<double> at{-0.4, 0.2, 2}, ink{0.9, 0.5, 0.2};
      if (own) {
        with({.type = "Glow", .values = {{"ink", ink}}, .at = at})(s, hills, card);
      } else {
        const U ball = s.density(schema::DensityKind::Ball, false);
        s.base(ball, P::Translation, constant(at)), s.base(ball, P::LightColor, constant(ink)), s.base(ball, P::Strength, constant({1}));
      }
    };
  };
  Pictures engine, own;
  ASSERT_NO_FATAL_FAILURE(draw({.more = scene(false)}, engine));
  ASSERT_NO_FATAL_FAILURE(draw({.more = scene(true)}, own));
  const auto [most, many] = apart(engine.at(0), own.at(0));
  EXPECT_LE(most, 3) << many << " channels by more than one code";
}

TEST_F(Materials, WhatLiesInItIsSeenThroughWhatIsBeforeIt) {
  // The floor cuts one in half. The other ends there by itself. The camera looks straight down on both.
  for (const bool walks : {false, true}) {
    const auto alone = [&](Gas g) {
      return [=](eval::test::Package& s, U hills, U card) {
        with(g)(s, hills, card);
        for (const U n : {hills, card}) s.base(n, P::Visible, constant({0}));
      };
    };
    Pictures cut, whole;
    ASSERT_NO_FATAL_FAILURE(draw({.more = alone(mist(walks, {0, -1.4, -1.5}))}, whole));
    ASSERT_NO_FATAL_FAILURE(draw({.more = alone(mist(walks, {0, -1.4, -1.5}, 0.0))}, cut));
    std::size_t off = 0, there = 0;
    const std::size_t row = whole.at(0).size() / kHigh;
    for (std::size_t k = row * (kHigh / 2 + 4); k < whole[0].size(); ++k) off += std::abs(int(whole[0][k]) - int(cut.at(0)[k])) > 2, ++there;  // over the floor
    EXPECT_LT(off, there / 400) << "of " << there << (walks ? ", a march" : ", a formula");
  }
}

TEST_F(Materials, AThingInSpaceIsTheSameDrawnInPartsAndNearlySoAtHalfTheSize) {
  Pictures whole, parts, half;
  Gas g = mist(true, {-1.2, 0.1, 0.3});
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(g)}, whole));
  ASSERT_NO_FATAL_FAILURE(draw({.dispatch_ns = 300'000, .more = with(g)}, parts));
  EXPECT_EQ(whole, parts);
  g.detail = .5f;
  ASSERT_NO_FATAL_FAILURE(draw({.more = with(g)}, half));
  std::size_t off = 0;
  for (std::size_t k = 0; k < whole.at(0).size(); ++k) off += std::abs(int(whole[0][k]) - int(half.at(0)[k])) > 4;
  EXPECT_LT(off, whole[0].size() / 50);  // the box's edges
}

TEST_F(Materials, ASurfaceThatLetsLightThroughIsRefusedByName) {
  Pictures none;
  std::string why;
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same, .more = [](eval::test::Package& s, U hills, U) { s.base(hills, P::Opacity, constant({0.5})); }}, none, &why));
  EXPECT_NE(why.find("lets light through there (its opacity is 0.5)"), why.npos) << why;
}

}  // namespace
}  // namespace palladion::render::source::test
