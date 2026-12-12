// graph-check's arms on the trace device (a CPU test, in unit and unit-sanitize): every arm's graphs plan,
// instantiate, pass L5, record (lists on threads), submit and complete on each class with no refusal and no error, and
// their structure holds (the fused forms taken, the splits and cuts, the roots read back), so the structure is proved
// before a GPU sees it. The trace device runs no kernel: bytes are graph-check's.
#include <gtest/gtest.h>

#include "arms.h"
#include "palladion/gpu/trace.h"

namespace palladion::graph::check {
namespace {

class Trace : public ::testing::TestWithParam<gpu::DeviceClass> {
 protected:
  void SetUp() override {
    td_ = gpu::trace::TraceDevice::create(GetParam());
    std::string e;
    gpu::trace::TraceDevice* td = td_.get();
    auto x = make_exec(td->device(), false, [td] { td->completeAll(); }, &e);
    ASSERT_TRUE(x) << e;
    ex_ = std::move(*x);
  }
  void TearDown() override {
    EXPECT_EQ(td_->device().errorCount(), 0u);
    EXPECT_EQ(td_->badFrees(), 0u);
    EXPECT_EQ(td_->lifetimeViolations(), 0u) << td_->lastLifetimeViolation();
    ex_ = {};
  }
  std::unique_ptr<gpu::trace::TraceDevice> td_;
  Exec ex_;
};

TEST_P(Trace, Fusion) { fusion_arm(ex_); }
TEST_P(Trace, Insertion) { insertion_arm(ex_); }
TEST_P(Trace, IdentityGroup) { identity_arm(ex_); }
TEST_P(Trace, Roots) { roots_arm(ex_); }
TEST_P(Trace, EntityRule) { entity_arm(ex_); }
TEST_P(Trace, Tuning) { tuning_arm(ex_); }
// The trace device runs no kernel, so only the comparison that is never made prints: binary16 on vulkan_core.
TEST_P(Trace, HardwareRoundingRecorded) {
  const std::string report = hardware_rounding_record(ex_);
  if (GetParam() == gpu::DeviceClass::VulkanCore)
    EXPECT_EQ(report, "graph-check hardware rounding, binary16: not compared: no Float16 in the class's feature list\n");
  else
    EXPECT_EQ(report, "");
}
TEST_P(Trace, TheWholeJobRuns) { EXPECT_FALSE(job_captures(ex_).empty()); }

// A frame let go: after a run no frame memory stays charged, so no handle outlived it (the first part's third
// condition).
TEST_P(Trace, EachRunLetsItsFrameGo) {
  const std::uint64_t before = td_->device().frameBudget().used();
  for (const check::Run& r : job_runs()) {
    const Outcome o = execute(ex_, r);
    EXPECT_EQ(o.error, "");
    EXPECT_EQ(td_->device().frameBudget().used(), before) << r.name;
  }
}

INSTANTIATE_TEST_SUITE_P(Classes, Trace, ::testing::Values(gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore),
                         [](const auto& i) { return std::string(i.param == gpu::DeviceClass::AppleTile ? "apple_tile" : "vulkan_core"); });

}  // namespace
}  // namespace palladion::graph::check
