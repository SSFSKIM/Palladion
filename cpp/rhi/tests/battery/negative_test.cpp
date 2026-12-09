// The interface rules, broken one at a time on a device of their own: each wrong call is reported once, and nothing
// reaches the backend's validation.
#include "battery.h"
#include "palladion/rhi/vulkan/native.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#ifdef __APPLE__
#include "gate.h"
#endif

#include <algorithm>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

class Rules : public ::testing::Test {
protected:
    NegativeDevice nd;
    Device* d = nullptr;
    BindGroupLayout* layout = nullptr;
    BindGroupLayout* payloadLayout = nullptr;  // group 1, which csSpin's Metal code declares and never touches
    ShaderModule* mod = nullptr;
    ComputePipeline* spin = nullptr;
    Buffer* ubo = nullptr;
    Buffer* values = nullptr;
    Texture* image = nullptr;
    BindGroup* group = nullptr;

    void SetUp() override {
        if (!device()) GTEST_SKIP() << "no device here";
        ASSERT_TRUE(nd.create());
        d = nd.dev.get();
        layout = createBindGroupLayout(*d, sh::basics(), 0);
        payloadLayout = createBindGroupLayout(*d, sh::basics(), 1);
        mod = createShaderModule(*d, sh::basics());
        BindGroupLayout* layouts[] = {layout, payloadLayout};
        ComputePipelineDesc cd;
        cd.compute = {mod, "csSpin"};
        cd.bindGroupLayouts = layouts;
        spin = d->createComputePipeline(cd);
        const uint32_t u[4] = {0, 0, 1, 1u << 20};
        ubo = d->createBuffer({sizeof u, kBufUniform | kBufCopyDst, "u"});
        d->writeBuffer(ubo, 0, u, sizeof u);
        values = d->createBuffer({256, kBufStorage | kBufVertex, "values"});
        image = d->createTexture({Format::RGBA8Unorm, 8, 8, 1, kTexStorage | kTexRenderAttachment | kTexCopyDst, "image"});
        const BindGroupEntry e[] = {bindBuffer(0, ubo), bindTexture(1, image), bindBuffer(2, values)};
        group = d->createBindGroup({layout, e, "group"});
        ASSERT_TRUE(layout && payloadLayout && mod && spin && ubo && values && image && group);
        ASSERT_EQ(d->errorCount(), 0u);
    }
    void TearDown() override {
        if (!d) return;
        d->destroy(group);
        d->destroy(image);
        d->destroy(values);
        d->destroy(ubo);
        d->destroy(spin);
        d->destroy(mod);
        d->destroy(payloadLayout);
        d->destroy(layout);
    }
    void expectOne(const char* fragment) {
        ASSERT_EQ(nd.messages.size(), 1u) << (nd.messages.empty() ? "" : nd.messages.back());
        EXPECT_NE(nd.messages[0].find(fragment), std::string::npos) << nd.messages[0];
        EXPECT_EQ(d->errorCount(), 1u);
    }
};

TEST_F(Rules, SettingAnUndeclaredGroupIsAnError) {
    CommandEncoder* enc = d->beginCommands();
    ComputePass* c = enc->beginComputePass({{}, "undeclared"});
    c->setPipeline(spin);
    c->setBindGroup(0, group);
    c->dispatch(1);  // the group was not set: refused too, reported once more
    c->end();
    d->wait(d->submit(enc));
    ASSERT_EQ(nd.messages.size(), 2u);
    EXPECT_NE(nd.messages[0].find("did not declare"), std::string::npos) << nd.messages[0];
    EXPECT_NE(nd.messages[1].find("unset"), std::string::npos) << nd.messages[1];
}

// A refused setPipeline(null) leaves the pass with the pipeline it had, in the backend as in the rules: binding a group
// and dispatching still work.
TEST_F(Rules, ANullPipelineIsRefusedAndTheOldOneKept) {
    CommandEncoder* enc = d->beginCommands();
    BindGroup* gs[] = {group};
    ComputePass* c = enc->beginComputePass({gs, "null pipeline"});
    ASSERT_TRUE(c);
    c->setPipeline(spin);
    c->setPipeline(nullptr);
    c->setBindGroup(0, group);
    c->dispatch(1);
    c->end();
    d->wait(d->submit(enc));
    ASSERT_EQ(nd.messages.size(), 1u);
    EXPECT_NE(nd.messages[0].find("setPipeline(null)"), std::string::npos) << nd.messages[0];
}

