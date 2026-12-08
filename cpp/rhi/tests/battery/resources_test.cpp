// Texture views, mip chains, 2D arrays, cubes, comparison samplers, depth bias and resource tables (K2.c). Every
// check is exact: the passes fetch texels, filter with nearest sampling, or box-filter in integers.
#include "battery.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

using Px = std::array<uint8_t, 4>;
using U4 = std::array<uint32_t, 4>;

class Resources : public Case {
protected:
    BindGroupLayout* layouts[4] = {};
    ShaderModule* mod = nullptr;
    // The module and its layouts on the current device (each case runs on the run's device and the oracle's).
    void load() {
        for (uint32_t g = 0; g < 4; ++g) layouts[g] = layout(sh::resources(), g);
        mod = module(sh::resources());
        ASSERT_TRUE(mod && layouts[3]);
    }
    // Each case's body, filling `bytes` with every byte it read back.
    void mipChain(std::vector<uint8_t>& bytes);
    void storageLayer(std::vector<uint8_t>& bytes);
    void table(std::vector<uint8_t>& bytes);
    void depthBias(std::vector<uint8_t>& bytes);
    // Every pipeline takes all four groups: every entry point's Metal code declares them.
    ComputePipeline* computePipeline(const char* entry) {
        ComputePipelineDesc d;
        d.compute = {mod, entry};
        d.bindGroupLayouts = layouts;
        d.label = entry;
        return pipeline(d);
    }
    void dispatch(CommandEncoder* enc, ComputePipeline* p, uint32_t index, BindGroup* g, uint32_t x, uint32_t y = 1) {
        BindGroup* gs[] = {g};
        ComputePass* c = enc->beginComputePass({gs, "dispatch"});
        c->setPipeline(p);
        c->setBindGroup(index, g);
        c->dispatch(x, y);
        c->end();
    }
    // Reads a single-mip, single-layer texture (or view) back as rows of 256-byte pitch.
    Buffer* readback(CommandEncoder* enc, Texture* t, const char* label) {
        Buffer* b = buffer(256 * std::max(t->desc.height, 1u), kBufReadback | kBufCopyDst, label);
        enc->copyTextureToBuffer(t, b, 0, 256);
        return b;
    }
};

// The reference mip chain: mip 0's texels, then each mip the rounded integer mean of its 2x2 block.
std::vector<std::vector<Px>> referenceChain(uint32_t size, uint32_t mips) {
    std::vector<std::vector<Px>> chain(mips);
    chain[0].resize(size * size);
    for (uint32_t y = 0; y < size; ++y)
        for (uint32_t x = 0; x < size; ++x)
            chain[0][y * size + x] = {uint8_t(x * 4 + (y & 3)), uint8_t(y * 4 + (x & 3)), uint8_t((x * y * 7) & 255),
                                      uint8_t(255 - x - y)};
    for (uint32_t k = 1; k < mips; ++k) {
        const uint32_t s = size >> k, p = size >> (k - 1);
        chain[k].resize(s * s);
        for (uint32_t y = 0; y < s; ++y)
            for (uint32_t x = 0; x < s; ++x)
                for (int c = 0; c < 4; ++c) {
                    uint32_t sum = 0;
                    for (uint32_t i = 0; i < 4; ++i) sum += chain[k - 1][(y * 2 + (i >> 1)) * p + x * 2 + (i & 1)][c];
                    chain[k][y * s + x][c] = uint8_t((sum + 2) / 4);
                }
    }
    return chain;
}

