// What surfaces that wear a shader send on to others (C12 N6; eval/sent_light.h): a floor beside a wall, in the sun, seen from above.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/sent_light.h"
#include "palladion/ir/container.h"
#include "scene_build.h"
#include "shader_stage.h"
#include "table_build.h"

namespace jobs = palladion::daemon::jobs;
namespace et = palladion::eval::test;
namespace ev = palladion::eval;
namespace ir = palladion::ir;
namespace S = palladion::schema;

namespace {

using P = S::PropertyId;
using At = S::ShaderPoint;
using V3 = std::array<double, 3>;
using Light = ev::SentLight;

const std::string kLook = R"(import palladion.shader;
struct Plain : ISurfaceMaterial {
    struct Params { float3 colour; float metal, rough; float3 light; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.colour, p.metal, p.rough).emitting(p.light); }
};
struct Halves : ISurfaceMaterial {
    struct Params { float3 near, far; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(at.position.y < 0.0 ? p.near : p.far, 0.0, 0.5); }
};
struct Pictured : ISurfaceMaterial {
    struct Params { [Color] Tex2D picture; Sampler smp; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) { return metalRough(at.sample(p.picture, p.smp).rgb, 0.0, 0.5); }
};
struct Row : IDataTexel {
    struct Params { float3 colour; };
    typealias Texel = float4;
    static float4 eval(Params p, uint2 xy, uint2 extent, uint seed) { return float4(p.colour, 1.0); }
};
struct Even : ISurfaceMaterial {
    struct Params { float3 colour; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(p.colour, 0.0, 0.5); }
};
struct Clouds : ISurfaceMaterial {
    struct Params { float3 colour; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        float sum = 0.0;
        for (int k = 0; k < 1500; ++k) sum += sin(at.own.y * float(k)) * cos(at.own.z + float(k));
        return metalRough(p.colour * (1.0 + 1e-6 * sin(sum)), 0.0, 0.5);
    }
};
struct Shows : IPaintedSurface {
    struct Params { float3 dark, lit; };
    static const uint reads = 0u, lamps = 1u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(lerp(p.dark, p.lit, step(light.lamps[0].lit, 0.2, 0.01))); }
};
struct Answers : IPaintedSurface {
    struct Params { float3 colour, own; };
    static const uint reads = 0u, lamps = 1u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        return asLight(p.own + p.colour * (light.lamps[0].light * light.lamps[0].lit.value + light.rest + light.around));
    }
};
)";

std::string said(const ir::Diagnostics& d) {
  std::string s;
  for (const ir::Diagnostic& x : d.items()) s += std::string(x.code->code) + " " + x.file + ":" + std::to_string(x.line) + " " + x.message + "\n";
  return s;
}

struct Room {
  et::Rows s;
  std::uint32_t lit, wall, sun;