// An undeclared vertex buffer (index false) or index buffer (index true), set before a draw.
void drawFromUndeclared(Device* d, Buffer* values, bool index) {
    Texture* target = d->createTexture({Format::RGBA8Unorm, 8, 8, 1, kTexRenderAttachment, "target"});
    CommandEncoder* enc = d->beginCommands();
    ColorAttachment ca[1];
    ca[0].texture = target;
    RenderPassDesc rp;
    rp.color = ca;
    rp.label = "undeclared-vb";
    RenderPass* p = enc->beginRenderPass(rp);
    ShaderModule* m = createShaderModule(*d, sh::basics());
    BindGroupLayout* ls[] = {createBindGroupLayout(*d, sh::basics(), 0), createBindGroupLayout(*d, sh::basics(), 1)};
    const VertexAttribute attrs[] = {{0, VertexFormat::Float2, 0}, {1, VertexFormat::Float4, 8}};
    const VertexBufferLayout vl[] = {{24, StepMode::Vertex, attrs}};
    const ColorTargetState targets[] = {colorTarget(Format::RGBA8Unorm)};
    RenderPipelineDesc pd;
    pd.vertex = {m, "vsColor"};
    pd.fragment = {m, "fsColor"};
    pd.bindGroupLayouts = ls;  // declared by the entry points' Metal code
    pd.vertexBuffers = vl;
    pd.colorTargets = targets;
    RenderPipeline* pipe = d->createRenderPipeline(pd);
    p->setPipeline(pipe);
    if (index)
        p->setIndexBuffer(values, IndexType::Uint32);
    else
        p->setVertexBuffer(0, values);
    p->end();
    d->wait(d->submit(enc));
    d->destroy(pipe);
    for (BindGroupLayout* l : ls) d->destroy(l);
    d->destroy(m);
    d->destroy(target);
}

TEST_F(Rules, DrawingFromAnUndeclaredVertexBufferIsAnError) {
    drawFromUndeclared(d, values, false);
    expectOne("did not declare");
}

TEST_F(Rules, DrawingFromAnUndeclaredIndexBufferIsAnError) {
    drawFromUndeclared(d, values, true);
    expectOne("did not declare");
}

TEST_F(Rules, ATextureIsNotBothAttachmentAndBinding) {
    CommandEncoder* enc = d->beginCommands();
    ColorAttachment ca[1];
    ca[0].texture = image;
    BindGroup* groups[] = {group};
    RenderPassDesc rp;
    rp.color = ca;
    rp.bindGroups = groups;
    rp.label = "both";
    EXPECT_EQ(enc->beginRenderPass(rp), nullptr);
    d->wait(d->submit(enc));
    expectOne("both an attachment and a binding");
}

TEST_F(Rules, OneEncoderIsRecordedAtATime) {
    CommandEncoder* enc = d->beginCommands();
    EXPECT_EQ(d->beginCommands(), nullptr);
    d->wait(d->submit(enc));
    expectOne("another encoder");
}

TEST_F(Rules, ACopyEncoderRecordsCopiesOnly) {
    CommandEncoder* enc = d->beginCommands(Queue::Copy);
    BindGroup* groups[] = {group};
    EXPECT_EQ(enc->beginComputePass({groups, "a pass on the copy queue"}), nullptr);
    EXPECT_EQ(enc->writeTimestamp(), ~0u);
    d->wait(d->submit(enc));
    expectOne("records copies only");
}