// A mip chain built on the GPU one mip at a time, each pass reading mip k - 1 and writing mip k through views of
// one texture, then sampled at a chosen level and under a sampler's LOD clamp.
TEST_F(Resources, AMipChainBuiltThroughViewsIsTheBoxFilter) {
    identicalUnderOracle([this](std::vector<uint8_t>& bytes) { mipChain(bytes); });
}
void Resources::mipChain(std::vector<uint8_t>& bytes) {
    load();
    if (HasFatalFailure()) return;
    constexpr uint32_t kSize = 64, kMips = 7;
    const auto want = referenceChain(kSize, kMips);
    Texture* chain = texture({Format::RGBA8Unorm, kSize, kSize, 1, kTexStorage | kTexSampled | kTexCopySrc | kTexCopyDst,
                              "chain", kMips});
    ASSERT_TRUE(chain);
    std::vector<Texture*> mips(kMips);
    for (uint32_t k = 0; k < kMips; ++k) {
        TextureViewDesc vd;
        vd.baseMip = k;
        vd.label = "chain-mip";
        mips[k] = view(chain, vd);
        ASSERT_TRUE(mips[k]);
        EXPECT_EQ(mips[k]->desc.width, kSize >> k);
    }
    dev().writeTexture(mips[0], want[0].data(), kSize * 4);
    ComputePipeline* down = computePipeline("csDownsample");
    ASSERT_TRUE(down);
    std::vector<BindGroup*> groups;
    for (uint32_t k = 1; k < kMips; ++k)
        groups.push_back(group(layouts[0], {bindTexture(0, mips[k - 1]), bindTexture(1, mips[k])}, "downsample"));

    // The probe samples mip 2 at LOD 2 and, through a sampler clamped to LOD 3 and above, mip 3 at LOD 0.
    const float u[4] = {2.0f, 0.5f, 0, 0};
    Buffer* ubo = buffer(sizeof u, kBufUniform, "probe-u", u);
    SamplerDesc nd;
    nd.minFilter = nd.magFilter = Filter::Nearest;
    Sampler* nearest = sampler(nd);
    SamplerDesc cd = nd;
    cd.minLod = 3.0f;
    Sampler* clamped = sampler(cd);
    SamplerDesc ld = nd;
    ld.comparison = true;
    Sampler* less = sampler(ld);
    Texture* layers = texture({Format::RGBA8Unorm, 4, 4, 1, kTexSampled | kTexCopyDst, "layers", 1, 4,
                               TextureDimension::D2Array});
    Texture* cube = texture({Format::RGBA8Unorm, 4, 4, 1, kTexSampled | kTexCopyDst, "cube", 1, 6,
                             TextureDimension::Cube});
    Texture* depth = texture({Format::Depth32Float, 4, 4, 1, kTexRenderAttachment | kTexSampled, "depth"});
    Buffer* out = buffer(16 * 16, kBufStorage | kBufCopySrc, "probe-out");
    Buffer* outRead = buffer(16 * 16, kBufReadback | kBufCopyDst, "probe-read");
    ASSERT_TRUE(layers && cube && depth && nearest && clamped && less);
    for (uint32_t l = 0; l < 4; ++l) {
        std::vector<Px> texels(16);
        for (uint32_t i = 0; i < 16; ++i)
            texels[i] = {uint8_t((i & 3) * 10 + l), uint8_t((i >> 2) * 20 + l), uint8_t(l * 50), 255};
        TextureViewDesc vd;
        vd.baseLayer = l;
        vd.label = "layer";
        dev().writeTexture(view(layers, vd), texels.data(), 16);
    }
    for (uint32_t f = 0; f < 6; ++f) {
        std::vector<Px> texels(16, Px{uint8_t(f * 40 + 5), uint8_t(255 - f * 40), uint8_t(f), 255});
        TextureViewDesc vd;
        vd.baseLayer = f;
        vd.label = "face";
        dev().writeTexture(view(cube, vd), texels.data(), 16);
    }
    BindGroup* probe = group(layouts[1],
                             {bindBuffer(0, ubo), bindTexture(1, chain), bindTexture(2, layers), bindTexture(3, cube),
                              bindTexture(4, depth), bindSampler(5, nearest), bindSampler(6, clamped),
                              bindSampler(7, less), bindBuffer(8, out)},
                             "probe");
    ComputePipeline* probePipe = computePipeline("csProbe");
    ASSERT_TRUE(probe && probePipe);

    // The depth the comparison reads: 0.25 on the left half, the clear value 0.75 on the right.
    BindGroupLayout* biasLayout = layout(sh::bias(), 0);
    ShaderModule* biasMod = module(sh::bias());
    RenderPipelineDesc pd;
    pd.vertex = {biasMod, "vsQuad"};
    pd.bindGroupLayouts = std::span<BindGroupLayout* const>(&biasLayout, 1);
    pd.depth.format = Format::Depth32Float;
    pd.depth.writeEnabled = true;
    pd.label = "depth-only";
    RenderPipeline* depthOnly = pipeline(pd);
    const float quad[12] = {0, 0, 0, 0, -1, -1, 0, 1, 0.25f, 0, 0, 0};
    Buffer* quadU = buffer(sizeof quad, kBufUniform, "quad-u", quad);
    BindGroup* quadG = group(biasLayout, {bindBuffer(0, quadU)}, "quad");
    ASSERT_TRUE(depthOnly && quadG);

    CommandEncoder* enc = dev().beginCommands();
    const uint32_t t0 = enc->writeTimestamp();
    for (uint32_t k = 1; k < kMips; ++k)
        dispatch(enc, down, 0, groups[k - 1], ((kSize >> k) + 7) / 8, ((kSize >> k) + 7) / 8);
    {
        BindGroup* gs[] = {quadG};
        RenderPassDesc rp;
        rp.depth.texture = depth;
        rp.depth.clear = 0.75f;
        rp.bindGroups = gs;
        rp.label = "depth";
        RenderPass* r = enc->beginRenderPass(rp);
        r->setPipeline(depthOnly);
        r->setBindGroup(0, quadG);
        r->draw(6, 1, 0, 0);
        r->end();
    }
    dispatch(enc, probePipe, 1, probe, 1);
    enc->copyBufferToBuffer(out, 0, outRead, 0, 16 * 16);
    std::vector<Buffer*> reads;
    for (uint32_t k = 0; k < kMips; ++k) reads.push_back(readback(enc, mips[k], "mip-read"));
    submitTimed(enc, "mip-chain-and-probe", t0);

    for (uint32_t k = 0; k < kMips; ++k) {
        const uint32_t s = kSize >> k;
        const auto* px = read<uint8_t>(reads[k]);
        uint32_t wrong = 0;
        for (uint32_t y = 0; y < s; ++y)
            for (uint32_t x = 0; x < s; ++x) wrong += std::memcmp(px + y * 256 + x * 4, want[k][y * s + x].data(), 4) != 0;
        EXPECT_EQ(wrong, 0u) << "texels of mip " << k << " off the integer box filter";
        if (k == 1 && onRunDevice()) recordFrame("mip1", s, s, px, 256);
        for (uint32_t y = 0; y < s; ++y) bytes.insert(bytes.end(), px + y * 256, px + y * 256 + s * 4);
    }
    const auto* o = read<U4>(outRead);
    bytes.insert(bytes.end(), reinterpret_cast<const uint8_t*>(o), reinterpret_cast<const uint8_t*>(o + 16));
    auto px = [](const Px& p) { return U4{p[0], p[1], p[2], p[3]}; };
    EXPECT_EQ(o[0], px(want[2][11 * 16 + 4])) << "nearest sample of mip 2 at LOD 2";
    EXPECT_EQ(o[1], px(want[3][5 * 8 + 2])) << "a sampler with minLod 3 reads mip 3";
    for (uint32_t l = 0; l < 4; ++l)
        EXPECT_EQ(o[2 + l], (U4{10 + l, 40 + l, 50 * l, 255})) << "texel (1, 2) of layer " << l;
    for (uint32_t f = 0; f < 6; ++f) EXPECT_EQ(o[6 + f], (U4{f * 40 + 5, 255 - f * 40, f, 255})) << "cube face " << f;
    for (uint32_t x = 0; x < 4; ++x)
        EXPECT_EQ(o[12 + x][0], x < 2 ? 0u : 1u) << "0.5 < depth at column " << x << " (0.25 left, 0.75 right)";
}