  /// `filled`: something in it asks for the light that things send on.
  explicit Room(V3 wall_colour, bool filled = true) {
    lit = s.group(0, S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    const auto sheet = [&](std::vector<double> corners, V3 colour) {
      S::MeshDataT m;
      m.positions = std::move(corners), m.indices = {0, 1, 2, 0, 2, 3}, m.uvs = {0, 0, 1, 0, 1, 1, 0, 1};
      flatbuffers::FlatBufferBuilder fbb;
      fbb.Finish(S::MeshData::Pack(fbb, &m));
      const std::uint32_t n = s.mesh(lit);
      s.pkg->composition->nodes[n]->kind.AsSurface()->source.AsMeshResource()->data =
          std::make_unique<S::ResourceRef>(s.ref({fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()}));
      s.base(n, P::BaseColor, et::constant({colour[0], colour[1], colour[2]}));
      return n;
    };
    sheet({-3, -4, 0, 5, -4, 0, 5, 4, 0, -3, 4, 0}, {.6, .6, .6});
    wall = sheet({-3, -4, 0, -3, 4, 0, -4, 4, 4, -4, -4, 4}, wall_colour);
    const auto camera = s.camera(lit);
    s.base(camera, P::Translation, et::constant({0, 0, 14}));
    s.base(camera, P::ExposureEv100, et::constant({9}));
    sun = s.light(lit);
    // Its light comes from its +Z, which is turned about y to lie half way to +X.
    s.base(sun, P::Rotation, et::constant({0, std::sin(M_PI / 8), 0, std::cos(M_PI / 8)}));
    s.base(sun, P::Illuminance, et::constant({3000}));
    if (filled) s.light(lit, S::LightKind::Sky);
    s.t().root = s.par({s.frames(4)});
  }
  std::uint32_t wear(At point, const std::string& type, const std::string& text = kLook) {
    const std::uint32_t n = s.shader(point, type, text);
    s.pkg->composition->nodes[wall]->kind.AsSurface()->shader = n;
    if (point == At::PaintedSurface) s.shader_of(n).lamps = {sun};
    return n;
  }
  void colour(std::uint32_t shader, const std::string& field, V3 v) { s.shader_value(shader, field, {v[0], v[1], v[2]}); }

  std::shared_ptr<const Light> light(unsigned threads = 0, double* seconds = nullptr) {
    ir::Diagnostics d;
    std::vector<std::pair<std::string, double>> took;
    jobs::BuildOptions options;
    options.threads = threads, options.stage_seconds = &took;
    const auto built = jobs::build_package(s.wire(), d, options);
    EXPECT_TRUE(built) << said(d);
    if (!built) return nullptr;
    if (seconds)
      for (const auto& [name, t] : took)
        if (name == "light") *seconds = t;
    file = built->file;
    const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
    std::string wrong;
    auto out = ev::held_sent_light(*c, wrong);
    EXPECT_EQ(wrong, "");
    return out;
  }
  std::vector<std::uint8_t> file;
};

/// What of a light, red, green and blue, comes back to the floor where `there` says so: the nearer places' most (sent_weight).
V3 back(const Light& light, Light::Of of, const std::function<bool(V3)>& there = [](V3) { return true; }, std::size_t moment = 0) {
  V3 out{};
  int many = 0;
  for (double x = -2.75; x < 5; x += .5)
    for (double y = -3.75; y < 4; y += .5) {
      if (!there({x, y, 0})) continue;
      ++many;
      double all = 0;
      V3 sum{};
      for (std::size_t k = 0; k < light.places.size(); ++k) {
        const V3& at = light.places[k];
        const double square = std::pow(at[0] - x, 2) + std::pow(at[1] - y, 2) + at[2] * at[2], p = 1 / std::pow(4.5 * double(light.reaches[k]), 2);
        const double w = p * std::pow(std::max(1 - square * p, 0.), 3);
        all += w;
        for (std::size_t l = 0; l < light.lights.size(); ++l)
          for (std::size_t c = 0; c < 3 && light.lights[l].of == of; ++c) sum[c] += w * double(light.at(moment, l, k)[c][0] + light.at(moment, l, k)[c][3]);
      }
      for (std::size_t c = 0; c < 3; ++c) out[c] += sum[c] / all;
    }
  for (double& v : out) v /= many;
  return out;
}
void alike(V3 a, V3 b, double within) {
  const double most = std::max({b[0], b[1], b[2]});
  EXPECT_GT(most, 0);
  for (std::size_t c = 0; c < 3; ++c) EXPECT_NEAR(a[c], b[c], within * most) << a[0] << " " << a[1] << " " << a[2] << ", and " << b[0] << " " << b[1] << " " << b[2];
}
constexpr V3 kGrey{.5, .5, .5}, kRed{.7, .05, .04}, kBlue{.05, .1, .7};

TEST(ShaderLight, AShadersColourLightsTheFloorAsAPlainOneDoes) {
  Room plain(kRed), worn(kGrey), grey(kGrey);
  const auto n = worn.wear(At::SurfaceMaterial, "Plain");
  worn.colour(n, "colour", kRed), worn.colour(n, "light", {0, 0, 0});
  worn.s.shader_value(n, "metal", {0}), worn.s.shader_value(n, "rough", {.5});
  const auto a = plain.light(), b = worn.light(), c = grey.light();
  ASSERT_TRUE(a && b && c);
  alike(back(*b, Light::Of::Lamp), back(*a, Light::Of::Lamp), .01);
  const auto by_the_wall = [](V3 p) { return p[0] < 0; };
  const V3 red = back(*b, Light::Of::Lamp, by_the_wall), none = back(*c, Light::Of::Lamp, by_the_wall);
  EXPECT_GT(red[0], 3 * red[2]);
  EXPECT_NEAR(none[0], none[2], .05 * none[0]);
}

TEST(ShaderLight, ItsMetalAndItsOwnLightCountToo) {
  // The same as numbers of the surface and as the shader's answer.
  for (const bool shines : {false, true}) {
    const V3 light = shines ? V3{900, 90, 20} : V3{0, 0, 0};
    // Without anything else that asks, what gives light is reason enough.
    Room plain(kRed, !shines), worn(kGrey, !shines);
    if (shines) plain.s.base(plain.wall, P::Emission, et::constant({light[0], light[1], light[2]}));
    plain.s.base(plain.wall, P::Metalness, et::constant({.8}));
    plain.s.base(plain.wall, P::Roughness, et::constant({.4}));
    const auto n = worn.wear(At::SurfaceMaterial, "Plain");
    worn.colour(n, "colour", kRed), worn.colour(n, "light", light);
    worn.s.shader_value(n, "metal", {.8}), worn.s.shader_value(n, "rough", {.4});
    const auto a = plain.light(), b = worn.light();
    ASSERT_TRUE(a && b) << shines;
    alike(back(*b, Light::Of::Lamp), back(*a, Light::Of::Lamp), .02);
    if (shines) alike(back(*b, Light::Of::Glow), back(*a, Light::Of::Glow), .02);
  }
  Room dark(kGrey, false);
  const auto n = dark.wear(At::SurfaceMaterial, "Halves");
  dark.colour(n, "near", kRed), dark.colour(n, "far", kBlue);
  EXPECT_FALSE(dark.light()) << "nothing asks for it";
}

TEST(ShaderLight, APatternCountsWhereItIs) {
  Room worn(kGrey);
  const auto n = worn.wear(At::SurfaceMaterial, "Halves");
  worn.colour(n, "near", kRed), worn.colour(n, "far", kBlue);
  const auto light = worn.light();
  ASSERT_TRUE(light);
  const V3 near = back(*light, Light::Of::Lamp, [](V3 p) { return p[0] < 0 && p[1] < -1.5; }), far = back(*light, Light::Of::Lamp, [](V3 p) { return p[0] < 0 && p[1] > 1.5; });
  EXPECT_GT(near[0], 1.5 * near[2]);
  EXPECT_GT(far[2], 1.5 * far[0]);
}

TEST(ShaderLight, EachCopyHasItsOwnNumbers) {
  // The wall is two copies of its one half, the shader's colour by the row.
  Room worn(kGrey);
  auto& s = worn.s;
  const auto n = worn.wear(At::SurfaceMaterial, "Even");
  const auto colour = s.shader_value(n, "colour", {0, 0, 0});
  const auto table = s.table(2);
  s.constants(table, "at", et::Kind::Place, 3, {0, 0, 0, 0, 4, 0});
  s.constants(table, "paint", et::Kind::Number, 3, {float(kRed[0]), float(kRed[1]), float(kRed[2]), float(kBlue[0]), float(kBlue[1]), float(kBlue[2])});
  S::CopiesT c;
  c.table = table, c.place = 0;
  S::NodeKindUnion k;
  k.Set(std::move(c));
  const auto copies = s.add(std::move(k), worn.lit, "Copies");
  S::MeshDataT m;
  m.positions = {-3, -4, 0, -3, 0, 0, -4, 0, 4, -4, -4, 4}, m.indices = {0, 1, 2, 0, 2, 3};
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::MeshData::Pack(fbb, &m));
  const auto half = s.mesh(copies);
  auto& surface = *s.pkg->composition->nodes[half]->kind.AsSurface();
  surface.source.AsMeshResource()->data = std::make_unique<S::ResourceRef>(s.ref({fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()}));
  surface.shader = n;
  s.pkg->composition->nodes[worn.wall]->kind.AsSurface()->shader = 0xFFFFFFFFu;
  s.base(worn.wall, P::Visible, et::constant({0}));
  s.pkg->composition->nodes[colour]->properties.clear();
  s.base(colour, P::ShaderElement, et::expr({s.b.column(s.reads(table, 1, 0)).id, s.b.column(s.reads(table, 1, 1)).id, s.b.column(s.reads(table, 1, 2)).id, s.b.constant(0).id}));
  const auto light = worn.light();
  ASSERT_TRUE(light);
  const V3 near = back(*light, Light::Of::Lamp, [](V3 p) { return p[0] < 0 && p[1] < -1.5; }), far = back(*light, Light::Of::Lamp, [](V3 p) { return p[0] < 0 && p[1] > 1.5; });
  EXPECT_GT(near[0], 1.5 * near[2]);
  EXPECT_GT(far[2], 1.5 * far[0]);
}

