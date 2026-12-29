// The core battery's single-purpose cases (the plan's M2): facts and the manifest; memory of every kind against CPU
// values; resident memory, the table and every pointer form; location(); copies and fills; draws and dispatches,
// direct and indirect; a target written in parts and its counter-example; the bump allocator.
#include "../../src/core.h"  // detail::continueRenderPass
#include "battery.h"
#include "palladion/gpu/fills.h"

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <utility>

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
            auto s = f.stream(g.slots[S].key, kN * 4).bytes;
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

// A module's constants: as the module has them, and as a pipeline fixes them, of every type.
TEST(Pipelines, AModulesConstantsAreWhatThePipelineSays) {
    PLD_GPU_OPEN(d, testkit::options());
    const Constants given[] = {{}, {{"kDoubles", 1}}, {{"kAdds", 7}, {"kScales", std::bit_cast<uint32_t>(3.f)}, {"kTakes", uint32_t(-4)}}};
    const uint32_t times[] = {1, 2, 1}, adds[] = {5 + 1 + 1, 5 + 1 + 1, 7 + 3 + 4};
    for (int k = 0; k < 3; ++k) {
        auto pipe = d->computePipeline({.module = shaders::basics(), .entry = "csConstants", .label = "constants", .constants = given[k]});
        ASSERT_TRUE(pipe);
        Builder b;
        const uint32_t out = b.readback(kN * 4);
        b.compute({{out, W, kStageCompute}});
        const PassGraph g = b.build();
        const auto got = runGraph(*d, g, [&](List& l, uint32_t p, Frame&) {
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush w;
            w.n = kN, w.dst = e->address(0);
            e->dispatch(pipe.get(), &w, sizeof w, kN / 64);
            e->end();
            return true;
        }, {out}, {}, [](Frame&) {});
        ASSERT_EQ(got.size(), 1u);
        const auto r = words(got[0]);
        ASSERT_EQ(r.size(), kN);
        for (uint32_t i = 0; i < kN; ++i) ASSERT_EQ(r[i], times[k] * i + adds[k]) << "form " << k << ", word " << i;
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
    auto s = f->stream(g.slots[nodesSlot].key, n * sizeof(Node)).bytes;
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

// A staged texture's levels and every sampler there is: each level its own colour, read by a pixel that covers one, two or
// four texels; past the edge by each wrap; enlarged, between two texels or not; an sRGB one as linear light.
TEST(Samplers, LevelsWrapsAndLight) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto sampled = k.compute(shaders::forms(), "csSampled");
    ASSERT_TRUE(sampled);
    // 4 x 2 texels, then 2 x 1, then 1 x 1. Red the column, green the row, blue the level.
    TextureDesc td;
    td.format = Format::RGBA8Unorm, td.width = 4, td.height = 2, td.levels = 3, td.usage = kTexSampled | kTexCopyDst;
    const auto texture = [&](Format f) {
        td.format = f;
        auto t = d->allocateTexture(d->residentBudget(), td, "levels");
        auto st = d->stage(t);
        EXPECT_EQ(st->bytes().size(), (8u + 2u + 1u) * 4u);
        auto* w = reinterpret_cast<uint8_t*>(st->bytes().data());
        for (uint32_t l = 0; l < 3; ++l)
            for (uint32_t y = 0; y < std::max(1u, 2u >> l); ++y)
                for (uint32_t x = 0; x < (4u >> l); ++x)
                    for (uint32_t c : {x * 60, y * 200, l * 100, 255u}) *w++ = uint8_t(c);
        EXPECT_TRUE(st->commit());
        EXPECT_NE(t->handle(), 0u);
        return t;
    };
    auto plain = texture(Format::RGBA8Unorm), light = texture(Format::RGBA8UnormSrgb);
    struct Read {
        float at[2], across[2], down[2], pad[2], got[4];
        uint64_t texture, sampler;
    };
    static_assert(sizeof(Read) == 64);
    std::vector<Read> reads;
    std::vector<std::array<float, 4>> want;  // in 1 / 255; a negative one is not looked at
    const auto read = [&](ResidentRange& t, SamplerDesc s, float x, float y, float texels, std::array<float, 4> w) {
        reads.push_back({{x / 4, y / 2}, {texels / 4, 0}, {0, texels / 2}, {}, {}, t.handle(), d->samplerHandle(s)});
        want.push_back(w);
    };
    const auto wrapped = [](Wrap w, int i, int n) {
        const int m = ((i % n) + n) % n;
        return w == Wrap::Clamp ? std::clamp(i, 0, n - 1) : w == Wrap::Repeat ? m : (((i % (2 * n)) + 2 * n) % (2 * n)) < n ? m : n - 1 - m;
    };
    for (uint32_t s = 0; s < kSamplers; ++s)
        for (int x = -5; x < 10; x += 2)
            for (int y = -3; y < 5; ++y) {
                const SamplerDesc sd = samplerAt(s);
                read(*plain, sd, x + 0.5f, y + 0.5f, 1, {wrapped(sd.u, x, 4) * 60.f, wrapped(sd.v, y, 2) * 200.f, 0, 255});
            }
    const SamplerDesc smooth{}, squares{.squares = true};
    read(*plain, smooth, 2, 0.5f, 0.25f, {90, 0, 0, 255});     // half way between two texels
    read(*plain, squares, 1.9f, 0.5f, 0.25f, {60, 0, 0, 255});
    read(*plain, smooth, 1, 1, 2, {0, 0, 100, 255});           // two texels a pixel: the second level's
    read(*plain, smooth, 2, 1, 4, {0, 0, 200, 255});
    const auto linear = [](float c) { c /= 255; return 255 * (c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f)); };
    read(*light, smooth, 2, 0.5f, 0.25f, {(linear(60) + linear(120)) / 2, 0, 0, 255});
    const uint32_t n = uint32_t(reads.size());
    Builder b;
    const uint32_t in = b.stream(n * sizeof(Read)), out = b.readback(n * 16);
    b.compute({{in, R, kStageCompute}, {out, W, kStageCompute}});
    const PassGraph g = b.build();
    std::shared_ptr<Frame> f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    std::memcpy(f->stream(g.slots[in].key, n * sizeof(Read)).bytes.data(), reads.data(), n * sizeof(Read));
    auto r = d->record(f, g);
    auto captured = Captured::on(r, {out});
    for (const auto& t : {plain, light}) ASSERT_EQ(r->pin(t).handle, t->handle());
    List* l = r->list(0);
    PassEncoder* e = l->compute(0);
    ASSERT_TRUE(e);
    const struct { uint64_t reads, to; uint32_t n, pad; } push{e->address(0), e->address(1), n, 0};
    e->dispatch(sampled.get(), &push, sizeof push, n);
    e->end();
    ASSERT_TRUE(l->end());
    const SegmentRef ref{r, 0};
    d->wait(d->submit({&ref, 1}));
    const auto bytes = captured->get()[0];
    const auto* got = reinterpret_cast<const float*>(bytes.data());
    for (uint32_t i = 0; i < n; ++i)
        for (uint32_t c = 0; c < 4; ++c)
            ASSERT_NEAR(got[4 * i + c] * 255, want[i][c], 1.5f) << "read " << i << " of " << n << ", channel " << c;
    f->release();
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A pointer into scratch and one into resident memory, moved by an index of 32 bits that is wrong, either way: what is read
// there is 0, what is written there is gone, and the device and what stands beside go on. A device that doesn't say so is not
// asked: an NVIDIA GPU without it stands still for seconds, for every process on it, and the device is lost.
TEST(Memory, AStrayPointerFindsNothing) {
    PLD_GPU_OPEN(d, testkit::options());
    const uint64_t reach = d->facts().strayReach;
    if (!reach) GTEST_SKIP() << "strayReach is 0";
    ASSERT_GE(reach, uint64_t(1) << 35) << "an index of 32 bits of elements of 16 bytes";
    Kernels k(*d);
    auto scaleAdd = k.compute(shaders::basics(), "csScaleAdd"), write = k.compute(shaders::basics(), "csWrite");
    ASSERT_TRUE(scaleAdd && write);
    constexpr uint32_t n = 1024;
    auto kept = d->allocate(d->residentBudget(), n * 4, "beside");
    ASSERT_EQ(kept->state(), RangeState::Allocated);
    {
        auto st = d->stage(kept);
        for (uint32_t i = 0; i < n; ++i) reinterpret_cast<uint32_t*>(st->bytes().data())[i] = i * 5 + 1;
        ASSERT_TRUE(st->commit());
    }
    const std::array<uint64_t, 4> strays{uint64_t(1) << 33, uint64_t(0) - (uint64_t(1) << 33), reach - n * 4, uint64_t(0) - reach};
    Builder b;
    const uint32_t A = b.scratch(n * 4), out = b.readback(n * 4 * 4 * 2), beside = b.readback(n * 4 * 2);
    b.compute({{A, W, kStageCompute}});
    const uint32_t away = b.compute({{A, RW, kStageCompute}});
    const uint32_t back = b.compute({{A, R, kStageCompute}, {out, W, kStageCompute}, {beside, W, kStageCompute}});
    const PassGraph g = b.build();
    std::shared_ptr<Frame> f = testkit::admit(*d, g);
    ASSERT_TRUE(f);
    auto r = d->record(f, g);
    auto captured = Captured::on(r, {out, beside});
    const Pin pin = r->pin(kept);
    ASSERT_TRUE(pin.ok());
    List* l = r->list(0);
    const auto run = [&](PassEncoder* e, Pipeline* p, uint64_t dst, uint64_t src, uint32_t scale, uint32_t salt) {
        WritePush w;
        w.dst = dst, w.src = src, w.n = n, w.scale = scale, w.salt = salt;
        e->dispatch(p, &w, sizeof w, n / 64);
    };
    PassEncoder* e = l->compute(0);
    ASSERT_TRUE(e);
    run(e, write.get(), e->address(0), 0, 0, 9);
    e->end();
    e = l->compute(away);
    ASSERT_TRUE(e);
    for (uint64_t stray : strays)
        for (uint64_t base : {e->address(0), pin.address}) run(e, write.get(), base + stray, 0, 0, 77);
    e->end();
    e = l->compute(back);
    ASSERT_TRUE(e);
    for (uint32_t i = 0; i < 4; ++i)
        for (uint32_t j = 0; j < 2; ++j)
            run(e, scaleAdd.get(), e->address(1) + uint64_t(2 * i + j) * n * 4, (j ? pin.address : e->address(0)) + strays[i], 3, 100 + 2 * i + j);
    run(e, scaleAdd.get(), e->address(2), e->address(0), 1, 0), run(e, scaleAdd.get(), e->address(2) + n * 4, pin.address, 1, 0);
    e->end();
    ASSERT_TRUE(l->end());
    const SegmentRef ref{r, 0};
    d->wait(d->submit({&ref, 1}));
    const auto got = words(captured->get()[0]), stands = words(captured->get()[1]);
    ASSERT_EQ(got.size(), 8 * n);
    ASSERT_EQ(stands.size(), 2 * n);
    for (uint32_t i = 0; i < 8 * n; ++i) ASSERT_EQ(got[i], 100 + i / n) << "read " << i / n << ", word " << i % n;
    for (uint32_t i = 0; i < n; ++i) {
        ASSERT_EQ(stands[i], mix(i, 0, 9, i)) << "scratch, word " << i;
        ASSERT_EQ(stands[n + i], i * 5 + 1) << "resident memory, word " << i;
    }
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
            auto s = f.stream(g.slots[S].key, n * 4).bytes;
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

// A frame's textures, all alive at once and moved clear of a small border (DeviceLimits::textureBorder), hold what was
// copied into each: the same bytes as where there is no border. On Vulkan their chunk is then several memories, each as
// large as the border, and it refuses a texture that would end past its memory: so one that lay across the border, in a
// frame's own memory or the queue's, ends the case. No two of the three large ones fit in one memory, so the border costs
// room in whatever order they are placed, and the case is of textures that had to be moved.
TEST(Copies, TexturesClearOfABorder) {
    constexpr uint32_t w = 512;
    const std::vector<uint32_t> rows{700, 60, 650, 100, 600, 7};  // 2 KiB each
    Builder b;
    std::vector<uint32_t> stream, tex, back;
    for (uint32_t h : rows) {
        stream.push_back(b.stream(w * h * 4)), back.push_back(b.readback(w * h * 4));
        tex.push_back(b.texture(kTexCopySrc | kTexCopyDst | kTexSampled, Format::R32Uint, w, h));
    }
    for (size_t i = 0; i < rows.size(); ++i) b.copy(stream[i], tex[i]);
    for (size_t i = 0; i < rows.size(); ++i) b.copy(tex[i], back[i]);
    const PassGraph g = b.build();
    std::vector<Captures> got;
    uint64_t need[2] = {};
    const auto draw = [&](uint64_t border, bool queue) {
        SCOPED_TRACE((queue ? "the queue's memory, border " : "the frame's memory, border ") + std::to_string(border));
        DeviceOptions o = testkit::options();
        o.textureBorder = border, o.queueMemory = queue;
        PLD_GPU_OPEN(d, o);
        ASSERT_EQ(d->facts().limits.textureBorder, border);
        const Reservation r = d->need(g);
        need[border != 0] = r.textures + r.queueTextures;
        got.push_back(runGraph(
            *d, g, [&](List& l, uint32_t p, Frame&) { return l.copy(p, 0, 0, 0); }, back, {},
            [&](Frame& f) {
                for (size_t i = 0; i < rows.size(); ++i) {
                    auto s = f.stream(g.slots[stream[i]].key, w * rows[i] * 4).bytes;
                    ASSERT_EQ(s.size(), w * rows[i] * 4u);
                    for (uint32_t k = 0; k < w * rows[i]; ++k) reinterpret_cast<uint32_t*>(s.data())[k] = mix(k, uint32_t(i), 3, k);
                }
            }));
        EXPECT_TRUE(testkit::noErrors(*d));
        ASSERT_EQ(got.back().size(), rows.size());
        for (size_t i = 0; i < rows.size(); ++i) {
            const auto r = words(got.back()[i]);
            ASSERT_EQ(r.size(), w * rows[i]);
            for (uint32_t k = 0; k < r.size(); ++k)
                ASSERT_EQ(r[k], mix(k, uint32_t(i), 3, k)) << "border " << border << ", texture " << i << ", word " << k;
        }
    };
    for (bool queue : {true, false})
        for (uint64_t border : {uint64_t(0), uint64_t(2) << 20}) draw(border, queue);
    EXPECT_GT(need[1], need[0]) << "no texture met the border: the case shows nothing";
    for (const Captures& c : got) EXPECT_EQ(testkit::difference(got[0], c), "");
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
            auto s = f.stream(g.slots[SA].key, 64).bytes;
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

// Two targets and some byte slots, each written whole, or the one that `faulty` names in part: of a target the second pass throws the
// first half away, and of words the kernel leaves the last eighth, or the last word of a slot that ends in its middle. What the
// kernel that reads them does with the words, and which are a product's:
struct Partly {
    std::string name;
    bool product = false, odd = false, held = false;  // `odd`: it ends in the middle of its last word; `held`: read as a share, 0 to 1
};
const std::vector<Partly>& partlyWords() {
    static const std::vector<Partly> all{{"a.words"}, {"b.words"}, {"c.product", true}, {"d.odd", false, true}, {"e.oddProduct", true, true}, {"f.held", false, false, true}};
    return all;
}
std::string partly(Device& d, const std::string& faulty) {
    Kernels k(d);
    auto draw = k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint);
    auto write = k.compute(shaders::basics(), "csWrite"), show = k.compute(shaders::basics(), "csShow");
    constexpr uint32_t w = 32, h = 16, n = w * h;
    Builder b;
    RunOptions o;
    std::vector<uint32_t> backs;
    std::vector<RecordFn> passes;
    std::vector<std::pair<uint32_t, std::shared_ptr<Product>>> products;
    const auto named = [&](uint32_t s, const std::string& name) { o.labels.slots.resize(s + 1), o.labels.slots[s] = name; };
    for (const std::string name : {"a.target", "b.target"}) {
        const bool whole = name != faulty;
        const uint32_t T = b.texture(kTexColorTarget | kTexCopySrc, Format::R32Uint, w, h);
        named(T, name);
        b.render({{T, W, kStageColorTarget}}), b.render({{T, whole ? RW : W, kStageColorTarget}});
        for (const uint32_t half : {0u, 1u})
            passes.push_back([&draw, whole, half](List& l, uint32_t p, Frame&) {
                Attachment a;
                a.load = half && whole, a.discard = half && !whole;
                PassEncoder* e = l.render(p, {&a, 1}, RenderArea{half * w / 2, 0, w / 2, h});
                if (!e) return false;
                const DrawPush push{0, p + 1, 0};
                e->draw(draw.get(), &push, sizeof push, 3);
                e->end();
                return true;
            });
        backs.push_back(b.readback(n * 4)), b.copy(T, backs.back());
        passes.push_back([](List& l, uint32_t p, Frame&) { return l.copy(p, 0, 0, 0); });
    }
    for (const Partly& s : partlyWords()) {
        const bool whole = s.name != faulty;
        const uint32_t bytes = n * 4 - (s.odd ? 2 : 0), S = s.product ? b.product(true, bytes) : b.scratch(bytes);
        named(S, s.name);
        if (s.product) products.push_back({S, d.product(d.derivedBudget(), {{SlotKind::Bytes, bytes, {}, "words"}}, s.name)});
        b.compute({{S, W, kStageCompute}});
        passes.push_back([&write, whole, odd = s.odd](List& l, uint32_t p, Frame&) {
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush push;
            push.dst = e->address(0), push.n = whole ? n : odd ? n - 1 : n / 8 * 7, push.salt = p;
            e->dispatch(write.get(), &push, sizeof push, n / 64);
            e->end();
            return true;
        });
        backs.push_back(b.readback(n * 4)), b.compute({{S, R, kStageCompute}, {backs.back(), W, kStageCompute}});
        passes.push_back([&show, s](List& l, uint32_t p, Frame&) {
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            WritePush push;
            push.src = e->address(0), push.dst = e->address(1), push.n = n, push.scale = s.odd ? 0xffffu : ~0u, push.salt = s.held;
            e->dispatch(show.get(), &push, sizeof push, n / 64);
            e->end();
            return true;
        });
    }
    const PassGraph g = b.build();
    o.bindings.slots.resize(g.slots.size());
    for (const auto& [slot, product] : products) o.bindings.slots[slot].product = product;
    const Captures all = runGraph(d, g, [&](List& l, uint32_t p, Frame& f) { return passes[p](l, p, f); }, backs, o);
    if (all.empty()) throw std::runtime_error("nothing was drawn");
    std::string out;
    for (const auto& c : all) out.append(c.begin(), c.end());
    return out;
}

TEST(Fills, NameTheSlotThatShowsWhatNobodyWrote) {
    const Fills fills;
    PLD_GPU_OPEN(d, fills.on(testkit::options()));
    if (d->facts().backend != Backend::Vulkan) GTEST_SKIP() << "filled on Vulkan alone";
    PLD_GPU_COMPARES_KERNEL_BYTES(*d);
    EXPECT_FALSE(d->options().shareMemory);
    const FillsJudged whole = fills.judge([&] { return partly(*d, ""); });
    EXPECT_TRUE(whole.equal) << whole.text();
    EXPECT_EQ(whole.text(), "");
    std::vector<std::string> names{"a.target", "b.target"};
    for (const Partly& s : partlyWords()) names.push_back(s.name);
    EXPECT_EQ(whole.slots, names.size());
    for (const std::string& name : names) {
        const FillsJudged j = fills.judge([&] { return partly(*d, name); });
        EXPECT_FALSE(j.equal) << name;
        EXPECT_EQ(j.slot, name) << j.text();
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// What differs by itself is blamed on no slot: each draw another, or every second.
TEST(Fills, BlameNoSlotForWhatChangesByItself) {
    const Fills fills;
    PLD_GPU_OPEN(d, fills.on(testkit::options()));
    if (d->facts().backend != Backend::Vulkan) GTEST_SKIP() << "filled on Vulkan alone";
    PLD_GPU_COMPARES_KERNEL_BYTES(*d);
    for (const int turns : {1000, 2, 3}) {
        int n = 0;
        const FillsJudged j = fills.judge([&] { return partly(*d, "") + std::to_string(n++ % turns); });
        EXPECT_FALSE(j.equal) << turns;
        EXPECT_FALSE(j.steady) << turns;
        EXPECT_EQ(j.slot, "") << turns;
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The environment with other values, until it goes.
struct Environment {
    explicit Environment(std::vector<std::pair<const char*, std::string>> with) {
        for (const auto& [name, value] : with) {
            const char* const had = std::getenv(name);
            was.emplace_back(name, had ? std::optional<std::string>(had) : std::nullopt);
            ::setenv(name, value.c_str(), 1);
        }
    }
    ~Environment() {
        for (const auto& [name, value] : was) value ? ::setenv(name, value->c_str(), 1) : ::unsetenv(name);
    }
    std::vector<std::pair<const char*, std::optional<std::string>>> was;
};

// From outside the process: a file names the slots that take the second pattern, and one beside it says which were filled.
TEST(Fills, AreAskedForByTheEnvironmentToo) {
    PLD_GPU_OPEN(plain, testkit::options());
    if (plain->facts().backend != Backend::Vulkan) GTEST_SKIP() << "filled on Vulkan alone";
    PLD_GPU_COMPARES_KERNEL_BYTES(*plain);
    const std::string file = (std::filesystem::temp_directory_path() / ("pld-fill-slots-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()))).string();
    const std::string filled = file + ".filled", slot = partlyWords().front().name;
    std::string why;
    const auto open = [&](const std::string& says) {
        if (!says.empty()) std::ofstream(file) << says;
        const Environment with({{"PALLADION_GPU_FILL_LIVES", "0x7f7f7f7f"}, {"PALLADION_GPU_FILL_SLOTS", file}});
        why.clear();
        return testkit::open(testkit::options(), &why);
    };
    std::size_t many = 0;
    // The bytes of slots that nobody wrote whole, with the second pattern in the one named.
    const auto drawn = [&](const std::string& named) {
        auto d = open("0x3f800000\n" + named);
        const testkit::Drained a(d);
        std::string out;
        if (!d) return ADD_FAILURE() << why, out;
        EXPECT_FALSE(d->options().shareMemory);
        out = partly(*d, slot);
        EXPECT_TRUE(testkit::noErrors(*d));
        std::set<std::string> names;
        std::ifstream from(filled);
        for (std::string line; std::getline(from, line);) names.insert(line);
        many = names.size();
        std::filesystem::remove(filled);
        return out;
    };
    const std::string none = drawn("");
    EXPECT_EQ(many, partlyWords().size() + 2);  // the two targets
    EXPECT_NE(drawn(slot + "\n"), none);
    EXPECT_EQ(drawn("b.target\nno such slot\n"), none);  // whole, so nothing of it shows
    EXPECT_EQ(open(slot + "\n"), nullptr) << "it says no pattern";
    EXPECT_NE(why.find(file), std::string::npos) << why;
    std::filesystem::remove(file);
    EXPECT_EQ(open(""), nullptr) << "there is no file";
    EXPECT_NE(why.find(file), std::string::npos) << why;
}

// The environment, which every device reads, turns no sharing on where the slots are judged.
TEST(Fills, ShareNoMemoryWhateverTheEnvironmentSays) {
    const char* const was = std::getenv("PALLADION_GPU_SHARE_MEMORY");
    const std::string before = was ? was : "";
    ::setenv("PALLADION_GPU_SHARE_MEMORY", "1", 1);
    std::string why;
    auto judged = testkit::open(Fills().on(testkit::options()), &why), plain = testkit::open(testkit::options(), &why);
    const testkit::Drained a(judged), b(plain);
    if (was) ::setenv("PALLADION_GPU_SHARE_MEMORY", before.c_str(), 1);
    else ::unsetenv("PALLADION_GPU_SHARE_MEMORY");
    if (!judged || !plain) {
        if (testkit::required()) FAIL() << "no device: " << why;
        GTEST_SKIP() << "no device: " << why;
    }
    PLD_GPU_COMPARES_KERNEL_BYTES(*plain);  // a trace device reads no environment
    EXPECT_FALSE(judged->options().shareMemory);
    EXPECT_TRUE(plain->options().shareMemory || testkit::guards(*plain));
}

// A render pass that the next list continues: what its first half uses first is filled before it begins, and what its second uses
// last after it has ended.
TEST(Fills, ReachARenderPassThatTheNextListContinues) {
    const Fills fills;
    PLD_GPU_OPEN(d, fills.on(testkit::options()));
    if (d->facts().backend != Backend::Vulkan) GTEST_SKIP() << "filled on Vulkan alone";
    PLD_GPU_COMPARES_KERNEL_BYTES(*d);
    Kernels k(*d);
    auto draw = k.render(shaders::basics(), "vsFull", "fsValue", Format::R32Uint);
    auto show = k.compute(shaders::basics(), "csShow");
    constexpr uint32_t w = 32, h = 16, n = w * h;
    Builder b;
    const uint32_t T = b.texture(kTexColorTarget | kTexCopySrc, Format::R32Uint, w, h), S = b.scratch(n * 4), RT = b.readback(n * 4), RS = b.readback(n * 4);
    b.render({{T, W, kStageColorTarget}, {S, W, kStageFragment}});  // which writes nothing there
    b.render({{T, RW, kStageColorTarget}});
    b.copy(T, RT), b.compute({{S, R, kStageCompute}, {RS, W, kStageCompute}});
    const PassGraph g = b.lists({1}).build();
    RunOptions o;
    o.labels.slots = {"target", "words"};
    o.prepare = [](Recording& r) { return detail::continueRenderPass(r, 1); };
    const FillsJudged j = fills.judge([&] {
        const Captures all = runGraph(*d, g, [&](List& l, uint32_t p, Frame&) {
            if (p == 2) return l.copy(p, 0, 0, 0);
            if (p == 3) {
                PassEncoder* e = l.compute(p);
                if (!e) return false;
                WritePush push;
                push.src = e->address(0), push.dst = e->address(1), push.n = n, push.scale = ~0u;
                e->dispatch(show.get(), &push, sizeof push, n / 64);
                e->end();
                return true;
            }
            const Attachment a;
            PassEncoder* e = l.render(p, {&a, 1});
            if (!e) return false;
            const DrawPush push{0, p + 1, 0};
            e->draw(draw.get(), &push, sizeof push, 3);
            e->end();
            return true;
        }, {RT, RS}, o);
        if (all.size() != 2) throw std::runtime_error("nothing was drawn");
        std::string out;
        for (const auto& c : all) out.append(c.begin(), c.end());
        return out;
    });
    EXPECT_EQ(j.slots, 2u);
    EXPECT_EQ(j.slot, "words") << j.text();
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The bump allocator (palladion/gpu/bump.slang; gpu.h, the bump helper; the plan's residues 31 and 35). A round runs
// one dispatch of requests on many threads against a pool too small for all (or one that holds them), by one form, and
// reads the header and the pool back. The check (bumpProblems) holds the shipped forms to everything the helper
// promises: each request that got words holds exactly its own, contiguous, never a word another holds; the words held
// run from 0 with no gap (in either form every add that is granted precedes, on the counter, every add that is
// refused); the demand read back is exact; and once anything was refused, the words held reach within one request of
// the capacity. The take-back form (the forms' negative control) is held only to its words, recorded and not asserted.
enum BumpForm32 : uint32_t { kUnguarded = 0, kTakeBack = 1, kGuarded = 2 };
struct BumpRound {
    BumpCounterWords header;
    uint64_t restStart = 0;  // the demand counter's start (so it carries)
    std::vector<uint32_t> pool;
    uint64_t gpuNs = 0;  // the dispatch's GPU time, timed by a Timestamp pair where asked; 0 without
};
// Request r's size: `mix` 0 (r % 5) + 1 words; 1 one word.
uint32_t bumpWords(uint32_t r, uint32_t mix) { return mix == 0 ? r % 5 + 1 : 1; }
// What is wrong with a round, or empty. `requests`: the requests the kernel would make, each marking its words r + 1.
std::string bumpProblems(const BumpRound& r, uint32_t requests, uint32_t capacity, uint32_t form, uint32_t mix = 0) {
    uint64_t demand = 0;
    for (uint32_t i = 0; i < requests; ++i) demand += bumpWords(i, mix);
    const uint32_t largest = mix == 0 ? 5 : 1;
    std::vector<uint32_t> count(requests + 1, 0), first(requests + 1, ~0u), last(requests + 1, 0);
    uint64_t held = 0;
    for (uint32_t i = 0; i < r.pool.size(); ++i) {
        const uint32_t t = r.pool[i];
        if (!t) continue;
        if (t > requests) return "word " + std::to_string(i) + " holds no request's mark";
        ++count[t], ++held;
        first[t] = std::min(first[t], i), last[t] = std::max(last[t], i);
    }
    for (uint32_t t = 1; t <= requests; ++t)
        if (count[t] && (count[t] != bumpWords(t - 1, mix) || last[t] - first[t] + 1 != count[t]))
            return "request " + std::to_string(t - 1) + " holds " + std::to_string(count[t]) +
                   " words, not its own contiguous " + std::to_string(bumpWords(t - 1, mix)) + ": another took some";
    if (held > capacity) return std::to_string(held) + " words held, past the capacity";
    if (form == kTakeBack) return {};
    for (uint64_t i = 0; i < held; ++i)
        if (!r.pool[i]) return "word " + std::to_string(i) + " unheld below the held words' end";
    // The public readback (BumpCounterWords, judged by the form), the demand counter's start taken off.
    BumpCounterWords h = r.header;
    const uint64_t rest = h.rest() - r.restStart;
    h.restLo = uint32_t(rest), h.restHi = uint32_t(rest >> 32);
    const BumpForm f = form == kGuarded ? BumpForm::Guarded : BumpForm::Unguarded;
    if (h.demand(f) != demand)
        return "BumpCounterWords::demand is " + std::to_string(h.demand(f)) + ", not the demand " +
               std::to_string(demand);
    if (h.overflowed(f) != (held < demand)) return "BumpCounterWords::overflowed misjudges the round";
    if (!h.overflowed(f) && h.used != held)
        return "nothing refused, yet the use counter (" + std::to_string(h.used) + ") is not the length used";
    if (h.used < held) return "the use counter is below the words held";
    if (held < demand && held + largest - 1 < capacity)
        return std::to_string(held) + " words held stop short of the capacity (" + std::to_string(capacity) +
               ") by more than a request less one";
    return {};
}
// One round of csBump (one request a thread, the battery's mix).
BumpRound bumpRound(Device& d, Pipeline& bump, uint32_t threads, uint32_t capacity, uint32_t form) {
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
            e->bump({.use = 0, .capacity = capacity, .maxRequest = 5,
                     .form = form == kGuarded ? BumpForm::Guarded : BumpForm::Unguarded});
            BumpPush bp{e->address(0), e->address(1), threads, form};
            e->dispatch(&bump, &bp, sizeof bp, threads / 64);
            e->end();
            return true;
        },
        {rc, rp}, {.last = &done},
        [&](Frame& f) {
            const uint32_t c[4] = {0, capacity, 0, 0};
            std::memcpy(f.stream(g.slots[init].key, 16).bytes.data(), c, 16);
        });
    BumpRound r;
    if (out.size() != 2) return r;
    std::memcpy(&r.header, out[0].data(), 16);
    r.pool = words(out[1]);
    r.gpuNs = done.gpuEndNs - done.gpuStartNs;
    return r;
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
// the check on every executor and every run; the unguarded and the guarded add, under the same order, hand out no word
// twice, and their counters are exactly as the forms say.
TEST(Bump, AScriptedInterleavingOverlapsTheTakeBackFormAndNotTheShippedForms) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto script = k.compute(shaders::forms(), "csBumpScript");
    ASSERT_TRUE(script);
    Builder b;
    const uint32_t init = b.stream(48), counters = b.scratch(48), rb = b.readback(48), rc = b.readback(48);
    b.copy(init, counters);                                                // 0
    b.compute({{counters, RW, kStageCompute}, {rb, W, kStageCompute}});    // 1
    b.copy(counters, rc);                                                  // 2
    const PassGraph g = b.build();
    auto out = runGraph(
        *d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p != 1) return l.copy(p, 0, 0, 48);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            e->bump({.use = 0, .offset = 16, .capacity = 10, .maxRequest = 10});
            e->bump({.use = 0, .offset = 32, .capacity = 10, .maxRequest = 10, .form = BumpForm::Guarded});
            const uint64_t sp[4] = {e->address(0), e->address(0) + 16, e->address(0) + 32, e->address(1)};
            e->dispatch(script.get(), sp, sizeof sp, 1);
            e->end();
            return true;
        },
        {rb, rc}, {},
        [&](Frame& f) {
            const uint32_t c[12] = {2, 10, 0, 0, 2, 10, 0, 0, 2, 10, 0, 0};  // used 2, capacity 10, demand 0; thrice
            std::memcpy(f.stream(g.slots[init].key, 48).bytes.data(), c, 48);
        });
    ASSERT_EQ(out.size(), 2u);
    const auto v = words(out[0]), c = words(out[1]);
    const uint32_t sizes[4] = {10, 5, 3, 4};
    EXPECT_EQ(overlap(v.data(), sizes, 4), "[7, 10) and [5, 9)") << "the take-back form under the scripted order";
    EXPECT_EQ(std::vector<uint32_t>(v.begin() + 4, v.begin() + 8), std::vector<uint32_t>(4, ~0u))
        << "the unguarded add: A's add passes the capacity, so all four are refused";
    EXPECT_EQ(std::vector<uint32_t>(v.begin() + 8, v.end()), std::vector<uint32_t>(4, ~0u)) << "the guarded add";
    EXPECT_EQ(c[4], 24u) << "the unguarded add's use counter: every request added";
    EXPECT_EQ(c[6], 0u) << "the unguarded add's demand counter: no thread had a rest";
    EXPECT_EQ(c[8], 12u) << "the guarded add's use counter: only A added";
    EXPECT_EQ(c[10], 14u) << "the guarded add's demand counter: A's 2 words past the capacity, and B, C and D whole";
    BumpCounterWords guarded;
    std::memcpy(&guarded, c.data() + 8, 16);
    EXPECT_EQ(guarded.demand(BumpForm::Guarded), 24u) << "the 2 words in use before, and the four requests";
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The guarded add's demand counter takes, from a request refused after its add, only its words past the capacity, and
// from one refused at the read the whole request (forms.slang, csBumpGuardedRefusals): read back, the demand is exact
// and the overflow is the demand counter's alone. A counter at its capacity with nothing refused has not overflowed;
// one refused there has, though its use counter never passed the capacity.
TEST(Bump, AGuardedRefusalCountsOnlyItsWordsPastTheCapacity) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto refusals = k.compute(shaders::forms(), "csBumpGuardedRefusals");
    ASSERT_TRUE(refusals);
    const BumpCounterWords start[3] = {{8, 10, 0, 0}, {8, 10, 0, 0}, {10, 10, 0, 0}};  // gap, cross, full
    EXPECT_FALSE(start[2].overflowed(BumpForm::Guarded)) << "at the capacity, nothing refused";
    EXPECT_EQ(start[2].demand(BumpForm::Guarded), 10u);
    Builder b;
    const uint32_t init = b.stream(48), counters = b.scratch(48), rb = b.readback(16), rc = b.readback(48);
    b.copy(init, counters);                                              // 0
    b.compute({{counters, RW, kStageCompute}, {rb, W, kStageCompute}});  // 1
    b.copy(counters, rc);                                                // 2
    const PassGraph g = b.build();
    auto out = runGraph(
        *d, g,
        [&](List& l, uint32_t p, Frame&) {
            if (p != 1) return l.copy(p, 0, 0, 48);
            PassEncoder* e = l.compute(p);
            if (!e) return false;
            for (uint64_t at : {0, 16, 32})
                e->bump({.use = 0, .offset = at, .capacity = 10, .maxRequest = 3, .form = BumpForm::Guarded});
            const uint64_t gp[4] = {e->address(0), e->address(0) + 16, e->address(0) + 32, e->address(1)};
            e->dispatch(refusals.get(), gp, sizeof gp, 1);
            e->end();
            return true;
        },
        {rb, rc}, {},
        [&](Frame& f) { std::memcpy(f.stream(g.slots[init].key, 48).bytes.data(), start, 48); });
    ASSERT_EQ(out.size(), 2u);
    EXPECT_EQ(words(out[0]), std::vector<uint32_t>(4, ~0u)) << "every request refused";
    BumpCounterWords gap, cross, full;
    std::memcpy(&gap, out[1].data(), 16), std::memcpy(&cross, out[1].data() + 16, 16);
    std::memcpy(&full, out[1].data() + 32, 16);
    EXPECT_EQ(gap.rest(), 1u) << "8 in use, a 3-word request refused after its add: 1 word past the capacity";
    EXPECT_TRUE(gap.overflowed(BumpForm::Guarded));
    EXPECT_EQ(gap.demand(BumpForm::Guarded), 11u);
    EXPECT_EQ(cross.rest(), 4u) << "8 in use, two 3-word requests: 1 word past the capacity, then 3";
    EXPECT_EQ(cross.demand(BumpForm::Guarded), 14u) << "use counter " << cross.used;
    EXPECT_EQ(full.used, 10u) << "refused at the read: no add";
    EXPECT_EQ(full.rest(), 2u);
    EXPECT_TRUE(full.overflowed(BumpForm::Guarded)) << "overflowed, the use counter never past the capacity";
    EXPECT_FALSE(full.overflowed(BumpForm::Unguarded)) << "the unguarded judgement would miss it";
    EXPECT_EQ(full.demand(BumpForm::Guarded), 12u);
    std::printf("[gpu-battery] %s: two guarded requests at once ended the use counter at %u (14: both added)\n",
                testkit::executor().c_str(), cross.used);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The check the stress below relies on, given rounds made up on the CPU (no device): a right one passes for each form,
// and each seeded fault fails it. The take-back form's rounds are recorded and not asserted, since whether its race
// shows depends on scheduling; the control that shows that form wrong is the scripted case above.
TEST(Bump, TheCheckFailsEachSeededFault) {
    constexpr uint32_t threads = 64, capacity = 100;
    uint64_t demand = 0;
    for (uint32_t i = 0; i < threads; ++i) demand += i % 5 + 1;
    // Right: threads in order until the next does not fit (threads 0 to 33 fill all 100 words); the unguarded add's
    // counter then holds every request, the guarded add's the granted ones and the refused one it added (thread 34's 5
    // words), with the rest counted as demand.
    BumpRound good;
    good.pool.assign(capacity, 0);
    uint32_t at = 0;
    for (uint32_t t = 0; t < threads && at + t % 5 + 1 <= capacity; ++t)
        for (uint32_t k = 0; k < t % 5 + 1; ++k) good.pool[at++] = t + 1;
    good.header = {uint32_t(demand), capacity, 0, 0};
    BumpRound guarded = good;
    guarded.header = {at + 5, capacity, uint32_t(demand - at), 0};
    ASSERT_EQ(bumpProblems(good, threads, capacity, kUnguarded), "");
    ASSERT_EQ(bumpProblems(guarded, threads, capacity, kGuarded), "");
    BumpRound refuseAll = good;
    refuseAll.pool.assign(capacity, 0);
    EXPECT_NE(bumpProblems(refuseAll, threads, capacity, kUnguarded), "") << "an allocator that refuses everything";
    EXPECT_EQ(bumpProblems(refuseAll, threads, capacity, kTakeBack), "")
        << "the take-back form is not held to the fill";
    BumpRound shared = good;
    shared.pool[1] = shared.pool[0];  // thread 1's first word taken by thread 0
    EXPECT_NE(bumpProblems(shared, threads, capacity, kUnguarded), "") << "a word handed out twice";
    EXPECT_NE(bumpProblems(shared, threads, capacity, kTakeBack), "") << "a word handed out twice (take-back)";
    BumpRound gap = good;
    gap.pool[0] = 0;  // a word below the held words' end left unheld
    EXPECT_NE(bumpProblems(gap, threads, capacity, kUnguarded), "") << "a gap in the words held";
    BumpRound shortUnguarded = good;
    shortUnguarded.header.used -= 1;
    EXPECT_NE(bumpProblems(shortUnguarded, threads, capacity, kUnguarded), "") << "a demand short by one";
    BumpRound shortGuarded = guarded;
    shortGuarded.header.restLo -= 1;
    EXPECT_NE(bumpProblems(shortGuarded, threads, capacity, kGuarded), "") << "a guarded demand short by one";
    BumpRound guardedClean = guarded;
    guardedClean.header.restLo = 0;
    EXPECT_NE(bumpProblems(guardedClean, threads, capacity, kGuarded), "")
        << "a guarded pool that overflowed with a zero demand counter";
}

// Requests of several sizes on many threads, one a thread, against pools too small for all: the unguarded and the
// guarded add hold to the check every round; the take-back form beside them is recorded.
TEST(Bump, MixedSizesNeverShareAWord) {
    DeviceOptions o = testkit::options();
    o.submissionTiming = true;  // each round's submission interval is printed
    PLD_GPU_OPEN(d, o);
    Kernels k(*d);
    auto bump = k.compute(shaders::forms(), "csBump");
    ASSERT_TRUE(bump);
    constexpr uint32_t threads = 1u << 16, rounds = 8;
    uint32_t takeBackWrong = 0;
    uint64_t ns[3] = {};
    std::string example;
    for (uint32_t round = 0; round < rounds; ++round) {
        const uint32_t capacity = 20000 + round * 9001;  // well below the demand (about 196,600 words)
        for (uint32_t form : {kUnguarded, kGuarded}) {
            const BumpRound r = bumpRound(*d, *bump, threads, capacity, form);
            ASSERT_EQ(bumpProblems(r, threads, capacity, form), "") << "form " << form << ", round " << round;
            ns[form == kGuarded ? 1 : 0] += r.gpuNs;
        }
        const BumpRound t = bumpRound(*d, *bump, threads, capacity, kTakeBack);
        ns[2] += t.gpuNs;
        const std::string tb = bumpProblems(t, threads, capacity, kTakeBack);
        if (!tb.empty()) ++takeBackWrong, example = tb;
    }
    std::printf("[gpu-battery] %s: the take-back form failed the bump check in %u of %u rounds%s%s\n",
                testkit::executor().c_str(), takeBackWrong, rounds, example.empty() ? "" : "; e.g. ", example.c_str());
    RecordProperty("take_back_wrong_rounds", int(takeBackWrong));
    std::printf("[gpu-battery] %s: %s; %u rounds of %u requests, each submission's GPU interval: the unguarded add "
                "%.3f ms, the guarded add %.3f ms, the take-back form %.3f ms\n",
                testkit::executor().c_str(), testkit::validationTag(*d).c_str(), rounds, threads, ns[0] / 1e6,
                ns[1] / 1e6, ns[2] / 1e6);
    EXPECT_TRUE(testkit::noErrors(*d));
}

// ---- The loop kernel: refused threads' rest, and the forms' cost ----------------------------------------------------

struct CostPush {
    uint64_t counter = 0, pool = 0;
    uint32_t n = 0, form = 0, mix = 0, loops = 0;
};
const char* const kCostForm[] = {"the unguarded add (bumpTake, shipped for compute)", "the take-back form (reference)",
                                 "the guarded add (bumpTakeGuarded, shipped for rasterised stages)"};

// One round of csBumpCost, the dispatch timed by a Timestamp pair when `timed`; the header and the pool read back.
BumpRound costRound(Device& d, Pipeline& p, uint32_t threads, uint32_t capacity, uint32_t form, uint32_t mix,
                    uint32_t loops, bool timed, uint32_t restStart = 0) {
    Builder b;
    const uint32_t init = b.stream(16), counter = b.scratch(16), pool = b.scratch(uint64_t(capacity) * 4),
                   rc = b.readback(16), rp = b.readback(uint64_t(capacity) * 4);
    b.copy(init, counter);                                                       // 0
    b.fill(pool);                                                                // 1
    if (timed) b.timestamp();                                                    // 2
    const uint32_t bumpPass = b.compute({{counter, RW, kStageCompute}, {pool, RW, kStageCompute}});
    if (timed) b.timestamp();
    const uint32_t backCounter = b.copy(counter, rc), backPool = b.copy(pool, rp);
    const PassGraph g = b.build();
    std::vector<uint64_t> stamps;
    RunOptions o;
    if (timed) o.stamps = &stamps;
    auto out = runGraph(
        d, g,
        [&](List& l, uint32_t q, Frame&) {
            if (q == 0 || q == backCounter) return l.copy(q, 0, 0, 16);
            if (q == 1) return l.fill(q, 0, uint64_t(capacity) * 4, 0);
            if (q == backPool) return l.copy(q, 0, 0, uint64_t(capacity) * 4);
            if (q != bumpPass) return l.timestamp(q);
            PassEncoder* e = l.compute(q);
            if (!e) return false;
            // The take-back reference takes the unguarded form's declaration: what the check counts is the same.
            e->bump({.use = 0, .capacity = capacity, .maxRequest = mix == 1 ? 1u : 5u,
                     .form = form == kGuarded ? BumpForm::Guarded : BumpForm::Unguarded});
            CostPush cp{e->address(0), e->address(1), threads, form, mix, loops};
            e->dispatch(&p, &cp, sizeof cp, threads / 64);
            e->end();
            return true;
        },
        {rc, rp}, o,
        [&](Frame& f) {
            const uint32_t c[4] = {0, capacity, restStart, 0};
            std::memcpy(f.stream(g.slots[init].key, 16).bytes.data(), c, 16);
        });
    BumpRound r;
    r.restStart = restStart;
    if (out.size() != 2) return r;
    std::memcpy(&r.header, out[0].data(), 16);
    r.pool = words(out[1]);
    if (timed)
        r.gpuNs = stamps.size() == 2 && stamps[0] && stamps[1] && stamps[1] != kTimestampNotYet ? stamps[1] - stamps[0]
                                                                                                : 0;
    return r;
}

// Refused threads' rest (an Exact kernel; gpu.h, the bump helper): 2^16 threads each making 16 requests of 1 to 5
// words in a loop against a pool an eighth of the demand, by the unguarded and the guarded add. A thread stops at its
// first refusal and adds what its later requests would have asked. The demand read back is exact every round (the use
// counter plus the demand counter, unguarded; the words held plus the demand counter, guarded), and the demand counter,
// started near the top of its low word, carries into its high word. This is also the forms' mixed-size stress with
// several requests a thread.
TEST(Bump, ARefusedThreadsRestMakesTheDemandExact) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto p = k.compute(shaders::forms(), "csBumpCost");
    ASSERT_TRUE(p);
    constexpr uint32_t threads = 1u << 16, loops = 16, requests = threads * loops, restStart = 0xFFFFF000u;
    uint64_t demand = 0;
    for (uint32_t i = 0; i < requests; ++i) demand += bumpWords(i, 0);
    for (uint32_t round = 0; round < 3; ++round) {
        const uint32_t capacity = uint32_t(demand / 8) + round * 7919;
        for (uint32_t form : {kUnguarded, kGuarded}) {
            const BumpRound r = costRound(*d, *p, threads, capacity, form, 2, loops, false, restStart);
            ASSERT_EQ(bumpProblems(r, requests, capacity, form), "") << kCostForm[form] << ", round " << round;
            EXPECT_EQ(r.header.restHi, 1u) << kCostForm[form] << ": the demand counter did not carry";
            const BumpForm f = form == kGuarded ? BumpForm::Guarded : BumpForm::Unguarded;
            EXPECT_TRUE(r.header.overflowed(f));
            EXPECT_EQ(r.header.demand(f) - restStart, demand) << kCostForm[form] << ": BumpCounterWords::demand";
        }
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// An unguarded pool's indirect dispatch declares a maximum thread count, pushed to its kernel, which guards it
// (gpu.h, BumpPool::maxThreads). The dispatch's group counts are written on the GPU, above that maximum: only the
// threads below it request, and none past it touches memory.
TEST(Bump, AnIndirectDispatchsGuardHoldsAGpuWrittenCountAboveItsMaximum) {
    PLD_GPU_OPEN(d, testkit::options());
    Kernels k(*d);
    auto guard = k.compute(shaders::forms(), "csBumpGuard");
    auto writeArgs = k.compute(shaders::forms(), "csWriteArgs");
    ASSERT_TRUE(guard && writeArgs);
    constexpr uint32_t maxThreads = 1000, groups = 64;  // 4096 threads dispatched
    uint64_t demand = 0;
    for (uint32_t i = 0; i < maxThreads; ++i) demand += bumpWords(i, 0);
    const uint32_t capacity = uint32_t(demand) + 64;  // holds every guarded thread's request
    Builder b;
    const uint32_t init = b.stream(16), counter = b.scratch(16), pool = b.scratch(capacity * 4), args = b.scratch(16),
                   rc = b.readback(16), rp = b.readback(capacity * 4), ra = b.readback(16);
    b.copy(init, counter);                                                                    // 0
    b.fill(pool);                                                                             // 1
    b.compute({{args, W, kStageCompute}});                                                    // 2
    b.compute({{args, R, kStageIndirect}, {counter, RW, kStageCompute}, {pool, RW, kStageCompute}});  // 3
    b.copy(counter, rc);                                                                      // 4
    b.copy(pool, rp);                                                                         // 5
    b.copy(args, ra);                                                                         // 6
    const PassGraph g = b.build();
    auto out = runGraph(
        *d, g,
        [&](List& l, uint32_t q, Frame&) {
            if (q == 0 || q == 4 || q == 6) return l.copy(q, 0, 0, 16);
            if (q == 1) return l.fill(q, 0, capacity * 4, 0);
            if (q == 5) return l.copy(q, 0, 0, capacity * 4);
            PassEncoder* e = l.compute(q);
            if (!e) return false;
            if (q == 2) {
                struct {
                    uint64_t args;
                    uint32_t x, y, z, pad;
                } ap{e->address(0), groups, 1, 1, 0};
                e->dispatch(writeArgs.get(), &ap, sizeof ap, 1);
            } else {
                e->bump({.use = 1, .capacity = capacity, .maxRequest = 5, .maxThreads = maxThreads});
                struct {
                    uint64_t counter, pool;
                    uint32_t maxThreads, pad;
                } gp{e->address(1), e->address(2), maxThreads, 0};
                e->dispatchIndirect(guard.get(), &gp, sizeof gp, 0, 0);
            }
            e->end();
            return true;
        },
        {rc, rp, ra}, {},
        [&](Frame& f) {
            const uint32_t c[4] = {0, capacity, 0, 0};
            std::memcpy(f.stream(g.slots[init].key, 16).bytes.data(), c, 16);
        });
    ASSERT_EQ(out.size(), 3u);
    const auto a = words(out[2]);
    ASSERT_EQ(a[0], groups) << "the GPU wrote the group count";
    ASSERT_GT(a[0] * 64, maxThreads) << "the dispatch is above the maximum";
    BumpRound r;
    std::memcpy(&r.header, out[0].data(), 16);
    r.pool = words(out[1]);
    EXPECT_EQ(r.header.used, demand) << "only the threads below the maximum requested";
    EXPECT_EQ(bumpProblems(r, maxThreads, capacity, kUnguarded), "");
    EXPECT_TRUE(testkit::noErrors(*d));
}

// The forms' cost without validation (the script's cost run: PALLADION_GPU_COST=1, PALLADION_GPU_NO_VALIDATION=1),
// indicative and untimed (not under tools/measure; the GPU possibly shared). Cells: the battery's mix (1 to 5 words a
// request) and one 1-word request per thread, each with a capacity that holds the whole demand and one that holds an
// eighth of it; and the loop cell, 16 requests of mixed sizes per thread on 2^16 threads against an eighth. The arms:
// the unguarded add against the guarded add on this compute dispatch (the figure the composite's writer rules the
// helper's one form on), with the take-back reference. The compare-and-swap form the ruling replaced is not run: its
// figures are recorded (gate run 20261212-043330-c12-n2-gpu-layer-217ba5c-96708), its command buffer timed out on
// Metal, and on the L4 it took about 80 s of each run. In each cell the take-back reference's failed rounds are
// printed; two kinds of cell have no power by construction and say so: a capacity that holds the whole demand never
// takes back, and one-word requests cannot overlap under the take-back form. Each arm is checked every round; the
// figures are the median GPU time of the dispatch.
TEST(BumpCost, FormsWithoutValidation) {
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
        // The check sees each request as one of its own in the loop cell (its words carry request ids).
        const uint32_t requests = cell.mix == 2 ? cell.threads * cell.loops : cell.threads;
        const uint32_t checkMix = cell.mix == 2 ? 0 : cell.mix;
        uint64_t demand = 0;
        for (uint32_t i = 0; i < requests; ++i) demand += bumpWords(i, checkMix);
        const uint32_t capacity = uint32_t(cell.fits ? demand : demand / 8);
        uint32_t takeBackFailed = 0;
        std::string example;
        for (uint32_t form : {kUnguarded, kGuarded, kTakeBack}) {
            std::vector<uint64_t> ns;
            for (uint32_t round = 0; round < rounds; ++round) {
                const BumpRound r = costRound(*d, *p, cell.threads, capacity, form, cell.mix, cell.loops, true);
                const std::string problem = bumpProblems(r, requests, capacity, form, checkMix);
                if (form == kTakeBack) {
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

// ---- Command buffers across heaps released, under validation and without -------------------------------------------

// The shortest life that releases heaps while command buffers are reused: frame i fills a scratch slot of 192 MiB +
// i * 320 KiB and clears and stores a placed RGBA16F target of 4096 + 8i texels square (about 128 MiB), so no two
// frames take memory of the same size; each is submitted, completes and is released. The Metal backend keeps a freed
// allocation on its spare list for reuse at its exact kind and size while the list holds at most 2 GiB
// (MtlBackend::free), so from about the seventh frame on every heap and buffer a frame frees is released. Apple's
// validation layer faulted inside a later commit (MetalTools HeapUsageTable::processHeapEntry from
// MTL4GPUDebugCommandQueue preCommit) on a command buffer reused after a heap it had used was released: the backend
// takes a fresh command buffer under validation (device_mtl.mm, freshCommandBuffers). The validated arm runs that path;
// the unvalidated arm, which the job runs with NSZombieEnabled=YES, runs the pooled path across the same releases.
// Asserts that every frame completed with no error, and that the backend's spare list, replayed over each frame's
// admitted parts (from d->need, 256-byte aligned, in admit's order), evicted at least one heap: a life that never passes
// the bound has no power. Prints a flushed line every 4 frames and a last line. The 120 s assertion bounds the loop
// between frames; a hang inside a frame is the delivery watchdog's. Only when PALLADION_GPU_HEAP_CHURN=1 (the job
// gpu-heap-churn; not one of the battery's own passes), and on Metal.
TEST(HeapChurn, CommandBuffersAcrossReleasedHeaps) {
    const char* on = std::getenv("PALLADION_GPU_HEAP_CHURN");
    if (!on || std::string(on) != "1") GTEST_SKIP() << "a run of its own: PALLADION_GPU_HEAP_CHURN=1 (gpu-heap-churn)";
    if (testkit::executor() != "metal")
        GTEST_SKIP() << testkit::executor() << ": the case is Metal's (its command buffers under its validation)";
    PLD_GPU_OPEN(d, testkit::options());
    // The unvalidated arm is the pooled path only when nothing validates: asked for, it is asserted (as BumpCost does).
    if (const char* nv = std::getenv("PALLADION_GPU_NO_VALIDATION"); nv && std::string(nv) == "1")
        ASSERT_TRUE(testkit::unvalidated(*d));
    const char* arm = d->validationState().on() ? "validated arm" : "unvalidated arm";
    constexpr uint64_t KiB = 1024, MiB = KiB * KiB, kTotal = uint64_t(7) << 29, kSpareBound = uint64_t(2) << 30;
    std::map<std::pair<int, uint64_t>, uint32_t> spare;  // the replay of MtlBackend::allocate and ::free
    uint64_t spareBytes = 0, made = 0, reused = 0, evictedBuffers = 0, evictedHeaps = 0;
    const auto seconds = [t0 = std::chrono::steady_clock::now()] {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    };
    const auto line = [&](const char* what, uint32_t frames, uint64_t passed) {
        std::printf("[gpu-battery] %s: %s; heap churn, %s, %s: %u frames, %.2f GiB in %.1f s; the spare list (replayed): "
                    "made %llu, reused %llu, holds %.2f GiB; past its bound, released %llu buffers and %llu heaps\n",
                    testkit::executor().c_str(), testkit::validationTag(*d).c_str(), arm, what, frames,
                    double(passed) / double(uint64_t(1) << 30), seconds(), (unsigned long long)made,
                    (unsigned long long)reused, double(spareBytes) / double(uint64_t(1) << 30),
                    (unsigned long long)evictedBuffers, (unsigned long long)evictedHeaps);
        std::fflush(stdout);
    };
    uint64_t passed = 0;
    uint32_t frames = 0;
    for (; passed < kTotal; ++frames) {
        ASSERT_LT(seconds(), 120.0) << "past the bound after " << frames << " frames, " << passed / MiB << " MiB";
        Builder b;
        const uint64_t bytes = 192 * MiB + uint64_t(frames) * 320 * KiB;
        const uint32_t side = 4096 + 8 * frames;
        const uint32_t S = b.scratch(bytes), T = b.texture(kTexColorTarget, Format::RGBA16Float, side, side);
        b.fill(S);
        b.render({{T, W, kStageColorTarget}});
        const PassGraph g = b.build();
        const Reservation need = d->need(g);
        const uint64_t parts[4] = {need.scratch, need.stream, need.readback, need.textures};
        std::vector<std::pair<int, uint64_t>> arenas;
        for (int k = 0; k < 4; ++k) {
            if (!parts[k]) continue;
            const std::pair<int, uint64_t> key{k, std::max<uint64_t>((parts[k] + 255) & ~uint64_t(255), 256)};
            if (auto it = spare.find(key); it != spare.end()) {
                if (--it->second == 0) spare.erase(it);
                spareBytes -= key.second, ++reused;
            } else {
                ++made;
            }
            arenas.push_back(key);
        }
        runGraph(*d, g, [&](List& l, uint32_t p, Frame&) {
            if (p == 0) return l.fill(p, 0, bytes, 0x01020304u);
            Attachment at;
            at.use = 0, at.clear[0] = float(frames % 7) / 7.0f, at.clear[3] = 1.0f;
            PassEncoder* e = l.render(p, {&at, 1});
            if (!e) return false;
            e->end();
            return true;
        }, {});
        ASSERT_FALSE(HasFailure()) << "frame " << frames;
        for (const auto& key : arenas)  // the frame and its recording are gone: its arenas were freed
            if (spareBytes + key.second <= kSpareBound) spareBytes += key.second, ++spare[key];
            else ++(key.first == 3 ? evictedHeaps : evictedBuffers);
        passed += bytes + uint64_t(side) * side * 8;
        if ((frames + 1) % 4 == 0) line("so far", frames + 1, passed);
    }
    line("done", frames, passed);
    EXPECT_GT(evictedHeaps, 0u) << "no heap was released: the case has no power";
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
