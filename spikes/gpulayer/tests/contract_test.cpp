// Whether each backend's compiler fuses a*b+c into one rounding, as emitted and with contraction pinned off
// (contract.slang). Fusion of kernels may only cross float arithmetic on a backend that passes the pinned case
// (design 4.12, condition 4). GPU work: the mini or the L4 only.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
#include <string>

#include "palladion/gpu/gpu.h"

namespace palladion::gpu::shaders {
std::span<const uint8_t> contract_spirv();
std::string_view contract_msl();
std::span<const uint8_t> contract_nc_spirv();
std::string_view contract_nc_msl();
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

// One rounding per operation, whatever the host compiler's own contraction setting.
float unfused(float a, float b, float c) {
    volatile float p = a * b;
    return p + c;
}

TEST(Contraction, PinnedOffGivesOneRoundingPerOperation) {
    gpu::DeviceOptions o;
    o.onError = [](const char* m) { std::fprintf(stderr, "gpu: %s\n", m); };
    auto dev = gpu::createDevice(backend(), o);
    if (!dev) GTEST_SKIP() << "no device";
    constexpr uint32_t n = 1u << 20;
    gpu::Arena* in = dev->createArena({3ull * n * 4, gpu::Memory::Stream, "contract.in"});
    gpu::Arena* scratch = dev->createArena({4ull * n * 4, gpu::Memory::Scratch, "contract.out"});
    gpu::Arena* rb = dev->createArena({4ull * n * 4, gpu::Memory::Readback, "contract.rb"});
    std::mt19937 rng(20261210);
    std::uniform_real_distribution<float> u(0.0f, 1.0f);
    float* a = reinterpret_cast<float*>(in->cpu);
    float *b = a + n, *c = b + n;
    for (uint32_t i = 0; i < n; ++i) a[i] = u(rng), b[i] = u(rng), c[i] = u(rng);
    struct Push {
        uint64_t a, b, c, mad, over;
        uint32_t n, pad;
    };
    gpu::ComputePipeline* pipes[2] = {
        dev->createComputePipeline({{sh::contract_spirv(), sh::contract_msl(), "csContract", {64, 1, 1}}, "as emitted"}),
        dev->createComputePipeline(
            {{sh::contract_nc_spirv(), sh::contract_nc_msl(), "csContract", {64, 1, 1}}, "contraction off"})};
    gpu::Region* out = dev->createRegion(scratch, 0, 4ull * n * 4, "out");
    gpu::Region* back = dev->createRegion(rb, 0, 4ull * n * 4, "back");
    auto rec = dev->createRecorder();
    gpu::CommandList* l = rec->begin("contract");
    for (int k = 0; k < 2; ++k) {
        const gpu::Use us[] = {{out, nullptr, gpu::Access::Write}};
        gpu::ComputePass* p = l->beginCompute({us, "contract"});
        const uint64_t o0 = p->address(0) + uint64_t(k) * 2 * n * 4;
        Push pu{in->gpu, in->gpu + n * 4ull, in->gpu + 2ull * n * 4, o0, o0 + n * 4ull, n, 0};
        p->dispatch(pipes[k], &pu, sizeof pu, n / 64);
        p->end();
    }
    l->copy(out, 0, back, 0, 4ull * n * 4);
    l->end();
    gpu::CommandList* ls[] = {l};
    dev->wait(dev->submit(ls));
    const float* r = reinterpret_cast<const float*>(back->cpu());
    for (int k = 0; k < 2; ++k) {
        const float* mad = r + uint64_t(k) * 2 * n;
        const float* over = mad + n;
        uint32_t differ[2] = {0, 0}, fused[2] = {0, 0}, unf[2] = {0, 0}, neither[2] = {0, 0};
        for (uint32_t i = 0; i < n; ++i) {
            const float q = 1.0f - a[i];
            const float uf[2] = {unfused(a[i], b[i], c[i]), unfused(q, b[i], c[i])};
            const float fu[2] = {std::fmaf(a[i], b[i], c[i]), std::fmaf(q, b[i], c[i])};
            const float g[2] = {mad[i], over[i]};
            for (int e = 0; e < 2; ++e) {
                if (uf[e] == fu[e]) continue;
                ++differ[e];
                if (std::memcmp(&g[e], &uf[e], 4) == 0) ++unf[e];
                else if (std::memcmp(&g[e], &fu[e], 4) == 0) ++fused[e];
                else ++neither[e];
            }
        }
        for (int e = 0; e < 2; ++e)
            std::printf("%s %-16s %s: of %u inputs where one rounding and two differ: unfused %u, fused %u, neither %u\n",
                        gpu::backendName(backend()), k ? "contraction off" : "as emitted", e ? "c + (1 - a) * b" : "a * b + c",
                        differ[e], unf[e], fused[e], neither[e]);
        if (k == 1)
            for (int e = 0; e < 2; ++e) EXPECT_EQ(unf[e], differ[e]) << "contraction is not off on this backend";
    }
    EXPECT_EQ(dev->errorCount(), 0u);
}

}  // namespace
