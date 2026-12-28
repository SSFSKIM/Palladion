// The shaders of a scene in its frames' descriptions (package.fbs Shader, description.h ShaderCall; C12 N6): what a frame
// calls each with, when it leaves one out, and what makes two frames differ.
#include <gtest/gtest.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <set>
#include <string>

#include "corpus.h"
#include "palladion/ir/footage.h"
#include "palladion/eval/shaders.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/shaders.h"
#include "table_build.h"

namespace palladion::scene::test {
namespace {

using At = S::ShaderPoint;
using T = S::ShaderFieldType;
using eval::test::shader_field;

float number(std::uint32_t bits) { return std::bit_cast<float>(bits); }

std::map<std::string, std::vector<S::ShaderFieldT>> types() {
  S::ShaderFieldT amount = shader_field("amount", T::Float);
  amount.range = std::make_unique<S::Vec2>(0, 1);
  std::map<std::string, std::vector<S::ShaderFieldT>> out;
  out["Paper"] = {shader_field("cells", T::Int)};
  out["Tint"] = {shader_field("turn", T::Float, 2, 2), amount, shader_field("paper", T::Texture), shader_field("photo", T::Texture), shader_field("on", T::Bool)};
  out["Blur"] = {shader_field("radius", T::Float)};
  return out;
}

/// Over 40 frames, before a square that moves for the first 5: a paper whose cells grow over 6 to 12, a tint of the whole
/// frame that reads it, animated past its range over 14 to 20; and a blur whose reach follows its radius, there from
/// frame 24 on.
struct Film {
  Package s;
  std::uint32_t paper, tint, blur, amount, radius;
};
/// `hills`: how many squares of the frame's size lie in a group that slides over all of it.
Film film(const std::string& text = "tint", int hills = 0) {
  Film f;
  Package& s = f.s;
  Spans span{s, {}};
  const auto square = s.path(0, unit_square());
  styled(s, square);
  s.tween(square, P::Translation, span(0, 5), constant({0, 0, 0}), constant({1, 0, 0}));
  if (hills) {
    const auto group = s.group();
    s.tween(group, P::Translation, span(0, 40), constant({0, 0, 0}), constant({3, 0, 0}));
    for (int k = 0; k < hills; ++k) {
      const auto n = s.path(group, unit_square());
      styled(s, n, 0);
      s.base(n, P::Scale, constant({9, 5, 1}));
    }
  }
  f.paper = s.shader(At::DataTexel, "Paper", "paper");
  s.tween(s.shader_value(f.paper, "cells", {4}), P::ShaderElement, span(6, 6), constant({4, 0, 0, 0}), constant({6, 0, 0, 0}));
  f.tint = s.shader(At::FrameEffect, "Tint", text);
  s.shader_value(f.tint, "on", {2});
  f.amount = s.shader_value(f.tint, "amount", {0.5});
  s.tween(f.amount, P::ShaderElement, span(14, 6), constant({0.5, 0, 0, 0}), constant({2, 0, 0, 0}));
  s.shader_value(f.tint, "turn", {3, 4}, 1);
  s.shader_value(f.tint, "turn", {1, 2}, 0);
  s.shader_texture(f.tint, "photo", eval::test::image_data(1, 1, {1, 2, 3, 255}));
  s.shader_texture(f.tint, "paper", {}, f.paper);
  f.blur = s.shader(At::FrameFilter, "Blur", "blur");
  f.radius = s.shader_value(f.blur, "radius", {0});
  s.tween(f.radius, P::ShaderElement, span(24, 6), constant({0, 0, 0, 0}), constant({0.3, 0, 0, 0}));
  const E radius = read(s, f.radius, C::Property, 0, P::ShaderElement);
  s.base(f.blur, P::ShaderReach, expr({(radius * 3.0).id}));
  s.base(f.blur, P::Visible, expr({select(lt(s.b.constant(0.0), radius), s.b.constant(1.0), s.b.constant(0.0)).id}));
  s.pkg->composition->effects = {f.tint, f.blur};
  span.finish(40);
  return f;
}

std::unique_ptr<eval::test::Built> built(Film& f, const std::string& module_text = "module shader;", const std::string& compiler = "1") {
  return eval::test::build(f.s, [&](ir::PackageBuild& pb) { eval::test::add_shaders(pb, types(), module_text, compiler); });
}

std::vector<std::shared_ptr<const FrameDescription>> frames(const eval::test::Built& b, std::int64_t count = 40, std::uint32_t steps = 1) {
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b.file, d);
  EXPECT_TRUE(o) << messages(d);
  std::vector<std::shared_ptr<const FrameDescription>> out;
  if (!o) return out;
  Worker w(o);
  for (std::int64_t f = 0; f < count; ++f) {
    out.push_back(w.describe(f, {steps}, d));
    EXPECT_TRUE(out.back()) << messages(d);
    if (out.back()) EXPECT_EQ(messages(validate_description(*out.back(), steps)), "") << "frame " << f;
  }
  return out;
}

TEST(SceneShaders, AFrameWithKeptLayersIsNamedByItsEffectsToo) {
  Film f = film("tint", 3);
  const auto b = built(f);
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o, {.layer_least = 0});
  for (const std::int64_t at : {8, 16, 30}) {
    const auto out = w.describe(at, {1}, d, true);
    ASSERT_TRUE(out) << messages(d);
    EXPECT_TRUE(std::ranges::any_of(out->overlay.at(0)->draws, [](const Draw2* x) { return x->picture && x->picture->kept > 0; })) << at;
    EXPECT_EQ(messages(validate_description(*out, 1)), "") << at;
  }
}

