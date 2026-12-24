// A 1x visibility witness, including preservation across a scheduled update. Not an MSAA resolve.
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/render/regions/submission.h"
#include "palladion/shaders/pld_regions_check_shaders.h"

namespace palladion::render::regions {
namespace {

namespace testkit = gpu::testkit;

constexpr U side = 128;
constexpr Rect view{0, 0, side, side};
constexpr U bytes = side * side * sizeof(U);

// One indexed sheet, two overlapping placements. Each cell spans 4 x 2 pixels. In each
// 16-row strip the index order runs down columns, leaving long offscreen runs between hits.
struct Sheet {
  std::vector<float> vertices;
  std::vector<U> indices;

  Sheet() {
    for (U y = 0; y <= 32; ++y)
      for (U x = 0; x <= 128; ++x) vertices.insert(vertices.end(), {float(x), float(y), .5f});
    for (U strip : {0u, 16u}) {
      for (U x = 0; x < 128; ++x) {
        for (U y = strip; y < strip + 16; ++y) {
          const U a = 129 * y + x, b = a + 129;
          indices.insert(indices.end(), {a, a + 1, b, b, a + 1, b + 1});
        }
      }
    }
  }
};

constexpr scene::Mat4 placement(float left, float top) {
  return {4.f / 64, 0, 0, 0, 0, -2.f / 64, 0, 0, 0, 0, 1, 0, left / 64 - 1, 1 - top / 64, 0, 1};
}
// The quarter pixel cuts through triangles at both edges of the viewport.
constexpr std::array poses{placement(-192.25f, 8), placement(-160.25f, 60)};

struct ClusterPush {
  std::uint64_t vertices, indices;
  scene::Mat4 clip;
  U first_index, first_primitive, draw_id, map_offset;
};
static_assert(sizeof(ClusterPush) == 96);

struct Image {
  std::vector<U> colour, ids;
  U submitted = 0;  // triangles
};

struct Step {
  Rect area = view;
  std::array<scene::Mat4, 2> clip = poses;
  std::array<std::vector<IndexRange>, 2> ranges;
};

void render(gpu::Device& d, gpu::Pipeline* pipeline, const Sheet& sheet, std::span<const Step> steps,
            Image& out, bool packed = false) {
  using enum gpu::Access;
  constexpr U usage = gpu::kTexColorTarget | gpu::kTexCopySrc;
  const auto vertices = std::as_bytes(std::span(sheet.vertices));
  struct Command { U first, count, offset, draw; };
  std::vector<std::vector<Command>> commands(steps.size());
  auto stream = sheet.indices;
  for (U k = 0; k < steps.size(); ++k) {
    for (U draw = 0; draw < poses.size(); ++draw) {
      const auto& runs = steps[k].ranges[draw];
      if (packed) {
        const auto compact = pack_draw(runs);
        if (compact.vertices) commands[k].push_back({0, compact.vertices, U(stream.size()), draw});
        stream.insert(stream.end(), compact.blocks.begin(), compact.blocks.end());
      } else {
        for (auto run : runs) {
          ASSERT_LE(std::uint64_t(run.first_index) + run.index_count, sheet.indices.size());
          commands[k].push_back({run.first_index, run.index_count, 0, draw});
        }
      }
    }
  }
  const auto indices = std::as_bytes(std::span(stream));
  gpu::PassGraph graph;
  graph.slots = {
      {.memory = gpu::Memory::Stream, .key = 1, .bytes = vertices.size(), .texture = {}},
      {.memory = gpu::Memory::Stream, .key = 2, .bytes = indices.size(), .texture = {}},
      {.kind = gpu::SlotKind::Texture, .key = 3, .texture = {gpu::Format::RGBA8Unorm, side, side, 1, 1, 1, usage}},
      {.kind = gpu::SlotKind::Texture, .key = 4, .texture = {gpu::Format::R32Uint, side, side, 1, 1, 1, usage}},
      {.memory = gpu::Memory::Readback, .key = 5, .bytes = bytes, .texture = {}},
      {.memory = gpu::Memory::Readback, .key = 6, .bytes = bytes, .texture = {}}};
  for (U k = 0; k < steps.size(); ++k) {
    const auto access = k ? ReadWrite : Write;
    graph.passes.push_back({gpu::PassKind::Render, U(graph.uses.size()), 4});
    graph.uses.insert(graph.uses.end(), {{0, Read, gpu::kStageVertex}, {1, Read, gpu::kStageVertex},
                                         {2, access, gpu::kStageColorTarget}, {3, access, gpu::kStageColorTarget}});
  }
  for (U i : {2u, 3u}) {
    graph.passes.push_back({gpu::PassKind::Copy, U(graph.uses.size()), 2});
    graph.uses.insert(graph.uses.end(), {{i, Read, gpu::kStageCopy}, {i + 2, Write, gpu::kStageCopy}});
  }
  graph.lists = {{0, U(graph.passes.size())}};
  graph.segments = {{0, 1}};

  auto frame = testkit::admit(d, graph);
  ASSERT_TRUE(frame);
  auto v = frame->stream(1, vertices.size()).bytes, i = frame->stream(2, indices.size()).bytes;
  ASSERT_GE(v.size(), vertices.size());
  ASSERT_GE(i.size(), indices.size());
  std::memcpy(v.data(), vertices.data(), vertices.size());
  std::memcpy(i.data(), indices.data(), indices.size());
  auto rec = d.record(frame, graph);
  ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
  auto* list = rec->list(0);
  U pass = 0;
  for (const auto& step : steps) {
    const bool load = pass != 0;
    const std::array<gpu::Attachment, 2> targets{{{.use = 2, .load = load}, {.use = 3, .load = load}}};
    const Rect r = step.area;
    auto* e = list->render(pass, targets, {r.x0, r.y0, r.x1 - r.x0, r.y1 - r.y0});
    ASSERT_TRUE(e) << rec->refusal();
    out.submitted = 0;  // count the final pose, independently of the initial full write
    for (auto cmd : commands[pass]) {
      const ClusterPush push{e->address(0), e->address(1), step.clip[cmd.draw], cmd.first, cmd.first / 3,
                             cmd.draw + 1, cmd.offset};
      e->draw(pipeline, &push, sizeof push, cmd.count);
      out.submitted += cmd.count / 3;
    }
    e->end();
    ++pass;
  }
  ASSERT_TRUE(list->copy(pass, 0, 0, 0) && list->copy(pass + 1, 0, 0, 0) && list->end()) << rec->refusal();

  // Readback slots are live in the completion hook, not after wait().
  rec->onSegment([raw = rec.get(), &out](gpu::SegmentEvent&) {
    auto take = [&](U slot, std::vector<U>& dst) {
      const auto data = raw->readback(slot);
      if (data.size() != bytes) return;
      dst.resize(side * side);
      std::memcpy(dst.data(), data.data(), bytes);
    };
    take(4, out.colour);
    take(5, out.ids);
  });
  const gpu::SegmentRef ref{rec, 0};
  const auto serial = d.submit({&ref, 1});
  ASSERT_NE(serial, 0u) << rec->refusal();
  d.wait(serial);
  frame->release();
  ASSERT_EQ(out.colour.size(), side * side);
  ASSERT_EQ(out.ids.size(), side * side);
}

void compare(const Image& reference, const Image& selected) {
  EXPECT_EQ(reference.colour, selected.colour);
  EXPECT_EQ(reference.ids, selected.ids);
}

TEST(RegionsGpu, ClusteredSubmissionPreservesColourAndOriginalIds) {
  PLD_GPU_OPEN(d, testkit::options());
  ASSERT_TRUE(testkit::options().validation);
  ASSERT_TRUE(d->validationState().api) << testkit::validationTag(*d);
  if (d->facts().backend == gpu::Backend::Metal) {
    ASSERT_TRUE(d->validationState().shader) << testkit::validationTag(*d);
  }
  testkit::writeManifest(*d);
  gpu::RenderPipelineDesc desc;
  desc.module = check::cluster_check();
  desc.vertex = "vsCluster";
  desc.fragment = "fsCluster";
  desc.colors = {{gpu::Format::RGBA8Unorm}, {gpu::Format::R32Uint}};
  desc.label = "cluster visibility";
  auto pipeline = d->renderPipeline(desc);
  ASSERT_TRUE(pipeline);
  const Sheet sheet;
  const MeshClusters clusters(sheet.vertices, sheet.indices);
  Step full, culled;
  for (U i = 0; i < poses.size(); ++i) {
    full.ranges[i].push_back({0, U(sheet.indices.size())});
    clusters.select(poses[i], side, side, {&view, 1}, culled.ranges[i]);
    ASSERT_GT(culled.ranges[i].size(), 1u);
  }
  Image all, visible, packed;
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, {&full, 1}, all));
  // Top-left of the first visible cell, the second draw winning the overlap, and
  // the last visible cell's second triangle in the second strip.
  ASSERT_EQ(all.ids[8 * side], (1u << 16) | (48u * 32));
  ASSERT_EQ(all.ids[60 * side], (2u << 16) | (40u * 32));
  ASSERT_EQ(all.ids[123 * side + 127], (2u << 16) | (4096u + 71 * 32 + 31));

  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, {&culled, 1}, visible));
  EXPECT_LT(visible.submitted, all.submitted);
  compare(all, visible);
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, {&culled, 1}, packed, true));
  EXPECT_EQ(packed.submitted, visible.submitted);
  compare(all, packed);

  // A small second sheet moves over the first. The static sheet covers the entire sweep,
  // so re-drawing it restores every exposed pixel without an in-scissor background clear.
  auto mover = [](float x, float y) {
    auto clip = placement(x, y);
    clip[0] /= 16;
    clip[5] /= 4;
    return clip;
  };
  scene::DescriptionBuilder builder;
  scene::View camera;
  constexpr scene::Mat4 eye{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  camera.steps.push_back({eye, schema::Projection::Orthographic, 0, 2, .1f, 10});
  builder.view(camera);
  scene::Draw3 back, front;
  back.model = {poses[0]};
  front.model = {mover(17.25f, 29), mover(71.25f, 44)};
  builder.draw3(back);
  builder.draw3(front);
  const auto frame = builder.finish();
  schema::PresetSettingsT settings;
  settings.output_width = settings.output_height = side;
  settings.shutter_steps = 2;
  auto clip = [&](std::size_t i, U k) { return seen_from(i ? front.model.at(k) : back.model.front(), {}); };
  MeshSchedule schedule(*frame, settings, [&](const ir::Hash&) { return &clusters; }, clip, true);
  std::array<Step, 2> steps;
  for (U k : {0u, 1u}) {
    steps[k].area = schedule.scissor(k);
    for (U i : {0u, 1u}) {
      ASSERT_FALSE(schedule.draw(i, k).all);
      steps[k].clip[i] = clip(i, k);
      steps[k].ranges[i] = schedule.draw(i, k).ranges;
    }
  }
  ASSERT_EQ(steps[0].area, view);
  ASSERT_FALSE(steps[1].area.empty());
  ASSERT_NE(steps[1].area, view);
  Image initial, redraw, swept, missed;
  full.clip = steps[0].clip;
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, {&full, 1}, initial));
  full.clip = steps[1].clip;
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, {&full, 1}, redraw));
  constexpr U exposed = 34 * side + 25, covered = 49 * side + 81;
  ASSERT_EQ(initial.ids[exposed] >> 16, 2u);
  ASSERT_EQ(redraw.ids[exposed] >> 16, 1u);
  ASSERT_EQ(initial.ids[covered] >> 16, 1u);
  ASSERT_EQ(redraw.ids[covered] >> 16, 2u);
  ASSERT_NE(redraw.ids[8 * side], 0u);  // outside the update
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, steps, swept, true));
  EXPECT_LT(swept.submitted, all.submitted);
  compare(redraw, swept);

  // Shrink just the scheduled scissor. The old pose must remain visible where the update missed it.
  steps[1].area.x0 = 60;
  ASSERT_LT(steps[1].area.x0, steps[1].area.x1);
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, steps, missed, true));
  EXPECT_EQ(missed.ids[exposed], initial.ids[exposed]);
  EXPECT_NE(missed.ids[exposed], redraw.ids[exposed]);
  EXPECT_NE(missed.colour[exposed], redraw.colour[exposed]);
  EXPECT_EQ(missed.ids[covered], redraw.ids[covered]);
  // Conversely, shrinking just the static mesh query loses exposed triangles even with the right scissor.
  const auto narrow = steps[1].area;
  steps[1].area = schedule.scissor(1);
  clusters.select(steps[1].clip[0], side, side, {&narrow, 1}, steps[1].ranges[0]);
  Image omitted;
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, steps, omitted, true));
  EXPECT_EQ(omitted.ids[exposed], initial.ids[exposed]);
  EXPECT_NE(omitted.colour[exposed], redraw.colour[exposed]);
  std::printf("[regions] submitted triangles: unculled %u, visible %u, swept %u\n",
              all.submitted, visible.submitted, swept.submitted);
  EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::regions
