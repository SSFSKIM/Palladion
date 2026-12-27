// The shaders a scene brings with it, through the build (C12 N6): compiled, tried and closed into the package; and each
// fault told at the line that holds it, the shader's or the script's.
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <thread>

#include "palladion/curve/shape_key.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/eval/shaders.h"
#include "palladion/ir/container.h"
#include "palladion/ir/shader_source.h"
#include "palladion/shaderc/client.h"
#include "palladion/shaderc/kernels.h"
#include "rig_build.h"
#include "saved_shaders.h"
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

const std::string kLook = R"(import palladion.shader;
struct Paper : IDataTexel {
    struct Params { int cells; };
    typealias Texel = float2;
    static float2 eval(Params p, uint2 xy, uint2 extent, uint seed) { return random(seed, 0, int3(int2(xy) / p.cells, 0)) * float2(1.0, 0.5); }
};
struct Grade : IFrameEffect {
    struct Params { [Range(0.0, 1.0)] float amount; [Color] float3 ink; Tex2D paper; Sampler smp; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const float2 t = p.paper.SampleLevel(p.smp, at.position, 0.0).xy;
        return float4(lerp(c.rgb, p.ink * t.x, p.amount), c.a);
    }
};
struct Smear : IFrameFilter {
    struct Params { float radius; };
    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {
        const int n = min(int(p.radius / at.step), 64);
        float4 s = 0.0;
        for (int k = -n; k <= n; ++k) s += frame.load(int2(k, 0));
        return s / float(2 * n + 1);
    }
};
)";

struct Film {
  et::Package s;
  std::uint32_t paper, grade, smear, amount, ink, radius;
};
Film film(const std::string& text = kLook) {
  Film f;
  et::Package& s = f.s;
  f.paper = s.shader(At::DataTexel, "Paper", text);
  s.shader_value(f.paper, "cells", {4});
  f.grade = s.shader(At::FrameEffect, "Grade", text);
  f.amount = s.shader_value(f.grade, "amount", {0.5});
  f.ink = s.shader_value(f.grade, "ink", {1, 0, 0, 1});  // a colour with its alpha, which a float3 leaves
  s.shader_texture(f.grade, "paper", {}, f.paper);
  f.smear = s.shader(At::FrameEffect, "Smear", text);  // the build reads that it is a filter
  f.radius = s.shader_value(f.smear, "radius", {0.1});
  s.base(f.smear, P::ShaderReach, et::constant({0.3}));
  s.pkg->composition->effects = {f.grade, f.smear};
  return f;
}

std::string said(const ir::Diagnostics& d) {
  std::string s;
  for (const ir::Diagnostic& x : d.items()) s += std::string(x.code->code) + " " + x.file + ":" + std::to_string(x.line) + " " + x.message + "\n";
  return s;
}
std::optional<ir::BuiltPackage> build(Film& f, ir::Diagnostics& d) {
  return jobs::build_package(f.s.wire(), d);
}
std::string refused(Film f) {
  ir::Diagnostics d;
  EXPECT_FALSE(build(f, d));
  return said(d);
}
std::string with(const std::string& from, const std::string& to) {
  std::string s = kLook;
  const auto at = s.find(from);
  EXPECT_NE(at, s.npos) << from;
  return s.replace(at, from.size(), to);
}

TEST(ShaderStage, AScenesShadersAreCompiledIntoItsPackage) {
  Film f = film();
  ir::Diagnostics d;
  const auto built = build(f, d);
  ASSERT_TRUE(built) << said(d);
  EXPECT_EQ(said(d), "");
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c) << said(d);
  const S::ScenePackage& pkg = *c->package();
  ASSERT_TRUE(pkg.baked()->shaders());
  ASSERT_EQ(pkg.baked()->shaders()->size(), 3u);
  const S::BakedShader& paper = *pkg.baked()->shaders()->Get(0);
  const S::BakedShader& smear = *pkg.baked()->shaders()->Get(2);
  EXPECT_EQ(paper.type_name()->str(), "Paper");
  EXPECT_EQ(smear.point(), At::FrameFilter);
  EXPECT_EQ(paper.source()->index(), smear.source()->index());  // one text
  EXPECT_GT(paper.operations(), 0u);
  EXPECT_GT(smear.texture_reads(), 1u);  // each loop at its limit
  std::set<std::string> codes;
  for (const auto* b : *pkg.baked()->shaders())
    for (const auto* code : *b->codes()) {
      codes.insert(code->kernel()->str() + "." + S::EnumNameShaderTarget(code->target()));
      const auto bytes = c->resource(code->code()->index());
      flatbuffers::Verifier v(bytes.data(), bytes.size());
      ASSERT_TRUE(v.VerifyBuffer<S::ShaderBinary>(nullptr));
      const auto& binary = *flatbuffers::GetRoot<S::ShaderBinary>(bytes.data());
      EXPECT_EQ(binary.entry()->str(), "csPackage");
      EXPECT_GT(binary.code()->size(), 500u);
    }
  EXPECT_EQ(codes, (std::set<std::string>{"data_texel.half.Spirv", "data_texel.half.Metal", "frame_effect.Spirv", "frame_effect.Metal", "frame_filter.Spirv", "frame_filter.Metal"}));
  // What the types decide is in the nodes, so in the keys.
  const auto& nodes = *pkg.composition()->nodes();
  EXPECT_EQ(nodes.Get(f.smear)->kind_as_Shader()->point(), At::FrameFilter);
  EXPECT_EQ(nodes.Get(f.paper)->kind_as_Shader()->format(), S::TexelFormat::Half2);
  ASSERT_EQ(nodes.Get(f.grade)->kind_as_Shader()->samplers()->size(), 1u);
  EXPECT_TRUE(nodes.Get(f.grade)->kind_as_Shader()->samplers()->Get(0)->smooth());
  const S::ShaderBuild& made = *pkg.baked()->shader_build();
  EXPECT_FALSE(made.compiler()->str().empty());
  EXPECT_EQ(std::memcmp(made.generator()->bytes()->data(), palladion::shaderc::generator().data(), 32), 0);
  const auto module = c->resource(made.module_()->index());
  EXPECT_EQ(flatbuffers::GetRoot<S::ShaderSource>(module.data())->files()->Get(0)->text()->string_view(), palladion::shaderc::published_module());
}

TEST(ShaderStage, ABuildAsksNothingItHasAnswersFor) {
  Film f = film();
  ir::Diagnostics d;
  const auto first = build(f, d);
  ASSERT_TRUE(first) << said(d);
  const std::uint64_t before = jobs::detail::ShaderStage::asked();
  Film again = film();
  again.s.path(0, et::unit_square());  // the scene, and not its shaders
  ASSERT_TRUE(build(again, d)) << said(d);
  EXPECT_EQ(jobs::detail::ShaderStage::asked(), before);
  Film same = film();
  const auto second = build(same, d);
  ASSERT_TRUE(second);
  EXPECT_EQ(first->package_hash, second->package_hash);
  // Another value is tried, and nothing compiled: one question.
  Film other = film();
  other.s.pkg->composition->nodes[other.amount]->properties.clear();
  other.s.base(other.amount, P::ShaderElement, et::constant({0.25, 0, 0, 0}));
  ASSERT_TRUE(build(other, d)) << said(d);
  EXPECT_EQ(jobs::detail::ShaderStage::asked(), before + 1);
}