TEST(SceneShaders, AFrameHoldsEachEffectsValuesInTheOrderOfItsFields) {
  Film f = film();
  const auto b = built(f);
  ASSERT_TRUE(b);
  expect_same("shaders", *b);
  const auto at = frames(*b);
  ASSERT_EQ(at.size(), 40u);
  const ShaderCall& tint = *at[0]->effects.at(0);
  EXPECT_EQ(at[0]->effects.size(), 1u);  // the blur is at radius 0
  EXPECT_EQ(tint.point, At::FrameEffect);
  ASSERT_EQ(tint.values.size(), 6u);
  for (std::size_t k = 0; k < 4; ++k) EXPECT_EQ(number(tint.values[k]), float(k + 1));
  EXPECT_EQ(number(tint.values[4]), 0.5f);
  EXPECT_EQ(tint.values[5], 1u);
  ASSERT_EQ(tint.textures.size(), 2u);
  ASSERT_TRUE(tint.textures[0].made);
  EXPECT_EQ(tint.textures[0].made->values, (std::vector<std::uint32_t>{4}));
  EXPECT_EQ(tint.textures[0].made->width, 64u);
  EXPECT_FALSE(tint.textures[1].image.is_zero());
  EXPECT_EQ(number(at[30]->effects.at(0)->values[4]), 1.0f);  // held to its range
  const ShaderCall& blur = *at[30]->effects.at(1);
  EXPECT_NEAR(blur.reach, 0.9, 1e-6);
  EXPECT_EQ(blur.reach_unit, S::ReachUnit::Frame);
}

TEST(SceneShaders, AnArrayGivenWholeIsHandedOnNumberByNumber) {
  Film f = film();
  const E grown = read(f.s, f.radius, C::Property, 0, P::ShaderElement) * 10.0;
  const auto v = f.s.shader_value(f.tint, "steps", {0, 0, 0});
  f.s.pkg->composition->nodes[v]->properties.clear();
  f.s.base(v, P::ShaderElement, expr({f.s.b.constant(4.0).id, grown.id, f.s.b.constant(-2.0).id, f.s.b.constant(0.0).id}));
  auto of = types();
  of["Tint"].push_back(shader_field("steps", T::Int, 1, 3));
  const auto b = eval::test::build(f.s, [&](ir::PackageBuild& pb) { eval::test::add_shaders(pb, of); });
  ASSERT_TRUE(b);
  const auto at = frames(*b);
  const auto steps = [&](std::size_t k) {
    const auto& all = at.at(k)->effects.at(0)->values;
    return std::vector<std::int32_t>{std::int32_t(all.at(6)), std::int32_t(all.at(7)), std::int32_t(all.at(8))};
  };
  EXPECT_EQ(steps(0), (std::vector<std::int32_t>{4, 0, -2}));
  EXPECT_EQ(steps(30), (std::vector<std::int32_t>{4, 3, -2}));
}

TEST(SceneShaders, AFieldIsReadAtTheFramesMomentAndNamedByItsSamples) {
  // Three samples of a column, at frames 10, 20 and 30, beside a constant one.
  const auto film = [](float last) {
    constexpr std::int64_t kFrame = eval::kFlicksPerSecond / 60;
    Package s;
    s.pkg->frame_rate = std::make_unique<S::Rational>(60, 1);
    Spans span{s, {}};
    styled(s, s.path(0, unit_square()));
    const auto grid = s.grid({eval::test::axis(2, 5, -1, S::Spread::Repeat)}, 10 * kFrame);
    s.grid_column(grid, "still", 1, eval::test::column_data(std::vector<float>{1, 2}));
    s.grid_column(grid, "v", 1);
    s.grid_samples(grid, 2, {eval::test::column_data(std::vector<float>{1, 2, 3, 4})});
    s.grid_samples(grid, 1, {eval::test::column_data(std::vector<float>{3, last})});
    s.base(grid, P::SampleTime, expr({(s.b.time() - 10.0 / 60).id}));
    const auto heat = s.shader(At::FrameEffect, "Heat", "heat");
    s.shader_value(heat, "amount", {0.5});
    s.shader_grid(heat, "still", grid, 0), s.shader_grid(heat, "v", grid, 1);
    s.pkg->composition->effects = {heat};
    span.finish(40);
    const auto b = eval::test::build(s, [&](ir::PackageBuild& pb) {
      std::map<std::string, std::vector<S::ShaderFieldT>> fields;
      fields["Heat"] = {shader_field("v", T::Field1), shader_field("amount", T::Float), shader_field("still", T::Field1)};
      eval::test::add_shaders(pb, fields, "module shader;", "1");
    });
    EXPECT_TRUE(b);
    std::vector<std::shared_ptr<const ShaderCall>> out;
    if (b)
      for (const auto& f : frames(*b)) out.push_back(f->effects.at(0));
    return out;
  };
  const auto at = film(4), other = film(5);
  ASSERT_EQ(at.size(), 40u);
  ASSERT_EQ(other.size(), 40u);
  for (std::size_t k = 0; k < 40; ++k) {
    const ShaderCall& c = *at[k];
    ASSERT_EQ(c.values.size(), 1 + 2 * field_words(1));  // the number, then the words of `v` and of `still`
    ASSERT_EQ(c.textures.size(), 2 * kFieldTextures);
    EXPECT_EQ(c.values[1], 2u);
    EXPECT_EQ(number(c.values[2]), 5.0f);
    EXPECT_EQ(number(c.values[3]), -1.0f);
    EXPECT_EQ(c.values[4] >> kFieldPast, std::uint32_t(S::Spread::Repeat));
    const bool moves = k > 10 && k < 20;  // the last sample is the second again
    EXPECT_EQ(c.values[4] & 3, std::uint32_t(moves ? kFieldMixed : kFieldStill)) << k;
    EXPECT_NEAR(number(c.values[5]), moves ? (double(k) - 10) / 10 : 0, 1e-6) << k;
    EXPECT_EQ(c.values[4 + field_words(1)] & 3, std::uint32_t(kFieldStill));
    EXPECT_EQ(c.textures[4].sample->hash, at[0]->textures[4].sample->hash);
    EXPECT_EQ(c.hash == at[k ? k - 1 : 0]->hash, k <= 10 || k > 20) << k;
    EXPECT_EQ(c.hash == other[k]->hash, k <= 20) << k << ": another number in one sample changes the frames beside it alone";
  }
}

