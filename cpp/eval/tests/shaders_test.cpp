// The shaders a package brings with it (package.fbs Shader; C12 N6): what a scene may state of one, what it has to give
// each field, and what a build has to have made.
#include <gtest/gtest.h>

#include <functional>
#include <limits>
#include <string>

#include "palladion/eval/shaders.h"
#include "scene_build.h"
#include "shape_build.h"
#include "table_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;
using At = S::ShaderPoint;
using T = S::ShaderFieldType;

struct Look {
  Package s;
  std::uint32_t paper, effect, amount;
};
const std::map<std::string, std::vector<S::ShaderFieldT>> kTypes{
    {"Paper", {shader_field("cell", T::Float)}},
    {"Tint", {shader_field("amount", T::Float), shader_field("ink", T::Float, 3), shader_field("turn", T::Float, 2, 2),
              shader_field("paper", T::Texture), shader_field("photo", T::Texture), shader_field("smooth", T::Sampler)}},
};

/// A tint of the whole frame over a paper it reads, every field given.
Look look() {
  Look l;
  Package& s = l.s;
  l.paper = s.shader(At::DataTexel, "Paper", "paper");
  s.shader_value(l.paper, "cell", {2});
  l.effect = s.shader(At::FrameEffect, "Tint", "tint");
  l.amount = s.shader_value(l.effect, "amount", {0.5});
  s.shader_value(l.effect, "ink", {1, 0, 0});
  s.shader_value(l.effect, "turn", {1, 0}, 0);
  s.shader_value(l.effect, "turn", {0, 1}, 1);
  s.shader_texture(l.effect, "paper", {}, l.paper);
  s.shader_texture(l.effect, "photo", image_data(1, 1, {1, 2, 3, 255}));
  s.shader_of(l.effect).samplers.push_back(std::make_unique<S::ShaderSamplerT>());
  s.shader_of(l.effect).samplers[0]->field = "smooth";
  s.pkg->composition->effects = {l.effect};
  s.t().root = s.frames(10);
  return l;
}

/// What refuses a scene, with its fields compiled where it gets so far.
std::string refused(const std::function<void(Look&)>& change) {
  Look l = look();
  change(l);
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = l.s.wire();  // the build reads its resources in it
  auto pb = ir::PackageBuild::from_wire(wire, d);
  if (!pb) return messages(d);
  if (ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) && ir::bake_stage(*pb, d) && ir::entity_stage(*pb, d)) {
    add_shaders(*pb, kTypes);
    pb->finish(d);
  }
  return messages(d);
}

TEST(PackageShader, AWholeOneBuilds) {
  EXPECT_EQ(refused([](Look&) {}), "");
  // Without the stage that compiles it there is no package.
  Look l = look();
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(l.s.wire(), d));
  EXPECT_NE(messages(d).find("no stage of this build compiled"), std::string::npos) << messages(d);
}

