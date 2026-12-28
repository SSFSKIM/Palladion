// What surfaces that wear a shader send on to others (C12 N6; eval/sent_light.h): a floor beside a wall, in the sun, seen from above.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <utility>

#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/opened_package.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/sent_light.h"
#include "palladion/eval/sent_light_kept.h"
#include "palladion/eval/stand_ins.h"
#include "palladion/ir/light_colour.h"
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
struct Sided : ISurfaceMaterial {
    struct Params { float3 front, back; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(at.front ? p.front : p.back, 0.0, 0.5); }
};
struct Valued : ISurfaceMaterial {
    struct Params { float3 colour; };
    static const uint reads = kReadsColor;
    // The colour where the corners' own colours change as they do on the sheet, two ways that the point says how long they are.
    static Material eval(Params p, MaterialPoint at) {
        const float wide = length(at.positionX), high = length(at.positionY);
        const bool goes = abs(length(float2(at.colorX.x / wide, at.colorY.x / high)) - 0.125) < 0.01;
        return metalRough(goes ? p.colour : float3(0.0, 1.0, 0.0), 0.0, 0.5);
    }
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
struct Sign : ISurfaceMaterial {
    struct Params { float3 ahead, behind; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(0.0, 0.0, 1.0).emitting(at.front ? p.ahead : p.behind); }
};
struct Looked : ISurfaceMaterial {
    struct Params { float3 near, far; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(at.frame < 12.0 && dot(at.toEye, at.normal) > 0.99 ? p.near : p.far, 0.0, 0.5); }
};
struct Dear : ISurfaceMaterial {
    struct Params { float3 colour; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) {
        float sum = 0.0;
        for (int k = 0; k < 30000; ++k) sum += sin(at.own.y * float(k));
        return metalRough(p.colour * (1.0 + 1e-6 * sin(sum)), 0.0, 0.5);
    }
};
struct Woven : IDataPasses {
    struct Params { float3 colour; int rounds; };
    typealias Texel = float4;
    static int passes(Params p, int2 extent) { return 6; }
    static float4 eval(Params p, uint2 xy, uint2 extent, Pass pass, Texels<float4> before, uint seed) {
        float sum = 0.0;
        for (int k = 0; k < clamp(p.rounds, 0, 5000); ++k) sum += sin(float(xy.x) * float(k));
        const int2 q = int2(xy), most = int2(extent) - 1;
        const float4 now = pass.first ? float4(p.colour, 1.0) * (1.0 + 0.1 * float((xy.x + xy.y) & 1u))
                                      : 0.5 * before.load(q) + 0.25 * (before.load(min(q + int2(1, 0), most)) + before.load(min(q + int2(0, 1), most)));
        return now * (1.0 + 1e-6 * sin(sum));
    }
};
struct Based : ISurfaceMaterial {
    struct Params { float much; };
    static const uint reads = 0u;
    static Material eval(Params p, MaterialPoint at) { return metalRough(at.base * p.much, 0.0, 0.5); }
};
// Bright gilt on a dark ground, a quarter of it.
struct Gilt : ISurfaceMaterial {
    struct Params { float3 gold, ground; };
    static const uint reads = kReadsUv;
    static Material eval(Params p, MaterialPoint at) { return at.uv.x < 0.25 ? metalRough(p.gold, 1.0, 0.2) : metalRough(p.ground, 0.0, 0.6); }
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
  std::uint32_t lit, wall, sun, camera;

