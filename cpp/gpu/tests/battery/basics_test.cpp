// The core battery's single-purpose cases (the plan's M2): facts and the manifest; memory of every kind against CPU
// values; resident memory, the table and every pointer form; location(); copies and fills; draws and dispatches,
// direct and indirect; a target written in parts and its counter-example; the bump allocator.
#include "battery.h"

#include <algorithm>
#include <cstdlib>
#include <numeric>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;  // the generated modules' namespace
constexpr uint32_t kN = 4096;                 // words of a byte slot in these cases

TEST(Facts, ClassFactsAndManifest) {
    PLD_GPU_OPEN(d, testkit::options());
    const DeviceFacts& f = d->facts();
    if (testkit::executor() == "metal") {
        EXPECT_EQ(d->deviceClass(), DeviceClass::AppleTile);
        EXPECT_EQ(f.backend, Backend::Metal);
        EXPECT_GE(f.appleFamily, 7u);
    } else {
        EXPECT_EQ(d->deviceClass(), DeviceClass::VulkanCore);
        EXPECT_EQ(f.backend, Backend::Vulkan);
        EXPECT_TRUE(f.requiredFeatures);
        EXPECT_EQ(f.appleGpu, testkit::appleGpu());
    }
    EXPECT_FALSE(f.adapter.empty());
    EXPECT_GT(f.limits.maxSlotBytes, 0u);
    EXPECT_GT(f.limits.memoryBudget, 0u);
    EXPECT_GT(f.subgroupSize, 0u);
    const std::string m = testkit::manifest(*d);
    EXPECT_NE(m.find(className(d->deviceClass())), std::string::npos) << m;
    // The positive control on the backend's own read of its validation (design section 17): asked for and set up, it
    // must be read as on.
    if (testkit::options().validation) {
        EXPECT_TRUE(d->validationState().api) << testkit::validationTag(*d);
        if (f.backend == Backend::Metal) EXPECT_TRUE(d->validationState().shader) << testkit::validationTag(*d);
    }
    EXPECT_NE(m.find("\"validation\":{"), std::string::npos) << m;
    if (f.backend == Backend::Vulkan) {
        EXPECT_NE(m.find("\"shaderDrawParameters\":true"), std::string::npos) << "a vulkan_core feature (residue 13)";
        // A device without timestamps names why, so the cases that need them skip by the manifest, not silently.
        if (!f.timestamps) EXPECT_NE(m.find("\"exclusions\":{\"timestamps\""), std::string::npos) << m;
    }
    testkit::writeManifest(*d);
    std::printf("[gpu-battery] %s: %s\n", testkit::executor().c_str(), m.c_str());
    EXPECT_TRUE(testkit::noErrors(*d));
}

// Stream (the CPU's), Scratch and Readback memory, each against CPU values: a kernel reads the stream, writes scratch;
// a copy moves it to a Readback slot; another kernel writes a Readback slot directly.
TEST(Memory, StreamScratchReadback) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto scaleAdd = k.compute(shaders::basics(), "csScaleAdd"), write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(scaleAdd && write);
    Builder b;
    const uint32_t S = b.stream(kN * 4), A = b.scratch(kN * 4), RB = b.readback(kN * 4), R2 = b.readback(kN * 4);
    const uint32_t p0 = b.compute({{S, R, kStageCompute}, {A, W, kStageCompute}});
    const uint32_t p1 = b.copy(A, RB);
    const uint32_t p2 = b.compute({{R2, W, kStageCompute}});
    const PassGraph g = b.build();
    auto out = runGraph(
        *d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p == p1) return l.copy(p, 0, 0, kN * 4);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush w;
            w.n = kN;
            if (p == p0) {
                w.src = e->address(0), w.dst = e->address(1), w.scale = 3, w.salt = 11;
                e->dispatch(scaleAdd.get(), &w, sizeof w, kN / 64);
            } else if (p == p2) {
                w.dst = e->address(0), w.salt = 5;
                e->dispatch(write.get(), &w, sizeof w, kN / 64);
            }
            e->end();
            return true;
        },
        {RB, R2}, {},
        [&](Frame& f) {
            auto s = f.stream(g.slots[S].key, kN * 4);
            ASSERT_EQ(s.size(), kN * 4u);
            auto* w = reinterpret_cast<uint32_t*>(s.data());
            for (uint32_t i = 0; i < kN; ++i) w[i] = i * 7 + 1;
        });
    ASSERT_EQ(out.size(), 2u);
    const auto r = words(out[0]), r2 = words(out[1]);
    ASSERT_EQ(r.size(), kN);
    for (uint32_t i = 0; i < kN; ++i) {
        ASSERT_EQ(r[i], (i * 7 + 1) * 3 + 11) << "word " << i;
        ASSERT_EQ(r2[i], mix(i, 0, 5, i)) << "word " << i;
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// Resident memory three ways (a mapped write, a staged copy, a staged texture) and each pointer form the layer's Slang
// allows: a pointer in the pushed block, indexing through it, a pointer field read from memory, a store through it,
// and a handle from a table index (Device::tableAddress). Also location(): address == bufferAddress(buffer) + offset.
TEST(PointerForms, EveryFormAgainstCpuValues) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto pointers = k.compute(shaders::forms(), "csPointers");
    ASSERT_TRUE(pointers);
    constexpr uint32_t n = 256, width = 16;
    // The texture: n texels in 16 rows, staged.
    TextureDesc td;
    td.format = Format::R32Uint, td.width = width, td.height = n / width, td.usage = kTexSampled | kTexCopyDst;
    auto tex = d->allocateTexture(d->residentBudget(), td, "pointer-forms texture");
    ASSERT_EQ(tex->state(), RangeState::Allocated) << tex->refusal();
    {
        auto st = d->stage(tex);
        ASSERT_EQ(st->bytes().size(), n * 4u);
        auto* w = reinterpret_cast<uint32_t*>(st->bytes().data());
        for (uint32_t i = 0; i < n; ++i) w[i] = 1000 + i;
        ASSERT_TRUE(st->commit());
    }
    Builder b;
    const uint32_t nodesSlot = b.stream(n * sizeof(Node)), out = b.readback(n * 4);
    const uint32_t p0 = b.compute({{nodesSlot, R, kStageCompute}, {out, W, kStageCompute}});
    const PassGraph g = b.build();
    std::shared_ptr<Frame> f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    auto s = f->stream(g.slots[nodesSlot].key, n * sizeof(Node));
    ASSERT_EQ(s.size(), n * sizeof(Node));
    auto r = d->record(f, g);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    auto captured = Captured::on(r, {out});  // readable in the hook, not once the recording is done
    const Pin pin = r->pin(tex);
    ASSERT_TRUE(pin.ok());
    List* l = r->list(0);
    PassEncoder* e = l->compute(p0);
    ASSERT_TRUE(e);
    // The nodes: each a value and the address of the out slot, written into stream memory before the submit.
    auto* nodes = reinterpret_cast<Node*>(s.data());
    for (uint32_t i = 0; i < n; ++i) nodes[i] = {i * 5 + 2, 0, e->address(1)};
    // location(): the address is the buffer's address plus the offset, for a frame slot and the resident range.
    const Location lo = e->location(1);
    EXPECT_EQ(e->address(1), testkit::bufferAddress(*d, lo.buffer) + lo.offset);
    EXPECT_EQ(pin.location.buffer, tex->location().buffer);
    PointerPush pp{e->address(0), d->tableAddress(), n, pin.index, width, 0};
    e->dispatch(pointers.get(), &pp, sizeof pp, n / 64);
    e->end();
    ASSERT_TRUE(l->end());
    const SegmentRef ref{r, 0};
    const Serial serial = d->submit({&ref, 1});
    ASSERT_NE(serial, 0u) << r->refusal();
    d->wait(serial);
    const auto bytes = captured->get()[0];
    const std::span<const uint8_t> got(bytes);
    ASSERT_EQ(got.size(), n * 4u);
    const auto* w = reinterpret_cast<const uint32_t*>(got.data());
    for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(w[i], (i * 5 + 2) * 3 + 1000 + i) << "word " << i;
    EXPECT_EQ(tex->state(), RangeState::Published);
    f->release();
    EXPECT_TRUE(testkit::noErrors(*d));
}

