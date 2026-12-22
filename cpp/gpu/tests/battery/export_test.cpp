// Encoder surfaces another API reads (export.h; NX5): what a frame writes into an exportable surface is what CUDA reads
// through its own mapping of the memory, and no frame writes the surface again while CUDA holds it. CUDA stands where
// NVENC does, so the case needs an NVIDIA GPU and says so where there is none; the refusals run on every executor.
#include "flow.h"

#include "palladion/gpu/export.h"

#include <unistd.h>

#if PLD_GPU_BATTERY_CUDA
#include <ffnvcodec/dynlink_loader.h>
#endif

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;

PlaneDesc linear(uint64_t bytes) {
    PlaneDesc p;
    p.kind = SlotKind::Bytes, p.bytes = bytes;
    return p;
}

TEST(Export, ARefusedSurfaceSaysWhy) {
    PLD_GPU_OPEN(d, testkit::options());
    PlaneDesc texture;
    texture.kind = SlotKind::Texture;
    texture.texture.format = Format::R8Unorm, texture.texture.width = texture.texture.height = 16;
    texture.texture.usage = kTexStorage;
    const bool can = exportFacts(*d).surfaces;
    EXPECT_EQ((d->facts().encoderInterop & kInteropNvenc) != 0, can && d->facts().vendorId == 0x10DE);
    struct Bad {
        std::vector<PlaneDesc> planes;
        const char* why;
    };
    for (const Bad& b : {Bad{{linear(256), texture}, "plane 1: only linear memory is exported, and it is a texture"},
                         Bad{{linear(0)}, "plane 0: only linear memory is exported, and it has no bytes"},
                         Bad{{}, "has no planes"}}) {
        const ExportableSurface x = exportableSurface(*d, b.planes, "bad");
        EXPECT_FALSE(x.surface);
        EXPECT_TRUE(x.refused.never());
        EXPECT_NE(x.what.find(can ? b.why : "this device exports no memory"), std::string::npos) << x.what;
    }
    if (!can) return;
    const ExportableSurface x = exportableSurface(*d, {linear(1024)}, "good");
    ASSERT_TRUE(x.surface) << x.what;
    const ExportedPlane none = exportFd(*x.surface, 1);
    EXPECT_EQ(none.fd, -1);
    EXPECT_NE(none.what.find("'good' plane 1"), std::string::npos) << none.what;
}

// A graph that writes one exportable surface of `n` words whole and hands it off, and the frames that run it.
struct Writer {
    Device& d;
    uint32_t n;
    std::shared_ptr<Pipeline> write;
    PassGraph g;
    uint32_t slot = 0;
    Writer(Device& d, Kernels& k, uint32_t n) : d(d), n(n), write(k.compute(shaders::basics(), "csWrite")) {
        Builder b;
        SlotDecl sd;
        sd.own = Ownership::EncoderSurface, sd.kind = SlotKind::Bytes, sd.bytes = uint64_t(n) * 4;
        slot = b.add(sd);
        b.compute({{slot, W, kStageCompute}});
        b.handOff({slot});
        g = b.build();
        EXPECT_EQ(validate(g), "");
    }
    Admission admit(const std::shared_ptr<Surface>& s) {
        Reservation need = d.need(g);
        need.surfaces = {s};
        return d.admit(d.frameBudget(), need);
    }
    // csWrite's words for `salt` into `s`, given to its consumer once they are written.
    void frame(const std::shared_ptr<Surface>& s, uint32_t salt) {
        Admission a = admit(s);
        ASSERT_TRUE(a.frame) << a.what;
        Bindings bind;
        bind.slots.resize(g.slots.size());
        bind.slots[slot].surface = s;
        auto r = d.record(a.frame, g, bind);
        ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        const Serial at = recordAndSubmit(d, r, g, 0, *a.frame, [&](List& l, uint32_t p, Frame&) {
            if (p == 1) return l.handOff(p);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush w;
            w.dst = e->address(0), w.n = n, w.salt = salt;
            e->dispatch(write.get(), &w, sizeof w, (n + 63) / 64);
            e->end();
            return true;
        });
        ASSERT_NE(at, 0u) << r->refusal();
        ASSERT_EQ(outcomeOf(d, at), Outcome::Completed);
        EXPECT_TRUE(s->give());
        a.frame->release();
    }
};

