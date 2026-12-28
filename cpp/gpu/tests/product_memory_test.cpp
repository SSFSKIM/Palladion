// A product's memory (gpu.h, "A product's memory") on the trace device: where a component lies and when its place is free
// again, what the root holds and is charged, what goes for which reason, and what a refused or thrown call leaves. The bytes
// that kernels read and write there are the battery's (battery/products_test.cpp).
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "builder.h"

#include <gtest/gtest.h>

#include <deque>
#include <memory>
#include <new>
#include <set>
#include <string>
#include <vector>

namespace palladion::gpu {
namespace {

using namespace testing;
using trace::TraceDevice;

constexpr uint64_t KiB = 1024, MiB = 1024 * KiB;

ComponentDesc bytes(uint64_t n) { return {SlotKind::Bytes, n, {}, "bytes"}; }
ComponentDesc image(uint32_t w, uint32_t h, Format f = Format::RGBA8Unorm) {
    TextureDesc t;
    t.format = f, t.width = w, t.height = h, t.usage = kTexSampled | kTexStorage;
    return {SlotKind::Texture, 0, t, "image"};
}

struct Fixture {
    std::unique_ptr<TraceDevice> t;
    uint64_t before = 0;
    explicit Fixture(uint64_t derived = 1024 * MiB, DeviceOptions o = {}) {
        o.budgets.frame = o.budgets.resident = o.budgets.surface = 64 * MiB;
        o.budgets.derived = derived;
        o.reclaimKeptMs = 600'000, o.reclaimThread = false;
        t = TraceDevice::create(DeviceClass::VulkanCore, o);
        before = t->liveBytes();
    }
    ~Fixture() {
        t->completeAll();
        EXPECT_EQ(t->badFrees(), 0u);
        EXPECT_EQ(t->lifetimeViolations(), 0u) << t->lastLifetimeViolation();
        EXPECT_EQ(detail::budgetUnderruns(t->device()), 0u);
        EXPECT_EQ(t->allocationsUnderLock(detail::MemKind::Product) + t->allocationsUnderLock(detail::MemKind::ProductTextures), 0u);
    }
    Device& d() { return t->device(); }
    Budget& b() { return d().derivedBudget(); }
    detail::ProductMemoryStats mem() { return detail::coreOf(d()).productMemory(b()); }
    uint64_t live() { return t->liveBytes() - before; }
    uint64_t made() { return t->allocationsMade(); }
    std::shared_ptr<Product> make(std::vector<ComponentDesc> c) {
        auto p = d().product(b(), std::move(c), "p");
        EXPECT_EQ(p->state(), ProductState::Empty) << p->refusal();
        return p;
    }
    // A frame in flight, so that a step asked for between two products frees nothing for its idleness.
    std::shared_ptr<Frame> busy() {
        Reservation r;
        r.scratch = 256;
        auto frame = d().admit(d().frameBudget(), r).frame;
        before = t->liveBytes();
        return frame;
    }
};

TEST(ProductMemory, SmallBuffersLieSideBySideAndGiveTheirPlacesToTheNext) {
    Fixture f;
    auto frame = f.busy();
    const uint64_t at = f.made();
    std::vector<std::shared_ptr<Product>> p;
    for (int i = 0; i < 16; ++i) p.push_back(f.make({bytes(100 * KiB + 1), bytes(3)}));
    EXPECT_EQ(f.made(), at + 1) << "one chunk";
    EXPECT_EQ(f.b().used(), 16 * (100 * KiB + 256 + 256));
    EXPECT_EQ(f.live(), 4 * MiB);
    EXPECT_EQ(f.mem().held, 4 * MiB);
    std::set<uint64_t> offsets;
    for (const auto& q : p)
        for (int c = 0; c < 2; ++c) {
            EXPECT_EQ(q->location(c).buffer, p[0]->location(0).buffer);
            EXPECT_EQ(q->location(c).offset % 256, 0u);
            offsets.insert(q->location(c).offset);
        }
    EXPECT_EQ(offsets.size(), 32u);
    const uint64_t place = p[3]->location(0).offset;
    p[3].reset();
    EXPECT_EQ(f.make({bytes(90 * KiB)})->location(0).offset, place) << "the first place that holds it";
    const uint64_t buffer = p[0]->location(0).buffer;
    p.clear();
    EXPECT_EQ(f.mem().chunks, 0u);
    EXPECT_EQ(f.mem().kept, 4 * MiB) << "a chunk with nothing in it";
    EXPECT_EQ(f.make({bytes(1 * MiB)})->location(0).buffer, buffer);
    EXPECT_EQ(f.made(), at + 1);
    EXPECT_EQ(f.b().used(), 0u);
}

// What a pass reads and writes there is the product's own part of the chunk.
TEST(ProductMemory, ARecordingIsGivenTheProductsPartOfItsChunk) {
    Fixture f;
    auto p = f.make({bytes(4 * KiB)}), q = f.make({bytes(4 * KiB)});
    Reservation r;
    r.scratch = 8 * KiB;
    auto frame = f.d().admit(f.d().frameBudget(), r).frame;
    Builder b;
    const uint32_t sp = b.product(true, 4 * KiB), sq = b.product(true, 4 * KiB);
    b.compute({{sp, W, kStageCompute}, {sq, W, kStageCompute}});
    auto rec = f.d().record(frame, b.build(), Bindings{{{p, 0, nullptr, 0}, {q, 0, nullptr, 0}}});
    ASSERT_EQ(rec->refusal(), "");
    const auto a = f.t->bytes(*rec, sp), c = f.t->bytes(*rec, sq);
    EXPECT_EQ(a.size(), 4 * KiB);
    EXPECT_EQ(uint64_t(c.data() - a.data()), q->location(0).offset - p->location(0).offset);
    PassEncoder* e = rec->list(0)->compute(0);
    ASSERT_TRUE(e);
    EXPECT_EQ(e->address(1) - e->address(0), q->location(0).offset - p->location(0).offset);
    EXPECT_EQ(e->address(0) & 0xffffffff, p->location(0).offset);
    e->end();
    rec->list(0)->end();
}

// A shared chunk is a small part of what stands beside it, so one product that lives on keeps little.
TEST(ProductMemory, ASharedChunkIsAboutAQuarterOfWhatStands) {
    using detail::products::chunkSize;
    EXPECT_EQ(chunkSize(256, 0), 4 * MiB);
    EXPECT_EQ(chunkSize(1 * MiB + 1, 0), 8 * MiB);
    EXPECT_EQ(chunkSize(8 * MiB, 0), 32 * MiB);
    EXPECT_EQ(chunkSize(256, 31 * MiB), 8 * MiB);
    EXPECT_EQ(chunkSize(256, 32 * MiB), 16 * MiB);
    EXPECT_EQ(chunkSize(256, 4096 * MiB), 32 * MiB);
    // 3,000 small products come and go, and one in fifty stays: what is held stays within what the products have and one
    // chunk each of them keeps, and the chunks of the first few are the small ones.
    Fixture f;
    auto frame = f.busy();
    std::vector<std::shared_ptr<Product>> live, stay;
    for (int i = 0; i < 3000; ++i) {
        live.push_back(f.make({bytes(64 * KiB)}));
        if (i % 50 == 0) stay.push_back(live.back());
        if (live.size() > 100) live.erase(live.begin());
    }
    live.clear();
    EXPECT_LE(f.mem().held - f.mem().kept, 12 * MiB) << "61 products of 64 KiB stay";
    stay.clear();
    EXPECT_EQ(f.mem().held, f.mem().kept);
}

TEST(ProductMemory, ALargeOneIsAloneInItsClassAndItsChunkServesTheNext) {
    Fixture f;
    auto frame = f.busy();
    auto p = f.make({bytes(9 * MiB), image(2048, 1536)});  // 12 MiB
    const uint64_t at = f.made(), buffer = p->location(0).buffer;
    EXPECT_EQ(f.mem().held, 21 * MiB);
    p.reset();
    EXPECT_EQ(f.mem().kept, 21 * MiB);
    // The same description takes the image too: nothing at all is asked of the driver.
    const uint64_t images = f.t->textures().made;
    p = f.make({bytes(9 * MiB - 5), image(2048, 1536)});
    EXPECT_EQ(p->location(0).buffer, buffer);
    EXPECT_EQ(f.t->textures().made, images);
    p.reset();
    // Another of the class: its image is made there.
    p = f.make({image(1536, 2048)});
    EXPECT_EQ(f.t->textures().made, images + 1);
    EXPECT_EQ(f.made(), at);
    p.reset();
}

// A dropped texture's place is taken again at once, unless a submission still prepares its image: then once that has ended.
TEST(ProductMemory, ATexturesPlaceIsFreeOnceNothingSubmittedNamesItsImage) {
    for (const bool prepared : {false, true}) {
        SCOPED_TRACE(prepared);
        Fixture f;
        auto frame = f.busy();
        auto stays = f.make({image(256, 256)});
        auto p = f.make({image(256, 256)});
        Builder b;
        b.compute({{b.scratch(), W, kStageCompute}});
        auto rec = f.d().record(frame, b.build());
        ASSERT_EQ(rec->refusal(), "");
        rec->list(0)->compute(0)->end(), rec->list(0)->end();
        const SegmentRef ref{rec, 0};
        const Serial s = f.d().submit({&ref, 1});
        ASSERT_NE(s, 0u);
        if (prepared) f.t->holdFrees(s);
        p.reset();
        EXPECT_EQ(f.mem().pending, 1u);
        p = f.make({image(256, 256)});
        const auto places = f.t->texturePlaces();
        EXPECT_EQ(places[2].offset == places[1].offset, !prepared);
        EXPECT_EQ(f.mem().pending, prepared ? 1u : 0u);
        EXPECT_EQ(f.t->allocationsMade(), 2u) << "the frame's chunk and the products'";
        ASSERT_TRUE(f.d().reclaim());
        f.t->completeAll();
        ASSERT_TRUE(f.d().reclaim());
        EXPECT_EQ(f.mem().pending, 0u);
        EXPECT_EQ(f.t->textures().live, 2u);
        rec.reset();
    }
}

// What a submission binds keeps its place until that submission has ended, whoever dropped the product. A backend may hold
// a submission back before it commits it (Metal, with structure builds), and its images are still to be read then.
TEST(ProductMemory, WhatASubmissionBindsKeepsItsPlaceUntilItHasEnded) {
    Fixture f;
    auto frame = f.busy();
    auto stays = f.make({image(256, 256), bytes(4 * KiB)});
    auto p = f.make({image(256, 256), bytes(4 * KiB)});
    const auto first = f.t->texturePlaces().back();
    const uint64_t offset = p->location(1).offset;
    Builder b;
    const uint32_t t = b.product(true, 4 * KiB), s = b.product(true, 4 * KiB);
    b.g.slots[t].kind = SlotKind::Texture, b.g.slots[t].bytes = 0, b.g.slots[t].texture = image(256, 256).texture;
    b.compute({{t, W, kStageCompute}, {s, W, kStageCompute}});
    auto rec = f.d().record(frame, b.build(), Bindings{{{p, 0, nullptr, 0}, {p, 1, nullptr, 0}}});
    ASSERT_EQ(rec->refusal(), "");
    rec->list(0)->compute(0)->end(), rec->list(0)->end();
    const SegmentRef ref{rec, 0};
    ASSERT_NE(f.d().submit({&ref, 1}), 0u);
    rec.reset();
    p.reset();
    ASSERT_TRUE(f.d().reclaim());
    auto q = f.make({image(256, 256), bytes(4 * KiB)});
    EXPECT_NE(f.t->texturePlaces().back().offset, first.offset);
    EXPECT_NE(q->location(1).offset, offset);
    f.t->completeAll();
    ASSERT_TRUE(f.d().reclaim());
    q = f.make({image(256, 256), bytes(4 * KiB)});
    EXPECT_EQ(f.t->texturePlaces().back().offset, first.offset);
    EXPECT_EQ(q->location(1).offset, offset);
}

// Who was refused between a texture's credit and its place is called when the place is free.
TEST(ProductMemory, APlaceThatIsFreeLaterCallsWhoWaitsOnTheDevice) {
    Fixture f;
    auto frame = f.busy();
    const ComponentDesc c = image(512, 512);
    std::vector<std::shared_ptr<Product>> stay;
    for (int i = 0; i < 3; ++i) stay.push_back(f.make({c}));
    auto p = f.make({c});
    EXPECT_EQ(f.mem().gapBytes, 0u);
    f.t->capMemory(f.t->liveBytes());
    Builder b;
    b.compute({{b.scratch(), W, kStageCompute}});
    auto rec = f.d().record(frame, b.build());
    rec->list(0)->compute(0)->end(), rec->list(0)->end();
    const SegmentRef ref{rec, 0};
    const Serial s = f.d().submit({&ref, 1});
    f.t->holdFrees(s);
    p.reset();
    auto q = f.d().product(f.b(), {c}, "q");
    ASSERT_EQ(q->state(), ProductState::Refused);
    ASSERT_TRUE(q->refused().waits());
    int calls = 0;
    ASSERT_TRUE(f.b().whenRoom(q->refused().ticket(), [&] { ++calls; }));
    for (int i = 0; i < 3; ++i) ASSERT_TRUE(f.d().reclaim());
    if (calls) {  // its refusal's own recovery: nothing has changed for it, and it is refused and waits again
        q = f.d().product(f.b(), {c}, "q", q->refused().lineage());
        ASSERT_TRUE(q->refused().waits());
        calls = 0;
        ASSERT_TRUE(f.b().whenRoom(q->refused().ticket(), [&] { ++calls; }));
        for (int i = 0; i < 3; ++i) ASSERT_TRUE(f.d().reclaim());
        EXPECT_EQ(calls, 0);
    }
    f.t->completeAll();
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(f.make({c})->state(), ProductState::Empty);
    rec.reset();
}

// A call's own undoing is no news for it: refused after an image of its was placed, it isn't called for that image's place.
TEST(ProductMemory, ACallIsNotCalledForItsOwnPlace) {
    Fixture f;
    auto frame = f.busy();
    auto stays = f.make({image(256, 256)});
    int calls = 0;
    auto q = std::shared_ptr<Product>();
    const auto ask = [&] {
        f.t->refuseTexturePlacementsAfter(1);
        q = f.d().product(f.b(), {image(256, 256), image(256, 256)}, "q", q ? q->refused().lineage() : Lineage{});
        ASSERT_EQ(q->state(), ProductState::Refused);
        ASSERT_TRUE(q->refused().waits());
        ASSERT_TRUE(f.b().whenRoom(q->refused().ticket(), [&] { ++calls; }));
    };
    ask();
    for (int i = 0; i < 4; ++i) ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(calls, 1) << "once, as its recovery completes";
    ask();
    for (int i = 0; i < 4; ++i) ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(calls, 1);
    EXPECT_EQ(f.mem().pending, 0u);
    stays.reset();
    EXPECT_EQ(calls, 2) << "a product's end is";
    f.t->refuseTexturePlacementsAfter(~0ull);
    EXPECT_EQ(f.make({image(256, 256), image(256, 256)})->state(), ProductState::Empty);
}

// Random products in a full budget. What the root holds is what the device gave for them; it is at the limit and a quarter at
// most, or used() says by how much it is more, and then nothing is kept.
TEST(ProductMemory, WhatIsHeldIsCountedAndKeptWithinAQuarterMore) {
    for (const bool textures : {false, true}) {
        SCOPED_TRACE(textures);
        Fixture f(256 * MiB);
        auto frame = f.busy();
        std::deque<std::shared_ptr<Product>> live;
        uint32_t x = 99;
        uint64_t asked = 0, past = 0;
        const uint64_t at = f.made();
        const int n = 4000;
        for (int i = 0; i < n; ++i) {
            x = x * 1664525u + 1013904223u;
            const uint32_t size = x >> 8;
            const ComponentDesc c = textures ? image(64 + size % 2000, 64 + (size >> 11) % 1500)
                                             : bytes(size % 3 ? 1 + size % (300 * KiB) : 1 * MiB + size % (15 * MiB));
            const uint64_t need = detail::alignUp(textures ? textureBytes(c.texture) : c.bytes);
            while (f.b().used() + need > f.b().limit()) {
                ASSERT_FALSE(live.empty());
                const size_t which = (x >> 3) % std::min<size_t>(live.size(), 6);
                live.erase(live.begin() + std::ptrdiff_t(which));
            }
            live.push_back(f.make({c}));
            asked += need;
            const auto m = f.mem();
            uint64_t charged = 0;
            for (const auto& p : live)
                charged += detail::alignUp(textures ? textureBytes(p->component(0).texture) : p->component(0).bytes);
            ASSERT_EQ(m.charged, charged) << i;
            ASSERT_EQ(f.b().used(), m.charged + m.past) << i;
            ASSERT_EQ(m.hold, 320 * MiB);
            ASSERT_LE(m.held - m.leaving, m.hold + m.past) << i;
            if (m.past) ASSERT_EQ(m.kept, 0u) << i;
            past = std::max(past, m.past);
            ASSERT_TRUE(f.d().reclaim());
            ASSERT_EQ(f.live(), f.mem().held) << i;
            ASSERT_EQ(f.mem().leaving, 0u) << i;
        }
        std::printf("[product-memory] %s: %d products of %.0f MiB in 256 MiB: %llu allocations, at most %.1f MiB past the hold\n",
                    textures ? "textures" : "buffers", n, double(asked) / double(MiB), (unsigned long long)(f.made() - at),
                    double(past) / double(MiB));
        EXPECT_LT(f.made() - at, uint64_t(n) / 4);
        live.clear();
        f.b().setLimit(8 * MiB);
        ASSERT_TRUE(f.d().reclaim());
        EXPECT_LE(f.live(), 10 * MiB);
        frame.reset();
    }
}

// Products are refused by their bytes alone, never for the chunks' sake.
TEST(ProductMemory, WhatFitsTheLimitByItsBytesIsServed) {
    Fixture f(16 * MiB);
    auto frame = f.busy();
    std::vector<std::shared_ptr<Product>> p;
    for (int i = 0; i < 16; ++i) p.push_back(f.make({bytes(1 * MiB)}));
    // Every second one goes, and what comes fits none of the places.
    for (int i = 0; i < 16; i += 2) p[size_t(i)].reset();
    for (int i = 0; i < 2; ++i) p.push_back(f.make({bytes(4 * MiB)}));
    EXPECT_GT(f.mem().past, 0u);
    EXPECT_EQ(f.b().used(), 16 * MiB + f.mem().past);
    auto over = f.d().product(f.b(), {bytes(1)}, "over");
    EXPECT_EQ(over->state(), ProductState::Refused);
    EXPECT_TRUE(over->refused().waits());
}

// A root over a lowered limit: what it is charged past the limit is counted once, though the chunks are past the hold as well.
TEST(ProductMemory, ALoweredLimitCountsOnceWhatStands) {
    Fixture f;
    auto frame = f.busy();
    std::vector<std::shared_ptr<Product>> p;
    for (int i = 0; i < 10; ++i) p.push_back(f.make({bytes(10 * MiB)}));
    f.b().setLimit(40 * MiB);
    EXPECT_EQ(f.b().used(), 100 * MiB);
    p.resize(5);  // what it is over by, and what the chunks may come to with it
    EXPECT_EQ(f.b().used(), 50 * MiB);
    p.resize(4);
    EXPECT_EQ(f.b().used(), 40 * MiB);
    EXPECT_EQ(f.mem().kept, 10 * MiB);
}

// The device has no room for a whole chunk, but has it for what was asked: that is made, and nobody was refused.
TEST(ProductMemory, ARefusedChunkIsAskedForAgainAtTheComponentsOwnSizes) {
    Fixture f;
    auto frame = f.busy();
    f.t->capMemory(f.t->liveBytes() + 300 * KiB);
    auto p = f.make({bytes(100 * KiB), bytes(130 * KiB), bytes(10 * KiB + 1)});
    EXPECT_EQ(f.live(), 240 * KiB + 256);
    EXPECT_EQ(f.mem().held, 240 * KiB + 256);
    EXPECT_NE(p->location(0).buffer, p->location(1).buffer);
    // No pressure: a step frees nothing that is kept.
    p.reset();
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.live(), 240 * KiB + 256);
    // Its own sizes refused too: the call is, and leaves nothing.
    f.t->capMemory(f.t->liveBytes() + 100 * KiB);
    auto q = f.d().product(f.b(), {bytes(90 * KiB), image(300, 300)}, "q");
    EXPECT_EQ(q->state(), ProductState::Refused);
    EXPECT_TRUE(q->refused().waits());
    EXPECT_EQ(f.b().used(), 0u);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.live(), 0u) << "what it made, and under the pressure all that was kept";
    EXPECT_EQ(f.mem().held, 0u);
}

