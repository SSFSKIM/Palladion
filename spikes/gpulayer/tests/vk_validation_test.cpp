// What the Khronos validation layer can check of the GPU layer's Vulkan backend (spikes/gpulayer/notes/vulkan.md):
//
//  * Which hazards synchronisation validation sees when a barrier is missing. Each scenario is one list of two passes
//    run under SyncMode::DropPassBarriers (no barrier inside a list) and under Derived; the layer is live when the
//    copy-after-fill hazard is reported. Shader accesses through a pointer (buffer device address) or through the
//    global table (an update-after-bind, partially bound array) are outside what it tracks: those scenarios print what
//    it reported, and assert nothing.
//  * Whether GPU-assisted validation reports a read through a pointer just past an arena's end (PGL_VK_GPUAV=1 and
//    PGL_VK_GUARD=<bytes>, which leaves that much memory past each arena's buffer mapped but inside no buffer, so the
//    read faults nowhere). Skipped unless both are set.
//
// GPU work: the L4 only.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"

namespace palladion::gpu::shaders {
std::span<const uint8_t> vksmoke_spirv();
std::string_view vksmoke_msl();
std::span<const uint8_t> vksmoke_tex_spirv();
std::string_view vksmoke_tex_msl();
std::span<const uint8_t> vksmoke_gpu_sized_spirv();
std::string_view vksmoke_gpu_sized_msl();
}  // namespace palladion::gpu::shaders

namespace gpu = palladion::gpu;
namespace sh = palladion::gpu::shaders;