TEST(PackageShader, WhatAShaderNamesIsHeldToItsPoint) {
  struct Case {
    std::function<void(Look&)> change;
    const char* says;
  };
  const Case cases[] = {
      {[](Look& l) { l.s.shader_of(l.effect).point = At(9); }, "9, not a member of ShaderPoint"},
      {[](Look& l) { l.s.shader_of(l.effect).type_name.clear(); }, "names no type"},
      {[](Look& l) { l.s.shader_of(l.effect).source.reset(); }, "has no source"},
      {[](Look& l) { l.s.shader_of(l.effect).width = 4; }, "makes none"},
      {[](Look& l) { l.s.shader_of(l.paper).height = 0; }, "64 x 0 texels"},
      {[](Look& l) { l.s.shader_of(l.paper).width = 16385; }, "1 to 16384"},
      {[](Look& l) { l.s.pkg->composition->effects = {l.paper}; }, "makes a texture; an effect is"},
      {[](Look& l) { l.s.pkg->composition->effects = {0}; }, "is no Shader"},
      {[](Look& l) { l.s.pkg->composition->effects = {99}; }, "does not have"},
      {[](Look& l) { l.s.base(l.effect, P::ShaderReach, constant({1})); }, "reads no pixel round its own"},
      {[](Look& l) { l.s.shader_of(l.effect).point = At::FrameFilter; }, "how far from a pixel does it read?"},
      {[](Look& l) { l.s.base(l.paper, P::ShaderReach, constant({1})); }, "states a reach, and is no effect"},
      {[](Look& l) { l.s.base(l.paper, P::Visible, constant({0})); }, "no effect to leave out"},
      {[](Look& l) { l.s.base(l.amount, P::ShaderReach, constant({1})); }, "is a Shader's"},
      {[](Look& l) { l.s.base(l.effect, P::ShaderElement, constant({1, 0, 0, 0})); }, "what a ShaderValue gives"},
      {[](Look& l) { l.s.pkg->composition->nodes[l.amount]->parent = 0; }, "lies under no Shader"},
      {[](Look& l) { l.s.group(l.amount); }, "lies under a ShaderValue"},
      {[](Look& l) { l.s.shader_texture(l.paper, "own", {}, l.paper); }, "made from its own"},
      {[](Look& l) { l.s.shader_of(l.effect).textures[0]->node = l.effect; }, "makes no texture"},
      {[](Look& l) { l.s.shader_of(l.effect).textures[1]->node = l.paper; }, "an image and a node"},
      {[](Look& l) { l.s.shader_of(l.effect).textures[0]->node = 0xFFFFFFFFu; }, "neither an image nor a node"},
      {[](Look& l) { l.s.shader_of(l.effect).textures[1]->field = "paper"; }, "\"paper\" twice"},
      {[](Look& l) { l.s.shader_value(l.effect, "amount", {1}); }, "a second time"},
      {[](Look& l) { l.s.shader_value(l.effect, "paper", {1}); }, "a texture or a sampler"},
      {[](Look& l) { l.s.resources[l.s.shader_of(l.effect).source->index()] = shader_source({{"/tmp/look.slang", ""}}); }, "not a path an import finds"},
      {[](Look& l) { l.s.resources[l.s.shader_of(l.effect).source->index()] = shader_source({{"a", ""}, {"c", ""}, {"b", ""}}); }, "in order of their paths"},
      {[](Look& l) { l.s.resources[l.s.shader_of(l.effect).source->index()] = {1, 2, 3}; }, "not a ShaderSource"},
  };
  for (const Case& c : cases) {
    const std::string said = refused(c.change);
    EXPECT_NE(said.find(c.says), std::string::npos) << "wanted: " << c.says << "\nsaid: " << said;
  }
}

/// `change` made to a scene of a mesh and a formula's surface that wear one material, whose type reads `reads`.
std::string worn(const std::function<void(Package&, S::SurfaceT& mesh, S::SurfaceT& formula, std::uint32_t shader)>& change, std::uint32_t reads = 0) {
  Package s;
  const std::uint32_t mesh = s.mesh(0), formula = s.surface(0, s.b.param(0), s.b.param(1), s.b.constant(0.0));
  const std::uint32_t stone = s.shader(At::SurfaceMaterial, "Stone", "stone");
  s.shader_value(stone, "rough", {0.5});
  const auto of = [&](std::uint32_t n) -> S::SurfaceT& { return *s.pkg->composition->nodes[n]->kind.AsSurface(); };
  of(mesh).shader = of(formula).shader = stone;
  s.t().root = s.frames(10);
  s.camera();
  change(s, of(mesh), of(formula), stone);
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = s.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  if (!pb) return messages(d);
  if (ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) && ir::bake_stage(*pb, d) && ir::entity_stage(*pb, d)) {
    add_shaders(*pb, {{"Stone", {shader_field("rough", T::Float)}}, {"Paper", {}}});
    for (auto& row : pb->object().baked->shaders) row->reads = reads;
    if (auto done = pb->finish(d))
      if (const auto file = ir::parse_container(done->file, ir::Verify::Full, d)) SceneEvaluator::create(*file, d);
  }
  return messages(d);
}

