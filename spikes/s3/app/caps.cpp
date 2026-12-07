// Palladion S3 spike — runs the Slang capability probes (spikes/s3/probes/*.slang) through the RHI on one backend.
// Each probe is created through the backend's own shader path (SPIR-V module, or MSL compiled by the Metal 4 backend's
// MTL4Compiler), dispatched or drawn once, and its result checked against a closed form. With --manifest the
// backend's capability manifest is printed first (S3_VK_MANIFEST / S3_MTL_MANIFEST).
//   s3caps --backend vulkan|metal --shader-dir <probe out dir> [--shaders V] [--no-validation] [--manifest] [--only NAME]
// One "PROBE <entry> <result>" line per probe; "accept" means the module and the pipeline were created (no run).
// Vulkan: the probes' optional features (int64 and int64 buffer atomics, subgroup extended types, interlock, 16-bit
// storage) are enabled through S3_VK_CAPS_FEATURES, which this program sets.
#include "common.h"

#include <algorithm>
#include <cstdarg>
#include <functional>

using namespace rhi;

namespace {

constexpr uint32_t kW = 64;   // fragment probes render kW x kW (probes/vout.slang)

struct Ctx {
    Device* dev;
    app::ShaderLib* lib;
    std::string only;
    int failed = 0, run = 0;
};

const char* stageName(ShaderStage s) { return s == kStageCompute ? "compute" : s == kStageFragment ? "fragment" : "vertex"; }

// Buffers of one probe: storage buffers at bindings 0.. (each also a copy source), and their readback copies.
struct Bufs {
    std::vector<Buffer*> buf, read;
    std::vector<std::vector<uint32_t>> data;   // initial contents, then what the GPU left (after readBack)
};

// Initial contents are edited on the CPU (init) and uploaded once per buffer: the Vulkan backend records successive
// writeBuffer copies into one buffer without a barrier between them (synchronization validation reports WAW).
Bufs makeBufs(Device* dev, std::initializer_list<uint64_t> sizes, const std::function<void(Bufs&)>& init = {}) {
    Bufs b;
    for (uint64_t s : sizes) {
        b.buf.push_back(dev->createBuffer({s, kBufStorage | kBufCopySrc | kBufCopyDst, "probe buffer"}));
        b.read.push_back(dev->createBuffer({s, kBufReadback | kBufCopyDst, "probe readback"}));
        b.data.emplace_back(s / 4, 0u);
    }
    if (init) init(b);
    for (size_t i = 0; i < b.buf.size(); ++i) dev->writeBuffer(b.buf[i], 0, b.data[i].data(), b.buf[i]->desc.size);
    return b;
}

BindGroupLayout* layoutFor(Device* dev, size_t n, uint32_t vis) {
    std::vector<BindGroupLayoutEntry> e;
    for (uint32_t i = 0; i < n; ++i) e.push_back({i, vis, BindingType::StorageBuffer});
    return dev->createBindGroupLayout({e, "probe layout"});
}
BindGroup* groupFor(Device* dev, BindGroupLayout* l, const Bufs& b) {
    std::vector<BindGroupEntry> e;
    for (uint32_t i = 0; i < b.buf.size(); ++i) e.push_back({i, b.buf[i]});
    return dev->createBindGroup({l, e, "probe group"});
}
void readBack(Device* dev, CommandEncoder* e, Bufs& b) {
    for (size_t i = 0; i < b.buf.size(); ++i) e->copyBufferToBuffer(b.buf[i], 0, b.read[i], 0, b.buf[i]->desc.size);
    dev->wait(dev->submit(e));
    b.data.resize(b.buf.size());
    for (size_t i = 0; i < b.buf.size(); ++i) {
        b.data[i].resize(b.buf[i]->desc.size / 4);
        memcpy(b.data[i].data(), dev->mapRead(b.read[i]), b.buf[i]->desc.size);
        dev->unmap(b.read[i]);
    }
}

bool want(Ctx& c, const char* entry) { return c.only.empty() || c.only == entry; }

void report(Ctx& c, const char* entry, uint32_t errorsBefore, bool pass, const std::string& detail) {
    const uint32_t errs = c.dev->errorCount() - errorsBefore;
    c.run++;
    if (!pass || errs) c.failed++;
    printf("PROBE %-18s %s%s | %s\n", entry, pass && !errs ? "PASS" : "FAIL", errs ? (" backend-errors=" + std::to_string(errs)).c_str() : "", detail.c_str());
}

// Compute probe: one or more groups of 64 threads, buffers at bindings 0.., init writes initial contents.
void computeProbe(Ctx& c, const char* entry, uint32_t groups, std::initializer_list<uint64_t> sizes, const std::function<void(Bufs&)>& init,
                  const std::function<bool(const Bufs&, std::string&)>& check) {
    if (!want(c, entry)) return;
    const uint32_t e0 = c.dev->errorCount();
    ShaderModule* m = c.lib->get(entry, kStageCompute);
    if (!m) { report(c, entry, e0, false, "no module (Slang output missing or rejected by the backend's compiler)"); return; }
    Bufs b = makeBufs(c.dev, sizes, init);
    BindGroupLayout* l = layoutFor(c.dev, b.buf.size(), kStageCompute);
    BindGroupLayout* ls[] = {l};
    ComputePipelineDesc pd;
    pd.compute = m;
    pd.bindGroupLayouts = ls;
    pd.threadsPerGroup[0] = 64;
    pd.label = entry;
    ComputePipeline* p = c.dev->createComputePipeline(pd);
    if (!p) { report(c, entry, e0, false, "pipeline rejected"); return; }
    BindGroup* g = groupFor(c.dev, l, b);
    CommandEncoder* e = c.dev->beginCommands();
    ComputePass* cp = e->beginComputePass(entry);
    cp->setPipeline(p);
    cp->setBindGroup(0, g);
    cp->dispatch(groups);
    cp->end();
    readBack(c.dev, e, b);
    std::string detail;
    bool pass = check(b, detail);
    report(c, entry, e0, pass, detail);
}

// Fragment probe: vsProbe + the entry, instances full-screen triangles on a kW x kW RGBA8 target, optionally with a
// depth attachment cleared to 0.25 and tested Less (the triangle is at 0.75).
void fragmentProbe(Ctx& c, const char* entry, uint32_t instances, bool depthTest, std::initializer_list<uint64_t> sizes,
                   const std::function<bool(const Bufs&, std::string&)>& check) {
    if (!want(c, entry)) return;
    const uint32_t e0 = c.dev->errorCount();
    ShaderModule* vs = c.lib->get("vsProbe", kStageVertex);
    ShaderModule* fs = c.lib->get(entry, kStageFragment);
    if (!vs || !fs) { report(c, entry, e0, false, "no module (Slang output missing or rejected by the backend's compiler)"); return; }
    Bufs b = makeBufs(c.dev, sizes);
    BindGroupLayout* l = layoutFor(c.dev, b.buf.size(), kStageFragment);
    BindGroupLayout* ls[] = {l};
    ColorTargetState ct{Format::RGBA8Unorm};
    RenderPipelineDesc pd;
    pd.vertex = vs;
    pd.fragment = fs;
    pd.bindGroupLayouts = ls;
    pd.colorTargets = {&ct, 1};
    if (depthTest) pd.depth = {Format::Depth32Float, CompareOp::Less, false};
    pd.label = entry;
    RenderPipeline* p = c.dev->createRenderPipeline(pd);
    if (!p) { report(c, entry, e0, false, "pipeline rejected"); return; }
    Texture* color = c.dev->createTexture({Format::RGBA8Unorm, kW, kW, 1, kTexRenderAttachment, "probe colour"});
    Texture* depth = depthTest ? c.dev->createTexture({Format::Depth32Float, kW, kW, 1, kTexRenderAttachment, "probe depth"}) : nullptr;
    BindGroup* g = groupFor(c.dev, l, b);
    CommandEncoder* e = c.dev->beginCommands();
    ColorAttachment ca;
    ca.texture = color;
    RenderPassDesc rp;
    rp.color = {&ca, 1};
    if (depth) {
        rp.depth.texture = depth;
        rp.depth.clear = 0.25f;
        rp.depth.store = StoreOp::Discard;
    }
    rp.label = entry;
    RenderPass* r = e->beginRenderPass(rp);
    r->setPipeline(p);
    r->setBindGroup(0, g);
    r->setViewport(0, 0, float(kW), float(kW));
    r->setScissor(0, 0, kW, kW);
    r->draw(3, instances);
    r->end();
    readBack(c.dev, e, b);
    std::string detail;
    bool pass = check(b, detail);
    report(c, entry, e0, pass, detail);
}

// Module and pipeline creation only.
void acceptProbe(Ctx& c, const char* entry, ShaderStage stage, size_t bindings) {
    if (!want(c, entry)) return;
    const uint32_t e0 = c.dev->errorCount();
    ShaderModule* m = c.lib->get(entry, stage);
    if (!m) { report(c, entry, e0, false, std::string("accept: no module (") + stageName(stage) + ")"); return; }
    BindGroupLayout* l = layoutFor(c.dev, bindings, stage);
    BindGroupLayout* ls[] = {l};
    bool ok;
    if (stage == kStageCompute) {
        ComputePipelineDesc pd;
        pd.compute = m;
        pd.bindGroupLayouts = ls;
        pd.threadsPerGroup[0] = 64;
        pd.label = entry;
        ok = c.dev->createComputePipeline(pd) != nullptr;
    } else {
        ColorTargetState ct{Format::RGBA8Unorm};
        RenderPipelineDesc pd;
        pd.vertex = c.lib->get("vsProbe", kStageVertex);
        pd.fragment = m;
        pd.bindGroupLayouts = ls;
        pd.colorTargets = {&ct, 1};
        pd.label = entry;
        ok = pd.vertex && c.dev->createRenderPipeline(pd) != nullptr;
    }
    report(c, entry, e0, ok, ok ? "accept: module and pipeline created (not run)" : "accept: pipeline rejected");
}

std::string fmt(const char* f, ...) {
    char b[1024];
    va_list ap;
    va_start(ap, f);
    vsnprintf(b, sizeof b, f, ap);
    va_end(ap);
    return b;
}

uint32_t orderedHash(uint32_t layers) {
    uint32_t v = 0;
    for (uint32_t k = 0; k < layers; ++k) v = v * 3u + k + 1u;
    return v;
}

} // namespace

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IOLBF, 0);
    std::string backend = app::argValue(argc, argv, "--backend", "vulkan");
    std::string shaderDir = app::argValue(argc, argv, "--shader-dir", "out/probes");
    std::string variant = app::argValue(argc, argv, "--shaders", app::defaultVariant(backend).c_str());
    setenv("S3_VK_CAPS_FEATURES", "1", 1);
    if (app::argFlag(argc, argv, "--manifest")) { setenv("S3_VK_MANIFEST", "1", 1); setenv("S3_MTL_MANIFEST", "1", 1); }
    DeviceOptions opt;
    opt.validation = !app::argFlag(argc, argv, "--no-validation");
    auto dev = app::createDevice(backend, opt);
    app::ShaderLib lib(dev.get(), shaderDir, variant);
    printf("backend=%s adapter=\"%s\" shaders=%s\n", dev->caps().backend.c_str(), dev->caps().adapter.c_str(), variant.c_str());
    Ctx c{dev.get(), &lib, app::argValue(argc, argv, "--only", "")};

    // ---- half precision
    computeProbe(c, "csHalf", 1, {64, 64}, [&](Bufs& b) {
        float big = 131008.0f;
        b.data[1][0] = 2048;
        b.data[1][1] = 3;
        memcpy(&b.data[1][2], &big, 4);
        b.data[1][3] = 1;
        b.data[1][4] = 16777216;
        float sub = 1e-5f, mn = 6.103515625e-05f;
        memcpy(&b.data[1][5], &sub, 4);
        memcpy(&b.data[1][6], &mn, 4);
    }, [](const Bufs& b, std::string& d) {
        const auto& o = b.data[0];
        bool half = o[0] == 0x6800, flt = o[0] == 0x6801;
        // normalize((3,4,0)) in binary16: 0.6 -> 0x38cd, 0.8 -> 0x3a66 (one ulp either way is accepted).
        auto near = [](uint32_t got, uint32_t want) { return got + 1 >= want && got <= want + 1; };
        bool nrm = near(o[4] & 0xFFFF, 0x38cd) && near(o[4] >> 16, 0x3a66);
        d = fmt("2048+1+1 (constants) -> 0x%04x (%s) | 2048+1 stored=0x%04x then +1=0x%04x | 2048+one+one (one read from memory)=0x%04x | dot(half4)=0x%04x "
                "overflow=0x%04x f32tof16 packing=0x%08x normalize(half3)=0x%04x,0x%04x | float32 2^24+1+1 (constants)=0x%08x (%s) | "
                "binary16 subnormals: half(1e-5f)=0x%04x 2^-14*0.5=0x%04x (want 0x00a8, 0x0200 if kept: %s)",
                o[0], half ? "each add rounded to binary16" : flt ? "not rounded between the adds" : "unexpected", o[5], o[6], o[7], o[1], o[2], o[3], o[4] & 0xFFFF, o[4] >> 16, o[8],
                o[8] == 0x4b800000u ? "each add rounded" : o[8] == 0x4b800001u ? "constants folded: reassociated" : "unexpected", o[9], o[10],
                o[9] == 0x00a8 && o[10] == 0x0200 ? "kept" : o[9] == 0 && o[10] == 0 ? "flushed to zero" : "mixed");
        return half && o[1] == 0x5c38 && o[2] == 0x7c00 && o[3] == 0x38005c38u && nrm;
    });
    computeProbe(c, "csHalfStorage", 1, {64, 64}, [&](Bufs& b) {
        b.data[1][0] = 0x3e00u | (0x4080u << 16);   // 1.5h, 2.25h
    }, [](const Bufs& b, std::string& d) {
        uint32_t stored = b.data[1][1] & 0xFFFF;
        d = fmt("1.5h*2.25h=0x%04x (want 0x42c0), stored half=0x%04x", b.data[0][0], stored);
        return b.data[0][0] == 0x42c0 && stored == 0x42c0;
    });

    // ---- wave intrinsics
    computeProbe(c, "csWave", 1, {64 * 8 * 4, 64}, [](Bufs&) {}, [](const Bufs& b, std::string& d) {
        const auto& o = b.data[0];
        uint32_t bad[8] = {};
        for (uint32_t t = 0; t < 64; ++t) {
            const uint32_t* r = &o[t * 8];
            uint32_t n = r[0], lane = r[1];
            if (n == 0 || n > 128) { bad[0]++; continue; }
            uint32_t base = (t / n) * n;   // lanes of one wave are consecutive threads of the group
            if (lane != t - base) bad[1]++;
            if (r[2] != n * (n + 1) / 2) bad[2]++;
            if (r[3] != lane) bad[3]++;
            if (r[4] != ((lane + 1) % n) * 10) bad[4]++;
            uint32_t wantBal = 0;
            for (uint32_t k = 1; k < std::min(n, 32u); k += 2) wantBal |= 1u << k;
            if (r[5] != wantBal) bad[5]++;
            if (r[6] != (lane ^ 1u)) bad[6]++;
            if (r[7] != n - 1) bad[7]++;
        }
        d = fmt("lanes=%u | mismatches over 64 threads: laneIndex=%u WaveActiveSum=%u WavePrefixSum=%u WaveReadLaneAt=%u WaveActiveBallot=%u QuadReadAcrossX=%u WaveActiveMax=%u",
                o[0], bad[1], bad[2], bad[3], bad[4], bad[5], bad[6], bad[7]);
        return bad[0] + bad[1] + bad[2] + bad[3] + bad[4] + bad[5] + bad[6] + bad[7] == 0;
    });
    computeProbe(c, "csWaveHalf", 1, {64 * 4, 64}, [](Bufs&) {}, [](const Bufs& b, std::string& d) {
        // lane & 3 summed over a wave of n lanes: 6 per quad -> 1.5 n; 48 (0x5200) for n = 32
        d = fmt("WaveActiveSum(half) = 0x%04x (48.0 = 0x5200 for 32 lanes)", b.data[0][0]);
        return b.data[0][0] == 0x5200;
    });
    computeProbe(c, "csWaveSize32", 1, {64 * 4, 64}, [](Bufs&) {}, [](const Bufs& b, std::string& d) {
        d = fmt("WaveGetLaneCount() under [WaveSize(32)] = %u", b.data[0][0]);
        return b.data[0][0] == 32;
    });
    fragmentProbe(c, "fsWave", 1, false, {kW * kW * 6 * 4, 64}, [](const Bufs& b, std::string& d) {
        const auto& o = b.data[0];
        uint32_t bad[5] = {};
        for (uint32_t y = 0; y < kW; ++y)
            for (uint32_t x = 0; x < kW; ++x) {
                const uint32_t* r = &o[(y * kW + x) * 6];
                if (r[0] != 1) bad[0]++;
                if (r[1] != (x ^ 1u)) bad[1]++;
                if (r[2] != (y ^ 1u)) bad[2]++;
                if (r[4] != 1) bad[3]++;
                if (r[5] != 1) bad[4]++;
            }
        d = fmt("lanes=%u | mismatches over %u pixels: WaveActiveSum==ballot count=%u QuadReadAcrossX==x^1=%u QuadReadAcrossY==y^1=%u WavePrefixSum=%u WaveReadLaneAt(own)=%u",
                o[3], kW * kW, bad[0], bad[1], bad[2], bad[3], bad[4]);
        return bad[0] + bad[1] + bad[2] + bad[3] + bad[4] == 0;
    });

    // ---- 64-bit atomics
    computeProbe(c, "csAtomic64MinMax", 16, {64, 16}, [&](Bufs& b) {
        b.data[1][2] = b.data[1][3] = 0xFFFFFFFFu;   // io = {0, ~0} as uint64
    }, [](const Bufs& b, std::string& d) {
        uint64_t mx = uint64_t(b.data[1][0]) | (uint64_t(b.data[1][1]) << 32), mn = uint64_t(b.data[1][2]) | (uint64_t(b.data[1][3]) << 32);
        const uint64_t wantMax = (uint64_t(1023) << 32) | (0xFFFFFFFFu - 1023), wantMin = 0xFFFFFFFFull;
        d = fmt("InterlockedMax=0x%016llx (%s) InterlockedMin=0x%016llx (%s)", (unsigned long long)mx, mx == wantMax ? "ok" : "WRONG", (unsigned long long)mn,
                mn == wantMin ? "ok" : "WRONG");
        return mx == wantMax && mn == wantMin;
    });
    computeProbe(c, "csAtomic64MinMaxMsl", 16, {64, 16}, [&](Bufs& b) {
        b.data[1][2] = b.data[1][3] = 0xFFFFFFFFu;   // io = {0, ~0} as uint64
    }, [](const Bufs& b, std::string& d) {
        uint64_t mx = uint64_t(b.data[1][0]) | (uint64_t(b.data[1][1]) << 32), mn = uint64_t(b.data[1][2]) | (uint64_t(b.data[1][3]) << 32);
        const uint64_t wantMax = (uint64_t(1023) << 32) | (0xFFFFFFFFu - 1023), wantMin = 0xFFFFFFFFull;
        d = fmt("max=0x%016llx (%s) min=0x%016llx (%s)", (unsigned long long)mx, mx == wantMax ? "ok" : "WRONG", (unsigned long long)mn, mn == wantMin ? "ok" : "WRONG");
        return mx == wantMax && mn == wantMin;
    });
    computeProbe(c, "csAtomic64Cas", 16, {64, 16}, [](Bufs&) {}, [](const Bufs& b, std::string& d) {
        uint64_t sum = uint64_t(b.data[1][0]) | (uint64_t(b.data[1][1]) << 32), cas = uint64_t(b.data[1][2]) | (uint64_t(b.data[1][3]) << 32);
        const uint64_t wantSum = 1024ull * ((1ull << 32) | 0xFFFFFFFFull);
        uint32_t winners = b.data[0][0];
        bool casOk = winners == 1 && (cas & 0xFFFFFFFFull) == 0 && (cas >> 32) >= 1 && (cas >> 32) <= 1024;
        d = fmt("InterlockedAdd(64-bit, carrying)=0x%016llx (%s) InterlockedCompareExchange winners=%u value=0x%016llx (%s)", (unsigned long long)sum,
                sum == wantSum ? "ok" : "WRONG", winners, (unsigned long long)cas, casOk ? "ok" : "WRONG");
        return sum == wantSum && casOk;
    });

    // ---- early fragment tests
    fragmentProbe(c, "fsEarly", 1, true, {64, 64}, [](const Bufs& b, std::string& d) {
        d = fmt("invocations behind the depth buffer=%u (want 0)", b.data[1][0]);
        return b.data[1][0] == 0;
    });
    fragmentProbe(c, "fsLate", 1, true, {64, 64}, [](const Bufs& b, std::string& d) {
        d = fmt("control without [earlydepthstencil]: invocations=%u of %u (informational)", b.data[1][1], kW * kW);
        return true;
    });

    // ---- ordered fragment access (64 layers, order-dependent hash per pixel)
    const uint32_t K = 64, want = orderedHash(K);
    auto ordered = [&](int which) {
        return [=](const Bufs& b, std::string& d) {
            uint32_t bad = 0;
            for (uint32_t i = 0; i < kW * kW; ++i) bad += b.data[which][i] != want;
            d = fmt("pixels with the wrong ordered hash: %u of %u (pixel 0: 0x%08x, want 0x%08x)", bad, kW * kW, b.data[which][0], want);
            return bad == 0;
        };
    };
    fragmentProbe(c, "fsRovBuffer", K, false, {64, kW * kW * 4, kW * kW * 4}, ordered(2));
    fragmentProbe(c, "fsInterlock", K, false, {64, kW * kW * 4, kW * kW * 4}, ordered(1));
    fragmentProbe(c, "fsRovBufferCoherent", K, false, {64, kW * kW * 4, kW * kW * 4}, ordered(2));
    fragmentProbe(c, "fsInterlockCoherent", K, false, {64, kW * kW * 4, kW * kW * 4}, ordered(1));
    fragmentProbe(c, "fsUnordered", K, false, {64, kW * kW * 4, kW * kW * 4}, [&](const Bufs& b, std::string& d) {
        uint32_t bad = 0;
        for (uint32_t i = 0; i < kW * kW; ++i) bad += b.data[1][i] != want;
        d = fmt("control without ordering: pixels with the wrong ordered hash: %u of %u (informational)", bad, kW * kW);
        return true;
    });

    // ---- compile-and-accept only
    if (backend == "metal") acceptProbe(c, "fsRovTexture", kStageFragment, 1);   // Vulkan: needs a storage-image binding the RHI lacks
    if (backend == "metal") {   // Vulkan: needs a push-constant range in the pipeline layout, which the RHI lacks
        acceptProbe(c, "csPushConst", kStageCompute, 2);
        acceptProbe(c, "csEntryUniform", kStageCompute, 2);
    }

    printf("errors=%u\n%s (%d of %d failed)\n", dev->errorCount(), c.failed == 0 ? "PROBES PASS" : "PROBES FAIL", c.failed, c.run);
    return c.failed == 0 ? 0 : 1;
}