// Every executor that exports (lavapipe with it): the hand-off's release to the outside, frame after frame with no
// transfer back, raises nothing under validation, and a surface its consumer holds admits no frame.
TEST(Export, AnExportedSurfaceIsWrittenGivenAndWrittenAgainOnlyOnceReleased) {
    PLD_GPU_OPEN(d, testkit::options());
    if (!exportFacts(*d).surfaces) GTEST_SKIP() << "this device exports no memory";
    Kernels k(*d);
    constexpr uint32_t kN = 4096;
    Writer w(*d, k, kN);
    ExportableSurface x = exportableSurface(*d, {linear(uint64_t(kN) * 4)}, "ring");
    ASSERT_TRUE(x.surface) << x.what;
    const ExportedPlane one = exportFd(*x.surface, 0), two = exportFd(*x.surface, 0);
    ASSERT_GE(one.fd, 0) << one.what;
    ASSERT_GE(two.fd, 0) << two.what;
    EXPECT_NE(one.fd, two.fd);
    EXPECT_GE(one.allocationBytes, uint64_t(kN) * 4);
    ::close(one.fd), ::close(two.fd);
    for (uint32_t i = 0; i < 4; ++i) {
        ASSERT_NO_FATAL_FAILURE(w.frame(x.surface, i));
        EXPECT_FALSE(w.admit(x.surface).frame);
        EXPECT_TRUE(x.surface->released());
    }
    EXPECT_EQ(d->errorCount(), 0u);
}

#if PLD_GPU_BATTERY_CUDA
// The CUDA device of the layer's card, with one context current on this thread.
struct Cuda {
    CudaFunctions* f = nullptr;
    CUcontext ctx = nullptr;
    std::string why;
    explicit Cuda(const std::array<uint8_t, 16>& uuid) {
        if (cuda_load_functions(&f, nullptr) < 0) {
            why = "no libcuda.so.1";
            return;
        }
        int n = 0;
        if (f->cuInit(0) != CUDA_SUCCESS || f->cuDeviceGetCount(&n) != CUDA_SUCCESS) {
            why = "CUDA does not start";
            return;
        }
        for (int i = 0; i < n; ++i) {
            CUdevice dev = 0;
            CUuuid u;
            if (f->cuDeviceGet(&dev, i) != CUDA_SUCCESS || f->cuDeviceGetUuid(&u, dev) != CUDA_SUCCESS) continue;
            if (std::memcmp(u.bytes, uuid.data(), uuid.size()) != 0) continue;
            if (f->cuCtxCreate(&ctx, 0, dev) != CUDA_SUCCESS) why = "cuCtxCreate failed";
            return;
        }
        why = "no CUDA device has the layer's UUID";
    }
    ~Cuda() {
        if (ctx) f->cuCtxDestroy(ctx);
        if (f) cuda_free_functions(&f);
    }
};