TEST(PackageShader, ASurfaceWearsAMaterialThatFitsIt) {
  using Surface = S::SurfaceT;
  using U = std::uint32_t;
  EXPECT_EQ(worn([](Package&, Surface&, Surface&, U) {}), "");
  struct Case {
    std::function<void(Package&, Surface&, Surface&, U)> change;
    const char* says;
    U reads = 0;
  };
  const Case cases[] = {
      {[](Package&, Surface& m, Surface&, U) { m.shader = 0; }, "is no Shader"},
      {[](Package&, Surface& m, Surface&, U) { m.shader = 99; }, "does not have"},
      {[](Package& s, Surface& m, Surface&, U) { m.shader = s.shader(At::DataTexel, "Paper", "paper"); }, "is no ISurfaceMaterial, no IPaintedSurface and no IMatter"},
      {[](Package& s, Surface&, Surface&, U of) { s.pkg->composition->effects = {of}; }, "is a surface's material; an effect is"},
      {[](Package& s, Surface&, Surface&, U of) { s.base(of, P::ShaderReach, constant({1})); }, "states a reach, and is no effect"},
      {[](Package&, Surface& m, Surface&, U) { m.color_by = std::make_unique<S::ColorByT>(); }, "a shader's material and a colour by value"},
      {[](Package&, Surface&, Surface& f, U) { f.lines = std::make_unique<S::SurfaceLinesT>(); }, "a shader's material and lines of u and v"},
      {[](Package&, Surface& m, Surface&, U) { m.shader = 0xFFFFFFFFu; }, "", kReadsUv},
      {[](Package&, Surface&, Surface&, U) {}, "reads (u, v), and its mesh has none", kReadsUv},
      {[](Package&, Surface& m, Surface&, U) { m.shader = 0xFFFFFFFFu; }, "reads a second set of coordinates", kReadsUv2},
      {[](Package&, Surface&, Surface&, U) {}, "reads a colour or a value of each vertex", kReadsColor},
      {[](Package&, Surface&, Surface&, U) {}, "", kLetsThrough},
  };
  for (const Case& c : cases) {
    const std::string said = worn(c.change, c.reads);
    if (*c.says) EXPECT_NE(said.find(c.says), std::string::npos) << "wanted: " << c.says << "\nsaid: " << said;
    else EXPECT_EQ(said, "");
  }
}

TEST(PackageShader, AThingIsCarvedOutOfWhatIsOpaque) {
  const auto matter = [](Package& s, S::SurfaceT&, S::SurfaceT&, std::uint32_t of) { s.shader_of(of).point = At::Matter; };
  EXPECT_EQ(worn(matter, kReadsDepth), "");
  const std::string deep = worn(matter, kGivesWay);
  EXPECT_NE(deep.find("NOT_DRAWN_YET"), std::string::npos) << deep;
  EXPECT_NE(deep.find("leave `way` out"), std::string::npos) << deep;
  // Time is given to a type that reads it and one that doesn't: the build says which of them it is.
  EXPECT_EQ(worn([&](Package& s, S::SurfaceT& m, S::SurfaceT& f, std::uint32_t of) {
              matter(s, m, f, of);
              s.shader_value(of, kSecondsField, {1});
            }),
            "");
  // Which is the engine's own field, and no other point's.
  const std::string other = worn([](Package& s, S::SurfaceT&, S::SurfaceT&, std::uint32_t of) { s.shader_value(of, kSecondsField, {1}); });
  EXPECT_NE(other.find("does not have as one"), std::string::npos) << other;
  const std::string effect = worn([&](Package& s, S::SurfaceT& m, S::SurfaceT& f, std::uint32_t of) {
    matter(s, m, f, of);
    s.pkg->composition->effects = {of};
  });
  EXPECT_NE(effect.find("is what a body is made of"), std::string::npos) << effect;
}

