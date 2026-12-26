// The battery's graphs on the CPU (no GPU): every graph the differential generator makes, under every option the
// battery and the negative controls use, is valid (NX4) and records whole on the trace device of each class, every
// pass accepted. A generator that made a graph the layer refuses would fail on a GPU host, after its time was spent.
#include "palladion/gpu/trace.h"

#include "differential.h"

#include "../../src/core.h"
#include "../../src/derive.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <random>
#include <set>

namespace shaders = palladion::gpu::battery;

namespace palladion::gpu::battery {
namespace {

// Declared after its trace device: what a case left undelivered, at a failed assertion, completes before the device
// closes, as the close's contract asks (gpu.h, Device).
struct Completed {
    trace::TraceDevice& t;
    ~Completed() { t.completeAll(); }
};

void recordsWhole(DeviceClass cls, const GenOptions& o, uint32_t firstSeed, uint32_t seeds) {
    DeviceOptions opts;
    opts.budgets.frame = opts.budgets.resident = opts.budgets.derived = opts.budgets.surface = 1ull << 30;
    auto t = trace::TraceDevice::create(cls, opts);
    const Completed completed{*t};
    Device& d = t->device();
    GenPipelines P(d);
    uint64_t passes = 0, kinds[5] = {};
    for (uint32_t seed = firstSeed; seed < firstSeed + seeds; ++seed) {
        const GenGraph G = generate(seed, o);
        ASSERT_EQ(validate(G.g), "") << "seed " << seed;
        passes += G.g.passes.size();
        for (const Op& op : G.ops) ++kinds[op.kind];
        auto f = testkit::admit(d, G.g);
        ASSERT_TRUE(f) << "seed " << seed;
        writeStreamArgs(G, *f);
        auto r = d.record(f, G.g);
        ASSERT_EQ(r->state(), RecordingState::Recording) << "seed " << seed << ": " << r->refusal();
        for (uint32_t l = 0; l < G.g.lists.size(); ++l) {
            List* list = r->list(l);
            for (uint32_t p = G.g.lists[l].firstPass; p < G.g.lists[l].firstPass + G.g.lists[l].passCount; ++p)
                ASSERT_TRUE(recordOp(G, P, *list, p)) << "seed " << seed << ", pass " << p << ": " << r->refusal();
            ASSERT_TRUE(list->end()) << "seed " << seed << ": " << r->refusal();
        }
        for (uint32_t s = 0; s < G.g.segments.size(); ++s) {
            const SegmentRef ref{r, s};
            ASSERT_NE(d.submit({&ref, 1}), 0u) << "seed " << seed << ": " << r->refusal();
        }
        t->completeAll();
        f->release();
        ASSERT_EQ(d.errorCount(), 0u) << "seed " << seed;
    }
    // The vocabulary is exercised: every kind of pass appears.
    EXPECT_GT(passes, uint64_t(seeds) * 4);
    for (int k = 0; k < 5; ++k)
        if (k != Op::Args || o.gpuArgs) EXPECT_GT(kinds[k], 0u) << "no op of kind " << k;
}

// ---- Issue #343's rule on the lowering (derive.cpp, computeSrc) -------------------------------------------------------

// Every barrier the submissions record (the head's, the lists', the segments' ends'); the derived ones, in the lists'
// commands; and those of the derived ones whose source names only transfer stages. The upload batch's barrier at the
// head and a segment's host barrier at its end are not derived per pass, and the rule leaves them as they are.
struct Sources {
    uint64_t all = 0, derived = 0, widened = 0, transferOnly = 0;
    std::string first;
    static uint64_t barriersIn(const std::vector<detail::Command>& cmds) {
        return uint64_t(std::count_if(cmds.begin(), cmds.end(),
                                      [](const detail::Command& c) { return c.kind == detail::Command::Barrier; }));
    }
    void add(const std::vector<std::shared_ptr<const detail::SubmissionRec>>& subs, const std::string& what) {
        for (const auto& rec : subs) {
            all += barriersIn(rec->head);
            for (const detail::SegmentRec& seg : rec->segments) {
                all += barriersIn(seg.end);
                for (size_t l = 0; l < seg.lists.size(); ++l)
                    for (const detail::Command& c : seg.lists[l]) {
                        if (c.kind != detail::Command::Barrier) continue;
                        ++all;
                        if (c.barrier.full) continue;
                        ++derived;
                        widened += c.barrier.widened;
                        if (!detail::transferOnlySource(c.barrier.dep.srcStages)) continue;
                        if (!transferOnly++)
                            first = what + ", submission " + std::to_string(rec->serial) + ", list " + std::to_string(l) +
                                    ": a source of transfer stages only (" + std::to_string(c.barrier.dep.srcStages) +
                                    "), before stages " + std::to_string(c.barrier.dep.dstStages);
                    }
            }
        }
    }
};

// The submissions a trace device of the Vulkan class makes when `graphs` are recorded as the differential runs them
// (runPacks: each graph in a frame of its own, in packs of one to four graphs a submission, segment by segment, three
// submissions in flight), added to `into` while the device is open (a submission's record holds the lists' native
// recordings, which are the device's). With one graph, the fresh-memory mode's form (each graph alone).
void packedOnVulkan(const std::vector<GenGraph>& graphs, uint32_t packSeed, Sources& into, const std::string& what) {
    DeviceOptions opts;
    opts.budgets.frame = opts.budgets.resident = opts.budgets.derived = opts.budgets.surface = 1ull << 30;
    auto t = trace::TraceDevice::create(DeviceClass::VulkanCore, opts);
    const Completed completed{*t};
    Device& d = t->device();
    GenPipelines P(d);
    std::mt19937 rng(packSeed);
    std::vector<std::shared_ptr<Frame>> frames;
    size_t next = 0;
    while (next < graphs.size()) {
        const size_t packSize = std::min<size_t>(1 + rng() % 4, graphs.size() - next);
        std::vector<std::shared_ptr<Recording>> recs;
        uint32_t segments = 0;
        for (size_t i = next; i < next + packSize; ++i) {
            auto f = testkit::admit(d, graphs[i].g);
            EXPECT_TRUE(f);
            if (!f) return;
            writeStreamArgs(graphs[i], *f);
            recs.push_back(d.record(f, graphs[i].g));
            EXPECT_EQ(recs.back()->state(), RecordingState::Recording) << recs.back()->refusal();
            frames.push_back(f);
            segments = std::max(segments, uint32_t(graphs[i].g.segments.size()));
        }
        for (uint32_t s = 0; s < segments; ++s) {
            std::vector<SegmentRef> refs;
            for (size_t k = 0; k < packSize; ++k) {
                const GenGraph& G = graphs[next + k];
                if (s >= G.g.segments.size()) continue;
                for (uint32_t l = G.g.segments[s].firstList; l < G.g.segments[s].firstList + G.g.segments[s].listCount; ++l) {
                    List* list = recs[k]->list(l);
                    for (uint32_t p = G.g.lists[l].firstPass; p < G.g.lists[l].firstPass + G.g.lists[l].passCount; ++p)
                        EXPECT_TRUE(recordOp(G, P, *list, p)) << recs[k]->refusal();
                    EXPECT_TRUE(list->end());
                }
                refs.push_back({recs[k], s});
            }
            EXPECT_NE(d.submit(refs), 0u);
            while (t->pending().size() > 3) t->complete();
        }
        next += packSize;
    }
    t->completeAll();
    for (auto& f : frames) f->release();
    std::vector<std::shared_ptr<const detail::SubmissionRec>> subs;
    for (Serial s : t->submitted()) subs.push_back(t->submission(s));
    into.add(subs, what);
}

// The rule over the battery's graphs as the NVIDIA hosts run them (vertex stores): the fixed seeds packed as the warmed
// run packs them, and the fresh window's seeds 1..1024, each graph alone (the fresh-memory mode) and packed. No derived
// barrier on Vulkan has a source that names only the transfer stage. Prints the barriers over seeds 1..24 (the
// lowering's cost; 1,800 before and after the rule, which adds none).
TEST(ComputeSrc, NoDerivedBarrierOnVulkanHasATransferOnlySource) {
    GenOptions o;
    o.vertexWrites = true;
    Sources fixed24, fixed, window;
    for (uint32_t seed : fixedSeeds()) {
        uint32_t dropped = 0;
        packedOnVulkan(seedGraphs(seed, o, dropped), seed, seed <= 24 ? fixed24 : fixed, "fixed seed " + std::to_string(seed));
    }
    for (uint32_t seed = 1; seed <= 1024; ++seed) {
        uint32_t dropped = 0;
        const std::vector<GenGraph> graphs = seedGraphs(seed, o, dropped);
        packedOnVulkan(graphs, seed, window, "seed " + std::to_string(seed) + " packed");
        for (size_t gi = 0; gi < graphs.size(); ++gi) {
            std::vector<GenGraph> one;
            one.push_back(graphs[gi]);
            packedOnVulkan(one, seed, window, "seed " + std::to_string(seed) + " graph " + std::to_string(gi));
        }
        if (::testing::Test::HasFailure()) return;
    }
    const auto line = [](const Sources& x) {
        return std::to_string(x.all) + " barriers, " + std::to_string(x.derived) + " derived, " +
               std::to_string(x.widened) + " widened by the rule, " + std::to_string(x.transferOnly) +
               " with a transfer-only source";
    };
    std::printf("[compute-src] fixed seeds 1..24: %s; fixed seeds 37 and 670: %s; seeds 1..1024 packed and each graph "
                "alone: %s\n",
                line(fixed24).c_str(), line(fixed).c_str(), line(window).c_str());
    EXPECT_EQ(fixed24.transferOnly + fixed.transferOnly, 0u) << "first: " << (fixed24.first.empty() ? fixed.first : fixed24.first);
    EXPECT_EQ(window.transferOnly, 0u) << "first: " << window.first;
    EXPECT_GT(fixed24.widened, 0u) << "the rule widened nothing over the fixed seeds: vacuous";
}

// ---- The structural shapes the fixed seeds hold (the plan's #343 item, ruling 3) ---------------------------------------

const char* kindName(int k) {
    static const char* n[] = {"compute", "render", "copy", "fill", "args"};
    return n[k];
}

// Issue #343's structural signature in a graph alone (each a list of it; two lists of one segment are adjacent command
// buffers of one submission): a list whose last pass W is a copy or fill writing slot Y, with a dependency on its list's
// pass before it, itself a copy or fill, from copies and fills only; the next list of the segment begins with a copy or
// fill that needs no dependency, holds only copies and fills up to a copy R reading Y, and R's dependency (on W's write,
// an earlier list's) is from copies and fills only. Found from the derivation's dependencies, which the shape is stated in.
// Returns the passes W and R of the first such pair, or none.
std::pair<uint32_t, uint32_t> signature343(const GenGraph& G) {
    const PassGraph& g = G.g;
    if (g.passes.empty()) return {~0u, ~0u};
    const auto d = detail::derive(g, detail::Api::Vulkan);
    std::vector<const Op*> by(g.passes.size(), nullptr);
    for (const Op& x : G.ops) by[x.pass] = &x;
    auto transfer = [&](uint32_t p) { return by[p]->kind == Op::Copy || by[p]->kind == Op::Fill; };
    auto depOf = [&](uint32_t p) {
        detail::Dep all = d->passes[p].dep[detail::kSameEncoder];
        all.merge(d->passes[p].dep[detail::kEarlierList]);
        return all;
    };
    for (uint32_t l = 0; l + 1 < g.lists.size(); ++l) {
        if (d->segmentOfList[l] != d->segmentOfList[l + 1]) continue;
        const ListDecl& a = g.lists[l];
        const ListDecl& b = g.lists[l + 1];
        if (a.passCount < 2) continue;
        const uint32_t w = a.firstPass + a.passCount - 1;
        const detail::Dep& wd = d->passes[w].dep[detail::kSameEncoder];
        if (!transfer(w) || !transfer(w - 1) || by[w]->dst == ~0u || !wd.any() || wd.srcStages != kStageCopy) continue;
        const uint32_t y = by[w]->dst;
        if (!transfer(b.firstPass) || depOf(b.firstPass).any()) continue;
        for (uint32_t r = b.firstPass + 1; r < b.firstPass + b.passCount && transfer(r); ++r) {
            if (by[r]->kind != Op::Copy || by[r]->src0 != y) continue;
            const detail::Dep e = depOf(r);
            if (d->passes[r].dep[detail::kEarlierList].any() && e.srcStages == kStageCopy) return {w, r};
            break;
        }
    }
    return {~0u, ~0u};
}

// A graph's structural shapes: for each write, the next use of the slot that reads it, by (writer's kind, reader's kind,
// the same list / an earlier list of the segment / an earlier segment, the reader first in its list or not); and #343's
// signature as a shape of its own.
std::set<std::string> shapesOf(const GenGraph& G) {
    std::set<std::string> out;
    const PassGraph& g = G.g;
    if (g.passes.empty()) return out;
    std::vector<uint32_t> listOf(g.passes.size()), segOf(g.lists.size());
    for (uint32_t l = 0; l < g.lists.size(); ++l)
        for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) listOf[p] = l;
    for (uint32_t sg = 0; sg < g.segments.size(); ++sg)
        for (uint32_t l = g.segments[sg].firstList; l < g.segments[sg].firstList + g.segments[sg].listCount; ++l) segOf[l] = sg;
    std::vector<const Op*> by(g.passes.size(), nullptr);
    for (const Op& x : G.ops) by[x.pass] = &x;
    for (uint32_t w = 0; w < g.passes.size(); ++w) {
        const PassDecl& wp = g.passes[w];
        for (uint32_t u = wp.firstUse; u < wp.firstUse + wp.useCount; ++u) {
            if (g.uses[u].access == Access::Read || g.uses[u].stages == 0) continue;
            const uint32_t slot = g.uses[u].slot;
            for (uint32_t r = w + 1; r < g.passes.size(); ++r) {
                const PassDecl& rp = g.passes[r];
                bool reads = false, writes = false;
                for (uint32_t v = rp.firstUse; v < rp.firstUse + rp.useCount; ++v)
                    if (g.uses[v].slot == slot && g.uses[v].stages)
                        reads |= g.uses[v].access != Access::Write, writes |= g.uses[v].access != Access::Read;
                if (!reads && !writes) continue;
                if (reads) {
                    const char* rel = listOf[r] == listOf[w]                 ? "same list"
                                      : segOf[listOf[r]] == segOf[listOf[w]] ? "earlier list"
                                                                             : "earlier segment";
                    const bool first = g.lists[listOf[r]].firstPass == r;
                    out.insert(std::string(kindName(by[w]->kind)) + " -> " + kindName(by[r]->kind) + ", " + rel + ", reader " +
                               (first ? "first in its list" : "after its list's first"));
                }
                break;
            }
        }
    }
    if (signature343(G).first != ~0u) out.insert("#343's signature");
    // An indexed draw's fetch, whose writer is the upload of its pack's index range (at the head of the pack's first
    // submission): the reader first in its list or not.
    for (uint32_t p = 0; p < g.passes.size(); ++p)
        if (g.passes[p].flags & kPassIndexPinned)
            out.insert(std::string("upload -> indexed render, reader ") +
                       (g.lists[listOf[p]].firstPass == p ? "first in its list" : "after its list's first"));
    return out;
}

// The battery's fixed seeds (fixedSeeds(): the differential's) hold every structural shape a wider window holds, #343's
// signature among them. A failure here is answered by adding a seed to the fixed set, never by narrowing the shapes.
// PALLADION_SHAPES_SEEDS widens the window (default 1024); PALLADION_SHAPES_LIST=1 prints the window's signature graphs.
TEST(BatteryShapes, TheFixedSeedsHoldTheWindowsShapes) {
    GenOptions o;
    o.vertexWrites = true;
    o.indexedPercent = 33;  // as Differential.IndexedDerivedEqualsOracleAndItsPlainTwin draws them; nothing else moves
    std::map<std::string, std::string> fixed, window;  // shape -> the first seed/graph holding it
    std::vector<std::string> signatureGraphs;
    const uint32_t seeds = envOr("PALLADION_SHAPES_SEEDS", 1024);
    const std::vector<uint32_t> fixedSet = fixedSeeds();
    for (uint32_t seed : fixedSet) {
        uint32_t dropped = 0;
        for (const GenGraph& G : seedGraphs(seed, o, dropped))
            for (const std::string& s : shapesOf(G)) fixed.emplace(s, std::to_string(seed));
    }
    for (uint32_t seed = 1; seed <= seeds; ++seed) {
        uint32_t dropped = 0;
        const std::vector<GenGraph> graphs = seedGraphs(seed, o, dropped);
        for (uint32_t gi = 0; gi < graphs.size(); ++gi) {
            const std::string id = std::to_string(seed) + "/" + std::to_string(gi);
            for (const std::string& s : shapesOf(graphs[gi])) window.emplace(s, id);
            if (signature343(graphs[gi]).first != ~0u) signatureGraphs.push_back(id);
        }
    }
    std::string missing, list;
    for (const auto& [shape, at] : window)
        if (!fixed.count(shape)) missing += "\n  " + shape + " (first at " + at + ")";
    for (const std::string& id : signatureGraphs) list += " " + id;
    std::printf("[shapes] seeds 1..%u: %zu shapes, %zu in the fixed seeds; #343's signature in %zu graphs%s%s\n", seeds,
                window.size(), fixed.size(), signatureGraphs.size(), std::getenv("PALLADION_SHAPES_LIST") ? ":" : "",
                std::getenv("PALLADION_SHAPES_LIST") ? list.c_str() : "");
    EXPECT_TRUE(missing.empty()) << "shapes of the window the fixed seeds lack (add a seed to the fixed set):" << missing;
}

TEST(BatteryGraphs, TheDifferentialsGraphsRecordWhole) {
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
        GenOptions o;
        o.vertexWrites = true;
        recordsWhole(c, o, 1, 300);
        // The negative controls' graphs (mutations_test.cpp): larger, and without GPU-written arguments (the hang rule).
        GenOptions m;
        m.width = 64, m.maxIters = 64, m.gpuArgs = false;
        recordsWhole(c, m, 1000, 64);
    }
}

