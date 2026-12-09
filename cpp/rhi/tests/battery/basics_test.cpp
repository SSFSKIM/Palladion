// The interface's basic paths: storage writes, copies and uploads, the API resolve, submission and completion,
// timestamps.
#include "battery.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <numeric>
#include <thread>
#include <vector>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

class Basics : public Case {
protected:
    struct Compute {
        std::vector<BindGroupLayout*> layouts;  // the group the compute entry points use is group 0
        BindGroupLayout* layout;
        ShaderModule* mod;
    };
    Compute compute() {
        std::vector<BindGroupLayout*> ls = layouts(sh::basics());
        return {ls, ls[0], module(sh::basics())};
    }
    ComputePipeline* computePipeline(const Compute& c, const char* entry) {
        ComputePipelineDesc d;
        d.compute = {c.mod, entry};
        d.bindGroupLayouts = c.layouts;
        d.label = entry;
        return pipeline(d);
    }
    void dispatch(CommandEncoder* enc, ComputePipeline* p, BindGroup* g, uint32_t x, uint32_t y = 1) {
        BindGroup* groups[] = {g};
        ComputePass* c = enc->beginComputePass({groups, "dispatch"});
        c->setPipeline(p);
        c->setBindGroup(0, g);
        c->dispatch(x, y);
        c->end();
    }
};

TEST_F(Basics, ComputeWritesStorageTextureAndBuffer) {
    const uint32_t W = 64, H = 32;
    const uint32_t u[4] = {W, H, 7, 0};
    Buffer* ubo = buffer(sizeof u, kBufUniform, "u", u);
    Texture* image = texture({Format::RGBA8Unorm, W, H, 1, kTexStorage | kTexCopySrc, "gradient"});
    Buffer* values = buffer(256 * 4, kBufStorage | kBufCopySrc, "values");
    Buffer* imageRead = buffer(256 * H, kBufReadback | kBufCopyDst, "gradient-read");
    Buffer* valuesRead = buffer(256 * 4, kBufReadback | kBufCopyDst, "values-read");
    Compute c = compute();
    BindGroup* g = group(c.layout, {bindBuffer(0, ubo), bindTexture(1, image), bindBuffer(2, values)}, "compute");
    ComputePipeline* gradient = computePipeline(c, "csGradient");
    ComputePipeline* squares = computePipeline(c, "csSquares");
    ASSERT_TRUE(g && gradient && squares);

    CommandEncoder* enc = dev().beginCommands();
    const uint32_t t0 = enc->writeTimestamp();
    dispatch(enc, gradient, g, W / 8, H / 8);
    dispatch(enc, squares, g, 256 / 64);
    enc->copyTextureToBuffer(image, imageRead, 0, 256);
    enc->copyBufferToBuffer(values, 0, valuesRead, 0, 256 * 4);
    submitTimed(enc, "compute-storage", t0);

    const auto* px = read<uint8_t>(imageRead);
    uint32_t wrong = 0;
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x) {
            const uint8_t* p = px + y * 256 + x * 4;
            wrong += p[0] != x || p[1] != y || p[2] != ((x + y) & 255) || p[3] != 255;
        }
    EXPECT_EQ(wrong, 0u) << "texels of the storage-texture gradient off their exact codes";
    recordFrame("gradient", W, H, px, 256);
    const auto* v = read<uint32_t>(valuesRead);
    for (uint32_t i = 0; i < 256; ++i) ASSERT_EQ(v[i], i * i + 7) << "values[" << i << "]";
}

// A dispatch of zero groups in any dimension records nothing (rhi.h), on every backend: Metal's validation refuses
// the call itself, so the backend must not make it. The buffer keeps what was uploaded into it.
TEST_F(Basics, AZeroGroupDispatchRecordsNothing) {
    const uint32_t u[4] = {64, 32, 7, 0};
    std::vector<uint32_t> init(256, 0xABCDu);
    Buffer* ubo = buffer(sizeof u, kBufUniform, "u", u);
    Texture* image = texture({Format::RGBA8Unorm, 64, 32, 1, kTexStorage | kTexCopySrc, "gradient"});
    Buffer* values = buffer(256 * 4, kBufStorage | kBufCopySrc, "values", init.data());
    Buffer* valuesRead = buffer(256 * 4, kBufReadback | kBufCopyDst, "values-read");
    Compute c = compute();
    BindGroup* g = group(c.layout, {bindBuffer(0, ubo), bindTexture(1, image), bindBuffer(2, values)}, "compute");
    ComputePipeline* squares = computePipeline(c, "csSquares");
    ASSERT_TRUE(g && squares);
    CommandEncoder* enc = dev().beginCommands();
    dispatch(enc, squares, g, 0);
    dispatch(enc, squares, g, 4, 0);
    enc->copyBufferToBuffer(values, 0, valuesRead, 0, 256 * 4);
    dev().wait(dev().submit(enc));
    const auto* v = read<uint32_t>(valuesRead);
    for (uint32_t i = 0; i < 256; ++i) ASSERT_EQ(v[i], 0xABCDu) << "values[" << i << "]";
}