TEST(PackageShader, WhatDrawsInSpaceIsADensitysAlone) {
  const auto said = [](const std::function<void(Package&, S::DensityT&, std::uint32_t)>& change) {
    Package s;
    const std::uint32_t gas = s.density(S::DensityKind::Shader, true), of = s.shader(At::AlongRay, "Gas", "gas");
    S::DensityT& d = *s.pkg->composition->nodes[gas]->kind.AsDensity();
    d.shader = of, d.low = std::make_unique<S::Vec3>(-1, -1, -1), d.high = std::make_unique<S::Vec3>(1, 1, 2), d.detail = .5;
    s.t().root = s.frames(10);
    s.camera();
    change(s, d, of);
    ir::Diagnostics out;
    const std::vector<std::uint8_t> wire = s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, out);
    if (pb && ir::validate_stage(*pb, out) && ir::solve_stage(*pb, out) && ir::resolve_stage(*pb, out) && ir::bake_stage(*pb, out) && ir::entity_stage(*pb, out)) {
      add_shaders(*pb, {{"Gas", {}}, {"Paper", {}}});
      pb->finish(out);
    }
    return messages(out);
  };
  EXPECT_EQ(said([](Package&, S::DensityT&, std::uint32_t) {}), "");
  EXPECT_EQ(said([](Package&, S::DensityT& d, std::uint32_t) { d.low.reset(), d.high.reset(); }), "");  // everywhere
  struct Case {
    std::function<void(Package&, S::DensityT&, std::uint32_t)> change;
    const char* says;
  };
  const Case cases[] = {
      {[](Package&, S::DensityT& d, std::uint32_t) { d.shader = 0; }, "is no Shader"},
      {[](Package&, S::DensityT& d, std::uint32_t) { d.shader = 99; }, "does not have"},
      {[](Package& s, S::DensityT& d, std::uint32_t) { d.shader = s.shader(At::DataTexel, "Paper", "paper"); }, "is no IAlongRay"},
      {[](Package&, S::DensityT& d, std::uint32_t) { d.covers = false; }, "covers nothing"},
      {[](Package&, S::DensityT& d, std::uint32_t) { d.detail = .3f; }, "is not 1, 0.5 or 0.25"},
      {[](Package&, S::DensityT& d, std::uint32_t) { d.high.reset(); }, "from low to high"},
      {[](Package&, S::DensityT& d, std::uint32_t) { d.high = std::make_unique<S::Vec3>(1, -1, 2); }, "from low to high"},
      {[](Package&, S::DensityT& d, std::uint32_t) { d.kind = S::DensityKind::Ball; }, "which it does not have"},
      {[](Package& s, S::DensityT&, std::uint32_t of) { s.pkg->composition->effects = {of}; }, "which draws in space"},
      {[](Package& s, S::DensityT&, std::uint32_t of) { s.pkg->composition->nodes[s.mesh(0)]->kind.AsSurface()->shader = of; }, "is no ISurfaceMaterial"},
  };
  for (const Case& c : cases) {
    const std::string got = said(c.change);
    EXPECT_NE(got.find(c.says), std::string::npos) << "wanted: " << c.says << "\nsaid: " << got;
  }
}

/// `change` made to lines whose points a shader gives from those of a mesh and one number, and `build` to its row as compiled.
std::string rows_say(const std::function<void(Rows&, std::uint32_t shader)>& change, const std::function<void(S::BakedShaderT&)>& build = [](S::BakedShaderT&) {}) {
  Rows s;
  s.camera();
  S::SampledMeshT sheet;
  sheet.mesh = std::make_unique<S::ResourceRef>(s.ref(shape_mesh())), sheet.sample_step = kFlicksPerSecond;
  const auto id = blob_id(0);
  auto blob = std::make_unique<S::BlobT>();
  blob->digest = std::make_unique<S::BlobDigest>(S::BlobHashAlgorithm::Sha256, flatbuffers::span<const std::uint8_t, 32>(id)), blob->size = 4096, blob->role = "shape";
  s.pkg->blobs.push_back(std::move(blob));
  sheet.samples.push_back(std::make_unique<S::ShapeSampleT>());
  sheet.samples[0]->low = std::make_unique<S::Vec3>(0, 0, 0), sheet.samples[0]->high = std::make_unique<S::Vec3>(1, 1, 1);
  S::SurfaceT surface;
  surface.source.Set(std::move(sheet));
  S::NodeKindUnion kind;
  kind.Set(std::move(surface));
  const std::uint32_t mesh = s.add(std::move(kind), 0, "Mesh"), shader = s.shader(At::DataRow, "Ink", "ink"), table = s.table(6);
  s.base(mesh, P::SampleTime, constant({0}));
  s.shader_value(shader, "lift", {0.5});
  auto points = std::make_unique<S::ShaderPointsT>();
  points->field = "skin", points->surface = mesh;
  s.shader_of(shader).points.push_back(std::move(points));
  S::ColumnT& place = s.column(table, "place", Kind::Place, 3, S::ColumnSource::Made);
  place.maker = shader, place.least = {0, 0, 0}, place.greatest = {1, 1, 1};
  s.lines(table, 0);
  change(s, shader);
  ir::Diagnostics d;
  const std::vector<std::uint8_t> wire = s.wire();
  auto pb = ir::PackageBuild::from_wire(wire, d);
  if (!pb) return messages(d);
  if (ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) && ir::bake_stage(*pb, d) && ir::entity_stage(*pb, d)) {
    add_shaders(*pb, {{"Ink", {shader_field("skin", T::Points), shader_field("lift", T::Float), shader_field("eye", T::Eye)}}, {"Tint", {}}});
    S::BakedShaderT& row = *pb->object().baked->shaders.front();
    row.run = 3, row.outputs.push_back(std::make_unique<S::ShaderFieldT>(shader_field("place", T::Float, 3)));
    build(row);
    pb->finish(d);
  }
  return messages(d);
}

