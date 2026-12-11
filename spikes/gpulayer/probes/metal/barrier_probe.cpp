// Metal backend probe (spike B, not a test): whether the barriers the backend records are what orders the work, by
// running racy workloads under SyncMode::Derived and under the negative controls that drop them. A control that fails
// while Derived never does shows the barrier is effective on this GPU; a control that never fails leaves the question
// open (the GPU ordered the work anyway). GPU work: the mini only. Prints counts; exits 1 if Derived ever fails.
//
//   pgl_metal_probe [trials]
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "palladion/gpu/gpu.h"

namespace palladion::gpu::shaders {
std::span<const uint8_t> smoke_spirv();
std::string_view smoke_msl();
std::span<const uint8_t> render_probe_spirv();
std::string_view render_probe_msl();
}  // namespace palladion::gpu::shaders

namespace gpu = palladion::gpu;

namespace {

struct AddPush {
    uint64_t src, dst;
    uint32_t n, add;
};

const char* modeName(gpu::SyncMode m) {
    switch (m) {
        case gpu::SyncMode::Derived: return "Derived";
        case gpu::SyncMode::Oracle: return "Oracle";
        case gpu::SyncMode::DropPassBarriers: return "DropPassBarriers";
        case gpu::SyncMode::DropListJoins: return "DropListJoins";
        case gpu::SyncMode::RetireWritesForReads: return "RetireWritesForReads";
    }
    return "?";
}

struct Env {
    std::unique_ptr<gpu::Device> dev;
    gpu::Arena *stream = nullptr, *scratch = nullptr, *readback = nullptr;
    gpu::ComputePipeline* add = nullptr;
    int errors = 0;
    explicit Env(gpu::SyncMode m, uint64_t bytes) {
        gpu::DeviceOptions o;
        o.sync = m;
        o.onError = [this](const char* msg) {
            ++errors;
            std::fprintf(stderr, "gpu: %s\n", msg);
        };
        dev = gpu::createDevice(gpu::Backend::Metal, o);
        if (!dev) return;
        stream = dev->createArena({bytes, gpu::Memory::Stream, "probe.stream"});
        scratch = dev->createArena({3 * bytes, gpu::Memory::Scratch, "probe.scratch"});
        readback = dev->createArena({bytes, gpu::Memory::Readback, "probe.readback"});
        add = dev->createComputePipeline({{gpu::shaders::smoke_spirv(), gpu::shaders::smoke_msl(), "csAdd", {64, 1, 1}},
                                          "probe.add"});
    }
};

// A: two lists in one submission, the second reading what the first wrote (the join: a producer barrier in a command
// buffer of its own ahead of the second list). Control: DropListJoins.
bool joinTrial(Env& e, uint32_t n, uint32_t trial) {
    auto* in = reinterpret_cast<uint32_t*>(e.stream->cpu);
    gpu::Region* a = e.dev->createRegion(e.scratch, 0, uint64_t(n) * 4, "a");
    gpu::Region* b = e.dev->createRegion(e.scratch, uint64_t(n) * 4, uint64_t(n) * 4, "b");
    gpu::Region* r = e.dev->createRegion(e.readback, 0, uint64_t(n) * 4, "r");
    auto rec = e.dev->createRecorder();
    gpu::CommandList* l0 = rec->begin("write a");
    {
        const gpu::Use u[] = {{a, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l0->beginCompute({u, "a = in + t"});
        AddPush pu{e.stream->gpu, p->address(0), n, trial};
        p->dispatch(e.add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
    }
    l0->end();
    gpu::CommandList* l1 = rec->begin("read a");
    {
        const gpu::Use u[] = {{a, nullptr, gpu::Access::Read}, {b, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l1->beginCompute({u, "b = a + 7"});
        AddPush pu{p->address(0), p->address(1), n, 7};
        p->dispatch(e.add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
    }
    l1->copy(b, 0, r, 0, uint64_t(n) * 4);
    l1->end();
    gpu::CommandList* ls[] = {l0, l1};
    e.dev->wait(e.dev->submit(ls));
    const auto* out = reinterpret_cast<const uint32_t*>(r->cpu());
    bool ok = true;
    for (uint32_t i = 0; i < n && ok; ++i) ok = out[i] == in[i] + trial + 7;
    e.dev->destroy(a);
    e.dev->destroy(b);
    e.dev->destroy(r);
    return ok;
}

// B: in one compute encoder, a dispatch whose last group writes indirect arguments, then an indirect dispatch reading
// them (an intra-encoder barrier before the Dispatch stage, which must cover the argument read). The arguments start
// at zero groups (a fill in an earlier submission), so a read too early runs nothing. Control: DropPassBarriers.
bool indirectTrial(Env& e, uint32_t n, uint32_t trial) {
    const uint32_t groups = 1024;
    auto* in = reinterpret_cast<uint32_t*>(e.stream->cpu);
    // in[n-3..n-1] + 0 = (groups, 1, 1): the words the first dispatch writes last (its last group).
    in[n - 3] = groups, in[n - 2] = 1, in[n - 1] = 1;
    gpu::Region* w = e.dev->createRegion(e.scratch, 0, uint64_t(n) * 4, "w");
    gpu::Region* out = e.dev->createRegion(e.scratch, uint64_t(n) * 4, uint64_t(groups) * 64 * 4, "out");
    gpu::Region* r = e.dev->createRegion(e.readback, 0, uint64_t(groups) * 64 * 4, "r");
    auto rec = e.dev->createRecorder();
    gpu::CommandList* l0 = rec->begin("zero");
    l0->fill(w, 0, uint64_t(n) * 4, 0);
    l0->fill(out, 0, uint64_t(groups) * 64 * 4, 0);
    l0->end();
    gpu::CommandList* ls0[] = {l0};
    e.dev->wait(e.dev->submit(ls0));
    gpu::CommandList* l = rec->begin("indirect");
    {
        const gpu::Use u[] = {{w, nullptr, gpu::Access::Write}};
        gpu::ComputePass* p = l->beginCompute({u, "w = in"});
        AddPush pu{e.stream->gpu, p->address(0), n, 0};
        p->dispatch(e.add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
    }
    {
        const gpu::Use u[] = {{w, nullptr, gpu::Access::Read, gpu::kStageIndirect}, {out, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "indirect"});
        AddPush pu{e.stream->gpu, p->address(1), groups * 64, trial + 1};
        p->dispatchIndirect(e.add, &pu, sizeof pu, w, uint64_t(n - 3) * 4);
        p->end();
    }
    l->copy(out, 0, r, 0, uint64_t(groups) * 64 * 4);
    l->end();
    gpu::CommandList* ls[] = {l};
    e.dev->wait(e.dev->submit(ls));
    const auto* o = reinterpret_cast<const uint32_t*>(r->cpu());
    bool ok = true;
    for (uint32_t i = 0; i < groups * 64 && ok; ++i) ok = o[i] == in[i] + trial + 1;
    e.dev->destroy(w);
    e.dev->destroy(out);
    e.dev->destroy(r);
    return ok;
}

// C: in one compute encoder, b = a + 2 right after a = in + 1 (an intra-encoder barrier between dispatches).
// Control: DropPassBarriers.
bool intraTrial(Env& e, uint32_t n, uint32_t trial) {
    const uint32_t m = 4096;
    auto* in = reinterpret_cast<uint32_t*>(e.stream->cpu);
    gpu::Region* a = e.dev->createRegion(e.scratch, 0, uint64_t(n) * 4, "a");
    gpu::Region* b = e.dev->createRegion(e.scratch, uint64_t(n) * 4, uint64_t(n) * 4, "b");
    gpu::Region* r = e.dev->createRegion(e.readback, 0, uint64_t(n) * 4, "r");
    auto rec = e.dev->createRecorder();
    gpu::CommandList* l = rec->begin("intra");
    {
        const gpu::Use u[] = {{a, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "a"});
        AddPush pu{e.stream->gpu, p->address(0), n, trial};
        p->dispatch(e.add, &pu, sizeof pu, (n + 63) / 64);
        p->end();
    }
    {
        // A small reader of the words the writer's last groups write: b[i] = a[n - m + i] + 2.
        const gpu::Use u[] = {{a, nullptr, gpu::Access::Read}, {b, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "b"});
        AddPush pu{p->address(0) + uint64_t(n - m) * 4, p->address(1), m, 2};
        p->dispatch(e.add, &pu, sizeof pu, (m + 63) / 64);
        p->end();
    }
    l->copy(b, 0, r, 0, uint64_t(n) * 4);
    l->end();
    gpu::CommandList* ls[] = {l};
    e.dev->wait(e.dev->submit(ls));
    const auto* out = reinterpret_cast<const uint32_t*>(r->cpu());
    bool ok = true;
    for (uint32_t i = 0; i < m && ok; ++i) ok = out[i] == in[n - m + i] + trial + 2;
    e.dev->destroy(a);
    e.dev->destroy(b);
    e.dev->destroy(r);
    return ok;
}

// D: one list of three encoders: a compute pass writes the colour word; a render pass (its own encoder, after the
// list's full barrier) clears a target and draws a full-target triangle whose vertex stage pulls the word through the
// pushed block; a copy (a third encoder) reads the target back. Every texel must be the colour plus the tint.
bool renderTrial(Env& e, uint32_t, uint32_t trial) {
    static gpu::RenderPipeline* pipe = nullptr;
    static gpu::Device* made = nullptr;
    if (made != e.dev.get()) {
        const gpu::ColorTarget ct[] = {{gpu::Format::RGBA8Unorm}};
        gpu::RenderPipelineDesc rd;
        rd.vertex = {gpu::shaders::render_probe_spirv(), gpu::shaders::render_probe_msl(), "vsFull"};
        rd.fragment = {gpu::shaders::render_probe_spirv(), gpu::shaders::render_probe_msl(), "fsFlat"};
        rd.colors = ct;
        rd.label = "probe.render";
        pipe = e.dev->createRenderPipeline(rd);
        made = e.dev.get();
    }
    if (!pipe) return false;
    constexpr uint32_t W = 96, H = 64;
    auto* in = reinterpret_cast<uint32_t*>(e.stream->cpu);
    in[0] = 0x80402010u + trial;  // +0 in the compute pass
    in[1] = 3;                    // the tint
    gpu::Texture* t = e.dev->createTexture({gpu::Format::RGBA8Unorm, W, H, 1, gpu::kTexColorTarget | gpu::kTexCopySrc, "rt"});
    gpu::Region* word = e.dev->createRegion(e.scratch, 0, 256, "color");
    gpu::Region* r = e.dev->createRegion(e.readback, 0, 512 * H, "r");  // rows of 512 bytes (W * 4 rounded to 256)
    auto rec = e.dev->createRecorder();
    gpu::CommandList* l = rec->begin("render");
    {
        const gpu::Use u[] = {{word, nullptr, gpu::Access::Overwrite}};
        gpu::ComputePass* p = l->beginCompute({u, "color"});
        AddPush pu{e.stream->gpu, p->address(0), 1, 0};
        p->dispatch(e.add, &pu, sizeof pu, 1);
        p->end();
    }
    {
        gpu::ColorAttachment ca;
        ca.texture = t;
        ca.load = gpu::LoadOp::Clear;
        const gpu::ColorAttachment cas[] = {ca};
        const gpu::Use u[] = {{word, nullptr, gpu::Access::Read, gpu::kStageVertex}};
        gpu::RenderPassDesc rp;
        rp.colors = cas;
        rp.pass = {u, "draw"};
        gpu::RenderPass* p = l->beginRender(rp);
        struct {
            uint64_t color, tint;
        } pu{p->address(0), e.stream->gpu + 4};
        p->draw(pipe, &pu, sizeof pu, 3);
        p->end();
    }
    l->copy(t, r, 0, 512);
    l->end();
    gpu::CommandList* ls[] = {l};
    e.dev->wait(e.dev->submit(ls));
    const uint32_t want = in[0] + in[1];
    bool ok = true;
    for (uint32_t y = 0; y < H && ok; ++y)
        for (uint32_t x = 0; x < W && ok; ++x) {
            uint32_t c;
            std::memcpy(&c, r->cpu() + y * 512 + x * 4, 4);
            ok = c == want;
            if (!ok) std::printf("  render: texel %u,%u is %08x, want %08x\n", x, y, c, want);
        }
    e.dev->destroy(t);
    e.dev->destroy(word);
    e.dev->destroy(r);
    return ok;
}

}  // namespace

int main(int argc, char** argv) {
    const uint32_t trials = argc > 1 ? uint32_t(std::atoi(argv[1])) : 20;
    const uint32_t n = 8u << 20;  // 32 MB per array
    bool derivedFailed = false;
    struct Probe {
        const char* name;
        bool (*trial)(Env&, uint32_t, uint32_t);
        gpu::SyncMode control;
    };
    const Probe probes[] = {{"join (producer barrier ahead of a list)", joinTrial, gpu::SyncMode::DropListJoins},
                            {"indirect arguments (intra-encoder barrier)", indirectTrial, gpu::SyncMode::DropPassBarriers},
                            {"dispatch to dispatch (intra-encoder barrier)", intraTrial, gpu::SyncMode::DropPassBarriers},
                            {"compute, render, copy (three encoders)", renderTrial, gpu::SyncMode::Oracle}};
    bool manifest = false;
    for (const Probe& p : probes)
        for (gpu::SyncMode m : {gpu::SyncMode::Derived, p.control}) {
            Env e(m, uint64_t(n) * 4);
            if (!e.dev || !e.add) {
                std::fprintf(stderr, "no Metal device\n");
                return 2;
            }
            if (!manifest) {
                manifest = true;
                std::printf("adapter %s, %s\n", e.dev->caps().adapter.c_str(), e.dev->caps().driverVersion.c_str());
                for (const auto& [k, v] : e.dev->caps().manifest) std::printf("  %s = %s\n", k.c_str(), v.c_str());
            }
            auto* in = reinterpret_cast<uint32_t*>(e.stream->cpu);
            for (uint32_t i = 0; i < n; ++i) in[i] = i * 2654435761u;
            uint32_t failed = 0;
            for (uint32_t t = 0; t < trials; ++t) failed += !p.trial(e, n, t);
            const gpu::SyncCounters c = e.dev->syncCounters();
            std::printf("%-46s %-17s failed %u of %u (passes %llu, pass barriers %llu, joins %llu, errors %u)\n", p.name,
                        modeName(m), failed, trials, (unsigned long long)c.passes, (unsigned long long)c.passBarriers,
                        (unsigned long long)c.joins, e.dev->errorCount());
            if (m == gpu::SyncMode::Derived && failed) derivedFailed = true;
        }
    return derivedFailed ? 1 : 0;
}