// A storage binding of a whole 2D array writes one of its layers; the others keep their uploads.
TEST_F(Resources, AStorageWriteReachesOneLayerOfAnArray) {
    identicalUnderOracle([this](std::vector<uint8_t>& bytes) { storageLayer(bytes); });
}
void Resources::storageLayer(std::vector<uint8_t>& bytes) {
    load();
    if (HasFatalFailure()) return;
    Texture* arr = texture({Format::RGBA8Unorm, 4, 4, 1, kTexStorage | kTexCopySrc | kTexCopyDst, "array", 1, 4,
                            TextureDimension::D2Array});
    ASSERT_TRUE(arr);
    std::vector<Texture*> layer(4);
    for (uint32_t l = 0; l < 4; ++l) {
        TextureViewDesc vd;
        vd.baseLayer = l;
        vd.label = "array-layer";
        layer[l] = view(arr, vd);
        const std::vector<Px> fill(16, Px{uint8_t(l), 200, 100, 50});
        dev().writeTexture(layer[l], fill.data(), 16);
    }
    BindGroup* g = group(layouts[2], {bindTexture(0, arr)}, "layers");
    ComputePipeline* p = computePipeline("csWriteLayer");
    ASSERT_TRUE(g && p);
    CommandEncoder* enc = dev().beginCommands();
    dispatch(enc, p, 2, g, 1);
    std::vector<Buffer*> reads;
    for (uint32_t l = 0; l < 4; ++l) reads.push_back(readback(enc, layer[l], "layer-read"));
    dev().wait(dev().submit(enc));
    for (uint32_t l = 0; l < 4; ++l) {
        const auto* px = read<uint8_t>(reads[l]);
        for (uint32_t y = 0; y < 4; ++y) bytes.insert(bytes.end(), px + y * 256, px + y * 256 + 16);
        for (uint32_t i = 0; i < 16; ++i) {
            const uint32_t x = i & 3, y = i >> 2;
            const Px want = l == 3 ? Px{uint8_t(x), uint8_t(y), 3, 255} : Px{uint8_t(l), 200, 100, 50};
            ASSERT_EQ(0, std::memcmp(px + y * 256 + x * 4, want.data(), 4)) << "layer " << l << " texel " << i;
        }
    }
}

