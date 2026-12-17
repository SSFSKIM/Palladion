// The hang rule, kept by the device (gpu.h, Mutation; the plan's residue 29): a device made with a mutation on any
// executor refuses a pass with a use at kStageIndirect of anything but a Stream slot (its recording is Refused at
// record); on an Apple GPU (Metal, and KosmicKrisp) it also refuses a pipeline from a module without the mutation-safe
// mark and a Native pass its recording call does not declare mutation-safe, which elsewhere are made.
// Nothing here is submitted.
#include "battery.h"

#include <cstdlib>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

TEST(HangRule, AMutatedDeviceRefusesGpuWrittenArgumentsEverywhereAndUnmarkedModulesOnAnAppleGpu) {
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
        if (!gpuWritten) ASSERT_FALSE(f->stream(g.slots[A].key, 256).bytes.empty()) << "the stream region handed out";
        auto r = d->record(f, g);
        const bool refused = r->state() == RecordingState::Refused;
        EXPECT_EQ(refused, gpuWritten) << (gpuWritten ? "GPU-written" : "CPU-written")
                                       << " indirect arguments on a mutated device, appleGpu " << apple << ": "
                                       << r->refusal();
        // The refusal this case means to show, and no other.
        if (refused)
            EXPECT_NE(r->refusal().find("indirect arguments come only from a Stream slot"), std::string::npos)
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

// A Native pass's commands are the caller's, which no module mark covers: on a mutated device on an Apple GPU it is
// refused unless its recording call declares it mutation-safe. Opened and ended with nothing recorded in it.
TEST(HangRule, AMutatedDeviceOnAnAppleGpuRefusesANativePassNotDeclaredMutationSafe) {
    const char* v = std::getenv("PALLADION_GPU_MUTATIONS");
    if (!v || std::string(v) != "1") GTEST_SKIP() << "mutations need PALLADION_GPU_MUTATIONS=1 (run_battery.sh)";
    DeviceOptions o = testkit::options();
    o.mutation = Mutation::InList;
    PLD_GPU_OPEN(d, o);
    const bool apple = d->facts().appleGpu;
    for (NativeSafety safety : {NativeSafety::Undeclared, NativeSafety::MutationSafe}) {
        Builder b;
        const uint32_t s = b.scratch(256);
        b.pass(PassKind::Native, {{s, W, kStageCompute}});
        const PassGraph g = b.build();
        auto f = testkit::admit(*d, g);
        ASSERT_TRUE(f);
        auto r = d->record(f, g);
        const uint64_t before = d->errorCount();
        PassEncoder* e = r->list(0)->native(0, safety);
        const bool refused = apple && safety == NativeSafety::Undeclared;
        EXPECT_EQ(e == nullptr, refused) << "a Native pass " << (refused ? "not declared" : "declared")
                                         << " mutation-safe on a mutated device, appleGpu " << apple << ": "
                                         << r->refusal();
        EXPECT_EQ(d->errorCount() - before, refused ? 1u : 0u);
        if (e) {
            EXPECT_TRUE(e->native()) << "the backend's encoder";
            e->end();
        }
        r->drop();
        f->release();
    }
}

}  // namespace
}  // namespace palladion::gpu::battery
