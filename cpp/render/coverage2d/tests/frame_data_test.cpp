#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/frame_data.h"

#include <gtest/gtest.h>

#include <future>
#include <map>
#include <set>

#include "palladion/render/coverage2d/on_processor.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/worker.h"
#include "palladion/scene/pictures.h"
#include "paint_scenes.h"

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

regions::FrameContext context(std::shared_ptr<const FrameDescription> f, std::shared_ptr<const FrameData> data,
                              std::shared_ptr<ProcessorFrame> told = nullptr) {
  schema::PresetSettingsT settings;
  settings.output_width = 128, settings.output_height = 96;
  settings.shutter_steps = 1, settings.samples_3d = 4;
  regions::Producers producers;
  producers.coverage = std::move(data), producers.on_processor = std::move(told);
  return {std::move(f), settings, {}, std::move(producers)};
}

TEST(CoverageFrameData, CountsAFrameOnceThatTheFrontPassesRefuse) {
  const auto tally = std::make_shared<ProcessorTally>();
  const auto drawn = [&](const std::shared_ptr<const FrameDescription>& f, bool asked) {
    const auto data = FrameData::make(f);
    const auto ctx = context(f, data, std::make_shared<ProcessorFrame>(tally));
    for (const auto& step : f->overlay) {
      const FrontData* front = asked ? data->front(step->hash, ctx) : nullptr;
      if (front && front->upload) continue;  // the card's
      EXPECT_EQ(data->build(step->hash, ctx)->error, "");
      data->build(step->hash, ctx);
    }
    return tally->take();
  };
  const auto deep = [](size_t n, float x) { return std::vector<Draw2>(n, triangle(x, 1)); };  // of any depth, the card's
  const auto crowded = [&](size_t n, float x) {  // one path with more segments in a tile than the front passes take
    std::vector<uint8_t> verbs(40000, 1);
    std::vector<Vec2> at(verbs.size());
    verbs[0] = 0;
    for (size_t i = 0; i < at.size(); ++i) at[i] = {2.f + float(i % 2) * 9 + float(i) * 1e-5f, 3.f + float(i % 3) * 4};
    auto draws = deep(n, x);
    draws[0].geometry = GeometryRef::generated(make_path32(std::move(verbs), std::move(at)));
    return draws;
  };
  EXPECT_EQ(drawn(frame({deep(3, 0)}), true).frames, 0u);
  EXPECT_EQ(drawn(frame({deep(3, 0)}), false).frames, 0u);  // left to the CPU, not refused
  const OnProcessor one = drawn(frame({deep(3, 0), crowded(4, 0), crowded(5, 9)}), true);
  EXPECT_EQ(one.frames, 1u);
  EXPECT_EQ(one.draws, 5u);
  EXPECT_EQ(one.why, "P6 tile segments");
  EXPECT_EQ(tally->take().frames, 0u);
  ProcessorFrame a(tally), b(tally);  // a frame made of two pictures
  b.of_one_frame_with(a);
  a.refused("P6 entries", 600), b.refused("P5 work", 700);
  const OnProcessor both = tally->take();
  EXPECT_EQ(both.frames, 1u);
  EXPECT_EQ(both.why, "P5 work");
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
// A store without a device: what is asked for is written into host memory.
struct HostStore final : loop::ResidentStore {
  struct Set final : loop::ResidentSet {
    std::vector<loop::ResidentKey> keys;
    std::vector<loop::ResidentLayout> layouts;
    std::vector<std::vector<std::byte>> bytes;
    size_t size() const override { return keys.size(); }
    uint32_t place(size_t i) const override { return uint32_t(i); }
    const loop::ResidentKey& key(uint32_t p) const override { return keys.at(p); }
    const loop::ResidentLayout& layout(uint32_t p) const override { return layouts.at(p); }
    std::span<const std::uint64_t> pin(const graph::RecordContext&) const override { return {}; }
    gpu::Pin pin(const graph::RecordContext&, uint32_t) const override { return {}; }
    uint64_t handle(uint32_t) const override { return 0; }
    uint64_t address(uint32_t) const override { return 0; }
  };
  std::shared_ptr<const loop::ResidentSet> request(std::span<const loop::ResidentRequest> all) override {
    const loop::ResidentRequest& r = all[0];
    auto set = std::make_shared<Set>();
    for (const ir::Hash& name : r.contents) {
      set->keys.push_back({name, r.layout, r.version, r.usage});
      set->layouts.push_back(r.loader->measure(name));
      auto& to = set->bytes.emplace_back(set->layouts.back().bytes, std::byte(0xaa));
      r.loader->write(name, set->layouts.back(), to);
    }
    return set;
  }
  uint64_t sampler(const gpu::SamplerDesc&) const override { return 0; }
};

TEST(CoverageFrameData, KeepsThePicturesThatStand) {
  // Fifty glows, the first of which is another in each frame that `turn` says.
  const auto glows = [&](int turn) {
    std::vector<Draw2> draws;
    for (int i = 0; i < 50; ++i) {
      Draw2 content = triangle(float(i), 1), d;
      content.color = {1, 1, 1, i ? 1.f : .5f + .01f * float(turn)};
      d.geometry = GeometryRef::whole(), d.transform = {1, 0, 0, 1, 0, 0};
      d.color = {.2f, .3f, .4f, 1}, d.opacity = 1, d.entity = uint32_t(i + 1);
      paint_with(d, make_soft_picture(make_picture_content({content}), {3., 3.}, schema::Interpolation::Encoded, true), {.5, 0, 0, .5, 0, 0}, Vec4{.2f, .3f, .4f, 1}, 1, false);
      draws.push_back(std::move(d));
    }
    return frame({std::move(draws)});
  };
  HostStore store;
  PictureHistory history;
  const KeepPictures keep{store, history, 128, 96, {}};
  std::vector<size_t> own;
  std::set<ir::Hash> before;
  for (const int turn : {0, 1, 2, 2}) {
    const auto f = glows(turn);
    const auto data = FrameData::make(f, nullptr, nullptr, nullptr, LightSteps::Gpu, nullptr, &keep);
    const auto ctx = context(f, data);
    const FrontData* front = data->front(f->overlay[0]->hash, ctx);
    ASSERT_TRUE(front && front->upload) << front->upload.refusal;
    const auto& table = front->upload.paints;
    ASSERT_EQ(table.places.size(), 50u);
    const auto& set = dynamic_cast<const HostStore::Set&>(*data->residents());
    std::set<ir::Hash> now;
    for (const auto& k : set.keys) now.insert(k.content);
    size_t new_ones = 0;
    for (const auto& n : now) new_ones += !before.contains(n);
    if (turn) EXPECT_LE(new_ones, 1u);  // the others' runs are as they were
    before = std::move(now);
    EXPECT_LT(set.size(), 12u);
    own.push_back(table.own_words);
    // Wherever a picture lies, its address leads to its words.
    std::vector<uint64_t> ranges;
    for (const auto& b : set.bytes) ranges.push_back(uint64_t(b.data()));
    std::vector<uint32_t> stream(table.picture_words());
    table.put_pictures(reinterpret_cast<std::byte*>(stream.data()));
    for (size_t i = 0; i < table.places.size(); ++i) {
      const auto at = table.addresses(i, uint64_t(stream.data() + table.places.size() * PICTURE_WORDS), ranges);
      for (size_t k = 0; k < at.size(); ++k) {
        ASSERT_EQ(at[k] != 0, table.reads[i][k] != 0);
        if (!at[k]) continue;
        const auto words = table.sources[table.reads[i][k] - 1].of->make();
        ASSERT_EQ(std::memcmp(reinterpret_cast<const void*>(at[k]), words->data(), words->size() * 4), 0) << i;
      }
    }
  }
  {  // with less room than they need some go with the frame
    PictureHistory fresh;
    const KeepPictures less{store, fresh, 128, 96, {}, 40000};
    const auto f = glows(0);
    const auto data = FrameData::make(f, nullptr, nullptr, nullptr, LightSteps::Gpu, nullptr, &less);
    const auto ctx = context(f, data);
    const FrontData* front = data->front(f->overlay[0]->hash, ctx);
    ASSERT_TRUE(front && front->upload) << front->upload.refusal;
    EXPECT_GT(front->upload.paints.own_words, 0u);
    uint64_t taken = 0;
    ASSERT_TRUE(data->residents());
    for (uint32_t i = 0; i < data->residents()->size(); ++i) {
      taken += data->residents()->layout(i).bytes;
      EXPECT_GT(data->residents()->layout(i).writeNs, 0u);
    }
    EXPECT_GT(taken, 0u);
    EXPECT_LE(taken, 40000u);
  }
  EXPECT_EQ(own[0], 0u);
  EXPECT_GT(own[1], 0u);
  EXPECT_EQ(own[1], own[2]);
  EXPECT_EQ(own[3], 0u);
}

// A body that moves shows pictures that no frame before had, one for each part and step of an open shutter. The processor takes seconds for
// each of a lit one, so those too are the card's to draw; what then stands is kept.
TEST(CoverageFrameData, WhatNoFrameBeforeShowedIsDrawnOnTheCard) {
  const auto glows = [&](int turn) {
    std::vector<std::vector<Draw2>> steps(8);
    for (int s = 0; s < 8; ++s)
      for (int i = 0; i < 6; ++i) {
        Draw2 content = triangle(float(i), 1), d;
        content.color = {1, 1, 1, .2f + .01f * float(8 * turn + s)};
        d.geometry = GeometryRef::whole(), d.transform = {1, 0, 0, 1, 0, 0};
        d.color = {.2f, .3f, .4f, 1}, d.opacity = 1, d.entity = uint32_t(i + 1);
        paint_with(d, make_soft_picture(make_picture_content({content}), {3., 3.}, schema::Interpolation::Encoded, true), {.5, 0, 0, .5, 0, 0}, Vec4{.2f, .3f, .4f, 1}, 1, false);
        steps[size_t(s)].push_back(std::move(d));
      }
    return frame(std::move(steps));
  };
  HostStore store;
  PictureHistory history;
  const KeepPictures keep{store, history, 128, 96, {}};
  for (const auto [turn, stands] : {std::pair{0, false}, {1, false}, {1, true}}) {
    const auto data = FrameData::open(glows(turn), nullptr, nullptr, nullptr, nullptr, &keep, nullptr, nullptr, true);
    data->settle(LightSteps::Gpu, &keep);
    size_t drawn = 0;
    if (data->soft())
      for (const auto& p : data->soft()->pictures()) drawn += p.made.size();
    EXPECT_EQ(drawn, stands ? 0u : 48u) << turn;
    EXPECT_EQ(data->residents() != nullptr, stands) << turn;
  }
}

// The parts of a body that moves are other pictures in every step, painted by the one image that they all are drawn from.
TEST(CoverageFrameData, TheImageBehindWhatChangesIsKeptOnce) {
  HostStore store;
  PictureHistory history;
  const KeepPictures keep{store, history, 128, 96, testing::scene_images};
  for (int turn = 0; turn < 2; ++turn) {
    std::vector<std::vector<Draw2>> steps(4);
    for (size_t s = 0; s < steps.size(); ++s)
      for (int i = 0; i < 5; ++i) {
        Draw2 content = triangle(float(i) + .1f * float(4 * size_t(turn) + s), 1), d;
        PictureUse image;
        image.image = testing::scene_image(7), image.place = {.1, 0, 0, .1, -25, -20};
        content.paint = PaintKind::Picture, content.picture = std::make_shared<PictureUse>(image);
        d.geometry = GeometryRef::whole(), d.transform = {1, 0, 0, 1, 0, 0};
        d.color = {1, 1, 1, 1}, d.opacity = 1, d.entity = uint32_t(i + 1);
        paint_with(d, make_soft_picture(make_picture_content({content}), {3., 3.}, schema::Interpolation::Encoded, false), {.5, 0, 0, .5, 0, 0}, std::nullopt, 1, false);
        steps[s].push_back(std::move(d));
      }
    const auto data = FrameData::open(frame(std::move(steps)), nullptr, nullptr, nullptr, nullptr, &keep, nullptr, nullptr, true);
    data->settle(LightSteps::Gpu, &keep);
    ASSERT_TRUE(data->soft() && data->residents());
    EXPECT_EQ(data->residents()->size(), 1u);
    ASSERT_EQ(data->soft()->pictures().size(), 20u);
    for (const auto& p : data->soft()->pictures()) {
      ASSERT_FALSE(p.upload.paints.sources.empty());
      for (const auto& of : p.upload.paints.sources) EXPECT_TRUE(of.resident) << of.of->words;
      EXPECT_LT(p.upload.paints.own_words, 1000u);
    }
  }
}

}  // namespace
}  // namespace palladion::render::coverage2d
