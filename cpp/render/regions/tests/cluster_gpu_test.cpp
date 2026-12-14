// A 1x visibility witness, not an MSAA resolve or a test of preservation outside the scissor.
#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>
#include <vector>

#include "palladion/gpu/testkit.h"
#include "palladion/render/regions/mesh.h"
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

void render(gpu::Device& d, gpu::Pipeline* pipeline, const Sheet& sheet, const MeshClusters* clusters,
            Rect query, Rect scissor, Image& out, bool packed = false) {
  using enum gpu::Access;
  constexpr U usage = gpu::kTexColorTarget | gpu::kTexCopySrc;
  const auto vertices = std::as_bytes(std::span(sheet.vertices));
  std::array<std::vector<IndexRange>, poses.size()> selections;
  std::array<PackedDraw, poses.size()> compact;
  std::array<U, poses.size()> offsets{};
  auto stream = sheet.indices;
  for (U draw = 0; draw < poses.size(); ++draw) {
    auto& runs = selections[draw];
    if (clusters) clusters->select(poses[draw], side, side, {&query, 1}, runs);
    else runs.push_back({0, U(sheet.indices.size())});
    if (clusters && query == view) EXPECT_GT(runs.size(), 1u) << "expected a split draw";
    if (packed) {
      compact[draw] = pack_draw(runs);
      offsets[draw] = U(stream.size());
      stream.insert(stream.end(), compact[draw].blocks.begin(), compact[draw].blocks.end());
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
  graph.uses = {{0, Read, gpu::kStageVertex}, {1, Read, gpu::kStageVertex},
                {2, Write, gpu::kStageColorTarget}, {3, Write, gpu::kStageColorTarget},
                {2, Read, gpu::kStageCopy}, {4, Write, gpu::kStageCopy},
                {3, Read, gpu::kStageCopy}, {5, Write, gpu::kStageCopy}};
  graph.passes = {{gpu::PassKind::Render, 0, 4}, {gpu::PassKind::Copy, 4, 2}, {gpu::PassKind::Copy, 6, 2}};
  graph.lists = {{0, 3}};
  graph.segments = {{0, 1}};

  auto frame = testkit::admit(d, graph);
  ASSERT_TRUE(frame);
  auto v = frame->stream(1, vertices.size()), i = frame->stream(2, indices.size());
  ASSERT_GE(v.size(), vertices.size());
  ASSERT_GE(i.size(), indices.size());
  std::memcpy(v.data(), vertices.data(), vertices.size());
  std::memcpy(i.data(), indices.data(), indices.size());
  auto rec = d.record(frame, graph);
  ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
  auto* list = rec->list(0);
  const std::array<gpu::Attachment, 2> targets{{{.use = 2}, {.use = 3}}};
  auto* e = list->render(0, targets, {scissor.x0, scissor.y0, scissor.x1 - scissor.x0, scissor.y1 - scissor.y0});
  ASSERT_TRUE(e) << rec->refusal();
  for (U draw = 0; draw < poses.size(); ++draw) {
    if (packed) {
      const ClusterPush push{e->address(0), e->address(1), poses[draw], 0, 0, draw + 1, offsets[draw]};
      if (compact[draw].vertices) e->draw(pipeline, &push, sizeof push, compact[draw].vertices);
      out.submitted += compact[draw].vertices / 3;
      continue;
    }
    for (auto run : selections[draw]) {
      ASSERT_LE(std::uint64_t(run.first_index) + run.index_count, sheet.indices.size());
      const ClusterPush push{e->address(0), e->address(1), poses[draw], run.first_index, run.first_primitive(),
                             draw + 1, 0};
      e->draw(pipeline, &push, sizeof push, run.index_count);
      out.submitted += run.index_count / 3;
    }
  }
  e->end();
  ASSERT_TRUE(list->copy(1, 0, 0, 0) && list->copy(2, 0, 0, 0) && list->end()) << rec->refusal();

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

void compare(const Image& reference, const Image& selected, Rect area) {
  for (U y = area.y0; y < area.y1; ++y) {
    for (U x = area.x0; x < area.x1; ++x) {
      const U p = y * side + x;
      ASSERT_EQ(reference.colour[p], selected.colour[p]) << x << "," << y;
      ASSERT_EQ(reference.ids[p], selected.ids[p]) << x << "," << y;
    }
  }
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
  Image all, visible, swept, missed;
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, nullptr, view, view, all));
  // Top-left of the first visible cell, the second draw winning the overlap, and
  // the last visible cell's second triangle in the second strip.
  ASSERT_EQ(all.ids[8 * side], (1u << 16) | (48u * 32));
  ASSERT_EQ(all.ids[60 * side], (2u << 16) | (40u * 32));
  ASSERT_EQ(all.ids[123 * side + 127], (2u << 16) | (4096u + 71 * 32 + 31));

  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, &clusters, view, view, visible));
  EXPECT_LT(visible.submitted, all.submitted);
  compare(all, visible, view);
  Image packed;
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, &clusters, view, view, packed, true));
  EXPECT_EQ(packed.submitted, visible.submitted);
  compare(all, packed, view);

  // Ragged edges cut through cells on both sides of the overlap. Only these pixels are requested.
  constexpr Rect band{5, 57, 123, 63};
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, &clusters, band, band, swept, true));
  EXPECT_LT(swept.submitted, visible.submitted);
  compare(all, swept, band);

  // Negative control: shrink only the swept bound used for selection, never the raster scissor.
  constexpr Rect too_small{band.x0, band.y0, 13, band.y1};
  ASSERT_NO_FATAL_FAILURE(render(*d, pipeline.get(), sheet, &clusters, too_small, band, missed, true));
  constexpr U edge = (band.y1 - 1) * side + band.x1 - 1;
  EXPECT_NE(all.colour[edge], missed.colour[edge]);
  EXPECT_NE(all.ids[edge], missed.ids[edge]);
  std::printf("[regions] submitted triangles: unculled %u, visible %u, swept %u\n",
              all.submitted, visible.submitted, swept.submitted);
  EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::render::regions