// What the device refused is not asked for again by each call that follows: a smaller chunk is, till something was freed.
TEST(ProductMemory, ARefusedChunkIsNotAskedForByEveryCall) {
    Fixture f;
    auto frame = f.busy();
    f.t->capMemory(f.t->liveBytes() + 7 * MiB);
    auto p = f.make({bytes(2 * MiB)});  // of 8 MiB, refused
    EXPECT_EQ(f.live(), 2 * MiB);
    auto q = f.make({bytes(2 * MiB)}), r = f.make({bytes(2 * MiB)});
    EXPECT_EQ(f.live(), 6 * MiB);
    EXPECT_EQ(q->location(0).buffer, r->location(0).buffer);
}

// A root's ranges and its products share what is kept.
TEST(ProductMemory, WhatIsKeptOfRangesCountsAgainstTheHold) {
    Fixture f(64 * MiB);
    auto frame = f.busy();
    ASSERT_TRUE(f.d().allocate(f.b(), 40 * MiB, "range"));
    f.make({bytes(20 * MiB)});
    EXPECT_EQ(f.mem().kept, 20 * MiB);
    f.make({bytes(24 * MiB)});
    EXPECT_EQ(f.mem().kept, 24 * MiB) << "40 of the 80 are the range's";
}

// A call that throws or is refused gives back the places it took beside others.
TEST(ProductMemory, ACallThatCameToNothingLeavesThePlacesFree) {
    Fixture f;
    auto frame = f.busy();
    auto stays = f.make({bytes(64 * KiB), image(256, 256)});
    const auto was = f.mem();
    f.t->throwOnAllocate(0);
    EXPECT_THROW(f.d().product(f.b(), {bytes(64 * KiB), image(256, 256), bytes(9 * MiB)}, "thrown"), std::bad_alloc);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.mem().held, was.held);
    EXPECT_EQ(f.mem().gapBytes, was.gapBytes);
    EXPECT_EQ(f.b().used(), was.charged);
    f.t->refuseTexturePlacementsAfter(1);
    auto q = f.d().product(f.b(), {image(256, 256), bytes(64 * KiB), image(256, 256)}, "refused");
    EXPECT_EQ(q->state(), ProductState::Refused);
    f.t->refuseTexturePlacementsAfter(~0ull);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.mem().held, was.held);
    EXPECT_EQ(f.mem().gapBytes, was.gapBytes);
    EXPECT_EQ(f.mem().pending, 0u);
    EXPECT_EQ(f.t->textures().live, 1u);
    EXPECT_EQ(f.b().used(), was.charged);
}