TEST(ShaderStage, AShaderOfNoFieldsIsOne) {
  Film f;
  const std::uint32_t e = f.s.shader(At::FrameEffect, "Invert", "import palladion.shader;\nstruct Invert : IFrameEffect {\n struct Params {};\n static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return float4(1.0 - c.rgb, c.a); }\n};\n");
  f.s.pkg->composition->effects = {e};
  ir::Diagnostics d;
  EXPECT_TRUE(build(f, d)) << said(d);
}

TEST(ShaderStage, APaintIsCompiledForTheShapesThatWearIt) {
  const auto worn = [](const std::string& body, double x, S::PaintUnit unit = S::PaintUnit::User) {
    Film f;
    const std::uint32_t hatch = f.s.shader(At::Paint, "Hatch", "import palladion.shader;\nstruct Hatch : IPaint {\n struct Params { float x; };\n static const uint reads = 0;\n static float4 eval(Params p, PaintPoint at, uint seed) {\n  " + body + "\n }\n};\n");
    f.s.shader_value(hatch, "x", {x});
    const std::uint32_t n = f.s.path(0, et::unit_square());
    f.s.paint_with(n, true, hatch, unit);
    return f;
  };
  Film f = worn("return float4(at.box * p.x, 0.0, 1.0);", 0.5);
  ir::Diagnostics d;
  const auto built = build(f, d);
  ASSERT_TRUE(built) << said(d);
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c && c->package()->baked()->shaders());
  EXPECT_EQ(c->package()->baked()->shaders()->Get(0)->point(), At::Paint);
  EXPECT_NE(refused(worn("return float4(at.box / p.x, 0.0, 1.0);", 0)).find("SHADER_SOURCE look.slang:6 \"Hatch\" returns what is no finite number, from a division"), std::string::npos);
}

TEST(ShaderStage, EachUseIsTriedWithItsOwnTextures) {
  // Paper of no cells divides by 0 only where the second effect reads it.
  const std::string both = with("return random(seed, 0, int3(int2(xy) / p.cells, 0)) * float2(1.0, 0.5);", "return float2(p.cells);");
  std::string divides = both;
  const std::string from = "lerp(c.rgb, p.ink * t.x, p.amount)";
  divides.replace(divides.find(from), from.size(), "c.rgb * p.ink * p.amount / t.x");
  Film h = film(divides);
  h.s.pkg->composition->effects = {h.grade};
  ir::Diagnostics d;
  EXPECT_TRUE(build(h, d)) << said(d);
  Film i = film(divides);
  const std::uint32_t none = i.s.shader(At::DataTexel, "Paper", divides);
  i.s.shader_value(none, "cells", {0});
  const std::uint32_t second = i.s.shader(At::FrameEffect, "Grade", divides);
  i.s.shader_value(second, "amount", {0.5});
  i.s.shader_value(second, "ink", {1, 0, 0, 1});
  i.s.shader_texture(second, "paper", {}, none);
  i.s.pkg->composition->effects = {i.grade, second};
  EXPECT_NE(refused(std::move(i)).find("from a division"), std::string::npos);
}

