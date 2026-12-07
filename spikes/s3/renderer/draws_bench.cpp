// Palladion S3 follow-up, draws workstream: what push constants and bindless resource tables buy.
//
//   s3 draws bench --backend B --shader-dir D [--shaders V] --mode M --draws N [--textures T] [--size S]
//                  [--frames F] [--repeat R] [--no-validation]
//   s3 draws w3d   --backend B --shader-dir D [--shaders V] --list w3d.bin [--technique T] [--size WxH] [--steps N]
//                  [--frames first:count:stride] [--repeat R] [--no-validation]
//
// bench: N draws of a quad on an S x S RGBA8 target, each with its own record (position, colour, texture index),
// in one render pass. Modes, per experiment one image (the hash is printed per repeat):
//   per-draw data   table    record in a storage buffer indexed by firstInstance (the first round's form), one bind group
//                   tableubo the same table read as uniform buffers: chunks of 1024 records, a bind group per chunk
//                   push     record in push constants (Vulkan) / the Metal 4 backend's per-encoder ring at slot 4
//                   group    record in a uniform buffer behind a bind group switched per draw (N bind groups)
//   per-draw texture bindless record by firstInstance; texture from one resource table indexed by the record
//                   grouptex record by firstInstance; texture from a bind group switched per draw (T bind groups)
// Draw i uses texture i % T (T = min(N, 4096) by default), so consecutive draws always differ in texture.
// Per frame: CPU time to write the per-draw data (upload), to record the frame (beginCommands .. before submit) and
// to submit; GPU time of the render pass from timestamps. The first repeat is not counted; each repeat starts with
// one untimed frame whose target is read back and hashed.
//
// w3d: renders W-3d through a pass-through Device that times every encoder from beginCommands to submit (the
// renderer records nothing else in that window: no waits, no readbacks) and counts draws and bind-group changes.
#include "app/common.h"
#include "renderer.h"

#include <algorithm>
#include <chrono>
#include <cinttypes>
#include <map>
#include <unordered_map>

#include "stb_image_write.h"

using namespace rhi;

