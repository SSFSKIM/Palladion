// The symbolic checker (sync_model.h) over what the layer records, on each lowering: Vulkan with one queue, Vulkan with
// the transfer queue, Metal.
//
// Scenarios run through the trace device, so what is judged is what the layer's own core and derivation produced: graphs
// recorded, bound and submitted as a frame loop would, cut into lists and segments at random, several frames in flight,
// successive graphs of a frame carrying what the earlier one kept (the carried slot's next first use drawn as a read
// and as a write), shared products produced in one graph and read in others, staged uploads into resident ranges that
// recordings pin, encoder surfaces written, handed off, written again by a retry and reused by later frames, and memory
// a finished frame used given to a later one. The test plays the GPU and completes submissions in order; each
// completion is the host's observation of it.
//
// The harness then lays each submission out as the backend records it (the lowered commands as the model's barriers)
// and each pass as what the GPU does: its declared uses at the stages each runs in, in the model's own stages and
// access types, from the layer's contract (gpu.h): a pass may run nothing (an empty dispatch), a draw may produce no
// fragment, a shader may skip a store; attachments load and store whenever the pass runs; copies, fills and uploads
// touch what they name. Memory is identified by its backend buffer and offset, which the trace device recycles as a
// real allocator does.
//
// Every Mutation of gpu.h reinstates one known hole; each has a hand-written witness here, and the sweep finds each.
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "battery/differential.h"
#include "battery/verdicts.h"
#include "builder.h"
#include "random_graph.h"
#include "symcheck_harness.h"
#include "symcheck_witness.h"
#include "sync_model.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <random>
#include <set>
#include <string>
#include <tuple>