// The plan's M3 extensions on the CPU: every successive graph a cut makes, and every graph of a product scenario (the
// readers in both forms and the producer), is valid; a cut keeps what a later graph carries and passes through the
// graphs between; and a product scenario's runs, in each of the three states, and the cut graphs' packs run whole on a
// trace device whose submissions complete on their own, under Derived and Oracle, with no error and every capture
// read in a hook.
TEST(BatteryGraphs, SuccessiveGraphsAndProductScenariosAreValidAndRunWhole) {
    uint32_t cut = 0, parts = 0, carried = 0, passThrough = 0;
    for (uint32_t seed = 1; seed <= 200; ++seed) {
        GenOptions o;
        o.vertexWrites = true;
        GenGraph G = generate(seed, o);
        cutIntoGraphs(G, seed);
        if (G.parts.empty()) continue;
        ++cut, parts += uint32_t(G.parts.size());
        uint32_t passes = 0;
        for (const GenPart& p : G.parts) {
            ASSERT_EQ(validate(p.g), "") << "seed " << seed;
            passes += uint32_t(p.g.passes.size());
            for (uint32_t s = 0; s < p.g.slots.size(); ++s) {
                carried += p.g.slots[s].carried;
                bool used = false;
                for (const UseDecl& u : p.g.uses) used |= u.slot == s;
                passThrough += !used;
            }
        }
        ASSERT_EQ(passes, G.g.passes.size()) << "seed " << seed;
    }
    EXPECT_GT(cut, 50u);
    EXPECT_GT(carried, 50u);
    EXPECT_GT(passThrough, 0u) << "no slot passed through a graph that does not use it";
    std::printf("[graphs] %u of 200 graphs cut, into %u graphs; %u carried slots, %u passed through\n", cut, parts,
                carried, passThrough);
    for (uint32_t seed = 1; seed <= 40; ++seed) {
        const ProductScenario sc = productScenario(seed, GenOptions{});
        ASSERT_EQ(validate(sc.producer.g), "") << "seed " << seed;
        for (const auto* forms : {&sc.miss, &sc.hit})
            for (const GenGraph& G : *forms) {
                ASSERT_EQ(validate(G.g), "") << "seed " << seed;
                for (const GenPart& p : G.parts) ASSERT_EQ(validate(p.g), "") << "seed " << seed;
            }
    }
    for (DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
        for (SyncMode sync : {SyncMode::Derived, SyncMode::Oracle})
            for (uint32_t seed = 1; seed <= 12; ++seed) {
                DeviceOptions opts;
                opts.sync = sync;
                auto d = trace::TraceDevice::running(c, opts, 50);
                ASSERT_TRUE(d);
                const ProductScenario sc = productScenario(seed, GenOptions{});
                PackOptions po;
                po.packSeed = seed;
                size_t captures = ~size_t(0);
                for (Produced when : {Produced::Here, Produced::InFlight, Produced::Complete}) {
                    const auto out = runProductScenario(*d, sc, when, po);
                    ASSERT_EQ(out.size(), sc.hit.size()) << producedName(when);
                    size_t n = 0;
                    for (const auto& g : out)
                        for (const auto& cap : g) {
                            ASSERT_EQ(cap.size(), 16u * 16u * 4u) << "a capture not read in its hook";
                            ++n;
                        }
                    if (captures == ~size_t(0)) captures = n;
                    ASSERT_EQ(n, captures) << producedName(when);
                }
                std::vector<GenGraph> graphs;
                for (uint32_t k = 0; k < 6; ++k) {
                    graphs.push_back(generate(seed * 8 + k, GenOptions{}));
                    cutIntoGraphs(graphs.back(), seed * 8 + k);
                }
                for (bool threads : {false, true}) {
                    po.threads = threads;
                    const auto out = runPacks(*d, graphs, po);
                    ASSERT_EQ(out.size(), graphs.size());
                    for (size_t i = 0; i < out.size(); ++i) ASSERT_EQ(out[i].size(), graphs[i].captures.size());
                }
                d->wait(d->mark());
                ASSERT_EQ(d->errorCount(), 0u) << "seed " << seed;
                ASSERT_EQ(d->frameBudget().used(), 0u) << "seed " << seed;
            }
}

// A graph whose generation steps all found nothing live (gpu-fuzz's window meets three, Differential's graphs
// seed * 8 + k at seeds 399, 727 and 794) gets one fill and its capture, at each option the battery sets.
TEST(BatteryGraphs, AGraphWhoseStepsFoundNothingLiveGetsOneFill) {
    for (bool vertexWrites : {false, true})
        for (bool oneList : {false, true}) {
            GenOptions o;
            o.vertexWrites = vertexWrites, o.oneList = oneList;
            for (uint32_t s : {399u * 8, 727u * 8, 794u * 8 + 2}) {
                const GenGraph G = generate(s, o);
                ASSERT_EQ(G.ops.size(), 2u) << "graph " << s;
                EXPECT_EQ(G.ops[0].kind, Op::Fill);
                EXPECT_TRUE(G.ops[1].kind == Op::Copy && G.ops[1].capture && G.ops[1].src0 == G.ops[0].dst);
                EXPECT_EQ(G.g.passes.size(), 2u);
            }
        }
}

// The trace device takes a module the shader tool built, code and all, and reads only its description: a compute
// pipeline's threads per group are its entry's and a render pipeline's are 0, and a pushed block is checked against the
// size the tool recorded, as on any device. csWrite reads gWrite; vsFull reads no block and fsValue reads gDraw.
TEST(TraceDevice, MakesPipelinesFromAToolBuiltModuleAndChecksItsPushedBlock) {
    for (DeviceClass cls : {DeviceClass::AppleTile, DeviceClass::VulkanCore}) {
        auto t = trace::TraceDevice::create(cls);
        const Completed completed{*t};
        Device& d = t->device();
        Kernels k(d);
        auto write = k.compute(shaders::basics(), "csWrite");
        auto draw = k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint);
        ASSERT_TRUE(write && draw);
        uint32_t threads = 0;
        for (const ShaderEntry& e : shaders::basics()->entries)
            if (e.name == "csWrite") threads = e.threads[0] * e.threads[1] * e.threads[2];
        EXPECT_GT(threads, 0u);
        EXPECT_EQ(write->groupThreads(), threads);
        EXPECT_EQ(draw->groupThreads(), 0u);
        EXPECT_EQ(write->pushBytes(), uint32_t(sizeof(WritePush)));
        EXPECT_EQ(draw->pushBytes(), uint32_t(sizeof(DrawPush)));
        auto f = testkit::admit(d, [] {
            Builder b;
            b.scratch(256);
            return b.build();
        }());
        ASSERT_TRUE(f);
        uint8_t push[kPushBytes];
        std::ranges::fill(push, uint8_t(1));  // no pointer is null, and the device reads through none
        const auto dispatch = [&](uint32_t bytes) {
            Builder b;
            const uint32_t s = b.scratch(256);
            b.compute({{s, W, kStageCompute}});
            auto r = d.record(f, b.build());
            PassEncoder* e = r->list(0)->compute(0);
            e->dispatch(write.get(), push, bytes, 1);
            const std::string why = r->refusal();
            if (r->state() == RecordingState::Recording) e->end(), r->list(0)->end();
            return why;
        };
        const auto drawWith = [&](uint32_t bytes) {
            Builder b;
            const uint32_t tex = b.texture(kTexColorTarget, Format::R32Uint, 4, 4);
            b.render({{tex, W, kStageColorTarget}});
            auto r = d.record(f, b.build());
            Attachment a;
            PassEncoder* e = r->list(0)->render(0, {&a, 1});
            e->draw(draw.get(), push, bytes, 3);
            const std::string why = r->refusal();
            if (r->state() == RecordingState::Recording) e->end(), r->list(0)->end();
            return why;
        };
        EXPECT_EQ(dispatch(sizeof(WritePush)), "");
        EXPECT_NE(dispatch(sizeof(WritePush) - 4).find("a pushed block of"), std::string::npos);
        EXPECT_EQ(drawWith(sizeof(DrawPush)), "");
        EXPECT_NE(drawWith(sizeof(DrawPush) + 4).find("a pushed block of"), std::string::npos);
        f->release();
    }
}

