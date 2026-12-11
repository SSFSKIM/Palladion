// Rule 1's proof over random frame graphs (design 4.6 v3, 4.12): each graph is a frame's pass graph drawn from a small
// vocabulary — mix (compute: dst = f(a, b), slow enough that a missing barrier shows), copy, fill, buffer to texture,
// texture to buffer, and a package kernel (parameter block by value, table indices, no pointer) inserted wherever a
// texture has been written — recorded as packs of frames phase by phase (every frame's pass p, then every frame's pass
// p + 1), each frame in FrameLocal memory of its own FrameSlot. Under Derived the barriers come from the one derivation
// over the list, memoised by shape; under Oracle a full barrier separates every pass. Every buffer and texture of every
// frame must read back bit-identical between the two; the negative control (no barrier inside a list) must change
// some graph's results. GPU work: the mini or the L4 only.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "palladion/gpu/gpu.h"

namespace palladion::gpu::shaders {
std::span<const uint8_t> graph_spirv();
std::string_view graph_msl();
std::span<const uint8_t> package_spirv();
std::string_view package_msl();
}  // namespace palladion::gpu::shaders

namespace gpu = palladion::gpu;
namespace sh = palladion::gpu::shaders;

namespace {

// The capabilities a SPIR-V module declares (OpCapability, opcode 17).
std::vector<uint32_t> capabilities(std::span<const uint8_t> spirv) {
    std::vector<uint32_t> caps;
    const size_t n = spirv.size() / 4;
    auto word = [&](size_t i) {
        uint32_t w;
        std::memcpy(&w, spirv.data() + 4 * i, 4);
        return w;
    };
    for (size_t i = 5; i < n;) {
        const uint32_t w = word(i), len = w >> 16, op = w & 0xFFFF;
        if (len == 0) break;
        if (op == 17 && len >= 2) caps.push_back(word(i + 1));
        i += len;
    }
    return caps;
}
constexpr uint32_t kPhysicalStorageBufferAddresses = 5347;

// A package kernel reaches memory only through its declared textures: the builder can tell from its SPIR-V alone.
TEST(PackageKernel, DeclaresNoPointerCapability) {
    const auto pkg = capabilities(sh::package_spirv()), root = capabilities(sh::graph_spirv());
    EXPECT_EQ(std::count(pkg.begin(), pkg.end(), kPhysicalStorageBufferAddresses), 0);
    EXPECT_EQ(std::count(root.begin(), root.end(), kPhysicalStorageBufferAddresses), 1);
    // The MSL the same module emits: no pointer into device memory, where the engine's kernels have them.
    EXPECT_EQ(sh::package_msl().find(" device*"), std::string_view::npos);
    EXPECT_NE(sh::graph_msl().find(" device*"), std::string_view::npos);
}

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

constexpr uint32_t kW = 512, kH = 512, kN = kW * kH;  // a buffer's words == a texture's texels

enum class Op : uint8_t { Fill, Mix, Copy, ToTexture, FromTexture, Package };
struct Step {
    Op op;
    uint32_t a = 0, b = 0, dst = 0;  // buffers or textures by index, as the op takes them
    uint32_t value = 0;
};
struct Graph {
    uint32_t buffers = 0, textures = 0;
    std::vector<Step> steps;
};

Graph randomGraph(uint64_t& rng) {
    auto next = [&](uint32_t n) {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return uint32_t(rng >> 33) % n;
    };
    Graph g;
    g.buffers = 3 + next(4);
    g.textures = 2;
    for (uint32_t i = 0; i < g.buffers; ++i) g.steps.push_back({Op::Fill, 0, 0, i, 0x1000u * (i + 1) + next(1000)});
    std::vector<bool> texWritten(g.textures, false);
    const uint32_t n = 4 + next(10);
    for (uint32_t s = 0; s < n; ++s) {
        const uint32_t pick = next(6);
        if (pick <= 2) {
            Step st{Op::Mix, next(g.buffers), next(g.buffers), 0, next(1u << 20)};
            do st.dst = next(g.buffers);
            while (st.dst == st.a || st.dst == st.b);
            g.steps.push_back(st);
        } else if (pick == 3) {
            Step st{Op::Copy, next(g.buffers), 0, 0};
            do st.dst = next(g.buffers);
            while (st.dst == st.a);
            g.steps.push_back(st);
        } else if (pick == 4) {
            const uint32_t t = next(g.textures);
            g.steps.push_back({Op::ToTexture, next(g.buffers), 0, t});
            texWritten[t] = true;
        } else {
            const uint32_t t = next(g.textures);
            if (!texWritten[t]) continue;
            if (next(2) == 0) {
                g.steps.push_back({Op::FromTexture, t, 0, next(g.buffers)});
            } else {
                const uint32_t d = (t + 1) % g.textures;
                g.steps.push_back({Op::Package, t, 0, d});  // the inserted node
                texWritten[d] = true;
            }
        }
    }
    // Every texture ends written, so every texture's readback is defined.
    for (uint32_t t = 0; t < g.textures; ++t)
        if (!texWritten[t]) g.steps.push_back({Op::ToTexture, next(g.buffers), 0, t});
    return g;
}

struct Frame {
    std::unique_ptr<gpu::FrameSlot> slot;
    std::vector<gpu::Region*> buf, rb;
    std::vector<gpu::Texture*> tex;
};

class Runner {
public:
    explicit Runner(gpu::SyncMode mode) {
        gpu::DeviceOptions o;
        o.sync = mode;
        o.validation = std::getenv("PGL_VALIDATION") && std::string(std::getenv("PGL_VALIDATION")) == "1";
        o.onError = [](const char* m) { std::fprintf(stderr, "gpu: %s\n", m); };
        dev = gpu::createDevice(backend(), o);
        if (!dev) return;
        mix = dev->createComputePipeline({{sh::graph_spirv(), sh::graph_msl(), "csMix", {64, 1, 1}}, "mix"});
        toTex = dev->createComputePipeline({{sh::graph_spirv(), sh::graph_msl(), "csToTexture", {8, 8, 1}}, "to"});
        fromTex = dev->createComputePipeline({{sh::graph_spirv(), sh::graph_msl(), "csFromTexture", {8, 8, 1}}, "from"});
        grade = dev->createComputePipeline({{sh::package_spirv(), sh::package_msl(), "grade", {8, 8, 1}}, "package"});
    }
    std::unique_ptr<gpu::Device> dev;
    gpu::ComputePipeline *mix = nullptr, *toTex = nullptr, *fromTex = nullptr, *grade = nullptr;
    std::vector<std::unique_ptr<gpu::Recorder>> recs;  // one per list of a run; a list's recorder outlives its submission

