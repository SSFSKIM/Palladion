// pld-gpu-digest: digests of what a change that must leave the layer's existing forms untouched must leave unchanged,
// printed one per line so that two heads' outputs compare with diff (evidence, not a test: it asserts nothing). Built
// only from interfaces older than the indexed draw, so the same file builds at an earlier head.
//  - window: over the differential generator's seeds (PALLADION_DIGEST_SEEDS, default 1..1024) at its defaults, with
//    vertex stores and without: every graph's shape, and per API its derivation's dependencies and seeds and every
//    list's lowered commands under Derived and Oracle;
//  - uploads: on the trace device of each class (and Vulkan with the transfer queue), a fixed run of resident byte
//    ranges staged and committed in batches, ridden by flushes and by frames' submissions: every submission's head
//    commands and transfer waits as the backend is given them.
//
//   pld-gpu-digest
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "../src/derive.h"
#include "../tests/battery/differential.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace palladion::gpu {
namespace {

struct Fnv {
    uint64_t h = 1469598103934665603ull;
    void word(uint64_t v) {
        for (int i = 0; i < 8; ++i) h = (h ^ ((v >> (8 * i)) & 0xFF)) * 1099511628211ull;
    }
    void dep(const detail::Dep& d) { word(d.srcStages), word(d.srcAccess), word(d.dstStages), word(d.dstAccess); }
    void command(const detail::Command& c) {
        word(c.kind), word(uint64_t(c.encoder)), word(c.pass);
        if (c.kind == detail::Command::Barrier)
            word(c.barrier.kind), dep(c.barrier.dep), word(c.barrier.full), word(c.barrier.widened);
    }
};

uint32_t envOr(const char* name, uint32_t fallback) {
    const char* v = std::getenv(name);
    return v && *v ? uint32_t(std::strtoul(v, nullptr, 10)) : fallback;
}

void window() {
    const uint32_t seeds = envOr("PALLADION_DIGEST_SEEDS", 1024);
    Fnv shapes, derivations[2], lowerings[2][2];
    uint64_t graphs = 0;
    for (bool vertexWrites : {false, true}) {
        battery::GenOptions go;
        go.vertexWrites = vertexWrites;
        for (uint32_t seed = 1; seed <= seeds; ++seed) {
            uint32_t dropped = 0;
            for (const battery::GenGraph& G : battery::seedGraphs(seed, go, dropped)) {
                const PassGraph& g = G.g;
                ++graphs;
                const Hash128 s = shapeOf(g);
                shapes.word(s.lo), shapes.word(s.hi);
                const std::vector<detail::Seed> seedsOf(g.slots.size());
                for (int a = 0; a < 2; ++a) {
                    const auto d = detail::derive(g, a ? detail::Api::Metal : detail::Api::Vulkan);
                    Fnv& f = derivations[a];
                    for (const detail::PassSync& p : d->passes) {
                        for (const detail::Dep& x : p.dep) f.dep(x);
                        f.word(p.firstSeed), f.word(p.seedCount), f.word(p.beginsEncoder), f.word(uint64_t(p.encoder));
                    }
                    for (const detail::SeedRef& r : d->seeds)
                        f.word(r.slot), f.word(r.writes), f.word(r.reads), f.word(r.dstStages), f.word(r.dstAccess);
                    for (const detail::Dep& x : d->segmentHost) f.dep(x);
                    for (int m = 0; m < 2; ++m)
                        for (uint32_t l = 0; l < g.lists.size(); ++l) {
                            std::vector<detail::Command> cmds;
                            detail::lowerList(cmds, g, *d, l, m ? SyncMode::Oracle : SyncMode::Derived, Mutation::None,
                                              seedsOf);
                            for (const detail::Command& c : cmds) lowerings[a][m].command(c);
                        }
                }
            }
        }
    }
    std::printf("window seeds 1..%u: %llu graphs\n", seeds, (unsigned long long)graphs);
    std::printf("window shapes %016llx\n", (unsigned long long)shapes.h);
    for (int a = 0; a < 2; ++a) {
        const char* api = a ? "metal" : "vulkan";
        std::printf("window %s derivations %016llx\n", api, (unsigned long long)derivations[a].h);
        std::printf("window %s lowered derived %016llx\n", api, (unsigned long long)lowerings[a][0].h);
        std::printf("window %s lowered oracle %016llx\n", api, (unsigned long long)lowerings[a][1].h);
    }
}

void uploads(const char* name, DeviceClass cls, bool transfer) {
    DeviceOptions o;
    o.transferQueue = transfer;
    DeviceFacts facts = trace::factsFor(cls);
    facts.transferQueue = transfer;
    auto t = trace::TraceDevice::create(cls, facts, o);
    Device& d = t->device();
    std::vector<std::shared_ptr<ResidentRange>> held;
    for (uint32_t batch = 0; batch < 12; ++batch) {
        for (uint32_t i = 0; i <= batch % 3; ++i) {
            auto r = d.allocate(d.residentBudget(), 256 * (1 + (batch + i) % 5), "range");
            auto st = d.stage(r);
            st->commit();
            held.push_back(r);
        }
        if (batch % 2) {
            d.flushUploads();
        } else {
            testing::Builder b;
            b.compute({{b.scratch(), Access::Write, kStageCompute}});
            const PassGraph g = b.build();
            Admission a = d.admit(d.frameBudget(), d.need(g));
            auto rec = d.record(a.frame, g);
            rec->pin(held.back());
            rec->list(0)->compute(0)->end();
            rec->list(0)->end();
            const SegmentRef ref{rec, 0};
            d.submit({&ref, 1});
            a.frame->release();
        }
        t->completeAll();
    }
    Fnv f;
    uint64_t barriers = 0;
    for (Serial s : t->submitted()) {
        auto rec = t->submission(s);
        if (!rec) continue;
        f.word(rec->queue);
        for (const detail::Command& c : rec->head) f.command(c), barriers += c.kind == detail::Command::Barrier;
        for (const auto& w : rec->waits) f.word(w.serial), f.word(w.stages);
    }
    std::printf("uploads %s: %zu submissions, %llu head barriers, digest %016llx\n", name, t->submitted().size(),
                (unsigned long long)barriers, (unsigned long long)f.h);
}

}  // namespace
}  // namespace palladion::gpu

int main() {
    using namespace palladion::gpu;
    window();
    uploads("vulkan", DeviceClass::VulkanCore, false);
    uploads("vulkan transfer", DeviceClass::VulkanCore, true);
    uploads("metal", DeviceClass::AppleTile, false);
    return 0;
}
