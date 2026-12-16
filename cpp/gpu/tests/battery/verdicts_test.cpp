// The battery's verdicts on the CPU (battery/verdicts.h), each branch from the figures a device gave: the L40S's
// (driver 570.211.01, gate run 20261215-054340) and the L4's (615.71.10).
#include "verdicts.h"

#include <gtest/gtest.h>

namespace palladion::gpu::battery {
namespace {

ArmCounts inList(uint32_t pair, uint32_t seeds) {
    ArmCounts a;
    a.pair = pair, a.runs = 8, a.seeds = seeds, a.n = 16;
    return a;
}
ArmCounts earlierList(uint32_t pair, uint32_t seeds, uint32_t constructed, uint32_t fresh) {
    ArmCounts a = inList(pair, seeds);
    a.earlierList = true, a.constructed = constructed, a.k = 4, a.fresh = fresh;
    return a;
}

// The fixed form, character for character: M7's closing greps it.
TEST(MutationArm, TheL40SLinesInTheFixedForm) {
    EXPECT_EQ(armLine(inList(2, 3), Carrier::Device, "vulkan", "NVIDIA L40S", "570.211.01"),
              "[gpu-battery] mutation-arm in-list: carried by device; pair 2 of 8, seeds 3 of 16, constructed -, "
              "fresh -; vulkan (NVIDIA L40S, driver 570.211.01)");
    EXPECT_EQ(armLine(earlierList(0, 0, 0, 0), Carrier::Witness, "vulkan", "NVIDIA L40S", "570.211.01"),
              "[gpu-battery] mutation-arm earlier-list: carried by witness; pair 0 of 8, seeds 0 of 16, constructed 0 "
              "of 4, fresh 0 of 16; vulkan (NVIDIA L40S, driver 570.211.01)");
}

// The witness carries an arm only where the battery ran it and it passed: undetected with the witness not standing is
// carried by nothing (the arm fails), and a device that detects needs no witness.
TEST(MutationArm, TheWitnessCarriesOnlyWhereItRanAndPassed) {
    EXPECT_EQ(carrier(earlierList(0, 0, 0, 16), true), Carrier::Witness);
    EXPECT_EQ(carrier(earlierList(0, 0, 0, 16), false), Carrier::None);
    EXPECT_EQ(carrier(inList(8, 0), false), Carrier::None);
    EXPECT_EQ(carrier(inList(0, 3), false), Carrier::Device);
    EXPECT_EQ(carrier(earlierList(0, 0, 1, 0), false), Carrier::Device);
}

// An executor whose manifest excludes the earlier-list workload (leadingBarrier) runs no device trials: the arm goes
// through the checked witness, and every count prints "-" (ruled 2026-12-15).
TEST(MutationArm, AnArmWithNoDeviceTrialsPrintsNoCounts) {
    ArmCounts a;
    a.earlierList = true, a.trials = false;
    EXPECT_FALSE(deviceDetects(a));
    EXPECT_EQ(carrier(a, true), Carrier::Witness);
    EXPECT_EQ(carrier(a, false), Carrier::None);
    EXPECT_EQ(armLine(a, Carrier::Witness, "lavapipe", "llvmpipe (LLVM 17.0.6, 256 bits)", "23.2.1"),
              "[gpu-battery] mutation-arm earlier-list: carried by witness; pair -, seeds -, constructed -, fresh -; "
              "lavapipe (llvmpipe (LLVM 17.0.6, 256 bits), driver 23.2.1)");
}

TEST(MutationArm, EachArmIsDetectedByItsOwnMeasure) {
    // In-list: a fixed seed of the generator, the pair alone not.
    EXPECT_TRUE(deviceDetects(inList(0, 1)));
    EXPECT_FALSE(deviceDetects(inList(8, 0)));
    // Earlier-list: any pair, seeded or constructed; the seeds on new devices are measured, never detection.
    EXPECT_TRUE(deviceDetects(earlierList(1, 0, 0, 0)));
    EXPECT_TRUE(deviceDetects(earlierList(0, 1, 0, 0)));
    EXPECT_TRUE(deviceDetects(earlierList(0, 0, 1, 0)));
    EXPECT_FALSE(deviceDetects(earlierList(0, 0, 0, 16)));
    EXPECT_STREQ(armWitness(inList(0, 0)), kInListWitness);
    EXPECT_STREQ(armWitness(earlierList(0, 0, 0, 0)), kEarlierListWitness);
}

// ---- The pipeline cache ---------------------------------------------------------------------------------------------

CacheProcess proc(uint64_t hits, uint64_t misses, double driverMs) {
    CacheProcess p;
    p.hits = hits, p.misses = misses, p.driverMs = driverMs;
    return p;
}
// Vulkan's report of the cache it opened with: `bytes` read from the file and offered, accepted or refused.
CacheProcess loaded(CacheProcess p, uint64_t bytes, bool accepted = true) {
    p.initialReported = true, p.initialAccepted = accepted && bytes, p.initialBytes = bytes;
    p.initialHeldBytes = p.initialAccepted ? bytes : 0;
    p.dirBytes = 70000, p.dirFiles = 1;
    return p;
}
// The figures of one run: process 1 (no file yet), the cache-off process, processes 2 and 3.
std::array<CacheProcess, 4> vulkanRun(CacheProcess p1, CacheProcess off, CacheProcess p2, CacheProcess p3) {
    p1.initialReported = true, p1.dirBytes = 70000, p1.dirFiles = 1;
    off.initialReported = true, off.dirBytes = 70000, off.dirFiles = 1;
    return {p1, p2, p3, off};
}

TEST(PipelineCacheVerdict, TheL4sHitsPass) {
    const auto v = cacheVerdict(
        vulkanRun(proc(0, 5, 40.1), proc(0, 5, 7.9), loaded(proc(5, 0, 0.9), 70000), loaded(proc(5, 0, 0.9), 70000)));
    EXPECT_TRUE(v.failures.empty()) << (v.failures.empty() ? "" : v.failures[0]);
    EXPECT_EQ(v.skip, "");
}

TEST(PipelineCacheVerdict, TheL40SNoHitsWithTheFileAcceptedIsAReportedSkip) {
    const auto v = cacheVerdict(vulkanRun(proc(0, 5, 45.70), proc(0, 5, 8.23), loaded(proc(0, 5, 0.96), 71234),
                                          loaded(proc(0, 5, 0.94), 71234)));
    EXPECT_TRUE(v.failures.empty()) << (v.failures.empty() ? "" : v.failures[0]);
    EXPECT_EQ(v.skip, "the driver reports no application-cache hits; loaded 71234 bytes; driver time p1 45.70 ms, "
                      "cache-off 8.23 ms, p2 0.96 ms");
}

TEST(PipelineCacheVerdict, ARefusedOrMissingFileFailsWhateverTheHits) {
    // Refused by the driver in process 2 or 3: a failure, never the skip.
    for (int which : {1, 2}) {
        auto run = vulkanRun(proc(0, 5, 45.7), proc(0, 5, 8.2), loaded(proc(0, 5, 9.0), 71234),
                             loaded(proc(0, 5, 9.0), 71234));
        run[size_t(which)] = loaded(run[size_t(which)], 71234, false);
        const auto v = cacheVerdict(run);
        EXPECT_FALSE(v.failures.empty()) << "process " << which + 1 << " refused";
        EXPECT_EQ(v.skip, "");
    }
    // No file after process 1, so nothing loaded after it: a failure, with or without hits.
    auto run = vulkanRun(proc(0, 5, 45.7), proc(0, 5, 8.2), loaded(proc(5, 0, 1.0), 0), loaded(proc(5, 0, 1.0), 0));
    run[0].dirBytes = 0, run[0].dirFiles = 0;
    auto v = cacheVerdict(run);
    EXPECT_GE(v.failures.size(), 2u);
    EXPECT_EQ(v.skip, "");
    // A file of no bytes is no file.
    run[0].dirFiles = 1;
    v = cacheVerdict(run);
    EXPECT_FALSE(v.failures.empty());
    // And with no feedback at all, a refused file is still a failure, not the feedback skip.
    run = vulkanRun(proc(0, 0, 0), proc(0, 0, 0), loaded(proc(0, 0, 0), 71234, false), loaded(proc(0, 0, 0), 71234));
    v = cacheVerdict(run);
    EXPECT_FALSE(v.failures.empty());
}

// The driver made the cache from the file and kept none of it: the reloaded cache holds the header alone. Refused,
// whatever the backend's own flag says: with no hits that would otherwise be the reported skip.
TEST(PipelineCacheVerdict, AReloadThatHoldsOnlyTheHeaderIsRefused) {
    for (int which : {1, 2}) {
        auto run = vulkanRun(proc(0, 5, 45.7), proc(0, 5, 8.2), loaded(proc(0, 5, 9.0), 71234),
                             loaded(proc(0, 5, 9.0), 71234));
        run[size_t(which)].initialHeldBytes = kVulkanPipelineCacheHeaderBytes;
        const auto v = cacheVerdict(run);
        ASSERT_FALSE(v.failures.empty()) << "process " << which + 1 << " held the header alone";
        EXPECT_NE(v.failures[0].find("held 32 bytes of 71234 loaded"), std::string::npos) << v.failures[0];
        EXPECT_EQ(v.skip, "");
    }
    // One byte past the header is data kept.
    auto run = vulkanRun(proc(0, 5, 45.7), proc(0, 5, 8.2), loaded(proc(0, 5, 0.96), 71234),
                         loaded(proc(0, 5, 0.94), 71234));
    run[1].initialHeldBytes = run[2].initialHeldBytes = kVulkanPipelineCacheHeaderBytes + 1;
    const auto v = cacheVerdict(run);
    EXPECT_TRUE(v.failures.empty()) << (v.failures.empty() ? "" : v.failures[0]);
    EXPECT_NE(v.skip, "");
}

TEST(PipelineCacheVerdict, HitsWithMissesOrALostHitStillFail) {
    // Hits in process 2 but not in 3 is not "hits 0 in every process": the rewrite lost them.
    auto v = cacheVerdict(
        vulkanRun(proc(0, 5, 40), proc(0, 5, 8), loaded(proc(5, 0, 1), 70000), loaded(proc(0, 5, 1), 70000)));
    EXPECT_FALSE(v.failures.empty());
    EXPECT_EQ(v.skip, "");
    v = cacheVerdict(
        vulkanRun(proc(0, 5, 40), proc(0, 5, 8), loaded(proc(3, 2, 1), 70000), loaded(proc(3, 2, 1), 70000)));
    EXPECT_FALSE(v.failures.empty());
    // The cache-off process finding pipelines fails beside a skip.
    v = cacheVerdict(
        vulkanRun(proc(0, 5, 40), proc(1, 4, 8), loaded(proc(0, 5, 1), 70000), loaded(proc(0, 5, 1), 70000)));
    EXPECT_FALSE(v.failures.empty());
}

// On Vulkan the one skip is hits 0 in every process, after the acceptance check: no feedback at all takes it with the
// ruled line, not the earlier no-feedback reason.
TEST(PipelineCacheVerdict, NoFeedbackOnVulkanIsTheRuledSkip) {
    const auto v = cacheVerdict(
        vulkanRun(proc(0, 0, 0), proc(0, 0, 0), loaded(proc(0, 0, 0), 70000), loaded(proc(0, 0, 0), 70000)));
    EXPECT_TRUE(v.failures.empty()) << (v.failures.empty() ? "" : v.failures[0]);
    EXPECT_EQ(v.skip, "the driver reports no application-cache hits; loaded 70000 bytes; driver time p1 0.00 ms, "
                      "cache-off 0.00 ms, p2 0.00 ms");
}

// A hit in the third process alone, the first two reporting nothing: not hits 0 in every process, so no skip; the
// second process found nothing, which fails.
TEST(PipelineCacheVerdict, AHitInTheThirdProcessAloneIsNoSkipOnVulkan) {
    const auto v = cacheVerdict(
        vulkanRun(proc(0, 0, 0), proc(0, 0, 0), loaded(proc(0, 0, 0), 70000), loaded(proc(1, 0, 0.5), 70000)));
    EXPECT_FALSE(v.failures.empty());
    EXPECT_EQ(v.skip, "");
}

// Metal keeps the earlier no-feedback skip (it reports no initial data).
TEST(PipelineCacheVerdict, NoFeedbackWithoutTheInitialReportIsTheEarlierSkip) {
    const std::array<CacheProcess, 4> metal{proc(0, 0, 0), proc(0, 0, 0), proc(0, 0, 0), proc(0, 0, 0)};
    const auto v = cacheVerdict(metal);
    EXPECT_TRUE(v.failures.empty());
    EXPECT_EQ(v.skip, "the driver reports no pipeline creation feedback (VK_PIPELINE_CREATION_FEEDBACK_VALID_BIT)");
}

// A backend that reports no initial data (Metal, the trace device) keeps the rule it had: no file is read, and hits 0
// in every process fails.
TEST(PipelineCacheVerdict, ABackendWithoutTheInitialReportKeepsTheEarlierRule) {
    std::array<CacheProcess, 4> metal{proc(0, 5, 0), proc(5, 0, 0), proc(5, 0, 0), proc(0, 5, 0)};
    auto v = cacheVerdict(metal);
    EXPECT_TRUE(v.failures.empty());
    EXPECT_EQ(v.skip, "");
    metal = {proc(0, 5, 0), proc(0, 5, 0), proc(0, 5, 0), proc(0, 5, 0)};
    v = cacheVerdict(metal);
    EXPECT_FALSE(v.failures.empty());
    EXPECT_EQ(v.skip, "");
}

}  // namespace
}  // namespace palladion::gpu::battery