// A resource table of 256 textures, 3 buffers and 2 samplers, indexed per thread; its resources were uploaded before
// the group was made, and the first pass that declares the group waits for those uploads.
TEST_F(Resources, AResourceTableReadsEveryElement) {
    identicalUnderOracle([this](std::vector<uint8_t>& bytes) { table(bytes); });
}
void Resources::table(std::vector<uint8_t>& bytes) {
    load();
    if (HasFatalFailure()) return;
    constexpr uint32_t kN = 256;
    std::vector<BindGroupEntry> entries;
    for (uint32_t i = 0; i < kN; ++i) {
        Texture* t = texture({Format::RGBA8Unorm, 1, 1, 1, kTexSampled | kTexCopyDst, "table-texture"});
        ASSERT_TRUE(t);
        const Px px = {uint8_t(i), uint8_t(255 - i), uint8_t((i * 7) & 255), 255};
        dev().writeTexture(t, px.data(), 4);
        BindGroupEntry e = bindTexture(0, t);
        e.arrayElement = i;
        entries.push_back(e);
    }
    for (uint32_t b = 0; b < 3; ++b) {
        const U4 v = {b * 1000, b, 0, 0};
        BindGroupEntry e = bindBuffer(1, buffer(16, kBufStorage, "table-buffer", v.data()));
        e.arrayElement = b;
        entries.push_back(e);
    }
    SamplerDesc nd;
    nd.minFilter = nd.magFilter = Filter::Nearest;
    for (uint32_t s = 0; s < 2; ++s) {
        BindGroupEntry e = bindSampler(2, sampler(s ? SamplerDesc{} : nd));
        e.arrayElement = s;
        entries.push_back(e);
    }
    Buffer* out = buffer(kN * 16, kBufStorage | kBufCopySrc, "table-out");
    Buffer* outRead = buffer(kN * 16, kBufReadback | kBufCopyDst, "table-read");
    entries.push_back(bindBuffer(3, out));
    BindGroup* g = group(layouts[3], entries, "table");
    ComputePipeline* p = computePipeline("csTable");
    ASSERT_TRUE(g && p);
    CommandEncoder* enc = dev().beginCommands();
    const uint32_t t0 = enc->writeTimestamp();
    dispatch(enc, p, 3, g, kN / 64);
    enc->copyBufferToBuffer(out, 0, outRead, 0, kN * 16);
    submitTimed(enc, "resource-table", t0);
    const auto* o = read<U4>(outRead);
    bytes.assign(reinterpret_cast<const uint8_t*>(o), reinterpret_cast<const uint8_t*>(o + kN));
    for (uint32_t i = 0; i < kN; ++i) {
        const uint32_t b = i % 3;
        ASSERT_EQ(o[i], (U4{i + b * 1000, 255 - i + b, (i * 7) & 255, 255})) << "element " << i;
    }
}