// The device short of memory takes every chunk with nothing in it; one that holds a product stays.
TEST(ProductMemory, PressureFreesWhatHoldsNoProduct) {
    Fixture f;
    auto frame = f.busy();
    auto stays = f.make({bytes(64 * KiB), image(256, 256)});
    f.make({bytes(20 * MiB), image(2048, 2048)});
    f.make({image(2048, 1536)});
    EXPECT_GT(f.mem().kept, 40 * MiB);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_GT(f.mem().kept, 40 * MiB) << "nobody asked for it";
    f.t->systemMemory(detail::SystemMemory::Critical);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.mem().kept, 0u);
    EXPECT_EQ(f.live(), 8 * MiB);
    EXPECT_EQ(f.t->textures().live, 1u);
}

// While the system is short of memory what is kept stays only beside what the limit leaves, and nothing is made ahead.
TEST(ProductMemory, ASystemShortOfMemoryGetsBackWhatIsKeptPastTheLimit) {
    Fixture f(72 * MiB);
    auto frame = f.busy();
    std::vector<std::shared_ptr<Product>> p;
    for (int i = 0; i < 7; ++i) p.push_back(f.make({bytes(10 * MiB)}));
    p.resize(3);
    p.push_back(f.make({bytes(16 * MiB)}));
    EXPECT_EQ(f.mem().held, 86 * MiB);
    f.t->systemMemory(detail::SystemMemory::Warning);
    EXPECT_EQ(f.mem().held - f.mem().leaving, 66 * MiB);
    EXPECT_EQ(f.d().makeAhead(f.b(), {{bytes(1)}}), 0u);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.live(), 66 * MiB);
    const uint64_t at = f.made();
    for (int i = 0; i < 2; ++i) p.push_back(f.make({bytes(10 * MiB)}));
    EXPECT_EQ(f.made(), at) << "served from what stayed";
    EXPECT_EQ(f.mem().kept, 0u);
    f.t->systemMemory(detail::SystemMemory::Normal);
    EXPECT_EQ(f.d().makeAhead(f.b(), {{bytes(1)}}), 4 * MiB);
}

