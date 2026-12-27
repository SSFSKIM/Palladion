// Slots that share memory (gpu.h, "Slots that share memory"): where they are placed (src/lives.h), that a frame reserves
// what record then takes, and what begins where. That the order of what runs holds over the shared bytes is
// symcheck_test.cpp's to judge; that the bytes are right, the battery's.
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "../src/lives.h"
#include "../trace/sharing.h"
#include "builder.h"
#include "random_graph.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <random>
#include <vector>

namespace palladion::gpu {
namespace {

using namespace testing;
using namespace detail;
using trace::TraceDevice;

constexpr uint64_t KiB = 1024, MiB = KiB * KiB;

// The most that lives at once, and that no two which live at once meet.
void judge(const std::vector<Life>& lives, const Packed& p) {
    ASSERT_EQ(p.offset.size(), lives.size());
    uint64_t end = 0, live = 0, apart = 0;
    for (size_t i = 0; i < lives.size(); ++i) {
        const Life& a = lives[i];
        EXPECT_EQ(p.offset[i] % a.align, 0u);
        EXPECT_EQ(p.align % a.align, 0u);
        end = std::max(end, p.offset[i] + a.bytes), apart += a.bytes;
        uint64_t now = 0;
        for (size_t j = 0; j < lives.size(); ++j) {
            const Life& b = lives[j];
            if (b.first <= a.first && a.first <= b.last) now += b.bytes;
            if (i < j && a.first <= b.last && b.first <= a.last)
                EXPECT_TRUE(p.offset[i] + a.bytes <= p.offset[j] || p.offset[j] + b.bytes <= p.offset[i]) << "lives " << i << " and " << j << " meet";
        }
        live = std::max(live, now);
    }
    EXPECT_EQ(p.bytes, end);
    EXPECT_EQ(p.live, live);
    EXPECT_EQ(p.apart, apart);
}

TEST(Lives, OneAfterAnotherTakesTheLargestAndTheSmallShareIt) {
    const std::vector<Life> lives{{0, 1, 4096, 256}, {2, 3, 1024, 256}, {2, 2, 2048, 256}, {4, 5, 3072, 256}};
    const Packed p = pack(lives);
    judge(lives, p);
    EXPECT_EQ(p.bytes, 4096u);
}

TEST(Lives, ThoseThatLiveAtOnceLieInTheirOrder) {
    const std::vector<Life> lives{{0, 1, 1024, 256}, {1, 3, 3072, 256}, {0, 2, 256, 256}};
    const Packed p = pack(lives);
    judge(lives, p);
    EXPECT_EQ(p.offset, (std::vector<uint64_t>{0, 1024, 4096}));
}

TEST(Lives, ManyAreNearTheMostThatLivesAtOnce) {
    double worst = 0, sum = 0;
    constexpr uint32_t kSeeds = 400;
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
        SCOPED_TRACE("seed " + std::to_string(seed));
        std::mt19937 rng(seed);
        const auto pick = [&](uint32_t n) { return uint32_t(rng() % n); };
        std::vector<Life> lives(2 + pick(120));
        for (Life& l : lives) {
            l.first = pick(60), l.last = l.first + (pick(8) ? pick(6) : pick(40));
            l.align = pick(4) ? 256 : pick(2) ? 1024 : 65536, l.bytes = 256 * (1 + pick(pick(4) ? 64 : 4096));
        }
        const Packed p = pack(lives);
        judge(lives, p);
        EXPECT_EQ(pack(lives).offset, p.offset) << "the same lives, placed another way";
        const double over = double(p.bytes) / double(p.live);
        worst = std::max(worst, over), sum += over;
    }
    ::testing::Test::RecordProperty("worst", std::to_string(worst));
    ::testing::Test::RecordProperty("mean", std::to_string(sum / kSeeds));
    EXPECT_LT(sum / kSeeds, 1.10);
}

// A border no image may lie across: none does, one larger than it begins at one, and what is lost before one counts.
TEST(Lives, NothingLiesAcrossABorder) {
    const std::vector<Life> two{{0, 1, 3072, 256}, {0, 1, 3072, 256}};
    EXPECT_EQ(pack(two).bytes, 6144u);
    EXPECT_EQ(pack(two, 4096).offset, (std::vector<uint64_t>{0, 4096}));
    EXPECT_EQ(pack(two, 4096).bytes, 7168u);
    for (uint32_t seed = 1; seed <= 400; ++seed) {
        SCOPED_TRACE("seed " + std::to_string(seed));
        std::mt19937 rng(seed);
        const uint64_t border = 65536;
        std::vector<Life> lives(2 + rng() % 60);
        for (Life& l : lives) {
            l.first = rng() % 20, l.last = l.first + rng() % 6;
            l.align = rng() % 4 ? 256 : 4096, l.bytes = 256 * (1 + rng() % (rng() % 8 ? 200 : 400));
        }
        const Packed p = pack(lives, border);
        judge(lives, p);
        for (size_t i = 0; i < lives.size(); ++i) {
            const uint64_t at = p.offset[i], end = at + lives[i].bytes - 1;
            EXPECT_TRUE(lives[i].bytes > border ? at % border == 0 : at / border == end / border) << "life " << i << " at " << at;
        }
    }
}

// ---- The layer ------------------------------------------------------------------------------------------------------

struct Fixture {
    std::unique_ptr<TraceDevice> t;
    explicit Fixture(bool queue = false, bool share = true, DeviceClass c = DeviceClass::VulkanCore, uint64_t border = 0) {
        DeviceOptions o;
        o.queueMemory = queue, o.shareMemory = share, o.textureBorder = border;
        o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = 64 * MiB;
        o.reclaimThread = false;
        t = TraceDevice::create(c, o);
    }
    ~Fixture() {
        t->completeAll();
        EXPECT_EQ(t->badFrees(), 0u);
        EXPECT_EQ(t->lifetimeViolations(), 0u) << t->lastLifetimeViolation();
    }
    Device& d() { return t->device(); }
    std::shared_ptr<Recording> record(const std::shared_ptr<Frame>& f, const PassGraph& g) {
        for (const SlotDecl& s : g.slots)
            if (s.own == Ownership::FrameLocal && s.memory == Memory::Stream) EXPECT_FALSE(f->stream(s.key, s.bytes).bytes.empty());
        auto r = d().record(f, g);
        for (uint32_t l = 0; l < g.lists.size() && r->state() == RecordingState::Recording; ++l) {
            List* list = r->list(l);
            for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) switch (g.passes[p].kind) {
                case PassKind::Copy: list->copy(p, 0, 0, 16); break;
                case PassKind::Fill: list->fill(p, 0, 16, 0); break;
                case PassKind::Timestamp: list->timestamp(p); break;
                case PassKind::Native: list->native(p, NativeSafety::MutationSafe)->end(); break;
                case PassKind::Render: {
                    std::vector<Attachment> atts;
                    for (uint32_t i = 0; i < g.passes[p].useCount; ++i) {
                        const UseDecl& u = g.uses[g.passes[p].firstUse + i];
                        if (!(u.stages & (kStageColorTarget | kStageDepthTarget))) continue;
                        Attachment a;
                        a.use = i, a.load = u.access != Access::Write, a.store = u.access != Access::Read;
                        atts.push_back(a);
                    }
                    if (PassEncoder* e = list->render(p, atts)) e->end();
                    break;
                }
                default:
                    if (PassEncoder* e = list->compute(p)) e->end();
            }
            list->end();
        }
        return r;
    }
    std::vector<Location> places(const std::shared_ptr<Recording>& r) {
        std::vector<SegmentRef> refs;
        for (uint32_t s = 0; s < r->segments(); ++s) refs.push_back({r, s});
        return t->submission(d().submit(refs))->segments[0].slotPlace;
    }
};