// location() of resident byte ranges, mapped and staged: address == bufferAddress(buffer) + offset, and the mapped
// write and the staged copy both reach a kernel.
TEST(Location, ResidentRangesMappedAndStaged) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto scaleAdd = k.compute(shaders::basics(), "csScaleAdd");
    ASSERT_TRUE(scaleAdd);
    constexpr uint32_t n = 1024;
    auto mapped = d->allocate(d->residentBudget(), n * 4, "mapped");
    auto staged = d->allocate(d->residentBudget(), n * 4, "staged");
    ASSERT_EQ(mapped->state(), RangeState::Allocated);
    ASSERT_TRUE(mapped->cpu());
    for (uint32_t i = 0; i < n; ++i) reinterpret_cast<uint32_t*>(mapped->cpu())[i] = i + 3;
    ASSERT_TRUE(mapped->publish());
    {
        auto st = d->stage(staged);
        for (uint32_t i = 0; i < n; ++i) reinterpret_cast<uint32_t*>(st->bytes().data())[i] = i * 2;
        ASSERT_TRUE(st->commit());
    }
    Builder b;
    const uint32_t o1 = b.readback(n * 4), o2 = b.readback(n * 4);
    b.compute({{o1, W, kStageCompute}});
    b.compute({{o2, W, kStageCompute}});
    const PassGraph g = b.build();
    std::shared_ptr<Frame> f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    auto r = d->record(f, g);
    auto captured = Captured::on(r, {o1, o2});  // readable in the hook, not once the recording is done
    const Pin pm = r->pin(mapped), ps = r->pin(staged);
    ASSERT_TRUE(pm.ok() && ps.ok());
    for (const auto& range : {mapped, staged}) {
        const Location lo = range->location();
        const Pin& p = range == mapped ? pm : ps;
        EXPECT_EQ(p.address, testkit::bufferAddress(*d, lo.buffer) + lo.offset) << range->label();
    }
    List* l = r->list(0);
    for (uint32_t p = 0; p < 2; ++p) {
        PassEncoder* e = l->compute(p);
        ASSERT_TRUE(e);
        WritePush w;
        w.dst = e->address(0), w.src = p == 0 ? pm.address : ps.address, w.n = n, w.scale = 2, w.salt = p;
        e->dispatch(scaleAdd.get(), &w, sizeof w, n / 64);
        e->end();
    }
    ASSERT_TRUE(l->end());
    const SegmentRef ref{r, 0};
    const Serial serial = d->submit({&ref, 1});
    ASSERT_NE(serial, 0u) << r->refusal();
    d->wait(serial);
    const auto both = captured->get();
    const std::span<const uint8_t> a(both[0]), c(both[1]);
    ASSERT_EQ(a.size(), n * 4u);
    for (uint32_t i = 0; i < n; ++i) {
        ASSERT_EQ(reinterpret_cast<const uint32_t*>(a.data())[i], (i + 3) * 2 + 0) << i;
        ASSERT_EQ(reinterpret_cast<const uint32_t*>(c.data())[i], i * 2 * 2 + 1) << i;
    }
    f->release();
    EXPECT_TRUE(testkit::noErrors(*d));
}

