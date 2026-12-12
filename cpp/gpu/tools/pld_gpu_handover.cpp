// pld-gpu-handover: what handing a graph over costs on the CPU (N2's M1 report). For a small frame graph and a larger
// one, per API: the shape hash, the rules, the derivation, the memo's miss (shape, rules and derivation, the derivation
// stored) and hit (shape and lookup), and record() on the trace device with every pass opened and ended, dropped unsubmitted, and
// the same submitted and completed (the lowering included). One thread; the median of batches, in nanoseconds per graph.
//
//   pld-gpu-handover [--batches N]
#include "palladion/gpu/trace.h"

#include "../src/derive.h"
#include "../tests/builder.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace palladion::gpu;
using namespace palladion::gpu::testing;

namespace {

// A frame of a 2D scene as N5 would hand it: stream inputs, a compute prepass, a render pass into a colour and depth
// target, a resolve, a copy into readback. 6 slots, 8 passes, 3 lists, 2 segments.
PassGraph smallGraph() {
    Builder b;
    const uint32_t in = b.stream(4096), work = b.scratch(65536), counts = b.scratch(1024);
    const uint32_t color = b.texture(kTexColorTarget | kTexSampled | kTexStorage | kTexCopySrc, Format::RGBA8Unorm, 256, 256);
    const uint32_t depth = b.texture(kTexDepthTarget, Format::Depth32Float, 256, 256);
    const uint32_t out = b.readback(256 * 256 * 4);
    b.fill(counts);
    b.compute({{in, R, kStageCompute}, {work, W, kStageCompute}, {counts, RW, kStageCompute}});
    b.compute({{work, R, kStageCompute}, {counts, R, kStageIndirect}});
    b.render({{color, W, kStageColorTarget}, {depth, W, kStageDepthTarget}, {work, R, kStageVertex | kStageFragment}});
    b.compute({{color, RW, kStageCompute}});
    b.timestamp();
    b.copy(color, out);
    b.timestamp();
    return b.lists({3, 5}).segments({2}).build();
}

// A larger one: 40 passes over 16 slots, in 8 lists and 3 segments.
PassGraph largeGraph() {
    Builder b;
    std::vector<uint32_t> bufs, texs;
    for (int i = 0; i < 10; ++i) bufs.push_back(b.scratch(65536));
    for (int i = 0; i < 5; ++i) texs.push_back(b.texture(kTexColorTarget | kTexSampled | kTexStorage, Format::RGBA16Float, 256, 256));
    const uint32_t depth = b.texture(kTexDepthTarget, Format::Depth32Float, 256, 256);
    for (int i = 0; i < 10; ++i) b.compute({{bufs[size_t(i)], W, kStageCompute}});
    for (int i = 0; i < 10; ++i)
        b.compute({{bufs[size_t(i)], R, kStageCompute}, {bufs[size_t((i + 1) % 10)], i < 9 ? RW : R, kStageCompute}});
    for (int i = 0; i < 10; ++i)
        b.render({{texs[size_t(i % 5)], i < 5 ? W : RW, kStageColorTarget}, {depth, i == 0 ? W : RW, kStageDepthTarget},
                  {bufs[size_t(i)], R, kStageVertex}});
    for (int i = 0; i < 10; ++i) b.compute({{texs[size_t(i % 5)], R, kStageCompute}, {bufs[size_t(i)], RW, kStageCompute}});
    return b.lists({5, 10, 15, 20, 25, 30, 35}).segments({3, 6}).build();
}

double median(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

// The median over `batches` of the time per call of `body`, which runs `n` calls.
double timeIt(int batches, int n, const std::function<void(int)>& body) {
    std::vector<double> per;
    for (int b = 0; b < batches; ++b) {
        const auto t0 = std::chrono::steady_clock::now();
        body(n);
        const auto t1 = std::chrono::steady_clock::now();
        per.push_back(std::chrono::duration<double, std::nano>(t1 - t0).count() / n);
    }
    return median(per);
}

volatile uint64_t sink;

void measure(const char* name, const PassGraph& g, detail::Api api, int batches) {
    const int n = 2000;
    const bool metal = api == detail::Api::Metal;
    const double shape = timeIt(batches, n, [&](int k) {
        for (int i = 0; i < k; ++i) sink = sink + shapeOf(g).lo;
    });
    const double rules = timeIt(batches, n, [&](int k) {
        for (int i = 0; i < k; ++i) sink = sink + validate(g).size();
    });
    const double derivation = timeIt(batches, n, [&](int k) {
        for (int i = 0; i < k; ++i) sink = sink + detail::derive(g, api)->passes.size();
    });
    // A miss: an empty memo each call (made and destroyed outside the timed calls).
    std::vector<double> missPer;
    for (int b = 0; b < batches; ++b) {
        std::vector<std::unique_ptr<detail::Memo>> memos;
        for (int i = 0; i < n; ++i) memos.push_back(std::make_unique<detail::Memo>());
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < n; ++i) sink = sink + memos[size_t(i)]->get(g, api)->passes.size();
        const auto t1 = std::chrono::steady_clock::now();
        missPer.push_back(std::chrono::duration<double, std::nano>(t1 - t0).count() / n);
    }
    const double miss = median(missPer);
    detail::Memo warm;
    warm.get(g, api);
    const double hit = timeIt(batches, n, [&](int k) {
        for (int i = 0; i < k; ++i) sink = sink + warm.get(g, api)->passes.size();
    });

    // record() on the trace device, then the same submitted and completed.
    auto dev = trace::TraceDevice::create(metal ? DeviceClass::AppleTile : DeviceClass::VulkanCore);
    Device& d = dev->device();
    Reservation res;
    res.scratch = 2 << 20, res.stream = 64 << 10, res.readback = 1 << 20, res.textures = 16 << 20;
    auto recordAll = [&](const std::shared_ptr<Frame>& f) {
        auto r = d.record(f, g);
        auto refused = [&](uint32_t p) {
            std::fprintf(stderr, "%s graph, pass %u: %s\n", name, p, r->refusal().c_str());
            std::exit(1);
        };
        for (uint32_t l = 0; l < g.lists.size(); ++l) {
            List* list = r->list(l);
            if (!list) refused(g.lists[l].firstPass);
            for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) {
                const PassDecl& pd = g.passes[p];
                switch (pd.kind) {
                    case PassKind::Compute: {
                        auto e = list->compute(p);
                        if (!e) refused(p);
                        e->end();
                        break;
                    }
                    case PassKind::Render: {
                        std::vector<Attachment> atts;
                        for (uint32_t i = 0; i < pd.useCount; ++i) {
                            const UseDecl& u = g.uses[pd.firstUse + i];
                            if (!(u.stages & (kStageColorTarget | kStageDepthTarget))) continue;
                            Attachment a;
                            a.use = i, a.load = u.access != Access::Write, a.store = true;
                            atts.push_back(a);
                        }
                        auto e = list->render(p, atts);
                        if (!e) refused(p);
                        e->end();
                        break;
                    }
                    case PassKind::Copy: list->copy(p, 0, 0, 16); break;
                    case PassKind::Fill: list->fill(p, 0, 16, 0); break;
                    case PassKind::Timestamp: list->timestamp(p); break;
                    default: break;
                }
            }
            list->end();
        }
        return r;
    };
    const int m = 200;
    std::vector<double> recPer, cyclePer;
    for (int b = 0; b < batches; ++b) {
        Admission a = d.admit(d.frameBudget(), res);
        if (!a.frame) {
            std::fprintf(stderr, "admission refused: %s\n", a.what.c_str());
            std::exit(1);
        }
        for (uint32_t s = 0; s < g.slots.size(); ++s)
            if (g.slots[s].memory == Memory::Stream) a.frame->stream(g.slots[s].key, g.slots[s].bytes);
        {
            auto r = recordAll(a.frame);
            if (r->state() != RecordingState::Recording) {
                std::fprintf(stderr, "recording refused: %s\n", r->refusal().c_str());
                std::exit(1);
            }
        }
        // A recording dropped unsubmitted gives its memory back at once.
        auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < m; ++i) recordAll(a.frame);
        auto t1 = std::chrono::steady_clock::now();
        recPer.push_back(std::chrono::duration<double, std::nano>(t1 - t0).count() / m);
        t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < m; ++i) {
            auto r = recordAll(a.frame);
            std::vector<SegmentRef> refs;
            for (uint32_t s = 0; s < r->segments(); ++s) refs.push_back({r, s});
            d.submit(refs);
            dev->completeAll();
        }
        t1 = std::chrono::steady_clock::now();
        cyclePer.push_back(std::chrono::duration<double, std::nano>(t1 - t0).count() / m);
        a.frame->release();
        dev->completeAll();
    }
    std::printf("%-6s %-7s %3zu passes %3zu slots | shape %7.0f | rules %7.0f | derive %7.0f | memo miss %7.0f | "
                "memo hit %6.0f | record %8.0f | record+submit+complete %8.0f\n",
                name, metal ? "metal" : "vulkan", g.passes.size(), g.slots.size(), shape, rules, derivation, miss, hit,
                median(recPer), median(cyclePer));
}

}  // namespace

int main(int argc, char** argv) {
    int batches = 21;
    for (int i = 1; i < argc; ++i)
        if (!std::strcmp(argv[i], "--batches") && i + 1 < argc) batches = std::max(1, std::atoi(argv[++i]));
    double load[3] = {0, 0, 0};
    getloadavg(load, 3);
    std::printf("pld-gpu-handover: ns per graph, median of %d batches; one-minute load %.1f\n", batches, load[0]);
    const PassGraph small = smallGraph(), large = largeGraph();
    if (!validate(small).empty() || !validate(large).empty()) {
        std::fprintf(stderr, "graph invalid: %s%s\n", validate(small).c_str(), validate(large).c_str());
        return 1;
    }
    for (detail::Api api : {detail::Api::Vulkan, detail::Api::Metal}) {
        measure("small", small, api, batches);
        measure("large", large, api, batches);
    }
    return 0;
}