// The hazard proof on the trace device, which has no validation: on a Vulkan-class one it is not proven, and says
// why; on an Apple-class one there is no hazard tracking to prove. It needs no PALLADION_GPU_MUTATIONS, and does not
// widen the guard: a mutated device asked for outside it is still refused.
TEST(HazardProof, OnTheTraceDeviceItIsNotProvenOrHasNoHazardTrackingAndTheGuardStays) {
    const char* was = std::getenv("PALLADION_GPU_EXECUTOR");
    const std::string saved = was ? was : "";
    unsetenv("PALLADION_GPU_MUTATIONS");
    setenv("PALLADION_GPU_EXECUTOR", "trace-vulkan", 1);
    const testkit::HazardProof v = testkit::hazardProof(testkit::options());
    EXPECT_EQ(v.state, testkit::HazardProof::NotProven);
    EXPECT_NE(v.what.find("no API validation"), std::string::npos) << v.what;
    EXPECT_TRUE(v.id.empty()) << v.id;
    setenv("PALLADION_GPU_EXECUTOR", "trace-apple", 1);
    const testkit::HazardProof a = testkit::hazardProof(testkit::options());
    EXPECT_EQ(a.state, testkit::HazardProof::NoHazardTracking) << a.what;
    DeviceOptions o = testkit::options();
    o.mutation = Mutation::InList;
    std::string why;
    EXPECT_FALSE(testkit::open(o, &why)) << "a mutated device outside the proof";
    EXPECT_NE(why.find("PALLADION_GPU_MUTATIONS=1"), std::string::npos) << why;
    if (was) setenv("PALLADION_GPU_EXECUTOR", saved.c_str(), 1);
    else unsetenv("PALLADION_GPU_EXECUTOR");
}