// Copies (bytes to bytes, bytes to a texture, a texture to bytes) and fills (one byte value, and four bytes that
// differ, which Metal runs as a kernel), against CPU values.
TEST(Copies, BuffersTexturesAndFills) {
    PLD_GPU_OPEN(d, testkit::options());
    constexpr uint32_t w = 32, h = 8, n = w * h;
    Builder b;
    const uint32_t S = b.stream(n * 4), A = b.scratch(n * 4);
    const uint32_t T = b.texture(kTexCopySrc | kTexCopyDst | kTexSampled, Format::R32Uint, w, h);
    const uint32_t R1 = b.readback(n * 4), F1 = b.scratch(n * 4), F2 = b.scratch(n * 4), R2 = b.readback(n * 4),
                   R3 = b.readback(n * 4);
    b.copy(S, A);            // 0
    b.copy(A, T);            // 1: bytes to a texture
    b.copy(T, R1);           // 2: a texture to bytes
    b.fill(F1);              // 3: 0x07070707
    b.fill(F2);              // 4: 0x12345678
    b.copy(F1, R2);          // 5
    b.copy(F2, R3);          // 6
    const PassGraph g = b.build();
    auto out = runGraph(
        *d, g,
        [&](List& l, uint32_t p, Frame&) {
            switch (p) {
                case 0: return l.copy(p, 0, 0, n * 4);
                case 1: return l.copy(p, 0, 0, 0);
                case 2: return l.copy(p, 0, 0, 0);
                case 3: return l.fill(p, 0, n * 4, 0x07070707u);
                case 4: return l.fill(p, 0, n * 4, 0x12345678u);
                default: return l.copy(p, 0, 0, n * 4);
            }
        },
        {R1, R2, R3}, {},
        [&](Frame& f) {
            auto s = f.stream(g.slots[S].key, n * 4);
            for (uint32_t i = 0; i < n; ++i) reinterpret_cast<uint32_t*>(s.data())[i] = 0xA000 + i * 3;
        });
    ASSERT_EQ(out.size(), 3u);
    const auto r1 = words(out[0]), r2 = words(out[1]), r3 = words(out[2]);
    for (uint32_t i = 0; i < n; ++i) {
        ASSERT_EQ(r1[i], 0xA000 + i * 3) << i;
        ASSERT_EQ(r2[i], 0x07070707u) << i;
        ASSERT_EQ(r3[i], 0x12345678u) << i;
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// Draws and dispatches, direct and indirect, with indirect arguments the CPU wrote (a Stream slot) and the GPU wrote
// (a kernel's), against CPU values.
TEST(Work, DirectAndIndirectDrawsAndDispatches) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto write = k.compute(shaders::basics(), "csWrite"), args = k.compute(shaders::differential(), "csArgs");
    auto draw = k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint);
    ASSERT_TRUE(write && args && draw);
    constexpr uint32_t w = 16, n = w * w;
    Builder b;
    const uint32_t SA = b.stream(64), GA = b.scratch(n * 4);
    const uint32_t T1 = b.texture(kTexColorTarget | kTexCopySrc, Format::R32Uint, w, w),
                   T2 = b.texture(kTexColorTarget | kTexCopySrc, Format::R32Uint, w, w),
                   T3 = b.texture(kTexColorTarget | kTexCopySrc, Format::R32Uint, w, w);
    const uint32_t D1 = b.readback(n * 4), D2 = b.readback(n * 4), D3 = b.readback(n * 4);
    const uint32_t RT1 = b.readback(n * 4), RT2 = b.readback(n * 4), RT3 = b.readback(n * 4);
    const uint32_t pArgs = b.compute({{GA, W, kStageCompute}});
    const uint32_t pD1 = b.compute({{D1, W, kStageCompute}});
    const uint32_t pD2 = b.compute({{SA, R, kStageIndirect}, {D2, W, kStageCompute}});
    const uint32_t pD3 = b.compute({{GA, R, kStageIndirect}, {D3, W, kStageCompute}});
    const uint32_t pR1 = b.render({{T1, W, kStageColorTarget}});
    const uint32_t pR2 = b.render({{SA, R, kStageIndirect}, {T2, W, kStageColorTarget}});
    const uint32_t pR3 = b.render({{GA, R, kStageIndirect}, {T3, W, kStageColorTarget}});
    b.copy(T1, RT1);
    b.copy(T2, RT2);
    b.copy(T3, RT3);
    const PassGraph g = b.build();
    auto out = runGraph(
        *d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p > pR3) return l.copy(p, 0, 0, 0);
            if (p == pR1 || p == pR2 || p == pR3) {
                Attachment a;
                a.use = p == pR1 ? 0 : 1;
                PassEncoder* e = l.render(p, {&a, 1});
                if (!e) return false;
                DrawPush dp{0, 100u + p, 0};
                if (p == pR1) e->draw(draw.get(), &dp, sizeof dp, 3);
                else e->drawIndirect(draw.get(), &dp, sizeof dp, 0, 16);  // a draw's four words at 16 in both
                e->end();
                return true;
            }
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            if (p == pArgs) {
                DiffPush a;
                a.dst = e->address(0), a.n = n, a.width = w;  // groups (w * w + 63) / 64 at words 0-2, a draw at 4-7
                e->dispatch(args.get(), &a, sizeof a, n / 64);
            } else {
                WritePush wp;
                wp.dst = e->address(p == pD1 ? 0 : 1), wp.n = n, wp.salt = p;
                if (p == pD1) e->dispatch(write.get(), &wp, sizeof wp, n / 64);
                else e->dispatchIndirect(write.get(), &wp, sizeof wp, 0, 0);
            }
            e->end();
            return true;
        },
        {D1, D2, D3, RT1, RT2, RT3}, {},
        [&](Frame& f) {
            auto s = f.stream(g.slots[SA].key, 64);
            const uint32_t a[8] = {n / 64, 1, 1, 0, 3, 1, 0, 0};
            std::memcpy(s.data(), a, sizeof a);
        });
    ASSERT_EQ(out.size(), 6u);
    for (uint32_t c = 0; c < 3; ++c) {
        const auto v = words(out[c]);
        const uint32_t pass = c == 0 ? pD1 : c == 1 ? pD2 : pD3;
        for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(v[i], mix(i, 0, pass, i)) << "dispatch " << c << " word " << i;
    }
    for (uint32_t c = 0; c < 3; ++c) {
        const auto v = words(out[3 + c]);
        const uint32_t pass = c == 0 ? pR1 : c == 1 ? pR2 : pR3;
        for (uint32_t i = 0; i < n; ++i) ASSERT_EQ(v[i], 100u + pass) << "draw " << c << " texel " << i;
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A target written in parts (gpu.h, "What a Write means"): two draws scissored to the two halves of one target, the
// second declared ReadWrite and loading, are both right. Declared Write and discarding instead, the second pass may
// lose the first half: under the poison mode its bytes differ between the two patterns, on every class.
Captures halves(Device& d, bool secondLoads) {
    Kernels k(d);
    auto draw = k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint);
    constexpr uint32_t w = 32, h = 16;
    Builder b;
    const uint32_t T = b.texture(kTexColorTarget | kTexCopySrc, Format::R32Uint, w, h), RB = b.readback(w * h * 4);
    b.render({{T, W, kStageColorTarget}});
    b.render({{T, secondLoads ? RW : W, kStageColorTarget}});
    b.copy(T, RB);
    const PassGraph g = b.build();
    return runGraph(
        d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p == 2) return l.copy(p, 0, 0, 0);
            Attachment a;
            a.load = p == 1 && secondLoads;
            a.discard = p == 1 && !secondLoads;
            RenderArea area{p == 0 ? 0 : w / 2, 0, w / 2, h};
            PassEncoder* e = l.render(p, {&a, 1}, area);
            if (!e) return false;
            DrawPush dp{0, p + 1, 0};
            e->draw(draw.get(), &dp, sizeof dp, 3);
            e->end();
            return true;
        },
        {RB});
}