TEST(SceneShaders, AMadeFieldIsNamedByWhatItsShaderIsGivenAndByWhatItIsHeldTo) {
  const auto film = [](double greatest) {
    Package s;
    s.pkg->frame_rate = std::make_unique<S::Rational>(60, 1);
    Spans span{s, {}};
    styled(s, s.path(0, unit_square()));
    const auto maker = s.shader(At::DataTexel, "Waves", "waves");
    s.shader_of(maker).width = 8, s.shader_of(maker).height = 1;
    const auto force = s.shader_value(maker, "force", {1});
    s.tween(force, P::ShaderElement, span(10, 10), constant({1, 0, 0, 0}), constant({3, 0, 0, 0}));
    const auto grid = s.grid({eval::test::axis(8, 0, 0.5, S::Spread::Repeat)});
    S::ColumnT& c = s.grid_column(grid, "height", 1);
    c.source = S::ColumnSource::Made, c.maker = maker, c.least = {-1}, c.greatest = {greatest};
    const auto heat = s.shader(At::FrameEffect, "Heat", "heat");
    s.shader_grid(heat, "v", grid, 0);
    s.pkg->composition->effects = {heat};
    span.finish(40);
    const auto b = eval::test::build(s, [&](ir::PackageBuild& pb) {
      std::map<std::string, std::vector<S::ShaderFieldT>> fields;
      fields["Heat"] = {shader_field("v", T::Field1)};
      fields["Waves"] = {shader_field("force", T::Float)};
      eval::test::add_shaders(pb, fields, "module shader;", "1");
    });
    EXPECT_TRUE(b);
    std::vector<std::shared_ptr<const ShaderCall>> out;
    if (b)
      for (const auto& f : frames(*b)) out.push_back(f->effects.at(0));
    return out;
  };
  const auto at = film(1), other = film(2);
  ASSERT_EQ(at.size(), 40u);
  ASSERT_EQ(other.size(), 40u);
  for (std::size_t k = 0; k < 40; ++k) {
    const ShaderCall& c = *at[k];
    ASSERT_EQ(c.textures.size(), kFieldTextures);
    ASSERT_EQ(c.values.size(), field_words(1));
    EXPECT_EQ(c.values[3], std::uint32_t(S::Spread::Repeat) << kFieldPast | kFieldCopied);
    for (std::size_t t = 0; t < kFieldTextures; ++t) EXPECT_EQ(c.again(t), t > 0);
    ASSERT_TRUE(c.textures[0].field);
    EXPECT_EQ(c.textures[0].field->maker->width, 8u);
    EXPECT_EQ(c.hash == at[k ? k - 1 : 0]->hash, k <= 10 || k > 20) << k;
    EXPECT_NE(c.hash, other[k]->hash);
    EXPECT_EQ(c.textures[0].maker()->hash, other[k]->textures[0].maker()->hash);
  }
}

TEST(SceneShaders, ATextureIsTheFrameThatItsFootageStandsAt) {
  Package s(60, 1);
  Spans span{s, {}};
  styled(s, s.path(0, unit_square()));
  const auto video = s.footage();  // 30 frames a second
  s.base(video, P::SampleTime, expr({(s.b.time() + 1.0).id}));
  const auto screen = s.shader(At::FrameEffect, "Screen", "screen");
  s.shader_texture(screen, "photo", {}, video);
  s.pkg->composition->effects = {screen};
  span.finish(40);
  const auto b = eval::test::build(s, [&](ir::PackageBuild& pb) {
    std::map<std::string, std::vector<S::ShaderFieldT>> fields;
    fields["Screen"] = {shader_field("photo", T::Texture)};
    eval::test::add_shaders(pb, fields, "module shader;", "1");
  });
  ASSERT_TRUE(b);
  expect_same("a texture that is footage", *b);
  const auto& pkg = *b->container->package();
  const auto clip = *ir::footage_of(pkg, *pkg.composition()->nodes()->Get(video)->kind_as_Footage());
  const auto at = frames(*b);
  ASSERT_EQ(at.size(), 40u);
  for (std::int64_t f = 0; f < 40; ++f) {
    const ShaderCall& c = *at[std::size_t(f)]->effects.at(0);
    ASSERT_EQ(c.textures.size(), 1u);
    EXPECT_EQ(clip.frame_of(c.textures[0].image), 30 + f / 2) << f;
    if (f) EXPECT_EQ(c.hash == at[std::size_t(f - 1)]->effects.at(0)->hash, f % 2 == 1) << f;
  }
}

