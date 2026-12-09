// The interface rules both backends share (src/common.cpp), without a GPU: what a pass may set, what a group may
// hold, which uses a declaration yields (the input of every derived barrier), and the timestamp history.
#include "../src/common.h"

#include <gtest/gtest.h>
#include <unistd.h>

#include <csignal>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace palladion::rhi::detail {
namespace {

struct Tex : TextureBase {
    explicit Tex(TextureDesc d) { desc = d; }
};
struct Buf : Buffer {
    explicit Buf(BufferDesc d) { desc = d; }
};
struct Group : GroupBase {};

TextureDesc tex(const char* label, uint32_t usage, uint32_t samples = 1, Format f = Format::RGBA8Unorm) {
    TextureDesc d;
    d.format = f;
    d.width = 64;
    d.height = 32;
    d.sampleCount = samples;
    d.usage = usage;
    d.label = label;
    return d;
}
BufferDesc buf(const char* label, uint32_t usage, uint64_t size = 256) {
    BufferDesc d;
    d.size = size;
    d.usage = usage;
    d.label = label;
    return d;
}

class Rules : public ::testing::Test {
protected:
    Errors err;
    std::vector<std::string> messages;
    LayoutBase layout;   // binding 0: sampled texture (fragment), 1: storage buffer (fragment+compute)
    Tex color{tex("color", kTexRenderAttachment | kTexCopySrc)};
    Tex image{tex("image", kTexSampled)};
    Buf counts{buf("counts", kBufStorage)};
    Buf verts{buf("verts", kBufVertex)};
    Buf other{buf("other", kBufVertex | kBufIndex)};
    Group group;
    RenderPipelineBase pipe;
    ComputePipelineBase cpipe;