namespace s3 {
namespace {

using Clock = std::chrono::steady_clock;
double msSince(Clock::time_point t) { return std::chrono::duration<double, std::milli>(Clock::now() - t).count(); }

struct Stat {
    double mn = 1e300, mx = 0, sum = 0;
    uint32_t n = 0;
    void add(double v) { mn = std::min(mn, v); mx = std::max(mx, v); sum += v; n++; }
    double mean() const { return n ? sum / n : 0; }
};
std::string fmt(const char* name, const Stat& s, int prec = 3) {
    char b[160];
    snprintf(b, sizeof b, "%s mean=%.*f min=%.*f max=%.*f", name, prec, s.mean(), prec, s.n ? s.mn : 0.0, prec, s.mx);
    return b;
}

uint64_t fnv(const void* data, size_t n) {
    uint64_t h = 1469598103934665603ull;
    const uint8_t* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < n; ++i) { h ^= p[i]; h *= 1099511628211ull; }
    return h;
}
uint32_t hash32(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352d; x ^= x >> 15; x *= 0x846ca68b; x ^= x >> 16;
    return x;
}

struct DrawRec { float rect[4]; float color[4]; uint32_t meta[4]; };
static_assert(sizeof(DrawRec) == 48);
constexpr uint32_t kGroupStride = 256;           // per-draw uniform slices (>= every device's minUniformBufferOffsetAlignment)
constexpr uint32_t kMaxDrawTextures = 131072;    // == shaders/draws_bindless.slang
constexpr uint32_t kTexSize = 8;

enum class Mode { Table, Push, Group, Bindless, GroupTex, TableUbo };
constexpr uint32_t kDrawChunk = 1024;            // == shaders/draws_tableubo.slang
bool parseMode(const std::string& s, Mode& m) {
    const std::pair<const char*, Mode> names[] = {{"table", Mode::Table}, {"push", Mode::Push}, {"group", Mode::Group}, {"bindless", Mode::Bindless}, {"grouptex", Mode::GroupTex}, {"tableubo", Mode::TableUbo}};
    for (auto& [n, v] : names) if (s == n) { m = v; return true; }
    return false;
}

int cmdBench(int argc, char** argv) {
    const std::string backend = app::argValue(argc, argv, "--backend", "vulkan");
    const std::string shaderDir = app::argValue(argc, argv, "--shader-dir", "out");
    const std::string variant = app::argValue(argc, argv, "--shaders", app::defaultVariant(backend).c_str());
    const std::string modeName = app::argValue(argc, argv, "--mode", "table");
    Mode mode;
    if (!parseMode(modeName, mode)) { fprintf(stderr, "unknown --mode %s\n", modeName.c_str()); return 2; }
    const uint32_t N = uint32_t(atoi(app::argValue(argc, argv, "--draws", "1000")));
    uint32_t T = uint32_t(atoi(app::argValue(argc, argv, "--textures", "0")));
    if (!T) T = std::min(N, 4096u);
    const uint32_t S = uint32_t(atoi(app::argValue(argc, argv, "--size", "1024")));
    const uint32_t frames = uint32_t(atoi(app::argValue(argc, argv, "--frames", "20")));
    const uint32_t repeat = uint32_t(atoi(app::argValue(argc, argv, "--repeat", "3")));
    const bool textured = mode == Mode::Bindless || mode == Mode::GroupTex;
    // --first-instance: push and group draws also pass firstInstance = i (their shaders ignore it), which separates
    // the cost of a nonzero base instance from the cost of the table's storage-buffer read.
    const bool fi = app::argFlag(argc, argv, "--first-instance");

    DeviceOptions dopt;
    dopt.validation = !app::argFlag(argc, argv, "--no-validation");
    dopt.bindingArrays = mode == Mode::Bindless;
    auto dev = app::createDevice(backend, dopt);
    app::ShaderLib lib(dev.get(), shaderDir, variant);
    const Caps& caps = dev->caps();
    printf("backend=%s adapter=\"%s\" shaders=%s mode=%s draws=%u textures=%u size=%u maxPushConstantBytes=%u maxBindingArrayCount=%u\n", caps.backend.c_str(),
           caps.adapter.c_str(), variant.c_str(), modeName.c_str(), N, textured ? T : 0, S, caps.maxPushConstantBytes, caps.maxBindingArrayCount);
    if (mode == Mode::Push && caps.maxPushConstantBytes < sizeof(DrawRec)) { printf("UNSUPPORTED push constants (%u bytes)\n", caps.maxPushConstantBytes); return 3; }
    if (mode == Mode::Bindless && caps.maxBindingArrayCount < kMaxDrawTextures) { printf("UNSUPPORTED binding arrays of %u (max %u)\n", kMaxDrawTextures, caps.maxBindingArrayCount); return 3; }
    if (T > kMaxDrawTextures) { fprintf(stderr, "--textures above %u\n", kMaxDrawTextures); return 2; }

    // Records: draw i covers cell i of a grid over the target, inset so neighbours never touch.
    const uint32_t cols = std::max(1u, uint32_t(std::ceil(std::sqrt(double(N)))));
    std::vector<DrawRec> recs(std::max(1u, N));
    for (uint32_t i = 0; i < N; ++i) {
        DrawRec& r = recs[i];
        const float cw = 2.0f / float(cols), x = float(i % cols), y = float(i / cols);
        r.rect[0] = -1.0f + x * cw + 0.15f * cw;
        r.rect[1] = -1.0f + y * cw + 0.15f * cw;
        r.rect[2] = r.rect[3] = 0.7f * cw;
        const uint32_t h = hash32(i + 1);
        r.color[0] = float((h & 255) + 1) / 256.0f;
        r.color[1] = float(((h >> 8) & 255) + 1) / 256.0f;
        r.color[2] = float(((h >> 16) & 255) + 1) / 256.0f;
        r.color[3] = 1.0f;
        r.meta[0] = i % T;
    }
    std::vector<uint8_t> groupData;
    if (mode == Mode::Group) {
        groupData.assign(size_t(N) * kGroupStride, 0);
        for (uint32_t i = 0; i < N; ++i) memcpy(&groupData[size_t(i) * kGroupStride], &recs[i], sizeof(DrawRec));
    }

    Texture* target = dev->createTexture({Format::RGBA8Unorm, S, S, 1, kTexRenderAttachment | kTexCopySrc, "draws target"});
    const uint32_t rowBytes = (S * 4 + 255) / 256 * 256;
    Buffer* readback = dev->createBuffer({uint64_t(rowBytes) * S, kBufReadback | kBufCopyDst, "draws readback"});
    const float quad[8] = {0, 0, 1, 0, 0, 1, 1, 1};
    const uint16_t quadIdx[6] = {0, 1, 2, 2, 1, 3};
    Buffer* vbuf = dev->createBuffer({sizeof quad, kBufVertex | kBufCopyDst, "quad"});
    Buffer* ibuf = dev->createBuffer({16, kBufIndex | kBufCopyDst, "quad indices"});
    dev->writeBuffer(vbuf, 0, quad, sizeof quad);
    dev->writeBuffer(ibuf, 0, quadIdx, sizeof quadIdx);
    const float tint[4] = {1, 1, 1, 1};
    Buffer* ubo = dev->createBuffer({16, kBufUniform | kBufCopyDst, "frame"});
    dev->writeBuffer(ubo, 0, tint, sizeof tint);
    Buffer* table = dev->createBuffer({uint64_t(recs.size()) * sizeof(DrawRec), kBufStorage | kBufCopyDst, "draw table"});
    // Written once here only where the frame loop does not write it: two writeBuffer calls to one buffer before a
    // submit make the Vulkan backend's upload pre-pass copy twice without a barrier (a sync-validation WAW hazard).
    if (mode == Mode::Push || mode == Mode::Group || mode == Mode::TableUbo) dev->writeBuffer(table, 0, recs.data(), recs.size() * sizeof(DrawRec));

    const BindGroupLayoutEntry frameEntries[] = {{0, kStageVertex, BindingType::UniformBuffer}, {1, kStageVertex, BindingType::StorageBufferReadOnly}};
    BindGroupLayout* lFrame = dev->createBindGroupLayout({frameEntries, "frame"});
    const BindGroupEntry fe[] = {{0, ubo}, {1, table}};
    BindGroup* gFrame = dev->createBindGroup({lFrame, fe, "frame"});

    // Mode-specific resources.
    BindGroupLayout* lSecond = nullptr;
    std::vector<BindGroup*> groups;   // group: one per draw; grouptex: one per texture; bindless: the table
    Buffer* groupBuf = nullptr;
    std::vector<Texture*> textures;
    Sampler* sampler = nullptr;
    if (mode == Mode::TableUbo) {
        const BindGroupLayoutEntry e[] = {{0, kStageVertex, BindingType::UniformBuffer}};
        lSecond = dev->createBindGroupLayout({e, "table chunk"});
        const uint32_t chunks = (N + kDrawChunk - 1) / kDrawChunk;
        groupBuf = dev->createBuffer({uint64_t(chunks) * kDrawChunk * sizeof(DrawRec), kBufUniform | kBufCopyDst, "table chunks"});
        for (uint32_t c = 0; c < chunks; ++c) {
            BindGroupEntry g{0, groupBuf, uint64_t(c) * kDrawChunk * sizeof(DrawRec), kDrawChunk * sizeof(DrawRec)};
            groups.push_back(dev->createBindGroup({lSecond, std::span<const BindGroupEntry>(&g, 1), "table chunk"}));
        }
    }
    if (mode == Mode::Group) {
        const BindGroupLayoutEntry e[] = {{0, kStageVertex, BindingType::UniformBuffer}};
        lSecond = dev->createBindGroupLayout({e, "per-draw"});
        groupBuf = dev->createBuffer({groupData.size(), kBufUniform | kBufCopyDst, "per-draw uniforms"});
        groups.resize(N);
        for (uint32_t i = 0; i < N; ++i) {
            BindGroupEntry g{0, groupBuf, uint64_t(i) * kGroupStride, sizeof(DrawRec)};
            groups[i] = dev->createBindGroup({lSecond, std::span<const BindGroupEntry>(&g, 1), "per-draw"});
        }
    }
    if (textured) {
        sampler = dev->createSampler({Filter::Nearest, Filter::Nearest, AddressMode::ClampToEdge, AddressMode::ClampToEdge, "nearest"});
        std::vector<uint8_t> px(256 * kTexSize, 0);
        textures.resize(T);
        for (uint32_t t = 0; t < T; ++t) {
            textures[t] = dev->createTexture({Format::RGBA8Unorm, kTexSize, kTexSize, 1, kTexSampled | kTexCopyDst, "draw texture"});
            for (uint32_t y = 0; y < kTexSize; ++y)
                for (uint32_t x = 0; x < kTexSize; ++x) {
                    uint32_t h = hash32(t * 64 + y * 8 + x + 0x9e3779b9u);
                    uint8_t* p = &px[y * 256 + x * 4];
                    p[0] = uint8_t(128 + (h & 127)); p[1] = uint8_t(128 + ((h >> 8) & 127)); p[2] = uint8_t(128 + ((h >> 16) & 127)); p[3] = 255;
                }
            dev->writeTexture(textures[t], px.data(), 256);
        }
        if (mode == Mode::Bindless) {
            const BindGroupLayoutEntry e[] = {{0, kStageFragment, BindingType::SamplerNonFiltering},
                                              {1, kStageFragment, BindingType::Texture, TextureSampleType::Float, false, kMaxDrawTextures}};
            lSecond = dev->createBindGroupLayout({e, "texture table"});
            std::vector<BindGroupEntry> ge(T + 1);
            ge[0].binding = 0; ge[0].sampler = sampler;
            for (uint32_t t = 0; t < T; ++t) { ge[t + 1].binding = 1; ge[t + 1].texture = textures[t]; ge[t + 1].arrayElement = t; }
            groups.push_back(dev->createBindGroup({lSecond, ge, "texture table"}));
        } else {
            const BindGroupLayoutEntry e[] = {{0, kStageFragment, BindingType::SamplerNonFiltering}, {1, kStageFragment, BindingType::Texture, TextureSampleType::Float, false}};
            lSecond = dev->createBindGroupLayout({e, "texture"});
            groups.resize(T);
            for (uint32_t t = 0; t < T; ++t) {
                BindGroupEntry ge[2];
                ge[0].binding = 0; ge[0].sampler = sampler;
                ge[1].binding = 1; ge[1].texture = textures[t];
                groups[t] = dev->createBindGroup({lSecond, ge, "texture"});
            }
        }
    }

    const char* vsName = mode == Mode::Push ? "vsDrawPush" : mode == Mode::Group ? "vsDrawGroup" : mode == Mode::TableUbo ? "vsDrawTableUbo" : "vsDrawTable";
    const char* fsName = mode == Mode::Bindless ? "fsDrawBindless" : mode == Mode::GroupTex ? "fsDrawGroupTex" : "fsDrawColor";
    ShaderModule* vs = lib.get(vsName, kStageVertex);
    ShaderModule* fs = lib.get(fsName, kStageFragment);
    if (!vs || !fs) { fprintf(stderr, "missing shaders\n"); return 1; }
    BindGroupLayout* layouts[2] = {lFrame, lSecond};
    const VertexAttribute attr[] = {{0, VertexFormat::Float2, 0}};
    const VertexBufferLayout vbl[] = {{8, StepMode::Vertex, attr}};
    const ColorTargetState ct[] = {{Format::RGBA8Unorm}};
    RenderPipelineDesc pd;
    pd.vertex = vs;
    pd.fragment = fs;
    pd.bindGroupLayouts = std::span<BindGroupLayout* const>(layouts, lSecond ? 2 : 1);
    pd.vertexBuffers = vbl;
    pd.colorTargets = ct;
    pd.pushConstantBytes = mode == Mode::Push ? sizeof(DrawRec) : 0;
    pd.label = modeName.c_str();
    RenderPipeline* pipe = dev->createRenderPipeline(pd);
    if (!pipe || dev->errorCount()) { fprintf(stderr, "setup failed (errors=%u)\n", dev->errorCount()); return 1; }

    Stat upload, record, submit, cpu, gpu, wall;
    std::vector<uint64_t> hashes;
    // Probe: the pixel under each quad's centre must carry that draw's colour (times one of the texels around the
    // texture's centre in the texture modes), so the right record and texture reached the right draw.
    auto texel = [&](uint32_t t, uint32_t x, uint32_t y, int c) {
        uint32_t h = hash32(t * 64 + y * 8 + x + 0x9e3779b9u);
        return 128 + ((h >> (8 * c)) & 127);
    };
    auto probe = [&](const std::vector<uint8_t>& img) {
        uint32_t bad = 0;
        for (uint32_t i = 0; i < N; ++i) {
            const DrawRec& r = recs[i];
            const int px = int((r.rect[0] + 0.5f * r.rect[2] + 1.0f) * 0.5f * float(S));
            const int py = int((1.0f - (r.rect[1] + 0.5f * r.rect[3])) * 0.5f * float(S));
            const uint8_t* p = &img[(size_t(py) * S + px) * 4];
            // The texel under the pixel centre, give or take one where the centre is close to a texel edge.
            const float u = ((float(px) + 0.5f) / float(S) * 2.0f - 1.0f - r.rect[0]) / r.rect[2];
            const float v = (1.0f - (float(py) + 0.5f) / float(S) * 2.0f - r.rect[1]) / r.rect[3];
            const int tx0 = std::clamp(int(u * kTexSize), 0, int(kTexSize) - 1), ty0 = std::clamp(int(v * kTexSize), 0, int(kTexSize) - 1);
            bool match = false;
            for (int ty = std::max(0, ty0 - 1); ty <= std::min(int(kTexSize) - 1, ty0 + 1) && !match; ++ty)
                for (int tx = std::max(0, tx0 - 1); tx <= std::min(int(kTexSize) - 1, tx0 + 1) && !match; ++tx) {
                    bool all = true;
                    for (int c = 0; c < 3; ++c) {
                        double want = double(r.color[c]) * (textured ? texel(r.meta[0], tx, ty, c) / 255.0 : 1.0) * 255.0;
                        all &= std::fabs(double(p[c]) - want) <= 1.0;
                    }
                    match = all;
                }
            bad += !match;
        }
        return bad;
    };
    uint32_t probeBad = 0;
    const std::string pngPath = app::argValue(argc, argv, "--png", "");
    for (uint32_t rep = 0; rep < repeat; ++rep) {
        for (uint32_t f = 0; f <= frames; ++f) {
            const bool hashFrame = f == 0;
            const auto t0 = Clock::now();
            if (mode == Mode::Group) dev->writeBuffer(groupBuf, 0, groupData.data(), groupData.size());
            else if (mode == Mode::TableUbo) dev->writeBuffer(groupBuf, 0, recs.data(), recs.size() * sizeof(DrawRec));
            else if (mode != Mode::Push) dev->writeBuffer(table, 0, recs.data(), recs.size() * sizeof(DrawRec));
            const auto t1 = Clock::now();
            CommandEncoder* e = dev->beginCommands();
            e->writeTimestamp(0);
            ColorAttachment ca[1];
            ca[0].texture = target;
            RenderPassDesc rp;
            rp.color = ca;
            rp.label = "draws";
            RenderPass* p = e->beginRenderPass(rp);
            p->setPipeline(pipe);
            p->setBindGroup(0, gFrame);
            p->setVertexBuffer(0, vbuf);
            p->setIndexBuffer(ibuf, IndexType::Uint16);
            switch (mode) {
                case Mode::Table:
                    for (uint32_t i = 0; i < N; ++i) p->drawIndexed(6, 1, 0, 0, i);
                    break;
                case Mode::Push:
                    for (uint32_t i = 0; i < N; ++i) { p->setPushConstants(&recs[i], sizeof(DrawRec)); p->drawIndexed(6, 1, 0, 0, fi ? i : 0); }
                    break;
                case Mode::Group:
                    for (uint32_t i = 0; i < N; ++i) { p->setBindGroup(1, groups[i]); p->drawIndexed(6, 1, 0, 0, fi ? i : 0); }
                    break;
                case Mode::TableUbo:
                    for (uint32_t i = 0; i < N; ++i) {
                        if (i % kDrawChunk == 0) p->setBindGroup(1, groups[i / kDrawChunk]);
                        p->drawIndexed(6, 1, 0, 0, i);
                    }
                    break;
                case Mode::Bindless:
                    p->setBindGroup(1, groups[0]);
                    for (uint32_t i = 0; i < N; ++i) p->drawIndexed(6, 1, 0, 0, i);
                    break;
                case Mode::GroupTex:
                    for (uint32_t i = 0; i < N; ++i) { p->setBindGroup(1, groups[i % T]); p->drawIndexed(6, 1, 0, 0, i); }
                    break;
            }
            p->end();
            e->writeTimestamp(1);
            if (hashFrame) e->copyTextureToBuffer(target, readback, 0, rowBytes);
            const auto t2 = Clock::now();
            SubmitSerial serial = dev->submit(e);
            const auto t3 = Clock::now();
            dev->wait(serial);
            const double wallMs = msSince(t0);
            uint64_t ts[2] = {};
            const bool haveTs = caps.timestamps && dev->readTimestamps(ts) && ts[1] > ts[0];
            if (hashFrame) {
                std::vector<uint8_t> img(size_t(S) * S * 4);
                const uint8_t* src = static_cast<const uint8_t*>(dev->mapRead(readback));
                for (uint32_t y = 0; y < S; ++y) memcpy(&img[size_t(y) * S * 4], src + size_t(y) * rowBytes, size_t(S) * 4);
                dev->unmap(readback);
                hashes.push_back(fnv(img.data(), img.size()));
                probeBad = std::max(probeBad, probe(img));
                if (rep == 0 && !pngPath.empty()) stbi_write_png(pngPath.c_str(), int(S), int(S), 4, img.data(), int(S) * 4);
                continue;
            }
            if (rep == 0 && repeat > 1) continue;   // the first repeat warms caches and pipelines
            const double up = std::chrono::duration<double, std::milli>(t1 - t0).count();
            const double rec = std::chrono::duration<double, std::milli>(t2 - t1).count();
            const double sub = std::chrono::duration<double, std::milli>(t3 - t2).count();
            upload.add(up);
            record.add(rec);
            submit.add(sub);
            cpu.add(up + rec + sub);
            wall.add(wallMs);
            if (haveTs) gpu.add(double(ts[1] - ts[0]) * 1e-6);
        }
    }
    bool sameHash = true;
    for (uint64_t h : hashes) sameHash &= h == hashes[0];
    printf("SUMMARY backend=%s mode=%s%s draws=%u textures=%u frames=%u | %s | %s | %s | %s | %s | %s | record ns/draw=%.1f | imageHash=%016" PRIx64 "%s | probe mismatches=%u | errors=%u\n",
           caps.backend.c_str(), modeName.c_str(), fi ? "+fi" : "", N, textured ? T : 0, record.n, fmt("cpuMs", cpu).c_str(), fmt("uploadMs", upload).c_str(), fmt("recordMs", record).c_str(),
           fmt("submitMs", submit).c_str(), fmt("gpuMs", gpu).c_str(), fmt("wallMs", wall).c_str(), N ? record.mean() * 1e6 / N : 0.0, hashes.empty() ? 0 : hashes[0],
           sameHash ? "" : " (DIFFERS BETWEEN REPEATS)", probeBad, dev->errorCount());
    const bool ok = dev->errorCount() == 0 && sameHash && probeBad == 0;
    printf("%s\n", ok ? "DRAWS OK" : "DRAWS FAILED");
    return ok ? 0 : 1;
}

// ---------------------------------------------------------------------------------------------------------
// W-3d: a pass-through Device that times recording and counts what is recorded.
// ---------------------------------------------------------------------------------------------------------
struct Counts { uint64_t draws = 0, bindGroups = 0, pipelines = 0, renderPasses = 0, computePasses = 0, dispatches = 0, encoders = 0; };

class CountingRenderPass final : public RenderPass {
public:
    RenderPass* in = nullptr;
    Counts* c = nullptr;
    void setPipeline(RenderPipeline* p) override { c->pipelines++; in->setPipeline(p); }
    void setBindGroup(uint32_t i, BindGroup* g) override { c->bindGroups++; in->setBindGroup(i, g); }
    void setVertexBuffer(uint32_t s, Buffer* b, uint64_t o) override { in->setVertexBuffer(s, b, o); }
    void setIndexBuffer(Buffer* b, IndexType t, uint64_t o) override { in->setIndexBuffer(b, t, o); }
    void setViewport(float x, float y, float w, float h, float a, float b) override { in->setViewport(x, y, w, h, a, b); }
    void setScissor(uint32_t x, uint32_t y, uint32_t w, uint32_t h) override { in->setScissor(x, y, w, h); }
    void draw(uint32_t v, uint32_t i, uint32_t fv, uint32_t fi) override { c->draws++; in->draw(v, i, fv, fi); }
    void drawIndexed(uint32_t n, uint32_t i, uint32_t fi, int32_t bv, uint32_t fin) override { c->draws++; in->drawIndexed(n, i, fi, bv, fin); }
    void setPushConstants(const void* d, uint32_t b) override { in->setPushConstants(d, b); }
    void end() override { in->end(); }
};
class CountingComputePass final : public ComputePass {
public:
    ComputePass* in = nullptr;
    Counts* c = nullptr;
    void setPipeline(ComputePipeline* p) override { c->pipelines++; in->setPipeline(p); }
    void setBindGroup(uint32_t i, BindGroup* g) override { c->bindGroups++; in->setBindGroup(i, g); }
    void dispatch(uint32_t x, uint32_t y, uint32_t z) override { c->dispatches++; in->dispatch(x, y, z); }
    void end() override { in->end(); }
};
class CountingEncoder final : public CommandEncoder {
public:
    CommandEncoder* in = nullptr;
    Counts* c = nullptr;
    Clock::time_point begun;
    CountingRenderPass rp;
    CountingComputePass cp;
    RenderPass* beginRenderPass(const RenderPassDesc& d) override { c->renderPasses++; rp.in = in->beginRenderPass(d); rp.c = c; return &rp; }
    ComputePass* beginComputePass(const char* l) override { c->computePasses++; cp.in = in->beginComputePass(l); cp.c = c; return &cp; }
    ComputePass* beginComputePass(const ComputePassDesc& d) override { c->computePasses++; cp.in = in->beginComputePass(d); cp.c = c; return &cp; }
    void copyTextureToBuffer(Texture* s, Buffer* d, uint64_t o, uint32_t r) override { in->copyTextureToBuffer(s, d, o, r); }
    void copyBufferToBuffer(Buffer* s, uint64_t so, Buffer* d, uint64_t o, uint64_t n) override { in->copyBufferToBuffer(s, so, d, o, n); }
    void clearBuffer(Buffer* b, uint64_t o, uint64_t n) override { in->clearBuffer(b, o, n); }
    void writeTimestamp(uint32_t i) override { in->writeTimestamp(i); }
};

class TimingDevice final : public Device {
public:
    explicit TimingDevice(std::unique_ptr<Device> d) : in(std::move(d)) {}
    std::unique_ptr<Device> in;
    Counts counts;
    double recordMs = 0, submitMs = 0;
    void reset() { counts = {}; recordMs = submitMs = 0; }