// A chain in which each slot is written from the one before, so that every second one's life is over.
PassGraph chain(const std::vector<uint64_t>& bytes) {
    Builder b;
    std::vector<uint32_t> s;
    for (uint64_t n : bytes) s.push_back(b.scratch(n));
    const uint32_t out = b.readback();
    b.compute({{s[0], W, kStageCompute}});
    for (size_t i = 1; i < s.size(); ++i) b.compute({{s[i - 1], R, kStageCompute}, {s[i], W, kStageCompute}});
    b.compute({{s.back(), R, kStageCompute}, {out, W, kStageCompute}});
    return b.build();
}

// In the queue's memory each slot has bytes of its own (DeviceOptions::shareMemory).
TEST(SharedMemory, AChainTakesItsLargestNeighboursAndRecordPlacesWhatNeedSays) {
    for (const bool queue : {false, true}) {
        Fixture f(queue);
        const PassGraph g = chain({4 * MiB, 1 * MiB, 3 * MiB, 2 * MiB, 1 * MiB});
        const Reservation r = f.d().need(g);
        EXPECT_EQ(queue ? r.queueScratch : r.scratch, (queue ? 11 : 5) * MiB);
        EXPECT_EQ(queue ? r.scratch : r.queueScratch, 0u);
        Admission a = f.d().admit(f.d().frameBudget(), r);
        ASSERT_TRUE(a.frame) << a.what;
        const uint64_t used = f.d().frameBudget().used();
        EXPECT_EQ(a.frame->shortfall(g), 0u);
        auto rec = f.record(a.frame, g);
        ASSERT_EQ(rec->state(), RecordingState::Recording) << rec->refusal();
        EXPECT_EQ(f.d().frameBudget().used(), used) << "record took more than need says";
        const auto at = f.places(rec);
        if (queue) EXPECT_EQ(rec->sharedSlots(), 0u);
        else EXPECT_GE(rec->sharedSlots(), 2u);
        EXPECT_EQ(at[0].offset == at[2].offset, !queue) << "slots of other sizes whose lives are apart";
        a.frame->release();
    }
}

