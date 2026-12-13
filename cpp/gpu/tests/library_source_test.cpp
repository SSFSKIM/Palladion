// testkit::useMetallib's selection, on the trace device of each class (no GPU): where a module's library comes from.
// Bytes handed in before the module's first pipeline: the bytes; none: its text; handed in after: refused by name. The
// trace device makes no library; it asks the device's choice as the Metal backend's memo does when it makes one, and
// the choice is what this test reads, with the counters. Its "load" checks a metallib's magic only (trace.cpp); the
// load itself (-[MTLDevice newLibraryWithData:error:]) runs only on a Metal device.
#include "palladion/gpu/testkit.h"
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "../src/library_source.h"

#include <gtest/gtest.h>

#include <atomic>
#include <thread>
#include <vector>

namespace palladion::gpu {
namespace {

using Source = detail::LibrarySources::Source;

Source sourceOf(Device& d, const std::string& module) { return detail::backendOf(d).librarySources.source(module); }

const std::vector<uint8_t> kBytes{0x4d, 0x54, 0x4c, 0x42};  // stands for a metallib: the trace device reads none

TEST(Metallib, AppleTakesBytesGivenBeforeTheFirstPipelineAndTextOtherwise) {
    auto t = trace::TraceDevice::create(DeviceClass::AppleTile);
    Device& d = t->device();
    std::string why;
    ASSERT_TRUE(testkit::useMetallib(d, "given", kBytes, &why)) << why;
    ASSERT_TRUE(testkit::useMetallib(d, "drawn", kBytes, &why)) << why;
    EXPECT_EQ(sourceOf(d, "given"), Source::None) << "chosen before any pipeline of the module was asked for";

    ASSERT_TRUE(d.computePipeline({trace::module("given"), "main", "given"}));
    ASSERT_TRUE(d.computePipeline({trace::module("text"), "main", "text"}));
    RenderPipelineDesc r;
    r.module = trace::module("drawn"), r.vertex = "vs", r.fragment = "fs", r.label = "drawn";
    r.colors.push_back({Format::RGBA8Unorm});
    ASSERT_TRUE(d.renderPipeline(r));
    EXPECT_EQ(sourceOf(d, "given"), Source::Data);
    EXPECT_EQ(sourceOf(d, "drawn"), Source::Data) << "a render pipeline's module chooses as a compute one's does";
    EXPECT_EQ(sourceOf(d, "text"), Source::Text);

    // A second pipeline of the module keeps its source.
    ASSERT_TRUE(d.computePipeline({trace::module("given"), "main", "given again"}));
    EXPECT_EQ(sourceOf(d, "given"), Source::Data);
}

TEST(Metallib, BytesHandedInAfterTheModulesLibraryAreRefusedByName) {
    auto t = trace::TraceDevice::create(DeviceClass::AppleTile);
    Device& d = t->device();
    std::string why;
    ASSERT_TRUE(testkit::useMetallib(d, "given", kBytes, &why)) << why;
    ASSERT_TRUE(d.computePipeline({trace::module("given"), "main", "given"}));
    ASSERT_TRUE(d.computePipeline({trace::module("text"), "main", "text"}));

    EXPECT_FALSE(testkit::useMetallib(d, "text", kBytes, &why));
    EXPECT_NE(why.find("'text'"), std::string::npos) << why;
    EXPECT_EQ(sourceOf(d, "text"), Source::Text) << "a late refusal leaves the text path";
    EXPECT_FALSE(testkit::useMetallib(d, "given", kBytes, &why));
    EXPECT_NE(why.find("'given'"), std::string::npos) << why;
    EXPECT_FALSE(testkit::useMetallib(d, "given", kBytes)) << "refused with no reason asked for";
}

TEST(Metallib, NoBytesAreRefused) {
    auto t = trace::TraceDevice::create(DeviceClass::AppleTile);
    std::string why;
    EXPECT_FALSE(testkit::useMetallib(t->device(), "m", {}, &why));
    EXPECT_NE(why.find("'m'"), std::string::npos) << why;
    ASSERT_TRUE(t->device().computePipeline({trace::module("m"), "main", "m"}));
    EXPECT_EQ(sourceOf(t->device(), "m"), Source::Text);
}

TEST(Metallib, TheBytesAreTheDevicesOwn) {
    auto a = trace::TraceDevice::create(DeviceClass::AppleTile);
    auto b = trace::TraceDevice::create(DeviceClass::AppleTile);
    ASSERT_TRUE(testkit::useMetallib(a->device(), "m", kBytes));
    ASSERT_TRUE(b->device().computePipeline({trace::module("m"), "main", "m"}));
    EXPECT_EQ(sourceOf(b->device(), "m"), Source::Text) << "another device's bytes reached this one";
    ASSERT_TRUE(a->device().computePipeline({trace::module("m"), "main", "m"}));
    EXPECT_EQ(sourceOf(a->device(), "m"), Source::Data);
}

// A load that fails: the pipeline fails by the module's name, counted as a failed load and not as a front end, and the
// module's next pipeline loads again (never its text). Late bytes after the failure are refused: the source was fixed
// at the first pipeline asked for, not at a library made.
TEST(Metallib, ALoadThatFailsIsAnErrorByNameCountedAndNeverFallsBackToText) {
    auto t = trace::TraceDevice::create(DeviceClass::AppleTile);
    Device& d = t->device();
    ASSERT_TRUE(testkit::useMetallib(d, "bad", {1, 2, 3, 4}));
    EXPECT_FALSE(d.computePipeline({trace::module("bad"), "main", "bad"}));
    EXPECT_EQ(d.errorCount(), 1u) << "raised where a failed text compile is";
    testkit::CacheStats s = testkit::pipelineCacheStats(d);
    EXPECT_EQ(s.dataLoads, 1u);
    EXPECT_EQ(s.dataLoadFailures, 1u);
    EXPECT_EQ(s.frontEnds, 0u) << "the failed load fell back to the text";

    std::string error;
    EXPECT_FALSE(detail::backendOf(d).computePipeline({trace::module("bad"), "main", "again"}, error));
    EXPECT_NE(error.find("module 'bad': its metallib does not load"), std::string::npos) << error;
    s = testkit::pipelineCacheStats(d);
    EXPECT_EQ(s.dataLoads, 2u) << "the next pipeline did not load again";
    EXPECT_EQ(s.dataLoadFailures, 2u);
    EXPECT_EQ(s.frontEnds, 0u) << "a later pipeline fell back to the text";
    EXPECT_EQ(sourceOf(d, "bad"), Source::Data);

    std::string why;
    EXPECT_FALSE(testkit::useMetallib(d, "bad", kBytes, &why)) << "late bytes after a failed load were taken";
    EXPECT_NE(why.find("'bad'"), std::string::npos) << why;
}

// The counters tell the sources apart: one load per module that took bytes, one front end per module that took text,
// however many pipelines; a refused handing-in loads nothing.
TEST(Metallib, TheCountersTellLoadsFromFrontEnds) {
    auto t = trace::TraceDevice::create(DeviceClass::AppleTile);
    Device& d = t->device();
    ASSERT_TRUE(testkit::useMetallib(d, "a", kBytes));
    ASSERT_TRUE(testkit::useMetallib(d, "b", kBytes));
    for (const char* m : {"a", "b", "text"})
        for (int i = 0; i < 3; ++i) ASSERT_TRUE(d.computePipeline({trace::module(m), "main", m}));
    EXPECT_FALSE(testkit::useMetallib(d, "text", kBytes));
    EXPECT_FALSE(testkit::useMetallib(d, "empty", {}));
    const testkit::CacheStats s = testkit::pipelineCacheStats(d);
    EXPECT_EQ(s.dataLoads, 2u);
    EXPECT_EQ(s.dataLoadFailures, 0u);
    EXPECT_EQ(s.frontEnds, 1u);
    EXPECT_TRUE(testkit::noErrors(d));
}

TEST(Metallib, VulkanIgnoresTheBytes) {
    auto t = trace::TraceDevice::create(DeviceClass::VulkanCore);
    Device& d = t->device();
    std::string why;
    ASSERT_TRUE(testkit::useMetallib(d, "given", kBytes, &why)) << why;
    ASSERT_TRUE(d.computePipeline({trace::module("given"), "main", "given"}));
    EXPECT_EQ(sourceOf(d, "given"), Source::None) << "a Vulkan device chose a library source";
    EXPECT_TRUE(testkit::useMetallib(d, "given", kBytes, &why)) << "ignored, so never late: " << why;
    ASSERT_TRUE(testkit::useMetallib(d, "bad", {1, 2, 3, 4}));
    EXPECT_TRUE(d.computePipeline({trace::module("bad"), "main", "bad"})) << "a Vulkan device read the bytes";
    const testkit::CacheStats s = testkit::pipelineCacheStats(d);
    EXPECT_EQ(s.dataLoads, 0u);
    EXPECT_EQ(s.dataLoadFailures, 0u);
}

// Under threads, a handing-in and the module's first pipeline race: either the bytes were taken (accepted, and the
// module's source is the bytes) or refused (and its source is its text). Accepted with the text taken is the silent
// fallback the seam must not have.
TEST(Metallib, AHandingInRacingTheFirstPipelineIsTakenOrRefusedNeverDropped) {
    for (int round = 0; round < 200; ++round) {
        auto t = trace::TraceDevice::create(DeviceClass::AppleTile);
        Device& d = t->device();
        std::atomic<bool> go{false};
        bool accepted = false;
        std::thread giver([&] {
            while (!go.load()) std::this_thread::yield();
            accepted = testkit::useMetallib(d, "m", kBytes);
        });
        std::thread maker([&] {
            while (!go.load()) std::this_thread::yield();
            EXPECT_TRUE(d.computePipeline({trace::module("m"), "main", "m"}));
        });
        go = true;
        giver.join();
        maker.join();
        EXPECT_EQ(sourceOf(d, "m"), accepted ? Source::Data : Source::Text) << "round " << round;
    }
}

// Two makers of a module's first pipeline at once: one library, one load.
TEST(Metallib, TwoMakersAtOnceLoadOnce) {
    for (int round = 0; round < 200; ++round) {
        auto t = trace::TraceDevice::create(DeviceClass::AppleTile);
        Device& d = t->device();
        ASSERT_TRUE(testkit::useMetallib(d, "m", kBytes));
        std::atomic<bool> go{false};
        std::vector<std::thread> makers;
        for (int i = 0; i < 2; ++i)
            makers.emplace_back([&] {
                while (!go.load()) std::this_thread::yield();
                EXPECT_TRUE(d.computePipeline({trace::module("m"), "main", "m"}));
            });
        go = true;
        for (std::thread& m : makers) m.join();
        EXPECT_EQ(testkit::pipelineCacheStats(d).dataLoads, 1u) << "round " << round;
    }
}

}  // namespace
}  // namespace palladion::gpu