TEST(ShaderLight, ItIsAskedAtEachMoment) {
  // A sign that goes from red to blue in a second, by night.
  Room worn(kGrey);
  auto& s = worn.s;
  std::erase_if(s.pkg->composition->nodes[worn.sun]->properties, [](const auto& p) { return p->id == P::Illuminance; });
  s.base(worn.sun, P::Illuminance, et::constant({3}));
  const auto n = worn.wear(At::SurfaceMaterial, "Plain");
  worn.colour(n, "colour", kGrey), s.shader_value(n, "metal", {0}), s.shader_value(n, "rough", {.5});
  const auto shines = s.shader_value(n, "light", {0, 0, 0});
  s.t().root = s.par({s.frames(60)});
  s.pkg->composition->nodes[shines]->properties.clear();
  const auto goes = [&](double from, double to) { return (s.b.constant(from) + s.b.time() * (to - from)).id; };
  s.base(shines, P::ShaderElement, et::expr({goes(900, 20), goes(30, 30), goes(20, 900), s.b.constant(0).id}));
  const auto light = worn.light();
  ASSERT_TRUE(light);
  ASSERT_GT(light->frames.size(), 1u);
  const V3 first = back(*light, Light::Of::Glow), last = back(*light, Light::Of::Glow, [](V3) { return true; }, light->frames.size() - 1);
  EXPECT_GT(first[0], 3 * first[2]);
  EXPECT_GT(last[2], 3 * last[0]);
}