    // Runs `frames` copies of the graph as one pack (phase by phase); returns every frame's buffers and textures.
    // `cuts`: step indices where a new command list starts (each frame's memory then spans several lists, which join
    // one another); `threaded`: each list recorded on a thread of its own, all at once; `apart`: each list submitted
    // on its own (in order, without waiting), else all in one submission.
    std::vector<std::vector<uint32_t>> run(const Graph& g, uint32_t frames, const std::vector<size_t>& cuts = {},
                                           bool threaded = false, bool apart = false) {
        std::vector<Frame> fs(frames);
        for (Frame& f : fs) {
            f.slot = std::make_unique<gpu::FrameSlot>(*dev, uint64_t(g.buffers) * kN * 4 + 4096,
                                                      uint64_t(g.buffers + g.textures) * kN * 4 + 4096);
            for (uint32_t i = 0; i < g.buffers; ++i) f.buf.push_back(f.slot->scratch(kN * 4, "buf"));
            for (uint32_t i = 0; i < g.buffers + g.textures; ++i) f.rb.push_back(f.slot->readback(kN * 4, "rb"));
            for (uint32_t i = 0; i < g.textures; ++i)
                f.tex.push_back(f.slot->texture({gpu::Format::RGBA8Unorm, kW, kH, 1,
                                                 gpu::kTexStorage | gpu::kTexSampled | gpu::kTexCopySrc, "tex"}));
        }
        std::vector<size_t> bounds{0};
        for (size_t c : cuts)
            if (c > bounds.back() && c < g.steps.size()) bounds.push_back(c);
        bounds.push_back(g.steps.size());
        const size_t nseg = bounds.size() - 1;
        while (recs.size() < nseg + 1) recs.push_back(dev->createRecorder());
        std::vector<gpu::CommandList*> lists(nseg + 1, nullptr);
        auto recordSegment = [&](size_t k) {
            gpu::CommandList* l = recs[k]->begin("graph");
            for (size_t i = bounds[k]; i < bounds[k + 1]; ++i)
                for (Frame& f : fs) record(*l, g.steps[i], f);
            l->end();
            lists[k] = l;
        };
        if (threaded) {
            std::vector<std::thread> ts;
            for (size_t k = 0; k < nseg; ++k) ts.emplace_back(recordSegment, k);
            for (auto& t : ts) t.join();
        } else {
            for (size_t k = 0; k < nseg; ++k) recordSegment(k);
        }
        gpu::CommandList* l = recs[nseg]->begin("readback");
        for (Frame& f : fs) {
            for (uint32_t i = 0; i < g.buffers; ++i) l->copy(f.buf[i], 0, f.rb[i], 0, kN * 4);
            for (uint32_t t = 0; t < g.textures; ++t) l->copy(f.tex[t], f.rb[g.buffers + t], 0, kW * 4);
        }
        l->end();
        lists[nseg] = l;
        gpu::SubmitSerial s = 0;
        if (apart) {
            for (gpu::CommandList* x : lists) {
                gpu::CommandList* one[] = {x};
                s = dev->submit(one);
            }
        } else {
            s = dev->submit(lists);
        }
        dev->wait(s);
        std::vector<std::vector<uint32_t>> out;
        for (Frame& f : fs) {
            f.slot->used(s);
            for (gpu::Region* r : f.rb) {
                const auto* p = reinterpret_cast<const uint32_t*>(r->cpu());
                out.emplace_back(p, p + kN);
            }
        }
        return out;
    }

private:
    struct MixPush {
        uint64_t a, b, dst;
        uint32_t n, salt, rounds, pad;
    };
    void record(gpu::CommandList& l, const Step& st, Frame& f) {
        switch (st.op) {
            case Op::Fill: l.fill(f.buf[st.dst], 0, kN * 4, st.value); break;
            case Op::Copy: l.copy(f.buf[st.a], 0, f.buf[st.dst], 0, kN * 4); break;
            case Op::Mix: {
                const gpu::Use u[] = {{f.buf[st.a], nullptr, gpu::Access::Read},
                                      {f.buf[st.b], nullptr, gpu::Access::Read},
                                      {f.buf[st.dst], nullptr, gpu::Access::Write}};
                gpu::ComputePass* p = l.beginCompute({u, "mix"});
                MixPush pu{p->address(0), p->address(1), p->address(2), kN, st.value, 48, 0};
                p->dispatch(mix, &pu, sizeof pu, kN / 64);
                p->end();
                break;
            }
            case Op::ToTexture: {
                const gpu::Use u[] = {{f.buf[st.a], nullptr, gpu::Access::Read},
                                      {nullptr, f.tex[st.dst], gpu::Access::Write}};
                gpu::ComputePass* p = l.beginCompute({u, "to texture"});
                struct {
                    uint64_t src, dst;
                    uint32_t size[2];
                } pu{p->address(0), p->address(1), {kW, kH}};
                p->dispatch(toTex, &pu, sizeof pu, kW / 8, kH / 8);
                p->end();
                break;
            }
            case Op::FromTexture: {
                const gpu::Use u[] = {{nullptr, f.tex[st.a], gpu::Access::Read},
                                      {f.buf[st.dst], nullptr, gpu::Access::Write}};
                gpu::ComputePass* p = l.beginCompute({u, "from texture"});
                struct {
                    uint64_t src, dst;
                    uint32_t size[2];
                } pu{p->address(0), p->address(1), {kW, kH}};
                p->dispatch(fromTex, &pu, sizeof pu, kW / 8, kH / 8);
                p->end();
                break;
            }
            case Op::Package: {
                const gpu::Use u[] = {{nullptr, f.tex[st.a], gpu::Access::Read},
                                      {nullptr, f.tex[st.dst], gpu::Access::Write}};
                gpu::ComputePass* p = l.beginCompute({u, "package grade"});
                struct {
                    uint64_t frame, graded;
                    uint32_t size[2];
                    uint32_t pad0, pad1;
                    float gain[4];
                } pu{p->address(0), p->address(1), {kW, kH}, 0, 0, {0.9f, 1.1f, 0.7f, 1.0f}};
                p->dispatch(grade, &pu, sizeof pu, kW / 8, kH / 8);
                p->end();
                break;
            }
        }
    }
};

TEST(Graph, DerivedEqualsOracleOverRandomGraphs) {
    Runner derived(gpu::SyncMode::Derived), oracle(gpu::SyncMode::Oracle), dropped(gpu::SyncMode::DropPassBarriers);
    if (!derived.dev || !oracle.dev || !dropped.dev) GTEST_SKIP() << "no device";
    const int graphs = std::getenv("PGL_GRAPHS") ? std::atoi(std::getenv("PGL_GRAPHS")) : 100;
    uint64_t rng = 2026121001;
    int caught = 0;
    for (int i = 0; i < graphs; ++i) {
        const Graph g = randomGraph(rng);
        const uint32_t frames = 1 + uint32_t(i % 4);
        const auto a = derived.run(g, frames), b = oracle.run(g, frames), c = dropped.run(g, frames);
        ASSERT_EQ(a.size(), b.size());
        for (size_t k = 0; k < a.size(); ++k) ASSERT_TRUE(a[k] == b[k]) << "graph " << i << " output " << k;
        caught += a != c;
    }
    std::printf("graphs %d, the negative control (no barrier inside a list) changed %d of them\n", graphs, caught);
    EXPECT_GT(caught, 0) << "no graph exposed a missing barrier: the test cannot see the hazard it guards";
    EXPECT_EQ(derived.dev->errorCount(), 0u);
    EXPECT_EQ(oracle.dev->errorCount(), 0u);
}

// The same graphs cut into several lists, recorded on as many threads at once and submitted together or one by one:
// every frame's memory now spans lists, so the joins carry the proof. The bits must equal Oracle's single list whatever
// the cut, the threading and the submission grouping; dropping the joins must change some graph.
TEST(Graph, ListsThreadsAndSubmissionsDoNotChangeBits) {
    Runner derived(gpu::SyncMode::Derived), oracle(gpu::SyncMode::Oracle), dropped(gpu::SyncMode::DropListJoins);
    if (!derived.dev || !oracle.dev || !dropped.dev) GTEST_SKIP() << "no device";
    const int graphs = std::getenv("PGL_GRAPHS") ? std::atoi(std::getenv("PGL_GRAPHS")) : 100;
    uint64_t rng = 2026121102;
    auto next = [&](uint32_t n) {
        rng = rng * 6364136223846793005ull + 1442695040888963407ull;
        return uint32_t(rng >> 33) % n;
    };
    int caught = 0;
    for (int i = 0; i < graphs; ++i) {
        const Graph g = randomGraph(rng);
        const uint32_t frames = 1 + uint32_t(i % 3);
        // A cut before every step that reads what the step before it wrote is where a join matters most.
        std::vector<size_t> cuts;
        for (size_t k = 1; k < g.steps.size(); ++k)
            if (next(3) == 0) cuts.push_back(k);
        const auto ref = oracle.run(g, frames);
        const auto a = derived.run(g, frames, cuts, true, false);
        const auto b = derived.run(g, frames, cuts, true, true);
        const auto c = derived.run(g, frames, cuts, false, i % 2 == 0);
        ASSERT_TRUE(a == ref) << "graph " << i << ": lists recorded on threads, one submission";
        ASSERT_TRUE(b == ref) << "graph " << i << ": lists recorded on threads, one submission each";
        ASSERT_TRUE(c == ref) << "graph " << i << ": lists recorded on one thread";
        caught += dropped.run(g, frames, cuts, true, false) != ref;
    }
    std::printf("graphs %d, the negative control (no join between lists) changed %d of them\n", graphs, caught);
    EXPECT_GT(caught, 0) << "no graph exposed a missing join: the test cannot see the hazard it guards";
    EXPECT_EQ(derived.dev->errorCount(), 0u);
    EXPECT_EQ(oracle.dev->errorCount(), 0u);
}

}  // namespace