TEST(SharedMemory, OffEverySlotHasItsOwn) {
    const PassGraph g = chain({4 * MiB, 1 * MiB, 3 * MiB, 2 * MiB, 1 * MiB});
    Fixture f(false, false);
    EXPECT_FALSE(f.d().options().shareMemory);
    EXPECT_EQ(f.d().need(g).scratch, 11 * MiB);
    Admission a = f.d().admit(f.d().frameBudget(), f.d().need(g));
    ASSERT_TRUE(a.frame) << a.what;
    EXPECT_EQ(f.record(a.frame, g)->sharedSlots(), 0u);
    a.frame->release();
    EXPECT_EQ(Fixture(true, false).d().need(g).queueScratch, 11 * MiB);
    DeviceOptions o;
    o.poison = o.shareMemory = true;
    auto t = TraceDevice::create(DeviceClass::VulkanCore, o);
    EXPECT_EQ(t->device().need(g).scratch, 11 * MiB) << "under poison a slot's bytes are its own";
}

// Passes with no barrier between them may run side by side: a slot takes over nothing a neighbour may still use.
TEST(SharedMemory, SlotsOfPassesThatMayRunSideBySideKeepApart) {
    Fixture f;
    Builder b;
    std::vector<uint32_t> s;
    for (int i = 0; i < 4; ++i) s.push_back(b.scratch(1 * MiB));
    for (uint32_t x : s) b.compute({{x, W, kStageCompute}});
    for (uint32_t x : s) b.compute({{x, R, kStageCompute}});
    EXPECT_EQ(f.d().need(b.build()).scratch, 4 * MiB);
}