// A row measured without validation refuses a device that validates, by what the device reports it set up, not by
// the options asked for (design section 17); its tag names what was read.
// A mutated run that captured nothing, or less, is incomplete and never a difference; a complete one that differs is.
TEST(BatteryGraphs, OnlyCompleteCapturesCountAsADifference) {
    const testkit::Captures one = {{1, 2, 3, 4}, {5, 6, 7, 8}};
    testkit::Captures changed = one;
    changed[1][2] = 9;
    testkit::Captures shortCapture = one;
    shortCapture[0].pop_back();
    const std::vector<testkit::Captures> want = {one, one, one, one};
    uint32_t incomplete = 9;
    EXPECT_EQ(differingCaptures(want, {one, changed, {}, shortCapture}, incomplete), 1u);
    EXPECT_EQ(incomplete, 2u) << "an empty capture set and a short capture";
    EXPECT_EQ(differingCaptures(want, {one}, incomplete), 0u);
    EXPECT_EQ(incomplete, 3u) << "graphs the run did not return";
}

TEST(TimedRows, ADeviceThatValidatesIsRefusedByWhatItReports) {
    auto t = trace::TraceDevice::create(DeviceClass::VulkanCore);
    const Completed completed{*t};
    Device& d = t->device();
    EXPECT_TRUE(testkit::unvalidated(d));
    EXPECT_EQ(testkit::validationTag(d), "validation off");
    t->setValidationState({true, false, "instance layers [VK_LAYER_KHRONOS_validation]"});
    const auto refused = testkit::unvalidated(d);
    EXPECT_FALSE(refused);
    EXPECT_NE(std::string(refused.message()).find("VK_LAYER_KHRONOS_validation"), std::string::npos) << refused.message();
    t->setValidationState({false, true, "MTL_SHADER_VALIDATION=1"});
    EXPECT_FALSE(testkit::unvalidated(d)) << "shader validation alone";
    EXPECT_EQ(testkit::validationTag(d), "validation ON (shader: MTL_SHADER_VALIDATION=1)");
}