TEST(PackageShader, WhatGivesRowsReadsPointsAndTheEye) {
  const auto nothing = [](Rows&, std::uint32_t) {};
  const auto says = [](const std::string& said, const char* what) { EXPECT_NE(said.find(what), std::string::npos) << "wanted: " << what << "\nsaid: " << said; };
  EXPECT_EQ(rows_say(nothing), "");
  says(rows_say([](Rows& s, std::uint32_t k) { s.shader_of(k).points.clear(); }), "gives no mesh for \"skin\", a Points");
  says(rows_say([](Rows& s, std::uint32_t k) { s.shader_of(k).points[0]->field = "hair"; }), "gives a mesh for \"hair\", which \"Ink\"'s Params does not have as one");
  says(rows_say([](Rows& s, std::uint32_t k) { s.shader_of(k).points[0]->field = "lift"; }), "\"lift\"");
  says(rows_say([](Rows& s, std::uint32_t k) { s.shader_of(k).points[0]->surface = k; }), "which is no Surface");
  says(rows_say([](Rows& s, std::uint32_t k) { s.shader_of(k).points.push_back(std::make_unique<S::ShaderPointsT>(*s.shader_of(k).points[0])); }), "\"skin\" twice");
  says(rows_say([](Rows& s, std::uint32_t k) { s.shader_of(k).frame = k; }), "which has none");
  says(rows_say([](Rows& s, std::uint32_t k) { s.shader_value(k, "eye", {1}); }), "\"eye\"");
  says(rows_say([](Rows& s, std::uint32_t k) { s.shader_texture(k, "paper", image_data(1, 1, {1, 2, 3, 255})); }), "it reads numbers, Points and the Eye so far");
  // Any other reads no points and stands nowhere.
  const auto tint = [](Rows& s) { return s.pkg->composition->effects.emplace_back(s.shader(At::FrameEffect, "Tint", "tint")); };
  says(rows_say([&](Rows& s, std::uint32_t k) { s.shader_of(tint(s)).points.push_back(std::make_unique<S::ShaderPointsT>(*s.shader_of(k).points[0])); }), "gives no rows: only a DataRow does");
  says(rows_say([&](Rows& s, std::uint32_t) { s.shader_of(tint(s)).frame = 0; }), "gives no rows: only a DataRow stands in one");
  // And what a build says of the type.
  says(rows_say(nothing, [](S::BakedShaderT& b) { b.outputs.clear(); }), "built without outputs");
  says(rows_say(nothing, [](S::BakedShaderT& b) { b.run = 0; }), "a run of 0");
  says(rows_say(nothing, [](S::BakedShaderT& b) { b.outputs[0]->type = T::Bool; }), "an output is 1 to 4 of float, int or uint");
  says(rows_say(nothing, [](S::BakedShaderT& b) { b.outputs[0]->elements = 2; }), "an output is 1 to 4 of float, int or uint");
  says(rows_say(nothing, [](S::BakedShaderT& b) { b.outputs.push_back(std::make_unique<S::ShaderFieldT>(*b.outputs[0])); }), "without a name of its own");
}