    void SetUp() override {
        err.sink = [this](const char* m) { messages.emplace_back(m); };
        auto info = std::make_shared<LayoutInfo>();
        info->entries = {{0, kStageFragment, BindingType::Texture, false},
                         {1, kStageFragment | kStageCompute, BindingType::StorageBuffer, false}};
        layout.info = info;
        BindGroupEntry e[2];
        e[0].binding = 0;
        e[0].texture = &image;
        e[1].binding = 1;
        e[1].buffer = &counts;
        BindGroupDesc gd;
        gd.layout = &layout;
        gd.entries = e;
        ASSERT_TRUE(fillGroup(err, gd, &group, 64));
        pipe.layouts = {layout.info};
        pipe.vertexStrides = {16};
        pipe.usedGroups = 1;
        cpipe.layouts = {layout.info};
        cpipe.usedGroups = 1;
    }
    RenderPassDesc pass(std::span<const ColorAttachment> c, std::span<BindGroup* const> g, std::span<Buffer* const> v) {
        RenderPassDesc d;
        d.color = c;
        d.bindGroups = g;
        d.vertexBuffers = v;
        d.label = "p";
        return d;
    }
};

TEST_F(Rules, DeclaredPassDrawsWithoutErrors) {
    ColorAttachment c;
    c.texture = &color;
    BindGroup* groups[] = {&group};
    Buffer* vbs[] = {&verts};
    PassRules r;
    r.beginRender(err, pass({&c, 1}, groups, vbs));
    r.setRenderPipeline(err, &pipe);
    EXPECT_TRUE(r.setBindGroup(err, 0, &group));
    EXPECT_TRUE(r.setVertexBuffer(err, 0, &verts, 0));
    EXPECT_TRUE(r.draw(err, false));
    EXPECT_EQ(err.count(), 0u);
}

TEST_F(Rules, UndeclaredGroupAndBuffersAreErrors) {
    ColorAttachment c;
    c.texture = &color;
    Buffer* vbs[] = {&verts};
    PassRules r;
    r.beginRender(err, pass({&c, 1}, {}, vbs));
    r.setRenderPipeline(err, &pipe);
    EXPECT_FALSE(r.setBindGroup(err, 0, &group));
    EXPECT_EQ(err.count(), 1u);
    EXPECT_EQ(messages.back(), "pass 'p': sets bind group 0, which the pass did not declare");
    EXPECT_FALSE(r.setVertexBuffer(err, 0, &other, 0));
    EXPECT_EQ(err.count(), 2u);
    EXPECT_FALSE(r.setIndexBuffer(err, &other, 0));
    EXPECT_EQ(err.count(), 3u);
}

TEST_F(Rules, DrawNeedsEveryGroupAndSlotOfThePipeline) {
    ColorAttachment c;
    c.texture = &color;
    BindGroup* groups[] = {&group};
    Buffer* vbs[] = {&verts};
    PassRules r;
    r.beginRender(err, pass({&c, 1}, groups, vbs));
    EXPECT_FALSE(r.draw(err, false));  // no pipeline
    r.setRenderPipeline(err, &pipe);
    EXPECT_TRUE(r.setVertexBuffer(err, 0, &verts, 0));
    EXPECT_FALSE(r.draw(err, false));  // group 0 unset
    EXPECT_TRUE(r.setBindGroup(err, 0, &group));
    EXPECT_FALSE(r.draw(err, true));  // indexed without an index buffer
    EXPECT_EQ(err.count(), 3u);
    // A new pipeline unbinds the groups.
    r.setRenderPipeline(err, &pipe);
    EXPECT_FALSE(r.draw(err, false));
    // A group no entry point touches need not be set.
    RenderPipelineBase unused = pipe;
    unused.usedGroups = 0;
    r.setRenderPipeline(err, &unused);
    EXPECT_TRUE(r.draw(err, false));
}

TEST_F(Rules, GroupVisibilityMustCoverThePipelines) {
    auto narrow = std::make_shared<LayoutInfo>(*layout.info);
    narrow->entries[1].visibility = kStageCompute;  // the group would hide the fragment stage's write
    Group g;
    g.layout = narrow;
    g.resources = group.resources;
    BindGroup* groups[] = {&g};
    PassRules r;
    r.beginCompute(err, ComputePassDesc{groups, "c"});
    ComputePipelineBase cp;
    cp.layouts = {layout.info};
    r.setComputePipeline(&cp);
    EXPECT_FALSE(r.setBindGroup(err, 0, &g));
    EXPECT_EQ(err.count(), 1u);
}

TEST_F(Rules, TextureIsAnAttachmentOrABindingNeverBoth) {
    Tex both{tex("both", kTexRenderAttachment | kTexSampled)};
    BindGroupEntry e[2];
    e[0].binding = 0;
    e[0].texture = &both;
    e[1].binding = 1;
    e[1].buffer = &counts;
    BindGroupDesc gd;
    gd.layout = &layout;
    gd.entries = e;
    Group g;
    ASSERT_TRUE(fillGroup(err, gd, &g, 64));
    ColorAttachment c;
    c.texture = &both;
    BindGroup* groups[] = {&g};
    PassRules r;
    r.beginRender(err, pass({&c, 1}, groups, {}));
    EXPECT_EQ(err.count(), 1u);
}

TEST_F(Rules, ReadOnlyDepthMayAlsoBeSampled) {
    Tex depth{tex("depth", kTexRenderAttachment | kTexSampled, 1, Format::Depth32Float)};
    BindGroupEntry e[2];
    e[0].binding = 0;
    e[0].texture = &depth;
    e[1].binding = 1;
    e[1].buffer = &counts;
    BindGroupDesc gd;
    gd.layout = &layout;
    gd.entries = e;
    Group g;
    ASSERT_TRUE(fillGroup(err, gd, &g, 64));
    ColorAttachment c;
    c.texture = &color;
    BindGroup* groups[] = {&g};
    RenderPassDesc d = pass({&c, 1}, groups, {});
    d.depth.texture = &depth;
    d.depth.readOnly = true;
    PassRules r;
    r.beginRender(err, d);
    EXPECT_EQ(err.count(), 0u);
    d.depth.readOnly = false;
    r.beginRender(err, d);
    EXPECT_EQ(err.count(), 1u);
}

TEST_F(Rules, ResolveTargetNeedsAMultisampledSourceOfItsFormatAndSize) {
    Tex ms{tex("ms", kTexRenderAttachment, 4)};
    Tex single{tex("single", kTexRenderAttachment)};
    Tex wrong{tex("wrong", kTexRenderAttachment, 1, Format::RGBA16Float)};
    ColorAttachment c;
    c.texture = &ms;
    c.resolveTarget = &single;
    PassRules r;
    r.beginRender(err, pass({&c, 1}, {}, {}));
    EXPECT_EQ(err.count(), 0u);
    c.resolveTarget = &wrong;
    r.beginRender(err, pass({&c, 1}, {}, {}));
    EXPECT_EQ(err.count(), 1u);
    c.texture = &single;
    c.resolveTarget = &single;
    r.beginRender(err, pass({&c, 1}, {}, {}));
    EXPECT_EQ(err.count(), 2u);
}

TEST_F(Rules, GroupsMustMatchTheirLayout) {
    BindGroupEntry e[2];
    e[0].binding = 0;
    e[0].texture = &image;
    e[1].binding = 1;
    e[1].buffer = &verts;  // no storage usage
    BindGroupDesc gd;
    gd.layout = &layout;
    gd.entries = e;
    Group g;
    EXPECT_FALSE(fillGroup(err, gd, &g, 64));
    gd.entries = {e, 1};  // binding 1 missing
    EXPECT_FALSE(fillGroup(err, gd, &g, 64));
    Tex ms{tex("ms", kTexSampled | kTexRenderAttachment, 4)};
    e[0].texture = &ms;  // multisampled into a single-sample binding
    e[1].buffer = &counts;
    gd.entries = e;
    EXPECT_FALSE(fillGroup(err, gd, &g, 64));
    EXPECT_EQ(err.count(), 3u);
}

TEST_F(Rules, DeclarationsYieldTheirUses) {
    Tex depth{tex("depth", kTexRenderAttachment, 1, Format::Depth32Float)};
    ColorAttachment c;
    c.texture = &color;
    c.load = LoadOp::Load;
    BindGroup* groups[] = {&group};
    Buffer* vbs[] = {&verts};
    RenderPassDesc d = pass({&c, 1}, groups, vbs);
    d.depth.texture = &depth;
    std::vector<Use> uses;
    appendRenderPassUses(uses, d);
    ASSERT_EQ(uses.size(), 5u);
    EXPECT_EQ(uses[0].texture, &color);
    EXPECT_TRUE(uses[0].write);
    EXPECT_FALSE(uses[0].discard);
    EXPECT_EQ(uses[0].state, TextureState::ColorAttachment);
    EXPECT_EQ(uses[1].texture, &depth);
    EXPECT_TRUE(uses[1].discard);  // cleared
    EXPECT_EQ(uses[2].texture, &image);
    EXPECT_FALSE(uses[2].write);
    EXPECT_EQ(uses[2].stages, uint32_t(kUseFragmentShader));
    EXPECT_EQ(uses[3].buffer, &counts);
    EXPECT_TRUE(uses[3].write);  // a writable storage buffer is a write
    EXPECT_EQ(uses[3].stages, uint32_t(kUseFragmentShader));  // its compute visibility is not this pass's
    EXPECT_EQ(uses[4].buffer, &verts);
    EXPECT_EQ(uses[4].stages, uint32_t(kUseVertexInput));

    uses.clear();
    appendComputePassUses(uses, ComputePassDesc{groups, "c"});
    ASSERT_EQ(uses.size(), 1u);  // the texture is fragment-only
    EXPECT_EQ(uses[0].buffer, &counts);
    EXPECT_EQ(uses[0].stages, uint32_t(kUseComputeShader));
}

TEST_F(Rules, CopiesAreCheckedAgainstUsageAndBounds) {
    Buf dst{buf("dst", kBufCopyDst | kBufReadback, 256 * 32)};
    EXPECT_TRUE(checkCopyTextureToBuffer(err, &color, &dst, 0, 256));
    EXPECT_FALSE(checkCopyTextureToBuffer(err, &color, &dst, 0, 255));      // not a multiple of 256
    EXPECT_FALSE(checkCopyTextureToBuffer(err, &color, &dst, 256, 256));    // past the end
    EXPECT_FALSE(checkCopyTextureToBuffer(err, &image, &dst, 0, 256));      // no copy-source usage
    Buf src{buf("src", kBufCopySrc | kBufCopyDst)};
    EXPECT_TRUE(checkCopyBufferToBuffer(err, &src, 0, &dst, 0, 256));
    EXPECT_FALSE(checkCopyBufferToBuffer(err, &src, 0, &src, 64, 128));    // overlapping
    EXPECT_TRUE(checkClearBuffer(err, &dst, 4, 8));
    EXPECT_FALSE(checkClearBuffer(err, &dst, 2, 8));
    EXPECT_EQ(err.count(), 5u);
}

// Many uses (a table's first declaration) merge through an index by resource: the same result as the scan, in the
// order each resource first appears, and a texture in two layout classes still reported.
TEST_F(Rules, ManyUsesMergeByResource) {
    std::vector<std::unique_ptr<Buf>> bufs;
    for (int i = 0; i < 40; ++i) bufs.push_back(std::make_unique<Buf>(buf("b", kBufStorage)));
    Tex t{tex("t", kTexSampled | kTexStorage)};
    std::vector<Use> uses;
    for (int pass = 0; pass < 2; ++pass)
        for (auto& b : bufs) {
            Use u;
            u.buffer = b.get();
            u.stages = pass ? kUseFragmentShader : kUseVertexShader;
            u.access = kAccShaderRead;
            uses.push_back(u);
        }
    Use sampled;
    sampled.texture = &t;
    sampled.stages = kUseFragmentShader;
    sampled.state = TextureState::Sampled;
    Use storage = sampled;
    storage.state = TextureState::CopyDst;
    storage.write = true;
    uses.push_back(sampled);
    uses.push_back(storage);
    EXPECT_EQ(mergeUses(uses), &t) << "a texture in two layout classes";
    ASSERT_EQ(uses.size(), 41u);
    for (size_t i = 0; i < 40; ++i) {
        EXPECT_EQ(uses[i].buffer, bufs[i].get());
        EXPECT_EQ(uses[i].stages, uint32_t(kUseVertexShader | kUseFragmentShader));
    }
    EXPECT_TRUE(uses[40].write);
}

TEST_F(Rules, ANullVertexOrIndexBufferIsRefusedAtPassBegin) {
    Buffer* vbs[] = {&verts, nullptr};
    Buffer* ibs[] = {nullptr};
    ColorAttachment ca[1];
    ca[0].texture = &color;
    RenderPassDesc rp;
    rp.color = ca;
    rp.vertexBuffers = vbs;
    rp.indexBuffers = ibs;
    rp.label = "p";
    PassRules rules;
    rules.beginRender(err, rp);
    EXPECT_EQ(err.count(), 2u) << "one null vertex buffer and one null index buffer";
}

TEST_F(Rules, ACopyToABufferStartsAtAWholeTexel) {
    Buf dst{buf("dst", kBufCopyDst | kBufReadback, 512 * 64)};
    Tex half{tex("half", kTexCopySrc, 1, Format::RGBA16Float)};
    Tex r8{tex("r8", kTexCopySrc, 1, Format::R8Unorm)};
    Tex depth{tex("depth", kTexRenderAttachment | kTexCopySrc, 1, Format::Depth32Float)};
    EXPECT_TRUE(checkCopyTextureToBuffer(err, &half, &dst, 8, 512));
    EXPECT_FALSE(checkCopyTextureToBuffer(err, &half, &dst, 4, 512));  // half an 8-byte texel
    EXPECT_TRUE(checkCopyTextureToBuffer(err, &r8, &dst, 1, 256));
    EXPECT_TRUE(checkCopyTextureToBuffer(err, &depth, &dst, 4, 256));
    EXPECT_FALSE(checkCopyTextureToBuffer(err, &depth, &dst, 2, 256));  // depth: multiples of 4
    EXPECT_EQ(err.count(), 2u);
}

TEST_F(Rules, ADepthWritingPipelineIsRefusedInAReadOnlyDepthPass) {
    Tex depth{tex("depth", kTexRenderAttachment, 1, Format::Depth32Float)};
    ColorAttachment c;
    c.texture = &color;
    RenderPassDesc d = pass({&c, 1}, {}, {});
    d.depth.texture = &depth;
    d.depth.readOnly = true;
    RenderPipelineBase writer;
    writer.depthWrite = true;
    PassRules r;
    r.beginRender(err, d);
    EXPECT_FALSE(r.setRenderPipeline(err, &writer));
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_NE(messages[0].find("read-only"), std::string::npos);
    EXPECT_TRUE(r.setRenderPipeline(err, &pipe));  // no depth write
    d.depth.readOnly = false;
    r.beginRender(err, d);
    EXPECT_TRUE(r.setRenderPipeline(err, &writer));
    EXPECT_EQ(err.count(), 1u);
}

TEST_F(Rules, PipelineLayoutsMustCoverWhatTheEntryPointsTouch) {
    BindGroupLayout* layouts[] = {&layout};
    ShaderBindingUse uses[] = {{0, 0, BindingType::Texture, false}, {0, 1, BindingType::StorageBuffer, false}};
    ShaderEntryPoint fs{"fs", kStageFragment, {1, 1, 1}, uses};
    EXPECT_TRUE(checkEntryBindings(err, "p", fs, layouts));
    ShaderEntryPoint cs{"cs", kStageCompute, {1, 1, 1}, std::span<const ShaderBindingUse>(uses, 1)};
    EXPECT_FALSE(checkEntryBindings(err, "p", cs, layouts));  // binding 0 is not visible to compute
    ShaderBindingUse write[] = {{0, 0, BindingType::StorageTexture, false}};
    EXPECT_FALSE(checkEntryBindings(err, "p", {"fs", kStageFragment, {1, 1, 1}, write}, layouts));  // understated
    ShaderBindingUse missing[] = {{1, 0, BindingType::UniformBuffer, false}};
    EXPECT_FALSE(checkEntryBindings(err, "p", {"fs", kStageFragment, {1, 1, 1}, missing}, layouts));  // no group 1
    ShaderBindingUse readOnly[] = {{0, 1, BindingType::StorageBufferReadOnly, false}};
    EXPECT_TRUE(checkEntryBindings(err, "p", {"fs", kStageFragment, {1, 1, 1}, readOnly}, layouts));  // overstated
    EXPECT_EQ(err.count(), 3u);
    EXPECT_NE(messages[0].find("do not make visible to its stage"), std::string::npos) << messages[0];
    EXPECT_NE(messages[1].find("read-only where the shader writes"), std::string::npos) << messages[1];
    EXPECT_NE(messages[2].find("do not have"), std::string::npos) << messages[2];
}

// Slang's Metal output gives an entry function every ParameterBlock of its module, used or not, and Metal needs each
// bound: the layouts must include every group the entry point's Metal code declares, on every backend alike.
TEST_F(Rules, PipelineLayoutsMustIncludeEveryGroupTheMetalCodeDeclares) {
    BindGroupLayout* one[] = {&layout};
    ShaderBindingUse uses[] = {{0, 1, BindingType::StorageBuffer, false}};
    const ShaderEntryPoint cs{"csCount", kStageCompute, {1, 1, 1}, uses, 0b11};  // touches group 0, declares 0 and 1
    EXPECT_FALSE(checkEntryBindings(err, "counting", cs, one));
    BindGroupLayout* gap[] = {&layout, nullptr};
    EXPECT_FALSE(checkEntryBindings(err, "counting", cs, gap));
    BindGroupLayout* both[] = {&layout, &layout};
    EXPECT_TRUE(checkEntryBindings(err, "counting", cs, both));  // any layout at group 1: the entry point touches none of it
    ASSERT_EQ(messages.size(), 2u);
    EXPECT_EQ(messages[0], "pipeline 'counting': entry point csCount declares group 1 in its Metal code, which the "
                           "pipeline's layouts leave out (Metal needs every group its code declares bound, used or not)");
    EXPECT_EQ(messages[1], messages[0]);
    // A module made another way that records no declared groups is checked by its uses alone.
    EXPECT_TRUE(checkEntryBindings(err, "counting", {"csCount", kStageCompute, {1, 1, 1}, uses}, one));
}

TEST_F(Rules, GroupsAndPipelinesOutliveTheirLayoutObject) {
    auto* l = new LayoutBase;
    l->info = layout.info;
    BindGroupEntry e[2];
    e[0].binding = 0;
    e[0].texture = &image;
    e[1].binding = 1;
    e[1].buffer = &counts;
    BindGroupDesc gd;
    gd.layout = l;
    gd.entries = e;
    Group g;
    ASSERT_TRUE(fillGroup(err, gd, &g, 64));
    BindGroupLayout* ls[] = {l};
    RenderPipelineBase p;
    p.layouts = layoutRefs(ls);
    const LayoutInfo* info = l->info.get();
    delete l;
    layout.info.reset();  // only the group and the pipeline hold it now
    EXPECT_EQ(g.layout.get(), info);
    EXPECT_EQ(p.layouts[0].get(), info);
    EXPECT_EQ(g.layout->entries.size(), 2u);
}

TEST_F(Rules, RowStridesAreWholeTexels) {
    Tex wide{tex("wide", kTexCopyDst | kTexCopySrc, 1, Format::RGBA16Float)};  // 8-byte texels, 512-byte rows
    EXPECT_TRUE(checkWriteTexture(err, &wide, 520));
    EXPECT_FALSE(checkWriteTexture(err, &wide, 516));  // half a texel of padding
    EXPECT_FALSE(checkWriteTexture(err, &wide, 504));  // shorter than a row
    EXPECT_EQ(err.count(), 2u);
}

TEST(Spirv, CapabilitiesAreFoundInTheModuleHeader) {
    // Header, OpCapability Shader (1), OpCapability SampleMaskPostDepthCoverage (4447), OpMemoryModel.
    const uint32_t withPdc[] = {0x07230203, 0x00010600, 0, 10, 0, (2u << 16) | 17, 1, (2u << 16) | 17, 4447,
                                (3u << 16) | 14, 0, 1};
    const uint32_t without[] = {0x07230203, 0x00010600, 0, 10, 0, (2u << 16) | 17, 1, (3u << 16) | 14, 0, 1};
    auto bytes = [](auto& w) { return std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(w), sizeof w); };
    EXPECT_TRUE(spirvDeclaresCapability(bytes(withPdc), kSpirvCapPostDepthCoverage));
    EXPECT_FALSE(spirvDeclaresCapability(bytes(without), kSpirvCapPostDepthCoverage));
    EXPECT_FALSE(spirvDeclaresCapability({}, kSpirvCapPostDepthCoverage));
}