namespace {

struct AddPush {
    uint64_t src, dst;
    uint32_t n, add;
};

enum class Scenario { FillThenCopy, AddressWriteThenCopy, TableWriteThenCopy, FillThenAddressRead, AddressWriteThenIndirect };
const char* name(Scenario s) {
    switch (s) {
        case Scenario::FillThenCopy: return "fill, then copy (transfer -> transfer)";
        case Scenario::AddressWriteThenCopy: return "shader write by address, then copy";
        case Scenario::TableWriteThenCopy: return "storage write through the table, then copy of the texture";
        case Scenario::FillThenAddressRead: return "fill, then shader read by address";
        case Scenario::AddressWriteThenIndirect: return "shader write by address, then indirect dispatch reading it";
    }
    return "?";
}

struct Outcome {
    bool ran = false;
    uint32_t errors = 0;
    std::vector<std::string> messages;
};

Outcome run(Scenario sc, gpu::SyncMode mode) {
    Outcome out;
    std::mutex m;
    gpu::DeviceOptions o;
    o.sync = mode;
    o.validation = true;
    o.onError = [&](const char* msg) {
        std::lock_guard g(m);
        out.messages.emplace_back(msg);
    };
    auto dev = gpu::createDevice(gpu::Backend::Vulkan, o);
    if (!dev || !dev->caps().validation) return out;
    out.ran = true;
    constexpr uint32_t n = 4096;
    gpu::Arena* stream = dev->createArena({1u << 20, gpu::Memory::Stream, "v.stream"});
    gpu::Arena* scratch = dev->createArena({1u << 20, gpu::Memory::Scratch, "v.scratch"});
    gpu::Arena* readback = dev->createArena({1u << 20, gpu::Memory::Readback, "v.readback"});
    gpu::Region* a = dev->createRegion(scratch, 0, n * 4, "a");
    gpu::Region* b = dev->createRegion(scratch, 1u << 19, n * 4, "b");
    gpu::Region* r = dev->createRegion(readback, 0, 1u << 19, "r");
    auto rec = dev->createRecorder();
    gpu::CommandList* l = rec->begin(name(sc));
    gpu::ComputePipeline* add = dev->createComputePipeline({{sh::vksmoke_spirv(), sh::vksmoke_msl(), "csAdd", {64, 1, 1}}, "add"});
    switch (sc) {
        case Scenario::FillThenCopy:
            l->fill(a, 0, n * 4, 7);
            l->copy(a, 0, r, 0, n * 4);
            break;
        case Scenario::AddressWriteThenCopy: {
            const gpu::Use u[] = {{a, nullptr, gpu::Access::Overwrite}};
            gpu::ComputePass* p = l->beginCompute({u, "write a"});
            AddPush pu{stream->gpu, p->address(0), n, 1};
            p->dispatch(add, &pu, sizeof pu, n / 64);
            p->end();
            l->copy(a, 0, r, 0, n * 4);
            break;
        }
        case Scenario::TableWriteThenCopy: {
            gpu::Texture* t = dev->createTexture({gpu::Format::RGBA8Unorm, 64, 64, 1, gpu::kTexStorage | gpu::kTexCopySrc, "t"});
            gpu::ComputePipeline* fill =
                dev->createComputePipeline({{sh::vksmoke_tex_spirv(), sh::vksmoke_tex_msl(), "csFill", {8, 8, 1}}, "fill"});
            const gpu::Use u[] = {{nullptr, t, gpu::Access::Overwrite}};
            gpu::ComputePass* p = l->beginCompute({u, "fill t"});
            struct {
                uint64_t target;
                uint32_t size[2];
                uint32_t seed, pad;
            } pu{p->address(0), {64, 64}, 3, 0};
            p->dispatch(fill, &pu, sizeof pu, 8, 8);
            p->end();
            l->copy(t, r, 0, 256);
            break;
        }
        case Scenario::FillThenAddressRead: {
            l->fill(a, 0, n * 4, 7);
            const gpu::Use u[] = {{a, nullptr, gpu::Access::Read}, {b, nullptr, gpu::Access::Overwrite}};
            gpu::ComputePass* p = l->beginCompute({u, "b = a + 1"});
            AddPush pu{p->address(0), p->address(1), n, 1};
            p->dispatch(add, &pu, sizeof pu, n / 64);
            p->end();
            break;
        }
        case Scenario::AddressWriteThenIndirect: {
            gpu::ComputePipeline* args = dev->createComputePipeline(
                {{sh::vksmoke_gpu_sized_spirv(), sh::vksmoke_gpu_sized_msl(), "csWriteArgs", {1, 1, 1}}, "args"});
            {
                const gpu::Use u[] = {{a, nullptr, gpu::Access::Overwrite}};
                gpu::ComputePass* p = l->beginCompute({u, "args"});
                struct {
                    uint64_t args;
                    uint32_t groups, pad;
                } pu{p->address(0), 4, 0};
                p->dispatch(args, &pu, sizeof pu, 1);
                p->end();
            }
            const gpu::Use u[] = {{a, nullptr, gpu::Access::Read, gpu::kStageIndirect}, {b, nullptr, gpu::Access::Overwrite}};
            gpu::ComputePass* p = l->beginCompute({u, "indirect"});
            AddPush pu{stream->gpu, p->address(1), 256, 1};
            p->dispatchIndirect(add, &pu, sizeof pu, a, 0);
            p->end();
            break;
        }
    }
    l->end();
    gpu::CommandList* ls[] = {l};
    dev->wait(dev->submit(ls));
    out.errors = dev->errorCount();
    return out;
}

// The device's capability manifest, as the backend found it (notes/vulkan.md quotes it).
TEST(VulkanCaps, Manifest) {
    auto dev = gpu::createDevice(gpu::Backend::Vulkan, {});
    if (!dev) GTEST_SKIP() << "no Vulkan device";
    const gpu::Caps& c = dev->caps();
    std::printf("[ caps     ] adapter: %s\n[ caps     ] driver: %s\n", c.adapter.c_str(), c.driverVersion.c_str());
    std::printf("[ caps     ] timestamps %d, deviceLocalMapped %d (%llu bytes), descriptorHeap %d, unifiedImageLayouts %d, "
                "sampleCounts %u, subgroupSize %u, maxPushBytes %u\n",
                c.timestamps, c.deviceLocalMapped, (unsigned long long)c.deviceLocalMappedBytes, c.descriptorHeap,
                c.unifiedImageLayouts, c.sampleCounts, c.subgroupSize, c.maxPushBytes);
    for (const auto& [k, v] : c.manifest) std::printf("[ manifest ] %s: %s\n", k.c_str(), v.c_str());
    EXPECT_EQ(dev->errorCount(), 0u);
}

TEST(VulkanValidation, WhatSynchronisationValidationSees) {
    if (const char* g = std::getenv("PGL_VK_GPUAV"); g && std::strcmp(g, "1") == 0)
        GTEST_SKIP() << "PGL_VK_GPUAV=1 runs GPU-assisted validation in place of synchronisation validation";
    for (Scenario sc : {Scenario::FillThenCopy, Scenario::AddressWriteThenCopy, Scenario::TableWriteThenCopy,
                        Scenario::FillThenAddressRead, Scenario::AddressWriteThenIndirect}) {
        const Outcome derived = run(sc, gpu::SyncMode::Derived);
        if (!derived.ran) GTEST_SKIP() << "no Vulkan device with the validation layer";
        const Outcome dropped = run(sc, gpu::SyncMode::DropPassBarriers);
        std::printf("[ syncval  ] %-62s derived: %u reports; barrier dropped: %u reports\n", name(sc), derived.errors,
                    dropped.errors);
        for (const std::string& msg : dropped.messages) std::printf("             %.300s\n", msg.c_str());
        EXPECT_EQ(derived.errors, 0u) << name(sc);
        for (const std::string& msg : derived.messages) ADD_FAILURE() << msg;
        if (sc == Scenario::FillThenCopy) EXPECT_GT(dropped.errors, 0u) << "the layer reports nothing: is it live?";
    }
}

TEST(VulkanValidation, GpuAssistedAddressOutOfRange) {
    const char* gpuav = std::getenv("PGL_VK_GPUAV");
    const char* guard = std::getenv("PGL_VK_GUARD");
    if (!gpuav || std::strcmp(gpuav, "1") != 0 || !guard || std::strtoull(guard, nullptr, 10) < 65536)
        GTEST_SKIP() << "PGL_VK_GPUAV=1 and PGL_VK_GUARD>=65536 run it";
    for (bool past : {false, true}) {
        std::vector<std::string> messages;
        std::mutex m;
        gpu::DeviceOptions o;
        o.validation = true;
        o.onError = [&](const char* msg) {
            std::lock_guard g(m);
            messages.emplace_back(msg);
        };
        auto dev = gpu::createDevice(gpu::Backend::Vulkan, o);
        if (!dev || !dev->caps().validation) GTEST_SKIP() << "no Vulkan device with the validation layer";
        constexpr uint32_t n = 64;
        gpu::Arena* src = dev->createArena({1u << 16, gpu::Memory::Scratch, "src"});
        gpu::Arena* dst = dev->createArena({1u << 16, gpu::Memory::Scratch, "dst"});
        gpu::Region* out = dev->createRegion(dst, 0, n * 4, "out");
        gpu::ComputePipeline* add =
            dev->createComputePipeline({{sh::vksmoke_spirv(), sh::vksmoke_msl(), "csAdd", {64, 1, 1}}, "add"});
        auto rec = dev->createRecorder();
        gpu::CommandList* l = rec->begin("oob");
        const gpu::Use u[] = {{out, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, past ? "read just past the arena" : "read inside the arena"});
        // Past: the 64 words right after the source arena's last byte (its guard tail: mapped, inside no buffer).
        AddPush pu{src->gpu + (past ? src->desc.size : src->desc.size - n * 4), p->address(0), n, 1};
        p->dispatch(add, &pu, sizeof pu, 1);
        p->end();
        l->end();
        gpu::CommandList* ls[] = {l};
        dev->wait(dev->submit(ls));
        rec.reset();
        dev.reset();  // GPU-AV reports what the shader found at the latest when the device goes
        // GPU-AV's own notices at startup (settings it adjusts) are warnings too: only out-of-bounds reports count.
        size_t oob = 0;
        for (const std::string& msg : messages) {
            const bool hit = msg.find("Out of bounds") != std::string::npos;
            oob += hit;
            if (hit || !past) std::printf("             %.400s\n", msg.c_str());
        }
        std::printf("[ gpu-av   ] %-28s %zu out-of-bounds reports (%zu messages)\n",
                    past ? "read past the arena:" : "read inside the arena:", oob, messages.size());
        if (past)
            EXPECT_GT(oob, 0u) << "GPU-assisted validation did not report a read past the arena";
        else
            EXPECT_EQ(oob, 0u);
    }
}

}  // namespace