TEST(PackageShader, EachFieldIsGivenOnceInAsManyNumbersAsItsTypeHas) {
  struct Case {
    std::function<void(Look&)> change;
    const char* says;
  };
  const auto value = [](Look& l, std::uint32_t k) -> S::ShaderValueT& { return *l.s.pkg->composition->nodes[k]->kind.AsShaderValue(); };
  const Case cases[] = {
      {[&](Look& l) { value(l, l.amount).field = "amonut"; }, "gives a value for \"amonut\", which \"Tint\"'s Params does not have as one; its fields are amount, ink, turn, paper, photo, smooth"},
      {[&](Look& l) { value(l, l.amount).field = "amonut"; }, "gives no value for \"amount\", a float"},
      {[&](Look& l) { value(l, l.amount + 1).size = 2; }, "gives \"ink\", a float3 in 2 numbers, not 3"},
      {[&](Look& l) { value(l, l.amount + 3).element = 2; }, "gives turn[2], and \"turn\", a float2[2] has 2 elements"},
      {[&](Look& l) { value(l, l.amount + 3).field = "spare"; }, "gives no value for turn[1] of \"turn\", a float2[2]"},
      {[](Look& l) { l.s.shader_of(l.effect).textures.pop_back(); }, "gives no texture for \"photo\", a Tex2D"},
      {[](Look& l) { l.s.shader_of(l.effect).samplers.clear(); }, "gives no sampler for \"smooth\""},
      {[](Look& l) { l.s.shader_of(l.paper).format = S::TexelFormat::Uint; }, "a texture of whole numbers"},
      {[](Look& l) { l.s.shader_texture(l.effect, "more", {}, l.paper); }, "gives a texture for \"more\""},
  };
  for (const Case& c : cases) {
    const std::string said = refused(c.change);
    EXPECT_NE(said.find("SHADER_FIELD"), std::string::npos);
    EXPECT_NE(said.find(c.says), std::string::npos) << "wanted: " << c.says << "\nsaid: " << said;
  }
}

TEST(PackageShader, AFormulaStandsByItself) {
  // `change` made to the tint with a formula of two numbers that goes by one value of the scene; the row it is compiled into has that.
  const auto said = [](const std::function<void(Look&, S::ShaderFormulaT&)>& change, bool other_code = false) {
    Look l = look();
    const auto give = [&](std::uint32_t takes, E out) {
      auto f = std::make_unique<S::ShaderFormulaT>();
      f->field = "way", f->takes = std::uint8_t(takes);
      f->formula = std::make_unique<S::ExprRefT>();
      f->formula->outputs = {out.id};
      l.s.shader_of(l.effect).formulas.push_back(std::move(f));
    };
    give(2, l.s.b.param(0) * l.s.b.param(2) + l.s.b.param(1));
    l.s.shader_value(l.effect, "way.given", {0.5});
    change(l, *l.s.shader_of(l.effect).formulas[0]);
    ir::Diagnostics d;
    const std::vector<std::uint8_t> wire = l.s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, d);
    if (pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) && ir::bake_stage(*pb, d) && ir::entity_stage(*pb, d)) {
      auto types = kTypes;
      types["Tint"].push_back(shader_field("way.given", T::Float));
      add_shaders(*pb, types);
      std::optional<Graph> whole;
      const std::vector<FieldFormula> of = formulas_of(*pb->view().composition(), l.effect, whole);
      EXPECT_EQ(of.at(0).given, 1u);
      ir::Hash key = formula_key(of);
      if (other_code) key.bytes[0] ^= 1;
      const auto h = [&] { return std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(key.bytes.data(), 32)); };
      pb->object().composition->nodes[l.effect]->kind.AsShader()->formula_key = h();
      for (auto& row : pb->object().baked->shaders)
        if (row->type_name == "Tint") row->formula_key = h();
      pb->finish(d);
    }
    return messages(d);
  };
  EXPECT_EQ(said([](Look&, S::ShaderFormulaT&) {}), "");
  EXPECT_NE(said([](Look&, S::ShaderFormulaT&) {}, true).find("its code was not built with"), std::string::npos);
  struct Case {
    std::function<void(Look&, S::ShaderFormulaT&)> change;
    const char* says;
  };
  const Case cases[] = {
      {[](Look&, S::ShaderFormulaT& f) { f.takes = 0; }, "0 arguments; it has 1 to 4"},
      {[](Look&, S::ShaderFormulaT& f) { f.takes = 5; }, "5 arguments"},
      {[](Look&, S::ShaderFormulaT& f) { f.formula->outputs.resize(5, f.formula->outputs[0]); }, "5 outputs"},
      {[](Look&, S::ShaderFormulaT& f) { f.field = "ink"; }, "or as a formula"},
      {[](Look& l, S::ShaderFormulaT& f) { f.formula->outputs = {(l.s.b.param(0) * l.s.b.time()).id}; }, "a Time leaf"},
      {[](Look& l, S::ShaderFormulaT& f) { f.formula->outputs = {l.s.b.param(1026).id}; }, "more than 1024"},
  };
  for (const Case& c : cases) {
    const std::string got = said(c.change);
    EXPECT_NE(got.find(c.says), std::string::npos) << "wanted: " << c.says << "\nsaid: " << got;
  }
}