TEST(ProductMemory, MakeAheadMakesWhatTheNextOnesWouldMiss) {
    Fixture f(256 * MiB);
    const std::vector<ComponentDesc> next{bytes(64 * KiB), image(2048, 2048), image(2048, 2048), bytes(100 * KiB), bytes(12 * MiB)};
    EXPECT_EQ(f.d().makeAhead(f.b(), next), 4 * MiB + 2 * 16 * MiB + 12 * MiB);
    EXPECT_EQ(f.mem().kept, 48 * MiB);
    EXPECT_EQ(f.b().used(), 0u);
    EXPECT_EQ(f.d().makeAhead(f.b(), next), 0u) << "all of it is there";
    EXPECT_EQ(f.mem().kept, 48 * MiB);
    const uint64_t at = f.made();
    std::vector<std::shared_ptr<Product>> p;
    for (const ComponentDesc& c : next) p.push_back(f.make({c}));
    EXPECT_EQ(f.made(), at);
    EXPECT_EQ(f.mem().kept, 0u);
    // It sends nothing to its free: where what is held leaves no room, none is made.
    p.clear();
    std::vector<ComponentDesc> many(17, bytes(16 * MiB));
    EXPECT_EQ(f.d().makeAhead(f.b(), many), 272 * MiB);
    EXPECT_EQ(f.mem().kept, 320 * MiB);
    EXPECT_EQ(f.d().makeAhead(f.b(), {{bytes(20 * MiB)}}), 0u);
    EXPECT_EQ(f.mem().kept, 320 * MiB);
    // And of all that is kept it goes first.
    f.b().setLimit(64 * MiB);
    EXPECT_EQ(f.mem().kept, 80 * MiB);
    for (const ComponentDesc& c : next) p.push_back(f.make({c}));
    EXPECT_EQ(f.made(), at + 17);
}