TEST(ShaderLight, ATextureCounts) {
  const auto codes = [](V3 light) {
    std::array<std::uint8_t, 4> o{0, 0, 0, 255};
    for (std::size_t k = 0; k < 3; ++k) o[k] = std::uint8_t(std::lround(255 * (1.055 * std::pow(light[k], 1 / 2.4) - .055)));
    return o;
  };
  // An image of red stripes on blue: from afar their mean.
  std::vector<std::uint8_t> pixels;
  for (std::uint32_t k = 0; k < 300 * 200; ++k)
    for (const std::uint8_t c : codes(k % 300 % 2 ? kRed : kBlue)) pixels.push_back(c);
  Room pictured(kGrey);
  const auto n = pictured.wear(At::SurfaceMaterial, "Pictured");
  pictured.s.shader_texture(n, "picture", et::image_data(300, 200, pixels));
  Room mean({(kRed[0] + kBlue[0]) / 2, (kRed[1] + kBlue[1]) / 2, (kRed[2] + kBlue[2]) / 2});
  const auto a = pictured.light(), b = mean.light();
  ASSERT_TRUE(a && b);
  alike(back(*a, Light::Of::Lamp), back(*b, Light::Of::Lamp), .02);
  // And one that another shader makes.
  std::string text = kLook;
  text.replace(text.find("[Color] Tex2D picture"), 21, "Tex2D picture");
  Room made(kGrey), red(kRed);
  const auto row = made.s.shader(At::DataTexel, "Row", text), m = made.wear(At::SurfaceMaterial, "Pictured", text);
  made.colour(row, "colour", kRed);
  made.s.shader_texture(m, "picture", {}, row);
  const auto c = made.light(), e = red.light();
  ASSERT_TRUE(c && e);
  alike(back(*c, Light::Of::Lamp), back(*e, Light::Of::Lamp), .01);
}

