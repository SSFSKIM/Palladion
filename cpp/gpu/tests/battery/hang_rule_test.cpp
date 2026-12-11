// The hang rule, kept by the device (gpu.h, Mutation; the plan's residue 29): a device made with a mutation on an Apple
// GPU (Metal, and KosmicKrisp) refuses a pipeline from a module without the mutation-safe mark, and a pass with a use
// at kStageIndirect of anything but a Stream slot (its recording is Refused at record). Elsewhere both are made.
// Nothing here is submitted.
#include "battery.h"

#include <cstdlib>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

TEST(HangRule, AMutatedDeviceOnAnAppleGpuRefusesUnmarkedModulesAndGpuWrittenArguments) {
    const char* v = std::getenv("PALLADION_GPU_MUTATIONS");
    if (!v || std::string(v) != "1") GTEST_SKIP() << "mutations need PALLADION_GPU_MUTATIONS=1 (run_battery.sh)";
    DeviceOptions o = testkit::options();
    o.mutation = Mutation::InList;
    PLD_GPU_OPEN(d, o);
    const bool apple = d->facts().appleGpu;
    EXPECT_EQ(apple, testkit::appleGpu());
    ASSERT_TRUE(shaders::basics()->mutationSafe && !shaders::unmarked()->mutationSafe);
    auto marked = d->computePipeline({shaders::basics(), "csWrite", "marked"});
    EXPECT_TRUE(marked);
    const uint64_t before = d->errorCount();
    auto unmarked = d->computePipeline({shaders::unmarked(), "csUnmarked", "unmarked"});
    EXPECT_EQ(!unmarked, apple) << "an unmarked module on a mutated device, appleGpu " << apple;
    EXPECT_EQ(d->errorCount() - before, apple ? 1u : 0u);

    auto args = d->computePipeline({shaders::differential(), "csArgs", "args"});
    ASSERT_TRUE(args);
    for (bool gpuWritten : {false, true}) {
        Builder b;
        const uint32_t A = gpuWritten ? b.scratch(256) : b.stream(256), out = b.scratch(1024);
        if (gpuWritten) b.compute({{A, W, kStageCompute}});
        const uint32_t p = b.compute({{A, R, kStageIndirect}, {out, W, kStageCompute}});
        const PassGraph g = b.build();
        auto f = testkit::admit(*d, g);
        ASSERT_TRUE(f);
        auto r = d->record(f, g);
        const bool refused = r->state() == RecordingState::Refused;
        EXPECT_EQ(refused, apple && gpuWritten) << (gpuWritten ? "GPU-written" : "CPU-written")
                                                << " indirect arguments on a mutated device, appleGpu " << apple << ": "
                                                << r->refusal();
        if (!refused) {
            List* l = r->list(0);
            for (uint32_t q = 0; q <= p; ++q) {
                PassEncoder* e = l->compute(q);
                ASSERT_TRUE(e) << r->refusal();
                e->end();
            }
        }
        r->drop();
        f->release();
    }
}

}  // namespace
}  // namespace palladion::gpu::battery