// What is kept, carried, a structure, or read by the CPU has bytes of its own.
TEST(SharedMemory, WhatOutlivesTheGraphKeepsItsOwn) {
    Fixture f;
    Builder b;
    const uint32_t kept = b.scratch(1 * MiB), s = b.scratch(1 * MiB), t = b.scratch(1 * MiB), u = b.scratch(1 * MiB), rb = b.readback(1 * MiB);
    b.slot(kept).kept = true;
    b.compute({{kept, W, kStageCompute}});
    b.compute({{kept, R, kStageCompute}, {s, W, kStageCompute}});
    b.compute({{s, R, kStageCompute}, {t, W, kStageCompute}});
    b.compute({{t, R, kStageCompute}, {u, W, kStageCompute}});
    b.compute({{u, R, kStageCompute}, {rb, W, kStageCompute}});
    const PassGraph g = b.build();
    const Reservation r = f.d().need(g);
    EXPECT_EQ(r.scratch, 3 * MiB) << "s and u share, kept and t do not";
    EXPECT_EQ(r.readback, 1 * MiB);
    Admission a = f.d().admit(f.d().frameBudget(), r);
    ASSERT_TRUE(a.frame) << a.what;
    const auto at = f.places(f.record(a.frame, g));
    const auto meets = [&](uint32_t x, uint32_t y) { return at[x].buffer == at[y].buffer && at[x].offset < at[y].offset + MiB && at[y].offset < at[x].offset + MiB; };
    EXPECT_TRUE(meets(s, u));
    for (uint32_t x : {s, t, u}) EXPECT_FALSE(meets(kept, x));
    a.frame->release();
}

// A texture in bytes that others had begins in a barrier of its own graph, and there alone; the first in its bytes at the
// head of the next submission, as ever.
TEST(SharedMemory, ATextureThatTakesOverBeginsBehindThoseWhoHadItsBytes) {
    Fixture f;
    Builder b;
    const uint32_t x = b.texture(kTexStorage | kTexSampled, Format::RGBA8Unorm, 64, 64), y = b.texture(kTexStorage | kTexSampled, Format::R32Float, 32, 64),
                   z = b.texture(kTexStorage | kTexSampled, Format::RGBA16Float, 32, 64), out = b.readback();
    b.compute({{x, W, kStageCompute}});
    b.render({{x, R, kStageFragment}, {y, W, kStageFragment}});
    b.compute({{y, R, kStageCompute}, {z, W, kStageCompute}});
    b.compute({{z, R, kStageCompute}, {out, W, kStageCompute}});
    const PassGraph g = b.build();
    Admission a = f.d().admit(f.d().frameBudget(), f.d().need(g));
    ASSERT_TRUE(a.frame) << a.what;
    auto r = f.record(a.frame, g);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    const auto rec = f.t->submission(f.d().submit(std::vector<SegmentRef>{{r, 0}}));
    const auto begins = f.t->begins();
    ASSERT_EQ(begins.size(), 1u);
    EXPECT_EQ(begins[0].pass, 2u);
    EXPECT_EQ(begins[0].dead.size(), 1u);
    bool waits = false;
    for (const Command& c : rec->segments[0].lists[0])
        if (c.kind == Command::Barrier && c.barrier.begins) waits = (c.barrier.dep.srcStages & kStageFragment) && (c.barrier.dep.dstStages & kStageCompute);
    EXPECT_TRUE(waits) << "it begins before the last pass that reads what had its bytes";
    a.frame->release();
}