TEST(Targets, WrittenInPartsLoadsTheRest) {
    PLD_GPU_OPEN(d, testkit::options());
    auto out = halves(*d, true);
    ASSERT_EQ(out.size(), 1u);
    const auto v = words(out[0]);
    for (uint32_t y = 0; y < 16; ++y)
        for (uint32_t x = 0; x < 32; ++x) ASSERT_EQ(v[y * 32 + x], x < 16 ? 1u : 2u) << x << "," << y;
    EXPECT_TRUE(testkit::noErrors(*d));
    bool equal = false;
    ASSERT_TRUE(testkit::poisonRuns([](Device& dev) { return halves(dev, true); }, equal));
    EXPECT_TRUE(equal) << "the loading pair differs under two poison patterns";
}

TEST(Targets, AWriteThatDiscardsIsCaughtByThePoison) {
    bool equal = true;
    ASSERT_TRUE(testkit::poisonRuns([](Device& dev) { return halves(dev, false); }, equal));
    EXPECT_FALSE(equal) << "a second pass declared Write and discarding kept the first half under both patterns: the "
                           "poison mode did not catch the header's counter-example";
}

// The bump allocator (palladion/gpu/bump.slang; the plan's residue 31): requests of several sizes (1 to 5 words) on
// many threads, failing and succeeding, against a slot too small for all. Per round (a capacity of its own): the
// demand read back is exact and carries into its high word, the words handed out never pass the capacity, every
// request that got words holds exactly its own, contiguous, never a word another holds, and the words held run from 0.
// The form the rule replaced (a fetch-and-add taken back on failure) runs the same rounds, recorded and not asserted:
// where a take-back lands between two others' adds it hands two requests the same words, which the check reports, but
// whether that happens depends on scheduling. The check's control is Bump.TheCheckFailsEachSeededFault; the take-back
// form's is the scripted case.
struct BumpRound {
    uint64_t demand = 0, claimed = 0;
    uint32_t hi = 0;
    std::vector<uint32_t> pool;
    uint64_t gpuNs = 0;  // the submission's GPU interval (the dispatch, its fill and its copies); 0 without timestamps
};
BumpRound bumpRound(Device& d, Pipeline& bump, uint32_t threads, uint32_t capacity, bool takeBack) {
    constexpr uint32_t loStart = 0xFFFFF000u;  // so the demand carries
    Builder b;
    const uint32_t init = b.stream(16), counter = b.scratch(16), pool = b.scratch(capacity * 4), rc = b.readback(16),
                   rp = b.readback(capacity * 4);
    b.copy(init, counter);                                                 // 0
    b.fill(pool);                                                          // 1
    b.compute({{counter, RW, kStageCompute}, {pool, RW, kStageCompute}});  // 2
    b.copy(counter, rc);                                                   // 3
    b.copy(pool, rp);                                                      // 4
    const PassGraph g = b.build();
    Completion done;
    auto out = runGraph(
        d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p == 0 || p == 3) return l.copy(p, 0, 0, 16);
            if (p == 1) return l.fill(p, 0, capacity * 4, 0);
            if (p == 4) return l.copy(p, 0, 0, capacity * 4);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            BumpPush bp{e->address(0), e->address(1), threads, takeBack ? 1u : 0u};
            e->dispatch(&bump, &bp, sizeof bp, threads / 64);
            e->end();
            return true;
        },
        {rc, rp}, {.last = &done},
        [&](Frame& f) {
            const uint32_t c[4] = {loStart, 0, 0, capacity};
            std::memcpy(f.stream(g.slots[init].key, 16).data(), c, 16);
        });
    BumpRound r;
    if (out.size() != 2) return r;
    const auto c = words(out[0]);
    r.hi = c[1], r.demand = (uint64_t(c[1]) << 32 | c[0]) - loStart, r.claimed = c[2];
    r.pool = words(out[1]);
    r.gpuNs = done.gpuEndNs - done.gpuStartNs;
    return r;
}
// What is wrong with a round, or empty. `rule`: the round ran the rule's form (bumpTake), which must also have filled
// the pool to within one request of its capacity. Requests are 1 to 5 words, and one of size s is refused only when the
// cursor has passed capacity - s >= capacity - 5, so at a refusal the cursor is at least capacity - 4; the cursor
// never falls; and the demand far exceeds the capacity, so some request was refused (had none been, the words handed
// out would be the whole demand). So the final cursor is at least capacity - 4, and an allocator that refuses
// everything fails here.
// `mix` 0: thread i asked for (i % 5) + 1 words; 1: one word each (BumpCost.*). With a demand within the capacity the
// rule's form hands out exactly the demand.
uint32_t bumpWords(uint32_t thread, uint32_t mix) { return mix == 0 ? thread % 5 + 1 : 1; }
std::string bumpProblems(const BumpRound& r, uint32_t threads, uint32_t capacity, bool rule, uint32_t mix = 0) {
    uint64_t demand = 0;
    for (uint32_t i = 0; i < threads; ++i) demand += bumpWords(i, mix);
    const uint32_t largest = mix == 0 ? 5 : 1;
    if (r.demand != demand)
        return "the demand read back is " + std::to_string(r.demand) + ", not " + std::to_string(demand);
    if (r.claimed > capacity) return "the words handed out (" + std::to_string(r.claimed) + ") passed the capacity";
    if (rule && demand > capacity && r.claimed + largest - 1 < capacity)
        return "the words handed out (" + std::to_string(r.claimed) + ") stop short of the capacity (" +
               std::to_string(capacity) + ") by more than a request less one";
    if (rule && demand <= capacity && r.claimed != demand)
        return "the words handed out (" + std::to_string(r.claimed) + ") are not the whole demand (" +
               std::to_string(demand) + "), which fits";
    std::vector<uint32_t> count(threads + 1, 0), first(threads + 1, ~0u), last(threads + 1, 0);
    uint64_t held = 0;
    for (uint32_t i = 0; i < r.pool.size(); ++i) {
        const uint32_t t = r.pool[i];
        if (!t) continue;
        if (t > threads) return "word " + std::to_string(i) + " holds no thread's mark";
        ++count[t], ++held;
        first[t] = std::min(first[t], i), last[t] = std::max(last[t], i);
    }
    for (uint32_t t = 1; t <= threads; ++t)
        if (count[t] && (count[t] != bumpWords(t - 1, mix) || last[t] - first[t] + 1 != count[t]))
            return "thread " + std::to_string(t - 1) + " holds " + std::to_string(count[t]) +
                   " words, not its own contiguous " + std::to_string(bumpWords(t - 1, mix)) + ": another took some";
    if (held != r.claimed) return std::to_string(held) + " words held, the cursor says " + std::to_string(r.claimed);
    for (uint64_t i = 0; i < held; ++i)
        if (!r.pool[i]) return "word " + std::to_string(i) + " unheld below the held words' end";
    return {};
}

