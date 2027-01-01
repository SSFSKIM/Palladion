// A Render pass with a tile stage on the trace devices: what is refused, by name (gpu.h, PassEncoder::tile,
// Attachment::resolve, tileRefusal; DeviceFacts::tile). Metal checks none of it outside its validation layer. The stated
// direction is the battery's (battery/tile_test.cpp).
#include "palladion/gpu/gpu.h"
#include "palladion/gpu/trace.h"

#include "builder.h"

#include <gtest/gtest.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace palladion::gpu {
namespace {

using namespace testing;
using trace::TraceDevice;

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

std::shared_ptr<const ShaderModule> tiles(uint32_t push = 8, std::optional<PushPointers> pointers = {}) {
    auto m = std::make_shared<ShaderModule>();
    m->id = "tiles";
    m->entries = {{"tk", EntryStage::Tile, {1, 1, 1}, 0, 1, push, pointers, true}, {"fs", EntryStage::Fragment, {1, 1, 1}, 0, 1, push, {}, true},
                  {"vs", EntryStage::Vertex, {1, 1, 1}, 0, 1, push}};
    return m;
}

// Two transient colour targets of `format` and a transient depth with sample 0 resolved into `depth`; the tile kernel
// writes `out`.
struct Pass {
    Builder b;
    uint32_t a, c, z, depth, out;
    std::vector<Attachment> atts;
    explicit Pass(Format format = Format::RGBA32Uint, uint32_t w = 32, uint32_t h = 16, uint32_t samples = 4) {
        const auto tex = [&](uint32_t usage, Format f, uint32_t n) {
            const uint32_t s = b.texture(usage, f, 40, 24);
            b.slot(s).texture.samples = n;
            return s;
        };
        a = tex(kTexColorTarget | kTexTransient, format, samples), c = tex(kTexColorTarget | kTexTransient, format, samples);
        z = tex(kTexDepthTarget | kTexTransient, Format::Depth32Float, 4);
        depth = tex(kTexDepthTarget | kTexSampled, Format::Depth32Float, 1);
        out = b.scratch();
        const uint32_t p = b.render({{a, W, kStageColorTarget}, {c, W, kStageColorTarget}, {z, W, kStageDepthTarget},
                                     {depth, W, kStageDepthTarget}, {out, W, kStageTile}});
        b.g.passes[p].tileWidth = w, b.g.passes[p].tileHeight = h;
        atts = {Attachment{.use = 0}, Attachment{.use = 1}, Attachment{.use = 2, .store = false, .resolve = 3}};
    }
};

struct Opened {
    std::unique_ptr<TraceDevice> t;
    std::vector<std::shared_ptr<Pipeline>> made;  // for as long as the recording that uses them
    std::shared_ptr<Recording> r;
    PassEncoder* e = nullptr;
    explicit Opened(const Pass& p, DeviceClass c = DeviceClass::AppleTile, const DeviceFacts* facts = nullptr) {
        DeviceOptions o;
        o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = uint64_t(16) << 20;
        t = TraceDevice::create(c, facts ? *facts : trace::factsFor(c), o);
        Builder b = p.b;
        const PassGraph g = b.build();
        EXPECT_EQ(validate(g), "");
        Admission a = t->device().admit(t->device().frameBudget(), t->device().need(g));
        EXPECT_TRUE(a.frame) << a.what;
        r = t->device().record(a.frame, g, {}, {{"a", "c", "z", "depth", "out"}, {"see-through"}});
        a.frame->release();
        if (r->state() == RecordingState::Recording) e = r->list(0)->render(0, p.atts);
    }
    ~Opened() { t->completeAll(); }
    std::shared_ptr<Pipeline> tile(std::vector<Format> colors, uint32_t samples, uint32_t each = 1) {
        return made.emplace_back(t->device().tilePipeline({tiles(), "tk", std::move(colors), samples, "fold", {}, each}));
    }
};
const std::vector<Format> kTwo = {Format::RGBA32Uint, Format::RGBA32Uint};

TEST(Tile, APassOfTheMeasuredSizesRunsItsKernelAndResolvesItsDepth) {
    for (uint32_t w : {16u, 32u}) {
        Opened run(Pass(Format::RGBA32Uint, w));
        ASSERT_TRUE(run.e) << run.r->refusal();
        auto p = run.tile(kTwo, 4);
        ASSERT_TRUE(p);
        EXPECT_GE(p->groupThreads(), w * 16);
        const uint64_t push = 0;
        run.e->tile(p.get(), &push, sizeof push);
        run.e->end();
        EXPECT_TRUE(run.r->list(0)->end());
        EXPECT_EQ(run.r->state(), RecordingState::Recording) << run.r->refusal();
        EXPECT_EQ(run.t->device().errorCount(), 0u);
    }
}

TEST(Tile, WhatATileWasNotMeasuredToHoldIsRefusedAtRecord) {
    const auto refusal = [](const Pass& p, DeviceClass c = DeviceClass::AppleTile) {
        Opened run(p, c);
        EXPECT_EQ(run.r->state(), RecordingState::Refused);
        return run.r->refusal();
    };
    Pass more;  // 48 bytes a sample
    const uint32_t extra = more.b.texture(kTexColorTarget | kTexTransient, Format::RGBA32Uint, 40, 24);
    more.b.slot(extra).texture.samples = 4;
    more.b.g.uses.push_back({extra, Access::Write, kStageColorTarget});
    ++more.b.g.passes[0].useCount;
    EXPECT_TRUE(has(refusal(more), "pass 'see-through': its colour attachments hold 192 bytes of a pixel, more than the "
                                   "128 a tile of 32 x 16"))
        << refusal(more);
    more.b.g.passes[0].tileWidth = 16;
    more.atts.push_back(Attachment{.use = 5});
    {
        Opened run(more);
        EXPECT_TRUE(run.e) << run.r->refusal();  // 512 at 16 x 16
    }
    DeviceFacts one = trace::factsFor(DeviceClass::AppleTile);
    one.msaa.transientTargetRGBA32Uint = 0b111;
    const Pass two(Format::RGBA32Uint, 16, 16, 2);
    EXPECT_TRUE(has(tileRefusal(one, two.b.g, 0), "a colour attachment of 2 samples")) << tileRefusal(one, two.b.g, 0);
    DeviceFacts none = trace::factsFor(DeviceClass::VulkanCore);
    EXPECT_TRUE(has(tileRefusal(none, Pass().b.g, 0), "the device has no tile kernels")) << tileRefusal(none, Pass().b.g, 0);
}

TEST(Tile, AKernelMadeForAnotherPassIsRefusedByName) {
    struct Case {
        std::vector<Format> colors;
        uint32_t samples;
        const char* why;
    };
    for (const Case& c : {Case{{Format::RGBA32Uint}, 4, "was made for colour attachments 4x RGBA32Uint, and the pass has 4x "
                                                        "RGBA32Uint RGBA32Uint"},
                          Case{{Format::RGBA32Uint, Format::RGBA32Float}, 4, "4x RGBA32Uint RGBA32Float"},
                          Case{kTwo, 2, "2x RGBA32Uint RGBA32Uint"}}) {
        Opened run{Pass()};
        ASSERT_TRUE(run.e);
        auto p = run.tile(c.colors, c.samples);
        const uint64_t push = 0;
        run.e->tile(p.get(), &push, sizeof push);
        EXPECT_EQ(run.r->state(), RecordingState::Refused);
        EXPECT_TRUE(has(run.r->refusal(), "tile: pass 'see-through': pipeline 'fold'") && has(run.r->refusal(), c.why))
            << run.r->refusal();
    }
    // The push is the declared block's, as every entry's; a draw does not take a tile kernel, nor `tile` a draw's.
    const auto why = [](const std::function<void(Opened&, const uint64_t&)>& call) {
        Opened run{Pass()};
        EXPECT_TRUE(run.e);
        call(run, 0);
        EXPECT_EQ(run.r->state(), RecordingState::Refused);
        return run.r->refusal();
    };
    EXPECT_TRUE(has(why([](Opened& r, const uint64_t& push) { r.e->tile(r.tile(kTwo, 4).get(), &push, 4); }), "reads one of 8"));
    EXPECT_TRUE(has(why([](Opened& r, const uint64_t& push) { r.e->tile(r.tile(kTwo, 4, 3).get(), &push, 8); }),
                    "a tile of 32 x 16 is no whole number of squares of 3 pixels"));
    EXPECT_TRUE(has(why([](Opened& r, const uint64_t& push) { r.e->draw(r.tile(kTwo, 4).get(), &push, 8, 3); }),
                    "is a tile kernel's"));
    EXPECT_TRUE(has(why([](Opened& r, const uint64_t& push) {
                        r.made.push_back(r.t->device().renderPipeline({.module = tiles(), .vertex = "vs", .fragment = "fs", .label = "draws"}));
                        r.e->tile(r.made.back().get(), &push, 8);
                    }),
                    "pipeline 'draws' is no tile kernel's"));
    EXPECT_TRUE(has(why([](Opened& r, const uint64_t& push) {
                        r.made.push_back(r.t->device().tilePipeline({tiles(8, PushPointers{{0, "dst"}}), "tk", kTwo, 4, "fold"}));
                        r.e->tile(r.made.back().get(), &push, 8);
                    }),
                    "tile: pass 'see-through': pipeline 'fold' is pushed a null pointer in dst, at byte 0, which its entry reads"));
}

TEST(Tile, AResolveGoesFromADepthTargetToOneOfItsExtentAndNowhereElse) {
    const auto why = [](const std::function<void(Pass&)>& change) {
        Pass p;
        change(p);
        Opened run(p);
        EXPECT_FALSE(run.e);
        return run.r->refusal();
    };
    EXPECT_TRUE(has(why([](Pass& p) { p.atts[2].resolve = 9; }), "names use 9, which it has not"));
    EXPECT_TRUE(has(why([](Pass& p) { p.atts[0].resolve = 3; }), "from a depth target's use"));
    EXPECT_TRUE(has(why([](Pass& p) { p.atts[2].resolve = 0; }), "which another attachment or resolve names"));
    EXPECT_TRUE(has(why([](Pass& p) { p.atts[2].resolve = kNoResolve; }), "use 3 is at a target stage and has no attachment"));
    EXPECT_TRUE(has(why([](Pass& p) { p.atts[2].resolve = kNoResolve, p.atts.push_back(Attachment{.use = 3}); }),
                    "use 3 is a second depth attachment"));
    EXPECT_TRUE(has(why([](Pass& p) { p.b.slot(p.depth).texture.width = 20; }), "another extent"));
    EXPECT_TRUE(has(why([](Pass& p) { p.b.slot(p.depth).texture.format = Format::R32Float; }), "Depth32Float"));
    DeviceFacts none = trace::factsFor(DeviceClass::AppleTile);
    none.tile.depthResolve = false;
    Opened run(Pass(), DeviceClass::AppleTile, &none);
    EXPECT_FALSE(run.e);
    EXPECT_TRUE(has(run.r->refusal(), "DeviceFacts::tile.depthResolve")) << run.r->refusal();
}

TEST(Tile, AVulkanDeviceRefusesTheEntriesInMetalsLanguageByName) {
    DeviceOptions o;
    auto t = TraceDevice::create(DeviceClass::VulkanCore, o);
    Device& d = t->device();
    EXPECT_FALSE(d.tilePipeline({tiles(), "tk", kTwo, 4, "fold"}));
    EXPECT_FALSE(d.renderPipeline({.module = tiles(), .vertex = "vs", .fragment = "fs", .label = "draws"}));
    EXPECT_FALSE(d.computePipeline({tiles(), "tk", "sums"}));
    EXPECT_TRUE(d.renderPipeline({.module = tiles(), .vertex = "vs", .label = "depth"}));
    const IncidentRead errors = d.errors(0);
    ASSERT_EQ(errors.incidents.size(), 3u);
    EXPECT_TRUE(has(errors.incidents[0].text, "the device has no tile kernels")) << errors.incidents[0].text;
    for (int k : {1, 2}) EXPECT_TRUE(has(errors.incidents[k].text, "in Metal's language alone")) << errors.incidents[k].text;
}

}  // namespace
}  // namespace palladion::gpu