TEST_F(Basics, UploadsCopiesAndClearsAreOrdered) {
    std::vector<uint32_t> first(1024), second(1024);
    std::iota(first.begin(), first.end(), 0u);
    std::iota(second.begin(), second.end(), 5000u);
    Buffer* src = buffer(4096, kBufCopySrc | kBufCopyDst, "src", first.data());
    Buffer* readA = buffer(4096, kBufReadback | kBufCopyDst, "read-a");
    Buffer* readB = buffer(4096, kBufReadback | kBufCopyDst, "read-b");

    CommandEncoder* enc = dev().beginCommands();
    enc->writeTimestamp();
    enc->copyBufferToBuffer(src, 0, readA, 0, 4096);
    enc->clearBuffer(readA, 64, 128);  // after the copy: zeroes words 16..47
    enc->writeTimestamp();
    const SubmitSerial s1 = dev().submit(enc);
    // An upload while s1 may be in flight is ordered after it: s1 copies `first`, the next submission `second`.
    dev().writeBuffer(src, 0, second.data(), 4096);
    dev().writeBuffer(src, 16, second.data() + 100, 8);  // overlapping uploads land in call order
    enc = dev().beginCommands();
    enc->copyBufferToBuffer(src, 0, readB, 0, 4096);
    const SubmitSerial s2 = dev().submit(enc);
    dev().wait(s2);
    EXPECT_TRUE(dev().completed(s1));
    uint64_t ts[2];
    if (dev().caps().timestamps && dev().readTimestamps(s1, ts)) recordGpuTime("copies", ts[1] - ts[0]);

    const auto* a = read<uint32_t>(readA);
    for (uint32_t i = 0; i < 1024; ++i) ASSERT_EQ(a[i], i >= 16 && i < 48 ? 0u : first[i]) << "read-a[" << i << "]";
    const auto* b = read<uint32_t>(readB);
    for (uint32_t i = 0; i < 1024; ++i) {
        const uint32_t want = i == 4 ? second[100] : i == 5 ? second[101] : second[i];
        ASSERT_EQ(b[i], want) << "read-b[" << i << "]";
    }

    // A texture upload, read back whole.
    const uint32_t W = 40, H = 9;
    std::vector<uint8_t> texels(size_t(W) * 4 * H);
    for (size_t i = 0; i < texels.size(); ++i) texels[i] = uint8_t(i * 7 + 3);
    Texture* t = texture({Format::RGBA8Unorm, W, H, 1, kTexCopyDst | kTexCopySrc | kTexSampled, "uploaded"});
    Buffer* tRead = buffer(256 * H, kBufReadback | kBufCopyDst, "uploaded-read");
    dev().writeTexture(t, texels.data(), W * 4);
    enc = dev().beginCommands();
    enc->copyTextureToBuffer(t, tRead, 0, 256);
    dev().wait(dev().submit(enc));
    const auto* tp = read<uint8_t>(tRead);
    for (uint32_t y = 0; y < H; ++y)
        ASSERT_TRUE(std::equal(texels.begin() + y * W * 4, texels.begin() + (y + 1) * W * 4, tp + y * 256)) << "row " << y;
}

