#include <gtest/gtest.h>

#include "palladion/render/rows/drawing.h"
#include "palladion/render/shapes/groups.h"
#include "palladion/scene/hashes.h"

namespace palladion::render::rows {
namespace {

struct Ink {
  std::shared_ptr<scene::View> view = std::make_shared<scene::View>();
  std::shared_ptr<scene::Scene3> world = std::make_shared<scene::Scene3>();
  scene::FrameDescription frame{view, world};
  std::shared_ptr<scene::MadeRows> made = std::make_shared<scene::MadeRows>();
  std::shared_ptr<scene::Run3> run = std::make_shared<scene::Run3>();
  scene::Lines line;
  Ink() {
    auto& eye = view->steps.emplace_back();
    eye.view_from_world = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, -4, 1};
    eye.vertical_fov = 1;
    made->columns = {{1}, {3}, {1}};
    made->rows = line.rows = 10;
    line.made = made;
    line.values[scene::Lines::Place] = 1;
    line.values[scene::Lines::Shown] = 2;
    line.made_fields = (1u << scene::Lines::Place) | (1u << scene::Lines::Shown);
    auto call = std::make_shared<scene::ShaderCall>();
    call->point = schema::ShaderPoint::DataRow;
    scene::seal(*call);
    made->steps.push_back({call, {}, {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}});
  }
  std::shared_ptr<scene::Shape> pose(std::uint8_t id) {
    auto s = std::make_shared<scene::Shape>();
    s->mesh.bytes[0] = id;
    s->vertices = s->points = 3;
    s->triangles = 1;
    s->samples.resize(2);
    s->samples[1].bytes[0] = 1;
    s->at = {{}};
    auto& d = run->draws.emplace_back();
    d.kind = scene::Draw3::Kind::Shape;
    d.shape = s;
    run->sampled = true;
    return s;
  }
  Drawing get() const { return drawing_of(frame, line); }
};

TEST(Drawing, OnlyTheActualReaderAndViewDistinguishTheInk) {
  Ink t;
  const auto plain = t.get();
  ASSERT_EQ(plain.layout.kept.size(), 3u);
  EXPECT_EQ(plain.place, 1u);
  EXPECT_EQ(plain.layout.kept, (std::vector<std::uint64_t>{UINT64_MAX, 0, 30}));
  EXPECT_EQ(plain.layout.words, 40u);
  t.line.values[scene::Lines::Width] = 0;
  t.line.made_fields |= 1u << scene::Lines::Width;
  EXPECT_EQ(t.get().layout.words, 50u);
  EXPECT_NE(t.get().hash, plain.hash);
  t.line.made_fields &= ~(1u << scene::Lines::Width);
  t.line.width = 8;
  t.view->steps[0].shift[0] = .25f;
  EXPECT_EQ(plain.hash, t.get().hash);
  t.made->eye = true;
  const auto shifted = t.get();
  ASSERT_EQ(shifted.eyes.size(), 1u);
  EXPECT_NE(shifted.hash, plain.hash);
  t.view->steps[0].shift[0] = 0;
  const auto centred = t.get();
  EXPECT_NE(shifted.hash, centred.hash);
  t.made->steps[0].frame[12] += 1e9;
  t.world->origin[0] += 1e9;
  EXPECT_EQ(centred.hash, t.get().hash);
  t.made->columns[1].greatest[0] = 3;
  EXPECT_NE(centred.hash, t.get().hash);
}

TEST(Drawing, OfAPartOfAViewTheMakerIsToldWhereTheWholeOneSeesIt) {
  Ink t;
  t.made->eye = true;
  const auto whole = t.get();
  auto part = std::make_shared<scene::View>(*t.view);
  part->whole = t.view;
  part->steps[0].vertical_fov = .5f, part->steps[0].shift = {.25f, -1};
  t.frame.view = part;
  const auto drawn = t.get();
  ASSERT_EQ(drawn.eyes.size(), 1u);
  EXPECT_EQ(drawn.eyes[0], whole.eyes[0]);
  EXPECT_EQ(drawn.hash, whole.hash);
}

TEST(Drawing, SelectedPosesAreBoundByGroupAndByAddressWithinTheGroup) {
  Ink t;
  t.pose(1);
  auto face = t.pose(2);
  face->at.push_back({1, 1, 0});
  t.world->add(t.run);
  t.made->points = {{1, true}, {0, false}};
  t.made->steps[0].maps.resize(2);
  const auto a = t.get();
  ASSERT_EQ(a.groups.size(), 1u);
  ASSERT_EQ(a.sources.size(), 2u);
  EXPECT_EQ(a.sources[0].offset, 80u);
  EXPECT_EQ(a.sources[0].order, face->mesh);
  EXPECT_EQ(a.sources[1].offset, 0u);
  EXPECT_EQ(a.sources[1].order, ir::Hash{});
  EXPECT_EQ(a.layout.steps, 2u);
  EXPECT_EQ(a.layout.words, 80u);
  EXPECT_EQ(a.layout.kept[2], 60u);
  t.run->draws[0].material.roughness = .7f;
  EXPECT_EQ(t.get().hash, a.hash);
  std::swap(t.made->points[0], t.made->points[1]);
  EXPECT_NE(t.get().hash, a.hash);
  std::swap(t.made->points[0], t.made->points[1]);
  face->samples[1].bytes[0] = 7;
  EXPECT_NE(t.get().hash, a.hash);
}

TEST(Drawing, NoAccidentalReadOfTheNextShapesPoints) {
  Ink t;
  t.pose(1);
  t.world->add(t.run);
  t.made->points = {{1, false}};
  t.made->steps[0].maps.resize(1);
  EXPECT_THROW(t.get(), std::invalid_argument);
}

}  // namespace
}  // namespace palladion::render::rows
