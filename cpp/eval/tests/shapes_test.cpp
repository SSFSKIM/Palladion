// A mesh whose points are given over time (package.fbs SampledMesh): where it stands along its samples, the box round it
// there, and what is refused by name.
#include <gtest/gtest.h>

#include <functional>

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

}  // namespace
}  // namespace palladion::eval::test