// A uniform and a storage payload of mixed widths, written once by the CPU, read back field by field on the GPU.
TEST_F(Basics, PayloadsHaveOneByteLayoutOnBothBackends) {
    struct Mixed {  // the C++ mirror of basics.slang's Mixed: 80 bytes, no implicit padding
        float a[4];
        float b[2];
        uint32_t c;
        float d;
        uint32_t e[2];
        float f[2];
        int32_t g[4];
        float h[4];
    };
    static_assert(sizeof(Mixed) == 80);
    const Mixed u = {{1.5f, -2, 3, 4}, {5, 6.25f}, 7, 8.5f, {9, 10}, {11, -12}, {-13, 14, 15, -16}, {17, 18, 19, 20}};
    Mixed s[2] = {};
    s[1] = {{21, 22, 23, 24}, {25, 26}, 27, 28, {29, 30}, {31, 32}, {-33, 34, -35, 36}, {37.5f, 38, 39, 40}};
    Buffer* ubo = buffer(sizeof u, kBufUniform, "mixed-u", &u);
    Buffer* sbo = buffer(sizeof s, kBufStorage, "mixed-s", s);
    Buffer* out = buffer(40 * 4, kBufStorage | kBufCopySrc, "mixed-out");
    Buffer* outRead = buffer(40 * 4, kBufReadback | kBufCopyDst, "mixed-read");
    BindGroupLayout* l0 = layout(sh::basics(), 0);
    BindGroupLayout* l1 = layout(sh::basics(), 1);
    BindGroup* g = group(l1, {bindBuffer(0, ubo), bindBuffer(1, sbo), bindBuffer(2, out)}, "payload");
    BindGroupLayout* layouts[] = {l0, l1};
    ComputePipelineDesc d;
    d.compute = {module(sh::basics()), "csPayload"};
    d.bindGroupLayouts = layouts;
    d.label = "payload";
    ComputePipeline* p = pipeline(d);
    ASSERT_TRUE(g && p);

    CommandEncoder* enc = dev().beginCommands();
    BindGroup* groups[] = {g};
    ComputePass* c = enc->beginComputePass({groups, "payload"});
    c->setPipeline(p);
    c->setBindGroup(1, g);
    c->dispatch(1);
    c->end();
    enc->copyBufferToBuffer(out, 0, outRead, 0, 40 * 4);
    dev().wait(dev().submit(enc));
    const auto* got = read<uint32_t>(outRead);
    uint32_t want[40];
    std::memcpy(want, &u, 80);
    std::memcpy(want + 20, &s[1], 80);
    for (int i = 0; i < 40; ++i) EXPECT_EQ(got[i], want[i]) << "word " << i % 20 << (i < 20 ? " of the uniform" : " of record 1");
}

// Uploads with padded rows into a copy-only texture: two uploads before one submission (the last wins), a copy out.
TEST_F(Basics, TextureUploadsWithPaddedRowsLandInOrder) {
    const uint32_t W = 13, H = 7, rowBytes = W * 4 + 12;  // padded, not a multiple of 256
    std::vector<uint8_t> first(size_t(rowBytes) * H, 0xEE), second(size_t(rowBytes) * H, 0xDD);
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W * 4; ++x) {
            first[y * rowBytes + x] = uint8_t(x + 3 * y);
            second[y * rowBytes + x] = uint8_t(200 - x + 5 * y);
        }
    Texture* t = texture({Format::RGBA8Unorm, W, H, 1, kTexCopyDst | kTexCopySrc, "copy-only"});
    Buffer* tRead = buffer(256 * H, kBufReadback | kBufCopyDst, "copy-only-read");
    ASSERT_TRUE(t && tRead);
    dev().writeTexture(t, first.data(), rowBytes);
    dev().writeTexture(t, second.data(), rowBytes);
    CommandEncoder* enc = dev().beginCommands();
    enc->copyTextureToBuffer(t, tRead, 0, 256);
    dev().wait(dev().submit(enc));
    const auto* got = read<uint8_t>(tRead);
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W * 4; ++x)
            ASSERT_EQ(got[y * 256 + x], second[y * rowBytes + x]) << "byte " << x << " of row " << y;
}

