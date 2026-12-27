// The stated direction of DeviceFacts::msaa (device_class.h), under the executor's validation: every creation a fact
// states, at every count it states above one, is made, drawn into, and one sample of it loaded back (where a shader may
// read it) or seen through a draw it decided (the depth-only target, which no shader reads). A fact that says yes for a
// creation the device cannot make or use fails here; the denying direction is on the trace devices
// (tests/msaa_test.cpp). Each run prints the facts.
#include "battery.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace palladion::gpu::battery {
namespace {

namespace shaders = palladion::gpu::battery;  // the generated modules' namespace

struct MsaaPush {
    uint64_t dst = 0;
    float r = 0, g = 0, b = 0, a = 0;
    float z = 0;
    uint32_t id = 0, sample = 0, pad = 0;
    uint64_t color = 0, draw = 0, depth = 0;
};
static_assert(sizeof(MsaaPush) == push::msaa::gMsaa::size && alignof(MsaaPush) == push::msaa::gMsaa::alignment);
static_assert(offsetof(MsaaPush, z) == push::msaa::gMsaa::offset::z &&
              offsetof(MsaaPush, sample) == push::msaa::gMsaa::offset::sample &&
              offsetof(MsaaPush, color) == push::msaa::gMsaa::offset::color &&
              offsetof(MsaaPush, depth) == push::msaa::gMsaa::offset::depth);

constexpr uint32_t kSide = 4;  // every target is 4 x 4; the loads read pixel (1, 1)
constexpr float kValue[4] = {0.25f, 0.5f, 0.75f, 1.0f}, kOther[4] = {0.125f, 0.375f, 0.625f, 0.875f};

uint32_t bits(float f) {
    uint32_t u;
    std::memcpy(&u, &f, 4);
    return u;
}

std::shared_ptr<Pipeline> pipeline(Device& d, uint32_t samples, const char* fs, Format color, Format depth,
                                   CompareOp cmp = CompareOp::Always) {
    RenderPipelineDesc r;
    r.module = shaders::msaa(), r.vertex = "vsAt", r.fragment = fs ? fs : "", r.samples = samples;
    r.label = std::string("msaa.") + (fs ? fs : "depth") + "." + std::to_string(samples);
    if (color != Format::Undefined) r.colors.push_back({color});
    r.depth = depth, r.depthCompare = cmp, r.depthWrite = depth != Format::Undefined;
    auto p = d.renderPipeline(r);
    EXPECT_TRUE(p) << "render pipeline " << r.label;
    return p;
}

// The counts above one a mask states.
std::vector<uint32_t> countsOf(uint32_t mask) {
    std::vector<uint32_t> out;
    for (uint32_t n = 2; n && n <= 64; n <<= 1)
        if (mask & n) out.push_back(n);
    return out;
}

TextureDesc ms(Format f, uint32_t usage, uint32_t n) {
    TextureDesc t;
    t.format = f, t.width = t.height = kSide, t.usage = usage, t.samples = n;
    return t;
}

// A target that a shader also reads: drawn with `value` (or depth 0.5), then sample n - 1 of pixel (1, 1) loaded.
// The loaded words, or empty on a refusal (with a failure).
std::vector<uint32_t> drawAndLoad(Device& d, Format f, uint32_t n) {
    Kernels k(d);
    const bool depth = f == Format::Depth32Float;
    auto draw = depth ? pipeline(d, n, nullptr, Format::Undefined, f)
                      : pipeline(d, n, f == Format::R32Uint ? "fsDraw" : "fsColor", f, Format::Undefined);
    auto load = k.compute(shaders::msaa(), depth ? "csLoadDepth" : f == Format::R32Uint ? "csLoadDraw" : "csLoadColor");
    if (!draw || !load) return {};
    Builder b;
    const uint32_t T = b.add([&] {
        SlotDecl s;
        s.kind = SlotKind::Texture, s.key = 1;
        s.texture = ms(f, (depth ? kTexDepthTarget : kTexColorTarget) | kTexSampled, n);
        return s;
    }());
    const uint32_t RB = b.readback(16, 2);
    b.render({{T, W, depth ? kStageDepthTarget : kStageColorTarget}});
    b.compute({{T, R, kStageCompute}, {RB, W, kStageCompute}});
    const PassGraph g = b.build();
    EXPECT_EQ(msaaRefusal(d.facts(), g.slots[T].texture), "") << "the facts state it";
    auto out = runGraph(d, g,
                        [&](List& l, uint32_t p, Frame&) {
                            MsaaPush push;
                            std::memcpy(&push.r, kValue, sizeof kValue);
                            push.z = 0.5f, push.id = 0xAB00u + n, push.sample = n - 1;
                            if (p == 0) {
                                Attachment a;
                                a.clearDepth = 1.0f;
                                PassEncoder* e = l.render(p, {&a, 1});
                                if (!e) return false;
                                e->draw(draw.get(), &push, sizeof push, 3);
                                e->end();
                                return true;
                            }
                            PassEncoder* e = l.compute(p);
                            if (!e) return false;
                            push.dst = e->address(1);
                            (depth ? push.depth : f == Format::R32Uint ? push.draw : push.color) = e->handle(0);
                            e->dispatch(load.get(), &push, sizeof push, 1);
                            e->end();
                            return true;
                        },
                        {RB});
    return out.size() == 1 ? words(out[0]) : std::vector<uint32_t>{};
}

// The depth-only target (as the view's extent; memoryless when asked, apple_tile's transient placement), with an
// RGBA16Float target beside it at the same count: a draw at depth 0.5 passes the cleared 1.0 and writes kValue, a
// second at 0.75 fails against the first's depth and writes nothing, so the colour sample loaded back holds kValue only
// if the depth target kept the first draw's depth. The loaded words, or empty.
std::vector<uint32_t> depthDecides(Device& d, uint32_t n, bool seen, bool memoryless) {
    Builder b;
    auto slot = [&](uint32_t key, TextureDesc t) {
        SlotDecl s;
        s.kind = SlotKind::Texture, s.key = key, s.texture = t;
        return b.add(s);
    };
    const uint32_t E = slot(1, ms(Format::Depth32Float, kTexDepthTarget | (memoryless ? kTexTransient : 0u), n));
    EXPECT_EQ(msaaRefusal(d.facts(), b.g.slots[E].texture), "") << "the facts state it";
    if (!seen) {
        // Drawn into alone: one word written by the pass's completion stands for "made and drawn".
        auto draw = pipeline(d, n, nullptr, Format::Undefined, Format::Depth32Float, CompareOp::Less);
        if (!draw) return {};
        b.render({{E, W, kStageDepthTarget}});
        const PassGraph g = b.build();
        Completion c;
        c.outcome = Outcome::Failed;  // until the run's last submission says otherwise
        RunOptions o;
        o.last = &c;
        runGraph(d, g,
                 [&](List& l, uint32_t p, Frame&) {
                     Attachment a;
                     a.clearDepth = 1.0f;
                     PassEncoder* e = l.render(p, {&a, 1});
                     if (!e) return false;
                     MsaaPush push;
                     push.z = 0.5f;
                     e->draw(draw.get(), &push, sizeof push, 3);
                     e->end();
                     return true;
                 },
                 {}, o);
        return c.outcome == Outcome::Completed ? std::vector<uint32_t>{1} : std::vector<uint32_t>{};
    }
    Kernels k(d);
    auto draw = pipeline(d, n, "fsColor", Format::RGBA16Float, Format::Depth32Float, CompareOp::Less);
    auto load = k.compute(shaders::msaa(), "csLoadColor");
    if (!draw || !load) return {};
    const uint32_t C = slot(2, ms(Format::RGBA16Float, kTexColorTarget | kTexSampled, n));
    const uint32_t RB = b.readback(16, 3);
    b.render({{C, W, kStageColorTarget}, {E, W, kStageDepthTarget}});
    b.compute({{C, R, kStageCompute}, {RB, W, kStageCompute}});
    const PassGraph g = b.build();
    auto out = runGraph(d, g,
                        [&](List& l, uint32_t p, Frame&) {
                            MsaaPush push;
                            push.sample = n - 1;
                            if (p == 0) {
                                Attachment at[2];
                                at[0].use = 0, at[1].use = 1, at[1].clearDepth = 1.0f;
                                PassEncoder* e = l.render(p, {at, 2});
                                if (!e) return false;
                                std::memcpy(&push.r, kValue, sizeof kValue);
                                push.z = 0.5f;
                                e->draw(draw.get(), &push, sizeof push, 3);
                                std::memcpy(&push.r, kOther, sizeof kOther);
                                push.z = 0.75f;
                                e->draw(draw.get(), &push, sizeof push, 3);
                                e->end();
                                return true;
                            }
                            PassEncoder* e = l.compute(p);
                            if (!e) return false;
                            push.dst = e->address(1), push.color = e->handle(0);
                            e->dispatch(load.get(), &push, sizeof push, 1);
                            e->end();
                            return true;
                        },
                        {RB});
    return out.size() == 1 ? words(out[0]) : std::vector<uint32_t>{};
}

std::string facts(const MsaaFacts& m) {
    char b[256];
    std::snprintf(b, sizeof b,
                  "targetDepth32Float %#x, sampledTargetRGBA16Float %#x, sampledTargetR32Uint %#x, "
                  "sampledTargetDepth32Float %#x, standardSampleLocations %s",
                  m.targetDepth32Float, m.sampledTargetRGBA16Float, m.sampledTargetR32Uint, m.sampledTargetDepth32Float,
                  m.standardSampleLocations ? "true" : "false");
    return b;
}

TEST(Msaa, EveryStatedCreationIsMadeDrawnAndReadAtEveryStatedCount) {
    PLD_GPU_OPEN(d, testkit::options());
    const MsaaFacts& m = d->facts().msaa;
    std::printf("[gpu-battery] %s: msaa: %s\n", testkit::executor().c_str(), facts(m).c_str());
    const bool values = testkit::runsKernels(*d);
    const std::vector<uint32_t> want = {bits(kValue[0]), bits(kValue[1]), bits(kValue[2]), bits(kValue[3])};
    uint32_t made = 0;
    for (uint32_t n : countsOf(m.sampledTargetRGBA16Float)) {
        const auto v = drawAndLoad(*d, Format::RGBA16Float, n);
        ASSERT_EQ(v.size(), 4u) << "sampledTargetRGBA16Float at " << n << "x";
        if (values) EXPECT_EQ(v, want) << "sampledTargetRGBA16Float at " << n << "x";
        ++made;
    }
    for (uint32_t n : countsOf(m.sampledTargetR32Uint)) {
        const auto v = drawAndLoad(*d, Format::R32Uint, n);
        ASSERT_EQ(v.size(), 4u) << "sampledTargetR32Uint at " << n << "x";
        if (values) EXPECT_EQ(v[0], 0xAB00u + n) << "sampledTargetR32Uint at " << n << "x";
        ++made;
    }
    for (uint32_t n : countsOf(m.sampledTargetDepth32Float)) {
        const auto v = drawAndLoad(*d, Format::Depth32Float, n);
        ASSERT_EQ(v.size(), 4u) << "sampledTargetDepth32Float at " << n << "x";
        if (values) EXPECT_EQ(v[0], bits(0.5f)) << "sampledTargetDepth32Float at " << n << "x";
        ++made;
    }
    // The depth-only fact states both placements on apple_tile, private memory and memoryless (kTexTransient); on
    // vulkan_core a transient texture is ordinary memory, the same image.
    const bool apple = d->deviceClass() == DeviceClass::AppleTile;
    for (uint32_t n : countsOf(m.targetDepth32Float))
        for (bool memoryless : apple ? std::vector<bool>{true, false} : std::vector<bool>{false}) {
            const char* placed = memoryless ? ", memoryless" : "";
            // Seen through an RGBA16Float target at the same count; where the facts state none at that count, the
            // target is made and drawn into alone, and validation is what sees it.
            const auto v = depthDecides(*d, n, (m.sampledTargetRGBA16Float & n) != 0, memoryless);
            if (!(m.sampledTargetRGBA16Float & n)) {
                ASSERT_FALSE(v.empty()) << "targetDepth32Float at " << n << "x" << placed << ", drawn alone";
            } else {
                ASSERT_EQ(v.size(), 4u) << "targetDepth32Float at " << n << "x" << placed;
                if (values)
                    EXPECT_EQ(v, want) << "targetDepth32Float at " << n << "x" << placed
                                       << ": the second draw passed the depth test";
            }
            ++made;
        }
    // Facts that state no 4x are facts, not failures here: the view refuses such a device by name when its preset is
    // resolved. Printed, so a run's line says which.
    std::printf("[gpu-battery] %s: msaa: %u creations made, drawn and read; 4x for the view: %s\n",
                testkit::executor().c_str(), made,
                (m.targetDepth32Float & m.sampledTargetRGBA16Float & m.sampledTargetR32Uint & m.sampledTargetDepth32Float &
                 4u) && m.standardSampleLocations
                    ? "all"
                    : "not all");
    EXPECT_TRUE(testkit::noErrors(*d));
}

// A pass that compares with a depth it only reads (Attachment's Read) draws what is not behind it, moved by its pipeline's bias, and
// leaves the depth as it was: the first pass draws 0.5, the second three times over it, reversed, and at the end the depth is loaded.
TEST(Msaa, ADepthThatAPassReadsDecidesAndIsKept) {
    PLD_GPU_OPEN(d, testkit::options());
    const MsaaFacts& m = d->facts().msaa;
    constexpr uint32_t n = 4;
    if (!(m.sampledTargetDepth32Float & m.sampledTargetRGBA16Float & n)) GTEST_SKIP() << "no such targets at 4x";
    Kernels k(*d);
    auto first = pipeline(*d, n, nullptr, Format::Undefined, Format::Depth32Float);
    const auto over = [&](float bias) {
        RenderPipelineDesc r;
        r.module = shaders::msaa(), r.vertex = "vsAt", r.fragment = "fsColor", r.samples = n, r.label = "msaa.over";
        r.colors.push_back({Format::RGBA16Float});
        r.depth = Format::Depth32Float, r.depthCompare = CompareOp::GreaterEqual, r.depthBias = bias;
        return d->renderPipeline(r);
    };
    auto plain = over(0), biased = over(16);
    auto loadColor = k.compute(shaders::msaa(), "csLoadColor"), loadDepth = k.compute(shaders::msaa(), "csLoadDepth");
    ASSERT_TRUE(first && plain && biased && loadColor && loadDepth);
    const float below = std::nextafter(0.5f, 0.0f);
    struct Case {
        const char* name;
        Pipeline* with;
        float z;
        bool drawn;
    };
    for (const Case& x : {Case{"behind", plain.get(), 0.25f, false}, Case{"at it", plain.get(), 0.5f, true}, Case{"a last place behind", plain.get(), below, false},
                          Case{"a last place behind, moved", biased.get(), below, true}, Case{"behind, moved", biased.get(), 0.25f, false}}) {
        SCOPED_TRACE(x.name);
        Builder b;
        const auto slot = [&](uint32_t key, Format f, uint32_t usage) {
            SlotDecl s;
            s.kind = SlotKind::Texture, s.key = key, s.texture = ms(f, usage | kTexSampled, n);
            return b.add(s);
        };
        const uint32_t D = slot(1, Format::Depth32Float, kTexDepthTarget), C = slot(2, Format::RGBA16Float, kTexColorTarget);
        const uint32_t RB = b.readback(16, 3), RD = b.readback(16, 4);
        b.render({{D, W, kStageDepthTarget}});
        b.render({{C, W, kStageColorTarget}, {D, R, kStageDepthTarget | kStageFragment}});
        b.compute({{C, R, kStageCompute}, {RB, W, kStageCompute}});
        b.compute({{D, R, kStageCompute}, {RD, W, kStageCompute}});
        const PassGraph g = b.build();
        const auto out = runGraph(*d, g,
                                  [&](List& l, uint32_t p, Frame&) {
                                      MsaaPush push;
                                      push.sample = n - 1;
                                      std::memcpy(&push.r, kValue, sizeof kValue);
                                      if (p < 2) {
                                          Attachment at[2];
                                          if (p == 1) at[1].use = 1, at[1].load = true, at[1].store = false;
                                          PassEncoder* e = l.render(p, {at, p + 1});
                                          if (!e) return false;
                                          push.z = p ? x.z : 0.5f;
                                          e->draw(p ? x.with : first.get(), &push, sizeof push, 3);
                                          e->end();
                                          return true;
                                      }
                                      PassEncoder* e = l.compute(p);
                                      if (!e) return false;
                                      push.dst = e->address(1);
                                      (p == 2 ? push.color : push.depth) = e->handle(0);
                                      e->dispatch(p == 2 ? loadColor.get() : loadDepth.get(), &push, sizeof push, 1);
                                      e->end();
                                      return true;
                                  },
                                  {RB, RD});
        ASSERT_EQ(out.size(), 2u);
        if (!testkit::runsKernels(*d)) continue;
        EXPECT_EQ(words(out[0])[0], bits(x.drawn ? kValue[0] : 0.0f));
        EXPECT_EQ(words(out[1])[0], bits(0.5f)) << "the depth";
    }
    EXPECT_TRUE(testkit::noErrors(*d));
}

// vsAt's corners go counterclockwise, so it shows its front. What one pass leaves out, the next one draws.
TEST(Msaa, FacesAreLeftOutAsThePassSays) {
    PLD_GPU_OPEN(d, testkit::options());
    constexpr uint32_t n = 4;
    if (!(d->facts().msaa.sampledTargetRGBA16Float & n)) GTEST_SKIP() << "no such target at 4x";
    Kernels k(*d);
    auto draw = pipeline(*d, n, "fsColor", Format::RGBA16Float, Format::Undefined);
    auto load = k.compute(shaders::msaa(), "csLoadColor");
    ASSERT_TRUE(draw && load);
    Builder b;
    uint32_t color[3], back[3];
    for (uint32_t i = 0; i < 3; ++i) {
        SlotDecl s;
        s.kind = SlotKind::Texture, s.key = 1 + i, s.texture = ms(Format::RGBA16Float, kTexColorTarget | kTexSampled, n);
        color[i] = b.add(s), back[i] = b.readback(16, 4 + i);
        b.render({{color[i], W, kStageColorTarget}});
    }
    for (uint32_t i = 0; i < 3; ++i) b.compute({{color[i], R, kStageCompute}, {back[i], W, kStageCompute}});
    const PassGraph g = b.build();
    const auto out = runGraph(*d, g,
                              [&](List& l, uint32_t p, Frame&) {
                                  MsaaPush push;
                                  push.sample = n - 1;
                                  std::memcpy(&push.r, kValue, sizeof kValue);
                                  const Attachment at[1];
                                  PassEncoder* e = p < 3 ? l.render(p, at) : l.compute(p);
                                  if (!e) return false;
                                  if (p < 3) {
                                      if (p < 2) e->cull(p ? CullFaces::Back : CullFaces::Front);
                                      e->draw(draw.get(), &push, sizeof push, 3);
                                  } else {
                                      push.color = e->handle(0), push.dst = e->address(1);
                                      e->dispatch(load.get(), &push, sizeof push, 1);
                                  }
                                  e->end();
                                  return true;
                              },
                              {back[0], back[1], back[2]});
    ASSERT_EQ(out.size(), 3u);
    if (testkit::runsKernels(*d))
        for (uint32_t i = 0; i < 3; ++i) EXPECT_EQ(words(out[i])[0], bits(i ? kValue[0] : 0.0f)) << "pass " << i;
    EXPECT_TRUE(testkit::noErrors(*d));
}

}  // namespace
}  // namespace palladion::gpu::battery
