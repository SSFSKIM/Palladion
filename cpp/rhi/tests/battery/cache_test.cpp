// The pipeline cache and pipeline creation off the render thread (K2.c): a device finds in the cache the pipelines an
// earlier device created, pipelines are created on worker threads, and neither changes a frame.
#include "battery.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <unistd.h>

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>
#include <vector>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

// One device's frame: a gradient written by compute and two flat quads drawn over a cleared target, from pipelines
// created on `threads` worker threads (0: on this thread). `extra` adds a pipeline the earlier rounds did not create.
struct Round {
    std::vector<uint8_t> gradient, quads;
    PipelineCacheStats stats;
    bool ok = false;
};

Round render(const std::string& cacheDir, uint32_t threads, bool extra) {
    Round out;
    DeviceOptions o;
    o.pipelineCache = cacheDir.c_str();
    std::unique_ptr<Device> d = makeDevice(o);
    if (!d) return out;
    constexpr uint32_t W = 32, H = 16;
    ShaderModule* basics = createShaderModule(*d, sh::basics());
    ShaderModule* bias = createShaderModule(*d, sh::bias());
    BindGroupLayout* cl[] = {createBindGroupLayout(*d, sh::basics(), 0), createBindGroupLayout(*d, sh::basics(), 1)};
    BindGroupLayout* bl = createBindGroupLayout(*d, sh::bias(), 0);
    const ColorTargetState rgba = colorTarget(Format::RGBA8Unorm), rgba16 = colorTarget(Format::RGBA16Float);
    auto quadPipeline = [&](const ColorTargetState* ct, CullMode cull, const char* label) {
        RenderPipelineDesc pd;
        pd.vertex = {bias, "vsQuad"};
        pd.fragment = {bias, "fsFlat"};
        pd.bindGroupLayouts = std::span<BindGroupLayout* const>(&bl, 1);
        pd.colorTargets = std::span<const ColorTargetState>(ct, 1);
        pd.cullMode = cull;
        pd.label = label;
        return d->createRenderPipeline(pd);
    };
    auto computePipeline = [&](const char* entry) {
        ComputePipelineDesc cd;
        cd.compute = {basics, entry};
        cd.bindGroupLayouts = cl;  // the entry points' Metal code declares both of basics' groups
        cd.label = entry;
        return d->createComputePipeline(cd);
    };
    ComputePipeline *gradient = nullptr, *squares = nullptr;
    RenderPipeline *quad = nullptr, *quadBack = nullptr, *quad16 = nullptr;
    std::vector<std::function<void()>> jobs = {
        [&] { gradient = computePipeline("csGradient"); },
        [&] { squares = computePipeline("csSquares"); },
        [&] { quad = quadPipeline(&rgba, CullMode::None, "quad"); },
        [&] { quadBack = quadPipeline(&rgba, CullMode::Back, "quad-cull"); },
    };
    if (extra) jobs.push_back([&] { quad16 = quadPipeline(&rgba16, CullMode::None, "quad-rgba16f"); });
    if (threads) {
        std::vector<std::thread> pool;
        for (uint32_t t = 0; t < threads; ++t)
            pool.emplace_back([&, t] {
                for (size_t j = t; j < jobs.size(); j += threads) jobs[j]();
            });
        for (auto& t : pool) t.join();
    } else {
        for (auto& j : jobs) j();
    }
    out.stats = d->pipelineCacheStats();

    const uint32_t u[4] = {W, H, 0, 0};
    Buffer* ubo = d->createBuffer({16, kBufUniform | kBufCopyDst, "u"});
    d->writeBuffer(ubo, 0, u, 16);
    Texture* image = d->createTexture({Format::RGBA8Unorm, W, H, 1, kTexStorage | kTexCopySrc, "gradient"});
    Buffer* values = d->createBuffer({256 * 4, kBufStorage, "values"});
    BindGroupEntry ce[] = {bindBuffer(0, ubo), bindTexture(1, image), bindBuffer(2, values)};
    BindGroup* cg = d->createBindGroup({cl[0], ce, "compute"});
    const float a[12] = {1, 0.5f, 0, 1, -1, -1, 0.5f, 0.5f, 0.5f, 0, 0, 0};
    const float b[12] = {0, 0.25f, 1, 1, -0.5f, -0.5f, 1, 1, 0.5f, 0, 0, 0};
    Buffer* ua = d->createBuffer({48, kBufUniform | kBufCopyDst, "quad-a"});
    Buffer* ub = d->createBuffer({48, kBufUniform | kBufCopyDst, "quad-b"});
    d->writeBuffer(ua, 0, a, 48);
    d->writeBuffer(ub, 0, b, 48);
    BindGroupEntry ea[] = {bindBuffer(0, ua)}, eb[] = {bindBuffer(0, ub)};
    BindGroup* ga = d->createBindGroup({bl, ea, "quad-a"});
    BindGroup* gb = d->createBindGroup({bl, eb, "quad-b"});
    Texture* target = d->createTexture({Format::RGBA8Unorm, W, H, 1, kTexRenderAttachment | kTexCopySrc, "quads"});
    Buffer* rg = d->createBuffer({256 * H, kBufReadback | kBufCopyDst, "gradient-read"});
    Buffer* rq = d->createBuffer({256 * H, kBufReadback | kBufCopyDst, "quads-read"});
    if (gradient && squares && quad && quadBack && (!extra || quad16) && cg && ga && gb) {
        CommandEncoder* enc = d->beginCommands();
        BindGroup* cgs[] = {cg};
        ComputePass* c = enc->beginComputePass({cgs, "gradient"});
        c->setPipeline(gradient);
        c->setBindGroup(0, cg);
        c->dispatch(W / 8, H / 8);
        c->setPipeline(squares);
        c->setBindGroup(0, cg);
        c->dispatch(4, 1);
        c->end();
        ColorAttachment ca;
        ca.texture = target;
        BindGroup* qgs[] = {ga, gb};
        RenderPassDesc rp;
        rp.color = std::span<const ColorAttachment>(&ca, 1);
        rp.bindGroups = qgs;
        rp.label = "quads";
        RenderPass* r = enc->beginRenderPass(rp);
        r->setPipeline(quad);
        r->setBindGroup(0, ga);
        r->draw(6, 1, 0, 0);
        r->setPipeline(quadBack);
        r->setBindGroup(0, gb);
        r->draw(6, 1, 0, 0);
        r->end();
        enc->copyTextureToBuffer(image, rg, 0, 256);
        enc->copyTextureToBuffer(target, rq, 0, 256);
        d->wait(d->submit(enc));
        auto copy = [&](Buffer* rb, std::vector<uint8_t>& v) {
            const auto* p = static_cast<const uint8_t*>(d->mapRead(rb));
            for (uint32_t y = 0; y < H; ++y) v.insert(v.end(), p + y * 256, p + y * 256 + W * 4);
        };
        copy(rg, out.gradient);
        copy(rq, out.quads);
        out.ok = d->errorCount() == 0;
    }
    for (BindGroup* g : {cg, ga, gb}) d->destroy(g);
    for (Buffer* x : {ubo, values, ua, ub, rg, rq}) d->destroy(x);
    for (Texture* t : {image, target}) d->destroy(t);
    for (ComputePipeline* p : {gradient, squares}) d->destroy(p);
    for (RenderPipeline* p : {quad, quadBack, quad16})
        if (p) d->destroy(p);
    for (BindGroupLayout* l : cl) d->destroy(l);
    d->destroy(bl);
    d->destroy(basics);
    d->destroy(bias);
    return out;  // on Metal the device writes the cache as it is destroyed
}