TEST(ShaderStage, WhatABodyIsMadeOfIsTriedInTheBody) {
  // `more` is what it says beside its colour.
  const auto carved = [](const std::string& says, const std::string& more = "") {
    Film f;
    et::Package& s = f.s;
    s.camera();
    const std::uint32_t ball = s.mesh(0), of = s.shader(At::Matter, "Rust", "import palladion.shader;\nstruct Rust : IMatter {\n    struct Params { float deep; };\n    static Matter at(Params p, InsidePoint at, uint seed) {\n        return Matter(" + says + more + ");\n    }\n};\n");
    s.shader_value(of, "deep", {0.1});
    s.shader_value(of, "at.seconds", {3});  // which counts for nothing where the type doesn't look at it
    s.pkg->composition->nodes[ball]->kind.AsSurface()->shader = of;
    f.grade = of;
    return f;
  };
  Film plain = carved("saturate(at.depth / p.deep)");
  ir::Diagnostics d;
  const auto built = build(plain, d);
  ASSERT_TRUE(built) << said(d);
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c) << said(d);
  const S::BakedShader& row = *c->package()->baked()->shaders()->Get(0);
  EXPECT_EQ(row.point(), At::Matter);
  EXPECT_EQ(row.reads(), 1u << 5);
  std::string fields;
  for (const auto* x : *row.fields()) fields += x->name()->str() + " ";
  EXPECT_EQ(fields, "deep inside.way inside.light ");
  ASSERT_EQ(row.codes()->size(), 2u);
  EXPECT_EQ(row.codes()->Get(0)->kernel()->str(), palladion::shaderc::matter_kernel());
  // The mesh lies between 0 and 1, and no place outside is asked for.
  Film within = carved("sqrt(1.001 - abs(at.place))"), beyond = carved("sqrt(0.5 - abs(at.place))"), late = carved("sqrt(2.0 - at.seconds)");
  ir::Diagnostics none;
  EXPECT_TRUE(build(within, none)) << said(none);
  EXPECT_NE(refused(std::move(beyond)).find("the square root of a negative number"), std::string::npos);
  EXPECT_NE(refused(std::move(late)).find("after 3 s"), std::string::npos);
  EXPECT_NE(refused(carved("at.depth", ", 0.004")).find("NOT_DRAWN_YET"), std::string::npos);
  // A formula's body reaches as far as the formula, over the whole film: 0 to 2 by 0 to 4 by 0 to 10.
  const auto formed = [](const std::string& says, bool nowhere = false) {
    Film f;
    et::Package& s = f.s;
    s.camera();
    const std::uint32_t of = s.shader(At::Matter, "Rust", "import palladion.shader;\nstruct Rust : IMatter {\n    struct Params { float deep; };\n    static Matter at(Params p, InsidePoint at, uint seed) {\n        return Matter(" + says + ");\n    }\n};\n");
    s.shader_value(of, "deep", {0.1});
    const std::uint32_t sheet = s.surface(0, s.b.param(0) * 2.0, s.b.param(1) * 2.0, nowhere ? palladion::eval::log(s.b.param(0) * -1.0 - 1.0) : s.b.param(0) * s.b.time() * 0.0 + s.b.param(1) * 5.0, 5);
    s.pkg->composition->nodes[sheet]->kind.AsSurface()->shader = of;
    f.grade = of;
    return f;
  };
  Film reached = formed("sqrt(1.01 - abs(at.place) / float3(2.0, 4.0, 10.0))");
  EXPECT_TRUE(build(reached, none)) << said(none);
  const std::string far = refused(formed("sqrt(9.0 - at.place.z)"));
  EXPECT_NE(far.find("the square root of a negative number"), far.npos) << far;
  EXPECT_EQ(far.find("was not known"), far.npos) << far;
  // One that is nowhere is tried at places that are guessed, and what fails there is said and stops nothing.
  Film nowhere = formed("sqrt(at.place)", true);
  ir::Diagnostics guessed;
  EXPECT_TRUE(build(nowhere, guessed)) << said(guessed);
  EXPECT_NE(said(guessed).find("how far the body reaches was not known"), std::string::npos) << said(guessed);

  // Each is tried in the body that its own numbers are for, and no further than that body goes: a ball's corners are none of it.
  const auto kIn = [](const std::string& says) {
    return "import palladion.shader;\nstruct In : IMatter {\n    struct Params { float reach; };\n    static Matter at(Params p, InsidePoint at, uint seed) {\n        return Matter(" + says + ");\n    }\n};\n";
  };
  const auto two = [&](const std::string& says, bool ball) {
    Film f;
    et::Package& s = f.s;
    s.camera();
    for (const double reach : {1.0, 3.0}) {
      const std::uint32_t of = s.shader(At::Matter, "In", kIn(says));
      s.shader_value(of, "reach", {reach});
      const auto u = s.b.param(0) * (ball ? 6.283185307179586 : 1.0), v = s.b.param(1) * (ball ? 1.5707963267948966 : 0.5);  // 0 to 2
      const std::uint32_t skin = ball ? s.surface(0, sin(v) * cos(u) * reach, sin(v) * sin(u) * reach, cos(v) * reach, 24) : s.surface(0, u * reach, v * reach, u * 0.0, 5);
      s.pkg->composition->nodes[skin]->kind.AsSurface()->shader = of;
      f.grade = of;
    }
    return f;
  };
  Film sheets = two("sqrt(1.0001 * p.reach - at.place)", false), balls = two("sqrt(1.0001 * p.reach * p.reach - dot(at.place, at.place))", true);
  EXPECT_TRUE(build(sheets, none)) << said(none);
  EXPECT_TRUE(build(balls, none)) << said(none);
  // On the triangles that are drawn, however fine, and not beside them; and at every shape that the film gives it.
  const auto sheet = [&](const std::string& says, std::uint32_t samples, bool grows) {
    Film f;
    et::Package& s = f.s;
    s.camera();
    s.t().root = s.frames(60);
    const std::uint32_t of = s.shader(At::Matter, "In", kIn(says));
    s.shader_value(of, "reach", {1});
    const auto u = s.b.param(0) * 6.283185307179586;
    const auto wide = grows ? 1.0 + sin(s.b.time() * 9.42477796076938) * 0.9 : s.b.param(0) * 0.0 + 1.0;
    s.pkg->composition->nodes[s.surface(0, cos(u) * wide, sin(u) * wide, s.b.param(1), samples)]->kind.AsSurface()->shader = of;
    f.grade = of;
    return f;
  };
  Film round = sheet("sqrt(dot(at.place.xy, at.place.xy) - 0.999)", 257, false);
  EXPECT_TRUE(build(round, none)) << said(none);
  EXPECT_NE(refused(sheet("sqrt(1.5 - length(at.place.xy))", 33, true)).find("the square root of a negative number"), std::string::npos);
  // What several surfaces bound together is deep, though each is flat.
  const auto box = [&](const std::string& says) {
    Film f;
    et::Package& s = f.s;
    s.camera();
    const std::uint32_t of = s.shader(At::Matter, "In", kIn(says));
    s.shader_value(of, "reach", {1});
    S::NodeKindUnion k;
    k.Set(S::InsideT{});
    const std::uint32_t inside = s.add(std::move(k), 0, "Inside");
    s.pkg->composition->nodes[inside]->kind.AsInside()->shader = of;
    std::uint32_t first = 0;
    for (int side = 0; side < 6; ++side) {
      const auto across = s.b.param(0) * 1.0, down = s.b.param(1) * 0.5;
      const auto u = side % 2 ? across : down, v = side % 2 ? down : across;  // so that it looks outwards
      const auto flat = s.b.param(0) * 0.0 + (side % 2 ? 1.0 : -1.0);
      const std::uint32_t face = side / 2 == 0   ? s.surface(0, flat, u * 2.0 - 1.0, v * 2.0 - 1.0, 2)
                                 : side / 2 == 1 ? s.surface(0, v * 2.0 - 1.0, flat, u * 2.0 - 1.0, 2)
                                                 : s.surface(0, u * 2.0 - 1.0, v * 2.0 - 1.0, flat, 2);
      S::SurfaceT& to = *s.pkg->composition->nodes[face]->kind.AsSurface();
      if (side) to.body_with = first;
      else first = face, to.body = true, to.inside = inside;
    }
    f.grade = of;
    return f;
  };
  Film deep = box("1.0 / at.depth");
  EXPECT_TRUE(build(deep, none)) << said(none);
  EXPECT_NE(refused(box("sqrt(0.2 - at.depth)")).find("the square root of a negative number"), std::string::npos);

  // What is cut open shows its inside by the light that falls there, and a painted skin answers for all that its face shows.
  const auto cut = [&](bool painted) {
    Film f;
    et::Package& s = f.s;
    s.camera();
    const std::uint32_t ball = s.mesh(0), of = painted ? s.shader(At::PaintedSurface, "Flat", "import palladion.shader;\nstruct Flat : IPaintedSurface {\n    struct Params { float reach; };\n    static const uint reads = 0u;\n    static const uint lamps = 0;\n    static Answer eval(Params p, MaterialPoint at, Arriving light) { return shown(p.reach); }\n};\n")
                                                       : s.shader(At::Matter, "In", kIn("p.reach"));
    s.shader_value(of, "reach", {1});
    S::NodeKindUnion k, c;
    k.Set(S::InsideT{}), c.Set(S::CutterT{});
    const std::uint32_t inside = s.add(std::move(k), 0, "Inside"), cutter = s.add(std::move(c), 0, "HalfSpace");
    S::NodeT& node = *s.pkg->composition->nodes[ball];
    node.cut_by = {cutter}, node.kind.AsSurface()->body = true, node.kind.AsSurface()->inside = inside;
    if (painted) node.kind.AsSurface()->shader = of, s.shader_value(inside, "light", {1, 1, 1});
    else node.domain = S::RadiometricDomain::DisplayReferred, s.pkg->composition->nodes[inside]->kind.AsInside()->shader = of;
    f.grade = of;
    return f;
  };
  const std::string flat = refused(cut(false)), painted = refused(cut(true));
  EXPECT_NE(flat.find("drawn without light"), flat.npos) << flat;
  EXPECT_NE(painted.find("sends light inside"), painted.npos) << painted;
}