TEST(PackageShader, AShortArrayMayBeGivenAsAVectorIs) {
  const auto said = [](std::vector<double> given, T type, std::uint8_t size, std::uint32_t elements, std::vector<double> second = {}) {
    Look l = look();
    l.s.shader_value(l.effect, "speeds", given);
    if (!second.empty()) l.s.shader_value(l.effect, "speeds", second, 1);
    auto types = kTypes;
    types["Tint"].push_back(shader_field("speeds", type, size, elements));
    ir::Diagnostics d;
    const std::vector<std::uint8_t> wire = l.s.wire();
    auto pb = ir::PackageBuild::from_wire(wire, d);
    if (pb && ir::validate_stage(*pb, d) && ir::solve_stage(*pb, d) && ir::resolve_stage(*pb, d) && ir::bake_stage(*pb, d) && ir::entity_stage(*pb, d)) {
      add_shaders(*pb, types);
      pb->finish(d);
    }
    return messages(d);
  };
  EXPECT_EQ(said({3, 4, 5}, T::Float, 1, 3), "");
  EXPECT_EQ(said({3, 4}, T::Int, 1, 2), "");
  EXPECT_EQ(said({3, 4, 5}, T::Float, 3, 1), "");
  EXPECT_NE(said({3, 4, 5}, T::Float, 1, 4).find("gives \"speeds\", a float[4], 3 numbers"), std::string::npos);
  EXPECT_NE(said({3, 4}, T::Float, 2, 2).find("gives no value for speeds[1]"), std::string::npos);
  EXPECT_NE(said({3, 4}, T::Float, 1, 2, {5}).find("in 2 numbers, not 1"), std::string::npos);
}

TEST(PackageShader, ANumberOfTheSceneAsAFieldHoldsIt) {
  EXPECT_EQ(field_bits(T::Float, 0.5), 0x3f000000u);
  EXPECT_EQ(field_bits(T::Float, -0.0), 0u);
  EXPECT_EQ(field_bits(T::Int, -2.6), std::uint32_t(-3));
  EXPECT_EQ(field_bits(T::Int, 1e12), 0x7fffffffu);
  EXPECT_EQ(field_bits(T::Uint, 4294967295.0), 0xffffffffu);
  EXPECT_EQ(field_bits(T::Uint, -4), 0u);
  EXPECT_EQ(field_bits(T::Bool, 0.25), 1u);
  EXPECT_EQ(field_bits(T::Bool, 0), 0u);
  EXPECT_EQ(bare_bits(-0.0), 0x80000000u);
  EXPECT_EQ(bare_bits(1e300), 0x7f800000u);
  EXPECT_EQ(bare_bits(-std::numeric_limits<double>::quiet_NaN()), bare_bits(std::numeric_limits<double>::quiet_NaN()));
}

TEST(PackageShader, OthersTexturesComeFirst) {
  Look l = look();
  const auto cells = l.s.shader(At::DataTexel, "Paper");
  l.s.shader_texture(l.paper, "cells", {}, cells);
  l.s.shader(At::FrameEffect, "Unused");
  flatbuffers::FlatBufferBuilder fbb;
  fbb.Finish(S::Composition::Pack(fbb, l.s.pkg->composition.get()));
  EXPECT_EQ(shaders_in_use(*flatbuffers::GetRoot<S::Composition>(fbb.GetBufferPointer())),
            (std::vector<std::uint32_t>{cells, l.paper, l.effect}));
}

}  // namespace
}  // namespace palladion::eval::test