// A transfer-only queue copies no depth and needs 4-byte-aligned buffer offsets; a copy encoder keeps to that on every
// backend. The same copies are valid on the main queue.
TEST_F(Rules, ACopyEncoderCopiesColourToAlignedOffsetsOnly) {
    Texture* depth = d->createTexture({Format::Depth32Float, 8, 8, 1, kTexRenderAttachment | kTexCopySrc, "depth"});
    Texture* r8 = d->createTexture({Format::R8Unorm, 8, 8, 1, kTexRenderAttachment | kTexCopySrc, "r8"});
    Buffer* rb = d->createBuffer({4096, kBufReadback | kBufCopyDst, "rb"});
    ASSERT_TRUE(depth && r8 && rb);
    auto clear = [&](CommandEncoder* enc) {  // defined contents for both
        ColorAttachment ca[1];
        ca[0].texture = r8;
        RenderPassDesc rp;
        rp.color = ca;
        rp.depth.texture = depth;
        rp.label = "clear";
        enc->beginRenderPass(rp)->end();
    };
    CommandEncoder* enc = d->beginCommands();
    clear(enc);
    enc->copyTextureToBuffer(depth, rb, 0, 256);
    enc->copyTextureToBuffer(r8, rb, 2, 256);
    d->wait(d->submit(enc));
    EXPECT_TRUE(nd.messages.empty()) << "valid on the main queue: " << (nd.messages.empty() ? "" : nd.messages[0]);
    enc = d->beginCommands(Queue::Copy);
    enc->copyTextureToBuffer(depth, rb, 0, 256);
    enc->copyTextureToBuffer(r8, rb, 2, 256);
    enc->copyTextureToBuffer(r8, rb, 4, 256);  // colour at an aligned offset: fine
    d->wait(d->submit(enc));
    ASSERT_EQ(nd.messages.size(), 2u);
    EXPECT_NE(nd.messages[0].find("texture 'depth' at 0"), std::string::npos) << nd.messages[0];
    EXPECT_NE(nd.messages[1].find("texture 'r8' at 2"), std::string::npos) << nd.messages[1];
    EXPECT_EQ(d->errorCount(), 2u);
    d->destroy(rb);
    d->destroy(r8);
    d->destroy(depth);
}

TEST_F(Rules, AnUploadCannotTargetATextureTheOpenEncoderUses) {
    CommandEncoder* enc = d->beginCommands();
    BindGroup* groups[] = {group};
    ComputePass* c = enc->beginComputePass({groups, "uses-image"});
    c->setPipeline(spin);
    c->setBindGroup(0, group);
    c->dispatch(1);
    c->end();
    const uint32_t texels[64] = {};
    d->writeTexture(image, texels, 32);
    d->wait(d->submit(enc));
    expectOne("already used by the encoder");
}

TEST_F(Rules, TimestampsAreReadOnlyAfterCompletion) {
    if (!d->caps().timestamps) GTEST_SKIP() << "no timestamps on this device";
    CommandEncoder* enc = d->beginCommands();
    enc->writeTimestamp();
    BindGroup* groups[] = {group};
    ComputePass* c = enc->beginComputePass({groups, "spin"});
    c->setPipeline(spin);
    c->setBindGroup(0, group);
    c->dispatch(1);
    c->end();
    enc->writeTimestamp();
    const SubmitSerial s = d->submit(enc);
    uint64_t ts[2];
    const bool early = d->completed(s) ? true : d->readTimestamps(s, ts);
    d->wait(s);
    if (early) GTEST_SKIP() << "the submission completed before it could be read early";
    expectOne("has not completed");
    EXPECT_TRUE(d->readTimestamps(s, ts));
    EXPECT_LE(ts[0], ts[1]);
}

// A texture larger than Caps::maxTextureDimension2D is refused with an error (Metal would end the process); one at the
// limit is not.
TEST_F(Rules, ATextureBeyondTheDevicesLimitIsRefused) {
    const uint32_t max = d->caps().maxTextureDimension2D;
    ASSERT_GE(max, 16384u);
    EXPECT_EQ(d->createTexture({Format::R8Unorm, max + 1, 1, 1, kTexSampled, "too-wide"}), nullptr);
    EXPECT_EQ(d->createTexture({Format::R8Unorm, 1, max + 1, 1, kTexSampled, "too-tall"}), nullptr);
    ASSERT_EQ(nd.messages.size(), 2u);
    EXPECT_NE(nd.messages[0].find("exceeds the device's"), std::string::npos) << nd.messages[0];
    Texture* edge = d->createTexture({Format::R8Unorm, max, 1, 1, kTexSampled, "at-the-limit"});
    EXPECT_NE(edge, nullptr);
    if (edge) d->destroy(edge);
    EXPECT_EQ(d->errorCount(), 2u);
}