// Overlap among requests' ranges, as "[a, b) and [c, d)", or empty. `words[i]` is request i's size.
std::string overlap(const uint32_t* at, const uint32_t* words, uint32_t n) {
    for (uint32_t i = 0; i < n; ++i)
        for (uint32_t j = i + 1; j < n; ++j)
            if (at[i] != ~0u && at[j] != ~0u && at[i] < at[j] + words[j] && at[j] < at[i] + words[i])
                return "[" + std::to_string(at[i]) + ", " + std::to_string(at[i] + words[i]) + ") and [" +
                       std::to_string(at[j]) + ", " + std::to_string(at[j] + words[j]) + ")";
    return {};
}

// The interleaving that breaks the take-back form, scripted in one GPU thread (forms.slang, csBumpScript): it fails
// the check on every executor and every run; the rule's form, under the same order, hands out no word twice.
TEST(Bump, AScriptedInterleavingOverlapsTheTakeBackFormAndNotTheRule) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto script = k.compute(shaders::forms(), "csBumpScript");
    ASSERT_TRUE(script);
    Builder b;
    const uint32_t init = b.stream(32), counters = b.scratch(32), rb = b.readback(64);
    b.copy(init, counters);
    b.compute({{counters, RW, kStageCompute}, {rb, W, kStageCompute}});
    const PassGraph g = b.build();
    auto out = runGraph(
        *d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p == 0) return l.copy(p, 0, 0, 32);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            ScriptPush sp{e->address(0), e->address(0) + 16, e->address(1)};
            e->dispatch(script.get(), &sp, sizeof sp, 1);
            e->end();
            return true;
        },
        {rb}, {},
        [&](Frame& f) {
            const uint32_t c[8] = {0, 0, 2, 10, 0, 0, 2, 10};  // demand, claimed 2, capacity 10; twice
            std::memcpy(f.stream(g.slots[init].key, 32).data(), c, 32);
        });
    ASSERT_EQ(out.size(), 1u);
    const auto v = words(out[0]);
    const uint32_t sizes[4] = {10, 5, 3, 4};
    const std::string takeBack = overlap(v.data(), sizes, 4), rule = overlap(v.data() + 4, sizes, 4);
    EXPECT_EQ(takeBack, "[7, 10) and [5, 9)") << "the take-back form under the scripted order";
    EXPECT_EQ(rule, "") << "the rule's form handed out a word twice";
    EXPECT_EQ(v[4], ~0u);
    EXPECT_EQ(v[5], 2u);
    EXPECT_EQ(v[6], 7u);
    EXPECT_EQ(v[7], ~0u);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A sequential value check, not a control for a race (forms.slang, csBumpScriptArms): the scripted requests replayed