TEST(ShaderStage, AFormulaIsCompiledIntoTheCodeAndWhatItGoesByIsNot) {
  const std::string text = R"(import palladion.shader;
struct Tone : IFrameEffect {
    struct Params { Formula1<float> tone; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return float4(c.rgb * p.tone.at(at.position.x), c.a); }
};
struct Vein : IMatter {
    struct Params { Formula3<float> dark; };
    static Matter at(Params p, InsidePoint at, uint seed) { return Matter(p.dark.at(at.place)); }
};
)";
  // Two effects of one type, each with a function of its own: x * more + `of`, `more` the scene's.
  const auto toned = [&](double more, double of, bool root = false) {
    Film f;
    for (const double by : {of, 2.0}) {
      f.grade = f.s.shader(At::FrameEffect, "Tone", text);
      ev::Builder b;
      const auto x = b.param(0) * b.param(1), out = root ? sqrt(x) + b.constant(by) : x + b.constant(by);
      f.s.shader_formula(f.grade, "tone", 1, b.graph, {out.id});
      f.s.shader_value(f.grade, "tone.given", {more});
      f.s.pkg->composition->effects.push_back(f.grade);
    }
    return f;
  };
  ir::Diagnostics d;
  Film f = toned(0.5, 1);
  const auto built = build(f, d);
  ASSERT_TRUE(built) << said(d);
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c) << said(d);
  const auto& rows = *c->package()->baked()->shaders();
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_NE(ev::key_of(rows.Get(0)->formula_key()), ev::key_of(rows.Get(1)->formula_key()));
  EXPECT_EQ(ev::baked_shader(*c->package(), f.grade), 1);
  ASSERT_EQ(rows.Get(0)->fields()->size(), 1u);
  EXPECT_EQ(rows.Get(0)->fields()->Get(0)->name()->str(), "tone.given");
  // Another value of the scene's is tried with each, and no code is made; another number in the function makes one.
  std::uint64_t before = jobs::detail::ShaderStage::asked();
  Film moved = toned(0.75, 1);
  ASSERT_TRUE(build(moved, d)) << said(d);
  EXPECT_EQ(jobs::detail::ShaderStage::asked(), before + 2);
  before = jobs::detail::ShaderStage::asked();
  Film other = toned(0.75, 3);
  ASSERT_TRUE(build(other, d)) << said(d);
  EXPECT_EQ(jobs::detail::ShaderStage::asked(), before + 2);  // it is compiled and tried
  // What the function cannot give where the shader asks is found, at the shader's line.
  const std::string fault = refused(toned(0.75, 1, true));
  EXPECT_NE(fault.find("look.slang:4"), fault.npos) << fault;
  EXPECT_NE(fault.find("the square root of a negative number"), fault.npos) << fault;

  // What it goes by may be infinite at an instant at which it doesn't take it; where it does, the shader's line is told.
  const auto from_time = [&](bool guarded) {
    Film f;
    f.grade = f.s.shader(At::FrameEffect, "Tone", text);
    ev::Builder b;
    const auto x = b.param(0) * b.param(1), out = guarded ? select(lt(b.constant(0.5), b.param(2)), sin(x), b.constant(0)) : x;
    f.s.shader_formula(f.grade, "tone", 1, b.graph, {out.id});
    const auto t = f.s.b.time(), none = f.s.b.constant(0), one = f.s.b.constant(1);
    const ev::E given[] = {one / t, select(lt(none, t), one, none)};
    for (std::uint32_t k = 0; k < (guarded ? 2u : 1u); ++k) {
      const std::uint32_t v = f.s.shader_value(f.grade, "tone.given", {0}, k);
      f.s.pkg->composition->nodes[v]->properties.clear();
      f.s.base(v, P::ShaderElement, et::expr({given[k].id, none.id, none.id, none.id}));
    }
    f.s.pkg->composition->effects = {f.grade};
    return f;
  };
  Film guarded = from_time(true);
  ir::Diagnostics silent;
  EXPECT_TRUE(build(guarded, silent)) << said(silent);
  EXPECT_EQ(said(silent), "");
  const std::string infinite = refused(from_time(false));
  EXPECT_NE(infinite.find("look.slang:4"), infinite.npos) << infinite;
  EXPECT_EQ(infinite.find("SHADER_FIELD"), infinite.npos) << infinite;

  Film carved;
  carved.s.camera();
  const std::uint32_t ball = carved.s.mesh(0), of = carved.s.shader(At::Matter, "Vein", text);
  ev::Builder b;
  const auto dark = b.param(0) * b.param(1);
  carved.s.shader_formula(of, "dark", 3, b.graph, {dark.id});
  carved.s.pkg->composition->nodes[ball]->kind.AsSurface()->shader = of;
  EXPECT_TRUE(build(carved, d)) << said(d);
}

TEST(ShaderStage, AFaultIsToldWhereItIs) {
  const auto holds = [](const std::string& s, const std::string& what) { EXPECT_NE(s.find(what), s.npos) << "wanted: " << what << "\nsaid: " << s; };
  // The five parts of the checker, each at the shader's line.
  holds(refused(film(with("c.a);", "c.q);"))), "SHADER_SOURCE look.slang:11 ");
  holds(refused(film(with(": IFrameEffect", ": IFrameEfect"))), "SHADER_SOURCE look.slang:7 undefined identifier 'IFrameEfect'");
  holds(refused(film(with("p.paper.SampleLevel(p.smp, at.position, 0.0)", "p.paper.Sample(p.smp, at.position)"))), "SHADER_SOURCE look.slang:10 takes a derivative");
  holds(refused(film(with("c.rgb, p.ink * t.x, p.amount)", "c.rgb, p.ink * t.x, sqrt(-p.amount))"))), "SHADER_SOURCE look.slang:11 \"Grade\" returns what is no number (NaN), from the square root of a negative number");
  holds(refused(film(with("k <= n; ++k", "k <= n; k += 0"))), "SHADER_SOURCE look.slang:19 goes round a loop that nothing counts");
  const std::string idle = refused(film(with("k <= n; ++k", "k <= n; k += 0")));  // the compiler's own word on it, once for the file
  EXPECT_EQ(idle.find("not modifiying variable"), idle.rfind("not modifiying variable")) << idle;
  Film f = film();
  f.s.pkg->composition->nodes[f.smear]->properties.clear();
  f.s.base(f.smear, P::ShaderReach, et::constant({0.02}));
  holds(refused(std::move(f)), "\"Smear\" reads a pixel 4 away, and its reach there is 1");
  // And at the script's, where the scene gives what the type does not take.
  Film g = film();
  g.s.pkg->composition->nodes[g.ink]->kind.AsShaderValue()->size = 2;
  holds(refused(std::move(g)), "gives \"ink\", a float3 in 2 numbers");
  Film h = film();
  h.s.pkg->composition->nodes[h.smear]->properties.clear();
  holds(refused(std::move(h)), "how far from a pixel does it read?");
  // A value that is animated is tried where it goes.
  Film a = film(with("p.amount), c.a", "log(0.6 - p.amount)), c.a"));
  a.s.shader_of(a.grade);
  holds(refused(std::move(a)), "the logarithm of");
}