// Depth bias decides depth tests between draws of the same surface: the constant term moves a flat quad, the slope
// term a sloped one and not a flat one. Without bias every second draw would fail its test and leave red.
TEST_F(Resources, DepthBiasDecidesTheDepthTest) {
    identicalUnderOracle([this](std::vector<uint8_t>& bytes) { depthBias(bytes); });
}
void Resources::depthBias(std::vector<uint8_t>& bytes) {
    constexpr uint32_t kSize = 16;
    BindGroupLayout* l = layout(sh::bias(), 0);
    ShaderModule* m = module(sh::bias());
    auto make = [&](float constant, float slope, const char* label) {
        const ColorTargetState ct = colorTarget(Format::RGBA8Unorm);
        RenderPipelineDesc pd;
        pd.vertex = {m, "vsQuad"};
        pd.fragment = {m, "fsFlat"};
        pd.bindGroupLayouts = std::span<BindGroupLayout* const>(&l, 1);
        pd.colorTargets = std::span<const ColorTargetState>(&ct, 1);
        pd.depth.format = Format::Depth32Float;
        pd.depth.compare = CompareOp::Less;
        pd.depth.writeEnabled = true;
        pd.depth.depthBias = constant;
        pd.depth.depthBiasSlopeScale = slope;
        pd.label = label;
        return pipeline(pd);
    };
    RenderPipeline* flat = make(0, 0, "no-bias");
    RenderPipeline* nearer = make(-8, 0, "constant-nearer");
    RenderPipeline* farther = make(8, 0, "constant-farther");
    RenderPipeline* slopeNearer = make(0, -1, "slope-nearer");
    Texture* color = texture({Format::RGBA8Unorm, kSize, kSize, 1, kTexRenderAttachment | kTexCopySrc, "bias-color"});
    Texture* depth = texture({Format::Depth32Float, kSize, kSize, 1, kTexRenderAttachment, "bias-depth"});
    ASSERT_TRUE(flat && nearer && farther && slopeNearer && color && depth);
    struct Draw {
        RenderPipeline* p;
        float rgba[4];
        float rect[4];
        float depth[4];
    };
    const float red[4] = {1, 0, 0, 1}, green[4] = {0, 1, 0, 1}, blue[4] = {0, 0, 1, 1};
    const float left[4] = {-1, -1, 0, 1}, right[4] = {0, -1, 1, 1};
    const float flatZ[4] = {0.5f, 0, 0, 0}, slopedZ[4] = {0.3f, 0.2f, 0, 0};
    std::vector<Draw> draws;
    auto add = [&](RenderPipeline* p, const float* c, const float* r, const float* z) {
        Draw d{p, {}, {}, {}};
        std::memcpy(d.rgba, c, 16);
        std::memcpy(d.rect, r, 16);
        std::memcpy(d.depth, z, 16);
        draws.push_back(d);
    };
    add(flat, red, left, flatZ);
    add(nearer, green, left, flatZ);        // passes: 8 steps nearer
    add(slopeNearer, blue, left, flatZ);    // fails: a flat quad has no slope, and the green one is nearer
    add(flat, red, right, slopedZ);
    add(slopeNearer, green, right, slopedZ);  // passes: nearer by its slope
    add(farther, blue, right, slopedZ);       // fails
    std::vector<BindGroup*> groups;
    for (const Draw& d : draws)
        groups.push_back(group(l, {bindBuffer(0, buffer(48, kBufUniform, "bias-u", d.rgba))}, "bias"));
    ColorAttachment ca;
    ca.texture = color;
    RenderPassDesc rp;
    rp.color = std::span<const ColorAttachment>(&ca, 1);
    rp.depth.texture = depth;
    rp.depth.clear = 1.0f;
    rp.bindGroups = groups;
    rp.label = "depth-bias";
    CommandEncoder* enc = dev().beginCommands();
    const uint32_t t0 = enc->writeTimestamp();
    RenderPass* r = enc->beginRenderPass(rp);
    for (size_t i = 0; i < draws.size(); ++i) {
        r->setPipeline(draws[i].p);
        r->setBindGroup(0, groups[i]);
        r->draw(6, 1, 0, 0);
    }
    r->end();
    Buffer* rb = readback(enc, color, "bias-read");
    submitTimed(enc, "depth-bias", t0);
    const auto* px = read<uint8_t>(rb);
    uint32_t wrong = 0;
    for (uint32_t y = 0; y < kSize; ++y)
        for (uint32_t x = 0; x < kSize; ++x) {
            const uint8_t* p = px + y * 256 + x * 4;
            wrong += !(p[0] == 0 && p[1] == 255 && p[2] == 0 && p[3] == 255);
        }
    EXPECT_EQ(wrong, 0u) << "pixels where depth bias did not decide the test as expected (green everywhere)";
    for (uint32_t y = 0; y < kSize; ++y) bytes.insert(bytes.end(), px + y * 256, px + y * 256 + kSize * 4);
    if (onRunDevice()) recordFrame("depth-bias", kSize, kSize, px, 256);
}