TEST(SceneShaders, PaintAndMistFollowTheMomentOfTheHit) {
  Package s;
  Spans span{s, {}};
  const E t = s.b.time() * 60.;
  // A control that changes only inside the first exposure. First and last samples also agree in the second frame.
  const auto drive = [&](At point) {
    const auto shader = s.shader(point, "Blur", point == At::AlongRay ? "gas" : "stone");
    const auto v = s.shader_value(shader, "radius", {0});
    s.pkg->composition->nodes[v]->properties.clear();
    const auto zero = s.b.constant(0.).id;
    s.base(v, P::ShaderElement, expr({max(s.b.constant(0.), s.b.constant(.25) - abs(t - .5)).id, zero, zero, zero}));
    return shader;
  };
  const auto stone = drive(At::SurfaceMaterial);
  const auto surface = s.mesh(0);
  s.pkg->composition->nodes[surface]->kind.AsSurface()->shader = stone;
  const auto air = drive(At::AlongRay);
  const auto gas = s.density(S::DensityKind::Shader, true);
  auto& d = *s.pkg->composition->nodes[gas]->kind.AsDensity();
  d.shader = air, d.detail = .25, d.low = std::make_unique<S::Vec3>(-1, -2, -3), d.high = std::make_unique<S::Vec3>(1, 2, 3);
  s.camera();
  span.finish(3);
  const auto made = eval::test::build(s, [&](ir::PackageBuild& pb) { eval::test::add_shaders(pb, types()); });
  ASSERT_TRUE(made);
  const auto at = frames(*made, 3, 8);
  ASSERT_EQ(at.size(), 3u);
  ASSERT_TRUE(at[0] && at[1] && at[2]);
  EXPECT_NE(at[0]->digest, at[1]->digest);
  EXPECT_EQ(at[1]->digest, at[2]->digest);
  EXPECT_EQ(scene3_steps(*at[0]), 8u);
  EXPECT_EQ(scene3_steps(*at[1]), 1u);
  EXPECT_EQ(moving_steps(*at[0]), 8u);
  EXPECT_EQ(placing_steps(*at[0]), 1u) << "nothing goes anywhere: only numbers change";
  // A single view in the middle needs its own evaluation. Neither quarter sees the pulse.
  ir::Diagnostics diagnostics;
  const auto scene = OpenedScene::open(made->file, diagnostics);
  ASSERT_TRUE(scene) << messages(diagnostics);
  Worker worker(scene);
  const auto middle = worker.describe(0, {2}, diagnostics, false, false, {}, Worker::Shade::AtMiddle);
  const auto two = worker.describe(0, {2}, diagnostics);
  ASSERT_TRUE(middle && two) << messages(diagnostics);
  EXPECT_NE(middle->digest, two->digest);
  for (auto calls : {material_calls, space_calls}) {
    const auto centre = calls(*middle->scene3).at(0);
    EXPECT_EQ(centre->moments(), 1u);
    EXPECT_EQ(number(centre->values.at(0)), .25f);
    EXPECT_EQ(number(calls(*two->scene3).at(0)->values.at(0)), 0.f);
    const auto first = calls(*at[0]->scene3), next = calls(*at[1]->scene3);
    ASSERT_EQ(first.size(), 1u);
    ASSERT_EQ(next.size(), 1u);
    EXPECT_NE(first[0]->hash, next[0]->hash);
    ASSERT_EQ(first[0]->moments(), 8u);
    ASSERT_EQ(next[0]->moments(), 1u);
    for (std::size_t k = 0; k < 8; ++k) {
      EXPECT_FLOAT_EQ(number(first[0]->values_at(k).at(0)), std::max(0.f, .25f - std::abs((float(k) + .5f) / 8 - .5f)));
      EXPECT_EQ(number(next[0]->values_at(k).at(0)), 0.f);
    }
  }
}

TEST(SceneShaders, ASurfaceIsDrawnWithTheCallOfItsMaterial) {
  Package s;
  Spans span{s, {}};
  const auto a = s.mesh(0), b = s.mesh(0), plain = s.mesh(0);
  s.base(b, P::BaseColor, constant({1, 0, 0}));
  const auto stone = s.shader(At::SurfaceMaterial, "Blur", "stone");
  const auto radius = s.shader_value(stone, "radius", {1});
  s.tween(radius, P::ShaderElement, span(10, 10), constant({1, 0, 0, 0}), constant({3, 0, 0, 0}));
  for (const auto n : {a, b}) s.pkg->composition->nodes[n]->kind.AsSurface()->shader = stone;
  s.tween(plain, P::Translation, span(30, 5), constant({0, 0, 0}), constant({1, 0, 0}));
  s.camera();
  span.finish(40);
  const auto made = eval::test::build(s, [&](ir::PackageBuild& pb) { eval::test::add_shaders(pb, types()); });
  ASSERT_TRUE(made);
  expect_same("a surface's shader", *made);
  const auto at = frames(*made, 40, 2);
  ASSERT_EQ(at.size(), 40u);
  const auto calls = [&](std::size_t f) { return material_calls(*at[f]->scene3); };
  for (const std::size_t f : {0, 15, 25, 39}) {
    ASSERT_EQ(calls(f).size(), 1u) << f;  // one for both that wear it
    EXPECT_EQ(calls(f)[0]->point, At::SurfaceMaterial);
    std::size_t wear = 0, all = 0;
    at[f]->scene3->each_draw([&](std::uint32_t, const Draw3& d) { wear += bool(d.shader), ++all; });
    EXPECT_EQ(wear * 3, all * 2) << f;
  }
  EXPECT_EQ(number(calls(0)[0]->values.at(0)), 1.0f);
  EXPECT_EQ(number(calls(25)[0]->values.at(0)), 3.0f);
  EXPECT_EQ(at[5]->digest, at[9]->digest);
  EXPECT_NE(at[15]->digest, at[16]->digest);
  EXPECT_EQ(at[21]->digest, at[29]->digest);
  EXPECT_EQ(at[21]->scene3->hash, at[29]->scene3->hash);
  EXPECT_NE(at[15]->scene3->hash, at[16]->scene3->hash);
  EXPECT_EQ(calls(0)[0]->seed, calls(39)[0]->seed);
}