/// Lines over a bent sheet of four points, two rows to a point, by a type that works in the space of a group ten metres along x.
struct Creases : et::BentSheet {
  std::uint32_t away;
  explicit Creases(const std::string& place, const std::string& row = "float3 place; uint there;", std::uint32_t rows = 8) {
    away = group();
    base(away, P::Translation, et::constant({10, 0, 0}));
    draw(text_of(place, row), 0.25, rows);
  }
  static std::string text_of(const std::string& place, const std::string& row) {
    return "import palladion.shader;\nstruct Crease : IDataRow {\n    struct Params { Points skin; float lift; };\n    struct Row { " + row + " };\n    static const uint run = 2;\n" +
                             "    static void eval(Params p, RunPlace at, inout Rows<Row> rows, uint seed) {\n        const PosedPoint q = p.skin.at(int(at.run));\n        for (int i = 0; i < run; ++i) rows.put(i, { " + place + ", 1u });\n    }\n};\n";
  }
  void draw(const std::string& text, double lift, std::uint32_t rows) {
    const std::uint32_t maker = shader(At::DataRow, "Crease", text);
    shader_value(maker, "lift", {lift});
    auto points = std::make_unique<S::ShaderPointsT>();
    points->field = "skin", points->surface = mesh;
    shader_of(maker).points.push_back(std::move(points)), shader_of(maker).frame = away;
    S::TableT t;
    t.rows = rows, t.sample_step = ev::kFlicksPerSecond / 24;
    const auto made = [&](std::string name, S::ColumnKind kind, std::uint32_t output, std::vector<double> least, std::vector<double> greatest) {
      auto c = std::make_unique<S::ColumnT>();
      c->name = std::move(name), c->kind = kind, c->width = std::uint8_t(least.size()), c->source = S::ColumnSource::Made, c->maker = maker, c->output = output;
      c->least.assign(least.begin(), least.end()), c->greatest.assign(greatest.begin(), greatest.end());
      t.columns.push_back(std::move(c));
    };
    made("place", S::ColumnKind::Place, 0, {-10, 0, 0}, {-9, 1, 1}), made("there", S::ColumnKind::Whole, 1, {0}, {1});
    S::NodeKindUnion k;
    k.Set(std::move(t));
    S::LinesT l;
    l.table = add(std::move(k), 0, "Table"), l.place = 0, l.shown = 1;
    S::NodeKindUnion n;
    n.Set(std::move(l));
    add(std::move(n), away, "Lines");
  }
};
std::pair<std::string, std::optional<ir::BuiltPackage>> built_of(Creases s) {
  ir::Diagnostics d;
  auto b = jobs::build_package(s.wire(), d);
  EXPECT_EQ(b.has_value(), !d.has_errors()) << said(d);
  return {said(d), std::move(b)};
}

TEST(ShaderStage, WhatGivesRowsIsBuiltAndTriedOnTheMeshAsItLies) {
  const auto [says, built] = built_of(Creases("q.place + p.lift * q.normal"));
  EXPECT_EQ(says, "");
  ASSERT_TRUE(built);
  ir::Diagnostics d;
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c) << said(d);
  ASSERT_EQ(c->package()->baked()->shaders()->size(), 1u);
  const S::BakedShader& b = *c->package()->baked()->shaders()->Get(0);
  EXPECT_EQ(b.point(), At::DataRow);
  EXPECT_EQ(b.run(), 2u);
  ASSERT_EQ(b.outputs()->size(), 2u);
  EXPECT_EQ(b.outputs()->Get(0)->name()->str(), "place");
  EXPECT_EQ(b.outputs()->Get(0)->size(), 3);
  EXPECT_EQ(b.outputs()->Get(1)->type(), S::ShaderFieldType::Uint);
  ASSERT_EQ(b.fields()->size(), 2u);
  EXPECT_EQ(b.fields()->Get(0)->type(), S::ShaderFieldType::Points);
  ASSERT_EQ(b.codes()->size(), 2u);
  EXPECT_EQ(b.codes()->Get(0)->kernel()->str(), "data_row.v1");
}

TEST(ShaderStage, AFaultOfWhatGivesRowsIsToldWhereItIs) {
  const auto holds = [](const std::string& s, const std::string& what) { EXPECT_NE(s.find(what), s.npos) << "wanted: " << what << "\nsaid: " << s; };
  // The sheet's x goes from 0 to 1, which in the group's space is -10 to -9: a root that only the one or the other has.
  EXPECT_EQ(built_of(Creases("float3(sqrt(q.place.x + 10.5) - 10.5 + p.lift, 0.0, 0.0)")).first, "");
  holds(built_of(Creases("float3(sqrt(-9.5 - q.place.x), 0.0, 0.0)")).first, "SHADER_SOURCE look.slang:8 \"Crease\" gives what is no finite number, from the square root of a negative number");
  // Past the bounds that the script gives the column, and past the points of the mesh: told, and no fault.
  const auto [past, ok] = built_of(Creases("p.skin.at(int(at.run) + 1).place + float3(0.5, 0.0, 0.0)"));
  EXPECT_TRUE(ok);
  holds(past, "asks for point 4 of `skin`, whose last is 3");
  holds(past, "gives `place` past what the script says it lies between in ");
  // Two that draw with one type over one mesh, the second from its third point on and with half the rows: each is tried with what is its own.
  const std::string two = "p.skin.at(int(at.run) + (p.lift > 1.0 ? 2 : 0)).place";
  Creases both(two);
  both.draw(Creases::text_of(two, "float3 place; uint there;"), 2, 4);
  EXPECT_EQ(built_of(std::move(both)).first, "");
  // More rows than calls give, and an output that the script does not have as the type does.
  holds(built_of(Creases("q.place", "float3 place; uint there;", 7)).first, "runs of 2");
  EXPECT_FALSE(built_of(Creases("q.place", "float3 tip; uint there;")).second);
}

TEST(ShaderStage, AFieldThatNothingReadsIsTold) {
  const auto told = [](const std::string& text, const std::string& field, std::vector<double> value) {
    Film f = film(text);
    f.s.shader_value(f.smear, field, value);
    ir::Diagnostics d;
    EXPECT_TRUE(build(f, d)) << said(d);
    return said(d);
  };
  const auto smear = [](const std::string& params) { return with("struct Params { float radius; };", "struct Params { float radius; " + params + " };"); };
  // Its own name in a comment and the same name in another type, which reads it, are no reading of it.
  const std::string one = told(smear("float amount; // the amount\n"), "amount", {1});
  EXPECT_NE(one.find("SHADER_FIELD_UNREAD look.slang:15 \"Smear\" is given `amount` and never reads it"), one.npos) << one;
  EXPECT_EQ(one.find("Grade"), one.npos) << one;
  // A function beside the type may read it, and so may a type that speaks of this one.
  EXPECT_EQ(told(smear("float speed;") + "float hurry(Smear.Params p) { return p.speed; }\n", "speed", {1}), "");
  EXPECT_EQ(told(smear("float speed;") + "struct Other { struct Params { int n; }; float hurry(Smear.Params p) { return p.speed; } };\n", "speed", {1}), "");
  EXPECT_EQ(told(smear("float unused;"), "unused", {1}), "");
  // So may one that knows it by another name, and one that a macro writes.
  std::string text = smear("float speed;");
  const auto put = [&text](const std::string& from, const std::string& to) { text.replace(text.find(from), from.size(), to); };
  put("struct Grade", "typealias SmearIn = Smear.Params;\nstruct Grade");
  put("    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {", "    static float hurry(SmearIn p) { return p.speed; }\n    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {");
  put("s / float(2 * n + 1)", "s * Grade.hurry(p) / float(2 * n + 1)");
  EXPECT_EQ(told(text, "speed", {1}), "");
  text = "#define MORE X(speed)\n" + with("struct Params { float radius; };", "#define X(n) float n;\n    struct Params { float radius; MORE };\n#undef X\n#define X(n) * p.n");
  put("s / float(2 * n + 1)", "s MORE / float(2 * n + 1)");
  EXPECT_EQ(told(text, "speed", {1}), "");
  // A quote alone hides nothing that comes after it.
  text = smear("float speed;\n#define QUOTE '\"'\n");
  put("s / float(2 * n + 1)", "s * p.speed / float(2 * n + 1)");
  EXPECT_EQ(told(text, "speed", {1}), "");
}

