// The GPU layer's smoke and conformance tests, on whichever backend PGL_BACKEND names (vulkan | metal; default: the
// platform's native one). Every test runs under SyncMode::Derived and Oracle and must give the same bytes; the
// mutations are exercised in sync_mutation_test.cpp. GPU work: run on the mini (Metal) or the L4 (Vulkan) only.
#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <cstdlib>
#include <cstring>
#include <string>
#include <thread>
#include <vector>

#include "palladion/gpu/gpu.h"
#include "palladion/gpu/legacy.h"

namespace palladion::gpu::shaders {
std::span<const uint8_t> smoke_spirv();
std::string_view smoke_msl();
std::span<const uint8_t> smoke_tex_spirv();
std::string_view smoke_tex_msl();
std::span<const uint8_t> smoke_gpu_sized_spirv();
std::string_view smoke_gpu_sized_msl();
std::span<const uint8_t> smoke_legacy_spirv();
std::string_view smoke_legacy_msl();
}  // namespace palladion::gpu::shaders

namespace gpu = palladion::gpu;
namespace sh = palladion::gpu::shaders;

namespace {

gpu::Backend backend() {
    const char* b = std::getenv("PGL_BACKEND");
    if (b && std::string(b) == "metal") return gpu::Backend::Metal;
    if (b && std::string(b) == "vulkan") return gpu::Backend::Vulkan;
#ifdef __APPLE__
    return gpu::Backend::Metal;
#else
    return gpu::Backend::Vulkan;
#endif
}

class Layer : public ::testing::TestWithParam<gpu::SyncMode> {
protected:
    void SetUp() override {
        gpu::DeviceOptions o;
        o.sync = GetParam();
        o.validation = std::getenv("PGL_VALIDATION") && std::string(std::getenv("PGL_VALIDATION")) == "1";
        o.onError = [this](const char* m) {
            ++errors;
            std::fprintf(stderr, "gpu: %s\n", m);
        };
        dev = gpu::createDevice(backend(), o);
        if (!dev) GTEST_SKIP() << "no device";
        stream = dev->createArena({4u << 20, gpu::Memory::Stream, "smoke.stream"});
        scratch = dev->createArena({4u << 20, gpu::Memory::Scratch, "smoke.scratch"});
        readback = dev->createArena({4u << 20, gpu::Memory::Readback, "smoke.readback"});
        ASSERT_TRUE(stream && scratch && readback);
        ASSERT_NE(stream->cpu, nullptr);
        ASSERT_NE(readback->cpu, nullptr);
        ASSERT_EQ(scratch->cpu, nullptr);
        add = dev->createComputePipeline({{sh::smoke_spirv(), sh::smoke_msl(), "csAdd", {64, 1, 1}}, "smoke.add"});
        ASSERT_NE(add, nullptr);
    }
    void TearDown() override {
        if (!dev) return;
        dev->wait(dev->lastSubmitted());
        EXPECT_EQ(dev->errorCount(), 0u);
        EXPECT_EQ(errors.load(), 0);
    }

    struct AddPush {
        uint64_t src, dst;
        uint32_t n, add;
    };
    static_assert(sizeof(AddPush) == 24);