// What need says is what record takes, no two slots that live at once meet, and no texture lies across the border; what
// sharing saves of them side by side.
uint64_t judgeLayer(const PassGraph& g, bool queue, DeviceClass c, uint64_t border = 0) {
    Fixture f(queue, true, c, border);
    const Reservation need = f.d().need(g), apart = needOf(g, c), least = leastOf(g, c);
    EXPECT_LE(need.scratch + need.queueScratch, apart.scratch);
    if (!border) EXPECT_LE(need.textures + need.queueTextures, apart.textures);
    EXPECT_GE(need.scratch + need.queueScratch, least.scratch);
    EXPECT_GE(need.textures + need.queueTextures, least.textures);
    Admission a = f.d().admit(f.d().frameBudget(), need);
    EXPECT_TRUE(a.frame) << a.what;
    if (!a.frame) return 0;
    const uint64_t used = f.d().frameBudget().used();
    auto r = f.record(a.frame, g);
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    EXPECT_EQ(f.d().frameBudget().used(), used) << "record took more than need says";
    const auto at = f.places(r);
    std::vector<int> first(g.slots.size(), -1), last(g.slots.size(), -1);
    for (uint32_t p = 0; p < g.passes.size(); ++p)
        for (uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i) {
            const uint32_t s = g.uses[i].slot;
            if (first[s] < 0) first[s] = int(p);
            last[s] = int(p);
        }
    const auto size = [&](uint32_t s) { return g.slots[s].kind == SlotKind::Texture ? textureBytes(g.slots[s].texture) : g.slots[s].bytes; };
    for (uint32_t s = 0; border && s < g.slots.size(); ++s)
        if (g.slots[s].kind == SlotKind::Texture && last[s] >= 0)
            EXPECT_EQ(at[s].offset / border, (at[s].offset + size(s) - 1) / border) << "texture slot " << s << " lies across a border";
    for (uint32_t s = 0; s < g.slots.size(); ++s)
        for (uint32_t u = s + 1; u < g.slots.size(); ++u) {
            if (!at[s].buffer || at[s].buffer != at[u].buffer) continue;
            if (at[s].offset >= at[u].offset + size(u) || at[u].offset >= at[s].offset + size(s)) continue;
            EXPECT_TRUE(shares(g.slots[s]) && shares(g.slots[u])) << "slots " << s << " and " << u;
            EXPECT_TRUE(last[s] < first[u] || last[u] < first[s]) << "slots " << s << " and " << u << " live at once";
        }
    a.frame->release();
    const uint64_t took = need.scratch + need.queueScratch + need.textures + need.queueTextures;
    return apart.scratch + apart.textures - std::min(took, apart.scratch + apart.textures);
}

TEST(SharedMemory, RandomGraphsTakeWhatNeedSays) {
    for (const bool queue : {false, true})
        for (const DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile})
            for (uint32_t seed = 1; seed <= 300; ++seed) {
                SCOPED_TRACE("seed " + std::to_string(seed) + (queue ? " queue" : ""));
                std::mt19937 rng(seed);
                GenOptions o;
                o.maxPasses = 24, o.extraSlots = 14, o.surfaces = false, o.timestamps = false;
                PassGraph g = randomGraph(rng, o).graph;
                for (SlotDecl& s : g.slots)
                    if (s.kind == SlotKind::Bytes && s.memory == Memory::Scratch) s.bytes = 1 + rng() % (64 * KiB);
                g.pieces = rng() % 2;
                judgeLayer(g, queue, c, seed % 2 ? 64 * KiB : 0);
            }
}

// Graphs as a frame's are: each pass makes something of what the last few made.
TEST(SharedMemory, GraphsOfShortLivesTakeLessThanHalf) {
    uint64_t saved = 0, apart = 0;
    for (uint32_t seed = 1; seed <= 300; ++seed) {
        SCOPED_TRACE("seed " + std::to_string(seed));
        std::mt19937 rng(seed);
        Builder b;
        std::vector<uint32_t> made;
        for (uint32_t p = 0, n = 6 + rng() % 40; p < n; ++p) {
            made.push_back(rng() % 2 ? b.scratch(1 + rng() % (256 * KiB))
                                     : b.texture(kTexStorage | kTexSampled, rng() % 2 ? Format::RGBA8Unorm : Format::RGBA16Float, 1 + rng() % 200, 1 + rng() % 200));
            const uint32_t pass = b.compute({{made.back(), W, kStageCompute}});
            for (size_t back = 2; back <= 4 && back <= made.size(); ++back)
                if (back == 2 || rng() % 2) b.g.uses.push_back({made[made.size() - back], R, kStageCompute}), ++b.g.passes[pass].useCount;
        }
        const PassGraph g = b.build();
        const Reservation all = needOf(g, DeviceClass::VulkanCore);
        apart += all.scratch + all.textures, saved += judgeLayer(g, false, DeviceClass::VulkanCore, seed % 2 ? 512 * KiB : 0);
    }
    EXPECT_GT(saved, apart / 2) << saved << " of " << apart;
}