// one after another in one thread on each arm, so it cannot fail on a race, and the take-back form would pass it too.
// It pins each arm's exact positions and demand: the rule's form and wave aggregation refuse A and D and give B [2, 7)
// and C [7, 10); the floor form refuses all four, since A's add carries its counter past the capacity and the overshoot
// is never handed out (what it wastes, at most a request less one word, is A's 9).
TEST(Bump, EachArmsValuesInSequence) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto script = k.compute(shaders::forms(), "csBumpScriptArms");
    ASSERT_TRUE(script);
    Builder b;
    const uint32_t init = b.stream(48), counters = b.scratch(48), out = b.readback(48), rc = b.readback(48);
    b.copy(init, counters);                                                    // 0
    b.compute({{counters, RW, kStageCompute}, {out, W, kStageCompute}});       // 1
    b.copy(counters, rc);                                                      // 2
    const PassGraph g = b.build();
    auto got = runGraph(
        *d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p != 1) return l.copy(p, 0, 0, 48);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            const uint64_t push[2] = {e->address(0), e->address(1)};
            e->dispatch(script.get(), push, sizeof push, 1);
            e->end();
            return true;
        },
        {out, rc}, {},
        [&](Frame& f) {
            const uint32_t c[12] = {0, 0, 2, 10, 0, 0, 2, 10, 0, 0, 2, 10};
            std::memcpy(f.stream(g.slots[init].key, 48).data(), c, 48);
        });
    ASSERT_EQ(got.size(), 2u);
    const auto v = words(got[0]), c = words(got[1]);
    const uint32_t sizes[4] = {10, 5, 3, 4};
    const char* arm[3] = {"the rule's form", "the floor form", "wave aggregation"};
    for (uint32_t a = 0; a < 3; ++a) EXPECT_EQ(overlap(v.data() + 4 * a, sizes, 4), "") << arm[a];
    EXPECT_EQ(std::vector<uint32_t>(v.begin(), v.begin() + 4), (std::vector<uint32_t>{~0u, 2, 7, ~0u}));
    EXPECT_EQ(std::vector<uint32_t>(v.begin() + 4, v.begin() + 8), (std::vector<uint32_t>{~0u, ~0u, ~0u, ~0u}));
    EXPECT_EQ(std::vector<uint32_t>(v.begin() + 8, v.end()), (std::vector<uint32_t>{~0u, 2, 7, ~0u}));
    EXPECT_EQ(c[0], 22u) << "the rule's form: the demand";
    EXPECT_EQ(c[2], 10u) << "the rule's form: the cursor";
    EXPECT_EQ(c[6] - 2, 22u) << "the floor form: its counter is the demand (from 2)";
    EXPECT_EQ(c[8], 22u) << "wave aggregation: the demand";
    EXPECT_EQ(c[10], 10u) << "wave aggregation: the cursor";
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A control for the CAS arm (forms.slang, csBumpCasScript): a losing interleaving replayed in one thread, its read and
// its compare-and-swap apart. X's swap from a stale cursor is rejected, so no word goes twice; the same order with a
// plain store in place of the swap hands X words Y holds, which the overlap check reports. Wave aggregation and the
// single add need no such control: each range comes from one atomic's return, so disjointness is structural.
TEST(Bump, TheCasRejectsAStaleAttempt) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto script = k.compute(shaders::forms(), "csBumpCasScript");
    ASSERT_TRUE(script);
    Builder b;
    const uint32_t init = b.stream(32), counters = b.scratch(32), out = b.readback(32);
    b.copy(init, counters);
    b.compute({{counters, RW, kStageCompute}, {out, W, kStageCompute}});
    const PassGraph g = b.build();
    auto got = runGraph(
        *d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p == 0) return l.copy(p, 0, 0, 32);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            const uint64_t push[3] = {e->address(0), e->address(0) + 16, e->address(1)};
            e->dispatch(script.get(), push, sizeof push, 1);
            e->end();
            return true;
        },
        {out}, {},
        [&](Frame& f) {
            const uint32_t c[8] = {0, 0, 2, 10, 0, 0, 2, 10};
            std::memcpy(f.stream(g.slots[init].key, 32).data(), c, 32);
        });
    ASSERT_EQ(got.size(), 1u);
    const auto v = words(got[0]);
    EXPECT_EQ(v[0], 2u) << "X read the cursor at 2";
    EXPECT_EQ(v[1], 2u) << "Y claimed [2, 5)";
    EXPECT_EQ(v[2], 5u) << "X's swap from its stale 2 saw 5: rejected";
    EXPECT_EQ(v[3], 5u) << "X's retry claimed [5, 10)";
    EXPECT_EQ(v[4], 10u);
    const uint32_t sizes[2] = {3, 5};
    const uint32_t cas[2] = {v[1], v[3]}, blind[2] = {v[5], v[6]};
    EXPECT_EQ(overlap(cas, sizes, 2), "") << "the CAS form";
    EXPECT_EQ(overlap(blind, sizes, 2), "[2, 5) and [2, 7)") << "the blind form (the check's control)";
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The check the stress below relies on, given rounds made up on the CPU (no device): a right one passes, and each
// seeded fault fails it. The take-back form's rounds below are recorded and not asserted, since whether its race
// shows depends on scheduling; the control that shows that form wrong is the scripted case above.
TEST(Bump, TheCheckFailsEachSeededFault) {
    constexpr uint32_t threads = 64, capacity = 100;
    uint64_t demand = 0;
    for (uint32_t i = 0; i < threads; ++i) demand += i % 5 + 1;
    // Right: threads in order until the next does not fit (threads 0 to 33 fill all 100 words).
    BumpRound good;
    good.demand = demand, good.hi = 1, good.pool.assign(capacity, 0);
    uint32_t at = 0;
    for (uint32_t t = 0; t < threads && at + t % 5 + 1 <= capacity; ++t)
        for (uint32_t k = 0; k < t % 5 + 1; ++k) good.pool[at++] = t + 1;
    good.claimed = at;
    ASSERT_EQ(bumpProblems(good, threads, capacity, true), "");
    BumpRound refuseAll = good;
    refuseAll.claimed = 0, refuseAll.pool.assign(capacity, 0);
    EXPECT_NE(bumpProblems(refuseAll, threads, capacity, true), "") << "an allocator that refuses everything";
    EXPECT_EQ(bumpProblems(refuseAll, threads, capacity, false), "") << "the take-back form is not held to the fill";
    BumpRound shared = good;
    shared.pool[1] = shared.pool[0];  // thread 1's first word taken by thread 0
    EXPECT_NE(bumpProblems(shared, threads, capacity, true), "") << "a word handed out twice";
    BumpRound demandWrong = good;
    demandWrong.demand -= 1;
    EXPECT_NE(bumpProblems(demandWrong, threads, capacity, true), "") << "a demand short by one";
    BumpRound over = good;
    over.claimed = capacity + 1;
    EXPECT_NE(bumpProblems(over, threads, capacity, true), "") << "a cursor past the capacity";
}