TEST_F(Basics, ApiResolveAveragesCoveredSamples) {
    const uint32_t W = 32, H = 32;
    Texture* ms = texture({Format::RGBA8Unorm, W, H, 4, kTexRenderAttachment, "ms"});
    Texture* single = texture({Format::RGBA8Unorm, W, H, 1, kTexRenderAttachment | kTexCopySrc, "resolved"});
    Buffer* pixRead = buffer(256 * H, kBufReadback | kBufCopyDst, "resolved-read");
    struct V {
        float pos[2];
        float color[4];
    };
    // Edges chosen so that no standard sample position lies on one.
    const V verts[] = {{{-0.83f, -0.71f}, {1, 0, 0, 1}}, {{0.77f, -0.29f}, {1, 0, 0, 1}}, {{-0.13f, 0.91f}, {1, 0, 0, 1}}};
    Buffer* vbuf = buffer(sizeof verts, kBufVertex, "verts", verts);
    ShaderModule* mod = module(sh::basics());
    const VertexAttribute attrs[] = {{0, VertexFormat::Float2, 0}, {1, VertexFormat::Float4, 8}};
    const VertexBufferLayout vl[] = {{sizeof(V), StepMode::Vertex, attrs}};
    const ColorTargetState targets[] = {colorTarget(Format::RGBA8Unorm)};
    RenderPipelineDesc pd;
    const std::vector<BindGroupLayout*> ls = layouts(sh::basics());  // declared by the entry points' Metal code
    pd.vertex = {mod, "vsColor"};
    pd.fragment = {mod, "fsColor"};
    pd.bindGroupLayouts = ls;
    pd.vertexBuffers = vl;
    pd.colorTargets = targets;
    pd.sampleCount = 4;
    pd.label = "triangle";
    RenderPipeline* pipe = pipeline(pd);
    ASSERT_TRUE(ms && single && pipe);

    CommandEncoder* enc = dev().beginCommands();
    const uint32_t t0 = enc->writeTimestamp();
    ColorAttachment ca[1];
    ca[0].texture = ms;
    ca[0].resolveTarget = single;
    ca[0].store = StoreOp::Discard;
    ca[0].clear[2] = 1.0;
    ca[0].clear[3] = 1.0;
    Buffer* vbs[] = {vbuf};
    RenderPassDesc rp;
    rp.color = ca;
    rp.vertexBuffers = vbs;
    rp.label = "api-resolve";
    RenderPass* p = enc->beginRenderPass(rp);
    p->setPipeline(pipe);
    p->setVertexBuffer(0, vbuf);
    p->draw(3);
    p->end();
    enc->copyTextureToBuffer(single, pixRead, 0, 256);
    submitTimed(enc, "api-resolve", t0);

    // Closed form: covered samples of the standard 4x pattern, framebuffer y down.
    const float sp[4][2] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};
    float fx[3], fy[3];
    for (int i = 0; i < 3; ++i) {
        fx[i] = (verts[i].pos[0] * 0.5f + 0.5f) * W;
        fy[i] = (0.5f - verts[i].pos[1] * 0.5f) * H;
    }
    auto inside = [&](float x, float y) {
        bool pos = false, neg = false;
        for (int i = 0; i < 3; ++i) {
            const int j = (i + 1) % 3;
            const float e = (fx[j] - fx[i]) * (y - fy[i]) - (fy[j] - fy[i]) * (x - fx[i]);
            (e > 0 ? pos : neg) = true;
        }
        return !(pos && neg);
    };
    const auto* px = read<uint8_t>(pixRead);
    uint32_t far = 0, partial = 0;
    for (uint32_t y = 0; y < H; ++y)
        for (uint32_t x = 0; x < W; ++x) {
            int k = 0;
            for (auto& s : sp) k += inside(x + s[0], y + s[1]);
            partial += k == 1 || k == 2 || k == 3;
            const double want[4] = {255.0 * k / 4, 0, 255.0 * (4 - k) / 4, 255};
            const uint8_t* got = px + y * 256 + x * 4;
            for (int c = 0; c < 4; ++c) far += std::fabs(got[c] - want[c]) > 1.0;  // a resolve may round either way
        }
    EXPECT_GT(partial, 20u) << "the triangle's edges cross pixels";
    EXPECT_EQ(far, 0u) << "channels more than one code from the closed-form coverage average";
    recordFrame("api-resolve", W, H, px, 256);
}