  /// `filled`: something in it asks for the light that things send on.
  explicit Room(V3 wall_colour, bool filled = true) {
    lit = s.group(0, S::Embedding::Inherit, S::RadiometricDomain::SceneReferred);
    sheet({-3, -4, 0, 5, -4, 0, 5, 4, 0, -3, 4, 0}, {.6, .6, .6});
    wall = sheet({-3, -4, 0, -3, 4, 0, -4, 4, 4, -4, -4, 4}, wall_colour);
    camera = s.camera(lit);
    s.base(camera, P::Translation, et::constant({0, 0, 14}));
    s.base(camera, P::ExposureEv100, et::constant({9}));
    sun = s.light(lit);
    // Its light comes from its +Z, which is turned about y to lie half way to +X.
    s.base(sun, P::Rotation, et::constant({0, std::sin(M_PI / 8), 0, std::cos(M_PI / 8)}));
    s.base(sun, P::Illuminance, et::constant({3000}));
    if (filled) s.light(lit, S::LightKind::Sky);
    s.t().root = s.par({s.frames(4)});
  }
  /// Four corners, whose own colours are `colours`.
  std::uint32_t sheet(std::vector<double> corners, V3 colour, std::vector<float> colours = {}, std::uint32_t in = 0) {
    const std::uint32_t n = s.mesh(in ? in : lit);
    data(n, std::move(corners), std::move(colours));
    s.base(n, P::BaseColor, et::constant({colour[0], colour[1], colour[2]}));
    return n;
  }
  void data(std::uint32_t mesh, std::vector<double> corners, std::vector<float> colours = {}) {
    S::MeshDataT m;
    m.positions = std::move(corners), m.colors = std::move(colours), m.indices = {0, 1, 2, 0, 2, 3}, m.uvs = {0, 0, 1, 0, 1, 1, 0, 1};
    flatbuffers::FlatBufferBuilder fbb;
    fbb.Finish(S::MeshData::Pack(fbb, &m));
    s.pkg->composition->nodes[mesh]->kind.AsSurface()->source.AsMeshResource()->data =
        std::make_unique<S::ResourceRef>(s.ref({fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()}));
  }
  /// The camera elsewhere in the plane of x and z, `aside` turned about y.
  void film(V3 from, double aside) {
    std::erase_if(s.pkg->composition->nodes[camera]->properties, [](const auto& p) { return p->id == P::Translation; });
    s.base(camera, P::Translation, et::constant({from[0], from[1], from[2]}));
    s.base(camera, P::Rotation, et::constant({0, std::sin(aside / 2), 0, std::cos(aside / 2)}));
  }
  void night() {
    std::erase_if(s.pkg->composition->nodes[sun]->properties, [](const auto& p) { return p->id == P::Illuminance; });
    s.base(sun, P::Illuminance, et::constant({3}));
  }
  /// "Plain", whose own light goes from one colour to the other in a second, and then is still for `after` frames.
  void shines_from_to(std::uint32_t plain, V3 from, V3 to, std::int64_t after = 0) {
    colour(plain, "colour", {.5, .5, .5}), s.shader_value(plain, "metal", {0}), s.shader_value(plain, "rough", {.5});
    const auto shines = s.shader_value(plain, "light", {0, 0, 0});
    s.t().root = s.par({s.frames(60 + after)});
    s.pkg->composition->nodes[shines]->properties.clear();
    const auto goes = [&](std::size_t c) { return (s.b.constant(from[c]) + min(s.b.time(), s.b.constant(1)) * (to[c] - from[c])).id; };
    s.base(shines, P::ShaderElement, et::expr({goes(0), goes(1), goes(2), s.b.constant(0).id}));
  }
  /// Instead of the wall, copies of a sheet, each with its row's `paint` as the shader's `field`.
  std::uint32_t copies(std::uint32_t shader, const std::string& field, std::vector<double> corners, std::vector<float> places, std::vector<float> paint) {
    const auto value = s.shader_value(shader, field, {0, 0, 0});
    const auto table = s.table(std::uint32_t(places.size() / 3));
    s.constants(table, "at", et::Kind::Place, 3, std::move(places));
    s.constants(table, "paint", et::Kind::Number, 3, std::move(paint));
    S::CopiesT c;
    c.table = table, c.place = 0;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    const auto node = s.add(std::move(k), lit, "Copies");
    const auto one = sheet(std::move(corners), {.5, .5, .5}, {}, node);
    s.pkg->composition->nodes[one]->kind.AsSurface()->shader = shader;
    s.pkg->composition->nodes[wall]->kind.AsSurface()->shader = 0xFFFFFFFFu;
    s.base(wall, P::Visible, et::constant({0}));
    s.pkg->composition->nodes[value]->properties.clear();
    s.base(value, P::ShaderElement, et::expr({s.b.column(s.reads(table, 1, 0)).id, s.b.column(s.reads(table, 1, 1)).id, s.b.column(s.reads(table, 1, 2)).id, s.b.constant(0).id}));
    return one;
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
    options.threads = threads, options.stage_seconds = &took, options.kept_light = kept;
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
  ev::KeptSentLight* kept = nullptr;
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

TEST(ShaderLight, ABodyThatIsCutIsAskedOnItsSkinAlone) {
  const auto cut = [](bool worn) {
    Room r(kGrey);
    std::vector<double> p;
    for (int k = 0; k < 8; ++k)
      for (std::size_t a = 0; a < 3; ++a) p.push_back((k >> a & 1) ? std::array{1., 2., 2.}[a] : std::array{-1., -2., 0.}[a]);
    const auto solid = r.s.mesh(r.lit);
    r.s.resources.back() = et::mesh_data(p, {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5});
    r.s.base(solid, P::BaseColor, et::constant({kRed[0], kRed[1], kRed[2]}));
    r.s.pkg->composition->nodes[solid]->kind.AsSurface()->body = true;
    if (worn) {
      const auto n = r.s.shader(At::SurfaceMaterial, "Plain", kLook);
      r.colour(n, "colour", kRed), r.colour(n, "light", {0, 0, 0}), r.s.shader_value(n, "metal", {0}), r.s.shader_value(n, "rough", {.5});
      r.s.pkg->composition->nodes[solid]->kind.AsSurface()->shader = n;
    }
    S::CutterT c;
    c.shape = S::CutterShape::HalfSpace;
    S::NodeKindUnion k;
    k.Set(std::move(c));
    const auto cutter = r.s.add(std::move(k), r.lit, "Cutter");
    r.s.base(cutter, P::Rotation, et::constant({.5, .5, .5, .5})), r.s.base(cutter, P::Translation, et::constant({.2, 0, 0}));  // its z along x
    r.s.pkg->composition->nodes[solid]->cut_by = {cutter};
    r.s.base(solid, P::CutColor, et::constant({kBlue[0], kBlue[1], kBlue[2]}));
    return r.light();
  };
  const auto a = cut(false), b = cut(true);
  ASSERT_TRUE(a && b);
  alike(back(*b, Light::Of::Lamp), back(*a, Light::Of::Lamp), .02);
}

TEST(ShaderLight, ItsFrontIsTheFormulasWhicheverWayItIsGiven) {
  const auto sided = [](bool backwards) {
    Room r(kGrey);
    auto& b = r.s.b;
    const auto u = b.param(0), v = b.param(1);
    const auto wall = r.s.surface(r.lit, b.constant(-3) - v * .5, b.constant(-4) + u * 8.0, v * 2.0);  // cross(u, v) looks over the floor
    if (backwards) {
      auto& f = *r.s.pkg->composition->nodes[wall]->kind.AsSurface()->source.AsParametricSurface();
      std::swap(f.u_min, f.u_max);
    }
    const auto n = r.wear(At::SurfaceMaterial, "Sided");
    r.colour(n, "front", kRed), r.colour(n, "back", kBlue);
    r.s.pkg->composition->nodes[r.wall]->kind.AsSurface()->shader = 0xFFFFFFFFu;
    r.s.base(r.wall, P::Visible, et::constant({0}));
    r.s.pkg->composition->nodes[wall]->kind.AsSurface()->shader = n;
    return r.light();
  };
  for (const bool backwards : {false, true}) {
    const auto light = sided(backwards);
    ASSERT_TRUE(light);
    const V3 red = back(*light, Light::Of::Lamp, [](V3 p) { return p[0] < 0; });
    EXPECT_GT(red[0], 1.5 * red[2]) << backwards;
  }
}

TEST(ShaderLight, HowTheCornersColoursChangeIsToldToo) {
  Room plain(kRed), worn(kGrey);
  // Along y, 8 long, from 0 to 1.
  worn.data(worn.wall, {-3, -4, 0, -3, 4, 0, -4, 4, 4, -4, -4, 4}, {0, 0, 0, 1, 1, 1, 1, 1, 1, 0, 0, 0});
  worn.colour(worn.wear(At::SurfaceMaterial, "Valued"), "colour", kRed);
  const auto a = plain.light(), b = worn.light();
  ASSERT_TRUE(a && b);
  alike(back(*b, Light::Of::Lamp), back(*a, Light::Of::Lamp), .02);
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
  worn.copies(worn.wear(At::SurfaceMaterial, "Even"), "colour", {-3, -4, 0, -3, 0, 0, -4, 0, 4, -4, -4, 4}, {0, 0, 0, 0, 4, 0},
              {float(kRed[0]), float(kRed[1]), float(kRed[2]), float(kBlue[0]), float(kBlue[1]), float(kBlue[2])});
  const auto light = worn.light();
  ASSERT_TRUE(light);
  const V3 near = back(*light, Light::Of::Lamp, [](V3 p) { return p[0] < 0 && p[1] < -1.5; }), far = back(*light, Light::Of::Lamp, [](V3 p) { return p[0] < 0 && p[1] > 1.5; });
  EXPECT_GT(near[0], 1.5 * near[2]);
  EXPECT_GT(far[2], 1.5 * far[0]);
}

TEST(ShaderLight, OneCopyOfManyThatGivesLightIsReasonEnough) {
  Room worn(kGrey, false);
  const auto n = worn.wear(At::SurfaceMaterial, "Sign");
  worn.colour(n, "ahead", {0, 0, 0});
  std::vector<float> places, paint;
  for (int k = 0; k < 400; ++k) {
    places.insert(places.end(), {float(k % 20) * .4f - 3, float(k / 20) * .4f - 4, 1});
    for (int c = 0; c < 3; ++c) paint.push_back(k == 237 ? 9e4f : 0);
  }
  worn.copies(n, "behind", {0, 0, 0, .3, 0, 0, .3, .3, 0, 0, .3, 0}, places, paint);
  const auto light = worn.light();
  ASSERT_TRUE(light) << "it gives it to the floor behind it";
}

TEST(ShaderLight, WhatIsSentOnIsTheSameWhoeverFilmsIt) {
  // A sign that shines ahead, on the floor, filmed from before it and from behind it; and the same the other way round.
  const auto sign = [](bool ahead, bool from_behind) {
    Room worn(kGrey);
    const auto n = worn.wear(At::SurfaceMaterial, "Sign");
    worn.colour(n, "ahead", ahead ? V3{900, 900, 900} : V3{0, 0, 0}), worn.colour(n, "behind", ahead ? V3{0, 0, 0} : V3{900, 900, 900});
    if (from_behind) worn.film({-12, 0, 14}, -std::atan2(12, 14));
    const auto light = worn.light();
    EXPECT_TRUE(light);
    return light ? back(*light, Light::Of::Glow, [](V3 p) { return p[0] > 0; })[0] : 0;
  };
  const double front = sign(true, false);
  EXPECT_GT(front, 1);
  EXPECT_NEAR(sign(true, true), front, .15 * front);
  EXPECT_LT(sign(false, false), .02 * front);
  EXPECT_LT(sign(false, true), .02 * front);
  // And a shader that asks how large the picture is there, and from where it is seen.
  const auto looked = [](double height) {
    Room worn(kGrey);
    const auto n = worn.wear(At::SurfaceMaterial, "Looked");
    worn.colour(n, "near", kRed), worn.colour(n, "far", kBlue), worn.film({0, 0, height}, 0);
    return worn.light();
  };
  const auto a = looked(9), b = looked(40);
  ASSERT_TRUE(a && b);
  for (const auto& light : {a, b}) {
    const V3 of = back(*light, Light::Of::Lamp, [](V3 p) { return p[0] < 0; });
    EXPECT_GT(of[0], 3 * of[2]);
  }
}

TEST(ShaderLight, EachOfManySmallOnesIsAskedAgainAtEachMoment) {
  // Seven hundred signs by night, of a shader each, that go from red to blue in a second.
  Room worn(kGrey);
  auto& s = worn.s;
  worn.night();
  const auto n = worn.wear(At::SurfaceMaterial, "Plain");
  worn.shines_from_to(n, {900, 30, 20}, {20, 30, 900});
  for (int k = 0; k < 700; ++k) {
    const double x = k % 28 * .28 - 3, y = k / 28 * .3 - 4;
    s.pkg->composition->nodes[worn.sheet({x, y, 1, x, y + .1, 1, x + .1, y + .1, 1, x + .1, y, 1}, kGrey)]->kind.AsSurface()->shader = n;
  }
  const auto light = worn.light();
  ASSERT_TRUE(light);
  const V3 first = back(*light, Light::Of::Glow), last = back(*light, Light::Of::Glow, [](V3) { return true; }, light->frames.size() - 1);
  EXPECT_GT(first[0], 3 * first[2]);
  EXPECT_GT(last[2], 3 * last[0]);
}

TEST(ShaderLight, ItIsAskedAtEachMoment) {
  // A sign that goes from red to blue in a second, by night.
  Room worn(kGrey);
  worn.night();
  worn.shines_from_to(worn.wear(At::SurfaceMaterial, "Plain"), {900, 30, 20}, {20, 30, 900});
  const auto light = worn.light();
  ASSERT_TRUE(light);
  ASSERT_GT(light->frames.size(), 1u);
  const V3 first = back(*light, Light::Of::Glow), last = back(*light, Light::Of::Glow, [](V3) { return true; }, light->frames.size() - 1);
  EXPECT_GT(first[0], 3 * first[2]);
  EXPECT_GT(last[2], 3 * last[0]);
}

TEST(ShaderLight, WhereNothingChangesIsKeptWithTheLight) {
  // A sign that goes from red to blue in a second, by night, and is still for another.
  Room worn(kGrey);
  worn.night();
  worn.shines_from_to(worn.wear(At::SurfaceMaterial, "Plain"), {900, 30, 20}, {20, 30, 900}, 60);
  const auto light = worn.light();
  ASSERT_TRUE(light);
  const auto& frames = light->frames;
  ASSERT_GT(frames.size(), 1u);
  ASSERT_EQ(light->gone.size(), std::size_t(frames.back() - frames.front()) + 1);
  // What shines comes back red at first and then blue: how much less of the one than of the other at a frame.
  const auto red = [&](std::int64_t frame) {
    const std::size_t k = std::min<std::size_t>(std::size_t(std::ranges::upper_bound(frames, frame) - frames.begin()), frames.size() - 1);
    const double on = frame >= frames.back() ? 1 : double(light->gone[std::size_t(frame - frames.front())]);
    const V3 a = back(*light, Light::Of::Glow, [](V3) { return true; }, k - 1), b = back(*light, Light::Of::Glow, [](V3) { return true; }, k);
    return (a[0] - a[2]) * (1 - on) + (b[0] - b[2]) * on;
  };
  const double from = red(0), to = red(frames.back());
  EXPECT_GT(from, 0);
  EXPECT_LT(to, 0);
  EXPECT_NEAR(red(30), (from + to) / 2, .15 * (from - to));
  for (std::int64_t f = 61; f < frames.back(); ++f) EXPECT_NEAR(red(f), to, .01 * (from - to)) << f;
}

TEST(ShaderLight, WhatIsKeptFromBuildToBuildIsOfTheSameShader) {
  ev::KeptSentLight kept;
  const auto of = [&](V3 colour, const std::string& text, bool keeps) {
    Room worn(kGrey);
    worn.kept = keeps ? &kept : nullptr;
    const auto n = worn.wear(At::SurfaceMaterial, "Plain", text);
    worn.colour(n, "colour", colour), worn.colour(n, "light", {0, 0, 0});
    worn.s.shader_value(n, "metal", {0}), worn.s.shader_value(n, "rough", {.5});
    const auto light = worn.light();
    return light ? light->numbers : std::vector<Light::Place>();
  };
  std::string edited = kLook;
  const auto at = edited.find("p.colour");
  ASSERT_NE(at, edited.npos);
  edited.replace(at, 8, "p.colour.bgr");
  // Each build finds what one of the same shader and numbers left, and none of another's.
  for (const auto& [colour, text] : {std::pair{kRed, kLook}, {kBlue, std::string(kLook)}, {kRed, edited}}) {
    const auto fresh = of(colour, text, false);
    ASSERT_FALSE(fresh.empty());
    const auto before = kept.counts();
    EXPECT_EQ(of(colour, text, true), fresh);
    EXPECT_EQ(kept.counts().found, before.found) << "it is another scene's";
    EXPECT_EQ(of(colour, text, true), fresh);
    EXPECT_EQ(kept.counts().found, before.found + 1);
  }
}

TEST(ShaderLight, AViewThroughAnotherCameraIsLitByWhatShadersSay) {
  const auto of = [](bool shader) {
    Room room(shader ? kGrey : kRed);
    if (shader) {
      const auto n = room.wear(At::SurfaceMaterial, "Plain");
      room.colour(n, "colour", kRed), room.colour(n, "light", {0, 0, 0}), room.s.shader_value(n, "metal", {0}), room.s.shader_value(n, "rough", {.5});
    }
    const auto camera = room.s.camera(room.lit);
    room.s.base(camera, P::Translation, et::constant({1, 1, 12}));
    room.s.base(camera, P::ExposureEv100, et::constant({9}));
    S::ViewT v;
    v.camera = camera;
    const auto view = room.s.view(std::move(v));
    const auto card = room.s.path(0, et::unit_square());
    room.s.paint_with(card, true, room.s.video_paint(view), S::PaintUnit::Box);
    EXPECT_TRUE(room.light());
    ir::Diagnostics d;
    const auto opened = ev::OpenedPackage::open(room.file, d);
    const auto seen = opened ? ev::OpenedPackage::view(opened, view, d) : nullptr;
    EXPECT_TRUE(seen) << said(d);
    const auto* given = opened ? opened->container().package()->baked()->given() : nullptr;
    EXPECT_TRUE(given && given->size() == 1 && given->Get(0)->sent_light()) << "its light is measured by itself";
    std::string wrong;
    return seen ? ev::held_sent_light(seen->container(), wrong) : nullptr;
  };
  const auto plain = of(false), worn = of(true);
  ASSERT_TRUE(plain && worn);
  alike(back(*worn, Light::Of::Lamp), back(*plain, Light::Of::Lamp), .01);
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

TEST(ShaderLight, WhereAShaderHasNoAnswerWhatStandsForItSends) {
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
  worn.data(worn.wall, {-3, -4, 0, -3, 4, 0, -4, 4, 4, -4, -4, 4}, {0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1, 0});  // its corners' own green
  worn.s.base(worn.wall, P::Roughness, et::constant({1}));
  Room plain(kGrey);  // which is what the shader draws all over
  worn.colour(worn.wear(At::SurfaceMaterial, "Even"), "colour", kGrey);
  ASSERT_TRUE(worn.light() && plain.light());
  ir::Diagnostics d;
  const auto a = ir::parse_container(worn.file, ir::Verify::Full, d), b = ir::parse_container(plain.file, ir::Verify::Full, d);
  const auto dumb = ev::bake_sent_light(*a, d, {.answers = [](const auto&, const auto&) { return std::make_unique<Mute>(); }});
  const auto nobody = ev::bake_sent_light(*a, d), flat = ev::bake_sent_light(*b, d);
  ASSERT_TRUE(dumb && nobody && flat);
  EXPECT_EQ(dumb->numbers, nobody->numbers);
  alike(back(*dumb, Light::Of::Lamp), back(*flat, Light::Of::Lamp), .01);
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

/// A scene built as far as its light, and who asks its shaders.
struct Asked {
  explicit Asked(const std::vector<std::uint8_t>& wire) {
    auto b = ir::PackageBuild::from_wire(wire, d);
    if (!b || !ir::validate_stage(*b, d)) return;
    shaders = std::make_unique<jobs::detail::ShaderStage>(*b);
    if (!jobs::typeset_stage(*b, d, {}) || !jobs::glyph_stage(*b, d) || !ir::solve_stage(*b, d) || !ir::resolve_stage(*b, d) || !jobs::layout_stage(*b, d) || !ir::moving_stage(*b, d) || !shaders->write(*b, d)) return;
    built = b->closed_so_far(d);
    if (built) package = ir::parse_container(built->file, ir::Verify::Structure, d);
  }
  ir::Diagnostics d;
  std::unique_ptr<jobs::detail::ShaderStage> shaders;
  decltype(std::declval<ir::PackageBuild&>().closed_so_far(std::declval<ir::Diagnostics&>())) built;  // the package's own bytes
  decltype(ir::parse_container({}, ir::Verify::Structure, std::declval<ir::Diagnostics&>())) package;
};

TEST(ShaderLight, WhatIsPaintedHasNoLightOfItsOwnByHoweverItGoesByALamp) {
  // By both together, by how much arrives and an angle that it works out itself; and past all shadows by the angle alone, the one that is told or its own,
  // and by the light's colour, which in the dark is no number.
  const std::vector<std::string> ways{"light * l.lit.value", "light * l.arrives.value * saturate(dot(at.normal, l.toLamp))", "light * l.facing.value", "light * saturate(dot(at.normal, l.toLamp))",
                                      "light / l.light.x * 1000.0 * l.lit.value"};
  std::array<float, 3> red{float(kRed[0]), float(kRed[1]), float(kRed[2])};
  ir::turn_to_light(red);  // as light has its colours
  for (std::size_t k = 0; k < ways.size(); ++k) {
    const std::string& by = ways[k];
    SCOPED_TRACE(by);
    Room worn(kGrey);
    const auto n = worn.wear(At::PaintedSurface, "By", R"(import palladion.shader;
struct By : IPaintedSurface {
    struct Params { float3 colour; };
    static const uint reads = 0u, lamps = 1u;
    static Answer eval(Params p, MaterialPoint at, Arriving light) {
        const ArrivingLamp l = light.lamps[0];
        return asLight(p.colour * l.)" + by + R"();
    }
};
)");
    worn.colour(n, "colour", kRed);
    Asked of(worn.s.wire());
    ASSERT_TRUE(of.package) << said(of.d);
    const auto scene = ev::SceneEvaluator::create(*of.package, of.d);
    ASSERT_TRUE(scene);
    const auto answers = of.shaders->answers()(*of.package, *scene);
    ASSERT_TRUE(answers);
    const auto call = answers->call(worn.wall, scene->evaluate(scene->grid().frame_start(0)));
    ASSERT_TRUE(call);
    ev::SurfacePoint point;
    point.x = {1, 0, 0}, point.y = {0, 1, 0}, point.normal = {0, 0, 1};
    ev::SurfaceAnswer a;
    call->at({&point, 1}, {&a, 1});
    ASSERT_TRUE(a.known);
    for (std::size_t c = 0; c < 3; ++c) {
      EXPECT_EQ(a.glow[c], 0);
      EXPECT_NEAR(a.matte[c], red[c] * (k == 2 || k == 3 ? 4 / 3.f : 1), 1e-3) << c;  // those two no shadow darkens
    }
  }
}

TEST(ShaderLight, APointHasOneAllowanceWhoeverAskedBefore) {
  // The surface reads a picture made in six passes, each of whose texels stands on three.
  std::string text = kLook;
  text.replace(text.find("[Color] Tex2D picture"), 21, "Tex2D picture");
  std::uint64_t light = 0;
  for (const int rounds : {4, 4000}) {
    Room worn(kGrey);
    const auto made = worn.s.shader(At::DataTexel, "Woven", text), n = worn.wear(At::SurfaceMaterial, "Pictured", text);
    worn.colour(made, "colour", kRed), worn.s.shader_value(made, "rounds", {double(rounds)});
    worn.s.shader_texture(n, "picture", {}, made);
    Asked of(worn.s.wire());
    ASSERT_TRUE(of.package) << said(of.d);
    const auto scene = ev::SceneEvaluator::create(*of.package, of.d);
    ASSERT_TRUE(scene);
    const auto answers = of.shaders->answers()(*of.package, *scene);
    ASSERT_TRUE(answers);
    const auto call = answers->call(worn.wall, scene->evaluate(scene->grid().frame_start(0)));
    ASSERT_TRUE(call);
    std::vector<ev::SurfacePoint> points(24);
    for (std::size_t k = 0; k < points.size(); ++k) {
      points[k].uv = {.3f + .004f * float(k % 7), .4f + .005f * float(k % 5)}, points[k].uv_x = {.01f, 0}, points[k].uv_y = {0, .01f};
      points[k].x = {1, 0, 0}, points[k].y = {0, 1, 0};
    }
    std::vector<ev::SurfaceAnswer> together(points.size()), turned(points.size());
    call->at(points, together);
    auto other = points;
    std::ranges::reverse(other);
    call->at(other, turned);
    std::ranges::reverse(turned);
    for (std::size_t k = 0; k < points.size(); ++k) {
      ev::SurfaceAnswer alone;
      call->at({&points[k], 1}, {&alone, 1});
      for (const ev::SurfaceAnswer& a : {together[k], turned[k]}) {
        EXPECT_EQ(a.known, alone.known) << k;
        EXPECT_EQ(a.matte, alone.matte) << k;
        EXPECT_EQ(a.steps, alone.steps) << k;
      }
      EXPECT_EQ(alone.known, rounds == 4) << k;
      if (rounds == 4) light = std::max(light, alone.steps);
      else EXPECT_EQ(alone.steps, 1'000'000u) << "all of a point's, and no more, whatever it is made of";
    }
  }
  EXPECT_GT(light, 6000u) << "and what the picture took is counted";
}

TEST(ShaderLight, ASceneHasOnePurse) {
  // By itself no reason to measure light: that is asked first, and the most of it.
  for (const bool filled : {false, true}) {
    Room worn(kGrey, filled);
    worn.colour(worn.wear(At::SurfaceMaterial, "Dear"), "colour", kRed);
    for (int k = 0; k < 20; ++k) {
      const double x = k * .4 - 3;
      const auto n = worn.s.shader(At::SurfaceMaterial, "Dear", kLook);
      worn.colour(n, "colour", kRed);
      worn.s.pkg->composition->nodes[worn.sheet({x, 2, 1, x + .3, 2, 1, x + .3, 2.3, 1, x, 2.3, 1}, kGrey)]->kind.AsSurface()->shader = n;
    }
    Asked of(worn.s.wire());
    ASSERT_TRUE(of.package) << said(of.d);
    std::uint32_t points = 0;
    for (const unsigned threads : {1u, 5u}) {
      ev::SentLightOptions::Times t;
      ASSERT_TRUE(ev::bake_sent_light(*of.package, of.d, {.threads = threads, .answers = of.shaders->answers(), .times = &t})) << said(of.d);
      EXPECT_GT(t.steps, 5'000'000u);
      EXPECT_LE(t.steps, 40'000'000u) << "what was begun is ended";
      std::printf("%u points, %.1f million steps\n", t.answers, 1e-6 * double(t.steps));
      if (points) EXPECT_EQ(t.answers, points);
      points = t.answers;
    }
  }
}

// ---- what stands for a surface that wears a shader (eval/stand_ins.h) ----

/// Of the room's wall, or another surface: what a build of it holds.
ev::StandIn stands(Room& room, std::uint32_t surface = 0) {
  room.light();
  ir::Diagnostics d;
  const auto c = ir::parse_container(room.file, ir::Verify::Full, d);
  std::string wrong;
  const auto all = c ? ev::held_stand_ins(*c->package(), wrong) : std::vector<ev::StandIn>{};
  EXPECT_EQ(wrong, "") << said(d);
  const auto at = std::ranges::find(all, surface ? surface : room.wall, &ev::StandIn::surface);
  EXPECT_NE(at, all.end());
  return at == all.end() ? ev::StandIn{0, {0}, {{}}, false} : *at;
}
void looks(const ev::StandLook& got, V3 color, V3 light, double metal, double rough, double within = .01) {
  for (std::size_t c = 0; c < 3; ++c) {
    EXPECT_NEAR(got.color[c], color[c], within) << c;
    EXPECT_NEAR(got.light[c], light[c], within * std::max({light[0], light[1], light[2], 1.})) << c;
  }
  EXPECT_NEAR(double(got.metalness), metal, .03);
  EXPECT_NEAR(double(got.roughness), rough, .03);
}
V3 mean(V3 a, V3 b, double of_b = .5) { return {a[0] + (b[0] - a[0]) * of_b, a[1] + (b[1] - a[1]) * of_b, a[2] + (b[2] - a[2]) * of_b}; }

TEST(StandIn, IsTheMeanOfWhatTheShaderDraws) {
  Room plain(kBlue);
  const auto n = plain.wear(At::SurfaceMaterial, "Plain");
  plain.colour(n, "colour", kRed), plain.colour(n, "light", {900, 90, 20}), plain.s.shader_value(n, "metal", {.8}), plain.s.shader_value(n, "rough", {.4});
  const ev::StandIn one = stands(plain);
  EXPECT_TRUE(one.told);
  ASSERT_EQ(one.looks.size(), 1u) << "nothing of it changes";
  looks(one.looks[0], kRed, {900, 90, 20}, .8, .4);
  // By area, and nothing of the colour that the surface is said to have.
  Room halves(kBlue);
  const auto h = halves.wear(At::SurfaceMaterial, "Halves");
  halves.colour(h, "near", kRed), halves.colour(h, "far", kGrey);
  looks(stands(halves).looks[0], mean(kRed, kGrey), {}, 0, .5, .02);
  // What a shader makes of the surface's own colour: that is still what it is told.
  Room based(kRed);
  based.s.shader_value(based.wear(At::SurfaceMaterial, "Based"), "much", {.5});
  looks(stands(based).looks[0], mean(kRed, {}), {}, 0, .5);
  // The light that is sent back, of which three quarters are the gilt's here.
  Room gilt(kBlue);
  const auto g = gilt.wear(At::SurfaceMaterial, "Gilt");
  gilt.colour(g, "gold", {.9, .9, .9}), gilt.colour(g, "ground", {.1, .1, .1});
  looks(stands(gilt).looks[0], {.3, .3, .3}, {}, .75, .5, .03);
}

TEST(StandIn, APictureAndAPaintedSurfaceHaveOneToo) {
  std::vector<std::uint8_t> pixels;
  for (std::uint32_t k = 0; k < 300 * 200; ++k)
    for (const double c : k % 300 < 100 ? kRed : kBlue) pixels.push_back(std::uint8_t(std::lround(255 * (1.055 * std::pow(c, 1 / 2.4) - .055))));
  std::vector<std::uint8_t> rgba;
  for (std::size_t k = 0; k < pixels.size(); k += 3) rgba.insert(rgba.end(), {pixels[k], pixels[k + 1], pixels[k + 2], 255});
  Room pictured(kGrey);
  pictured.s.shader_texture(pictured.wear(At::SurfaceMaterial, "Pictured"), "picture", et::image_data(300, 200, rgba));
  looks(stands(pictured).looks[0], mean(kRed, kBlue, 2. / 3), {}, 0, .5, .03);
  Room painted(kGrey);
  const auto n = painted.wear(At::PaintedSurface, "Shows");
  painted.colour(n, "dark", {.02, .02, .3}), painted.colour(n, "lit", kRed);
  looks(stands(painted).looks[0], kRed, {}, 0, 1, .02);
}

TEST(StandIn, GoesWithAShaderWhoseNumbersChange) {
  // From red to blue in a second, and still for one more.
  Room worn(kGrey);
  worn.shines_from_to(worn.wear(At::SurfaceMaterial, "Plain"), {900, 30, 20}, {20, 30, 900}, 60);
  const ev::StandIn s = stands(worn);
  EXPECT_GT(s.looks.size(), 1u);
  EXPECT_LE(s.looks.size(), 32u);
  const ev::FrameGrid grid(60, 1);
  for (const auto& [frame, of_b] : {std::pair{0, 0.}, {30, .5}, {60, 1.}, {119, 1.}}) looks(s.at(grid, grid.frame_start(frame)), {.5, .5, .5}, mean({900, 30, 20}, {20, 30, 900}, of_b), 0, .5, .05);
}

TEST(StandIn, IsFoundOfWhatIsSeenForAMoment) {
  Room worn(kGrey);
  worn.colour(worn.wear(At::SurfaceMaterial, "Even"), "colour", kRed);
  worn.s.t().root = worn.s.par({worn.s.frames(900)});
  std::erase_if(worn.s.pkg->composition->nodes[worn.wall]->properties, [](const auto& p) { return p->id == P::Visible; });
  auto& b = worn.s.b;
  const auto t = b.time();
  const auto one = b.constant(1), none = b.constant(0);
  worn.s.base(worn.wall, P::Visible, et::expr({select(lt(t, b.constant(3.2)), none, select(lt(t, b.constant(3.6)), one, none)).id}));
  looks(stands(worn).looks[0], kRed, {}, 0, .5);
}

TEST(StandIn, OfCopiesIsTheMeanOfAFewRows) {
  Room worn(kGrey);
  const auto one = worn.copies(worn.wear(At::SurfaceMaterial, "Even"), "colour", {-3, -4, 0, -3, 0, 0, -4, 0, 4, -4, -4, 4}, {0, 0, 0, 0, 4, 0},
                               {float(kRed[0]), float(kRed[1]), float(kRed[2]), float(kBlue[0]), float(kBlue[1]), float(kBlue[2])});
  looks(stands(worn, one).looks[0], mean(kRed, kBlue), {}, 0, .5);
}

TEST(StandIn, WhatCantBeToldIsGreyAndIsNamed) {
  std::string text = kLook;
  text.replace(text.find("[Color] Tex2D picture"), 21, "Tex2D picture");
  Room worn(kRed);
  const auto made = worn.s.shader(At::DataTexel, "Woven", text), n = worn.wear(At::SurfaceMaterial, "Pictured", text);
  worn.colour(made, "colour", kRed), worn.s.shader_value(made, "rounds", {4000});
  worn.s.shader_texture(n, "picture", {}, made);
  const ev::StandIn s = stands(worn);
  EXPECT_FALSE(s.told);
  const double grey = .2126 * kRed[0] + .7152 * kRed[1] + .0722 * kRed[2];
  looks(s.looks[0], {grey, grey, grey}, {}, 0, 1);
  Asked of(worn.s.wire());
  ASSERT_TRUE(of.package) << said(of.d);
  ev::bake_stand_ins(*of.package, of.d, {.answers = of.shaders->answers()});
  EXPECT_NE(said(of.d).find("SHADER_NOT_TOLD"), std::string::npos) << said(of.d);
  EXPECT_NE(said(of.d).find("node " + std::to_string(worn.wall)), std::string::npos) << said(of.d);
}

TEST(StandIn, AnEditElsewhereAsksNoShaderAgain) {
  ev::KeptStandIns kept;
  const auto of = [&](V3 floor, V3 colour, ev::KeptStandIns* with, ev::StandInOptions::Times& t) {
    Room worn(kGrey);
    worn.colour(worn.wear(At::SurfaceMaterial, "Clouds"), "colour", colour);
    worn.sheet({5, -4, 0, 6, -4, 0, 6, 4, 0, 5, 4, 0}, floor);
    Asked a(worn.s.wire());
    EXPECT_TRUE(a.package) << said(a.d);
    return a.package ? ev::bake_stand_ins(*a.package, a.d, {.answers = a.shaders->answers(), .kept = with, .times = &t}) : std::vector<ev::StandIn>{};
  };
  ev::StandInOptions::Times first, elsewhere, edited, alone;
  const auto a = of(kRed, kRed, &kept, first), b = of(kBlue, kRed, &kept, elsewhere), c = of(kBlue, kBlue, &kept, edited), d = of(kBlue, kBlue, nullptr, alone);
  ASSERT_TRUE(a.size() == 1 && b.size() == 1 && c.size() == 1 && d.size() == 1);
  EXPECT_GT(first.steps, 0u);
  EXPECT_EQ(elsewhere.steps, 0u);
  EXPECT_EQ(b[0].looks, a[0].looks);
  EXPECT_GT(edited.steps, 0u);
  EXPECT_EQ(c[0].looks, d[0].looks) << "the same, whatever was kept";
  EXPECT_NE(c[0].looks, a[0].looks);
  std::printf("[stand] %.1f million steps for %llu points in %.1f ms; %.1f ms where they are kept\n", 1e-6 * double(first.steps), static_cast<unsigned long long>(first.asked), 1e3 * first.seconds, 1e3 * elsewhere.seconds);
}

/// What the light of a scene takes, whose wire form is the file $WIRE; on $THREADS.
TEST(ShaderLight, DISABLED_TimesOfAScene) {
  std::ifstream file(std::getenv("WIRE"), std::ios::binary);
  const std::vector<std::uint8_t> wire{std::istreambuf_iterator<char>(file), {}};
  const unsigned threads = std::getenv("THREADS") ? unsigned(std::atoi(std::getenv("THREADS"))) : 0;
  Asked of(wire);
  auto& d = of.d;
  ASSERT_TRUE(of.package) << said(d);
  for (const bool asks : {false, true, true}) {
    ev::SentLightOptions::Times t;
    const auto began = std::chrono::steady_clock::now();
    const auto out = ev::bake_sent_light(*of.package, d, {.threads = threads, .answers = asks ? of.shaders->answers() : ev::OpenSurfaceAnswers{}, .times = &t});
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