namespace palladion::gpu {
namespace {

namespace sc = symcheck;
using namespace testing;
using namespace symharness;
using trace::TraceDevice;


// ---- The scenario ---------------------------------------------------------------------------------------------------

// One seed's scenario: frames of successive graphs, products, uploads and surfaces, in a random interleaving of
// recording, submission and completion.
void runScenario(Harness& h, uint32_t seed, bool metal, bool streamIndirect) {
    std::mt19937 rng(seed * 2654435761u + 17);
    auto pick = [&](uint32_t n) { return uint32_t(std::uniform_int_distribution<uint32_t>(0, n - 1)(rng)); };
    auto coin = [&](int percent) { return int(pick(100)) < percent; };
    Device& d = h.d();

    struct Unit {
        std::shared_ptr<Recording> rec;
        uint32_t next = 0;  // its next segment to submit
        std::vector<std::shared_ptr<Recording>> after;  // recordings whose every segment goes first
        // A recording whose kept Readback slot this one carries: its segments settle first (the CPU reads the slot in
        // their hooks; a write of it is refused before then).
        std::shared_ptr<Recording> settledFirst;
        // Per segment: (recording, n), that recording's first n segments go first. A successive graph's segment that
        // uses a carried slot waits for the earlier graph's last writer of it, and one that writes it for every earlier
        // graph of the frame whole (its readers); its other segments may go between the earlier graph's.
        std::vector<std::vector<std::pair<std::shared_ptr<Recording>, uint32_t>>> segAfter = {};
        bool whole = false;  // its segments go in one submission, one after another (the queue's memory)
    };
    std::vector<Unit> units;
    auto submittedOf = [&](const std::shared_ptr<Recording>& r) {
        for (const Unit& o : units)
            if (o.rec == r) return o.next;
        return 0u;
    };
    // A recording that stopped (dropped, as an abandoned producer is) submits nothing more: nothing waits for it.
    auto segReady = [&](const Unit& u, uint32_t seg) {
        if (seg >= u.segAfter.size()) return true;
        for (auto& [r, n] : u.segAfter[seg])
            if (r->state() == RecordingState::Recording && submittedOf(r) < n) return false;
        return true;
    };
    auto ready = [&](const Unit& u) {
        if (u.next >= u.rec->segments() || u.rec->state() != RecordingState::Recording) return false;
        if (u.settledFirst && u.settledFirst->state() == RecordingState::Submitted) return false;
        for (auto& a : u.after) {
            for (const Unit& o : units)
                if (o.rec == a && o.next < o.rec->segments() && o.rec->state() == RecordingState::Recording)
                    return false;
        }
        for (uint32_t s = u.next + 1; u.whole && s < u.rec->segments(); ++s)
            if (!segReady(u, s)) return false;
        return segReady(u, u.next);
    };
    // In the queue's memory a graph says whether its segments go apart, and its slots there are of several sizes, so that
    // two graphs' lie over each other in part.
    auto shaped = [&](PassGraph& g, bool apart) {
        if (!h.queue() && !h.share()) return false;
        for (SlotDecl& s : g.slots)
            if (s.own == Ownership::FrameLocal && s.kind == SlotKind::Bytes && s.memory == Memory::Scratch && !s.kept && !s.carried)
                s.bytes = 256 * (1 + pick(3));
        g.pieces = apart || coin(50);
        return h.queue() && !g.pieces;
    };
    auto submitSome = [&]() {
        std::vector<size_t> can;
        for (size_t i = 0; i < units.size(); ++i)
            if (ready(units[i])) can.push_back(i);
        if (can.empty()) return false;
        std::shuffle(can.begin(), can.end(), rng);
        std::vector<SegmentRef> refs;
        std::vector<size_t> taken;
        const uint32_t n = 1 + pick(3);
        for (size_t i : can) {
            if (refs.size() >= n) break;
            Unit& u = units[i];
            uint32_t k = 1 + pick(std::min<uint32_t>(2, u.rec->segments() - u.next));
            for (uint32_t s = 1; s < k; ++s)
                if (!segReady(u, u.next + s)) k = s;
            if (u.whole) k = u.rec->segments() - u.next;
            for (uint32_t s = 0; s < k; ++s) refs.push_back({u.rec, u.next + s});
            u.next += k;
            taken.push_back(i);
        }
        h.submit(refs);
        return true;
    };
    // Submits and completes until nothing is left to submit (a unit may wait for another's completion).
    auto drain = [&]() {
        for (;;) {
            while (submitSome()) {
            }
            h.completeAll();
            if (!submitSome()) break;
        }
    };
    auto churn = [&]() {
        // Interleave: submit what is ready and complete some of it.
        for (uint32_t i = pick(3); i > 0; --i) submitSome();
        for (uint32_t i = pick(3); i > 0; --i) h.complete();
    };

    // Products: each produced by a graph of its own frame, then read by others.
    struct Prod {
        std::shared_ptr<Product> p;
        std::shared_ptr<Recording> producer;
        uint32_t components = 1;
    };
    std::vector<Prod> products;
    std::vector<std::shared_ptr<Frame>> producerFrames;
    for (uint32_t i = pick(3); i > 0; --i) {
        // One component or two, each written by its own slot (so, often, in different segments).
        const uint32_t components = coin(40) ? 2 : 1;
        std::vector<ComponentDesc> comps(components, ComponentDesc{SlotKind::Bytes, 256, {}, "c"});
        auto p = d.product(d.derivedBudget(), comps, "product " + std::to_string(i));
        GenOptions o;
        o.builds = h.rays();
        o.metal = metal, o.surfaces = false, o.keepSome = false, o.indirectFromStreamOnly = streamIndirect;
        GenSlot made;
        made.role = GenSlot::ProductMade;
        o.required.assign(components, made);
        GenGraph gg = randomGraph(rng, o);
        shaped(gg.graph, true);
        auto frame = h.admit();
        producerFrames.push_back(frame);
        Bindings b;
        b.slots.resize(gg.graph.slots.size());
        for (uint32_t c = 0; c < components; ++c) b.slots[c] = {p, c, nullptr, 0};
        auto r = h.record(frame, gg.graph, b);
        units.push_back({r, 0, {}, nullptr});
        frame->release();
        // Now and then the producer is abandoned with its first segment in flight, and a retry follows at once (the
        // retry is a producer graph of its own, over the same memory), sometimes after a retry recorded and dropped
        // without submitting anything: what a frame loop's single-flight producer does when it judges a frame wrong.
        if (gg.graph.segments.size() > 1 && coin(30)) {
            h.submit({{r, 0}});
            units.back().next = 1;
            r->drop();
            // Failed when its final write was in a later segment; otherwise it completes as it is, and is not retried.
            for (int retry = p->state() != ProductState::Failed ? 0 : coin(40) ? 2 : 1; retry > 0; --retry) {
                GenGraph rg = randomGraph(rng, o);
                shaped(rg.graph, true);
                auto rf = h.admit();
                producerFrames.push_back(rf);
                Bindings rb;
                rb.slots.resize(rg.graph.slots.size());
                for (uint32_t c = 0; c < components; ++c) rb.slots[c] = {p, c, nullptr, 0};
                r = h.record(rf, rg.graph, rb);
                rf->release();
                if (retry == 2) r->drop();
                else units.push_back({r, 0, {}, nullptr});
            }
        }
        products.push_back({p, r, components});
        churn();
    }
    // Uploads, some now and some later.
    std::vector<std::shared_ptr<ResidentRange>> ranges;
    for (uint32_t i = pick(3); i > 0; --i) ranges.push_back(h.upload("range"));
    if (coin(30)) h.flush();

    // Frames, at most two in flight, each of one to three successive graphs.
    const uint32_t frames = 1 + pick(4);
    auto surfaces = h.trace().surfaces(Format::RGBA8Unorm, 8, 8, 2);
    for (uint32_t fi = 0; fi < frames; ++fi) {
        std::shared_ptr<Surface> surface;
        for (auto& s : surfaces)
            if (s->state() == SurfaceState::Free && coin(60)) {
                surface = s;
                break;
            }
        auto frame = h.admit(surface ? std::vector<std::shared_ptr<Surface>>{surface} : std::vector<std::shared_ptr<Surface>>{});
        if (!frame) {
            h.completeAll();
            continue;
        }
        const uint32_t graphs = 1 + pick(3);
        struct KeptKey {
            uint32_t key;
            bool texture, readback;
        };
        std::vector<KeptKey> keptKeys;
        std::set<uint32_t> readbackKeys;  // kept keys whose memory is a Readback slot's
        std::shared_ptr<Recording> previous;
        const PassGraph* previousGraph = nullptr;
        std::vector<std::shared_ptr<Recording>> earlierGraphs;  // the frame's graphs so far
        std::vector<PassGraph> frameGraphs;
        frameGraphs.reserve(graphs);
        for (uint32_t gi = 0; gi < graphs; ++gi) {
            GenOptions o;
            o.builds = h.rays();
            o.metal = metal, o.surfaces = false, o.indirectFromStreamOnly = streamIndirect;
            o.firstKey = 100 + gi * 100;
            // Carry some of what the previous graph kept: its first use drawn as a read or a write.
            bool carriesReadback = false;
            for (auto [key, texture, readback] : keptKeys)
                if (coin(70)) {
                    carriesReadback |= readback;
                    GenSlot c;
                    c.role = GenSlot::Carried, c.key = key, c.carriedTexture = texture, c.kept = coin(50);
                    o.required.push_back(c);
                }
            // Products: read one whose producer is recorded.
            std::vector<size_t> reads;
            for (size_t pi = 0; pi < products.size(); ++pi)
                if (coin(40) && products[pi].p->state() != ProductState::Failed) {
                    GenSlot r;
                    r.role = GenSlot::ProductRead;
                    o.required.push_back(r);
                    reads.push_back(pi);
                }
            // The surface, when the frame holds it and it may be written.
            const bool writeSurface = surface && (surface->state() == SurfaceState::Held ||
                                                  (surface->state() == SurfaceState::Finished &&
                                                   surface->finishedBy() <= d.finished())) &&
                                      coin(60);
            if (writeSurface) {
                GenSlot s;
                s.role = GenSlot::Surface;
                o.required.push_back(s);
            }
            GenGraph gg = randomGraph(rng, o);
            const bool whole = shaped(gg.graph, false);
            Bindings b;
            b.slots.resize(gg.graph.slots.size());
            size_t readIndex = 0;
            std::vector<std::shared_ptr<Recording>> after;
            // A carried Readback slot is written only after its writer's hooks have run (settledFirst): that graph
            // goes whole first.
            if (previous && carriesReadback) after.push_back(previous);
            // What each segment waits for of the frame's earlier graphs (the carried slots' rules, Unit::segAfter).
            std::vector<std::vector<std::pair<std::shared_ptr<Recording>, uint32_t>>> segAfter(gg.graph.segments.size());
            if (previous) {
                const PassGraph& pg = *previousGraph;
                for (uint32_t s = 0; s < gg.graph.slots.size(); ++s) {
                    if (!gg.graph.slots[s].carried) continue;
                    // The previous graph's last segment writing the key, or all of it when it wrote none.
                    uint32_t through = uint32_t(pg.segments.size());
                    for (uint32_t ps = 0; ps < pg.slots.size(); ++ps)
                        if (pg.slots[ps].kept && pg.slots[ps].key == gg.graph.slots[s].key) {
                            int32_t last = -1;
                            for (uint32_t seg = 0; seg < pg.segments.size(); ++seg)
                                for (uint32_t l = pg.segments[seg].firstList;
                                     l < pg.segments[seg].firstList + pg.segments[seg].listCount; ++l)
                                    for (uint32_t pp = pg.lists[l].firstPass;
                                         pp < pg.lists[l].firstPass + pg.lists[l].passCount; ++pp)
                                        for (uint32_t u = pg.passes[pp].firstUse;
                                             u < pg.passes[pp].firstUse + pg.passes[pp].useCount; ++u)
                                            if (pg.uses[u].slot == ps && pg.uses[u].access != Access::Read)
                                                last = int32_t(seg);
                            if (last >= 0) through = uint32_t(last) + 1;
                        }
                    for (uint32_t seg = 0; seg < gg.graph.segments.size(); ++seg) {
                        bool uses = false, writes = false;
                        for (uint32_t l = gg.graph.segments[seg].firstList;
                             l < gg.graph.segments[seg].firstList + gg.graph.segments[seg].listCount; ++l)
                            for (uint32_t pp = gg.graph.lists[l].firstPass;
                                 pp < gg.graph.lists[l].firstPass + gg.graph.lists[l].passCount; ++pp)
                                for (uint32_t u = gg.graph.passes[pp].firstUse;
                                     u < gg.graph.passes[pp].firstUse + gg.graph.passes[pp].useCount; ++u)
                                    if (gg.graph.uses[u].slot == s) {
                                        uses = true;
                                        writes |= gg.graph.uses[u].access != Access::Read;
                                    }
                        if (writes)
                            for (auto& e : earlierGraphs) segAfter[seg].push_back({e, e->segments()});
                        else if (uses)
                            segAfter[seg].push_back({previous, through});
                    }
                }
            }
            for (uint32_t s = 0; s < gg.slots.size(); ++s) {
                if (gg.slots[s].role == GenSlot::ProductRead) {
                    const Prod& pr = products[reads[readIndex++]];
                    b.slots[s] = {pr.p, pick(pr.components), nullptr, 0};
                    after.push_back(pr.producer);
                }
                if (gg.slots[s].role == GenSlot::Surface) b.slots[s] = {nullptr, 0, surface, 0};
            }
            auto r = h.record(frame, gg.graph, b);
            // Pins: some of the uploaded ranges.
            for (auto& range : ranges)
                if (coin(50)) EXPECT_TRUE(r->pin(range).ok());
            units.push_back({r, 0, after, carriesReadback ? previous : nullptr, segAfter, whole});
            keptKeys.clear();
            for (uint32_t s = 0; s < gg.graph.slots.size(); ++s)
                if (gg.graph.slots[s].kept)
                    keptKeys.push_back({gg.graph.slots[s].key, gg.graph.slots[s].kind == SlotKind::Texture,
                                        gg.graph.slots[s].memory == Memory::Readback ||
                                            (gg.graph.slots[s].carried && readbackKeys.count(gg.graph.slots[s].key))});
            readbackKeys.clear();
            for (const KeptKey& k : keptKeys)
                if (k.readback) readbackKeys.insert(k.key);
            previous = r;
            frameGraphs.push_back(gg.graph);
            previousGraph = &frameGraphs.back();
            earlierGraphs.push_back(r);
            if (coin(30)) ranges.push_back(h.upload("late range"));
            churn();
            // A retry that writes the surface again waits for the earlier hand-off's completion.
            if (surface && surface->state() == SurfaceState::Finished && coin(50)) {
                drain();
            }
        }
        // The frame loop: everything of the frame submitted; the surface given when it may be, then released.
        frame->release();
        if (coin(50)) {
            drain();
            if (surface && surface->give()) surface->released();
        }
        churn();
    }
    drain();
    // Every live recording submitted whole: a scheduler that left one waiting would judge less than it counts.
    for (const Unit& u : units)
        EXPECT_FALSE(u.rec->state() == RecordingState::Recording && u.next < u.rec->segments())
            << "seed " << seed << ": recording " << u.rec->id() << " left with segments unsubmitted (" << u.next << " of "
            << u.rec->segments() << ")";
    for (auto& s : surfaces)
        if (s->state() == SurfaceState::Finished || s->state() == SurfaceState::ConsumerHeld) {
            s->give();
            s->released();
        }
}


constexpr uint32_t kSeeds = 3000;

void sweep(const Config& c, uint32_t seeds = kSeeds) {
    int findings = 0, graphs = 0, hostReads = 0;
    std::string first;
    for (uint32_t seed = 1; seed <= seeds; ++seed) {
        Harness h(c, seed);
        runScenario(h, seed, c.api == sc::Api::Metal, false);
        if (::testing::Test::HasFatalFailure()) return;
        const sc::Program p = h.program();
        const auto v = sc::check(p);
        if (!v.empty() && first.empty()) first = firstFindings(c, seed, p, v);
        findings += int(v.size());
        graphs += h.graphs();
        for (const sc::Event& e : p.events)
            if (e.kind == sc::Event::Observe) hostReads += int(e.observe.reads.size());
    }
    ::testing::Test::RecordProperty("graphs", graphs);
    ::testing::Test::RecordProperty("host-reads", hostReads);
    EXPECT_GT(hostReads, int(seeds)) << "Readback slots read by the host are judged";
    EXPECT_GE(graphs, int(3 * seeds));
    EXPECT_EQ(findings, 0) << first;
}

TEST(SymCheck, EveryHazardIsOrderedOnVulkan) { sweep(kVulkan); }
TEST(SymCheck, EveryHazardIsOrderedWithBuildsOfStructures) {
    for (Config c : {kVulkan, kVulkanTransfer, kMetal}) c.rays = true, sweep(c, 1000);
}
TEST(SymCheck, EveryHazardIsOrderedOnVulkanWithTheTransferQueue) { sweep(kVulkanTransfer); }
TEST(SymCheck, EveryHazardIsOrderedOnMetal) { sweep(kMetal); }
// Frames in flight in the same bytes (gpu.h, "The queue's memory"), graphs of one frame and of several, whole and in pieces.
TEST(SymCheck, EveryHazardIsOrderedInTheQueuesMemory) {
    for (Config c : {kVulkan, kVulkanTransfer, kMetal}) c.queue = true, sweep(c);
}
// Slots of one graph in the same bytes one after another (gpu.h, "Slots that share memory"), in the frame's memory and in
// the queue's.
TEST(SymCheck, EveryHazardIsOrderedWhereSlotsShareMemory) {
    for (Config c : {kVulkan, kVulkanTransfer, kMetal}) {
        c.share = true, sweep(c);
        c.queue = true, sweep(c);
        c.queue = false, c.sync = SyncMode::Oracle, sweep(c, 300);
    }
    Config rays = kVulkan;
    rays.rays = rays.share = true, sweep(rays);
}
// The oracle (a full dependency before every pass), the reference the battery compares Derived with, on fewer seeds.
TEST(SymCheck, EveryHazardIsOrderedUnderTheOracle) {
    for (Config c : {kVulkan, kVulkanTransfer, kMetal}) {
        c.sync = SyncMode::Oracle;
        sweep(c, 1000);
    }
}

// ---- The host's reads ----------------------------------------------------------------------------------------------

// The model judges a host read: on Vulkan the write needs a barrier to HOST/HOST_READ before the signal the host saw;
// on Metal the completion is enough (M6). And the lowering emits that barrier at the end of a segment holding a
// Readback slot's last write.
TEST(SymCheckHost, AReadbackIsVisibleToTheHostOnlyThroughItsBarrierOnVulkan) {
    for (bool barrier : {false, true}) {
        sc::Program p;
        sc::Event sub;
        sub.kind = sc::Event::Submit;
        sc::Command w;
        w.kind = sc::Command::Access;
        w.op.resource = 1, w.op.stage = sc::vk::ComputeShader, w.op.access = sc::vk::ShaderStorageWrite, w.op.write = true;
        w.op.pass = 1;
        sub.submission.commands.push_back(w);
        if (barrier) {
            sc::Command b;
            b.kind = sc::Command::Sync;
            b.barrier = {sc::Barrier::Pipeline, sc::vk::ComputeShader, sc::vk::ShaderStorageWrite, sc::vk::Host,
                         sc::vk::HostRead, false};
            sub.submission.commands.push_back(b);
        }
        p.events.push_back(sub);
        sc::Event obs;
        obs.kind = sc::Event::Observe;
        obs.observe.through = 0, obs.observe.reads = {1};
        p.events.push_back(obs);
        EXPECT_EQ(sc::check(p).empty(), barrier) << sc::describe(p);
        p.api = sc::Api::Metal;
        p.events[0].submission.commands.resize(1);
        p.events[0].submission.commands[0].op.stage = sc::mtl::Dispatch;
        EXPECT_TRUE(sc::check(p).empty()) << "M6";
    }
    // Before the host saw the submission complete, nothing makes it visible.
    sc::Program p;
    sc::Event sub;
    sub.kind = sc::Event::Submit;
    sc::Command w;
    w.op.resource = 1, w.op.stage = sc::vk::ComputeShader, w.op.access = sc::vk::ShaderStorageWrite, w.op.write = true;
    sub.submission.commands.push_back(w);
    sc::Event earlier;
    earlier.kind = sc::Event::Submit;
    p.events = {earlier, sub};
    sc::Event obs;
    obs.kind = sc::Event::Observe;
    obs.observe.through = 0, obs.observe.reads = {1};
    p.events.push_back(obs);
    EXPECT_FALSE(sc::check(p).empty());
}

TEST(SymCheckHost, TheLoweringEndsAReadbacksSegmentWithTheHostBarrier) {
    Harness h(kVulkan, 1, true);
    Builder b;
    const uint32_t s = b.scratch(), rb = b.readback();
    b.compute({{s, W, kStageCompute}});
    b.compute({{s, R, kStageCompute}, {rb, W, kStageCompute}});
    auto f = h.admit();
    auto r = h.record(f, b.build());
    h.submit({{r, 0}});
    h.completeAll();
    const sc::Program p = h.program();
    int reads = 0;
    for (const sc::Event& e : p.events)
        if (e.kind == sc::Event::Observe) reads += int(e.observe.reads.size());
    EXPECT_EQ(reads, 1);
    EXPECT_TRUE(sc::check(p).empty()) << sc::describe(p);
    // Without the segment's last barrier (the host one), the read is not made visible.
    sc::Program q = p;
    for (sc::Event& e : q.events)
        if (e.kind == sc::Event::Submit) {
            auto& c = e.submission.commands;
            for (size_t i = c.size(); i-- > 0;)
                if (c[i].kind == sc::Command::Sync && (c[i].barrier.dstStages & sc::vk::Host)) c.erase(c.begin() + long(i));
        }
    EXPECT_FALSE(sc::check(q).empty()) << sc::describe(q);
}

Config mutated(Config c, Mutation m);

// The battery's mutation arm (battery/mutations_test.cpp) runs the differential generator's graphs in packs: segment k
// of each graph of a pack in one submission. On the L4 on 2026-12-12, with GPU-written indirect arguments, which the
// hang rule now keeps from every mutated device, it stalled at the pack of seeds 1041 to 1043 (its second submission)
// with the arm at 128 seeds. Here the derivation, unmutated, orders every hazard of those graphs' first 128 seeds, each
// alone and that pack as the arm submitted it, the edges into and out of an Args kernel's slot among them; and under
// either mutation the pack has an open hazard on memory an indirect use reads, which a dispatch then sizes itself by.
// The limits are the checker's (sync_model.h).
uint32_t gpuWrittenIndirectUses(const battery::GenGraph& G) {
    uint32_t n = 0;
    for (const battery::Op& a : G.ops)
        if (a.kind == battery::Op::Args)
            for (const battery::Op& u : G.ops) n += u.kind != battery::Op::Args && u.args == a.dst;
    return n;
}

// The graphs recorded on frames of their own and submitted as the arm's packs are: segment k of each in one submission.
// With the queue's memory every other graph goes whole, all its segments in the first, and the pack stays in flight while
// up to two submissions of it do, so that the next pack's work meets it there.
void runPack(Harness& h, const std::vector<battery::GenGraph>& graphs) {
    std::vector<std::shared_ptr<Frame>> frames;
    std::vector<std::shared_ptr<Recording>> recs;
    size_t steps = 0;
    // A pack whose graphs draw indexed uploads its index range first, as Differential's packs do (its copy rides the
    // pack's first submission).
    std::shared_ptr<ResidentRange> index;
    if (std::any_of(graphs.begin(), graphs.end(), [](const battery::GenGraph& G) { return battery::hasIndexed(G); }))
        index = battery::uploadIndexRange(h.d(), 0);
    std::vector<char> whole;
    for (const battery::GenGraph& G : graphs) {
        PassGraph g = G.g;
        whole.push_back(h.queue() && whole.size() % 2);
        g.pieces = !whole.back();
        Admission a = h.d().admit(h.d().frameBudget(), h.d().need(g));
        while (h.queue() && !a.frame && h.complete()) h.d().reclaim(), a = h.d().admit(h.d().frameBudget(), h.d().need(g));
        ASSERT_TRUE(a.frame) << a.what;
        frames.push_back(a.frame);
        std::vector<std::shared_ptr<ResidentRange>> ranges;
        if (index && battery::hasIndexed(G)) ranges.push_back(index);
        recs.push_back(h.record(a.frame, g, {}, ranges));
        steps = std::max(steps, G.g.segments.size());
    }
    for (uint32_t step = 0; step < steps; ++step) {
        std::vector<SegmentRef> refs;
        for (size_t i = 0; i < graphs.size(); ++i)
            for (uint32_t s = step; s < graphs[i].g.segments.size() && (s == step || whole[i]) && !(whole[i] && step); ++s)
                refs.push_back({recs[i], s});
        if (!refs.empty()) h.submit(refs);
    }
    for (const auto& f : frames) f->release();
    while (h.trace().pending().size() > (h.queue() ? 2u : 0u)) h.complete();
}

// Hazards the checker leaves open on memory some indirect use the harness laid out reads.
uint32_t onIndirectMemory(const Harness& h, const std::vector<sc::Violation>& v) {
    const std::set<int>& args = h.indirectResources();
    return uint32_t(std::count_if(v.begin(), v.end(), [&](const sc::Violation& x) { return args.count(x.earlier.resource); }));
}

TEST(SymCheck, TheMutationArmsGraphsAreOrderedUnmutated) {
    battery::GenOptions go;
    go.width = 64, go.maxIters = 64, go.gpuArgs = true;  // the arm's options on a Vulkan executor before the hang rule
    std::vector<battery::GenGraph> pack;
    for (uint32_t s = 1041; s <= 1043; ++s) pack.push_back(battery::generate(s, go));
    for (const Config& c : {kVulkan, kMetal}) {
        uint32_t uses = 0;
        for (uint32_t s = 0; s < 128; ++s) {
            const battery::GenGraph G = battery::generate(1000 + s, go);
            uses += gpuWrittenIndirectUses(G);
            Harness h(c, 1000 + s, true);
            runPack(h, {G});
            const sc::Program p = h.program();
            const auto v = sc::check(p);
            EXPECT_TRUE(v.empty()) << firstFindings(c, 1000 + s, p, v);
        }
        EXPECT_GT(uses, 0u) << "no GPU-written indirect use: the seeds would not test the Args kernels' edges";
        Harness h(c, 1041, true);
        runPack(h, pack);
        const sc::Program p = h.program();
        const auto v = sc::check(p);
        EXPECT_TRUE(v.empty()) << firstFindings(c, 1041, p, v);
    }
    for (Mutation m : {Mutation::InList, Mutation::EarlierList}) {
        Harness h(mutated(kVulkan, m), 1041, true);
        runPack(h, pack);
        const sc::Program p = h.program();
        EXPECT_GT(onIndirectMemory(h, sc::check(p)), 0u) << mutationName(m) << " left the pack's indirect memory ordered";
    }
}

// The mutation arm as it runs since the hang rule binds every executor (battery/mutations_test.cpp, generatorShows: no
// GPU-written arguments), at its seeds (PALLADION_MUTATION_SEEDS, default 16, from 1000), one list a graph or not, in its
// packs (packSeed 1): no graph of no pass, no GPU-written indirect use, and under either mutation no open hazard on
// memory an indirect use reads, Stream slots' included, on a device of either class. Before the rule, at the default
// seeds, the in-list arm had such hazards in 7 seeds and the earlier-list arm in 7.
TEST(SymCheck, TheMutationArmHasNoHazardOnIndirectMemory) {
    const uint32_t seeds = battery::envOr("PALLADION_MUTATION_SEEDS", 16);
    for (bool oneList : {false, true}) {
        battery::GenOptions go;
        go.width = 64, go.maxIters = 64, go.gpuArgs = false, go.oneList = oneList;
        std::vector<battery::GenGraph> graphs;
        for (uint32_t s = 0; s < seeds; ++s) {
            graphs.push_back(battery::generate(1000 + s, go));
            EXPECT_FALSE(graphs.back().g.passes.empty()) << "seed " << 1000 + s << " has no pass";
            EXPECT_EQ(gpuWrittenIndirectUses(graphs.back()), 0u) << "seed " << 1000 + s;
        }
        for (const Config& c : {kVulkan, kMetal})
            for (Mutation m : {Mutation::InList, Mutation::EarlierList}) {
                Harness h(mutated(c, m), 1, true);
                std::mt19937 rng(1);  // runPacks' packing: PackOptions::packSeed 1, maxPack 4
                for (size_t next = 0; next < graphs.size();) {
                    const size_t n = std::min<size_t>(1 + rng() % 4, graphs.size() - next);
                    runPack(h, std::vector<battery::GenGraph>(graphs.begin() + next, graphs.begin() + next + n));
                    next += n;
                }
                const sc::Program p = h.program();
                EXPECT_EQ(onIndirectMemory(h, sc::check(p)), 0u)
                    << nameOf(c) << " under " << mutationName(m) << ", oneList " << oneList;
            }
    }
}

// gpu-fuzz's precheck (ci/jobs.d/n2.toml): the graphs the job runs, ordered by the derivation before a GPU runs them, since
// a fault on an edge into indirect arguments shows on a GPU as a dispatch sized by stale words (on an Apple GPU, a GPU
// held long after the process ends), not as a differing capture. The job's window by the job's own variables
// (PALLADION_DIFFERENTIAL_FIRST_SEED, default 25, and PALLADION_DIFFERENTIAL_SEEDS, default 1000, and the indexed arm's
// PALLADION_DIFFERENTIAL_INDEXED, default 0); per seed the graphs
// Differential.DerivedEqualsOracle* run (seedGraphs, which drops a graph of no pass as the job does), at the generator's
// defaults (GPU-written arguments on) under each of the options the battery sets per device (vertex stores or not, one
// list a graph or not), on a device of each class, in Differential's packs (packSeed the seed). It fails, as the job
// does, when more than one graph and more than 1 in 100 are dropped. The limits of the check are the checker's
// (sync_model.h).
TEST(SymCheck, TheDifferentialsSeedWindowIsOrdered) {
    const uint32_t first = battery::envOr("PALLADION_DIFFERENTIAL_FIRST_SEED", 25),
                   count = battery::envOr("PALLADION_DIFFERENTIAL_SEEDS", 1000);
    for (bool vertexWrites : {false, true})
        for (bool oneList : {false, true}) {
            battery::GenOptions go;
            go.vertexWrites = vertexWrites, go.oneList = oneList;
            go.indexedPercent = std::min(100u, battery::envOr("PALLADION_DIFFERENTIAL_INDEXED", 0));
            uint64_t graphs = 0, uses = 0;
            uint32_t dropped = 0;
            std::string droppedAt;
            Config queued = kVulkan;  // the same graphs with frames in flight in the same bytes
            queued.queue = true;
            for (const Config& c : {kVulkan, kMetal, queued})
                for (uint32_t seed = first; seed < first + count; ++seed) {
                    SCOPED_TRACE(std::string(nameOf(c)) + ", seed " + std::to_string(seed) + ", vertexWrites " +
                                 std::to_string(vertexWrites) + ", oneList " + std::to_string(oneList));
                    uint32_t here = 0;
                    const std::vector<battery::GenGraph> all = battery::seedGraphs(seed, go, here);
                    if (c.api == sc::Api::Vulkan && !c.queue) {
                        dropped += here;
                        if (here) droppedAt += " " + std::to_string(seed);
                    }
                    Harness h(c, seed, true);
                    std::mt19937 rng(seed);  // runPacks' packing: PackOptions::packSeed = seed, maxPack 4
                    for (size_t next = 0; next < all.size();) {
                        const size_t n = std::min<size_t>(1 + rng() % 4, all.size() - next);
                        std::vector<battery::GenGraph> pack;
                        for (size_t i = next; i < next + n; ++i) pack.push_back(all[i]), uses += gpuWrittenIndirectUses(all[i]);
                        next += n, graphs += n;
                        runPack(h, pack);
                    }
                    const sc::Program p = h.program();
                    const auto v = sc::check(p);
                    ASSERT_TRUE(v.empty()) << firstFindings(c, seed, p, v);
                    ASSERT_EQ(h.graphs(), int(all.size())) << "a graph was not recorded";
                }
            std::printf("[symcheck] seeds %u to %u, vertexWrites %d, oneList %d: %llu graphs ordered over both classes, "
                        "%llu GPU-written indirect uses among them; %u of %u generated graphs dropped (no pass)%s%s\n",
                        first, first + count - 1, vertexWrites, oneList, (unsigned long long)graphs,
                        (unsigned long long)uses, dropped, count * 6, droppedAt.empty() ? "" : ", seeds", droppedAt.c_str());
            EXPECT_GT(uses, 0u);
            EXPECT_FALSE(dropped > 1 && uint64_t(dropped) * 100 > uint64_t(count) * 6)
                << "more than 1 graph in 100 of the window has no pass";
        }
}

// ---- The mutations ----------------------------------------------------------------------------------------------------

Config mutated(Config c, Mutation m) {
    c.mutation = m;
    return c;
}

// A witness (symcheck_witness.h, judge): the scenario has no finding on the unmutated device and at least one on the
// mutated one (of `kind`, when given), with every optional access run.
using symwitness::Scenario;
void witness(const Config& c, Mutation m, Scenario scenario, int kind = -1) {
    const std::string why = symwitness::judge(c, m, scenario, kind);
    EXPECT_TRUE(why.empty()) << why;
}

// A product made by one frame's graph and read by another's, submitted after it before either completes.
void productRead(Harness& h) {
    auto prod = h.d().product(h.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "c"}}, "witness product");
    Builder pb;
    const uint32_t made = pb.product(true);
    pb.compute({{made, W, kStageCompute}});
    Bindings mb;
    mb.slots = {{prod, 0, nullptr, 0}};
    auto f1 = h.admit();
    auto producer = h.record(f1, pb.build(), mb);
    Builder rb;
    const uint32_t read = rb.product(false), out = rb.scratch();
    rb.compute({{read, R, kStageCompute}, {out, W, kStageCompute}});
    Bindings ab;
    ab.slots = {{prod, 0, nullptr, 0}, {}};
    auto f2 = h.admit();
    auto reader = h.record(f2, rb.build(), ab);
    h.submit({{producer, 0}});
    h.submit({{reader, 0}});
    h.completeAll();
}
// The same, with the producer's completion seen before the reader is recorded.
void productReadAfterCompletion(Harness& h) {
    auto prod = h.d().product(h.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "c"}}, "witness product");
    Builder pb;
    const uint32_t made = pb.product(true);
    pb.compute({{made, W, kStageCompute}});
    Bindings mb;
    mb.slots = {{prod, 0, nullptr, 0}};
    auto f1 = h.admit();
    auto producer = h.record(f1, pb.build(), mb);
    h.submit({{producer, 0}});
    h.completeAll();
    Builder rb;
    const uint32_t read = rb.product(false), out = rb.scratch();
    rb.compute({{read, R, kStageCompute}, {out, W, kStageCompute}});
    Bindings ab;
    ab.slots = {{prod, 0, nullptr, 0}, {}};
    auto f2 = h.admit();
    auto reader = h.record(f2, rb.build(), ab);
    h.submit({{reader, 0}});
    h.completeAll();
}
// A kept slot written then read by one graph; the next graph of the frame carries it and reads it.
void carriedGraphs(Harness& h, Access next) {
    Builder a;
    const uint32_t k = a.scratch(256, 7);
    a.slot(k).kept = true;
    a.compute({{k, W, kStageCompute}});
    a.render({{k, R, kStageFragment}});
    Builder b;
    const uint32_t c = b.scratch(256, 7);
    b.slot(c).carried = true;
    b.compute({{c, next, kStageCompute}});
    auto f = h.admit();
    auto r1 = h.record(f, a.build());
    auto r2 = h.record(f, b.build());
    h.submit({{r1, 0}});
    h.submit({{r2, 0}});
    h.completeAll();
}
void carriedRead(Harness& h) { carriedGraphs(h, R); }
// Its next first use a write, which must follow the earlier graph's read.
void carriedWrite(Harness& h) { carriedGraphs(h, W); }
// A staged upload into a resident range, read by the next submission's graph that pins it.
void uploadRead(Harness& h) {
    auto range = h.upload("witness range");
    Builder b;
    const uint32_t out = b.scratch();
    b.compute({{out, W, kStageCompute}});
    auto f = h.admit();
    auto r = h.record(f, b.build());
    EXPECT_TRUE(r->pin(range).ok());
    h.submit({{r, 0}});
    h.completeAll();
}