// Uploads are recorded at submit. A buffer and a texture destroyed with theirs still pending must not be reached
// through freed objects (the sanitize build sees it), and the uploads around them still land.
TEST_F(Basics, AResourceDestroyedWithItsUploadPendingIsSafe) {
    std::vector<uint32_t> v(64);
    for (uint32_t i = 0; i < 64; ++i) v[i] = i * 5u + 1u;
    Buffer* gone = dev().createBuffer({256, kBufStorage | kBufCopyDst, "destroyed-buffer"});
    Texture* goneTexture = dev().createTexture({Format::RGBA8Unorm, 8, 8, 1, kTexSampled | kTexCopyDst, "destroyed-texture"});
    Buffer* kept = buffer(256, kBufCopySrc | kBufCopyDst, "kept");
    Buffer* keptRead = buffer(256, kBufReadback | kBufCopyDst, "kept-read");
    ASSERT_TRUE(gone && goneTexture && kept && keptRead);
    dev().writeBuffer(gone, 0, v.data(), 256);
    dev().writeTexture(goneTexture, v.data(), 32);  // its layout change is pending too
    dev().writeBuffer(kept, 0, v.data(), 256);
    dev().destroy(gone);
    dev().destroy(goneTexture);
    CommandEncoder* enc = dev().beginCommands();
    enc->copyBufferToBuffer(kept, 0, keptRead, 0, 256);
    dev().wait(dev().submit(enc));
    EXPECT_EQ(std::memcmp(read<uint32_t>(keptRead), v.data(), 256), 0);
}

TEST_F(Basics, SubmitDoesNotBlockAndCompletionIsNotifiedInOrder) {
    const uint32_t u[4] = {0, 0, 1, 3u << 20};  // ~3e6 dependent steps on one GPU thread
    Buffer* ubo = buffer(sizeof u, kBufUniform, "u", u);
    Texture* image = texture({Format::RGBA8Unorm, 8, 8, 1, kTexStorage, "unused"});
    Buffer* values = buffer(256, kBufStorage | kBufCopySrc | kBufCopyDst, "values");
    Buffer* valuesRead = buffer(256, kBufReadback | kBufCopyDst, "values-read");
    Compute c = compute();
    BindGroup* g = group(c.layout, {bindBuffer(0, ubo), bindTexture(1, image), bindBuffer(2, values)}, "compute");
    ComputePipeline* spin = computePipeline(c, "csSpin");
    ASSERT_TRUE(g && spin);

    std::mutex m;
    std::condition_variable cv;
    std::vector<int> order;
    auto note = [&](int i) {
        std::lock_guard<std::mutex> l(m);
        order.push_back(i);
        cv.notify_all();
    };

    CommandEncoder* enc = dev().beginCommands();
    enc->writeTimestamp();
    dispatch(enc, spin, g, 1);
    enc->copyBufferToBuffer(values, 0, valuesRead, 0, 4);
    enc->writeTimestamp();
    const auto before = std::chrono::steady_clock::now();
    const SubmitSerial s1 = dev().submit(enc);
    const auto submitTime = std::chrono::steady_clock::now() - before;
    const bool doneAtReturn = dev().completed(s1);
    dev().notifyCompleted(s1, [&](SubmitOutcome o) {
        EXPECT_EQ(o, SubmitOutcome::Completed);
        note(1);
    });
    enc = dev().beginCommands();
    enc->clearBuffer(values, 4, 4);
    const SubmitSerial s2 = dev().submit(enc);
    dev().notifyCompleted(s2, [&](SubmitOutcome o) {
        EXPECT_EQ(o, SubmitOutcome::Completed);
        note(2);
    });
    EXPECT_GT(s2, s1);
    dev().wait(s2);
    const double busyMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count();
    EXPECT_TRUE(dev().completed(s1));
    {
        std::unique_lock<std::mutex> l(m);
        ASSERT_TRUE(cv.wait_for(l, std::chrono::seconds(10), [&] { return order.size() == 2; }));
        EXPECT_EQ(order, (std::vector<int>{1, 2}));
    }
    uint64_t ts[2] = {};
    ASSERT_TRUE(!dev().caps().timestamps || dev().readTimestamps(s1, ts));
    const double gpuMs = (ts[1] - ts[0]) * 1e-6;
    const double submitMs = std::chrono::duration<double, std::milli>(submitTime).count();
    if (dev().caps().timestamps) recordGpuTime("spin", ts[1] - ts[0]);
    recordObservation("submit.ms", std::to_string(submitMs));
    EXPECT_GT(busyMs, 5.0) << "the spin is long enough to tell blocking from not";
    EXPECT_FALSE(doneAtReturn) << "the spin (" << busyMs << " ms from submit to completion, " << gpuMs
                               << " ms between its timestamps) had completed when submit returned after " << submitMs
                               << " ms";
    uint32_t want = 1;
    for (uint32_t i = 0; i < u[3]; ++i) want = want * 1664525u + 1013904223u;
    EXPECT_EQ(*read<uint32_t>(valuesRead), want);
}

}  // namespace
}  // namespace battery