// The rules of tables and views, each on its own device. A table's resources are read-only once the group exists:
// an upload into one, or a pass or copy writing one, is refused (one error each) and changes nothing, which the table
// then reads. A resource that can be handed off is refused as a table element (HandOffRules).
TEST(ResourceRules, ATablesResourcesAreReadOnlyOnceTheGroupExists) {
    NegativeDevice n;
    if (!n.create()) GTEST_SKIP() << "no device";
    Device& d = *n.dev;
    BindGroupLayout* l[4];
    for (uint32_t g = 0; g < 4; ++g) l[g] = createBindGroupLayout(d, sh::resources(), g);
    ShaderModule* m = createShaderModule(d, sh::resources());
    ComputePipelineDesc pd;
    pd.compute = {m, "csTable"};
    pd.bindGroupLayouts = l;
    pd.label = "csTable";
    ComputePipeline* p = d.createComputePipeline(pd);
    Texture* t = d.createTexture({Format::RGBA8Unorm, 1, 1, 1, kTexSampled | kTexCopyDst | kTexCopySrc, "t"});
    Buffer* b = d.createBuffer({16, kBufStorage | kBufCopyDst, "b"});
    Buffer* out = d.createBuffer({16 * 256, kBufStorage | kBufCopySrc, "out"});
    Buffer* rb = d.createBuffer({16 * 256, kBufReadback | kBufCopyDst, "rb"});
    Sampler* s = d.createSampler({});
    ASSERT_TRUE(p && t && b && out && rb && s);
    const uint8_t texel[4] = {10, 20, 30, 40};
    const uint32_t word[4] = {1000, 2000, 3000, 4000};
    std::vector<uint8_t> marker(16 * 256, 0x5A);
    d.writeTexture(t, texel, 4);
    d.writeBuffer(b, 0, word, 16);
    d.writeBuffer(rb, 0, marker.data(), marker.size());
    std::vector<BindGroupEntry> e;
    for (uint32_t i = 0; i < 256; ++i) {
        e.push_back(bindTexture(0, t));
        e.back().arrayElement = i;
    }
    for (uint32_t i = 0; i < 3; ++i) {
        e.push_back(bindBuffer(1, b));
        e.back().arrayElement = i;
    }
    for (uint32_t i = 0; i < 2; ++i) {
        e.push_back(bindSampler(2, s));
        e.back().arrayElement = i;
    }
    e.push_back(bindBuffer(3, out));
    BindGroup* g = d.createBindGroup({l[3], e, "table"});
    ASSERT_TRUE(g);
    const uint32_t before = d.errorCount();
    const uint8_t zeros[16] = {};
    d.writeTexture(t, zeros, 4);
    d.writeBuffer(b, 0, zeros, 16);
    EXPECT_EQ(d.errorCount() - before, 2u) << "uploads into a table's texture and buffer";
    CommandEncoder* enc = d.beginCommands();
    enc->clearBuffer(b, 0, 16);
    enc->copyTextureToBuffer(t, rb, 0, 256);
    EXPECT_EQ(d.errorCount() - before, 4u) << "a clear of a table's buffer, and a copy out of its texture";
    BindGroup* gs[] = {g};
    ComputePass* c = enc->beginComputePass({gs, "table"});
    ASSERT_TRUE(c);
    c->setPipeline(p);
    c->setBindGroup(3, g);
    c->dispatch(4);
    c->end();
    d.wait(d.submit(enc));
    const auto* copied = static_cast<const uint8_t*>(d.mapRead(rb));
    EXPECT_TRUE(copied && std::equal(marker.begin(), marker.end(), copied)) << "the refused copy wrote its destination";
    enc = d.beginCommands();
    enc->copyBufferToBuffer(out, 0, rb, 0, 16 * 256);
    d.wait(d.submit(enc));
    EXPECT_EQ(d.errorCount() - before, 4u);
    const auto* o = static_cast<const uint32_t*>(d.mapRead(rb));
    ASSERT_TRUE(o);
    uint32_t wrong = 0;
    for (uint32_t i = 0; i < 256; ++i)
        for (uint32_t k = 0; k < 4; ++k) wrong += o[i * 4 + k] != texel[k] + word[k];
    EXPECT_EQ(wrong, 0u) << "a refused upload or clear changed what the table reads";
    d.destroy(g);
    d.destroy(p);
    d.destroy(m);
    for (BindGroupLayout* x : l) d.destroy(x);
    d.destroy(s);
    d.destroy(t);
    d.destroy(b);
    d.destroy(out);
    d.destroy(rb);
}