// A frame's later graph places in what the earlier one gave back, and leaves what it kept alone.
TEST(SharedMemory, ALaterGraphOfTheFrameLeavesWhatIsKeptAlone) {
    Fixture f;
    Builder b;
    const uint32_t kept = b.scratch(1 * MiB, 77), s = b.scratch(1 * MiB), t = b.scratch(1 * MiB), u = b.scratch(1 * MiB);
    b.slot(kept).kept = true;
    b.compute({{kept, W, kStageCompute}, {s, W, kStageCompute}});
    b.compute({{s, R, kStageCompute}, {t, W, kStageCompute}});
    b.compute({{t, R, kStageCompute}, {u, W, kStageCompute}});
    const PassGraph one = b.build();
    Builder c;
    const uint32_t carried = c.scratch(1 * MiB, 77), v = c.scratch(2 * MiB);
    c.slot(carried).carried = true;
    c.compute({{carried, R, kStageCompute}, {v, W, kStageCompute}});
    const PassGraph two = c.build();
    Admission a = f.d().admit(f.d().frameBudget(), f.d().need(one));
    ASSERT_TRUE(a.frame) << a.what;
    const auto first = f.places(f.record(a.frame, one));
    f.t->completeAll();
    EXPECT_EQ(a.frame->shortfall(two), 0u);
    const auto second = f.places(f.record(a.frame, two));
    EXPECT_EQ(second[carried].offset, first[kept].offset);
    EXPECT_TRUE(second[v].offset + 2 * MiB <= second[carried].offset || second[carried].offset + MiB <= second[v].offset);
    a.frame->release();
}

// ---- What the trace device judges of every recording (trace/sharing.h), each fault planted ----------------------------------

uint64_t texels(const TextureDesc& d) { return textureBytes(d); }

// Two slots of 1 KiB, the first read at the fragment stage, the second written at the copy stage, with a slot between that
// orders the passes and not those stages.
struct TwoLives {
    PassGraph g;
    uint32_t s, t;
    explicit TwoLives(bool texture = false) {
        Builder b;
        s = b.scratch(KiB);
        const uint32_t other = b.scratch(KiB);
        t = texture ? b.texture(kTexStorage | kTexSampled | kTexCopyDst, Format::RGBA8Unorm, 16, 16) : b.scratch(KiB);
        b.compute({{s, W, kStageCompute}, {other, W, kStageCompute}});
        b.render({{s, R, kStageFragment}});
        b.compute({{other, RW, kStageCompute}});
        b.compute({{t, W, kStageCompute}});
        b.compute({{t, R, kStageCompute}});
        g = b.build();
    }
    // Every slot in one buffer, a KiB apart, but `t` at `at`.
    std::vector<Location> places(uint64_t at) const {
        std::vector<Location> p;
        for (uint32_t i = 0; i < g.slots.size(); ++i) p.push_back({9, i * KiB});
        p[t].offset = at;
        return p;
    }
    std::string judged(Api api, const std::vector<Location>& p, bool waits, uint64_t* pairs = nullptr) const {
        std::vector<std::vector<uint32_t>> earlier(g.slots.size());
        if (waits) earlier[t] = {s};
        const auto d = derive(g, api, earlier);
        const trace::SharingVerdict v = trace::judgeSharing({1, g, *d, p}, texels);
        if (pairs) *pairs = v.pairs;
        return v.fault;
    }
};