TEST(Bump, ExactDemandDisjointRangesWithCarry) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto bump = k.compute(shaders::forms(), "csBump");
    ASSERT_TRUE(bump);
    constexpr uint32_t threads = 1u << 16, rounds = 8;
    uint32_t takeBackWrong = 0;
    uint64_t ruleNs = 0, takeBackNs = 0;
    std::string example;
    for (uint32_t round = 0; round < rounds; ++round) {
        const uint32_t capacity = 20000 + round * 9001;  // well below the demand (about 196,600 words)
        const BumpRound r = bumpRound(*d, *bump, threads, capacity, false);
        ASSERT_EQ(bumpProblems(r, threads, capacity, true), "") << "round " << round;
        EXPECT_EQ(r.hi, 1u) << "the demand did not carry into its high word";
        const BumpRound t = bumpRound(*d, *bump, threads, capacity, true);
        ruleNs += r.gpuNs, takeBackNs += t.gpuNs;
        const std::string tb = bumpProblems(t, threads, capacity, false);
        if (!tb.empty()) ++takeBackWrong, example = tb;
    }
    std::printf("[gpu-battery] %s: the take-back form failed the bump check in %u of %u rounds%s%s\n",
                testkit::executor().c_str(), takeBackWrong, rounds, example.empty() ? "" : "; e.g. ", example.c_str());
    RecordProperty("take_back_wrong_rounds", int(takeBackWrong));
    // The rule's cost (the plan's owner's rule): each submission's GPU interval, the same fill and copies in both.
    std::printf("[gpu-battery] %s: %s; %u rounds of %u requests: the rule's form %.3f ms, the take-back form %.3f ms\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str(), rounds, threads, ruleNs / 1e6,
                takeBackNs / 1e6);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- The bump helper's cost (the owner's rule; C12's writer's open item) -----------------------------------------------

struct CostPush {
    uint64_t counter = 0, pool = 0;
    uint32_t n = 0, form = 0, mix = 0, loops = 0;
};
const char* const kCostForm[] = {"the rule's form (bumpTake)", "the take-back form (reference)", "wave aggregation",
                                 "the floor form"};

// One round of csBumpCost: the dispatch alone timed by a Timestamp pair, then the counter and the pool read back.
// The floor form's counter is the demand; its words held are counted from the pool.
BumpRound costRound(Device& d, Pipeline& p, uint32_t threads, uint32_t capacity, uint32_t form, uint32_t mix,
                    uint32_t loops = 0) {
    Builder b;
    const uint32_t init = b.stream(16), counter = b.scratch(16), pool = b.scratch(uint64_t(capacity) * 4),
                   rc = b.readback(16), rp = b.readback(uint64_t(capacity) * 4);
    b.copy(init, counter);                                                 // 0
    b.fill(pool);                                                          // 1
    b.timestamp();                                                         // 2
    b.compute({{counter, RW, kStageCompute}, {pool, RW, kStageCompute}});  // 3
    b.timestamp();                                                         // 4
    b.copy(counter, rc);                                                   // 5
    b.copy(pool, rp);                                                      // 6
    const PassGraph g = b.build();
    std::vector<uint64_t> stamps;
    RunOptions o;
    o.stamps = &stamps;
    auto out = runGraph(
        d, g,
        [&](List& l, uint32_t q, Frame&) {
            if (q == 0 || q == 5) return l.copy(q, 0, 0, 16);
            if (q == 1) return l.fill(q, 0, uint64_t(capacity) * 4, 0);
            if (q == 6) return l.copy(q, 0, 0, uint64_t(capacity) * 4);
            if (q == 2 || q == 4) return l.timestamp(q);
            PassEncoder* e = l.compute(q);
            if (!e) return false;
            CostPush cp{e->address(0), e->address(1), threads, form, mix, loops};
            e->dispatch(&p, &cp, sizeof cp, threads / 64);
            e->end();
            return true;
        },
        {rc, rp}, o,
        [&](Frame& f) {
            const uint32_t c[4] = {0, 0, 0, capacity};
            std::memcpy(f.stream(g.slots[init].key, 16).data(), c, 16);
        });
    BumpRound r;
    if (out.size() != 2) return r;
    const auto c = words(out[0]);
    r.pool = words(out[1]);
    r.hi = c[1];
    if (form == 3) {
        r.demand = c[2];  // the counter is the demand
        for (uint32_t w : r.pool) r.claimed += w != 0;
    } else {
        r.demand = uint64_t(c[1]) << 32 | c[0], r.claimed = c[2];
    }
    r.gpuNs = stamps.size() == 2 && stamps[0] && stamps[1] && stamps[1] != kTimestampNotYet ? stamps[1] - stamps[0] : 0;
    return r;
}

