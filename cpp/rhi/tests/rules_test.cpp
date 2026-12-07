// The interface rules both backends share (src/common.cpp), without a GPU: what a pass may set, what a group may
// hold, which uses a declaration yields (the input of every derived barrier), and the timestamp history.
#include "../src/common.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace palladion::rhi::detail {
namespace {

struct Tex : Texture {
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
        layout.entries = {{0, kStageFragment, BindingType::Texture, false},
                          {1, kStageFragment | kStageCompute, BindingType::StorageBuffer, false}};
        BindGroupEntry e[2];
        e[0].binding = 0;
        e[0].texture = &image;
        e[1].binding = 1;
        e[1].buffer = &counts;
        BindGroupDesc gd;
        gd.layout = &layout;
        gd.entries = e;
        ASSERT_TRUE(fillGroup(err, gd, &group));
        pipe.layouts = {&layout};
        pipe.vertexStrides = {16};
        cpipe.layouts = {&layout};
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
    r.setRenderPipeline(&pipe);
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
    r.setRenderPipeline(&pipe);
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
    r.setRenderPipeline(&pipe);
    EXPECT_TRUE(r.setVertexBuffer(err, 0, &verts, 0));
    EXPECT_FALSE(r.draw(err, false));  // group 0 unset
    EXPECT_TRUE(r.setBindGroup(err, 0, &group));
    EXPECT_FALSE(r.draw(err, true));  // indexed without an index buffer
    EXPECT_EQ(err.count(), 3u);
    // A new pipeline unbinds the groups.
    r.setRenderPipeline(&pipe);
    EXPECT_FALSE(r.draw(err, false));
}

TEST_F(Rules, GroupVisibilityMustCoverThePipelines) {
    LayoutBase narrow;
    narrow.entries = layout.entries;
    narrow.entries[1].visibility = kStageCompute;  // the group would hide the fragment stage's write
    Group g;
    g.layout = &narrow;
    g.resources = group.resources;
    BindGroup* groups[] = {&g};
    PassRules r;
    r.beginCompute(err, ComputePassDesc{groups, "c"});
    ComputePipelineBase cp;
    cp.layouts = {&layout};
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
    ASSERT_TRUE(fillGroup(err, gd, &g));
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
    ASSERT_TRUE(fillGroup(err, gd, &g));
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
    EXPECT_FALSE(fillGroup(err, gd, &g));
    gd.entries = {e, 1};  // binding 1 missing
    EXPECT_FALSE(fillGroup(err, gd, &g));
    Tex ms{tex("ms", kTexSampled | kTexRenderAttachment, 4)};
    e[0].texture = &ms;  // multisampled into a single-sample binding
    e[1].buffer = &counts;
    gd.entries = e;
    EXPECT_FALSE(fillGroup(err, gd, &g));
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

}  // namespace
}  // namespace palladion::rhi::detail