// A nonzero depth-bias clamp needs Vulkan's depthBiasClamp feature: the pipeline is refused where the manifest says
// the device lacks it (Metal always clamps).
TEST(ResourceRules, ADepthBiasClampNeedsTheFeature) {
    NegativeDevice n;
    if (!n.create()) GTEST_SKIP() << "no device";
    Device& d = *n.dev;
    bool have = d.caps().backend == Backend::Metal;
    for (auto& [k, v] : d.caps().manifest)
        if (k == "depthBiasClamp") have = v == "yes";
    BindGroupLayout* l = createBindGroupLayout(d, sh::bias(), 0);
    ShaderModule* m = createShaderModule(d, sh::bias());
    ASSERT_TRUE(l && m);
    RenderPipelineDesc pd;
    pd.vertex = {m, "vsQuad"};
    pd.bindGroupLayouts = std::span<BindGroupLayout* const>(&l, 1);
    pd.depth.format = Format::Depth32Float;
    pd.depth.writeEnabled = true;
    pd.depth.depthBias = 4.0f;
    pd.depth.depthBiasClamp = 0.01f;
    pd.label = "clamped";
    const uint32_t before = d.errorCount();
    RenderPipeline* p = d.createRenderPipeline(pd);
    EXPECT_EQ(p != nullptr, have) << "a clamped depth bias where the device " << (have ? "has" : "lacks") << " it";
    EXPECT_EQ(d.errorCount() - before, have ? 0u : 1u);
    recordObservation("depth_bias_clamp", have ? "supported" : "refused");
    d.destroy(p);
    d.destroy(m);
    d.destroy(l);
}