// One exported plane as CUDA maps it.
struct Mapped {
    Cuda& c;
    CUexternalMemory memory = nullptr;
    CUdeviceptr at = 0;
    Mapped(Cuda& c, const ExportedPlane& p, uint64_t bytes) : c(c) {
        CUDA_EXTERNAL_MEMORY_HANDLE_DESC h{};
        h.type = CU_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD;
        h.handle.fd = p.fd;
        h.size = p.allocationBytes;
        h.flags = p.dedicated ? 0x1 /* CUDA_EXTERNAL_MEMORY_DEDICATED */ : 0;
        if (c.f->cuImportExternalMemory(&memory, &h) != CUDA_SUCCESS) {
            ::close(p.fd);
            return;
        }
        CUDA_EXTERNAL_MEMORY_BUFFER_DESC b{};
        b.size = bytes;
        if (c.f->cuExternalMemoryGetMappedBuffer(&at, memory, &b) != CUDA_SUCCESS) at = 0;
    }
    ~Mapped() {
        if (at) c.f->cuMemFree(at);
        if (memory) c.f->cuDestroyExternalMemory(memory);
    }
    std::vector<uint32_t> read(uint32_t n) const {
        std::vector<uint32_t> v(n);
        if (c.f->cuMemcpyDtoH(v.data(), at, uint64_t(n) * 4) != CUDA_SUCCESS) v.clear();
        return v;
    }
};

TEST(Export, CudaReadsTheFramesBytesAndNoFrameWritesASurfaceItHolds) {
    PLD_GPU_OPEN(d, testkit::options());
    if (!(d->facts().encoderInterop & kInteropNvenc)) GTEST_SKIP() << "not an NVIDIA device that exports memory";
    Kernels k(*d);
    // A 1080p NV12 frame's words, so a page or a tail left behind would show.
    constexpr uint32_t kN = 2048 * 1080 * 3 / 2 / 4;
    Writer w(*d, k, kN);
    Cuda cuda(exportFacts(*d).deviceUuid);
    ASSERT_TRUE(cuda.why.empty()) << cuda.why;
    std::vector<std::shared_ptr<Surface>> ring;
    std::vector<std::unique_ptr<Mapped>> maps;
    for (int i = 0; i < 2; ++i) {
        ExportableSurface x = exportableSurface(*d, {linear(uint64_t(kN) * 4)}, "ring " + std::to_string(i));
        ASSERT_TRUE(x.surface) << x.what;
        const ExportedPlane p = exportFd(*x.surface, 0);
        ASSERT_GE(p.fd, 0) << p.what;
        // The surface budget is charged the plane; the driver holds the allocation.
        std::printf("[gpu-battery] export: plane %llu bytes, allocation %llu\n", (unsigned long long)(uint64_t(kN) * 4),
                    (unsigned long long)p.allocationBytes);
        maps.push_back(std::make_unique<Mapped>(cuda, p, uint64_t(kN) * 4));
        ASSERT_TRUE(maps.back()->at) << "CUDA did not map the exported memory";
        ring.push_back(std::move(x.surface));
    }
    for (uint32_t round = 0; round < 8; ++round) {
        const size_t i = round % 2;
        ASSERT_NO_FATAL_FAILURE(w.frame(ring[i], 100 + round));
        // Held by CUDA: no frame can be admitted to write it, and the other surface's frames leave it alone.
        EXPECT_FALSE(w.admit(ring[i]).frame);
        ASSERT_NO_FATAL_FAILURE(w.frame(ring[1 - i], 200 + round));
        EXPECT_TRUE(maps[i]->read(kN) == written(kN, 100 + round)) << "round " << round;
        EXPECT_TRUE(maps[1 - i]->read(kN) == written(kN, 200 + round)) << "round " << round;
        for (auto& s : ring) EXPECT_TRUE(s->released());
    }
    // The control: a consumer that says "released" before it has read finds the next frame's bytes.
    ASSERT_NO_FATAL_FAILURE(w.frame(ring[0], 300));
    EXPECT_TRUE(ring[0]->released());
    ASSERT_NO_FATAL_FAILURE(w.frame(ring[0], 301));
    EXPECT_FALSE(maps[0]->read(kN) == written(kN, 300));
    EXPECT_TRUE(maps[0]->read(kN) == written(kN, 301));
    EXPECT_TRUE(ring[0]->released());
}
#else
TEST(Export, CudaReadsTheFramesBytesAndNoFrameWritesASurfaceItHolds) {
    GTEST_SKIP() << "built without nv-codec-headers";
}
#endif

}  // namespace
}  // namespace palladion::gpu::battery