TEST(ShaderStage, AFieldOfParamsThatTwoTypesShareIsReadByEither) {
  for (const std::string params : {"typealias Params = Smear.Params;", "typealias Params = Shared.Params;"}) {
    std::string text = kLook + "struct Shared { struct Params { float radius; }; };\nstruct Wide : IFrameEffect {\n    " + params +
                       "\n    static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return c * p.radius; }\n};\n";
    Film f = film(text);
    const std::uint32_t wide = f.s.shader(At::FrameEffect, "Wide", text);
    f.s.shader_value(wide, "radius", {0.5});
    f.s.pkg->composition->effects.push_back(wide);
    ir::Diagnostics d;
    EXPECT_TRUE(build(f, d)) << said(d);
    EXPECT_EQ(said(d), "");
  }
}

TEST(ShaderStage, AFaultThatOnlyTheMiddleOfAnAnimationHasIsFound) {
  // As a film had it: at both ends of `melt` the bar is not drawn or its light is a number, and between them a power is taken of a
  // light that is below 0 outside the bar. The change takes one second of a hundred.
  const std::string text = R"(import palladion.shader;
struct Bar : IFrameEffect {
    struct Params { float melt; float t; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        if (p.melt >= 1.0) return c;
        const float2 r = at.position / float2(4.0, 1.2);
        const float clean = smoothstep(0.05, 0.6, p.melt);
        const float lit = lerp(0.5, 0.62 + 0.25 * (1.0 - r.y * r.y), clean);
        return float4(c.rgb + pow(lit, 5.0) * (1.0 + 0.1 * sin(p.t)) * smoothstep(1.2, 1.0, abs(r.y)), c.a);
    }
};
)";
  const auto of = [](const std::string& source) {
    Film f;
    et::Package& s = f.s;
    const std::uint32_t bar = s.shader(At::FrameEffect, "Bar", source);
    const std::uint32_t melt = s.shader_value(bar, "melt", {0});
    const std::uint32_t t = s.shader_value(bar, "t", {0});
    s.pkg->composition->nodes[t]->properties.clear();
    s.base(t, P::ShaderElement, et::expr({s.b.time().id, s.b.constant(0.0).id, s.b.constant(0.0).id, s.b.constant(0.0).id}));
    const std::uint32_t second = s.frames(24);
    s.t().root = s.par({s.seq({s.frames(1010), second}), s.frames(2400)});
    s.tween(melt, P::ShaderElement, second, et::constant({0, 0, 0, 0}), et::constant({1, 0, 0, 0}));
    s.pkg->composition->effects = {bar};
    return f;
  };
  const std::string told = refused(of(text));
  EXPECT_NE(told.find("SHADER_SOURCE look.slang:9 \"Bar\" returns what is no number (NaN), from pow of a negative number"), told.npos) << told;
  std::string mended = text;
  mended.replace(mended.find("pow(lit"), 7, "pow(max(lit, 0.0)");
  Film f = of(mended);
  ir::Diagnostics d;
  EXPECT_TRUE(build(f, d)) << said(d);
}

TEST(ShaderStage, WhatACopyGivesByItsRowIsTriedAsTheRowsHaveIt) {
  // A way that no row has as 0, but one that no copy is shown for.
  const std::string text = R"(import palladion.shader;
struct Card : ISurfaceMaterial {
    struct Params { float3 face; float share; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { return metalRough(0.5 + 0.5 * normalize(p.face), 0.0, sqrt(p.share - 0.1)); }
};
struct Ruled : ISurfaceMaterial {
    struct Params { Formula1<float> rough; };
    static const uint reads = 0;
    static Material eval(Params p, MaterialPoint at) { return metalRough(0.5, 0.0, p.rough.at(at.own.x)); }
};
)";
  enum class By { Values, Formula, Minding };  // the last knows what to do where what the row gives has no end
  const auto of = [&](std::vector<float> faces, std::vector<float> shares, By by = By::Values) {
    et::Rows s;
    s.camera();
    const auto rows = std::uint32_t(shares.size());
    const std::uint32_t table = s.table(rows);
    std::vector<float> shown(rows, 1);
    shown[1] = 0;
    std::vector<double> places(3 * rows, 1);
    s.constants(table, "face", S::ColumnKind::Number, 3, faces), s.constants(table, "share", S::ColumnKind::Number, 1, shares), s.constants(table, "shown", S::ColumnKind::Number, 1, shown);
    s.column(table, "place", S::ColumnKind::Place, 3, S::ColumnSource::Constant).data = std::make_unique<S::ResourceRef>(s.ref(et::numbers({}, places)));
    S::CopiesT c;
    c.table = table, c.place = 3, c.shown = 2;
    S::NodeKindUnion kind;
    kind.Set(std::move(c));
    const std::uint32_t copies = s.add(std::move(kind), 0, "Copies"), shader = s.shader(At::SurfaceMaterial, by == By::Values ? "Card" : "Ruled", text), zero = s.b.constant(0).id;
    std::vector<std::uint32_t> way;
    for (std::uint32_t x = 0; x < 3; ++x) way.push_back(s.b.column(s.reads(table, 0, x)).id);
    way.push_back(zero);
    const auto by_row = [&](std::uint32_t value, const std::vector<std::uint32_t>& of) { s.pkg->composition->nodes[value]->properties.clear(), s.base(value, P::ShaderElement, et::expr(of)); };
    if (by == By::Values) {
      by_row(s.shader_value(shader, "face", {0, 0, 0}), way), by_row(s.shader_value(shader, "share", {0}), {s.b.column(s.reads(table, 1)).id, zero, zero, zero});
    } else {  // 1 / 0 of the first row
      ev::Builder f;
      const auto root = sqrt(f.constant(1) / f.param(1) - f.constant(0.1));
      s.shader_formula(shader, "rough", 1, f.graph, {by == By::Formula ? root.id : select(lt(f.constant(1e6), f.param(1)), f.constant(0.5), root).id});
      by_row(s.shader_value(shader, "rough.given", {0}), {(s.b.constant(1) / s.b.column(s.reads(table, 1))).id, zero, zero, zero});
    }
    s.pkg->composition->nodes[s.mesh(copies)]->kind.AsSurface()->shader = shader;
    ir::Diagnostics d;
    const bool ok = jobs::build_package(s.wire(), d).has_value();
    EXPECT_EQ(ok, !d.has_errors()) << said(d);
    return ok ? std::string() : said(d);
  };
  std::vector<float> faces, shares;
  for (int k = 0; k < 40; ++k) faces.insert(faces.end(), {k == 1 ? 0.f : 1.f, k == 1 ? 0.f : float(k), 0}), shares.push_back(0.2f + 0.02f * float(k));
  EXPECT_EQ(of(faces, shares), "");
  shares.back() = 0.05f;  // the last row's own fault is found
  const std::string told = of(faces, shares);
  EXPECT_NE(told.find("look.slang:5 \"Card\""), told.npos) << told;
  // And by a formula: 1 / share, which is without end where the first row has 0.
  EXPECT_PRED_FORMAT2(::testing::IsSubstring, "look.slang:7 \"Ruled\"", of(faces, shares, By::Formula));
  shares.back() = 0.5f;
  EXPECT_EQ(of(faces, shares, By::Formula), "");
  shares[0] = 0;
  EXPECT_PRED_FORMAT2(::testing::IsSubstring, "look.slang:7 \"Ruled\"", of(faces, shares, By::Formula));
  EXPECT_EQ(of(faces, shares, By::Minding), "");
}

