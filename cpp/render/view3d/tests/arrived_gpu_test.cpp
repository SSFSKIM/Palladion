// arrived.slang on a GPU: light that is known along every way, taken as a finder takes it, kept in twelve words and read again.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

#include "../../../gpu/tests/builder.h"
#include "palladion/gpu/testkit.h"
#include "palladion/render/view3d/arrived.h"
#include "palladion/shaders/pld_view3d_control_shaders.h"

namespace palladion::render::view3d {
namespace {
namespace tk = gpu::testkit;
using gpu::testing::Builder, gpu::testing::R, gpu::testing::W;
using U = std::uint32_t;

struct Said {
  std::array<float, 4> cells, even, leant, eyes;
};
struct Push {
  std::uint64_t out;
  U rays, pad = 0;
};
namespace pushed = check::push::arrived_check;
static_assert(sizeof(Push) == pushed::gCheck::size);

TEST(Arrived, WhatIsKeptOfKnownLightIsReadAgain) {
  PLD_GPU_OPEN(d, tk::options());
  const auto p = d->computePipeline({check::arrived_check(), "csArrived", "view3d.arrived.check"});
  ASSERT_TRUE(p);
  constexpr U kAxes = 64;
  Builder b;
  const U out = b.scratch(kAxes * sizeof(Said)), back = b.readback(kAxes * sizeof(Said));
  b.compute({{out, W, gpu::kStageCompute}});
  b.copy(out, back);
  const gpu::PassGraph graph = b.build();
  auto frame = tk::admit(*d, graph);
  ASSERT_TRUE(frame);
  const auto rec = d->record(frame, graph);
  ASSERT_EQ(rec->state(), gpu::RecordingState::Recording) << rec->refusal();
  auto* list = rec->list(0);
  auto* e = list->compute(0);
  ASSERT_TRUE(e) << rec->refusal();
  const Push push{e->address(0), 4096};
  e->dispatch(p.get(), &push, sizeof push, kAxes);
  e->end();
  ASSERT_TRUE(list->copy(1, 0, 0, kAxes * sizeof(Said)) && list->end()) << rec->refusal();
  std::vector<Said> said(kAxes);
  rec->onSegment([&, raw = rec.get()](gpu::SegmentEvent&) {
    const auto data = raw->readback(back);
    if (data.size() >= kAxes * sizeof(Said)) std::memcpy(said.data(), data.data(), kAxes * sizeof(Said));
  });
  const gpu::SegmentRef ref{rec, 0};
  const auto serial = d->submit({&ref, 1});
  ASSERT_NE(serial, 0u) << rec->refusal();
  d->wait(serial);
  frame->release();

  Said most{};
  for (const Said& s : said)
    for (std::size_t k = 0; k < 4; ++k) {
      most.cells[k] = std::max(most.cells[k], s.cells[k]), most.even[k] = std::max(most.even[k], s.even[k]);
      most.leant[k] = std::max(most.leant[k], s.leant[k]), most.eyes[k] = std::max(most.eyes[k], s.eyes[k]);
    }
  const auto show = [](const char* what, const std::array<float, 4>& v) { std::printf("  %-6s %.4f %.4f %.4f %.4f\n", what, v[0], v[1], v[2], v[3]); };
  show("cells", most.cells), show("even", most.even), show("leant", most.leant), show("eyes", most.eyes);
  EXPECT_GT(said[0].leant[1], 0) << "the kernel ran";
  EXPECT_LT(most.cells[0], .02) << "cells of one size";
  EXPECT_LT(most.cells[1], 2e-3) << "a way and its place in the square";
  // Light of 1 along every way is 1 to all who read it, by whatever normal and eye.
  EXPECT_LT(most.cells[2], 4e-3);
  EXPECT_LT(most.cells[3], 4e-3);
  EXPECT_LT(most.even[0], 4e-3);
  EXPECT_LT(most.even[1], 4e-3);
  EXPECT_LT(most.even[2], .035) << "twelve words, over the brightest cell: half a step of five bits there";
  EXPECT_LT(most.even[3], .02) << "and what stands beside the light in them";
  // Light that comes from one side: turned by the cells, most of what the turn makes is told.
  EXPECT_LT(most.eyes[2], .02) << "the first eye's own";
  for (const Said& s : said) {
    EXPECT_LT(s.leant[0], .35 * s.leant[1]) << "matte by another normal, off by " << s.leant[0] << " and by " << s.leant[1] << " unturned";
    EXPECT_LT(s.eyes[0], .35 * s.eyes[1]) << "gloss by another eye, off by " << s.eyes[0] << " and by " << s.eyes[1] << " unturned";
    EXPECT_NEAR(s.leant[2], .75, .01) << "a tenth away, with all at 2";
    EXPECT_EQ(s.leant[3], 0) << "1 away";
  }
}

}  // namespace
}  // namespace palladion::render::view3d