TEST(ResourceRules, ViewsAreRefusedWhereOneMipOfOneLayerIsNeeded) {
    NegativeDevice n;
    if (!n.create()) GTEST_SKIP() << "no device";
    Device& d = *n.dev;
    Texture* t = d.createTexture({Format::RGBA8Unorm, 8, 8, 1, kTexRenderAttachment | kTexCopySrc | kTexCopyDst |
                                  kTexSampled, "mipped", 4, 2, TextureDimension::D2Array});
    ASSERT_TRUE(t);
    TextureViewDesc bad;
    bad.baseMip = 3;
    bad.mipLevels = 2;  // past the last mip
    const uint32_t before = d.errorCount();
    EXPECT_EQ(d.createTextureView(t, bad), nullptr);
    TextureViewDesc cubeOfTwo;
    cubeOfTwo.dimension = TextureDimension::Cube;
    cubeOfTwo.arrayLayers = 2;
    EXPECT_EQ(d.createTextureView(t, cubeOfTwo), nullptr);
    // Six square layers, but not a Cube texture: only a Cube texture is cube-compatible.
    Texture* six = d.createTexture({Format::RGBA8Unorm, 4, 4, 1, kTexSampled, "six layers", 1, 6,
                                    TextureDimension::D2Array});
    ASSERT_TRUE(six);
    TextureViewDesc cubeOfArray;
    cubeOfArray.dimension = TextureDimension::Cube;
    cubeOfArray.arrayLayers = 6;
    EXPECT_EQ(d.createTextureView(six, cubeOfArray), nullptr);
    d.destroy(six);
    const uint8_t px[256] = {};
    d.writeTexture(t, px, 32);  // four mips and two layers: not one mip of one layer
    Buffer* rb = d.createBuffer({256 * 8, kBufReadback | kBufCopyDst, "rb"});
    CommandEncoder* enc = d.beginCommands();
    enc->copyTextureToBuffer(t, rb, 0, 256);
    ColorAttachment ca;
    ca.texture = t;
    RenderPassDesc rp;
    rp.color = std::span<const ColorAttachment>(&ca, 1);
    EXPECT_EQ(enc->beginRenderPass(rp), nullptr);
    d.wait(d.submit(enc));
    EXPECT_EQ(d.errorCount() - before, 6u);
    TextureViewDesc ok;
    ok.baseMip = 1;
    Texture* v = d.createTextureView(t, ok);
    ASSERT_TRUE(v);
    EXPECT_EQ(v->desc.width, 4u);
    d.destroy(t);  // a texture with a live view
    EXPECT_EQ(d.errorCount() - before, 7u);
    d.destroy(v);
    d.destroy(t);
    d.destroy(rb);
    EXPECT_EQ(d.errorCount() - before, 7u);
}

}  // namespace
}  // namespace battery