// It looks at what is kept and leaves it as it was: its images, and its place among what goes first.
TEST(ProductMemory, MakeAheadTakesNothingOfWhatIsKept) {
    DeviceOptions o;
    o.reclaimIdleMs = 0;
    Fixture f(256 * MiB, o);
    {
        auto frame = f.busy();
        f.make({image(2048, 2048), bytes(9 * MiB)});
    }
    const std::vector<ComponentDesc> next{image(4096, 1024), bytes(9 * MiB), bytes(12 * MiB)};
    const uint64_t images = f.t->textures().live;
    ASSERT_EQ(f.d().makeAhead(f.b(), next), 12 * MiB);
    EXPECT_EQ(f.d().makeAhead(f.b(), next), 0u);
    EXPECT_EQ(f.mem().leaving, 0u);
    EXPECT_EQ(f.t->textures().live, images);
    // The pause ends its keeping: 16 MiB of what was used stay, and what was made ahead goes before them.
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.mem().kept, 9 * MiB);
    const uint64_t at = f.made();
    f.make({bytes(9 * MiB)});
    EXPECT_EQ(f.made(), at);
}

// While the device is short, and on a frame's path, it makes nothing; and its own refusal is nobody's.
TEST(ProductMemory, MakeAheadStandsBackUnderPressure) {
    Fixture f;
    auto frame = f.busy();
    const ComponentDesc big[] = {bytes(16 * MiB)};
    f.make({bytes(10 * MiB)});
    f.t->capMemory(f.t->liveBytes());
    EXPECT_EQ(f.d().makeAhead(f.b(), big), 0u);
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.mem().kept, 10 * MiB) << "its refusal took what was kept";
    EXPECT_EQ(f.mem().held, 10 * MiB);
    auto q = f.d().product(f.b(), {bytes(16 * MiB)}, "refused");
    EXPECT_EQ(q->state(), ProductState::Refused);
    f.t->capMemory(~0ull);
    EXPECT_EQ(f.d().makeAhead(f.b(), big), 0u) << "the device is short until something has come back";
}