TEST(SceneShaders, AThingInSpaceIsDrawnWithItsCallWhereItStands) {
  Package s;
  Spans span{s, {}};
  const auto of = s.shader(At::AlongRay, "Blur", "gas");
  const auto radius = s.shader_value(of, "radius", {1});
  s.tween(radius, P::ShaderElement, span(10, 10), constant({1, 0, 0, 0}), constant({3, 0, 0, 0}));
  const auto gas = s.density(S::DensityKind::Shader, true);
  S::DensityT& d = *s.pkg->composition->nodes[gas]->kind.AsDensity();
  d.shader = of, d.detail = .25, d.low = std::make_unique<S::Vec3>(-1, -2, -3), d.high = std::make_unique<S::Vec3>(1, 2, 3);
  s.tween(gas, P::Translation, span(25, 5), constant({0, 0, 0}), constant({1, 0, 0}));
  s.base(gas, P::Opacity, constant({0.5}));
  s.camera();
  span.finish(40);
  const auto made = eval::test::build(s, [&](ir::PackageBuild& pb) { eval::test::add_shaders(pb, types()); });
  ASSERT_TRUE(made);
  expect_same("a shader in space", *made);
  const auto at = frames(*made);
  ASSERT_EQ(at.size(), 40u);
  const auto thing = [&](std::size_t f) -> const Density& { return at[f]->scene3->densities.at(0); };
  for (const std::size_t f : {0, 15, 39}) {
    ASSERT_EQ(space_calls(*at[f]->scene3).size(), 1u) << f;
    EXPECT_EQ(thing(f).kind, Density::Kind::Shader);
    EXPECT_EQ(thing(f).shape[0], 4.0f);  // pixels to a line of sight
    EXPECT_EQ(thing(f).amount, 0.5f);
    EXPECT_TRUE(thing(f).boxed);
    EXPECT_EQ(thing(f).high, (std::array<float, 3>{1, 2, 3}));
  }
  EXPECT_EQ(number(thing(0).shader->values.at(0)), 1.0f);
  EXPECT_EQ(number(thing(25).shader->values.at(0)), 3.0f);
  EXPECT_EQ(at[5]->digest, at[9]->digest);
  EXPECT_NE(at[15]->digest, at[16]->digest);  // its fields
  EXPECT_NE(at[27]->digest, at[28]->digest);  // its place
  EXPECT_EQ(at[31]->digest, at[39]->digest);
}

TEST(SceneShaders, ASurfaceInALayerHasItsMaterialAtTheLayersTime) {
  // One material on a surface of the scene and on one in a layer that is late by fifteen frames, and outside both its value
  // and the numbers on a grid that it reads.
  Package s;
  Spans span{s, {}};
  const auto layer = s.group();
  const E late = s.b.time() - 0.25;
  s.pkg->composition->nodes[layer]->own_time = std::make_unique<S::ExprRefT>();
  s.pkg->composition->nodes[layer]->own_time->outputs = {late.id};
  const auto here = s.mesh(0), there = s.mesh(layer);
  const auto stone = s.shader(At::SurfaceMaterial, "Stone", "stone");
  s.tween(s.shader_value(stone, "radius", {1}), P::ShaderElement, span(10, 10), constant({1, 0, 0, 0}), constant({3, 0, 0, 0}));
  const auto grid = s.grid({eval::test::axis(2)}, eval::kFlicksPerSecond / 6);
  s.grid_column(grid, "v", 1);
  s.grid_samples(grid, 3, {eval::test::column_data(std::vector<float>{1, 2, 3, 4, 5, 8})});
  s.base(grid, P::SampleTime, expr({s.b.time().id}));
  s.shader_grid(stone, "v", grid, 0);
  for (const auto n : {here, there}) s.pkg->composition->nodes[n]->kind.AsSurface()->shader = stone;
  s.camera();
  span.finish(40);
  const auto made = eval::test::build(s, [&](ir::PackageBuild& pb) {
    eval::test::add_shaders(pb, {{"Stone", {shader_field("radius", T::Float), shader_field("v", T::Field1)}}}, "module shader;", "1");
  });
  ASSERT_TRUE(made);
  expect_same("a material in a layer", *made);
  const auto at = frames(*made, 40, 2);
  ASSERT_EQ(at.size(), 40u);
  const auto call = [&](std::size_t f, std::uint32_t of) {
    std::shared_ptr<const ShaderCall> out;
    at[f]->scene3->each_draw([&](std::uint32_t k, const Draw3& d) { out = k == of ? d.shader : out; });
    return out;
  };
  const auto radius = [&](std::size_t f, std::uint32_t of) { return number(call(f, of)->values.at(0)); };
  const std::uint32_t first = radius(17, 0) > radius(17, 1) ? 0 : 1;  // the scene's own, which is ahead
  for (std::size_t f = 15; f < 40; ++f) EXPECT_EQ(call(f, 1 - first)->hash, call(f - 15, first)->hash) << f;
  EXPECT_NE(radius(12, first), radius(16, first));
  EXPECT_NE(call(2, first)->hash, call(7, first)->hash) << "the grid's samples, before the value changes";
}