TEST(ShaderStage, ATableIsTriedWithItsOwnNumbers) {
  // Times that grow by at least a tenth: a shader that divides by the way from one to the next is right with them, and would
  // not be with any between their least and their greatest.
  const std::string text = R"(import palladion.shader;
struct Between : IFrameEffect {
    struct Params { float t; Tex2D table; Sampler smp; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const int k = clamp(int(at.uv.x * 299.0), 0, 298);
        const float2 a = p.table.Load(int3(k, 0, 0)).xy, b = p.table.Load(int3(k + 1, 0, 0)).xy;
        return float4(c.rgb * lerp(a.y, b.y, (at.uv.x - a.x) / sqrt(b.x - a.x)), c.a);
    }
};
)";
  const auto of = [](const std::string& source, std::vector<float> times, bool color = false, bool sampled = false) {
    Film f;
    et::Package& s = f.s;
    std::vector<float> numbers;
    for (const float t : times) numbers.push_back(t), numbers.push_back(std::sin(t));
    const std::uint32_t grid = s.grid({et::axis(std::uint32_t(times.size()), 0, 1), et::axis(1, 0, 1)}, sampled ? 100 : 0);
    s.grid_column(grid, "numbers", 2, sampled ? std::vector<std::uint8_t>{} : et::column_data(numbers));
    if (sampled) s.grid_samples(grid, 1, {et::column_data(numbers)});
    std::string marked = source;
    if (color) marked.replace(marked.find("Tex2D table"), 5, "[Color] Tex2D");
    const std::uint32_t e = s.shader(At::FrameEffect, "Between", marked);
    s.shader_value(e, "t", {0.5});
    s.shader_grid(e, "table", grid, 0);
    s.pkg->composition->effects = {e};
    return f;
  };
  std::vector<float> times;
  for (int k = 0; k < 300; ++k) times.push_back(float(k) * 0.1f + (k % 3 ? 0.03f : 0));
  Film f = of(text, times);
  ir::Diagnostics d;
  EXPECT_TRUE(build(f, d)) << said(d);
  std::swap(times[150], times[151]);
  for (int k = 120; k < 180; ++k) times[std::size_t(k)] = 1;
  EXPECT_NE(refused(of(text, times)).find("look.slang:7 \"Between\" "), std::string::npos) << refused(of(text, times));
  EXPECT_NE(refused(of(text, times, true)).find("marked [Color], a table of numbers"), std::string::npos) << refused(of(text, times, true));
  EXPECT_NE(refused(of(text, times, false, true)).find("a Field2 reads those"), std::string::npos) << refused(of(text, times, false, true));
  // A mean of floats of 32 bits, which some devices do not take.
  std::string mean = text;
  mean.replace(mean.find("p.table.Load(int3(k + 1, 0, 0))"), 31, "p.table.SampleLevel(p.smp, at.uv, 0.0)");
  EXPECT_NE(refused(of(mean, times)).find("read them with Load"), std::string::npos) << refused(of(mean, times));
}

TEST(ShaderStage, ATableOfAnyLengthIsTriedWithNumbersThatBelongTogether) {
  // Times that rise from texel to texel and from row to row, in a table too long to be sent; and ways of length 1, in one that
  // only a texture's shader reads. Each is right for its shader, which gives no number for any others.
  const std::string text = R"(import palladion.shader;
struct Rising : IFrameEffect {
    struct Params { Tex2D times; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) {
        const int2 k = min(int2(at.uv * float2(1400.0, 1000.0)), int2(1398, 998));
        const float here = p.times.Load(int3(k, 0)).x;
        return float4(c.rgb * (sqrt(p.times.Load(int3(k + int2(1, 0), 0)).x - here) + sqrt(p.times.Load(int3(k + int2(0, 1), 0)).x - here)), c.a);
    }
};
)", ways = R"(import palladion.shader;
struct Slopes : IDataTexel {
    struct Params { Tex2D ways; };
    typealias Texel = float;
    static float eval(Params p, uint2 xy, uint2 extent, uint seed) {
        const float2 w = p.ways.Load(int3(int2(xy), 0)).xy;
        return sqrt(0.001 - abs(dot(w, w) - 1.0));
    }
};
struct Shows : IFrameEffect {
    struct Params { Tex2D slopes; };
    static float4 eval(Params p, FramePoint at, float4 c, uint seed) { return float4(c.rgb * p.slopes.Load(int3(at.pixel % 128, 0)).x, c.a); }
};
)";
  const auto rising = [&](std::uint32_t broken) {
    Film f;
    et::Package& s = f.s;
    std::vector<float> times;
    for (std::uint32_t y = 0; y < 1000; ++y)
      for (std::uint32_t x = 0; x < 1400; ++x) times.push_back(y < broken ? float(y) + float(x) : -float(x));
    const std::uint32_t grid = s.grid({et::axis(1400, 0, 1), et::axis(1000, 0, 1)});
    s.grid_column(grid, "times", 1, et::column_data(times));
    const std::uint32_t e = s.shader(At::FrameEffect, "Rising", text);
    s.shader_grid(e, "times", grid, 0);
    s.pkg->composition->effects = {e};
    return f;
  };
  Film f = rising(1000);
  ir::Diagnostics d;
  EXPECT_TRUE(build(f, d)) << said(d);
  EXPECT_NE(refused(rising(0)).find("look.slang:7 \"Rising\" "), std::string::npos) << refused(rising(0));
  Film g;
  et::Package& s = g.s;
  std::vector<float> all;
  for (int k = 0; k < 128 * 128; ++k) all.push_back(float(std::cos(0.37 * k))), all.push_back(float(std::sin(0.37 * k)));
  const std::uint32_t grid = s.grid({et::axis(128, 0, 1), et::axis(128, 0, 1)});
  s.grid_column(grid, "ways", 2, et::column_data(all));
  const std::uint32_t slopes = s.shader(At::DataTexel, "Slopes", ways), shows = s.shader(At::FrameEffect, "Shows", ways);
  s.shader_grid(slopes, "ways", grid, 0);
  s.shader_texture(shows, "slopes", {}, slopes);
  s.pkg->composition->effects = {shows};
  ir::Diagnostics more;
  EXPECT_TRUE(build(g, more)) << said(more);
}