class PipelineCache : public Case {};

TEST_F(PipelineCache, PipelinesComeFromTheCacheAndFromWorkerThreadsWithTheSameFrames) {
    const std::string dir =
        (std::filesystem::temp_directory_path() / ("pld-battery-cache-" + std::to_string(getpid()))).string();
    std::filesystem::remove_all(dir);
    std::filesystem::create_directories(dir);
    const Round cold = render(dir, 0, false);  // compiles four pipelines and writes the cache
    const Round warm = render(dir, 4, false);  // finds them, on four worker threads
    const Round mixed = render(dir, 2, true);  // finds four, compiles a fifth
    const Round full = render(dir, 0, true);   // finds all five: the cache kept what it found
    const Round none = render("", 3, false);   // no cache
    // Vulkan keeps each in a file of its own, so that no other device's go when one writes. Of two that are damaged neither
    // reaches the driver: they are compiled, without an error, and are there again for the next.
    std::vector<std::filesystem::path> files;
    Round hurt, healed;
    if (dev().caps().backend == Backend::Vulkan) {
        for (const auto& e : std::filesystem::recursive_directory_iterator(dir))
            if (e.is_regular_file()) files.push_back(e.path());
        ASSERT_EQ(files.size(), 5u);
        std::filesystem::resize_file(files[0], std::filesystem::file_size(files[0]) / 2);
        {
            std::fstream f(files[1], std::ios::binary | std::ios::in | std::ios::out);
            const auto at = std::streamoff(std::filesystem::file_size(files[1]) / 2);
            f.seekg(at);
            const char c = char(f.get());
            f.seekp(at);
            f.put(char(c ^ 1));
        }
        hurt = render(dir, 0, true);
        healed = render(dir, 0, true);
        for (const Round* r : {&hurt, &healed}) {
            ASSERT_TRUE(r->ok);
            EXPECT_EQ(r->gradient, cold.gradient);
            EXPECT_EQ(r->quads, cold.quads);
        }
        EXPECT_EQ(hurt.stats.hits, 3u);
        EXPECT_EQ(hurt.stats.misses, 2u);
        EXPECT_EQ(healed.stats.hits, 5u);
    }
    std::filesystem::remove_all(dir);
    for (const Round* r : {&cold, &warm, &mixed, &full, &none}) ASSERT_TRUE(r->ok) << "a round failed";
    for (const Round* r : {&warm, &mixed, &full, &none}) {
        EXPECT_EQ(r->gradient, cold.gradient) << "the cache or worker threads changed the compute output";
        EXPECT_EQ(r->quads, cold.quads) << "the cache or worker threads changed the rendered frame";
    }
    recordFrame("pipeline-cache", 32, 16, cold.quads.data(), 32 * 4);
    EXPECT_EQ(none.stats.hits + none.stats.misses, 0u);
    if (cold.stats.hits + cold.stats.misses == 0 && dev().caps().backend == Backend::Metal && dev().caps().validation) {
        recordObservation("pipeline_cache", "off under Metal shader validation");
        const char* req = std::getenv("PALLADION_REQUIRE_PIPELINE_CACHE");
        if (req && std::strcmp(req, "1") == 0) FAIL() << "the pipeline cache is off, and PALLADION_REQUIRE_PIPELINE_CACHE=1";
        GTEST_SKIP() << "the pipeline cache is off under Metal shader validation (run_battery.sh runs it again under "
                        "the debug layer alone)";
    }
    std::string seen;
    for (const Round* r : {&cold, &warm, &mixed, &full})
        seen += (seen.empty() ? "" : "; ") + std::to_string(r->stats.hits) + " hits, " +
                std::to_string(r->stats.misses) + " misses";
    recordObservation("pipeline_cache.rounds", seen);
    // A driver may also count a hit for a pipeline whose code an earlier one of the same device already compiled (one
    // that differs in fixed-function state only), so the counts are bounds where the cache was not yet full.
    EXPECT_EQ(cold.stats.hits + cold.stats.misses, 4u);
    EXPECT_GE(cold.stats.misses, 1u);
    EXPECT_EQ(warm.stats.hits, 4u) << "a pipeline the first device created was not found in the cache";
    EXPECT_EQ(mixed.stats.hits + mixed.stats.misses, 5u);
    EXPECT_GE(mixed.stats.hits, 4u);
    EXPECT_EQ(full.stats.hits, 5u) << "the cache lost a pipeline it held";
}

}  // namespace
}  // namespace battery
