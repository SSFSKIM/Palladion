// graph-check's frame pool (frame_pool.h, graph_open.h) on the trace device: no GPU.
#include <gtest/gtest.h>

#include <cstdint>
#include <cstdlib>
#include <string>

#include "graph_open.h"
#include "palladion/gpu/trace.h"

namespace palladion::graph::check {
namespace {

constexpr std::uint64_t KiB = 1024, MiB = KiB * KiB, GiB = MiB * KiB;

// A trace device of `cls` whose live memory budget is `budget` (the host's figure a default frame pool halves).
std::unique_ptr<gpu::trace::TraceDevice> device(gpu::DeviceClass cls, std::uint64_t budget, const gpu::DeviceOptions& o) {
  gpu::DeviceFacts f = gpu::trace::factsFor(cls);
  f.limits.memoryBudget = budget;
  return gpu::trace::TraceDevice::create(cls, f, o);
}

std::string lineOf(gpu::Device& d) {
  ::testing::internal::CaptureStdout();
  printFramePool(d);
  return ::testing::internal::GetCapturedStdout();
}

TEST(FramePool, TheOverrideReadsBytesOrNothing) {
  EXPECT_EQ(framePoolFrom(nullptr), kGraphCheckFramePool);
  EXPECT_EQ(kGraphCheckFramePool, 3221225472u);
  EXPECT_EQ(framePoolFrom("0"), 0u);
  EXPECT_EQ(framePoolFrom("1073741824"), GiB);
  EXPECT_EQ(framePoolFrom("18446744073709551615"), UINT64_MAX);
  for (const char* bad : {"", "3G", "-1", " 1", "1 ", "0x10", "18446744073709551616"})
    EXPECT_EQ(framePoolFrom(bad), std::nullopt) << bad;
}

TEST(FramePool, PinningSetsOnlyAnUnsetFrameBudget) {
  gpu::DeviceOptions o;
  o.poison = true, o.pipelineCache = "dir";
  const gpu::DeviceOptions p = pinFramePool(o, kGraphCheckFramePool);
  EXPECT_EQ(p.budgets.frame, kGraphCheckFramePool);
  EXPECT_EQ(p.budgets.resident, 0u);
  EXPECT_EQ(p.budgets.derived, 0u);
  EXPECT_EQ(p.budgets.surface, 0u);
  EXPECT_TRUE(p.poison);
  EXPECT_EQ(p.pipelineCache, "dir");
  // An arm's own budgets, the frame's among them, are kept.
  gpu::DeviceOptions own;
  own.budgets.frame = 64 * KiB, own.budgets.resident = 1 * MiB, own.budgets.surface = 2 * MiB;
  const gpu::DeviceOptions q = pinFramePool(own, kGraphCheckFramePool);
  EXPECT_EQ(q.budgets.frame, 64 * KiB);
  EXPECT_EQ(q.budgets.resident, 1 * MiB);
  EXPECT_EQ(q.budgets.derived, 0u);
  EXPECT_EQ(q.budgets.surface, 2 * MiB);
}

// The helper every graph-check and graph-cost device starts from pins the frame pool, whatever the host's live budget:
// the mini's KosmicKrisp budget fell from 6.57 GB to 3.08 GB within a run, which halved is a pool of 1.54 GB.
TEST(FramePool, EveryDeviceOfTheHelperHasThePinnedPoolAndSaysSo) {
  ASSERT_EQ(::unsetenv(kFramePoolEnv), 0);  // before graphCheckFramePool's first read
  const gpu::DeviceOptions base = gpu::testkit::options();
  const gpu::DeviceOptions o = graphCheckOptions();
  EXPECT_EQ(o.budgets.frame, kGraphCheckFramePool);
  EXPECT_EQ(o.budgets.resident, base.budgets.resident);
  EXPECT_EQ(o.budgets.derived, base.budgets.derived);
  EXPECT_EQ(o.budgets.surface, base.budgets.surface);
  EXPECT_EQ(o.backend, base.backend);
  EXPECT_EQ(o.adapter, base.adapter);
  EXPECT_EQ(o.validation, base.validation);
  for (const gpu::DeviceClass cls : {gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore})
    for (const std::uint64_t budget : {std::uint64_t(6570) * 1000 * 1000, std::uint64_t(3080) * 1000 * 1000}) {
      SCOPED_TRACE(std::to_string(budget) + " bytes of live budget");
      auto pinned = device(cls, budget, graphCheckOptions());
      EXPECT_EQ(pinned->device().frameBudget().limit(), kGraphCheckFramePool);
      EXPECT_EQ(lineOf(pinned->device()), "[graph-check] frame pool 3221225472 bytes: pinned (kGraphCheckFramePool)\n");
      // An arm that names its own frame budget keeps it.
      gpu::DeviceOptions mine = graphCheckOptions();
      mine.budgets.frame = 64 * MiB;
      auto own = device(cls, budget, mine);
      EXPECT_EQ(own->device().frameBudget().limit(), 64 * MiB);
      EXPECT_EQ(lineOf(own->device()), "[graph-check] frame pool 67108864 bytes: the arm's own\n");
      // Unpinned, the pool is the host's: half its live budget.
      auto dflt = device(cls, budget, gpu::DeviceOptions{});
      EXPECT_EQ(dflt->device().frameBudget().limit(), budget / 2);
      EXPECT_EQ(lineOf(dflt->device()), "[graph-check] frame pool " + std::to_string(budget / 2) +
                                            " bytes: the device's default (half its memory budget)\n");
    }
}

// PLD_GRAPH_OPEN pins whatever options it is given, empty ones included, and keeps an arm's own frame budget: on the
// trace executor, through testkit's own open.
TEST(FramePool, AGraphOpenPinsWhateverItIsGiven) {
  ASSERT_EQ(::unsetenv(kFramePoolEnv), 0);
  ASSERT_EQ(::setenv("PALLADION_GPU_EXECUTOR", "trace-vulkan", 1), 0);
  {
    PLD_GRAPH_OPEN(d, {});
    EXPECT_EQ(d->frameBudget().limit(), kGraphCheckFramePool);
    EXPECT_EQ(d->options().budgets.frame, kGraphCheckFramePool);
    EXPECT_EQ(lineOf(*d), "[graph-check] frame pool 3221225472 bytes: pinned (kGraphCheckFramePool)\n");
  }
  {
    gpu::DeviceOptions own;
    own.budgets.frame = 64 * MiB;
    PLD_GRAPH_OPEN(d, own);
    EXPECT_EQ(d->frameBudget().limit(), 64 * MiB);
    EXPECT_EQ(lineOf(*d), "[graph-check] frame pool 67108864 bytes: the arm's own\n");
  }
  ASSERT_EQ(::unsetenv("PALLADION_GPU_EXECUTOR"), 0);
}

}  // namespace
}  // namespace palladion::graph::check