TEST(SharingJudged, TwoThatLiveAtOnceAreFound) {
    for (const Api api : {Api::Vulkan, Api::Metal}) {
        const TwoLives x;
        uint64_t pairs = 9;
        EXPECT_EQ(x.judged(api, x.places(2 * KiB), false, &pairs), "") << "apart";
        EXPECT_EQ(pairs, 0u);
        std::vector<Location> p = x.places(2 * KiB);
        p[1].offset = p[x.s].offset + KiB - 1;  // the last byte of `s`: the first pass writes both
        const std::string e = x.judged(api, p, true, &pairs);
        EXPECT_NE(e.find("live at once"), std::string::npos) << e;
        EXPECT_EQ(pairs, 1u);
        p[1].buffer = 10;
        EXPECT_EQ(x.judged(api, p, false), "") << "in another buffer";
    }
}

TEST(SharingJudged, ATakerThatDoesNotWaitIsFound) {
    for (const Api api : {Api::Vulkan, Api::Metal}) {
        const TwoLives x;
        uint64_t pairs = 0;
        const std::string e = x.judged(api, x.places(0), false);
        EXPECT_NE(e.find("does not wait for pass 1 "), std::string::npos) << e;
        EXPECT_EQ(x.judged(api, x.places(0), true, &pairs), "");
        EXPECT_EQ(pairs, 1u);
    }
}

TEST(SharingJudged, ATextureThatBeginsBeforeItMayIsFound) {
    const TwoLives x(true);
    auto d = std::make_shared<Derivation>(*derive(x.g, Api::Vulkan, std::vector<std::vector<uint32_t>>{{}, {}, {x.s}}));
    const std::vector<Location> p = x.places(0);
    EXPECT_EQ(trace::judgeSharing({1, x.g, *d, p}, texels).fault, "");
    d->begins.clear();
    const std::string e = trace::judgeSharing({1, x.g, *d, p}, texels).fault;
    EXPECT_NE(e.find("does not begin"), std::string::npos) << e;
}

// A slot's first use is a Write on every device (rule 3), so nothing declared reads what another left in its bytes.
TEST(SharingJudged, ASlotReadFirstIsNoGraph) {
    for (const Access first : {R, RW}) {
        Builder b;
        const uint32_t s = b.scratch();
        b.compute({{s, first, kStageCompute}});
        b.compute({{s, W, kStageCompute}});
        EXPECT_NE(validate(b.build()).find("rule 3"), std::string::npos);
    }
}

// Whoever records on a trace device is judged, without asking.
TEST(SharingJudged, EveryRecordingOfATraceDeviceIs) {
    for (const DeviceClass c : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
        Fixture f(false, true, c);
        const PassGraph g = chain({4 * MiB, 1 * MiB, 3 * MiB, 2 * MiB, 1 * MiB});
        Admission a = f.d().admit(f.d().frameBudget(), f.d().need(g));
        ASSERT_TRUE(a.frame) << a.what;
        auto r = f.record(a.frame, g);
        EXPECT_EQ(f.t->sharing().recordings, 1u);
        EXPECT_GE(f.t->sharing().pairs, 2u);
        EXPECT_EQ(f.t->sharing().faults, 0u);
        a.frame->release();
    }
}

TEST(SharingJudgedDeathTest, AFaultEndsTheProcess) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    Fixture f;
    const TwoLives x;
    const auto d = derive(x.g, Api::Vulkan);
    const std::vector<Location> p = x.places(0);
    EXPECT_DEATH(backendOf(f.d()).judgePlaced({7, x.g, *d, p}), "recording 7: slot 0 .* does not wait for pass 1 ");
    backendOf(f.d()).judgePlaced({7, x.g, *d, p, SyncMode::Derived, Mutation::SharedMemory});
    EXPECT_EQ(f.t->sharing().faults, 1u) << "a mutated device's is counted";
}

}  // namespace
}  // namespace palladion::gpu