    std::unique_ptr<gpu::Device> dev;
    gpu::Arena *stream = nullptr, *scratch = nullptr, *readback = nullptr;
    gpu::ComputePipeline* add = nullptr;
    std::atomic<int> errors{0};
    std::vector<std::unique_ptr<gpu::Recorder>> recorders;  // a list's recorder outlives its submission
};

// One list: CPU words in Stream memory -> +1 into a Scratch region -> +2 into another -> copied to Readback.
TEST_P(Layer, PushedPointersAndIntraListOrder) {
    constexpr uint32_t n = 100000;
    auto* in = reinterpret_cast<uint32_t*>(stream->cpu);
    for (uint32_t i = 0; i < n; ++i) in[i] = i * 3u;
    gpu::Region* a = dev->createRegion(scratch, 0, n * 4, "a");
    gpu::Region* b = dev->createRegion(scratch, 1u << 20, n * 4, "b");
    gpu::Region* r = dev->createRegion(readback, 0, n * 4, "r");
    auto rec = dev->createRecorder();
    gpu::CommandList* l = rec->begin("smoke");
    {
        const gpu::Use u[] = {{a, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "a = in + 1"});
        AddPush pu{stream->gpu, p->address(0), n, 1};
        p->dispatch(add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
    }
    {
        const gpu::Use u[] = {{a, nullptr, gpu::Access::Read}, {b, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "b = a + 2"});
        AddPush pu{p->address(0), p->address(1), n, 2};
        p->dispatch(add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
    }
    l->copy(b, 0, r, 0, n * 4);
    l->end();
    gpu::CommandList* ls[] = {l};
    dev->wait(dev->submit(ls));
    const auto* out = reinterpret_cast<const uint32_t*>(r->cpu());
    for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(out[i], i * 3u + 3u) << i;
}

// Two lists recorded on two threads and submitted together: the second reads what the first wrote (a join).
TEST_P(Layer, ListsJoinInSubmissionOrder) {
    constexpr uint32_t n = 65536;
    auto* in = reinterpret_cast<uint32_t*>(stream->cpu);
    for (uint32_t i = 0; i < n; ++i) in[i] = i;
    gpu::Region* a = dev->createRegion(scratch, 0, n * 4, "a");
    gpu::Region* r = dev->createRegion(readback, 0, n * 4, "r");
    gpu::CommandList* lists[2] = {};
    std::thread t0([&] {
        auto rec = dev->createRecorder();
        gpu::CommandList* l = rec->begin("first");
        const gpu::Use u[] = {{a, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "a = in + 5"});
        AddPush pu{stream->gpu, p->address(0), n, 5};
        p->dispatch(add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
        l->end();
        lists[0] = l;
        recorders.push_back(std::move(rec));
    });
    t0.join();
    std::thread t1([&] {
        auto rec = dev->createRecorder();
        gpu::CommandList* l = rec->begin("second");
        const gpu::Use u[] = {{a, nullptr, gpu::Access::ReadWrite}};
        gpu::ComputePass* p = l->beginCompute({u, "a += 7"});
        AddPush pu{p->address(0), p->address(0), n, 7};
        p->dispatch(add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
        l->copy(a, 0, r, 0, n * 4);
        l->end();
        lists[1] = l;
        recorders.push_back(std::move(rec));
    });
    t1.join();
    dev->wait(dev->submit(lists));
    const auto* out = reinterpret_cast<const uint32_t*>(r->cpu());
    for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(out[i], i + 12u) << i;
}

// A later submission reads what an earlier, completed one wrote (completion is not visibility: a join).
TEST_P(Layer, ReadAfterCompletedWrite) {
    constexpr uint32_t n = 4096;
    auto* in = reinterpret_cast<uint32_t*>(stream->cpu);
    for (uint32_t i = 0; i < n; ++i) in[i] = 2 * i;
    gpu::Region* a = dev->createRegion(scratch, 0, n * 4, "a");
    gpu::Region* r = dev->createRegion(readback, 0, n * 4, "r");
    auto rec = dev->createRecorder();
    for (int round = 0; round < 3; ++round) {
        gpu::CommandList* l = rec->begin("write");
        const gpu::Use u[] = {{a, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "a = in + round"});
        AddPush pu{stream->gpu, p->address(0), n, uint32_t(round)};
        p->dispatch(add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
        l->end();
        gpu::CommandList* ls[] = {l};
        dev->wait(dev->submit(ls));
        gpu::CommandList* l2 = rec->begin("read");
        l2->copy(a, 0, r, 0, n * 4);
        l2->end();
        gpu::CommandList* ls2[] = {l2};
        dev->wait(dev->submit(ls2));
        const auto* out = reinterpret_cast<const uint32_t*>(r->cpu());
        for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(out[i], 2 * i + uint32_t(round)) << i;
    }
}

TEST_P(Layer, FillAndCopyFromStream) {
    constexpr uint32_t n = 1000;
    gpu::Region* a = dev->createRegion(scratch, 256, n * 4, "a");
    gpu::Region* r = dev->createRegion(readback, 0, n * 4, "r");
    auto* in = reinterpret_cast<uint32_t*>(stream->cpu + 4096);
    for (uint32_t i = 0; i < n / 2; ++i) in[i] = 0xABC00000u + i;
    auto rec = dev->createRecorder();
    gpu::CommandList* l = rec->begin("fill");
    l->fill(a, 0, n * 4, 0x01020304u);
    l->copy(stream, 4096, a, 0, (n / 2) * 4);  // the staged-upload form
    l->copy(a, 0, r, 0, n * 4);
    l->end();
    gpu::CommandList* ls[] = {l};
    dev->wait(dev->submit(ls));
    const auto* out = reinterpret_cast<const uint32_t*>(r->cpu());
    for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(out[i], i < n / 2 ? 0xABC00000u + i : 0x01020304u) << i;
}

// A storage texture written through its handle, read through its sampled handle, and copied to memory: both reads agree.
TEST_P(Layer, TextureHandles) {
    constexpr uint32_t W = 300, H = 170;
    gpu::Texture* t = dev->createTexture(
        {gpu::Format::RGBA8Unorm, W, H, 1, gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopySrc, "smoke.tex"});
    ASSERT_NE(t, nullptr);
    ASSERT_NE(t->storage, 0u);
    gpu::ComputePipeline* fill = dev->createComputePipeline({{sh::smoke_tex_spirv(), sh::smoke_tex_msl(), "csFill", {8, 8, 1}}, "fill"});
    gpu::ComputePipeline* read = dev->createComputePipeline({{sh::smoke_tex_spirv(), sh::smoke_tex_msl(), "csRead", {8, 8, 1}}, "read"});
    ASSERT_TRUE(fill && read);
    const uint32_t row = (W * 4 + 255) / 256 * 256;
    gpu::Region* viaCopy = dev->createRegion(readback, 0, uint64_t(row) * H, "copy");
    gpu::Region* viaShader = dev->createRegion(readback, 1u << 20, uint64_t(W) * H * 4, "shader");
    gpu::Region* tmp = dev->createRegion(scratch, 0, uint64_t(W) * H * 4, "tmp");
    auto rec = dev->createRecorder();
    gpu::CommandList* l = rec->begin("tex");
    {
        const gpu::Use u[] = {{nullptr, t, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "fill"});
        struct {
            uint64_t target;
            uint32_t size[2];
            uint32_t seed, pad;
        } pu{p->address(0), {W, H}, 17, 0};
        p->dispatch(fill, &pu, sizeof pu, (W + 7) / 8, (H + 7) / 8);
        p->end();
    }
    {
        const gpu::Use u[] = {{nullptr, t, gpu::Access::Read}, {tmp, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "read"});
        struct {
            uint64_t src, dst;
            uint32_t size[2];
        } pu{p->address(0), p->address(1), {W, H}};
        p->dispatch(read, &pu, sizeof pu, (W + 7) / 8, (H + 7) / 8);
        p->end();
    }
    l->copy(t, viaCopy, 0, row);
    l->copy(tmp, 0, viaShader, 0, uint64_t(W) * H * 4);
    l->end();
    gpu::CommandList* ls[] = {l};
    dev->wait(dev->submit(ls));
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x) {
            uint32_t c;
            std::memcpy(&c, viaCopy->cpu() + size_t(y) * row + x * 4, 4);
            const uint32_t s = reinterpret_cast<const uint32_t*>(viaShader->cpu())[y * W + x];
            const uint32_t v = (x * 7u + y * 13u + 17u) & 255u;
            ASSERT_EQ(c, v | ((x & 255u) << 8) | ((y & 255u) << 16) | (255u << 24)) << x << "," << y;
            ASSERT_EQ(c, s) << x << "," << y;
        }
    dev->destroy(t);
}

// Indirect dispatch whose group count a kernel wrote, and a bump allocator whose overflow the CPU reads at completion.
TEST_P(Layer, GpuSizedWork) {
    gpu::ComputePipeline* args = dev->createComputePipeline(
        {{sh::smoke_gpu_sized_spirv(), sh::smoke_gpu_sized_msl(), "csWriteArgs", {1, 1, 1}}, "args"});
    gpu::ComputePipeline* bump = dev->createComputePipeline(
        {{sh::smoke_gpu_sized_spirv(), sh::smoke_gpu_sized_msl(), "csBump", {64, 1, 1}}, "bump"});
    ASSERT_TRUE(args && bump);
    constexpr uint32_t n = 64 * 37;
    gpu::Region* argr = dev->createRegion(scratch, 0, 16, "args");
    gpu::Region* out = dev->createRegion(scratch, 4096, n * 4, "out");
    gpu::Region* r = dev->createRegion(readback, 0, n * 4, "r");
    auto* in = reinterpret_cast<uint32_t*>(stream->cpu);
    for (uint32_t i = 0; i < n; ++i) in[i] = i;
    auto rec = dev->createRecorder();
    gpu::CommandList* l = rec->begin("indirect");
    {
        const gpu::Use u[] = {{argr, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "write args"});
        struct {
            uint64_t args;
            uint32_t groups, pad;
        } pu{p->address(0), n / 64, 0};
        p->dispatch(args, &pu, sizeof pu, 1);
        p->end();
    }
    {
        const gpu::Use u[] = {{argr, nullptr, gpu::Access::Read, gpu::kStageIndirect}, {out, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "indirect add"});
        AddPush pu{stream->gpu, p->address(1), n, 9};
        p->dispatchIndirect(add, &pu, sizeof pu, argr, 0);
        p->end();
    }
    l->copy(out, 0, r, 0, n * 4);
    l->end();
    gpu::CommandList* ls[] = {l};
    dev->wait(dev->submit(ls));
    for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(reinterpret_cast<const uint32_t*>(r->cpu())[i], i + 9u) << i;

    // The bump: 1000 threads x 3 words into 2000 words overflows; into 4000 does not.
    for (uint32_t capacity : {2000u, 4000u}) {
        gpu::Region* state = dev->createRegion(readback, 1u << 20, 16, "bump.state");
        gpu::Region* data = dev->createRegion(scratch, 1u << 20, capacity * 4, "bump.data");
        auto* s = reinterpret_cast<gpu::GpuBumpState*>(state->cpu());
        *s = {0, capacity, 0, 0};
        gpu::CommandList* lb = rec->begin("bump");
        const gpu::Use u[] = {{state, nullptr, gpu::Access::ReadWrite}, {data, nullptr, gpu::Access::Write}};
        gpu::ComputePass* p = lb->beginCompute({u, "bump"});
        struct {
            uint64_t state, data;
            uint32_t perThread, threads;
        } pu{p->address(0), p->address(1), 3, 1000};
        p->dispatch(bump, &pu, sizeof pu, (1000 + 63) / 64);
        p->end();
        lb->end();
        gpu::CommandList* lbs[] = {lb};
        dev->wait(dev->submit(lbs));
        EXPECT_EQ(s->overflowed != 0, capacity < 3000) << capacity;
        EXPECT_EQ(s->next, 3000u);
        dev->destroy(state);
        dev->destroy(data);
    }
}

// Lists recorded on many threads at once, submitted in one call and in several: every result is right.
TEST_P(Layer, ManyRecordersManyLists) {
    constexpr uint32_t threads = 8, n = 8192;
    auto* in = reinterpret_cast<uint32_t*>(stream->cpu);
    for (uint32_t i = 0; i < n; ++i) in[i] = i;
    std::vector<gpu::Region*> outs, rbs;
    for (uint32_t k = 0; k < threads; ++k) {
        outs.push_back(dev->createRegion(scratch, uint64_t(k) * n * 4, n * 4, "out"));
        rbs.push_back(dev->createRegion(readback, uint64_t(k) * n * 4, n * 4, "rb"));
    }
    std::vector<gpu::CommandList*> lists(threads);
    std::vector<std::unique_ptr<gpu::Recorder>> recs(threads);
    std::vector<std::thread> ts;
    for (uint32_t k = 0; k < threads; ++k)
        ts.emplace_back([&, k] {
            recs[k] = dev->createRecorder();
            gpu::CommandList* l = recs[k]->begin("worker");
            const gpu::Use u[] = {{outs[k], nullptr, gpu::Access::Overwrite}};
            gpu::ComputePass* p = l->beginCompute({u, "add k"});
            AddPush pu{stream->gpu, p->address(0), n, k};
            p->dispatch(add, &pu, sizeof pu, (n + 63) / 64);
            p->end();
            l->copy(outs[k], 0, rbs[k], 0, n * 4);
            l->end();
            lists[k] = l;
        });
    for (auto& t : ts) t.join();
    dev->wait(dev->submit(std::span<gpu::CommandList* const>(lists.data(), 4)));
    dev->wait(dev->submit(std::span<gpu::CommandList* const>(lists.data() + 4, 4)));
    for (uint32_t k = 0; k < threads; ++k)
        for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(reinterpret_cast<const uint32_t*>(rbs[k]->cpu())[i], i + k) << k << " " << i;
}

// Completion: notifications arrive in serial order with the outcome; gpuTime brackets each submission.
TEST_P(Layer, CompletionAndGpuTime) {
    constexpr uint32_t n = 1u << 18;
    gpu::Region* a = dev->createRegion(scratch, 0, n * 4, "a");
    auto rec = dev->createRecorder();
    std::vector<gpu::SubmitSerial> serials;
    std::vector<gpu::SubmitSerial> seen;
    std::mutex m;
    for (int k = 0; k < 6; ++k) {
        gpu::CommandList* l = rec->begin("timed");
        const gpu::Use u[] = {{a, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "work"});
        AddPush pu{stream->gpu, p->address(0), n, uint32_t(k)};
        p->dispatch(add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
        l->end();
        gpu::CommandList* ls[] = {l};
        const gpu::SubmitSerial s = dev->submit(ls);
        serials.push_back(s);
        dev->notifyCompleted(s, [&, s](gpu::SubmitOutcome o) {
            std::lock_guard<std::mutex> g(m);
            EXPECT_EQ(o, gpu::SubmitOutcome::Completed);
            seen.push_back(s);
        });
    }
    dev->wait(serials.back());
    for (gpu::SubmitSerial s : serials) EXPECT_TRUE(dev->completed(s));
    for (int spin = 0; spin < 1000; ++spin) {
        {
            std::lock_guard<std::mutex> g(m);
            if (seen.size() == serials.size()) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    std::lock_guard<std::mutex> g(m);
    EXPECT_EQ(seen, serials);
    if (dev->caps().timestamps) {
        uint64_t a0 = 0, a1 = 0;
        EXPECT_TRUE(dev->gpuTime(serials.back(), a0, a1));
        EXPECT_GT(a1, a0);
    }
}

// A staged upload (a copy from Stream bytes into a Resident region) in one list, then a read of that region by its
// address in the next list: the join is the only barrier between the copy's transfer write and the shader's read.
// Many rounds with changing data, half submitted together and half apart, every result checked (a third-party report
// of stale data after an address-based copy on NVIDIA sits on this edge).
TEST_P(Layer, StagedCopyThenReadByAddress) {
    constexpr uint32_t n = 16384, rounds = 64;  // 64 KiB a round: the fixture's 4 MiB arenas hold every round's bytes
    gpu::Arena* resident = dev->createArena({uint64_t(rounds) * n * 4, gpu::Memory::Resident, "staged.resident"});
    ASSERT_NE(resident, nullptr);
    auto copier = dev->createRecorder(), reader = dev->createRecorder();
    std::vector<gpu::SubmitSerial> serials;
    std::vector<gpu::Region*> rbs;
    for (uint32_t r = 0; r < rounds; ++r) {
        const uint64_t at = uint64_t(r) * n * 4;
        auto* in = reinterpret_cast<uint32_t*>(stream->cpu + at);
        for (uint32_t i = 0; i < n; ++i) in[i] = (i * 2654435761u) ^ (r * 40503u + 7u);
        gpu::Region* res = dev->createRegion(resident, at, n * 4, "staged");
        res->ownership = gpu::Ownership::Resident;  // written once (by this round's copy), then only read
        gpu::Region* out = dev->createRegion(scratch, at, n * 4, "out");
        gpu::Region* rb = dev->createRegion(readback, at, n * 4, "rb");
        rbs.push_back(rb);
        gpu::CommandList* up = copier->begin("upload");
        up->copy(stream, at, res, 0, n * 4);
        up->end();
        gpu::CommandList* rd = reader->begin("read by address");
        const gpu::Use u[] = {{res, nullptr, gpu::Access::Read}, {out, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = rd->beginCompute({u, "out = staged + r"});
        AddPush pu{p->address(0), p->address(1), n, r};
        p->dispatch(add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
        rd->copy(out, 0, rb, 0, n * 4);
        rd->end();
        if (r % 2 == 0) {
            gpu::CommandList* both[] = {up, rd};
            serials.push_back(dev->submit(both));
        } else {
            gpu::CommandList* first[] = {up};
            dev->submit(first);
            gpu::CommandList* second[] = {rd};
            serials.push_back(dev->submit(second));
        }
    }
    dev->wait(serials.back());
    for (uint32_t r = 0; r < rounds; ++r) {
        const auto* got = reinterpret_cast<const uint32_t*>(rbs[r]->cpu());
        for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(got[i], ((i * 2654435761u) ^ (r * 40503u + 7u)) + r) << r << " " << i;
    }
}

// Today's binding model on the layer (legacy.h): a ParameterBlock module, groups made per dispatch.
TEST_P(Layer, LegacyGroups) {
    using namespace gpu::legacy;
    const Kind kinds[] = {Kind::Uniform, Kind::StorageRead, Kind::StorageWrite};
    const Group groups[] = {{kinds}};
    gpu::ComputePipeline* p = binder(*dev).createComputePipeline(
        {{sh::smoke_legacy_spirv(), sh::smoke_legacy_msl(), "csLegacyAdd", {64, 1, 1}}, groups, "legacy"});
    ASSERT_NE(p, nullptr);
    constexpr uint32_t n = 5000;
    auto* in = reinterpret_cast<uint32_t*>(stream->cpu);
    for (uint32_t i = 0; i < n; ++i) in[i] = i;
    uint32_t uni[4] = {n, 11, 0, 0};
    std::memcpy(stream->cpu + 65536, uni, sizeof uni);
    gpu::Region* out = dev->createRegion(scratch, 0, n * 4, "out");
    gpu::Region* r = dev->createRegion(readback, 0, n * 4, "r");
    auto rec = dev->createRecorder();
    gpu::CommandList* l = rec->begin("legacy");
    const gpu::Use u[] = {{out, nullptr, gpu::Access::Overwrite}};
    gpu::ComputePass* pass = l->beginCompute({u, "legacy add"});
    const Entry g0[] = {{stream, 65536, 16}, {stream, 0, n * 4}, {scratch, 0, n * 4}};
    const std::span<const Entry> gs[] = {g0};
    binder(*dev).dispatch(*pass, p, gs, (n + 63) / 64);
    pass->end();
    l->copy(out, 0, r, 0, n * 4);
    l->end();
    gpu::CommandList* ls[] = {l};
    dev->wait(dev->submit(ls));
    for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(reinterpret_cast<const uint32_t*>(r->cpu())[i], i + 11u) << i;
}

INSTANTIATE_TEST_SUITE_P(Sync, Layer, ::testing::Values(gpu::SyncMode::Derived, gpu::SyncMode::Oracle),
                         [](const auto& i) { return i.param == gpu::SyncMode::Derived ? "Derived" : "Oracle"; });

}  // namespace