// A buffer or texture whose size the device cannot back is refused with an error, and the device goes on (Vulkan; on
// Metal such a buffer is a descriptor the debug layer asserts on, and a texture within the limits is never refused at
// creation: its memory is committed at residency). Each asks for more than the device's largest memory heap, so it
// fails at once and takes no memory other work uses.
TEST_F(Rules, AnAllocationTheDeviceCannotBackIsRefused) {
    if (d->caps().backend != Backend::Vulkan) GTEST_SKIP() << "Vulkan's allocations (Metal's are described above)";
    VkPhysicalDeviceMemoryProperties mp;
    vkGetPhysicalDeviceMemoryProperties(palladion::rhi::vulkan::physicalDevice(*d), &mp);
    VkDeviceSize heap = 0;
    for (uint32_t i = 0; i < mp.memoryHeapCount; ++i) heap = std::max(heap, mp.memoryHeaps[i].size);
    EXPECT_EQ(d->createBuffer({2 * heap, kBufStorage, "beyond-the-heap"}), nullptr);
    EXPECT_EQ(d->createBuffer({2 * heap, kBufReadback | kBufCopyDst, "beyond-the-heap-readback"}), nullptr);
    // Layers of the largest square RGBA32F texture (4 GiB each at 16384) past the heap.
    const uint32_t side = d->caps().maxTextureDimension2D;
    const uint64_t layerBytes = uint64_t(side) * side * 16;
    TextureDesc td{Format::RGBA32Float, side, side, 1, kTexSampled, "beyond-the-heap"};
    td.dimension = TextureDimension::D2Array;
    td.arrayLayers = uint32_t(std::min<uint64_t>(2 * heap / layerBytes + 1, 2048));
    EXPECT_EQ(d->createTexture(td), nullptr);
    // A buffer past maxBufferSize is refused before it is created (creating it is invalid usage, which validation
    // would report), where that limit is below what the heaps hold.
    VkPhysicalDeviceMaintenance4Properties m4{};
    m4.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MAINTENANCE_4_PROPERTIES;
    VkPhysicalDeviceProperties2 p2{};
    p2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
    p2.pNext = &m4;
    vkGetPhysicalDeviceProperties2(palladion::rhi::vulkan::physicalDevice(*d), &p2);
    size_t expected = 3;
    if (m4.maxBufferSize < heap) {
        EXPECT_EQ(d->createBuffer({m4.maxBufferSize + 256, kBufStorage, "beyond-max-buffer-size"}), nullptr);
        ++expected;
    }
    ASSERT_EQ(nd.messages.size(), expected);
    for (const std::string& m : nd.messages) EXPECT_NE(m.find("not allocated"), std::string::npos) << m;
    // The device is still usable.
    Buffer* small = d->createBuffer({256, kBufStorage | kBufCopyDst, "after"});
    EXPECT_NE(small, nullptr);
    CommandEncoder* enc = d->beginCommands();
    enc->clearBuffer(small, 0, 256);
    d->wait(d->submit(enc));
    d->destroy(small);
    EXPECT_EQ(d->errorCount(), uint32_t(expected));
}

// Timestamps are bounded in one submission and in flight (Caps): the one past each bound is refused and reported once,
// the others are recorded and read, and the entries come back once their submissions complete. On Vulkan both bounds
// are 4096, so one submission at its cap reaches both. On Metal (256 a submission, 768 in flight) three capped
// submissions reach the in-flight bound, held behind a gate on the queue, as they would otherwise complete: about 770
// command buffers committed, within what completed under validation (rhi.h at writeTimestamp).
TEST_F(Rules, TimestampsInFlightAreBounded) {
    if (!d->caps().timestamps) GTEST_SKIP() << "no timestamps on this device";
    const uint32_t cap = d->caps().maxTimestampsPerSubmission, bound = d->caps().maxTimestampsInFlight;
    const bool metal = d->caps().backend == Backend::Metal;  // the bounds rhi.h binds (Caps)
    ASSERT_EQ(cap, metal ? 256u : 4096u);
    ASSERT_EQ(bound, metal ? 768u : 4096u);
    auto capped = [&] {
        CommandEncoder* enc = d->beginCommands();
        for (uint32_t i = 0; i < cap; ++i) EXPECT_EQ(enc->writeTimestamp(), i);
        return enc;
    };
    auto readAll = [&](SubmitSerial s) {
        std::vector<uint64_t> ts(cap);
        EXPECT_TRUE(d->readTimestamps(s, ts));
        EXPECT_TRUE(ts[0] && std::is_sorted(ts.begin(), ts.end()));
    };
    CommandEncoder* enc = capped();
    EXPECT_EQ(enc->writeTimestamp(), ~0u);
    SubmitSerial s = d->submit(enc);
    d->wait(s);
    expectOne(cap < bound ? "timestamps in one submission" : "timestamps in flight");
    readAll(s);
    uint32_t expected = 1;
    if (cap < bound) {
#ifdef __APPLE__
        QueueGate gate(*d);
        gate.close();
        std::vector<SubmitSerial> held;
        for (uint32_t k = 0; k < bound / cap; ++k) held.push_back(d->submit(capped()));
        enc = d->beginCommands();
        EXPECT_EQ(enc->writeTimestamp(), ~0u);
        held.push_back(d->submit(enc));
        gate.open();
        d->wait(held.back());
        ASSERT_EQ(nd.messages.size(), 2u);
        EXPECT_NE(nd.messages[1].find("timestamps in flight"), std::string::npos) << nd.messages[1];
        held.pop_back();
        for (SubmitSerial h : held) readAll(h);
        expected = 2;
#else
        FAIL() << "a backend whose submissions bound fewer timestamps than its in-flight bound, off Metal";
#endif
    }
    enc = d->beginCommands();
    EXPECT_EQ(enc->writeTimestamp(), 0u);
    EXPECT_EQ(enc->writeTimestamp(), 1u);
    d->wait(d->submit(enc));
    EXPECT_EQ(d->errorCount(), expected);
}