TEST(SceneShaders, ADelayedSurfaceAndItsTextureShareTheOpeningButOnlyThePaintAges) {
  Package s(10, 1);
  Spans span{s, {}};
  const auto surface = s.mesh(0);
  const auto t = s.b.time();
  auto& nodes = s.pkg->composition->nodes;
  nodes[surface]->own_time = std::make_unique<S::ExprRefT>();
  nodes[surface]->own_time->outputs = {(t - .2).id};

  // As on the SDK wire, the hold is grouped at the root, not under the surface whose time both shaders take.
  const auto numbers = s.group();
  nodes[numbers]->at_opening = true;
  const auto opening = tracker(s, numbers);
  const auto zero = s.b.constant(0.).id;
  s.base(opening, P::Value, expr({t.id, zero}));
  const auto held = read(s, opening, C::Property, 0, P::Value);
  const auto past = s.shader(At::DataTexel, "Past", "past");
  const auto paint = s.shader(At::SurfaceMaterial, "Paint", "paint");
  for (const auto shader : {past, paint}) {
    const auto clock = s.shader_value(shader, "clock", {0, 0, 0});
    nodes[clock]->properties.clear();
    s.base(clock, P::ShaderElement, expr({held.id, t.id, (t - held).id, zero}));
  }
  s.shader_texture(paint, "past", {}, past);
  nodes[surface]->kind.AsSurface()->shader = paint;
  s.camera();
  span.finish(12);
  const auto made = eval::test::build(s, [&](ir::PackageBuild& pb) {
    const auto clock = shader_field("clock", T::Float, 3);
    eval::test::add_shaders(pb, {{"Past", {clock}}, {"Paint", {clock, shader_field("past", T::Texture)}}});
  });
  ASSERT_TRUE(made);
  const auto at = frames(*made, 11, 4);
  ASSERT_EQ(at.size(), 11u);
  ASSERT_TRUE(at[10] && at[10]->scene3);
  const auto calls = material_calls(*at[10]->scene3);
  ASSERT_EQ(calls.size(), 1u);
  const auto& call = *calls[0];
  ASSERT_EQ(call.moments(), 4u);
  for (std::size_t k = 0; k < 4; ++k) {
    const auto& v = call.values_at(k);
    const auto age = (float(k) + .5f) / 40;
    EXPECT_FLOAT_EQ(number(v.at(0)), .8f);
    EXPECT_FLOAT_EQ(number(v.at(1)), .8f + age);
    EXPECT_FLOAT_EQ(number(v.at(2)), age);
  }
  const auto& texture = call.textures.at(0).made;
  ASSERT_TRUE(texture);
  EXPECT_EQ(texture->moments(), 1u);
  EXPECT_FLOAT_EQ(number(texture->values.at(0)), .8f);
  EXPECT_FLOAT_EQ(number(texture->values.at(1)), .8f);
  EXPECT_FLOAT_EQ(number(texture->values.at(2)), 0.f);
}

TEST(SceneShaders, AClipIsMetWhereALayerOfItsOwnTimeShowsIt) {
  // Ten frames of three thousand, in a layer that comes 1500 frames late, runs at a third of the pace, or goes round.
  for (const int how : {0, 1, 2}) {
    Package s;
    Spans span{s, {}};
    const auto tint = s.shader(At::FrameEffect, "Tint", "tint");
    s.shader_value(tint, "on", {1});
    s.shader_value(tint, "turn", {1, 2}, 0), s.shader_value(tint, "turn", {3, 4}, 1);
    s.shader_texture(tint, "photo", eval::test::image_data(1, 1, {1, 2, 3, 255})), s.shader_texture(tint, "paper", eval::test::image_data(1, 1, {1, 2, 3, 255}));
    const auto amount = s.shader_value(tint, "amount", {0});
    s.tween(amount, P::ShaderElement, span(517, 10), constant({0, 0, 0, 0}), constant({1, 0, 0, 0}));
    s.pkg->composition->effects = {tint};
    span.finish(3000);
    const E t = s.b.time();
    const double length = 700.0 / 60;
    auto own = std::make_unique<S::ExprRefT>();
    own->outputs = {(how == 0 ? t - 1500.0 / 60 : how == 1 ? t / 3.0 : t - floor(t / length) * length).id};
    s.pkg->composition->nodes[tint]->own_time = std::move(own);
    const auto b = eval::test::build(s, [&](ir::PackageBuild& pb) { eval::test::add_shaders(pb, types(), "module shader;", "1"); });
    ASSERT_TRUE(b) << how;
    ir::Diagnostics d;
    const auto container = ir::parse_container(b->file, ir::Verify::Full, d);
    const auto scene = eval::SceneEvaluator::create(*container, d);
    ASSERT_TRUE(scene) << messages(d);
    const auto calls = shader_calls(*scene, d);
    ASSERT_TRUE(calls) << messages(d);
    std::set<float> between;
    for (const auto& [c, from, rows] : *calls)
      if (const float x = number(c->values.at(4)); 0.05f < x && x < 0.95f) between.insert(x);
    EXPECT_GE(between.size(), 5u) << how;
  }
}

TEST(SceneShaders, WhatRowsGiveACopysShaderIsAmongItsCalls) {
  // An array of three numbers in one value: the row's number by the time, the time and the row's number. The copy is a second ahead
  // of its Copies, and so is what its shader is given.
  eval::test::Rows s;
  s.camera();
  const auto rows = s.table(3);
  s.constants(rows, "at", eval::test::Kind::Place, 3, {0, 0, 0, 1, 0, 0, 2, 0, 0});
  s.constants(rows, "gain", eval::test::Kind::Number, 1, {1, 2, 3});
  S::CopiesT c;
  c.table = rows, c.place = 0;
  S::NodeKindUnion u;
  u.Set(std::move(c));
  const auto copy = s.mesh(s.add(std::move(u), 0, "Copies")), stone = s.shader(At::SurfaceMaterial, "Stone", "stone");
  s.pkg->composition->nodes[copy]->kind.AsSurface()->shader = stone;
  s.shader_value(stone, "before", {5});
  const auto v = s.shader_value(stone, "amounts", {0, 0, 0});
  s.shader_value(stone, "after", {7});
  s.pkg->composition->nodes[v]->properties.clear();
  const E gain = s.b.column(s.reads(rows, 1, 0)), t = s.b.time();
  s.base(v, P::ShaderElement, expr({(gain * t).id, t.id, gain.id, s.b.constant(0).id}));
  auto own = std::make_unique<S::ExprRefT>();
  own->outputs = {(t + 1.0).id};
  s.pkg->composition->nodes[copy]->own_time = std::move(own);
  Spans{s, {}}.finish(30);
  const auto b = eval::test::build(s, [&](ir::PackageBuild& pb) { eval::test::add_shaders(pb, {{"Stone", {shader_field("before", T::Float), shader_field("amounts", T::Float, 1, 3), shader_field("after", T::Float)}}}); });
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto container = ir::parse_container(b->file, ir::Verify::Full, d);
  const auto scene = eval::SceneEvaluator::create(*container, d);
  ASSERT_TRUE(scene) << messages(d);
  const auto calls = shader_calls(*scene, d);
  ASSERT_TRUE(calls && !calls->empty()) << messages(d);
  std::set<float> gains;
  for (const auto& met : *calls) {
    const auto& c = met.call;
    ASSERT_EQ(c->values.size(), 5u);
    EXPECT_EQ(number(c->values[0]), 5);
    EXPECT_EQ(number(c->values[4]), 7);
    EXPECT_GE(number(c->values[2]), 1) << "at the time of the copy";
    EXPECT_FLOAT_EQ(number(c->values[1]), number(c->values[2]) * number(c->values[3]));
    gains.insert(number(c->values[3]));
  }
  EXPECT_EQ(gains, (std::set<float>{1, 2, 3}));
}

