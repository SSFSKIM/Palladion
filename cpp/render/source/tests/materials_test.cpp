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
// The skin of a block has one colour and where it is cut open another, `flesh` or the colour that the block's inside was given,
// wherever a point there lies as `turn`, `size` and `at` place it, on the cutter's plane.
struct Open : ISurfaceMaterial {
    struct Params { float3 skin, flesh; float rough; float2 turn; float3 at; float size; float3 on, out; bool given, moves; };
    static const uint reads = kReadsUv | kReadsUv2;
    static float3 placed(Params p, float3 q) { return float3(p.turn.x * q.x - p.turn.y * q.y, p.turn.y * q.x + p.turn.x * q.y, q.z) * p.size; }
    static bool near(float3 a, float3 b, float off) { return all(abs(a - b) <= off); }
    static Material eval(Params p, MaterialPoint at) {
        const float over = dot(at.position - p.on, p.out), pixel = length(at.positionX) + length(at.positionY);
        bool good = near(at.positionX, placed(p, at.ownX), 2e-3) && near(at.positionY, placed(p, at.ownY), 2e-3);
        good = good && (p.moves || near(at.position, placed(p, at.own) + p.at, 2e-4 + pixel));
        if (!at.cut) return good && !at.insideGiven && (p.moves || over < 1e-3 + pixel) ? metalRough(p.skin, 0.0, p.rough) : metalRough(float3(1.0, 0.0, 1.0), 0.0, 1.0).emitting(20.0);
        good = good && (p.moves || abs(over) < 2e-3) && near(at.normal, p.out, 1e-3) && near(at.flatNormal, p.out, 1e-3) && at.front;
        good = good && all(abs(at.own) <= float3(1.0, 0.7, 0.5) + 1e-3);
        good = good && all(at.uv == 0.0) && all(at.uvX == 0.0) && all(at.uv2 == 0.0) && at.tangent.w == 0.0 && at.insideGiven == p.given;
        return good ? metalRough(p.given ? at.base : p.flesh, 0.0, p.rough) : metalRough(float3(1.0, 0.0, 1.0), 0.0, 1.0).emitting(20.0);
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

// A block of a skin and a flesh over the hills, cut open by a plane that leans: by its own two colours, by a shader that has
// them both, by one that gives the skin alone beside a stated inside, and by one that is told what was stated.
enum class Has { Colours, Shader, Skin, Told };
std::function<void(eval::test::Package&, U, U)> block(Has has, bool moves) {
  return [=](eval::test::Package& s, U, U) {
    constexpr double kAngle = 0.5, kSize = 0.9, kLean = 0.6, kRough = 1;
    const std::vector<double> skin{root10(500), root10(620), root10(400)}, flesh{root10(900), root10(420), root10(300)}, at{0.1, 0.3, 1.2}, on{0.1, 0.3, 1.25};
    schema::MeshDataT m;
    for (int side = 0; side < 6; ++side)
      for (int k = 0; k < 4; ++k) {
        double p[3];
        const double half[3] = {1, 0.7, 0.5};
        const int a = side / 2, b = (a + 1) % 3, c = (a + 2) % 3;
        const double out = side % 2 ? 1 : -1;
        p[a] = out * half[a], p[b] = (k == 1 || k == 2 ? 1 : -1) * out * half[b], p[c] = (k >= 2 ? 1 : -1) * half[c];
        for (const double x : p) m.positions.push_back(float(x));
        m.uvs.push_back(0.3f), m.uvs.push_back(0.7f), m.uvs2.push_back(0.2f), m.uvs2.push_back(0.4f);
        if (k == 3)
          for (const U i : {0u, 1u, 2u, 0u, 2u, 3u}) m.indices.push_back(U(4 * side) + i);
      }
    flatbuffers::FlatBufferBuilder b;
    b.ForceDefaults(true);
    const U n = s.mesh(0);
    s.resources.back() = eval::test::finish(b, schema::MeshData::Pack(b, &m));
    s.base(n, P::Rotation, constant({0, 0, std::sin(kAngle / 2), std::cos(kAngle / 2)}));
    s.base(n, P::Scale, constant({kSize, kSize, kSize}));
    s.base(n, P::Translation, constant(at));
    schema::NodeKindUnion k;
    k.Set(schema::CutterT{});
    const U cutter = s.add(std::move(k), 0, "HalfSpace");
    s.base(cutter, P::Rotation, constant({std::sin(kLean / 2), 0, 0, std::cos(kLean / 2)}));
    if (moves) s.tween(cutter, P::Translation, s.t().root, constant(on), constant({on[0], on[1], on[2] - 0.5}));
    else s.base(cutter, P::Translation, constant(on));
    s.pkg->composition->nodes[n]->cut_by = {cutter};
    Surface& of = *s.pkg->composition->nodes[n]->kind.AsSurface();
    of.body = true;
    if (has != Has::Shader) s.base(n, P::CutColor, constant(flesh));
    if (has == Has::Colours) {
      s.base(n, P::BaseColor, constant(skin)), s.base(n, P::Metalness, constant({0})), s.base(n, P::Roughness, constant({kRough}));
      return;
    }
    const U shader = s.shader(At::SurfaceMaterial, has == Has::Skin ? "Same" : "Open", kLook);
    of.shader = shader;
    s.shader_value(shader, "rough", {kRough});
    if (has == Has::Skin) {
      s.shader_value(shader, "base", skin), s.shader_value(shader, "metal", {0}), s.base(n, P::Roughness, constant({kRough})), s.base(n, P::Metalness, constant({0}));
      return;
    }
    s.shader_value(shader, "skin", skin), s.shader_value(shader, "flesh", flesh);
    s.shader_value(shader, "turn", {std::cos(kAngle), std::sin(kAngle)}), s.shader_value(shader, "size", {kSize}), s.shader_value(shader, "at", at);
    s.shader_value(shader, "on", on), s.shader_value(shader, "out", {0, -std::sin(kLean), std::cos(kLean)});
    s.shader_value(shader, "given", {double(has == Has::Told)}), s.shader_value(shader, "moves", {double(moves)});
  };
}

TEST_F(Materials, ACutFaceWearsItsBodysAtThePlaceInside) {
  for (const bool moves : {false, true}) {
    const Ask as{.steps = moves ? 4u : 1u, .frames = moves ? 2u : 1u};
    const auto drawn = [&](Has has, Pictures& out) {
      Ask ask = as;
      ask.more = block(has, moves);
      draw(ask, out);
    };
    Pictures none, own;
    ASSERT_NO_FATAL_FAILURE(draw(as, none));
    ASSERT_NO_FATAL_FAILURE(drawn(Has::Colours, own));
    EXPECT_GT(apart(none.at(0), own.at(0)).second, 1000u);
    for (const Has has : {Has::Shader, Has::Skin, Has::Told}) {
      SCOPED_TRACE(testing::Message() << int(has) << (moves ? ", moving" : ""));
      Pictures out;
      ASSERT_NO_FATAL_FAILURE(drawn(has, out));
      expect_alike(own, out);
    }
  }
}

TEST_F(Materials, ASurfaceThatLetsLightThroughIsRefusedByName) {
  Pictures none;
  std::string why;
  ASSERT_NO_FATAL_FAILURE(draw({.by = By::Same, .more = [](eval::test::Package& s, U hills, U) { s.base(hills, P::Opacity, constant({0.5})); }}, none, &why));
  EXPECT_NE(why.find("lets light through there (its opacity is 0.5)"), why.npos) << why;
}

}  // namespace
}  // namespace palladion::render::source::test