TEST_F(Rules, APipelineWhoseLayoutsMissAShaderBindingIsRefused) {
    ComputePipelineDesc cd;
    cd.compute = {mod, "csSpin"};  // uses group 0, given no layouts
    cd.label = "no-layouts";
    EXPECT_EQ(d->createComputePipeline(cd), nullptr);
    expectOne("do not have");
}

// Slang's Metal output gives csSpin both of basics' ParameterBlocks; a layout set without group 1, which csSpin never
// touches, is refused on every backend, naming the entry point and the group.
TEST_F(Rules, APipelineWhoseLayoutsLeaveOutADeclaredGroupIsRefused) {
    ASSERT_EQ(mod ? sh::basics().entryPoint("csSpin")->declaredGroups : 0u, 0b11u);
    BindGroupLayout* layouts[] = {layout};
    ComputePipelineDesc cd;
    cd.compute = {mod, "csSpin"};
    cd.bindGroupLayouts = layouts;
    cd.label = "group-0-only";
    EXPECT_EQ(d->createComputePipeline(cd), nullptr);
    expectOne("pipeline 'group-0-only': entry point csSpin declares group 1 in its Metal code, which the pipeline's "
              "layouts leave out");
}

TEST_F(Rules, ADepthWritingPipelineCannotRunInAReadOnlyDepthPass) {
    Texture* depth = d->createTexture({Format::Depth32Float, 8, 8, 1, kTexRenderAttachment, "depth"});
    ShaderModule* m = createShaderModule(*d, sh::coverage());
    if (!m) {  // refused where post-depth coverage is missing: that case is below
        d->destroy(depth);
        GTEST_SKIP() << "coverage module refused on this device";
    }
    RenderPipelineDesc pd;
    BindGroupLayout* gather = createBindGroupLayout(*d, sh::coverage(), 0);  // declared, untouched, by vsOccluder
    pd.vertex = {m, "vsOccluder"};
    pd.bindGroupLayouts = std::span<BindGroupLayout* const>(&gather, 1);
    pd.depth = {Format::Depth32Float, CompareOp::Greater, true};
    pd.label = "depth-writer";
    RenderPipeline* pipe = d->createRenderPipeline(pd);
    CommandEncoder* enc = d->beginCommands();
    RenderPassDesc rp;
    rp.depth.texture = depth;
    rp.depth.readOnly = true;
    rp.label = "read-only-depth";
    RenderPass* p = enc->beginRenderPass(rp);
    p->setPipeline(pipe);
    p->end();
    d->wait(d->submit(enc));
    d->destroy(pipe);
    d->destroy(gather);
    d->destroy(m);
    d->destroy(depth);
    expectOne("read-only");
}

TEST_F(Rules, APostDepthCoverageModuleIsRefusedWhereUnsupported) {
    if (d->caps().postDepthCoverage) GTEST_SKIP() << "this device supports post-depth coverage";
    EXPECT_EQ(createShaderModule(*d, sh::coverage()), nullptr);
    expectOne("post-depth coverage");
}

}  // namespace
}  // namespace battery