TEST(SceneShaders, WhatAShaderIsGivenAsItsNumbersMoveIsAmongItsCalls) {
  // A film of three thousand frames, in which a value goes from 0 to 1 over thirty of them and another over six; a third
  // follows the first through a formula, and an effect is there for a second. Hills stand by, which nothing here follows.
  Package s;
  Spans span{s, {}};
  const auto hills = s.group();
  s.tween(hills, P::Translation, span(0, 3000), constant({0, 0, 0}), constant({3, 0, 0}));
  for (int k = 0; k < 40; ++k) styled(s, s.path(hills, unit_square()), 0);
  const auto tint = s.shader(At::FrameEffect, "Tint", "tint"), paper = s.shader(At::DataTexel, "Paper", "paper"), blur = s.shader(At::FrameFilter, "Blur", "blur");
  s.shader_value(paper, "cells", {4});
  s.shader_value(tint, "on", {1});
  s.shader_value(tint, "turn", {1, 2}, 0), s.shader_value(tint, "turn", {3, 4}, 1);
  s.shader_texture(tint, "photo", eval::test::image_data(1, 1, {1, 2, 3, 255})), s.shader_texture(tint, "paper", {}, paper);
  const auto amount = s.shader_value(tint, "amount", {0}), melt = s.shader_value(tint, "melt", {0}), radius = s.shader_value(blur, "radius", {0});
  s.tween(amount, P::ShaderElement, span(1717, 30), constant({0, 0, 0, 0}), constant({1, 0, 0, 0}));
  s.tween(radius, P::ShaderElement, span(2111, 6), constant({0, 0, 0, 0}), constant({8, 0, 0, 0}));
  s.tween(radius, P::ShaderElement, span(2140, 1), constant({0, 0, 0, 0}), constant({0, 0, 0, 0}));
  s.pkg->composition->nodes[melt]->properties.clear();
  const E none = s.b.constant(0.0);
  s.base(melt, P::ShaderElement, expr({(1.0 - read(s, amount, C::Property, 0, P::ShaderElement) * 2.0).id, none.id, none.id, none.id}));
  s.base(blur, P::ShaderReach, constant({1}));
  s.base(blur, P::Visible, expr({select(lt(s.b.constant(0.0), read(s, radius, C::Property, 0, P::ShaderElement)), s.b.constant(1.0), s.b.constant(0.0)).id}));
  s.pkg->composition->effects = {tint, blur};
  span.finish(3000);
  auto kinds = types();
  kinds["Tint"].push_back(shader_field("melt", T::Float));
  const auto b = eval::test::build(s, [&](ir::PackageBuild& pb) { eval::test::add_shaders(pb, kinds, "module shader;", "1"); });
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto container = ir::parse_container(b->file, ir::Verify::Full, d);
  const auto scene = eval::SceneEvaluator::create(*container, d);
  ASSERT_TRUE(scene) << messages(d);
  const auto calls = shader_calls(*scene, d);
  ASSERT_TRUE(calls) << messages(d);
  std::vector<float> amounts, melts, radii;
  for (const auto& [c, from, rows] : *calls) {
    if (c->point == At::FrameFilter) radii.push_back(number(c->values.at(0)));
    if (c->point == At::FrameEffect) amounts.push_back(number(c->values.at(4))), melts.push_back(number(c->values.at(6)));
  }
  EXPECT_LE(calls->size(), 2 * kMostMoments + 1);
  const auto between = [](const std::vector<float>& v, float low, float high) { return std::ranges::any_of(v, [&](float x) { return low < x && x < high; }); };
  for (const auto& [low, high] : {std::pair(0.1f, 0.4f), {0.4f, 0.6f}, {0.6f, 0.9f}}) EXPECT_TRUE(between(amounts, low, high)) << low;
  EXPECT_TRUE(between(melts, -0.3f, 0.3f));
  EXPECT_TRUE(between(radii, 2, 6));
  EXPECT_TRUE(between(radii, 7.9f, 8.1f));
  // The first few say it already.
  EXPECT_TRUE(between({amounts.begin(), amounts.begin() + 4}, 0.2f, 0.8f));
  // And each is what its frame calls.
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  std::set<ir::Hash> drawn;
  for (std::int64_t k = 0; k < 3000; ++k)
    if (k == 0 || (k >= 1716 && k < 1748) || (k >= 2110 && k < 2142))
      for (const auto& c : w.describe(k, {1}, d)->effects) drawn.insert(c->hash);
  for (const auto& [c, from, rows] : *calls)
    if (c->point != At::DataTexel) EXPECT_TRUE(drawn.contains(c->hash)) << number(c->values.back());
}

TEST(SceneShaders, AFrameOfSeveralStepsCallsThemAsItOpens) {
  Film f = film();
  const auto b = built(f);
  ASSERT_TRUE(b);
  const auto one = frames(*b), eight = frames(*b, 40, 8);
  for (std::size_t k = 0; k < 40; ++k) {
    ASSERT_EQ(eight[k]->effects.size(), one[k]->effects.size()) << k;
    for (std::size_t e = 0; e < one[k]->effects.size(); ++e) EXPECT_EQ(eight[k]->effects[e]->hash, one[k]->effects[e]->hash) << k;
  }
}