// The three forms' cost without validation (the script's cost run: PALLADION_GPU_COST=1, PALLADION_GPU_NO_VALIDATION=1),
// indicative and untimed (not under tools/measure; the GPU possibly shared). Cells: the battery's mix (1 to 5 words a
// request) and one 1-word request per thread, each with a capacity that holds the whole demand and one that holds an
// eighth of it; and the loop cell, 16 requests of mixed sizes per thread on 2^16 threads against an eighth. In each
// cell the take-back reference runs beside the arms and the rounds it fails the check are printed. Two kinds of cell
// have no power by construction and say so: a capacity that holds the whole demand never takes back, and one-word
// requests cannot overlap under the take-back form (its first refusal finds the pool full, and held words never return).
// Each arm is checked every round; the figures are the median GPU time of the dispatch.
TEST(BumpCost, ThreeFormsWithoutValidation) {
    const char* v = std::getenv("PALLADION_GPU_COST");
    if (!v || std::string(v) != "1") GTEST_SKIP() << "the cost run: PALLADION_GPU_COST=1 (run_battery.sh)";
    DeviceOptions o = testkit::options();
    ASSERT_FALSE(o.validation) << "the cost run is made without validation";
    PLD_GPU_OPEN(d, o);
    // Without validation as the device reports it, not as asked (design section 17): else the row is refused.
    ASSERT_TRUE(testkit::unvalidated(*d));
    testkit::writeManifest(*d);  // the no-validation row's own manifest
    if (!d->facts().timestamps) GTEST_SKIP() << testkit::executor() << ": no timestamps (the manifest's exclusions)";
    Kernels k(*d);
    auto p = k.compute(shaders::forms(), "csBumpCost");
    ASSERT_TRUE(p);
    constexpr uint32_t rounds = 5;
    struct Cell {
        uint32_t threads, mix, loops;
        bool fits;
        const char* what;
        const char* noPowerBecause;  // set where the take-back reference cannot fail by construction
    };
    const Cell cells[] = {
        {1u << 20, 0, 0, true, "2^20 requests of 1 to 5 words, capacity the whole demand",
         "a capacity that holds the whole demand never takes back"},
        {1u << 20, 0, 0, false, "2^20 requests of 1 to 5 words, capacity an eighth", nullptr},
        {1u << 20, 1, 0, true, "2^20 requests of 1 word, capacity the whole demand",
         "a capacity that holds the whole demand never takes back"},
        {1u << 20, 1, 0, false, "2^20 requests of 1 word, capacity an eighth",
         "one-word requests cannot overlap under the take-back form"},
        {1u << 16, 2, 16, false, "2^16 threads of 16 requests of 1 to 5 words in a loop, capacity an eighth", nullptr},
    };
    for (const Cell& cell : cells) {
        // The check sees each request as a thread of its own in the loop cell (its words carry request ids).
        const uint32_t requests = cell.mix == 2 ? cell.threads * cell.loops : cell.threads;
        const uint32_t checkMix = cell.mix == 2 ? 0 : cell.mix;
        uint64_t demand = 0;
        for (uint32_t i = 0; i < requests; ++i) demand += bumpWords(i, checkMix);
        const uint32_t capacity = uint32_t(cell.fits ? demand : demand / 8);
        uint32_t takeBackFailed = 0;
        std::string example;
        for (uint32_t form = 0; form < 4; ++form) {
            std::vector<uint64_t> ns;
            for (uint32_t round = 0; round < rounds; ++round) {
                const BumpRound r = costRound(*d, *p, cell.threads, capacity, form, cell.mix, cell.loops);
                const std::string problem = bumpProblems(r, requests, capacity, form != 1, checkMix);
                if (form == 1) {
                    if (!problem.empty()) ++takeBackFailed, example = problem;
                } else {
                    ASSERT_EQ(problem, "") << kCostForm[form] << ", " << cell.what << ", round " << round;
                }
                ASSERT_GT(r.gpuNs, 0u) << "no timestamp pair";
                ns.push_back(r.gpuNs);
            }
            std::sort(ns.begin(), ns.end());
            std::printf("[gpu-battery] %s: %s; bump cost, %s: %s %.3f ms (median of %u; %.3f to %.3f)\n",
                        testkit::executor().c_str(), testkit::validationTag(*d).c_str(), cell.what, kCostForm[form],
                        ns[rounds / 2] / 1e6, rounds, ns.front() / 1e6, ns.back() / 1e6);
        }
        if (takeBackFailed)
            std::printf("[gpu-battery] %s: %s; bump cost, %s: the take-back reference failed the check in %u of %u "
                        "rounds (e.g. %s)\n",
                        testkit::executor().c_str(), testkit::validationTag(*d).c_str(), cell.what, takeBackFailed,
                        rounds, example.c_str());
        else
            std::printf("[gpu-battery] %s: %s; bump cost, %s: the take-back reference never failed the check: no power%s%s\n",
                        testkit::executor().c_str(), testkit::validationTag(*d).c_str(), cell.what,
                        cell.noPowerBecause ? ", by construction: " : "", cell.noPowerBecause ? cell.noPowerBecause : "");
        RecordProperty(std::string("take_back_failed: ") + cell.what, int(takeBackFailed));
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