// The control: each component in memory of its own, which goes with it.
TEST(ProductMemory, WithoutThePoolEachHasMemoryOfItsOwn) {
    DeviceOptions o;
    o.poolProducts = false;
    Fixture f(1024 * MiB, o);
    auto frame = f.busy();
    auto p = f.make({bytes(1000), image(16, 16), image(2048, 2048)});
    EXPECT_EQ(f.live(), 1024 + 1024 + 16 * MiB);
    EXPECT_EQ(f.mem().held, f.live());
    p.reset();
    ASSERT_TRUE(f.d().reclaim());
    EXPECT_EQ(f.live(), 0u);
    EXPECT_EQ(f.mem().held, 0u);
}

// Under poison each component has memory of its own, so that a stray write of one is no other's.
TEST(ProductMemory, UnderPoisonNothingIsShared) {
    DeviceOptions o;
    o.poison = true;
    Fixture f(1024 * MiB, o);
    auto p = f.make({bytes(256), bytes(256), image(16, 16), image(16, 16)});
    EXPECT_NE(p->location(0).buffer, p->location(1).buffer);
    EXPECT_EQ(p->location(1).offset, 0u);
    EXPECT_EQ(f.mem().chunks, 0u);
    EXPECT_EQ(f.live(), 256u + 256 + 1024 + 1024);
}