// What is left of a device's validation by each switch: a run that asks for the API's checks alone keeps them.
TEST(Options, TheApisChecksAloneAreStillAskedForWhereTheyCanBe) {
    const char* const names[] = {"PALLADION_GPU_EXECUTOR", "PALLADION_GPU_API_VALIDATION_ONLY", "PALLADION_GPU_NO_VALIDATION"};
    std::map<std::string, std::string> was;
    for (const char* n : names)
        if (const char* v = std::getenv(n)) was[n] = v;
    const auto validates = [&](const char* executor, const char* on) {
        for (const char* n : names) unsetenv(n);
        setenv(names[0], executor, 1);
        if (on) setenv(on, "1", 1);
        return testkit::options().validation;
    };
    for (const char* e : {"vulkan", "lavapipe", "metal"}) {
        EXPECT_TRUE(validates(e, nullptr)) << e;
        EXPECT_FALSE(validates(e, names[2])) << e;
    }
    EXPECT_TRUE(validates("vulkan", names[1])) << "the layer is loaded: its checks of the API rewrite no shader";
    EXPECT_TRUE(validates("lavapipe", names[1]));
    EXPECT_FALSE(validates("metal", names[1])) << "the option asks for Metal's checks of shaders too";
    for (const char* n : names) was.contains(n) ? setenv(n, was[n].c_str(), 1) : unsetenv(n);
}

}  // namespace
}  // namespace palladion::gpu::battery
