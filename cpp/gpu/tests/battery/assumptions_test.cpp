// The symbolic checker's named assumptions about the APIs (tests/sync_model.h), each with a case that would fail on
// this GPU if the assumption were false there (C12's writer's binding for M2):
//  - M5 (Metal) and V5 (Vulkan): a frame's first use of recycled frame-local memory, a write after a write the host
//    saw complete, needs no visibility operation between: the derivation records none, and the new write must be all
//    that is read. If this fails on the mini, the fix (a producer barrier at a frame's first use of recycled memory)
//    is a change to NX4's derivation and goes to the design's writer.
//  - M6 (Metal): a host read after completion sees the GPU's writes to shared storage, with no operation between.
//  - V7 (Vulkan): a host read after completion sees them behind the segment's host dependency (HOST stage, HOST_READ);
//    that the dependency is needed is the specification's, and cannot be shown by its absence on coherent memory.
#include "battery.h"

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

// Frames one after another over the same memory: each writes the slot whole (its first use, no dependency before it),
// reads it back through a copy, and is released once the host saw it complete. The next frame's slot must be the same
// memory for the case to say anything.
TEST(Assumptions, RecycledMemoryNeedsNoVisibilityOperation) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    constexpr uint32_t n = 1u << 20;  // 4 MiB: more than any cache keeps
    Builder b;
    const uint32_t S = b.scratch(n * 4), RB = b.readback(n * 4);
    b.compute({{S, W, kStageCompute}});
    b.copy(S, RB);
    const PassGraph g = b.build();
    uint64_t previous = 0;
    uint32_t recycled = 0, frames = 40;
    for (uint32_t frame = 0; frame < frames; ++frame) {
        uint64_t address = 0;
        auto out = runGraph(*d, g, [&](List& l, uint32_t p, Frame&) {
            if (p == 1) return l.copy(p, 0, 0, n * 4);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            address = e->address(0);
            WritePush w;
            w.dst = address, w.n = n, w.salt = frame * 977;
            e->dispatch(write.get(), &w, sizeof w, n / 64);
            e->end();
            return true;
        }, {RB});
        ASSERT_EQ(out.size(), 1u);
        const auto v = words(out[0]);
        for (uint32_t i = 0; i < n; ++i)
            ASSERT_EQ(v[i], mix(i, 0, frame * 977, i)) << "frame " << frame << ", word " << i
                                                     << ": the recycled memory's earlier write was not ordered before "
                                                        "this frame's (" << (d->facts().backend == Backend::Metal ? "M5" : "V5")
                                                     << " false here: a change to NX4's derivation, for the design's writer)";
        recycled += address == previous;
        previous = address;
    }
    std::printf("[gpu-battery] %s: %u of %u frames reused the previous frame's memory\n", testkit::executor().c_str(),
                recycled, frames - 1);
    EXPECT_GT(recycled, 0u) << "no frame reused memory: the case says nothing";
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A kernel writes a Readback slot directly; the host reads it after completion, many times over fresh values.
TEST(Assumptions, HostReadsGpuWritesAfterCompletion) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(write);
    constexpr uint32_t n = 1u << 20;
    Builder b;
    const uint32_t RB = b.readback(n * 4);
    b.compute({{RB, W, kStageCompute}});
    const PassGraph g = b.build();
    for (uint32_t frame = 0; frame < 20; ++frame) {
        auto out = runGraph(*d, g, [&](List& l, uint32_t p, Frame&) {
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush w;
            w.dst = e->address(0), w.n = n, w.salt = frame * 31 + 7;
            e->dispatch(write.get(), &w, sizeof w, n / 64);
            e->end();
            return true;
        }, {RB});
        ASSERT_EQ(out.size(), 1u);
        const auto v = words(out[0]);
        for (uint32_t i = 0; i < n; ++i)
            ASSERT_EQ(v[i], mix(i, 0, frame * 31 + 7, i)) << "frame " << frame << ", word " << i << " ("
                                                          << (d->facts().backend == Backend::Metal ? "M6" : "V7") << ")";
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