// A structure built by one submission's graph as a product and asked by the next's; one built from a range just staged.
void structureProduct(Harness& h) {
    auto prod = h.d().product(h.d().derivedBudget(), {{SlotKind::Structure, 256, {}, "s"}}, "witness structure");
    Builder pb;
    const uint32_t made = pb.structureProduct(true), scratch = pb.scratch();
    pb.build({{made, W, kStageStructure}, {scratch, W, kStageStructure}});
    auto f1 = h.admit();
    auto producer = h.record(f1, pb.build(), {.slots = {{prod, 0, nullptr, 0}, {}}});
    Builder rb;
    const uint32_t read = rb.structureProduct(false), out = rb.scratch();
    rb.compute({{read, R, kStageCompute}, {out, W, kStageCompute}});
    auto f2 = h.admit();
    auto reader = h.record(f2, rb.build(), {.slots = {{prod, 0, nullptr, 0}, {}}});
    h.submit({{producer, 0}});
    h.submit({{reader, 0}});
    h.completeAll();
}
void uploadBuild(Harness& h) {
    auto range = h.upload("witness mesh");
    Builder b;
    b.build({{b.structure(), W, kStageStructure}, {b.scratch(), W, kStageStructure}}, kPassBuildPinned);
    auto f = h.admit();
    auto r = h.record(f, b.build());
    EXPECT_TRUE(r->pin(range).ok());
    h.submit({{r, 0}});
    h.completeAll();
}
// Built, then named by the top-level structure's build, then asked: two dependencies of one list.
void structureInList(Harness& h) {
    Builder b;
    const uint32_t bottom = b.structure(), top = b.structure(), scratch = b.scratch(), out = b.scratch();
    b.build({{bottom, W, kStageStructure}, {scratch, W, kStageStructure}});
    b.build({{top, W, kStageStructure}, {bottom, R, kStageStructure}, {scratch, RW, kStageStructure}});
    b.compute({{top, R, kStageCompute}, {bottom, R, kStageCompute}, {out, W, kStageCompute}});
    auto f = h.admit();
    h.submit({{h.record(f, b.build()), 0}});
    h.completeAll();
}