// No texture lies across a multiple of the border, beside others or alone, and no buffer minds it.
TEST(ProductMemory, NoTextureLiesAcrossTheBorder) {
    DeviceOptions o;
    o.textureBorder = 1 * MiB;
    Fixture f(1024 * MiB, o);
    std::vector<std::shared_ptr<Product>> p;
    for (int i = 0; i < 12; ++i) p.push_back(f.make({image(400, 256 + 16 * uint32_t(i)), bytes(700 * KiB)}));
    for (const auto& at : f.t->texturePlaces()) EXPECT_EQ(at.offset / MiB, (at.offset + at.bytes - 1) / MiB) << at.offset;
}

// A resize takes a place as a new product does.
TEST(ProductMemory, AResizedComponentMovesToAnotherPlace) {
    Fixture f;
    auto frame = f.busy();
    auto p = f.make({bytes(64 * KiB)});
    const uint64_t at = f.made();
    ASSERT_FALSE(p->resize(0, 128 * KiB));
    EXPECT_EQ(p->location(0).offset, 64 * KiB);
    EXPECT_EQ(f.b().used(), 128 * KiB);
    EXPECT_EQ(f.made(), at);
    ASSERT_FALSE(p->resize(0, 20 * MiB));
    EXPECT_EQ(f.made(), at + 1);
    EXPECT_EQ(f.mem().charged, 20 * MiB);
    EXPECT_EQ(f.mem().kept, 4 * MiB);
    f.t->throwOnAllocate(0);
    EXPECT_THROW((void)p->resize(0, 40 * MiB), std::bad_alloc);
    EXPECT_EQ(f.mem().charged, 20 * MiB);
    EXPECT_EQ(f.mem().held, 24 * MiB);
    ASSERT_FALSE(p->resize(0, 1 * MiB));
    EXPECT_EQ(f.b().used(), 1 * MiB);
}

}  // namespace
}  // namespace palladion::gpu