TEST(ShaderLight, WhatIsPaintedSendsWhatItShowsInTheLight) {
  Room plain(kRed), shows(kGrey), answers(kGrey);
  const auto n = shows.wear(At::PaintedSurface, "Shows");
  shows.colour(n, "dark", {.02, .02, .3}), shows.colour(n, "lit", kRed);
  const auto m = answers.wear(At::PaintedSurface, "Answers");
  answers.colour(m, "colour", kRed), answers.colour(m, "own", {0, 0, 40});
  const auto a = plain.light(), b = shows.light(), c = answers.light();
  ASSERT_TRUE(a && b && c);
  // A plain one mirrors a little of the light besides, which has no colour.
  alike(back(*b, Light::Of::Lamp), back(*a, Light::Of::Lamp), .1);
  alike(back(*c, Light::Of::Lamp), back(*a, Light::Of::Lamp), .1);
  const V3 glow = back(*c, Light::Of::Glow);
  EXPECT_GT(glow[2], 1);
  EXPECT_LT(glow[0], .1 * glow[2]);
  EXPECT_LT(back(*b, Light::Of::Glow)[2], 1e-6) << "a drawing's shade is no light";
}

TEST(ShaderLight, WhereAShaderHasNoAnswerItsBaseColourStands) {
  struct Mute final : ev::SurfaceAnswers {
    struct None final : Call {
      void at(std::span<const ev::SurfacePoint> points, std::span<ev::SurfaceAnswer> answers) const override {
        for (std::size_t i = 0; i < points.size(); ++i) answers[i] = {.known = false, .matte = {0, 1, 0}, .glow = {5, 5, 5}, .steps = 9};
      }
      std::shared_ptr<const Call> with(std::span<const Own>) const override { return nullptr; }
    };
    std::shared_ptr<const Call> call(std::uint32_t, const ev::EvaluatedScene&) override { return std::make_shared<None>(); }
  };
  Room worn(kRed);
  worn.s.base(worn.wall, P::Roughness, et::constant({1}));
  Room plain(kRed);
  plain.s.base(plain.wall, P::Roughness, et::constant({1}));
  worn.colour(worn.wear(At::SurfaceMaterial, "Even"), "colour", kGrey);
  ASSERT_TRUE(worn.light() && plain.light());
  ir::Diagnostics d;
  const auto a = ir::parse_container(worn.file, ir::Verify::Full, d), b = ir::parse_container(plain.file, ir::Verify::Full, d);
  const auto dumb = ev::bake_sent_light(*a, d, {.answers = [](const auto&, const auto&) { return std::make_unique<Mute>(); }});
  const auto nobody = ev::bake_sent_light(*a, d), flat = ev::bake_sent_light(*b, d);
  ASSERT_TRUE(dumb && nobody && flat);
  EXPECT_EQ(dumb->numbers, flat->numbers);
  EXPECT_EQ(nobody->numbers, flat->numbers);
}

