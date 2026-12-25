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
    s.along(expr({c.seconds(s.b).id}));
    const auto built = build(s);
    ASSERT_TRUE(built && built->container);
    const auto e = evaluator(*built);
    ASSERT_TRUE(e);
    const auto scene = e->evaluate(c.frame);
    const EvaluatedNode& n = scene.nodes[s.mesh];
    ASSERT_EQ(n.geometry.kind, NodeGeometry::Kind::Shape);
    EXPECT_NEAR(n.geometry.along, c.along, 1e-9);
    if (c.along == std::floor(c.along)) EXPECT_EQ(n.geometry.along, c.along);
    EXPECT_NEAR(n.local_bounds.min[0], c.along, 1e-9);
    EXPECT_NEAR(n.local_bounds.max[0], c.along + 1, 1e-9);
    EXPECT_NEAR(n.local_bounds.max[2], 2 * c.along, 1e-9);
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
      {"names no mesh", [](Sheet& s) { s.shape().mesh = nullptr; }},
      {"has no sample", [](Sheet& s) { s.shape().samples.clear(); }},
      {"has samples 0 flicks apart", [](Sheet& s) { s.shape().sample_step = 0; }},
      {"does not say where along its samples", [](Sheet& s) { s.pkg->composition->nodes[s.mesh]->properties.clear(); }},
      {"has two values of one name", [](Sheet& s) { s.shape().values = {"a", "a"}; }},
      {"more than 4 values", [](Sheet& s) { s.shape().values = {"a", "b", "c", "d", "e"}; }},
      {"sample 2 is not in the package's blob table", [](Sheet& s) { s.shape().samples[2]->points = 9; }},
      {"sample 1 is a blob of another role", [](Sheet& s) { s.pkg->blobs[1]->role = "video"; }},
      {"sample 3 has no box round it", [](Sheet& s) { s.shape().samples[3]->low = std::make_unique<S::Vec3>(9, 0, 0); }},
      {"names none of its mesh's values", [](Sheet& s) { s.by_value(), s.surface().color_by->of = 1; }, "SURFACE_COLOR_INVALID"},
      {"leaves its range to the build", [](Sheet& s) { s.by_value(), s.surface().color_by->automatic = true; }, "SURFACE_COLOR_INVALID"},
      {"has a Normal image", [&](Sheet& s) { map(s, S::SurfaceMapKind::Normal); }, "NOT_DRAWN_YET"},
      {"has no coordinates for the images on it", [&](Sheet& s) { map(s, S::SurfaceMapKind::Color); }, "SURFACE_MAP_INVALID"},
      {"has a triangle with a vertex that there is not", [](Sheet&) {}, "SURFACE_MESH_INVALID", {.indices = {0, 1, 4}}},
      {"has no points or no whole triangles", [](Sheet&) {}, "SURFACE_MESH_INVALID", {.indices = {0, 1}}},
      {"has a vertex of a point that there is not", [](Sheet&) {}, "SURFACE_MESH_INVALID", {.vertices = {0, 1, 2, 4}}},
      {"says of its vertices what no vertices have", [](Sheet&) {}, "SURFACE_MESH_INVALID", {.shares = {0, 1}}},
      {"has numbers for other points", [](Sheet&) {}, "SURFACE_MESH_INVALID", {.numbers = {0, 1, 2}}},
      {"has coordinates or colours for other vertices", [](Sheet&) {}, "SURFACE_MESH_INVALID", {.uvs = {0, 1}}},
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