constexpr int kRAW = int(sc::Violation::ReadAfterWrite), kWAR = int(sc::Violation::WriteAfterRead);

// A staged upload into a ResidentUsage::Index range, whose indices the next submission's first command (a Render pass
// flagged kPassIndexPinned) fetches.
void uploadIndexRead(Harness& h) {
    auto range = h.upload("witness index range", ResidentUsage::Index);
    Builder b;
    b.render({{b.texture(), W, kStageColorTarget}}, kPassIndexPinned);
    auto f = h.admit();
    auto r = h.record(f, b.build(), {}, {range});
    h.submit({{r, 0}});
    h.completeAll();
}

// The in-list and earlier-list witnesses live in symcheck_witness.cpp: the GPU battery runs the same body in its own
// process before it names one as an arm's carrier (battery/mutations_test.cpp).
TEST(SymCheckWitness, InList) { EXPECT_EQ(symwitness::run(Mutation::InList), ""); }
TEST(SymCheckWitness, EarlierList) { EXPECT_EQ(symwitness::run(Mutation::EarlierList), ""); }
TEST(SymCheckWitness, QueueMemory) { EXPECT_EQ(symwitness::run(Mutation::QueueMemory), ""); }
TEST(SymCheckWitness, SharedMemory) { EXPECT_EQ(symwitness::run(Mutation::SharedMemory), ""); }
// The battery runs these in a process whose PALLADION_GPU_MUTATIONS=1 its own mutated devices need: running one leaves
// the variable as it found it, set or not.
TEST(SymCheckWitness, RunningOneLeavesTheMutationVariableAsItWas) {
    const char* was = std::getenv("PALLADION_GPU_MUTATIONS");
    const std::string before = was ? was : "";
    setenv("PALLADION_GPU_MUTATIONS", "1", 1);
    EXPECT_EQ(symwitness::run(Mutation::EarlierList), "");
    const char* now = std::getenv("PALLADION_GPU_MUTATIONS");
    EXPECT_TRUE(now && std::string(now) == "1") << "the witness cleared the battery's PALLADION_GPU_MUTATIONS";
    unsetenv("PALLADION_GPU_MUTATIONS");
    EXPECT_EQ(symwitness::run(Mutation::InList), "");
    EXPECT_EQ(std::getenv("PALLADION_GPU_MUTATIONS"), nullptr) << "the witness left PALLADION_GPU_MUTATIONS set";
    if (was) setenv("PALLADION_GPU_MUTATIONS", before.c_str(), 1);
}
// Only the two arms' witnesses are run by the battery; any other mutation is refused by name, never passed.
TEST(SymCheckWitness, TheBatterysRunRefusesAnotherMutation) {
    EXPECT_NE(symwitness::run(Mutation::Product), "");
    EXPECT_NE(symwitness::run(Mutation::None), "");
}
TEST(SymCheckWitness, Product) {
    witness(kVulkan, Mutation::Product, productRead, kRAW);
    witness(kMetal, Mutation::Product, productRead, kRAW);
}
TEST(SymCheckWitness, CarriedReadAndTheWriteAfterARead) {
    witness(kVulkan, Mutation::Carried, carriedRead, kRAW);
    witness(kMetal, Mutation::Carried, carriedRead, kRAW);
    witness(kVulkan, Mutation::Carried, carriedWrite, kWAR);
    witness(kMetal, Mutation::Carried, carriedWrite, kWAR);
}
TEST(SymCheckWitness, Upload) {
    witness(kVulkan, Mutation::Upload, uploadRead, kRAW);
    witness(kMetal, Mutation::Upload, uploadRead, kRAW);
}
TEST(SymCheckWitness, TransferWait) { witness(kVulkanTransfer, Mutation::TransferWait, uploadRead, kRAW); }
TEST(SymCheckWitness, Structures) {
    Config vulkan = kVulkan, metal = kMetal, transfer = kVulkanTransfer;
    vulkan.rays = metal.rays = transfer.rays = true;
    for (const Config& c : {vulkan, metal}) {
        witness(c, Mutation::InList, structureInList, kRAW);
        witness(c, Mutation::Product, structureProduct, kRAW);
        witness(c, Mutation::Upload, uploadBuild, kRAW);
    }
    witness(transfer, Mutation::TransferWait, uploadBuild, kRAW);
}
// The index fetch of an Index range is ordered after its upload on each lowering (the unmutated half of each witness),
// and each mutation that drops the upload's ordering leaves a read-after-write whose later end is the fetch: on Vulkan
// at INDEX_INPUT, on Metal at the vertex stage (the model's M7).
TEST(SymCheckWitness, UploadIndexRead) {
    witness(kVulkan, Mutation::Upload, uploadIndexRead, kRAW);
    witness(kMetal, Mutation::Upload, uploadIndexRead, kRAW);
    witness(kVulkanTransfer, Mutation::TransferWait, uploadIndexRead, kRAW);
    const std::pair<Config, Mutation> arms[] = {{kVulkan, Mutation::Upload}, {kVulkanTransfer, Mutation::TransferWait}};
    for (const auto& [c, m] : arms) {
        Config mc = c;
        mc.mutation = m;
        Harness h(mc, 1, true);
        uploadIndexRead(h);
        const auto v = h.check();
        EXPECT_TRUE(std::any_of(v.begin(), v.end(), [](const sc::Violation& x) {
            return x.kind == sc::Violation::ReadAfterWrite && (x.later.stage & sc::vk::IndexInput);
        })) << nameOf(c) << ": no finding at the index fetch";
    }
    EXPECT_EQ(sc::check([] {
                  Harness h(kVulkan, 1, true);
                  uploadIndexRead(h);
                  return h.program();
              }()).size(),
              0u);
}
// What the index stage is for, in the model alone: an upload's dependency whose destination names every stage a graph
// may name (the dependency of a Bytes range's upload) leaves an index fetch after it unordered on Vulkan, since
// INDEX_INPUT runs before the vertex shader and no shader stage's scope reaches it; naming INDEX_INPUT and INDEX_READ
// orders it. On Metal the vertex stage, which that dependency names, holds the fetch (M7).
TEST(SymCheckIndexFetch, AShaderStagesDependencyDoesNotReachIt) {
    using namespace detail;
    for (bool named : {false, true}) {
        sc::Program p;
        p.api = sc::Api::Vulkan;
        sc::Event e;
        e.kind = sc::Event::Submit;
        sc::Command copy;
        copy.kind = sc::Command::Access;
        copy.op = {1, sc::vk::Copy, sc::vk::TransferWrite, true, 1};
        sc::Command bar;
        bar.kind = sc::Command::Sync;
        bar.barrier.kind = sc::Barrier::Pipeline;
        bar.barrier.srcStages = vkStages(kStageCopy), bar.barrier.srcAccess = vkAccess(kAccCopyWrite);
        bar.barrier.dstStages = vkStages(kStagesAll | (named ? uint32_t(kStageIndex) : 0u));
        bar.barrier.dstAccess = vkAccess((kAccDevice & ~kAccWrites) | (named ? uint32_t(kAccIndexRead) : 0u));
        sc::Command fetch;
        fetch.kind = sc::Command::Access;
        fetch.op = {1, sc::vk::IndexInput, sc::vk::IndexRead, false, 2};
        e.submission.commands = {copy, bar, fetch};
        p.events.push_back(e);
        const auto v = sc::check(p);
        if (named) EXPECT_TRUE(v.empty()) << sc::describe(p);
        else EXPECT_EQ(v.size(), 1u) << sc::describe(p);
    }
}
TEST(SymCheckWitness, CompletionAsVisibility) {
    witness(kMetal, Mutation::CompletionAsVisibility, productReadAfterCompletion, kRAW);
}
// The battery names these cases as the carriers of its in-list and earlier-list arms where a device does not detect
// one (battery/verdicts.h; Mutations.InListAndEarlierListShow), having run their body itself: each name must be a
// case of this binary, so a rename here cannot leave the battery's line naming a case that is gone.
TEST(SymCheckWitness, TheCasesTheBatteryCitesExist) {
    const ::testing::UnitTest* u = ::testing::UnitTest::GetInstance();
    for (const std::string cited : {battery::kInListWitness, battery::kEarlierListWitness}) {
        bool found = false;
        for (int i = 0; i < u->total_test_suite_count(); ++i) {
            const ::testing::TestSuite* s = u->GetTestSuite(i);
            for (int j = 0; j < s->total_test_count(); ++j)
                found |= std::string(s->name()) + "." + s->GetTestInfo(j)->name() == cited;
        }
        EXPECT_TRUE(found) << "the battery cites " << cited << " as a witness, and this binary has no such case";
    }
}

