// DeviceFacts::msaa (device_class.h) and msaaRefusal (gpu.h), and the device's refusal of a multisampled texture no fact
// states wherever one is made, on the trace devices of both classes. The denying direction is proved here, one fact at
// a time: each fact cleared alone refuses exactly the creation it states, by name, and nothing else; a format or use no
// fact states is refused by name; the colour-only device (sampleCounts with 4x, every mask empty) refuses all four.
// The stated direction is the battery's, on each executor (battery/basics_test.cpp).
#include "palladion/gpu/gpu.h"
#include "palladion/gpu/trace.h"

#include "builder.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

namespace palladion::gpu {
namespace {

using namespace testing;
using trace::TraceDevice;

bool has(const std::string& s, const std::string& part) { return s.find(part) != std::string::npos; }

// The creations the facts state: the 3D view's four multisampled textures (cpp/render/view3d), one per fact.
struct Fact {
    const char* name;
    const char* slot;  // the view's slot that makes it
    Format format;
    uint32_t usage;
    uint32_t MsaaFacts::*mask;
};
const Fact kFacts[] = {
    {"targetDepth32Float", "extent", Format::Depth32Float, kTexDepthTarget, &MsaaFacts::targetDepth32Float},
    {"sampledTargetRGBA16Float", "color", Format::RGBA16Float, kTexColorTarget | kTexSampled,
     &MsaaFacts::sampledTargetRGBA16Float},
    {"sampledTargetR32Uint", "draw", Format::R32Uint, kTexColorTarget | kTexSampled, &MsaaFacts::sampledTargetR32Uint},
    {"sampledTargetDepth32Float", "depth", Format::Depth32Float, kTexDepthTarget | kTexSampled,
     &MsaaFacts::sampledTargetDepth32Float},
};

TextureDesc desc(Format f, uint32_t usage, uint32_t samples = 4) {
    TextureDesc d;
    d.format = f, d.width = d.height = 4, d.usage = usage, d.samples = samples;
    return d;
}
TextureDesc desc(const Fact& f, uint32_t samples = 4) { return desc(f.format, f.usage, samples); }

DeviceFacts without(DeviceClass c, const Fact& f, uint32_t count = 4) {
    DeviceFacts facts = trace::factsFor(c);
    facts.msaa.*f.mask &= ~count;
    return facts;
}
DeviceFacts colourOnly(DeviceClass c) {
    DeviceFacts facts = trace::factsFor(c);
    facts.sampleCounts = 0b111;  // 4x for a colour target, as the view's old need read it
    facts.msaa = {};
    return facts;
}

class Msaa : public ::testing::TestWithParam<DeviceClass> {};
INSTANTIATE_TEST_SUITE_P(Classes, Msaa, ::testing::Values(DeviceClass::VulkanCore, DeviceClass::AppleTile),
                         [](const auto& i) { return std::string(className(i.param)); });

// ---- msaaRefusal ----------------------------------------------------------------------------------------------------

TEST_P(Msaa, TheTraceDeviceStatesEveryFactAtOneTwoAndFourSamples) {
    const DeviceFacts facts = trace::factsFor(GetParam());
    for (const Fact& f : kFacts) {
        EXPECT_EQ(facts.msaa.*f.mask, 0b111u) << f.name;
        for (uint32_t n : {1u, 2u, 4u}) EXPECT_EQ(msaaRefusal(facts, desc(f, n)), "") << f.name << " at " << n;
        const std::string at8 = msaaRefusal(facts, desc(f, 8));
        EXPECT_TRUE(has(at8, std::string("DeviceFacts::msaa.") + f.name + " lacks 8x")) << at8;
    }
    EXPECT_TRUE(facts.msaa.standardSampleLocations);
    // What a tile kernel reads, in tile memory alone or with memory to go to, where the class has such kernels.
    for (const auto& [format, name] : {std::pair{Format::RGBA32Uint, "transientTargetRGBA32Uint"}, {Format::RGBA8UnormSrgb, "transientTargetRGBA8UnormSrgb"}})
        for (const uint32_t usage : {uint32_t(kTexColorTarget), kTexColorTarget | kTexTransient}) {
            const std::string why = msaaRefusal(facts, desc(format, usage));
            if (GetParam() == DeviceClass::AppleTile) EXPECT_EQ(why, "") << name;
            else EXPECT_TRUE(has(why, std::string("DeviceFacts::msaa.") + name + " lacks 4x")) << why;
        }
    // The memoryless depth-only target (the view's extent on apple_tile) is the depth-only fact's.
    EXPECT_EQ(msaaRefusal(facts, desc(Format::Depth32Float, kTexDepthTarget | kTexTransient)), "");
}

TEST_P(Msaa, EachFactClearedAloneRefusesExactlyItsCreationByName) {
    for (const Fact& cleared : kFacts) {
        const DeviceFacts facts = without(GetParam(), cleared);
        for (const Fact& f : kFacts) {
            const std::string why = msaaRefusal(facts, desc(f));
            if (&f != &cleared) {
                EXPECT_EQ(why, "") << "clearing " << cleared.name << " refused " << f.name;
                continue;
            }
            // The count asked, the format, the use, and the fact that denied it.
            EXPECT_TRUE(has(why, std::string("a 4x ") + (f.format == Format::Depth32Float   ? "Depth32Float"
                                                         : f.format == Format::RGBA16Float ? "RGBA16Float"
                                                                                           : "R32Uint")))
                << why;
            EXPECT_TRUE(has(why, f.usage & kTexSampled ? "target, sampled" : "used as depth target")) << why;
            EXPECT_TRUE(has(why, std::string("DeviceFacts::msaa.") + f.name + " lacks 4x")) << why;
            // Its other counts stand.
            EXPECT_EQ(msaaRefusal(facts, desc(f, 2)), "") << f.name;
        }
    }
}

TEST_P(Msaa, AFormatOrUseNoFactStatesIsRefusedByNameNotByDefault) {
    const DeviceFacts facts = trace::factsFor(GetParam());
    struct Unstated {
        Format format;
        uint32_t usage;
        const char* asked;
    } const unstated[] = {
        {Format::RGBA8Unorm, kTexColorTarget | kTexSampled, "a 4x RGBA8Unorm texture used as colour target, sampled"},
        {Format::R32Float, kTexColorTarget | kTexSampled, "a 4x R32Float texture used as colour target, sampled"},
        // A use that is a part of a stated one, or more than one, is not stated either.
        {Format::RGBA16Float, kTexColorTarget, "a 4x RGBA16Float texture used as colour target"},
        {Format::R32Uint, kTexSampled, "a 4x R32Uint texture used as sampled"},
        {Format::RGBA16Float, kTexColorTarget | kTexSampled | kTexStorage,
         "a 4x RGBA16Float texture used as colour target, sampled, storage"},
        {Format::R32Uint, kTexColorTarget | kTexSampled | kTexTransient,
         "a 4x R32Uint texture used as colour target, sampled, transient"},
        {Format::Depth32Float, kTexDepthTarget | kTexSampled | kTexCopySrc,
         "a 4x Depth32Float texture used as depth target, sampled, copy source"},
        {Format::Depth32Float, kTexDepthTarget | kTexSampled | kTexTransient,
         "a 4x Depth32Float texture used as depth target, sampled, transient"},
    };
    for (const Unstated& u : unstated) {
        const std::string why = msaaRefusal(facts, desc(u.format, u.usage));
        EXPECT_EQ(why, std::string(u.asked) + ": no fact of DeviceFacts::msaa states it");
        EXPECT_EQ(msaaRefusal(facts, desc(u.format, u.usage, 1)), "") << "a single-sampled texture is no fact's";
    }
    // A count that is no power of two is in no mask.
    const std::string three = msaaRefusal(facts, desc(kFacts[1], 3));
    EXPECT_TRUE(has(three, "a 3x RGBA16Float") && has(three, "sampledTargetRGBA16Float lacks 3x")) << three;
    EXPECT_EQ(msaaRefusal(facts, desc(kFacts[1], 0)), "") << "samples 0 is one sample, as TextureDesc's makers read it";
}

TEST_P(Msaa, StandardLocationsRefuseNoCreation) {
    DeviceFacts facts = trace::factsFor(GetParam());
    facts.msaa.standardSampleLocations = false;
    for (const Fact& f : kFacts) EXPECT_EQ(msaaRefusal(facts, desc(f)), "") << f.name;
}

TEST_P(Msaa, AColourOnlyDeviceRefusesEveryMultisampledCreation) {
    const DeviceFacts facts = colourOnly(GetParam());
    ASSERT_TRUE(facts.sampleCounts & 4);
    for (const Fact& f : kFacts) {
        const std::string why = msaaRefusal(facts, desc(f));
        EXPECT_TRUE(has(why, std::string("DeviceFacts::msaa.") + f.name + " lacks 4x")) << why;
    }
}

// ---- The device -----------------------------------------------------------------------------------------------------

struct Device1 {
    std::unique_ptr<TraceDevice> t;
    explicit Device1(DeviceClass c, const DeviceFacts& facts) {
        DeviceOptions o;
        o.budgets.frame = o.budgets.resident = o.budgets.derived = o.budgets.surface = uint64_t(16) << 20;
        t = TraceDevice::create(c, facts, o);
    }
    ~Device1() { t->completeAll(); }
    Device& d() { return t->device(); }
};

// The view's shape (cpp/render/view3d's plan), reduced: the opaque pass draws colour, draw id and depth; the build pass
// reads them and draws into the depth-only extent; a compute pass reads the three. The extent is memoryless on
// apple_tile.
struct ViewGraph {
    PassGraph g;
    GraphLabels labels;
};
ViewGraph viewGraph(DeviceClass c) {
    Builder b;
    auto tex = [&](const Fact& f, uint32_t extra = 0) {
        const uint32_t s = b.texture(f.usage | extra, f.format, 4, 4);
        b.slot(s).texture.samples = 4;
        return s;
    };
    const uint32_t extent = tex(kFacts[0], c == DeviceClass::AppleTile ? kTexTransient : 0);
    const uint32_t color = tex(kFacts[1]), draw = tex(kFacts[2]), depth = tex(kFacts[3]);
    const uint32_t out = b.scratch();
    b.render({{color, W, kStageColorTarget}, {draw, W, kStageColorTarget}, {depth, W, kStageDepthTarget}});
    b.render({{color, R, kStageFragment}, {draw, R, kStageFragment}, {depth, R, kStageFragment},
              {extent, W, kStageDepthTarget}});
    b.compute({{color, R, kStageCompute}, {draw, R, kStageCompute}, {depth, R, kStageCompute}, {out, W, kStageCompute}});
    ViewGraph v{b.build(), {}};
    v.labels.slots = {"extent", "color", "draw", "depth", "out"};
    v.labels.passes = {"opaque", "build", "resolve"};
    return v;
}

std::shared_ptr<Recording> recordView(Device1& dev, const ViewGraph& v) {
    Admission a = dev.d().admit(dev.d().frameBudget(), dev.d().need(v.g));
    EXPECT_TRUE(a.frame) << a.what;
    if (!a.frame) return nullptr;
    auto r = dev.d().record(a.frame, v.g, {}, v.labels);
    a.frame->release();
    return r;
}

TEST_P(Msaa, AGraphOfTheViewsTexturesRecordsWhereEveryFactHolds) {
    const ViewGraph v = viewGraph(GetParam());
    ASSERT_EQ(validate(v.g, v.labels), "");
    for (const DeviceFacts& facts : {trace::factsFor(GetParam()), [&] {
             DeviceFacts f = trace::factsFor(GetParam());
             f.msaa.standardSampleLocations = false;  // no creation depends on positions
             return f;
         }()}) {
        Device1 dev(GetParam(), facts);
        auto r = recordView(dev, v);
        ASSERT_TRUE(r);
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        EXPECT_EQ(dev.d().errorCount(), 0u);
    }
}

TEST_P(Msaa, ARecordingRefusesTheSlotOfTheOneClearedFactByName) {
    const ViewGraph v = viewGraph(GetParam());
    for (const Fact& f : kFacts) {
        Device1 dev(GetParam(), without(GetParam(), f));
        auto r = recordView(dev, v);
        ASSERT_TRUE(r);
        EXPECT_EQ(r->state(), RecordingState::Refused) << f.name;
        EXPECT_EQ(r->lists(), 0u) << "refused at record, before any memory is bound";
        const std::string why = r->refusal();
        EXPECT_TRUE(has(why, std::string("slot '") + f.slot + "': a 4x ")) << why;
        EXPECT_TRUE(has(why, std::string("DeviceFacts::msaa.") + f.name + " lacks 4x")) << why;
        EXPECT_EQ(dev.d().errorCount(), 1u) << "a counted error (LayerRule::Record)";
    }
}

TEST_P(Msaa, ARecordingOnAColourOnlyDeviceIsRefusedByName) {
    Device1 dev(GetParam(), colourOnly(GetParam()));
    auto r = recordView(dev, viewGraph(GetParam()));
    ASSERT_TRUE(r);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_TRUE(has(r->refusal(), "slot 'extent': a 4x Depth32Float") &&
                has(r->refusal(), "DeviceFacts::msaa.targetDepth32Float lacks 4x"))
        << r->refusal();
}

// A growth for a graph the device cannot record is refused at once, charging nothing, waiting for nothing and calling
// nothing (record names the slot and the fact): where it is short of room, where a wait would be its answer, and where
// it is short of none.
TEST_P(Msaa, AGrowthForAGraphOfTheOneClearedFactIsRefusedAtOnce) {
    const ViewGraph v = viewGraph(GetParam());
    for (const Fact& f : kFacts) {
        SCOPED_TRACE(f.name);
        Device1 dev(GetParam(), without(GetParam(), f));
        Budget& b = dev.d().frameBudget();
        const auto refused = [&](Frame& frame) {
            int called = 0;
            const uint64_t used = b.used(), reserved = frame.reserved();
            EXPECT_EQ(frame.grow(v.g, [&](bool, const std::string&) { ++called; }), Grow::Refused);
            EXPECT_EQ(called, 0) << "a refusal at once calls nothing back";
            EXPECT_EQ(b.used(), used);
            EXPECT_EQ(frame.reserved(), reserved);
        };
        Reservation small;
        small.scratch = 256;
        auto frame = dev.d().admit(b, small).frame;
        ASSERT_TRUE(frame);
        ASSERT_GT(frame->shortfall(v.g), 0u);
        refused(*frame);
        const uint64_t limit = b.limit();
        b.setLimit(b.used() + frame->shortfall(v.g));
        auto filler = dev.d().admit(b, small).frame;  // no room now, though the growth could fit once it is gone
        ASSERT_TRUE(filler);
        refused(*frame);
        filler->release();
        b.setLimit(limit);
        auto whole = dev.d().admit(b, dev.d().need(v.g)).frame;
        ASSERT_TRUE(whole);
        ASSERT_EQ(whole->shortfall(v.g), 0u);
        refused(*whole);
        whole->release(), frame->release();
        EXPECT_EQ(dev.d().errorCount(), 0u) << "refused to the caller alone";
    }
    Device1 all(GetParam(), trace::factsFor(GetParam()));
    Reservation small;
    small.scratch = 256;
    auto frame = all.d().admit(all.d().frameBudget(), small).frame;
    ASSERT_TRUE(frame);
    EXPECT_EQ(frame->grow(v.g, {}), Grow::Granted) << "every fact holds";
    frame->release();
}

TEST_P(Msaa, AResidentTextureAProductAndASurfaceAreRefusedByNameWhereMade) {
    for (const Fact& f : kFacts) {
        Device1 dev(GetParam(), without(GetParam(), f));
        const std::string fact = std::string("DeviceFacts::msaa.") + f.name + " lacks 4x";

        auto range = dev.d().allocateTexture(dev.d().residentBudget(), desc(f), "resident");
        EXPECT_EQ(range->state(), RangeState::Refused) << f.name;
        EXPECT_TRUE(has(range->refusal(), "texture 'resident': a 4x ") && has(range->refusal(), fact))
            << range->refusal();

        ComponentDesc c;
        c.kind = SlotKind::Texture, c.texture = desc(f), c.label = "image";
        auto p = dev.d().product(dev.d().derivedBudget(), {c}, "product");
        EXPECT_EQ(p->state(), ProductState::Refused) << f.name;
        EXPECT_TRUE(has(p->refusal(), "component 'image': a 4x ") && has(p->refusal(), fact)) << p->refusal();

        PlaneDesc plane;
        plane.kind = SlotKind::Texture, plane.texture = desc(f);
        const uint64_t before = dev.d().errorCount();
        const detail::SurfaceAnswer sa = dev.t->surface({plane}, "surface");
        EXPECT_EQ(sa.surface, nullptr) << f.name;
        EXPECT_TRUE(sa.refused.never()) << "nothing to wait for";
        const std::string& why = sa.what;
        EXPECT_TRUE(has(why, "surface 'surface' plane 0: a 4x ") && has(why, fact)) << why;
        EXPECT_EQ(dev.d().errorCount(), before) << "told to its caller, raised against nothing";

        // What the facts state is made: the other three.
        for (const Fact& o : kFacts)
            if (&o != &f)
                EXPECT_EQ(dev.d().allocateTexture(dev.d().residentBudget(), desc(o), "other")->state(),
                          RangeState::Allocated)
                    << o.name << " with " << f.name << " cleared";
    }
}

// Each fact states one level of one layer: a stated use with a mip chain or an array is refused by name, before any
// driver sees it (Vulkan has no multisampled mip chain).
TEST_P(Msaa, AMultisampledMipChainOrArrayIsRefusedByName) {
    const DeviceFacts facts = trace::factsFor(GetParam());
    for (const Fact& f : kFacts) {
        TextureDesc levels = desc(f), layers = desc(f);
        levels.levels = 2, layers.layers = 3;
        const std::string a = msaaRefusal(facts, levels), b = msaaRefusal(facts, layers);
        EXPECT_TRUE(has(a, "of 2 levels and 1 layers: DeviceFacts::msaa." + std::string(f.name) +
                               " states one level of one layer"))
            << a;
        EXPECT_TRUE(has(b, "of 1 levels and 3 layers: DeviceFacts::msaa." + std::string(f.name))) << b;
        levels.samples = layers.samples = 1;
        EXPECT_EQ(msaaRefusal(facts, levels), "") << "one sample: no fact's";
        EXPECT_EQ(msaaRefusal(facts, layers), "");
    }
    // At record, a frame-local slot of one.
    Device1 dev(GetParam(), facts);
    ViewGraph v = viewGraph(GetParam());
    v.g.slots[1].texture.levels = 2;  // "color"
    auto r = recordView(dev, v);
    ASSERT_TRUE(r);
    EXPECT_EQ(r->state(), RecordingState::Refused);
    EXPECT_TRUE(has(r->refusal(), "slot 'color': a 4x RGBA16Float") && has(r->refusal(), "of 2 levels"))
        << r->refusal();
}

// A surface refused for its plane is told to its caller and raises nothing: work in flight is no part of it.
TEST_P(Msaa, ASurfaceRefusedForItsPlaneLeavesWorkInFlightAlone) {
    Device1 dev(GetParam(), without(GetParam(), kFacts[1]));
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    const PassGraph g = b.build();
    Admission a = dev.d().admit(dev.d().frameBudget(), dev.d().need(g));
    ASSERT_TRUE(a.frame) << a.what;
    auto r = dev.d().record(a.frame, g);
    ASSERT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    PassEncoder* e = r->list(0)->compute(0);
    ASSERT_TRUE(e);
    e->end();
    ASSERT_TRUE(r->list(0)->end());
    const SegmentRef ref{r, 0};
    const Serial serial = dev.d().submit({&ref, 1});
    ASSERT_NE(serial, 0u);
    a.frame->release();

    PlaneDesc plane;
    plane.kind = SlotKind::Texture, plane.texture = desc(kFacts[1]);
    const detail::SurfaceAnswer sa = dev.t->surface({plane}, "unstated");
    EXPECT_EQ(sa.surface, nullptr);
    EXPECT_TRUE(has(sa.what, "sampledTargetRGBA16Float lacks 4x")) << sa.what;

    ASSERT_TRUE(dev.t->complete(serial));
    const Completion c = dev.d().wait(serial);
    EXPECT_EQ(c.outcome, Outcome::Completed);
    EXPECT_TRUE(c.incidents.empty());
    EXPECT_EQ(dev.d().errorCount(), 0u);
}

// A slot may bind a surface's plane for part of the plane's usage: the plane was checked as it was made, with its own
// usage, and the slot's narrower one is no creation.
TEST_P(Msaa, ASlotBindsAStatedPlaneForPartOfItsUsage) {
    Device1 dev(GetParam(), trace::factsFor(GetParam()));
    PlaneDesc plane;
    plane.kind = SlotKind::Texture, plane.texture = desc(kFacts[1]);  // 4x RGBA16Float, colour target and sampled
    auto surface = dev.t->surface({plane}, "planes").surface;
    ASSERT_TRUE(surface) << "a stated plane was refused";
    Builder b;
    SlotDecl sd;
    sd.own = Ownership::EncoderSurface, sd.kind = SlotKind::Texture, sd.texture = plane.texture;
    sd.texture.usage = kTexColorTarget;  // a part of the plane's usage, which msaaRefusal alone does not state
    ASSERT_NE(msaaRefusal(dev.d().facts(), sd.texture), "");
    const uint32_t slot = b.add(sd);
    b.render({{slot, W, kStageColorTarget}});
    b.handOff({slot});
    const PassGraph g = b.build();
    ASSERT_EQ(validate(g), "");
    Reservation need = dev.d().need(g);
    need.surfaces = {surface};
    Admission a = dev.d().admit(dev.d().frameBudget(), need);
    ASSERT_TRUE(a.frame) << a.what;
    auto r = dev.d().record(a.frame, g, Bindings{{{nullptr, 0, surface, 0}}});
    EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
    a.frame->release();
}

}  // namespace
}  // namespace palladion::gpu