TEST(ShaderStage, WhatTwoBuildsAskAtOnceIsAnsweredOnce) {
  const std::string text = with("float2(1.0, 0.5)", "float2(0.75, 0.5)");
  const std::uint64_t before = jobs::detail::ShaderStage::asked();
  std::string hashes[2];
  std::vector<std::thread> both;
  for (std::string& hash : hashes)
    both.emplace_back([&] {
      Film f = film(text);
      ir::Diagnostics d;
      if (const auto built = build(f, d)) hash = built->package_hash.hex();
    });
  for (std::thread& t : both) t.join();
  EXPECT_FALSE(hashes[0].empty());
  EXPECT_EQ(hashes[0], hashes[1]);
  // Three shaders, each compiled and tried; the trial of one whose code and seed an earlier test asked with is still known.
  EXPECT_GT(jobs::detail::ShaderStage::asked(), before + 2);
  EXPECT_LE(jobs::detail::ShaderStage::asked(), before + 6);
}

TEST(ShaderStage, ASourceHasTheBytesTheSdkWrites) {
  // python/palladion/shader/tests/test_effects.py has the same sum.
  const std::vector<std::pair<std::string, std::string>> files = {{"look.slang", "import noise.cells;\n"}, {"noise/cells.slang", "// \xc3\xa9\n"}};
  std::string hex;
  for (const std::uint8_t b : palladion::curve::sha256(ir::shader_source_bytes(files))) hex += "0123456789abcdef"[b >> 4], hex += "0123456789abcdef"[b & 15];
  EXPECT_EQ(hex, "bf4aab87885ee8cce308861d0a9f48c4d987b7d9bc0c70abb2048b6a0ad51e1d");
}

TEST(ShaderStage, ASavedShaderIsCompiledBeforeItIsAskedFor) {
  namespace fs = std::filesystem;
  const fs::path dir = fs::path(::testing::TempDir()) / "pld_saved_shaders", file = dir / "look.slang";
  fs::create_directories(dir);
  const auto save = [&](const std::string& text, int second) {
    std::ofstream(file, std::ios::binary) << text;
    fs::last_write_time(file, fs::file_time_type::clock::now() + std::chrono::seconds(second));  // as if a while later
  };
  const std::string first = with("float2(1.0, 0.5)", "float2(1.0, 0.25)"), second = with("float2(1.0, 0.5)", "float2(1.0, 0.125)");
  save(first, 0);
  std::vector<std::string> made;
  jobs::detail::SavedShaders saved([&](const ir::BuiltPackage& b) { made.push_back(b.package_hash.hex()); });
  Film f = film(first);
  ir::Diagnostics d;
  ASSERT_TRUE(build(f, d)) << said(d);
  jobs::BuildOptions o;
  const std::string elsewhere = (dir / "other.slang").string();
  saved.built("look.pldn", f.s.wire(), o, {elsewhere, file.string()});
  saved.look();
  EXPECT_TRUE(made.empty());  // it holds what was built
  std::string returns;
  for (const char c : first) returns += c == '\n' ? "\r\n" : std::string(1, c);
  save(returns, 0);
  saved.look();
  EXPECT_TRUE(made.empty());  // the same lines
  save(second, 1);
  saved.look();
  ASSERT_EQ(made.size(), 1u);
  const std::uint64_t before = jobs::detail::ShaderStage::asked();
  Film g = film(second);
  const auto built = build(g, d);
  ASSERT_TRUE(built) << said(d);
  EXPECT_EQ(jobs::detail::ShaderStage::asked(), before);  // neither compiled nor tried again
  EXPECT_EQ(built->package_hash.hex(), made[0]);
  // One that does not compile makes nothing, and the next is looked at.
  save(with("c.a);", "c.q);"), 2);
  saved.look();
  EXPECT_EQ(made.size(), 1u);
  save(first, 3);
  saved.look();
  EXPECT_EQ(made.size(), 2u);
  fs::remove(file);
  saved.look();
  EXPECT_EQ(made.size(), 2u);
  fs::remove_all(dir);
}

TEST(ShaderStage, AShaderOfSeveralPassesStatesNoReach) {
  const std::string text = with("struct Smear : IFrameFilter {\n    struct Params { float radius; };\n    static float4 eval(Params p, FramePoint at, FrameIn frame, uint seed) {",
                                "struct Smear : IFramePasses {\n    struct Params { float radius; };\n    static int passes(Params p, int2 extent, float step) { return int(p.radius * 1000.0); }\n"
                                "    static float4 eval(Params p, FramePoint at, Pass pass, Picture before, Picture frame, uint seed) {");
  std::string passes = text;
  passes.replace(passes.find("frame.load(int2(k, 0))"), 22, "before.load(at.pixel + int2(k, 0))");
  const auto smeared = [&](double radius, bool reach) {
    Film f = film(passes);
    f.s.pkg->composition->nodes[f.smear]->properties.clear();
    if (reach) f.s.base(f.smear, P::ShaderReach, et::constant({0.02}));
    f.s.pkg->composition->nodes[f.radius]->properties.clear();
    f.s.base(f.radius, P::ShaderElement, et::constant({radius, 0, 0, 0}));
    return f;
  };
  ir::Diagnostics d;
  Film f = smeared(0.005, false);
  const auto built = build(f, d);
  ASSERT_TRUE(built) << said(d);
  EXPECT_EQ(said(d), "");
  const auto c = ir::parse_container(built->file, ir::Verify::Full, d);
  ASSERT_TRUE(c) << said(d);
  const S::BakedShader& row = *c->package()->baked()->shaders()->Get(2);
  EXPECT_EQ(row.point(), At::FrameFilter);
  EXPECT_TRUE(row.passes());
  EXPECT_EQ(row.codes()->Get(0)->kernel()->str(), "frame_passes");
  EXPECT_FALSE(c->package()->baked()->shaders()->Get(1)->passes());
  const std::string reach = refused(smeared(0.005, true)), many = refused(smeared(5.0, false));
  EXPECT_NE(reach.find("states a reach, and its type is an IFramePasses"), reach.npos) << reach;
  EXPECT_NE(many.find("\"Smear\" asks for 5000 passes at 640 x 360; it has 1 to 4096"), many.npos) << many;
}

}  // namespace