// ---- Schedules of successive and retried graphs (item E of M3: three findings of the review of the #343 fix) ---------
// Each scenario is a schedule a frame loop makes and the random scenarios do not: an overwrite submitted between a
// carried slot's write and its read, a producer abandoned with its first segment in flight and retried at once, and a
// retry dropped before it submitted anything. Each must be refused by name or come out ordered.

// What a scenario ends with: the refusal the layer gave (empty when it accepted everything).
using Schedule = std::string (*)(Harness&);

// Graph A fills a kept slot in segment 0 and copies it to a readback slot in segment 1; graph B, the frame's next,
// carries the slot and overwrites it in compute. One submission takes A's segment 0, B's segment 0 and A's segment 1, in
// that order: B's write comes before A's copy reads what A wrote.
struct CarriedPair {
    std::shared_ptr<Recording> a, b;
};
CarriedPair carriedPair(Harness& h) {
    Builder a;
    const uint32_t k = a.scratch(256, 7), rb = a.readback(256);
    a.slot(k).kept = true;
    a.fill(k);
    a.copy(k, rb);
    a.lists({1}).segments({1});
    Builder b;
    const uint32_t c = b.scratch(256, 7);
    b.slot(c).carried = true;
    b.compute({{c, W, kStageCompute}});
    auto f = h.admit();
    CarriedPair p;
    p.a = h.record(f, a.build());
    p.b = h.record(f, b.build());
    return p;
}
std::string carriedOverwriteBeforeItsReader(Harness& h) {
    const CarriedPair p = carriedPair(h);
    const Serial s = h.d().submit(std::vector<SegmentRef>{{p.a, 0}, {p.b, 0}, {p.a, 1}});
    h.completeAll();
    EXPECT_EQ(s, 0u) << "the overwrite before the earlier graph's reader was accepted";
    EXPECT_EQ(p.b->state(), RecordingState::Refused);
    const std::string reader = "writes carried slot 0 before segment 1 of recording " + std::to_string(p.a->id()) +
                               ", which reads what the slot holds, is submitted";
    EXPECT_NE(p.b->refusal().find(reader), std::string::npos) << p.b->refusal();
    return p.b->refusal();
}
// The same pair in the legal order, in one submission: A's write, A's reader, then B's overwrite.
std::string carriedOverwriteAfterItsReader(Harness& h) {
    const CarriedPair p = carriedPair(h);
    const Serial s = h.d().submit(std::vector<SegmentRef>{{p.a, 0}, {p.a, 1}, {p.b, 0}});
    EXPECT_NE(s, 0u) << p.b->refusal();
    h.completeAll();
    return s ? std::string() : p.b->refusal();
}