    const Caps& caps() const override { return in->caps(); }
    Texture* createTexture(const TextureDesc& d) override { return in->createTexture(d); }
    Buffer* createBuffer(const BufferDesc& d) override { return in->createBuffer(d); }
    Sampler* createSampler(const SamplerDesc& d) override { return in->createSampler(d); }
    BindGroupLayout* createBindGroupLayout(const BindGroupLayoutDesc& d) override { return in->createBindGroupLayout(d); }
    BindGroup* createBindGroup(const BindGroupDesc& d) override { return in->createBindGroup(d); }
    ShaderModule* createShaderModule(const ShaderModuleDesc& d) override { return in->createShaderModule(d); }
    RenderPipeline* createRenderPipeline(const RenderPipelineDesc& d) override { return in->createRenderPipeline(d); }
    ComputePipeline* createComputePipeline(const ComputePipelineDesc& d) override { return in->createComputePipeline(d); }
    void destroy(Texture* t) override { in->destroy(t); }
    void destroy(Buffer* b) override { in->destroy(b); }
    void destroy(BindGroup* g) override { in->destroy(g); }
    void writeBuffer(Buffer* b, uint64_t o, const void* d, uint64_t n) override { in->writeBuffer(b, o, d, n); }
    void writeTexture(Texture* t, const void* d, uint32_t r) override { in->writeTexture(t, d, r); }
    CommandEncoder* beginCommands() override {
        const auto t0 = Clock::now();
        auto* e = new CountingEncoder;
        e->in = in->beginCommands();
        e->c = &counts;
        e->begun = t0;
        counts.encoders++;
        return e;
    }
    SubmitSerial submit(CommandEncoder* ce) override {
        auto* e = static_cast<CountingEncoder*>(ce);
        const auto t0 = Clock::now();
        recordMs += std::chrono::duration<double, std::milli>(t0 - e->begun).count();
        SubmitSerial s = in->submit(e->in);
        submitMs += msSince(t0);
        delete e;
        return s;
    }
    void wait(SubmitSerial s) override { in->wait(s); }
    const void* mapRead(Buffer* b) override { return in->mapRead(b); }
    void unmap(Buffer* b) override { in->unmap(b); }
    bool readTimestamps(std::span<uint64_t> o) override { return in->readTimestamps(o); }
    bool readTimestamps(uint32_t first, std::span<uint64_t> o) override { return in->readTimestamps(first, o); }
    MemoryStats memoryStats() override { return in->memoryStats(); }
    uint32_t errorCount() override { return in->errorCount(); }
};

bool parseSizeArg(const char* s, uint32_t& w, uint32_t& h) { return sscanf(s, "%ux%u", &w, &h) == 2 && w && h; }

int cmdW3d(int argc, char** argv) {
    const std::string backend = app::argValue(argc, argv, "--backend", "vulkan");
    const std::string shaderDir = app::argValue(argc, argv, "--shader-dir", "out");
    const std::string variant = app::argValue(argc, argv, "--shaders", app::defaultVariant(backend).c_str());
    const std::string listPath = app::argValue(argc, argv, "--list", "w3d.bin");
    RenderOptions opt;
    if (!parseTechnique(app::argValue(argc, argv, "--technique", "peel"), opt.technique)) { fprintf(stderr, "unknown technique\n"); return 2; }
    if (!parseSizeArg(app::argValue(argc, argv, "--size", "1920x1080"), opt.width, opt.height)) { fprintf(stderr, "bad --size\n"); return 2; }
    opt.steps = uint32_t(atoi(app::argValue(argc, argv, "--steps", "1")));
    uint32_t first = 0, count = 1, stride = 1;
    sscanf(app::argValue(argc, argv, "--frames", "0:10:12"), "%u:%u:%u", &first, &count, &stride);
    const uint32_t repeat = uint32_t(atoi(app::argValue(argc, argv, "--repeat", "3")));
    w3d::DisplayList list;
    std::string err;
    if (!w3d::load(list, listPath, &err)) { fprintf(stderr, "cannot load %s: %s\n", listPath.c_str(), err.c_str()); return 2; }
    DeviceOptions dopt;
    dopt.validation = !app::argFlag(argc, argv, "--no-validation");
    TimingDevice dev(app::createDevice(backend, dopt));
    app::ShaderLib lib(&dev, shaderDir, variant);
    Renderer r(&dev, &lib, &list, opt);
    if (!r.ok() || dev.errorCount()) { fprintf(stderr, "renderer setup failed (errors=%u)\n", dev.errorCount()); return 1; }
    printf("backend=%s adapter=\"%s\" technique=%s size=%ux%u steps=%u\n", dev.caps().backend.c_str(), dev.caps().adapter.c_str(), techniqueName(r.options().technique),
           r.options().width, r.options().height, r.options().steps);
    Stat record, submit, cpu, wall;
    Counts last;
    for (uint32_t rep = 0; rep < repeat; ++rep) {
        for (uint32_t k = 0; k < count; ++k) {
            const uint32_t frame = first + k * stride;
            if (frame >= list.header.frameCount) break;
            dev.reset();
            FrameOutput out;
            FrameStats st;
            if (!r.renderFrame(frame, out, st)) { fprintf(stderr, "render failed\n"); return 1; }
            if (rep == 0 && repeat > 1) continue;
            record.add(dev.recordMs);
            submit.add(dev.submitMs);
            cpu.add(dev.recordMs + dev.submitMs);
            wall.add(st.wallMs);
            last = dev.counts;
        }
    }
    printf("W3D backend=%s technique=%s steps=%u frames=%u | %s | %s | %s | %s | per frame: encoders=%" PRIu64 " renderPasses=%" PRIu64 " computePasses=%" PRIu64
           " draws=%" PRIu64 " setBindGroup=%" PRIu64 " setPipeline=%" PRIu64 " dispatches=%" PRIu64 " | record us/draw=%.2f | errors=%u\n",
           dev.caps().backend.c_str(), techniqueName(r.options().technique), r.options().steps, record.n, fmt("cpuMs", cpu).c_str(), fmt("recordMs", record).c_str(),
           fmt("submitMs", submit).c_str(), fmt("frameWallMs", wall, 2).c_str(), last.encoders, last.renderPasses, last.computePasses, last.draws, last.bindGroups, last.pipelines,
           last.dispatches, last.draws ? record.mean() * 1e3 / double(last.draws) : 0.0, dev.errorCount());
    return dev.errorCount() == 0 ? 0 : 1;
}

} // namespace

int cmdDraws(int argc, char** argv) {
    const std::string sub = argc > 2 ? argv[2] : "";
    if (sub == "bench") return cmdBench(argc, argv);
    if (sub == "w3d") return cmdW3d(argc, argv);
    fprintf(stderr, "usage: s3 draws bench|w3d ... (see renderer/draws_bench.cpp)\n");
    return 2;
}

} // namespace s3