TEST(TimestampHistory, KeepsTheLastSubmissionsThatWroteAny) {
    TimestampHistory h;
    for (SubmitSerial s = 1; s <= TimestampHistory::kKeep + 10; ++s) h.add(s, {s * 10, s * 10 + 1});
    uint64_t out[2] = {};
    EXPECT_FALSE(h.read(10, out));  // expired
    ASSERT_TRUE(h.read(11, out));
    EXPECT_EQ(out[0], 110u);
    EXPECT_EQ(out[1], 111u);
    uint64_t three[3];
    EXPECT_FALSE(h.read(12, three));  // only two were written
    EXPECT_TRUE(h.read(9999, {}));    // reading none always succeeds
}

// The watchdogs' stall clock: a long gap between observations keeps the stall already observed and adds none of
// itself, so a stuck serial observed in bursts still reaches the bound.
TEST(StallClock, AGapBetweenObservationsIsDiscountedNotAReset) {
    using namespace std::chrono_literals;
    StallClock c;
    const StallClock::Clock::time_point t0{};
    EXPECT_FALSE(c.observe(7, true, t0, 20s));
    // An observer that polls for 7 s, then is away 3 s (a long callback), again and again, while nothing moves.
    StallClock::Clock::time_point t = t0;
    bool aborted = false;
    for (int round = 0; round < 10 && !aborted; ++round) {
        for (int i = 0; i < 7 && !aborted; ++i) aborted = c.observe(7, true, t += 1s, 20s);
        if (!aborted) aborted = c.observe(7, true, t += 3s, 20s);
    }
    EXPECT_TRUE(aborted) << "the stall observed between gaps was discarded";
    EXPECT_EQ(t - t0, 26s) << "the 3 s gaps counted toward the stall (7 s observed in each 10 s; 20 s at 26 s)";
    // Progress resets it.
    EXPECT_FALSE(c.observe(8, true, t += 1s, 20s));
    EXPECT_EQ(c.stalled(), StallClock::Clock::duration{});
}