// The pipelined shape of the same pair: graph A's segment 0 writes the kept slot and is in flight, and A is abandoned
// by the release of its last handle before its reader (segment 1) is submitted, as a frame loop cancels a frame; graph
// B, the frame's next, overwrites the carried slot. A's reader never runs, so B's overwrite is accepted at once.
std::string carriedOverwriteAfterAnAbandonedReader(Harness& h) {
    Builder a;
    const uint32_t k = a.scratch(256, 7), rb = a.readback(256);
    a.slot(k).kept = true;
    a.fill(k);
    a.copy(k, rb);
    a.lists({1}).segments({1});
    Builder b;
    const uint32_t c = b.scratch(256, 7);
    b.slot(c).carried = true;
    b.compute({{c, W, kStageCompute}});
    auto f = h.admit();
    auto r1 = h.record(f, a.build());
    auto r2 = h.record(f, b.build());
    EXPECT_NE(h.d().submit(std::vector<SegmentRef>{{r1, 0}}), 0u);
    r1.reset();  // its last handle: A is dropped, its segment 0 still in flight
    const Serial s = h.d().submit(std::vector<SegmentRef>{{r2, 0}});
    EXPECT_NE(s, 0u) << r2->refusal();
    const std::string why = s != 0 ? std::string() : r2->refusal();
    h.completeAll();
    return why;
}