TEST(ShaderLight, TheSameOnAnyNumberOfThreadsAndADearShaderIsNoStop) {
  const auto of = [](unsigned threads, const std::string& type, double* seconds = nullptr, V3 colour = kRed) {
    Room worn(kGrey);
    const auto n = worn.wear(At::SurfaceMaterial, type);
    if (type == "Halves") worn.colour(n, "near", colour), worn.colour(n, "far", kBlue);
    else worn.colour(n, "colour", colour);
    EXPECT_TRUE(worn.light(threads, seconds));
    return worn.file;
  };
  for (const std::string type : {"Halves", "Clouds"}) {
    const auto one = of(1, type);
    EXPECT_EQ(one, of(3, type)) << type;
    EXPECT_EQ(one, of(0, type)) << type;
    EXPECT_NE(one, of(0, type, nullptr, {.6, .3, .1})) << type << ": another number is other light";
  }
  Room bare(kGrey);
  double without = 0, light = 0, dear = 0;
  bare.light(0, &without), of(0, "Halves", &light), of(0, "Clouds", &dear);
  std::printf("the light's stage: %.1f ms without a shader, %.1f ms with a light one, %.1f ms with a dear one\n", 1e3 * without, 1e3 * light, 1e3 * dear);
}

/// What the light of a scene takes, whose wire form is the file $WIRE; on $THREADS.
TEST(ShaderLight, DISABLED_TimesOfAScene) {
  std::ifstream file(std::getenv("WIRE"), std::ios::binary);
  const std::vector<std::uint8_t> wire{std::istreambuf_iterator<char>(file), {}};
  const unsigned threads = std::getenv("THREADS") ? unsigned(std::atoi(std::getenv("THREADS"))) : 0;
  ir::Diagnostics d;
  auto b = ir::PackageBuild::from_wire(wire, d);
  ASSERT_TRUE(b && ir::validate_stage(*b, d)) << said(d);
  jobs::detail::ShaderStage shaders(*b);
  ASSERT_TRUE(jobs::typeset_stage(*b, d, {}) && jobs::glyph_stage(*b, d) && ir::solve_stage(*b, d) && ir::resolve_stage(*b, d) && jobs::layout_stage(*b, d) && ir::bake_stage(*b, d) &&
              shaders.write(*b, d))
      << said(d);
  const auto so_far = b->closed_so_far(d);
  ASSERT_TRUE(so_far) << said(d);
  const auto c = ir::parse_container(so_far->file, ir::Verify::Structure, d);
  for (const bool asks : {false, true, true}) {
    ev::SentLightOptions::Times t;
    const auto began = std::chrono::steady_clock::now();
    const auto out = ev::bake_sent_light(*c, d, {.threads = threads, .answers = asks ? shaders.answers() : ev::OpenSurfaceAnswers{}, .times = &t});
    const double all = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    ASSERT_TRUE(out) << said(d);
    std::printf("%s: %.0f ms, of which %.1f asked shaders at %u points in %.2f million steps; gathered %.0f, traced %.0f, fitted %.0f; %u triangles, %zu places, %zu moments\n", asks ? "with shaders" : "without",
                all, 1e3 * t.asked, t.answers, 1e-6 * double(t.steps), 1e3 * t.gathered, 1e3 * t.traced, 1e3 * t.fitted, t.triangles, out->places.size(), out->frames.size());
    for (std::size_t l = 0; l < out->lights.size(); ++l) {
      V3 mean{};
      for (std::size_t k = 0; k < out->places.size(); ++k)
        for (std::size_t x = 0; x < 3; ++x) mean[x] += double(out->at(0, l, k)[x][0]) / double(out->places.size());
      if (mean != V3{}) std::printf("  light %d of node %u: %.4g %.4g %.4g\n", int(out->lights[l].of), out->lights[l].node, mean[0], mean[1], mean[2]);
    }
  }
}

}  // namespace
