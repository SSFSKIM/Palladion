#include "palladion/render/coverage2d/frame_data.h"

#include <gtest/gtest.h>

#include <future>

#include "palladion/render/regions/context.h"
#include "palladion/render/regions/worker.h"

namespace palladion::render::coverage2d {
namespace {
using namespace scene;

Draw2 triangle(float x, uint32_t entity) {
  Draw2 d;
  d.geometry = GeometryRef::generated(make_path32({0, 1, 1, 4}, {{-18, -14}, {20, -7}, {2, 16}}));
  d.transform = {1, 0, 0, 1, x, 0};
  d.color = {.2f, .7f, .125f, 1};
  d.opacity = .5f;
  d.entity = entity;
  return d;
}

std::shared_ptr<const FrameDescription> frame(std::vector<std::vector<Draw2>> steps) {
  DescriptionBuilder db;
  View view;
  view.frame_size = {128, 96};
  db.view(view);
  for (auto& s : steps) db.overlay_step(std::move(s));
  return db.finish();
}

regions::FrameContext context(std::shared_ptr<const FrameDescription> f, std::shared_ptr<const FrameData> data) {
  schema::PresetSettingsT settings;
  settings.output_width = 128, settings.output_height = 96;
  settings.shutter_steps = 1, settings.samples_3d = 4;
  regions::Producers producers;
  producers.coverage = std::move(data);
  return {std::move(f), settings, {}, std::move(producers)};
}

TEST(CoverageFrameData, DrawsEachDistinctStepOnceFromItsFirst) {
  // An entity enters no hash: the third step is the first one again.
  const auto f = frame({{triangle(0, 3)}, {triangle(9, 4)}, {triangle(0, 8)}});
  ASSERT_EQ(f->overlay[0]->hash, f->overlay[2]->hash);
  const auto data = FrameData::make(f);
  const auto ctx = context(f, data);
  EXPECT_EQ(data->steps(), 2u);
  EXPECT_EQ(data->find(f->overlay[0]->hash), nullptr);
  EXPECT_EQ(data->finished(f->overlay[0]->hash), nullptr);
  EXPECT_EQ(data->build(ir::Hash{}, ctx), nullptr);
  const size_t before = data->bytes();
  const auto* a = data->build(f->overlay[2]->hash, ctx);
  ASSERT_NE(a, nullptr);
  EXPECT_EQ(a->error, "");
  EXPECT_EQ(a->step, 0u);
  EXPECT_TRUE(a->fresh_executor);
  ASSERT_NE(a->drawn, nullptr);
  EXPECT_EQ(a->drawn->paints()[0].entity, 3u);
  EXPECT_EQ(a->lists.width, 128u);
  EXPECT_EQ(data->build(f->overlay[0]->hash, ctx), a);
  EXPECT_EQ(data->find(f->overlay[0]->hash), a);
  EXPECT_EQ(data->find(f->overlay[1]->hash), nullptr);
  const size_t built = data->bytes();
  const auto n = a->drawn->bytes();
  EXPECT_GE(built, before + sizeof(CpuStep) + n.index + n.words + n.paint + a->drawn->counts().size_bytes() +
                       a->lists.tiles.size() * 4);
  const auto* pixels = data->finished(f->overlay[0]->hash);
  ASSERT_NE(pixels, nullptr);
  EXPECT_EQ(pixels->pixels, a->drawn->finish().pixels);
  EXPECT_EQ(pixels, data->finished(f->overlay[2]->hash));
  EXPECT_GE(data->bytes(), built + 128 * 96 * sizeof(Y5));
  EXPECT_THROW(data->build(f->overlay[0]->hash, context(frame({{triangle(0, 3)}}), data)), std::invalid_argument);
}

TEST(CoverageFrameData, TakesTheWorkersExecutorAndTheJobsStores) {
  auto stroke = triangle(35, 3);
  stroke.stroke = Stroke{1.5f, schema::LineJoin::Round, schema::LineCap::Butt, 4};
  auto outlines = std::make_shared<OutlineStore>();
  auto reuse = std::make_shared<CpuReuse>();
  CpuExecutor executor;
  for (int i = 0; i < 4; ++i) {
    const auto f = frame({{stroke, triangle(float(i) - 40, 4)}});
    const auto data = FrameData::make(f, outlines, reuse);
    const auto ctx = context(f, data);
    regions::WorkerScope worker(nullptr, nullptr, &executor);
    const auto* step = data->build(f->overlay[0]->hash, ctx);
    ASSERT_NE(step->drawn, nullptr) << step->error;
    EXPECT_FALSE(step->fresh_executor);
    EXPECT_EQ(step->drawn->reused() > 0, i > 0);
    EXPECT_EQ(step->drawn->reused_draws(), i > 1 ? 1u : 0u);
  }
  EXPECT_EQ(outlines->built(), 1u);
  EXPECT_GT(reuse->bytes(), 0u);
}

TEST(CoverageFrameData, AFailureKeepsItsNameAndLeavesTheOtherSteps) {
  auto bad = triangle(0, 3);
  bad.color[1] = 2;
  const auto f = frame({{bad}, {triangle(0, 3)}});
  auto reuse = std::make_shared<CpuReuse>();
  const auto data = FrameData::make(f, nullptr, reuse);
  const auto ctx = context(f, data);
  const auto* a = data->build(f->overlay[0]->hash, ctx);
  EXPECT_NE(a->error.find("outside [0, 1]"), std::string::npos) << a->error;
  EXPECT_EQ(a->drawn, nullptr);
  EXPECT_TRUE(a->lists.tiles.empty());
  EXPECT_EQ(reuse->bytes(), 0u);
  EXPECT_EQ(data->build(f->overlay[0]->hash, ctx), a);
  EXPECT_EQ(data->finished(f->overlay[0]->hash), nullptr);
  EXPECT_EQ(data->build(f->overlay[1]->hash, ctx)->error, "");
}

TEST(CoverageFrameData, ManyAskersOneBuild) {
  const auto f = frame({{triangle(0, 3)}, {triangle(5, 3)}});
  const auto data = FrameData::make(f);
  const auto ctx = context(f, data);
  std::vector<std::future<const StepData*>> asked;
  for (size_t i = 0; i < 16; ++i)
    asked.push_back(std::async(std::launch::async, [&, i] {
      const auto& hash = f->overlay[i % 2]->hash;
      const auto* s = data->build(hash, ctx);
      data->finished(hash);
      return s;
    }));
  for (size_t i = 0; i < asked.size(); ++i) EXPECT_EQ(asked[i].get(), data->find(f->overlay[i % 2]->hash));
}
}  // namespace
}  // namespace palladion::render::coverage2d