// A producer fills its product and reads it in compute in segment 0, and fills it again in segment 1. Segment 0 is
// submitted, the recording dropped before segment 1, and a retry of the same graph produces the same allocation at once,
// while segment 0's read is still running.
std::string producerReadThenRetry(Harness& h) {
    auto prod = h.d().product(h.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "c"}}, "retried product");
    Builder pb;
    const uint32_t q = pb.product(true), out = pb.scratch();
    pb.fill(q);
    pb.compute({{q, R, kStageCompute}, {out, W, kStageCompute}});
    pb.fill(q);
    pb.lists({2}).segments({1});
    const PassGraph g = pb.build();
    Bindings mb;
    mb.slots = {{prod, 0, nullptr, 0}, {}};
    auto f1 = h.admit();
    auto first = h.record(f1, g, mb);
    h.submit({{first, 0}});
    first->drop();
    auto f2 = h.admit();
    auto retry = h.record(f2, g, mb);
    if (retry->state() != RecordingState::Recording) return retry->refusal();
    const Serial s = h.d().submit(std::vector<SegmentRef>{{retry, 0}, {retry, 1}});
    EXPECT_NE(s, 0u) << retry->refusal();
    h.completeAll();
    return s != 0 ? std::string() : retry->refusal();
}

// A producer writes its product in compute in segment 0 and drops before its final writing segment; a retry that fills
// it is recorded and dropped without submitting anything; a second retry fills it before the first producer's write
// has finished.
std::string abandonedRetryThenRetry(Harness& h) {
    auto prod = h.d().product(h.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "c"}}, "retried product");
    Builder ab;
    const uint32_t q = ab.product(true);
    ab.compute({{q, W, kStageCompute}});
    ab.compute({{q, W, kStageCompute}});
    ab.lists({1}).segments({1});
    Bindings mb;
    mb.slots = {{prod, 0, nullptr, 0}};
    auto f1 = h.admit();
    auto first = h.record(f1, ab.build(), mb);
    h.submit({{first, 0}});
    first->drop();
    Builder rb;
    const uint32_t rq = rb.product(true);
    rb.fill(rq);
    const PassGraph fillOnly = rb.build();
    auto f2 = h.admit();
    auto dropped = h.record(f2, fillOnly, mb);
    if (dropped->state() != RecordingState::Recording) return dropped->refusal();
    dropped->drop();
    auto f3 = h.admit();
    auto retry = h.record(f3, fillOnly, mb);
    if (retry->state() != RecordingState::Recording) return retry->refusal();
    const Serial s = h.d().submit(std::vector<SegmentRef>{{retry, 0}});
    EXPECT_NE(s, 0u) << retry->refusal();
    h.completeAll();
    return s != 0 ? std::string() : retry->refusal();
}

// The schedule on each lowering: refused when `refused` (the schedule asserts the serial, the state and the exact
// refusal), otherwise accepted (the schedule asserts its serials); and in both, no hazard open in what ran.
void ordered(Schedule schedule, bool refused = false) {
    for (const Config& c : {kVulkan, kVulkanTransfer, kMetal}) {
        SCOPED_TRACE(nameOf(c));
        Harness h(c, 1, true);
        const std::string why = schedule(h);
        EXPECT_EQ(!why.empty(), refused) << (why.empty() ? "accepted" : "refused: " + why);
        const sc::Program p = h.program();
        const auto v = sc::check(p);
        EXPECT_TRUE(v.empty()) << firstFindings(c, 0, p, v);
    }
}