// It accrues only while work is outstanding, and restarts at the transition from idle to outstanding: idle seen at 0,
// work first seen at 1.5 s, nothing moving, aborts at 21.5 s (20 s of observed work), not at 20 s.
TEST(StallClock, ItStartsWhenWorkBecomesOutstanding) {
    using namespace std::chrono_literals;
    StallClock c;
    StallClock::Clock::time_point t{};
    EXPECT_FALSE(c.observe(3, false, t, 20s));
    EXPECT_FALSE(c.observe(3, true, t += 1500ms, 20s));  // the transition: the clock starts here
    bool aborted = false;
    while (!aborted) aborted = c.observe(3, true, t += 250ms, 20s);
    EXPECT_EQ(t, StallClock::Clock::time_point{} + 21500ms);
    // Idle again holds it at zero, whatever passes.
    EXPECT_FALSE(c.observe(3, false, t += 60s, 20s));
    EXPECT_EQ(c.stalled(), StallClock::Clock::duration{});
}

// The stall abort ends in abort() whatever stderr is: here a pipe whose reader has gone, where the diagnostic's write
// raises SIGPIPE (its default action ends the process first). In a child process (gtest's death test).
TEST(StallAbort, AbortsWhenStderrIsAPipeWithNoReader) {
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_EXIT(
        {
            int fds[2];
            if (pipe(fds) != 0) std::_Exit(3);
            close(fds[0]);
            dup2(fds[1], STDERR_FILENO);
            std::signal(SIGPIPE, SIG_DFL);
            stallAbort("[rhi] stalled: %d\n", 1);
        },
        testing::KilledBySignal(SIGABRT), "");
}

}  // namespace
}  // namespace palladion::rhi::detail