TEST(SceneShaders, FramesDifferWhereWhatTheyCallDoes) {
  Film f = film();
  const auto b = built(f);
  ASSERT_TRUE(b);
  const auto at = frames(*b);
  ASSERT_EQ(at.size(), 40u);
  std::set<ir::Hash> papers;
  for (const auto& d : at) papers.insert(d->effects.at(0)->textures[0].made->hash);
  EXPECT_EQ(papers.size(), 3u);  // 4, 5 and 6 cells: a tween of a whole number makes no other picture between
  EXPECT_EQ(at[5]->digest, at[6]->digest);
  EXPECT_NE(at[15]->digest, at[14]->digest);
  EXPECT_EQ(at[21]->digest, at[23]->digest);
  EXPECT_NE(at[26]->digest, at[23]->digest);
  EXPECT_EQ(at[31]->digest, at[39]->digest);
  // An animated value moves no seed.
  EXPECT_EQ(at[0]->effects[0]->seed, at[39]->effects[0]->seed);
  // Its values are those of the frame's instant, whatever the shutter.
  const auto shut = frames(*b, 40, 4);
  for (std::size_t k = 0; k < at.size(); ++k) EXPECT_EQ(shut[k]->effects[0]->hash, at[k]->effects[0]->hash) << k;
}

TEST(SceneShaders, TheKeyTakesTheSourceTheModuleAndTheCompilerAndTheSeedTheTypesNameAlone) {
  Film a = film(), b = film("tint, edited"), c = film(), d = film();
  const auto pa = built(a), pb = built(b), pc = built(c, "module shader; // a point more"), pd = built(d, "module shader;", "2");
  ASSERT_TRUE(pa && pb && pc && pd);
  const auto call = [](const eval::test::Built& p) { return *frames(p, 1).at(0)->effects.at(0); };
  const ShaderCall x = call(*pa), edited = call(*pb), module_ = call(*pc), compiler = call(*pd);
  EXPECT_NE(x.hash, edited.hash);
  EXPECT_EQ(x.seed, edited.seed);  // an edit keeps the pattern
  EXPECT_NE(shader_seed("Blur"), shader_seed("Blurs"));
  EXPECT_NE(x.hash, module_.hash);
  EXPECT_EQ(x.seed, module_.seed);
  EXPECT_NE(x.hash, compiler.hash);
  EXPECT_EQ(x.seed, compiler.seed);
}

TEST(SceneShaders, AValueThatIsNoNumberRefusesItsFrame) {
  Film f = film();
  const E t = f.s.b.time();
  const auto spare = f.s.shader_value(f.blur, "spare", {0});
  f.s.pkg->composition->nodes[spare]->properties.clear();
  f.s.base(spare, P::ShaderElement, expr({(1.0 / (t - t)).id, t.id, t.id, t.id}));
  auto with = types();
  with["Blur"].push_back(shader_field("spare", T::Float));
  const auto b = eval::test::build(f.s, [&](ir::PackageBuild& pb) { eval::test::add_shaders(pb, with); });
  ASSERT_TRUE(b);
  ir::Diagnostics d;
  const auto o = OpenedScene::open(b->file, d);
  ASSERT_TRUE(o) << messages(d);
  Worker w(o);
  EXPECT_TRUE(w.describe(0, {1}, d)) << messages(d);  // the blur is not called there
  EXPECT_FALSE(w.describe(30, {1}, d));
  EXPECT_NE(messages(d).find("a shader's value or reach is no number"), std::string::npos) << messages(d);
}

/// Every part of a call is in its hash, but what says where its code is.
TEST(SceneShaders, EachPartOfACallIsInItsHash) {
  ShaderCall made;
  made.point = At::DataTexel, made.width = 8, made.height = 8;
  seal(made);
  ShaderCall c;
  c.program.bytes[0] = 1;
  c.point = At::FrameFilter;
  c.values = {1, 2};
  c.textures = {{Hash{}, std::make_shared<const ShaderCall>(made)}};
  c.samplers = {{}};
  c.reach = 2;
  const Hash is = shader_call_hash(c);
  const std::pair<const char*, void (*)(ShaderCall&)> edits[] = {
      {"point", [](ShaderCall& x) { x.point = At::FrameEffect; }},
      {"program", [](ShaderCall& x) { x.program.bytes[0] = 2; }},
      {"a value", [](ShaderCall& x) { x.values[1] = 3; }},
      {"the count of values", [](ShaderCall& x) { x.values.push_back(0); }},
      {"a texture", [](ShaderCall& x) { x.textures[0] = {x.textures[0].made->hash, nullptr}; }},
      {"a sampler", [](ShaderCall& x) { x.samplers[0].smooth = false; }},
      {"a wrap", [](ShaderCall& x) { x.samplers[0].v = S::TextureWrap::Mirror; }},
      {"the reach", [](ShaderCall& x) { x.reach = 3; }},
      {"its unit", [](ShaderCall& x) { x.reach_unit = S::ReachUnit::Pixel; }},
  };
  std::set<Hash> all{is};
  for (const auto& [name, edit] : edits) {
    ShaderCall x = c;
    edit(x);
    EXPECT_TRUE(all.insert(shader_call_hash(x)).second) << name;
  }
  for (const auto edit : {+[](ShaderCall& x) { x.format = S::TexelFormat::Half4; }, +[](ShaderCall& x) { x.width = 9; }, +[](ShaderCall& x) { x.height = 9; }}) {
    ShaderCall x = made;
    edit(x);
    EXPECT_NE(shader_call_hash(x), made.hash);
  }
  c.shader = 7, c.seed = 9;
  EXPECT_EQ(shader_call_hash(c), is);
}

}  // namespace
}  // namespace palladion::scene::test