TEST(SymCheckSchedule, ACarriedSlotIsNotOverwrittenBeforeTheEarlierGraphsReaderIsSubmitted) {
    ordered(carriedOverwriteBeforeItsReader, true);
    ordered(carriedOverwriteAfterItsReader);
}
TEST(SymCheckSchedule, AnOverwriteAfterAnAbandonedGraphsReaderIsAcceptedWhileItsWriterIsInFlight) {
    ordered(carriedOverwriteAfterAnAbandonedReader);
}
TEST(SymCheckSchedule, ARetryOfAProducerIsOrderedAfterTheDroppedProducersOwnRead) { ordered(producerReadThenRetry); }
TEST(SymCheckSchedule, ARetryIsOrderedAfterAnAbandonedProducersWriteThroughADroppedRetry) {
    ordered(abandonedRetryThenRetry);
}

// ---- The edges of GPU-written indirect arguments --------------------------------------------------------------------
// The negative control of these edges lives here. A mutated device refuses indirect arguments a pass wrote on every
// executor (the hang rule, gpu.h, Mutation), since with one of these edges dropped a dispatch sizes itself by stale
// words, which no count of wrong pixels shows; so the battery's mutation arm runs none, and each edge stands on its
// witness below: the mutation that drops exactly that edge, in its in-list form and its earlier-list form, leaves one
// open hazard, of that kind, on the arguments' slot, and nothing else; unmutated, none. (One form cannot isolate its
// edge, and says so: (iii)'s earlier-list form, below.)

constexpr int kWAW = int(sc::Violation::WriteAfterWrite);

// The arguments are scratch slot 0 and a dispatch's output slot 1; `build` adds the passes and the list cuts, and the
// graph is recorded and submitted as one segment. `indirectEnd`: which end of the hazard is the indirect read (1 the
// earlier, 2 the later, 0 neither), checked on Vulkan, whose stages name it. `plusWaw`: the mutation also leaves a
// write-after-write on the arguments' slot, neither end indirect, beside the hazard of `kind`.
void indirectEdge(const Config& c, Mutation m, void (*build)(Builder&), int kind, int indirectEnd, bool plusWaw = false) {
    auto run = [&](const Config& cc) {
        Harness h(cc, 1, true);
        Builder b;
        EXPECT_EQ(b.scratch(), 0u);
        EXPECT_EQ(b.scratch(), 1u);
        build(b);
        auto r = h.record(h.admit(), b.build());
        h.submit({{r, 0}});
        h.completeAll();
        const sc::Program p = h.program();
        // The arguments' slot is the graph's one use at kStageIndirect: its resource, as the harness numbered it.
        const std::set<int>& args = h.indirectResources();
        EXPECT_EQ(args.size(), 1u) << "the graph's uses at kStageIndirect are not on one slot";
        return std::tuple{p, sc::check(p), args.empty() ? 0 : *args.begin()};
    };
    {
        const auto [p, v, args] = run(c);
        EXPECT_TRUE(v.empty()) << nameOf(c) << " unmutated:\n" << sc::describe(p);
    }
    const auto [p, v, args] = run(mutated(c, m));
    ASSERT_EQ(v.size(), plusWaw ? 2u : 1u) << nameOf(c) << " under " << mutationName(m) << ":\n" << sc::describe(p);
    for (const sc::Violation& x : v) {
        EXPECT_EQ(x.earlier.resource, args) << "not on the arguments' slot (resource " << args << "): " << x.what;
        const bool main = int(x.kind) == kind;  // plusWaw is used only with a kind other than WAW
        EXPECT_TRUE(main || int(x.kind) == kWAW) << x.what;
        if (c.api != sc::Api::Vulkan) continue;
        const bool earlier = x.earlier.stage & sc::vk::DrawIndirect, later = x.later.stage & sc::vk::DrawIndirect;
        EXPECT_EQ(earlier, main && indirectEnd == 1) << x.what;
        EXPECT_EQ(later, main && indirectEnd == 2) << x.what;
    }
    EXPECT_EQ(std::count_if(v.begin(), v.end(), [&](const sc::Violation& x) { return int(x.kind) == kind; }), 1)
        << nameOf(c) << " under " << mutationName(m);
}

constexpr U kArgsWrite{0, W, kStageCompute}, kArgsRead{0, R, kStageIndirect}, kOutWrite{1, W, kStageCompute};

// (i) The argument write before its indirect use: a kernel writes the arguments, a dispatch reads them.
TEST(SymCheckIndirect, TheArgumentWriteBeforeItsIndirectUse) {
    for (const Config& c : {kVulkan, kMetal}) {
        indirectEdge(c, Mutation::InList, [](Builder& b) {
            b.compute({kArgsWrite}), b.compute({kArgsRead, kOutWrite});
        }, kRAW, 2);
        indirectEdge(c, Mutation::EarlierList, [](Builder& b) {
            b.compute({kArgsWrite}), b.compute({kArgsRead, kOutWrite}), b.lists({1});
        }, kRAW, 2);
    }
}

// (ii) A write that must land before the argument write: an earlier pass writes the arguments' slot, then the kernel
// writes the arguments into it, which a dispatch of a later list reads (that edge kept). One slot written twice: in the
// pack that stalled on the L4 on 2026-12-12, seed 1043's indirect dispatch wrote its output to the slot the generator
// then gave its Args kernel (one buffer and offset in the checker). This is the in-list device's one open hazard on
// indirect memory in that pack, so the stall may have been this edge; the earlier-list device's there are edge (i),
// and the logs do not say which device stalled.
TEST(SymCheckIndirect, AnEarlierWriteLandsBeforeTheArgumentWrite) {
    for (const Config& c : {kVulkan, kMetal}) {
        indirectEdge(c, Mutation::InList, [](Builder& b) {
            b.compute({kArgsWrite}), b.compute({kArgsWrite}), b.compute({kArgsRead, kOutWrite}), b.lists({2});
        }, kWAW, 0);
        indirectEdge(c, Mutation::EarlierList, [](Builder& b) {
            b.compute({kArgsWrite}), b.compute({kArgsWrite}), b.compute({kArgsRead, kOutWrite}), b.lists({1});
        }, kWAW, 0);
    }
}

// (iii) A later write that must not overtake the indirect read: the arguments written (that edge kept), read by a
// dispatch, then written again. In the earlier-list form the later write's list follows both the argument write and the
// read, so the mutation also drops the write-after-write from the argument write: lists are contiguous, and no cut
// keeps that edge while dropping this one.
TEST(SymCheckIndirect, ALaterWriteDoesNotOvertakeTheIndirectRead) {
    for (const Config& c : {kVulkan, kMetal}) {
        indirectEdge(c, Mutation::InList, [](Builder& b) {
            b.compute({kArgsWrite}), b.compute({kArgsRead, kOutWrite}), b.compute({kArgsWrite}), b.lists({1});
        }, kWAR, 1);
        indirectEdge(c, Mutation::EarlierList, [](Builder& b) {
            b.compute({kArgsWrite}), b.compute({kArgsRead, kOutWrite}), b.compute({kArgsWrite}), b.lists({2});
        }, kWAR, 1, true);
    }
}

// The sweep finds each mutation: seeds of the random scenarios have findings on the mutated device (how many is
// recorded as a property of the test, the sweep's detection rate).
void sweepFinds(const Config& c, Mutation m) {
    const Config mc = mutated(c, m);
    int found = 0;
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
        Harness h(mc, seed);
        runScenario(h, seed, c.api == sc::Api::Metal, c.api == sc::Api::Metal);
        if (::testing::Test::HasFatalFailure()) return;
        if (!sc::check(h.program()).empty()) ++found;
    }
    ::testing::Test::RecordProperty(std::string(nameOf(c)) + "-" + mutationName(m), found);
    EXPECT_GT(found, 0) << "no seed of " << kSeeds << " finds " << mutationName(m) << " on " << nameOf(c);
}

TEST(SymCheckSweep, FindsEachMutation) {
    for (Mutation m : {Mutation::InList, Mutation::EarlierList, Mutation::Product, Mutation::Carried, Mutation::Upload}) {
        sweepFinds(kVulkan, m);
        sweepFinds(kMetal, m);
    }
    for (Config c : {kVulkan, kMetal}) c.queue = true, sweepFinds(c, Mutation::QueueMemory);
    for (Config c : {kVulkan, kMetal}) c.share = true, sweepFinds(c, Mutation::SharedMemory);
    sweepFinds(kVulkanTransfer, Mutation::TransferWait);
    sweepFinds(kMetal, Mutation::CompletionAsVisibility);
}

}  // namespace
}  // namespace palladion::gpu
