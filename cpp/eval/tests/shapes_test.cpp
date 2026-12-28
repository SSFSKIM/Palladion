// A mesh whose points are given over time (package.fbs SampledMesh): where it stands along its samples, the box round it
// there, and what is refused by name.
#include <gtest/gtest.h>

#include <functional>

#include "../src/scene_impl.h"
#include "palladion/eval/on_screen.h"
#include "shape_build.h"

namespace palladion::eval::test {
namespace {

using P = S::PropertyId;

TEST(Shapes, StandWhereTheirSampleTimeSays) {
  struct Case {
    std::function<E(Builder&)> seconds;
    std::int64_t frame;
    double along;
  };
  const Case cases[] = {
      {[](Builder& b) { return b.time(); }, 90, 1.5},
      {[](Builder& b) { return b.time(); }, 60, 1},           // at a sample, and nowhere near it
      {[](Builder& b) { return .5 * b.time(); }, 90, .75},     // slowly
      {[](Builder& b) { return b.constant(1.25); }, 200, 1.25},  // held
      {[](Builder& b) { return 3.0 - b.time(); }, 90, 1.5},    // back
      {[](Builder& b) { return b.time() - 2.0; }, 90, 0},      // before the first
      {[](Builder& b) { return 2.0 * b.time(); }, 200, 3},     // after the last
  };
  for (const Case& c : cases) {
    Sheet s;
    s.shape().between = S::ShapeBetween::Mixed;
    s.along(expr({c.seconds(s.b).id}));
    const auto built = build(s);
    ASSERT_TRUE(built && built->container);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const auto scene = e->evaluate(c.frame * s.frame);
    const EvaluatedNode& n = scene.nodes[s.mesh];
    ASSERT_EQ(n.geometry.kind, NodeGeometry::Kind::Shape);
    EXPECT_NEAR(n.geometry.along, c.along, 1e-9);
    if (c.along == std::floor(c.along)) EXPECT_EQ(n.geometry.along, c.along);
    EXPECT_NEAR(n.local_bounds.min[0], c.along, 1e-9);
    EXPECT_NEAR(n.local_bounds.max[0], c.along + 1, 1e-9);
    EXPECT_NEAR(n.local_bounds.max[2], 2 * c.along, 1e-9);
  }
}

// A point that is carried goes along a curve, which may leave the boxes of both samples by what its speeds say.
TEST(Shapes, ABoxHoldsThePointsBetweenTwoSamples) {
  Sheet s;  // a corner at x = 1 and 2, that comes with a speed of 3 and leaves with one of -5
  s.shape().samples[0]->fastest = std::make_unique<S::Vec3>(3, 0, 0), s.shape().samples[1]->fastest = std::make_unique<S::Vec3>(5, 0, 0);
  s.along(expr({s.b.time().id}));
  const auto built = build(s);
  ASSERT_TRUE(built && built->container);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const double w : {0., .1, .3, .5, .7, .95, 1.}) {
    const Bounds box = e->evaluate(std::int64_t(std::llround(w * 60)) * s.frame).nodes[s.mesh].local_bounds;
    const double by = w * w * (3 - 2 * w), more = w * (1 - w) * (3 * (1 - w) + 5 * w);
    EXPECT_GE(box.max[0], 1 + by + more - 1e-9) << w;
    EXPECT_LE(box.min[0], by - more + 1e-9) << w;
    EXPECT_LE(box.max[0], 2 + by + more + 1e-9) << w;
    EXPECT_NEAR(box.max[2], 2 * by, 1e-9) << w;
  }
}

// Water parts and joins: no point of one moment is one of the next. The box holds either of the two that it stands between, as far as its points go from there.
TEST(Shapes, WhereEachSampleHasItsOwnFacesTheBoxHoldsBothMoments) {
  Sheet s;
  s.faces_of_their_own();
  s.along(expr({s.b.time().id}));
  const auto built = build(s);
  ASSERT_TRUE(built && built->container);
  const auto e = evaluator(*built);
  ASSERT_TRUE(e);
  for (const double at : {0., 1., 1.25, 1.75, 3.5}) {
    const EvaluatedNode n = e->evaluate(std::int64_t(std::llround(at * 60)) * s.frame).nodes[s.mesh];
    const double along = std::min(at, 3.), k = std::floor(along), w = along - k, next = w > 0 ? k + 1 : k;
    EXPECT_EQ(n.geometry.along, along);
    EXPECT_NEAR(n.local_bounds.min[0], std::min(k - w, next - (1 - w) * (next > k)), 1e-9) << at;
    EXPECT_NEAR(n.local_bounds.max[0], std::max(k + 1 + w, next + 1 + (1 - w) * (next > k)), 1e-9) << at;
    EXPECT_NEAR(n.local_bounds.max[1], 1 + 4 * (w > 0 ? std::max(w, 1 - w) : 0), 1e-9) << at;
  }
}

TEST(Shapes, WhatIsWrongIsRefusedByName) {
  struct Case {
    const char* what;
    std::function<void(Sheet&)> change;
    const char* code = "SURFACE_MESH_INVALID";
    ShapeOf of = {};
  };
  const auto map = [](Sheet& s, S::SurfaceMapKind kind) {
    auto m = std::make_unique<S::SurfaceMapT>();
    m->kind = kind;
    m->paint = std::make_unique<S::PaintUseT>();
    m->paint->node = s.image_paint(image_data(1, 1, {9, 9, 9, 255}));
    s.surface().maps.push_back(std::move(m));
  };
  const std::vector<Case> cases{
      {"has no points or no faces", [](Sheet& s) { s.shape().mesh = nullptr; }},
      {"sample 0 has faces of its own beside those of all", [](Sheet& s) { auto all = std::move(s.shape().mesh); s.faces_of_their_own(), s.shape().mesh = std::move(all); }},
      {"sample 1 has no points or no faces", [](Sheet& s) { s.faces_of_their_own(), s.shape().samples[1]->triangles = 0; }},
      {"sample 2 has faces that are not in the package's blob table", [](Sheet& s) { s.faces_of_their_own(), s.shape().samples[2]->mesh = 99; }},
      {"sample 3 has faces in a blob of another role", [](Sheet& s) { s.faces_of_their_own(), s.shape().samples[3]->mesh = 0; }},
      {"has no coordinates for the images on it", [&](Sheet& s) { s.faces_of_their_own(), map(s, S::SurfaceMapKind::Color); }, "SURFACE_MAP_INVALID"},
      {"has no sample", [](Sheet& s) { s.shape().samples.clear(); }},
      {"has samples 0 flicks apart", [](Sheet& s) { s.shape().sample_step = 0; }},
      {"has no such area of u and v", [](Sheet& s) { s.shape().uv_area = -1; }},
      {"does not say where along its samples", [](Sheet& s) { s.pkg->composition->nodes[s.mesh]->properties.clear(); }},
      {"has two values of one name", [](Sheet& s) { s.shape().values = {"a", "a"}; }},
      {"more than 4 values", [](Sheet& s) { s.shape().values = {"a", "b", "c", "d", "e"}; }},
      {"sample 2 is not in the package's blob table", [](Sheet& s) { s.shape().samples[2]->points = 9; }},
      {"sample 1 is a blob of another role", [](Sheet& s) { s.pkg->blobs[1]->role = "video"; }},
      {"sample 2 goes at a speed that is none", [](Sheet& s) { s.shape().samples[2]->fastest = std::make_unique<S::Vec3>(0, -1, 0); }},
      {"sample 3 has no box round it", [](Sheet& s) { s.shape().samples[3]->low = std::make_unique<S::Vec3>(9, 0, 0); }},
      {"names none of its mesh's values", [](Sheet& s) { s.by_value(), s.surface().color_by->of = 1; }, "SURFACE_COLOR_INVALID"},
      {"leaves its range to the build", [](Sheet& s) { s.by_value(), s.surface().color_by->automatic = true; }, "SURFACE_COLOR_INVALID"},
      {"has an image of its coat's or its grain's directions on it", [&](Sheet& s) { map(s, S::SurfaceMapKind::CoatNormal); }, "NOT_DRAWN_YET"},
      {"has no coordinates for the images on it", [&](Sheet& s) { map(s, S::SurfaceMapKind::Color); }, "SURFACE_MAP_INVALID"},
      {"has a triangle with a vertex that there is not", [](Sheet&) {}, "PACKAGE_INVALID", {.indices = {0, 1, 4}}},
      {"has no points or no whole triangles", [](Sheet&) {}, "PACKAGE_INVALID", {.indices = {0, 1}}},
      {"has a vertex of a point that there is not", [](Sheet&) {}, "PACKAGE_INVALID", {.vertices = {0, 1, 2, 4}}},
      {"says of its vertices what no vertices have", [](Sheet&) {}, "PACKAGE_INVALID", {.shares = {0, 1}}},
      {"has numbers for other points", [](Sheet&) {}, "PACKAGE_INVALID", {.numbers = {0, 1, 2}}},
      {"has coordinates or colours for other vertices", [](Sheet&) {}, "PACKAGE_INVALID", {.uvs = {0, 1}}},
  };
  for (const Case& c : cases) {
    Sheet s(4, c.of);
    s.along(constant({0}));
    c.change(s);
    ir::Diagnostics d;
    const auto built = ir::build_package(s.wire(), d);  // what the mesh lacks may show when the package opens
    const auto open = built ? ir::parse_container(built->file, ir::Verify::Full, d) : std::nullopt;
    EXPECT_FALSE(open && SceneEvaluator::create(*open, d)) << c.what;
    EXPECT_NE(messages(d).find(c.what), std::string::npos) << c.what << ": " << messages(d);
    EXPECT_NE(messages(d).find(c.code), std::string::npos) << c.what << ": " << messages(d);
  }
}

TEST(Shapes, AClearOneSaysAfterWhatLengthLightHasItsColour) {
  for (const bool own : {false, true})
    for (const double depth : {0., .06}) {
      Sheet s(4);
      s.along(constant({0}));
      if (own) s.faces_of_their_own();
      s.surface().clear = std::make_unique<S::ClearBodyT>();
      s.surface().clear->ior = 1.333, s.surface().clear->depth = depth;
      ir::Diagnostics d;
      const auto built = ir::build_package(s.wire(), d);
      const auto open = built ? ir::parse_container(built->file, ir::Verify::Full, d) : std::nullopt;
      EXPECT_EQ(open && SceneEvaluator::create(*open, d), depth > 0) << messages(d);
      if (depth == 0) EXPECT_NE(messages(d).find("over time and without a depth"), std::string::npos) << messages(d);
    }
}
TEST(Shapes, AMeshThatKeepsItsShapeHasNoSampleTime) {
  Package s;
  s.camera();
  s.base(s.Package::mesh(0), P::SampleTime, constant({0}));
  s.t().root = s.frames(2);
  ir::Diagnostics d;
  EXPECT_FALSE(ir::build_package(s.wire(), d));
  EXPECT_NE(messages(d).find("whose points are given over time"), std::string::npos) << messages(d);
}

// Where its points go from where its source puts them (Surface.bend): the box goes along, and a formula's kernel says both places.
TEST(Bends, ABoxGoesWhereThePointsGo) {
  for (const bool formula : {false, true}) {
    Sheet s;
    std::uint32_t n = s.mesh;
    s.along(expr({s.b.constant(1).id}));
    if (formula) n = s.Package::surface(0, s.b.param(0), s.b.param(1), s.b.constant(0));
    auto& of = *s.pkg->composition->nodes[n]->kind.AsSurface();
    of.bend = std::make_unique<S::ExprRefT>();
    of.bend->outputs = {(2.0 * s.b.param(0) + s.b.time()).id, s.b.param(1).id, (s.b.param(2) - s.b.param(0)).id};
    const auto built = build(s);
    ASSERT_TRUE(built && built->container);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const auto scene = e->evaluate(30 * s.frame);
    const EvaluatedNode& at = scene.nodes[n];
    EXPECT_NEAR(at.local_bounds.min[0], (formula ? 0 : 2) + .5, 1e-9) << formula;
    EXPECT_NEAR(at.local_bounds.max[0], (formula ? 2 : 4) + .5, 1e-9) << formula;
    EXPECT_NEAR(at.local_bounds.min[2], formula ? -1 : -2, 1e-9) << formula;
    EXPECT_EQ(e->surface_inputs(n, scene), std::vector<double>{.5}) << formula;  // the time that its bend reads
    if (!formula) continue;
    const OnScreen screen(*e, [](std::size_t n, const auto& f) { for (std::size_t k = 0; k < n; ++k) f(k); });
    const auto f = screen.frame(30);
    const auto seen = screen.seen(*f, std::array{1.5, .5, -.5});
    ASSERT_TRUE(seen);
    const auto met = screen.solid_at(*f, (*seen)[0], (*seen)[1]);
    ASSERT_TRUE(met);
    EXPECT_EQ(met->node, n);
    EXPECT_NEAR(met->at[0], 1.5, 1e-3);
  }
}

// A mesh's point stays where the bend gives it no finite place, and a formula's shows nothing; the camera is in a closed side of
// something where it is in the bent whole.
TEST(Bends, ABoxHoldsWhatStaysAndTheWholeIsBentToo) {
  for (const bool formula : {false, true}) {
    Sheet s;
    std::uint32_t n = s.mesh;
    s.along(expr({s.b.constant(0).id}));
    if (formula) n = s.Package::surface(0, 2.0 * s.b.param(0) - 1.0, s.b.param(1), s.b.constant(0));
    auto& of = *s.pkg->composition->nodes[n]->kind.AsSurface();
    of.closed = true, of.closed_box = {-1, -1, -1, 1, 1, 1};
    of.bend = std::make_unique<S::ExprRefT>();
    of.bend->outputs = {sqrt(s.b.param(0) - 0.5).id, s.b.param(1).id, (s.b.param(2) + 10.0).id};
    const auto built = build(s);
    ASSERT_TRUE(built && built->container);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const auto scene = e->evaluate(0);
    const EvaluatedNode& at = scene.nodes[n];
    EXPECT_NEAR(at.local_bounds.min[0], 0, 1e-9) << formula;
    EXPECT_NEAR(at.local_bounds.max[0], std::sqrt(.5), 1e-9) << formula;
    EXPECT_NEAR(at.local_bounds.min[2], formula ? 10 : 0, 1e-9) << formula;
    const Bounds whole = impl_of(*e).nodes[n].closed_in(at, 0, {});
    EXPECT_NEAR(whole.max[2], 11, 1e-9) << formula;
    if (formula) EXPECT_NEAR(whole.min[2], 9, 1e-9);
    ir::Diagnostics d;
    EXPECT_FALSE(e->snapshot(0, {}, d));
  }
}

TEST(Bends, WhatIsWrongIsRefusedByName) {
  for (const bool mesh : {false, true}) {
    Sheet s;
    s.along(expr({s.b.constant(0).id}));
    const std::uint32_t n = mesh ? s.Package::mesh(0) : s.Package::surface(0, s.b.param(0), s.b.param(1), s.b.constant(0));
    auto& of = *s.pkg->composition->nodes[n]->kind.AsSurface();
    of.bend = std::make_unique<S::ExprRefT>();
    of.bend->outputs = {s.b.param(0).id, s.b.param(1).id};
    if (mesh) of.bend->outputs.push_back(s.b.param(2).id);
    ir::Diagnostics d;
    EXPECT_FALSE(ir::build_package(s.wire(), d)) << mesh;
    EXPECT_NE(messages(d).find(mesh ? "is a mesh that is bent" : "gives an x, a y and a z"), std::string::npos) << messages(d);
  }
}

}  // namespace
}  // namespace palladion::eval::test
