// The hazard battery (gate K2.b): each writer-and-reader pairing across render, compute, copy and upload, read after
// write, write after write and write after read, run under derived synchronisation and in oracle mode on the same
// device; every output must equal its CPU value and be bit-identical between the two (C1 FD7: synchronisation is
// proved by identity, since validation does not see what a wrong derivation misses). Writers spin before they write
// and readers before they read, so a missing dependency shows. Also: the barriers derived synchronisation records,
// counted pass by pass.
#include "battery.h"
#include "palladion/rhi/testing.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"
#include "variants.h"

#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

constexpr uint32_t kSize = 64;       // targets and images are kSize x kSize
constexpr uint32_t kWords = 4096;    // storage buffers hold kSize * kSize words
constexpr uint32_t kRowBytes = 256;  // kSize texels of 4 bytes

// The shaders' arithmetic, on the CPU.
uint32_t spin(uint32_t seed, uint32_t n) {
    uint32_t acc = seed;
    for (uint32_t i = 0; i < n; ++i) acc = acc * 1664525u + 1013904223u;
    return acc;
}
uint32_t word(uint32_t seed, uint32_t i, uint32_t acc) { return (i * 2654435761u) ^ seed ^ acc; }
uint32_t texel(uint32_t seed, uint32_t x, uint32_t y, uint32_t acc) {
    return ((x * 7u + seed + acc) & 255u) | (((y * 13u + seed * 3u) & 255u) << 8) |
           (((x + y + (acc >> 8)) & 255u) << 16) | (255u << 24);
}

using Outputs = std::map<std::string, std::vector<uint32_t>>;

// Every pass the cases use, on one device.
class Rig {
public:
    Device& d;
    uint32_t writeSpin, readSpin;
    // The negative control's rig only (DroppedBarriersAreCaught): a submission the device fails is recorded here (its
    // message) instead of failing the case; what it would have produced reads as lost (an empty result).
    bool tolerateFailures = false;
    std::vector<std::string> failures;

    Rig(Device& dev, uint32_t ws, uint32_t rs) : d(dev), writeSpin(ws), readSpin(rs) {
        lw = keep(createBindGroupLayout(d, sh::hazard(), 0));
        lr = keep(createBindGroupLayout(d, sh::hazard(), 1));
        mod = keep(createShaderModule(d, sh::hazard()));
        writeBuffer = compute("csWriteBuffer");
        writeImage = compute("csWriteImage");
        writeGeometry = compute("csWriteGeometry");
        readBuffer = compute("csReadBuffer");
        readImage = compute("csReadImage");
        readIds = compute("csReadIds");
        static const VertexAttribute attrs[] = {{0, VertexFormat::Float2, 0}, {1, VertexFormat::Uint, 8}};
        static const VertexBufferLayout cellsLayout[] = {{12, StepMode::Vertex, attrs}};
        cells = render("vsCells", "fsCells", cellsLayout);
        storageCells = render("vsStorageCells", "fsCells");
        spinWord = render("vsFullscreen", "fsSpinWord");
        spinWordDepth = render("vsSquare", "fsSpinWord", {}, CompareOp::Less, true);
        constSquare = render("vsSquare", "fsConst");
        constBehindDepth = render("vsFullscreen", "fsConst", {}, CompareOp::Less, false);
        writeStorage = render("vsFullscreen", "fsWriteStorage", {}, CompareOp::Always, false, 0);
        sample = render("vsFullscreen", "fsSample");
        // The resource table of resources.slang (group 3), read by csTable.
        for (uint32_t g = 0; g < 4; ++g) lt[g] = keep(createBindGroupLayout(d, sh::resources(), g));
        tableMod = keep(createShaderModule(d, sh::resources()));
        if (tableMod) {
            ComputePipelineDesc cd;
            cd.compute = {tableMod, "csTable"};
            cd.bindGroupLayouts = lt;
            cd.label = "csTable";
            readTable = keep(d.createComputePipeline(cd));
        }
        tableTexel = keep(d.createTexture({Format::RGBA8Unorm, 1, 1, 1, kTexSampled | kTexCopyDst, "table texel"}));
        tableSampler = keep(d.createSampler({}));
        if (tableTexel) d.writeTexture(tableTexel, kTableTexel, 4);
        dummyData = storage();
        dummyImage = image();
        dummyIds = target();
        dummyOut = storage();
    }
    ~Rig() {
        for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    }
    bool ok() const {
        return lw && lr && mod && readTable && tableTexel && tableSampler &&
               writeBuffer && writeImage && writeGeometry && readBuffer && readImage && readIds &&
               cells && storageCells && spinWord && spinWordDepth && constSquare && constBehindDepth && writeStorage &&
               sample;
    }

    // Resources (zero-filled where read before written).
    Buffer* uniform(uint32_t seed, uint32_t width, uint32_t spinCount) {
        const uint32_t p[4] = {seed, width, spinCount, 0};
        Buffer* b = keep(d.createBuffer({16, kBufUniform | kBufCopyDst, "u"}));
        d.writeBuffer(b, 0, p, 16);
        return b;
    }
    Buffer* storage(uint32_t extra = 0, const char* label = "data") {
        Buffer* b = keep(d.createBuffer({kWords * 4, kBufStorage | kBufCopySrc | kBufCopyDst | extra, label}));
        static const std::vector<uint32_t> zeros(kWords, 0);
        d.writeBuffer(b, 0, zeros.data(), kWords * 4);
        return b;
    }
    Buffer* readback() { return keep(d.createBuffer({kWords * 4, kBufReadback | kBufCopyDst, "readback"})); }
    Buffer* bulk(uint64_t size) { return keep(d.createBuffer({size, kBufStorage | kBufCopyDst, "bulk"})); }
    Texture* image() {
        return keep(d.createTexture({Format::RGBA8Unorm, kSize, kSize, 1, kTexStorage | kTexSampled | kTexCopySrc, "image"}));
    }
    Texture* target() {
        return keep(d.createTexture(
            {Format::R32Uint, kSize, kSize, 1, kTexRenderAttachment | kTexSampled | kTexCopySrc, "target"}));
    }
    Texture* uploadTarget() {
        return keep(d.createTexture({Format::R32Uint, kSize, kSize, 1,
                                     kTexRenderAttachment | kTexSampled | kTexCopySrc | kTexCopyDst, "upload target"}));
    }
    Texture* depth() { return keep(d.createTexture({Format::Depth32Float, kSize, kSize, 1, kTexRenderAttachment, "depth"})); }
    BindGroup* writer(Buffer* u, Buffer* data = nullptr, Texture* img = nullptr) {
        const BindGroupEntry e[] = {bindBuffer(0, u), bindBuffer(1, data ? data : dummyData),
                                    bindTexture(2, img ? img : dummyImage)};
        return keep(d.createBindGroup({lw, e, "writer"}));
    }
    BindGroup* reader(Buffer* u, Buffer* data, Texture* img, Texture* ids, Buffer* out) {
        const BindGroupEntry e[] = {bindBuffer(0, u), bindBuffer(1, data ? data : dummyData),
                                    bindTexture(2, img ? img : dummyImage), bindTexture(3, ids ? ids : dummyIds),
                                    bindBuffer(4, out ? out : dummyOut)};
        return keep(d.createBindGroup({lr, e, "reader"}));
    }

    // A table of 256 copies of the texel, three copies of `data` and the sampler, written into `out` by csTable.
    BindGroup* table(Buffer* data, Buffer* out) {
        std::vector<BindGroupEntry> e;
        for (uint32_t i = 0; i < 256; ++i) e.push_back(bindTexture(0, tableTexel)), e.back().arrayElement = i;
        for (uint32_t i = 0; i < 3; ++i) e.push_back(bindBuffer(1, data)), e.back().arrayElement = i;
        for (uint32_t i = 0; i < 2; ++i) e.push_back(bindSampler(2, tableSampler)), e.back().arrayElement = i;
        e.push_back(bindBuffer(3, out));
        return keep(d.createBindGroup({lt[3], e, "table"}));
    }
    static constexpr uint8_t kTableTexel[4] = {1, 2, 3, 4};

    // Recording.
    void dispatch(CommandEncoder* enc, ComputePipeline* p, BindGroup* g, uint32_t index, uint32_t x, uint32_t y = 1) {
        BindGroup* gs[] = {g};
        ComputePass* c = enc->beginComputePass({gs, "hazard compute"});
        c->setPipeline(p);
        c->setBindGroup(index, g);
        c->dispatch(x, y);
        c->end();
    }
    struct Draw {
        RenderPipeline* pipe = nullptr;
        Texture* target = nullptr;
        LoadOp load = LoadOp::Clear;
        Texture* depth = nullptr;
        bool depthReadOnly = false;
        BindGroup* group = nullptr;
        uint32_t groupIndex = 0;
        Buffer* vertices = nullptr;  // drawn indexed from word 768 of the same buffer
        uint32_t count = 3;
        uint32_t instances = 1;
        bool drawNothing = false;  // the pass declares its uses and records no draw
    };
    void draw(CommandEncoder* enc, const Draw& w) {
        ColorAttachment ca[1];
        ca[0].texture = w.target;
        ca[0].load = w.load;
        RenderPassDesc rp;
        rp.color = ca;
        if (w.depth) {
            rp.depth.texture = w.depth;
            rp.depth.readOnly = w.depthReadOnly;
            rp.depth.clear = 1.0f;
            rp.depth.load = w.depthReadOnly ? LoadOp::Load : LoadOp::Clear;
        }
        BindGroup* gs[] = {w.group};
        Buffer* vbs[] = {w.vertices};
        if (w.group) rp.bindGroups = gs;
        if (w.vertices) rp.vertexBuffers = rp.indexBuffers = vbs;
        rp.label = "hazard render";
        RenderPass* p = enc->beginRenderPass(rp);
        p->setPipeline(w.pipe);
        if (w.group) p->setBindGroup(w.groupIndex, w.group);
        if (w.drawNothing) {
        } else if (w.vertices) {
            p->setVertexBuffer(0, w.vertices);
            p->setIndexBuffer(w.vertices, IndexType::Uint32, 768 * 4);
            p->drawIndexed(w.count, w.instances);
        } else {
            p->draw(w.count, w.instances);
        }
        p->end();
    }
    // Submits and waits; false when the device failed the submission and the rig tolerates it (else it throws).
    bool run(CommandEncoder* enc) {
        try {
            d.wait(d.submit(enc));
            return true;
        } catch (const SubmissionFailed& f) {
            if (!tolerateFailures) throw;
            failures.emplace_back(f.what());
            return false;
        }
    }
    // Submits, waits, and returns the words of `rb`: none when they are lost to a failed submission (this one, or an
    // earlier one that wrote `rb`, which mapRead refuses).
    std::vector<uint32_t> finish(CommandEncoder* enc, Buffer* rb, uint32_t words = kWords) {
        if (!run(enc)) return {};
        const auto* p = static_cast<const uint32_t*>(d.mapRead(rb));
        if (!p) return {};
        return std::vector<uint32_t>(p, p + words);
    }

    BindGroupLayout *lw = nullptr, *lr = nullptr, *lt[4] = {};
    ShaderModule *mod = nullptr, *tableMod = nullptr;
    ComputePipeline* readTable = nullptr;
    Texture* tableTexel = nullptr;
    Sampler* tableSampler = nullptr;
    ComputePipeline *writeBuffer, *writeImage, *writeGeometry, *readBuffer, *readImage, *readIds;
    RenderPipeline *cells, *storageCells, *spinWord, *spinWordDepth, *constSquare, *constBehindDepth, *writeStorage,
        *sample;
    Buffer *dummyData, *dummyOut;
    Texture *dummyImage, *dummyIds;

private:
    std::vector<std::function<void()>> cleanup;
    template <class T>
    T* keep(T* x) {
        if (x) cleanup.push_back([this, x] { d.destroy(x); });
        return x;
    }
    // Every pipeline takes both groups: every entry point's Metal code declares both.
    ComputePipeline* compute(const char* entry) {
        BindGroupLayout* ls[] = {lw, lr};
        ComputePipelineDesc cd;
        cd.compute = {mod, entry};
        cd.bindGroupLayouts = ls;
        cd.label = entry;
        return keep(d.createComputePipeline(cd));
    }
    RenderPipeline* render(const char* vs, const char* fs, std::span<const VertexBufferLayout> vl = {},
                           CompareOp depthCompare = CompareOp::Always, bool depthWrite = false, uint32_t writeMask = 0xF,
                           bool withDepth = false) {
        BindGroupLayout* ls[] = {lw, lr};
        ColorTargetState ct[1] = {colorTarget(Format::R32Uint)};
        ct[0].writeMask = writeMask;
        RenderPipelineDesc pd;
        pd.vertex = {mod, vs};
        pd.fragment = {mod, fs};
        pd.bindGroupLayouts = ls;
        pd.vertexBuffers = vl;
        pd.colorTargets = ct;
        if (depthCompare != CompareOp::Always || withDepth) {
            pd.depth.format = Format::Depth32Float;
            pd.depth.compare = depthCompare;
            pd.depth.writeEnabled = depthWrite;
        }
        pd.label = fs;
        return keep(d.createRenderPipeline(pd));
    }
};

// What one case produced, and what it must be.
struct Result {
    std::vector<uint32_t> got, want;
};
using Results = std::map<std::string, Result>;

Results runCases(Rig& r) {
    Results out;
    const uint32_t ws = r.writeSpin, rs = r.readSpin;
    auto readWords = [&](CommandEncoder* enc, Buffer* src) {
        Buffer* rb = r.readback();
        enc->copyBufferToBuffer(src, 0, rb, 0, kWords * 4);
        return r.finish(enc, rb);
    };
    auto readTexture = [&](CommandEncoder* enc, Texture* t) {
        Buffer* rb = r.readback();
        enc->copyTextureToBuffer(t, rb, 0, kRowBytes);
        return r.finish(enc, rb);
    };
    auto words = [&](uint32_t seed, uint32_t count, uint32_t spinCount, auto f) {
        const uint32_t acc = spin(seed, spinCount);
        std::vector<uint32_t> w(kWords, 0);
        for (uint32_t i = 0; i < count; ++i) w[i] = f(word(seed, i, acc));
        return w;
    };
    auto pixels = [&](auto f) {
        std::vector<uint32_t> w(kWords);
        for (uint32_t y = 0; y < kSize; ++y)
            for (uint32_t x = 0; x < kSize; ++x) w[y * kSize + x] = f(x, y);
        return w;
    };
    auto times3 = [](uint32_t v) { return v * 3u + 1u; };
    auto same = [](uint32_t v) { return v; };
    auto cellColor = [&](uint32_t seed) {
        const uint32_t acc = spin(seed, ws);
        return pixels([&](uint32_t x, uint32_t y) { return word(seed, (y / 8) * 8 + x / 8, acc); });
    };
    auto fullWord = [&](uint32_t seed) {
        const uint32_t acc = spin(seed, ws);
        return pixels([&](uint32_t x, uint32_t y) { return word(seed, y * kSize + x, acc); });
    };
    auto inSquare = [](uint32_t x, uint32_t y) { return x >= 16 && x < 48 && y >= 16 && y < 48; };

    {  // compute writes a buffer, compute reads it (same submission)
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(11, 256, ws), x), 0, 4);
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, rs), x, nullptr, nullptr, o), 1, 4);
        out["compute-buffer>compute"] = {readWords(enc, o), words(11, 256, ws, times3)};
    }
    {  // the same across two submissions, with no wait between them
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(12, 256, ws), x), 0, 4);
        r.d.submit(enc);
        enc = r.d.beginCommands();
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, rs), x, nullptr, nullptr, o), 1, 4);
        out["compute-buffer>compute, next submission"] = {readWords(enc, o), words(12, 256, ws, times3)};
    }
    {  // compute writes a storage texture, compute loads it
        Texture* img = r.image();
        Buffer* o = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeImage, r.writer(r.uniform(13, kSize, ws), nullptr, img), 0, 8, 8);
        r.dispatch(enc, r.readImage, r.reader(r.uniform(0, kSize, rs), nullptr, img, nullptr, o), 1, 8, 8);
        const uint32_t acc = spin(13, ws);
        out["compute-image>compute"] = {readWords(enc, o), pixels([&](uint32_t x, uint32_t y) { return texel(13, x, y, acc); })};
    }
    {  // compute writes a storage texture and a buffer, the fragment stage reads both
        Texture* img = r.image();
        Buffer* x = r.storage();
        Texture* t = r.target();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeImage, r.writer(r.uniform(14, kSize, ws), nullptr, img), 0, 8, 8);
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(15, 256, ws), x), 0, 4);
        r.draw(enc, {.pipe = r.sample, .target = t, .group = r.reader(r.uniform(0, kSize, rs), x, img, nullptr, nullptr), .groupIndex = 1});
        const uint32_t ai = spin(14, ws), ab = spin(15, ws);
        out["compute-image+buffer>fragment"] = {readTexture(enc, t), pixels([&](uint32_t x, uint32_t y) {
                                                    return texel(14, x, y, ai) ^ word(15, (y * kSize + x) & 255u, ab);
                                                })};
    }
    {  // compute writes a storage texture, a copy reads it
        Texture* img = r.image();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeImage, r.writer(r.uniform(16, kSize, ws), nullptr, img), 0, 8, 8);
        const uint32_t acc = spin(16, ws);
        out["compute-image>copy"] = {readTexture(enc, img), pixels([&](uint32_t x, uint32_t y) { return texel(16, x, y, acc); })};
    }
    {  // compute writes vertices and indices, a render pass draws from them
        Buffer* g = r.storage(kBufVertex | kBufIndex);
        Texture* t = r.target();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeGeometry, r.writer(r.uniform(17, 64, ws), g), 0, 1);
        r.draw(enc, {.pipe = r.cells, .target = t, .vertices = g, .count = 384});
        out["compute-vertices>draw"] = {readTexture(enc, t), cellColor(17)};
    }
    {  // compute writes a buffer, the vertex shader reads it
        Buffer* x = r.storage();
        Texture* t = r.target();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(18, 64, ws), x), 0, 1);
        r.draw(enc, {.pipe = r.storageCells, .target = t, .group = r.reader(r.uniform(0, 64, 0), x, nullptr, nullptr, nullptr), .groupIndex = 1, .count = 384});
        const uint32_t acc = spin(18, ws);
        out["compute-buffer>vertex-shader"] = {readTexture(enc, t), pixels([&](uint32_t x, uint32_t y) {
                                                   return word(18, (y / 8) * 8 + x / 8, acc);
                                               })};
    }
    {  // a render pass writes an attachment, compute loads it
        Texture* t = r.target();
        Buffer* o = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.draw(enc, {.pipe = r.spinWord, .target = t, .group = r.writer(r.uniform(19, kSize, ws))});
        r.dispatch(enc, r.readIds, r.reader(r.uniform(0, kSize, rs), nullptr, nullptr, t, o), 1, 8, 8);
        out["render>compute"] = {readWords(enc, o), fullWord(19)};
    }
    {  // a render pass writes an attachment, the next one loads it and draws over part
        Texture* t = r.target();
        CommandEncoder* enc = r.d.beginCommands();
        r.draw(enc, {.pipe = r.spinWord, .target = t, .group = r.writer(r.uniform(20, kSize, ws))});
        r.draw(enc, {.pipe = r.constSquare, .target = t, .load = LoadOp::Load, .count = 6});
        std::vector<uint32_t> want = fullWord(20);
        for (uint32_t y = 0; y < kSize; ++y)
            for (uint32_t x = 0; x < kSize; ++x)
                if (inSquare(x, y)) want[y * kSize + x] = 7;
        out["render>render-load"] = {readTexture(enc, t), want};
    }
    {  // a render pass writes an attachment, a copy reads it
        Texture* t = r.target();
        CommandEncoder* enc = r.d.beginCommands();
        r.draw(enc, {.pipe = r.spinWord, .target = t, .group = r.writer(r.uniform(21, kSize, ws))});
        out["render>copy"] = {readTexture(enc, t), fullWord(21)};
    }
    {  // a render pass writes an attachment and stays in flight; the next batch uploads into it twice, then a copy
       // reads it: the second upload waits for the first within the uploads' own encoder, and both for the render pass
        Texture* t = r.uploadTarget();
        CommandEncoder* enc = r.d.beginCommands();
        r.draw(enc, {.pipe = r.spinWord, .target = t, .group = r.writer(r.uniform(36, kSize, ws))});
        r.d.submit(enc);
        std::vector<uint32_t> a(kSize * kSize), b(kSize * kSize);
        for (uint32_t i = 0; i < kSize * kSize; ++i) a[i] = i * 29u + 7u, b[i] = i * 43u + 11u;
        r.d.writeTexture(t, a.data(), kRowBytes);
        r.d.writeTexture(t, b.data(), kRowBytes);
        enc = r.d.beginCommands();
        out["render in flight>two uploads>copy"] = {readTexture(enc, t), b};
    }
    {  // the fragment stage writes storage, compute reads it
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        Texture* t = r.target();
        CommandEncoder* enc = r.d.beginCommands();
        r.draw(enc, {.pipe = r.writeStorage, .target = t, .group = r.writer(r.uniform(22, kSize, ws), x)});
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, kWords, rs), x, nullptr, nullptr, o), 1, kWords / 64);
        out["fragment-storage>compute"] = {readWords(enc, o), words(22, kWords, ws, times3)};
    }
    {  // a depth-writing pass, then a pass that tests against it read-only
        Texture* z = r.depth();
        Texture* t0 = r.target();
        Texture* t = r.target();
        CommandEncoder* enc = r.d.beginCommands();
        r.draw(enc, {.pipe = r.spinWordDepth, .target = t0, .depth = z, .group = r.writer(r.uniform(23, kSize, ws)), .count = 6});
        r.draw(enc, {.pipe = r.constBehindDepth, .target = t, .depth = z, .depthReadOnly = true});
        out["depth>depth-test"] = {readTexture(enc, t),
                                   pixels([&](uint32_t x, uint32_t y) { return inSquare(x, y) ? 0u : 7u; })};
    }
    {  // compute writes, a copy moves it, compute reads the copy
        Buffer* s = r.storage();
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(24, 256, ws), s), 0, 4);
        enc->copyBufferToBuffer(s, 0, x, 0, kWords * 4);
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, rs), x, nullptr, nullptr, o), 1, 4);
        out["copy>compute"] = {readWords(enc, o), words(24, 256, ws, times3)};
    }
    {  // compute writes geometry, a copy moves it, a render pass draws from the copy
        Buffer* g = r.storage(kBufVertex | kBufIndex);
        Buffer* g2 = r.storage(kBufVertex | kBufIndex);
        Texture* t = r.target();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeGeometry, r.writer(r.uniform(25, 64, ws), g), 0, 1);
        enc->copyBufferToBuffer(g, 0, g2, 0, kWords * 4);
        r.draw(enc, {.pipe = r.cells, .target = t, .vertices = g2, .count = 384});
        out["copy>vertex-input"] = {readTexture(enc, t), cellColor(25)};
    }
    {  // compute writes, a clear overwrites part, compute reads
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(26, 256, ws), x), 0, 4);
        enc->clearBuffer(x, 0, 512);
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, rs), x, nullptr, nullptr, o), 1, 4);
        std::vector<uint32_t> want = words(26, 256, ws, times3);
        for (uint32_t i = 0; i < 128; ++i) want[i] = 1;
        out["clear>compute"] = {readWords(enc, o), want};
    }
    {  // an upload, then compute reads it; an upload into what the open encoder already read, which it then reads
        std::vector<uint32_t> a(kWords), b(kWords);
        for (uint32_t i = 0; i < kWords; ++i) a[i] = i * 77u + 5u, b[i] = i * 91u + 3u;
        // Work in flight, so every upload below is staged (Metal writes memory directly only when nothing is in
        // flight or queued), and two land in one buffer in one batch.
        CommandEncoder* busy = r.d.beginCommands();
        r.dispatch(busy, r.writeBuffer, r.writer(r.uniform(99, 256, 20 * ws), r.storage()), 0, 4);
        r.d.submit(busy);
        Buffer* x = r.storage();
        Buffer* y = r.storage();
        Buffer* ox = r.storage();
        Buffer* oy = r.storage();
        Buffer* uy = r.uniform(0, 256, rs);
        CommandEncoder* enc = r.d.beginCommands();
        r.d.writeBuffer(x, 0, a.data(), kWords * 4);
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, rs), x, nullptr, nullptr, ox), 1, 4);
        r.dispatch(enc, r.readBuffer, r.reader(uy, y, nullptr, nullptr, oy), 1, 4);
        r.d.writeBuffer(y, 0, b.data(), kWords * 4);  // runs before the encoder: the dispatch above finds b
        enc->copyBufferToBuffer(oy, 0, x, 0, kWords * 4);
        std::vector<uint32_t> wantX(kWords, 0), wantY(kWords, 0);
        for (uint32_t i = 0; i < 256; ++i) wantX[i] = a[i] * 3u + 1u, wantY[i] = b[i] * 3u + 1u;
        Buffer* rb = r.readback();
        enc->copyBufferToBuffer(ox, 0, rb, 0, kWords * 4);
        out["upload>compute"] = {r.finish(enc, rb), wantX};
        enc = r.d.beginCommands();
        out["upload-after-use>compute"] = {readWords(enc, x), wantY};
    }
    {  // write after read: a slow reader, then a copy overwrites what it reads, then a second reader
        Buffer* x = r.storage();
        Buffer* s = r.storage();
        Buffer* oa = r.storage();
        Buffer* ob = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(27, 256, ws), x), 0, 4);
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(28, 256, 0), s), 0, 4);
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, ws), x, nullptr, nullptr, oa), 1, 4);
        enc->copyBufferToBuffer(s, 0, x, 0, kWords * 4);
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, 0), x, nullptr, nullptr, ob), 1, 4);
        enc->copyBufferToBuffer(ob, 0, oa, 1024 * 4, 1024 * 4);  // both answers in one buffer
        std::vector<uint32_t> want = words(27, 256, ws, times3);
        std::vector<uint32_t> second = words(28, 256, 0, times3);
        std::copy(second.begin(), second.begin() + 1024, want.begin() + 1024);
        out["write-after-read"] = {readWords(enc, oa), want};
    }
    {  // write after write on a storage texture: a slow write, then a fast one
        Texture* img = r.image();
        Buffer* o = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeImage, r.writer(r.uniform(29, kSize, ws), nullptr, img), 0, 8, 8);
        r.dispatch(enc, r.writeImage, r.writer(r.uniform(30, kSize, 0), nullptr, img), 0, 8, 8);
        r.dispatch(enc, r.readImage, r.reader(r.uniform(0, kSize, 0), nullptr, img, nullptr, o), 1, 8, 8);
        const uint32_t acc = spin(30, 0);
        out["write-after-write image"] = {readWords(enc, o), pixels([&](uint32_t x, uint32_t y) { return texel(30, x, y, acc); })};
    }
    {  // write after read across submissions: a slow reader, then the next submission overwrites
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(31, 256, 0), x), 0, 4);
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, ws), x, nullptr, nullptr, o), 1, 4);
        r.d.submit(enc);
        enc = r.d.beginCommands();
        enc->clearBuffer(x, 0, kWords * 4);
        out["write-after-read, next submission"] = {readWords(enc, o), words(31, 256, 0, times3)};
    }
    {  // two readers of one write, each its own pass (on Metal, its own encoder): a slow write, then two fast reads
        Buffer* x = r.storage();
        Buffer* o1 = r.storage();
        Buffer* o2 = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(32, 256, ws), x), 0, 4);
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, 0), x, nullptr, nullptr, o1), 1, 4);
        r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, 0), x, nullptr, nullptr, o2), 1, 4);
        enc->copyBufferToBuffer(o2, 0, o1, 1024 * 4, 1024 * 4);  // both answers in one buffer
        std::vector<uint32_t> want = words(32, 256, ws, times3);
        std::copy(want.begin(), want.begin() + 1024, want.begin() + 1024);
        out["two readers>separate passes"] = {readWords(enc, o1), want};
    }
    // Two readers of different kinds, each in its own encoder and submission after the writer's (three in all, no wait
    // between them): compute then the vertex shader, and the vertex shader then compute. Both outputs are read back.
    for (const bool computeFirst : {true, false}) {
        const uint32_t seed = computeFirst ? 35 : 36;
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        Texture* t = r.target();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(seed, 64, ws), x), 0, 1);
        r.d.submit(enc);
        auto computeReader = [&] {
            CommandEncoder* e = r.d.beginCommands();
            r.dispatch(e, r.readBuffer, r.reader(r.uniform(0, 64, 0), x, nullptr, nullptr, o), 1, 1);
            r.d.submit(e);
        };
        auto renderReader = [&] {
            CommandEncoder* e = r.d.beginCommands();
            r.draw(e, {.pipe = r.storageCells,
                       .target = t,
                       .group = r.reader(r.uniform(0, 64, 0), x, nullptr, nullptr, nullptr),
                       .groupIndex = 1,
                       .count = 384});
            r.d.submit(e);
        };
        if (computeFirst) computeReader(), renderReader();
        else renderReader(), computeReader();
        Buffer* ro = r.readback();
        Buffer* rt = r.readback();
        enc = r.d.beginCommands();
        enc->copyBufferToBuffer(o, 0, ro, 0, kWords * 4);
        enc->copyTextureToBuffer(t, rt, 0, kRowBytes);
        std::vector<uint32_t> got = r.finish(enc, ro);
        const auto* tp = got.empty() ? nullptr : static_cast<const uint32_t*>(r.d.mapRead(rt));
        if (tp)
            got.insert(got.end(), tp, tp + kWords);
        else
            got.clear();  // lost to a failed submission
        std::vector<uint32_t> want = words(seed, 64, ws, times3);
        const uint32_t acc = spin(seed, ws);
        const std::vector<uint32_t> cells =
            pixels([&](uint32_t px, uint32_t py) { return word(seed, (py / 8) * 8 + px / 8, acc); });
        want.insert(want.end(), cells.begin(), cells.end());
        out[computeFirst ? "two readers>compute then vertex, three submissions"
                         : "two readers>vertex then compute, three submissions"] = {got, want};
    }
    // One table group used again and again: a slow write into its buffer, then dispatches through the same group in
    // the first submission (twice), in a second submitted before the first completes, and in a third after both have.
    // Each dispatch's output is copied out before the next overwrites it.
    {
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(33, 256, ws), x), 0, 4);
        BindGroup* table = r.table(x, o);  // made after the write was recorded: its first pass waits for it
        std::vector<Buffer*> copies;
        auto use = [&](CommandEncoder* e) {
            BindGroup* gs[] = {table};
            ComputePass* c = e->beginComputePass({gs, "table"});
            c->setPipeline(r.readTable);
            c->setBindGroup(3, table);
            c->dispatch(4);
            c->end();
            copies.push_back(r.storage());
            e->copyBufferToBuffer(o, 0, copies.back(), 0, 1024 * 4);
        };
        use(enc);
        use(enc);
        r.d.submit(enc);
        enc = r.d.beginCommands();
        use(enc);  // the first submission may still run
        r.run(enc);
        enc = r.d.beginCommands();
        use(enc);  // both have completed
        for (size_t i = 1; i < copies.size(); ++i)  // all four answers in the first copy, 1024 words apart
            enc->copyBufferToBuffer(copies[i], 0, copies[0], i * 1024 * 4, 1024 * 4);
        const uint32_t acc = spin(33, ws);
        std::vector<uint32_t> want(kWords, 0);
        for (uint32_t i = 0; i < kWords; ++i)  // codes(texel) + the buffer's first four words, per element
            want[i] = Rig::kTableTexel[i % 4] + word(33, i % 4, acc);
        out["table>one group, four passes, three submissions"] = {readWords(enc, copies[0]), want};
    }
    // A slow write into a table's buffer; a pass declares the table and dispatches nothing; the host waits for the
    // submission; in the next one a reader of the table declares nothing of it. On Metal the reader's only ordering
    // and visibility for that write is what settled the table at the idle pass (a producer barrier with device
    // visibility; completion makes nothing visible), which the bytes do not show on the hardware measured (Apple M1
    // Max): the symbolic checker's SyncTables case is the evidence.
    {
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(36, 256, ws), x), 0, 4);
        BindGroup* table = r.table(x, o);
        BindGroup* gs[] = {table};
        if (ComputePass* c = enc->beginComputePass({gs, "table, idle"})) c->end();
        r.run(enc);
        enc = r.d.beginCommands();
        ComputePass* c = enc->beginComputePass({gs, "table"});
        c->setPipeline(r.readTable);
        c->setBindGroup(3, table);
        c->dispatch(4);
        c->end();
        const uint32_t acc = spin(36, ws);
        std::vector<uint32_t> want(kWords, 0);
        for (uint32_t i = 0; i < 1024; ++i) want[i] = Rig::kTableTexel[i % 4] + word(36, i % 4, acc);
        out["table>declared by an idle pass, read after a completion"] = {readWords(enc, o), want};
    }
    // A slow compute write, then a pass that declares a write of the buffer but runs no work in that stage, then a
    // reader. The reader must still wait for the compute write itself: no work ran in the declared stage to carry an
    // ordering through it (on Metal, two barriers do not combine through a stage in which nothing ran).
    enum class Middle { NoDraw, IncompletePrimitive, ZeroInstances, EmptyNativeVertex, EmptyNativeFragment };
    auto declaredButIdle = [&](uint32_t seed, Middle middle, bool computeReader, const char* name) {
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        Texture* t = r.target();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(seed, 256, ws), x), 0, 4);
        if (middle == Middle::EmptyNativeVertex || middle == Middle::EmptyNativeFragment) {
            const NativeUse uses[] = {{nullptr, x, Access::Write,
                                       middle == Middle::EmptyNativeVertex ? kNativeVertex : kNativeFragment}};
            NativePass* np = enc->beginNativePass({uses, "empty native pass"});
            if (np) np->end();
        } else {
            // fsWriteStorage writes the group's buffer from the fragment stage, which the pass declares.
            r.draw(enc, {.pipe = r.writeStorage,
                         .target = t,
                         .group = r.writer(r.uniform(0, kSize, 0), x),
                         .count = middle == Middle::IncompletePrimitive ? 2u : 3u,  // two vertices: no triangle
                         .instances = middle == Middle::ZeroInstances ? 0u : 1u,
                         .drawNothing = middle == Middle::NoDraw});
        }
        if (computeReader) {
            r.dispatch(enc, r.readBuffer, r.reader(r.uniform(0, 256, 0), x, nullptr, nullptr, o), 1, 4);
            out[name] = {readWords(enc, o), words(seed, 256, ws, times3)};
        } else {
            out[name] = {readWords(enc, x), words(seed, 256, ws, same)};
        }
    };
    declaredButIdle(40, Middle::NoDraw, false, "declared write, no draw>copy");
    declaredButIdle(41, Middle::IncompletePrimitive, false, "declared write, no primitive>copy");
    declaredButIdle(42, Middle::IncompletePrimitive, true, "declared write, no primitive>compute");
    declaredButIdle(43, Middle::ZeroInstances, false, "declared write, zero instances>copy");
    declaredButIdle(44, Middle::EmptyNativeVertex, false, "empty native pass, vertex write>copy");
    declaredButIdle(45, Middle::EmptyNativeFragment, true, "empty native pass, fragment write>compute");
    {  // a pass declares a write but runs nothing, then an upload staged while the encoder is open (it runs before the
       // encoder, behind large uploads), then a reader: it must wait for the upload's copy itself
        std::vector<uint32_t> a(kWords);
        for (uint32_t i = 0; i < kWords; ++i) a[i] = i * 53u + 9u;
        // X is created idle (written directly, so no earlier copy of it is pending), then work goes in flight, so
        // the uploads below are staged.
        r.run(r.d.beginCommands());
        Buffer* x = r.storage();
        Buffer* o = r.storage();
        Buffer* busyOut = r.storage();
        Buffer* ru = r.uniform(0, 256, 0);  // the reader's own uniform: a staged copy of it would order X's too
        CommandEncoder* busy = r.d.beginCommands();
        r.dispatch(busy, r.writeBuffer, r.writer(r.uniform(98, 256, 20 * ws), busyOut), 0, 4);
        r.d.submit(busy);
        constexpr uint64_t kBulk = 16ull << 20;
        Buffer* bulk = r.bulk(kBulk);
        static const std::vector<uint8_t> bulkBytes(kBulk, 0x5a);
        CommandEncoder* enc = r.d.beginCommands();
        const NativeUse uses[] = {{nullptr, x, Access::Write, kNativeFragment}};
        if (NativePass* np = enc->beginNativePass({uses, "empty native pass"})) np->end();
        for (int i = 0; i < 6; ++i) r.d.writeBuffer(bulk, 0, bulkBytes.data(), kBulk);
        r.d.writeBuffer(x, 0, a.data(), kWords * 4);
        r.dispatch(enc, r.readBuffer, r.reader(ru, x, nullptr, nullptr, o), 1, 4);
        std::vector<uint32_t> want(kWords, 0);
        for (uint32_t i = 0; i < 256; ++i) want[i] = a[i] * 3u + 1u;
        out["empty native pass, fragment write, late upload>compute"] = {readWords(enc, o), want};
    }
    {  // compute writes a buffer, then a native pass copies within it (it reads what it writes)
        Buffer* x = r.storage();
        CommandEncoder* enc = r.d.beginCommands();
        r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(34, 256, ws), x), 0, 4);
        const bool recorded = nativeCopyWithin(r.d, enc, x, 0, 2048 * 4, 256 * 4);
        std::vector<uint32_t> want = words(34, 256, ws, same);
        std::copy(want.begin(), want.begin() + 256, want.begin() + 2048);
        std::vector<uint32_t> got = readWords(enc, x);
        if (!recorded) got.clear();
        out["compute>native copy within the buffer"] = {got, want};
    }
    return out;
}

class Hazards : public Case {};

uint32_t mismatches(const Result& r) {
    uint32_t n = 0;
    for (size_t i = 0; i < r.got.size() && i < r.want.size(); ++i) n += r.got[i] != r.want[i];
    return n + uint32_t(r.got.size() != r.want.size());
}

TEST_F(Hazards, DerivedSynchronisationGivesTheOraclesResults) {
    constexpr uint32_t kWriteSpin = 20000, kReadSpin = 2000;
    Results derived, oracle;
    {
        Rig r(dev(), kWriteSpin, kReadSpin);
        ASSERT_TRUE(r.ok());
        derived = runCases(r);
    }
    std::vector<std::string> oracleErrors;
    DeviceOptions o;
    o.sync = SyncMode::Oracle;
    o.onError = [&](const char* m) { oracleErrors.emplace_back(m); };
    std::unique_ptr<Device> od = makeDevice(o);
    ASSERT_TRUE(od);
    {
        Rig r(*od, kWriteSpin, kReadSpin);
        ASSERT_TRUE(r.ok());
        oracle = runCases(r);
    }
    EXPECT_EQ(od->errorCount(), 0u) << (oracleErrors.empty() ? "" : oracleErrors.front());
    EXPECT_GE(od->syncCounters().fullBarriers, od->syncCounters().passes) << "a full barrier before every pass and copy";
    ASSERT_EQ(derived.size(), oracle.size());
    for (auto& [name, res] : derived) {
        EXPECT_EQ(mismatches(res), 0u) << name << ": derived synchronisation, words off their CPU value";
        EXPECT_EQ(mismatches(oracle[name]), 0u) << name << ": oracle mode, words off their CPU value";
        EXPECT_TRUE(res.got == oracle[name].got) << name << ": derived and oracle differ";
    }
    recordObservation("hazard.cases", std::to_string(derived.size()));
}

// The submissions after serial `after`, through the device's last, that failed: each serial asked (failedBetween), so a
// submission no one waited on counts too.
uint32_t failedIn(Device& d, SubmitSerial after) {
    uint32_t n = 0;
    for (SubmitSerial s = after + 1; s <= d.lastSubmitted(); ++s) n += d.failedBetween(s - 1, s);
    return n;
}

// The negative control: the derivation runs, no dependency is recorded. The battery must see it. Its races are between
// passes on the GPU, which neither the completion timeline nor program order (handoff_test.cpp) can show; any one of
// its cases going wrong, a validation error, or a submission the device fails (on Metal a racing command buffer can end
// in an error, MTL4CommandQueueErrorDomain) suffices. A failed submission is seen only here: the rig tolerates it in
// this case alone (Rig::tolerateFailures), and anywhere else in the battery it fails its case. The run goes on after
// one (the device stays usable: rhi.h, SubmitOutcome). Failed submissions are counted exactly, every one of the run's
// serials asked, waited on or not. A case that read no words is counted as lost: its readback's own submission
// failed, or an earlier failed one wrote that readback (mapRead refuses it). Stale words that an earlier failed
// submission left in a buffer reach "wrong" only where mapRead does not refuse them (a buffer the case copied from,
// not its readback); either way the run was seen.
TEST_F(Hazards, DroppedBarriersAreCaught) {
    std::vector<std::string> errors;
    DeviceOptions o;
    o.sync = SyncMode::DropBarriers;
    o.onError = [&](const char* m) { errors.emplace_back(m); };
    std::unique_ptr<Device> nd = makeDevice(o);
    ASSERT_TRUE(nd);
    Results res;
    std::vector<std::string> failures;
    const SubmitSerial before = nd->lastSubmitted();
    {
        Rig r(*nd, 400000, 20000);
        ASSERT_TRUE(r.ok());
        r.tolerateFailures = true;
        res = runCases(r);
        failures = r.failures;
    }
    const uint32_t failedSubmissions = failedIn(*nd, before);
    uint32_t wrongCases = 0, lostCases = 0;
    std::string names, lost;
    // A case with no words, in a run with a failed submission, lost them to it (one with none otherwise, a native copy
    // the device did not record, is wrong; in a run with a failure such a case would read as lost).
    for (auto& [name, x] : res)
        if (x.got.empty() && !x.want.empty() && failedSubmissions) {
            ++lostCases;
            lost += (lost.empty() ? "" : ", ") + name;
        } else if (mismatches(x)) {
            ++wrongCases;
            names += (names.empty() ? "" : ", ") + name;
        }
    // Validation's errors: with no failed submission, every error the device counted, as before. With one, the device's
    // messages apart from what a failure reports (its own, and mapRead's or readTimestamps' refusal of what it wrote),
    // counted from the messages alone: with an error sink every counted error reaches it, once the drain is done.
    uint32_t validationErrors = nd->errorCount();  // also drains Metal's feedback into `errors`
    std::string firstValidation = errors.empty() ? "" : errors.front();
    if (failedSubmissions) {
        validationErrors = 0;
        firstValidation.clear();
        for (const std::string& e : errors) {
            const bool ofAFailure = e.rfind("metal command buffer:", 0) == 0 || e.rfind("vulkan: submission", 0) == 0 ||
                                    e.rfind("metal: submission", 0) == 0 || e.rfind("mapRead:", 0) == 0 ||
                                    e.rfind("readTimestamps:", 0) == 0;
            if (ofAFailure) continue;
            if (!validationErrors++) firstValidation = e;
        }
    }
    recordObservation("hazard.dropped-barriers.wrong-cases", std::to_string(wrongCases) + " of " +
                                                                 std::to_string(res.size()) + ": " + names);
    recordObservation("hazard.dropped-barriers.validation-errors",
                      std::to_string(validationErrors) + (firstValidation.empty() ? "" : ": " + firstValidation));
    recordObservation("hazard.dropped-barriers.failed-submissions",
                      std::to_string(failedSubmissions) + (failures.empty() ? "" : ": " + failures.front()) +
                          (lostCases ? "; " + std::to_string(lostCases) + " cases that read no words: " + lost : ""));
    std::string seen = wrongCases ? "wrong words" : "";
    if (validationErrors) seen += std::string(seen.empty() ? "" : ", ") + "validation errors";
    if (failedSubmissions) seen += std::string(seen.empty() ? "" : ", ") + "a failed submission";
    recordObservation("hazard.dropped-barriers.seen-by", seen.empty() ? "nothing" : seen);
    EXPECT_GT(wrongCases + validationErrors + failedSubmissions, 0u)
        << "with no dependencies recorded, nothing looked wrong";
}

// The negative control's tolerance of a failed submission, exercised on demand: a racing command buffer fails only
// rarely (on Metal), so the failure here is forced, without racing anything, by a refused upload (rhi.h, writeBuffer: it
// fails the device's next submit), on a device of its own. A tolerant rig records the failure and loses the words that
// submission wrote, and of any readback it wrote; an intolerant one throws; the next submission runs.
TEST_F(Hazards, TheNegativeControlsRigToleratesAFailedSubmission) {
    std::vector<std::string> errors;
    DeviceOptions o;
    o.onError = [&](const char* m) { errors.emplace_back(m); };
    std::unique_ptr<Device> fd = makeDevice(o);
    ASSERT_TRUE(fd);
    Device& d = *fd;
    Texture* staged = d.createTexture({Format::RGBA8Unorm, 4, 4, 1, kTexCopyDst, "hazard.staged"});
    Buffer* large = d.createBuffer({5u << 20, kBufCopyDst, "hazard.large"});  // over the 4 MiB chunk: a chunk of its own
    ASSERT_TRUE(staged && large);
    const std::vector<uint8_t> bytes(5u << 20, 1);
    // A staged upload (Metal writes a buffer in place only with no upload queued and nothing in flight), then the large
    // one, refused: its chunk and the attempt after the idle chunks are released.
    auto refuse = [&] {
        d.writeTexture(staged, bytes.data(), 16);
        palladion::rhi::testing::failStagingAllocations(d, 2);
        d.writeBuffer(large, 0, bytes.data(), bytes.size());
    };
    const SubmitSerial before = d.lastSubmitted();
    {
        Rig r(d, 0, 0);
        ASSERT_TRUE(r.ok());
        r.tolerateFailures = true;
        Buffer* x = r.storage();
        Buffer* rb = r.readback();
        refuse();
        CommandEncoder* enc = d.beginCommands();
        enc->copyBufferToBuffer(x, 0, rb, 0, kWords * 4);
        EXPECT_TRUE(r.finish(enc, rb).empty()) << "words of a failed submission";
        ASSERT_EQ(r.failures.size(), 1u);
        EXPECT_NE(r.failures.front().find("runs nothing"), std::string::npos) << r.failures.front();
        // A readback the failed submission wrote: mapRead refuses it, and the rig loses its words, recording nothing new.
        EXPECT_TRUE(r.finish(d.beginCommands(), rb).empty()) << "words of a readback a failed submission wrote";
        EXPECT_EQ(r.failures.size(), 1u);
        // Without tolerance the rig throws, as anywhere else in the battery.
        r.tolerateFailures = false;
        refuse();
        EXPECT_THROW(r.run(d.beginCommands()), SubmissionFailed);
        // The next submission on the same rig runs.
        Buffer* rb2 = r.readback();
        enc = d.beginCommands();
        enc->copyBufferToBuffer(x, 0, rb2, 0, kWords * 4);
        EXPECT_EQ(r.finish(enc, rb2).size(), size_t(kWords));
    }
    // Two, because every encoder here is on the main queue: a refusal ahead of a copy-queue encoder fails two serials
    // (its uploads' submission and its own).
    EXPECT_EQ(failedIn(d, before), 2u) << "the exact count: the two forced failures";
    if (const SubmitSerial last = d.lastSubmitted()) d.settle(last);
    d.destroy(large);
    d.destroy(staged);
}

// Metal: a table's settling covers later passes of its own command buffer only, and a timestamp ends the command
// buffer (writeTimestamp). A slow write into a table's buffer, then three dispatches through the table in one
// submission: the first declares the table (its write joins the pass's barrier, and a producer barrier settles it);
// the second, in the same command buffer, does not (it records one barrier fewer than the first); the third, after a
// timestamp, declares it again (as many barriers as the first). Each also waits for the previous one's write of its
// output, so every one records a barrier of its own.
TEST_F(Hazards, ATablesSettlingCoversItsCommandBufferUntilATimestampEndsIt) {
    if (dev().caps().backend != Backend::Metal || !dev().caps().timestamps) GTEST_SKIP() << "Metal, with timestamps";
    Rig r(dev(), 2000, 0);
    ASSERT_TRUE(r.ok());
    Buffer* x = r.storage();
    Buffer* o = r.storage();
    CommandEncoder* enc = r.d.beginCommands();
    r.dispatch(enc, r.writeBuffer, r.writer(r.uniform(37, 256, 2000), x), 0, 4);
    // Made after the write was recorded: a buffer in a table is read-only to shaders, so the writer would be refused.
    BindGroup* table = r.table(x, o);
    auto use = [&] {
        const SyncCounters before = r.d.syncCounters();
        BindGroup* gs[] = {table};
        ComputePass* c = enc->beginComputePass({gs, "table"});
        c->setPipeline(r.readTable);
        c->setBindGroup(3, table);
        c->dispatch(4);
        c->end();
        const SyncCounters after = r.d.syncCounters();
        return std::pair{after.barriers - before.barriers, after.memoryDependencies - before.memoryDependencies};
    };
    const auto first = use(), same = use();
    ASSERT_NE(enc->writeTimestamp(), ~0u);
    const auto split = use();
    r.d.wait(r.d.submit(enc));
    EXPECT_EQ(same.first + 1, first.first) << "the same command buffer settled the table again";
    EXPECT_EQ(split.first, first.first) << "after a timestamp the table was not declared again";
    EXPECT_GT(split.second, same.second);
}

// Pass by pass, the barriers derived synchronisation records: none where nothing is pending, one stage-precise
// barrier where something is, never a full one. On Metal a second reader of a write, in its own encoder, waits for it
// again, with the cache flush (an execution-only barrier would not flush, and another encoder's flush is not ordered
// before this one's work).
TEST_F(Hazards, BarriersOnlyWhereAHazardIs) {
    const ShaderSource& src = sh::syncstats();
    BindGroupLayout* l0 = layout(src, 0);
    BindGroupLayout* l1 = layout(src, 1);
    BindGroupLayout* l2 = layout(src, 2);
    BindGroupLayout* l3 = layout(src, 3);
    ShaderModule* m = module(src);
    BindGroupLayout* ls[] = {l0, l1, l2, l3};
    auto pipe = [&](const char* e) {
        ComputePipelineDesc cd;
        cd.compute = {m, e};
        cd.bindGroupLayouts = ls;  // every entry point's Metal code declares all four groups
        cd.label = e;
        return pipeline(cd);
    };
    ComputePipeline* fill = pipe("csFill");
    ComputePipeline* copy = pipe("csCopy");
    ComputePipeline* img = pipe("csImage");
    ComputePipeline* sample = pipe("csSampleImage");
    auto buf = [&](const char* label) { return buffer(256, kBufStorage | kBufCopySrc, label); };
    Buffer *x = buf("x"), *y = buf("y"), *z = buf("z"), *w = buf("w"), *o1 = buf("o1"), *o2 = buf("o2"),
           *o3 = buf("o3"), *o4 = buf("o4"), *o5 = buf("o5");
    Buffer* rb = buffer(256, kBufReadback | kBufCopyDst, "rb");
    Texture* t = texture({Format::RGBA8Unorm, 8, 8, 1, kTexStorage | kTexSampled, "t"});
    auto fillGroup = [&](Buffer* b) { return group(l0, {bindBuffer(0, b)}, "fill"); };
    auto copyGroup = [&](Buffer* s, Buffer* d) { return group(l1, {bindBuffer(0, s), bindBuffer(1, d)}, "copy"); };
    BindGroup* gImage = group(l2, {bindTexture(0, t)}, "image");
    BindGroup* gSample = group(l3, {bindTexture(0, t), bindBuffer(1, o5)}, "sample");
    BindGroup *fx = fillGroup(x), *fy = fillGroup(y), *fz = fillGroup(z), *fw = fillGroup(w);
    BindGroup *cx1 = copyGroup(x, o1), *cx2 = copyGroup(x, o2), *cy3 = copyGroup(y, o3), *cw4 = copyGroup(w, o4);
    ASSERT_TRUE(fill && copy && img && sample && rb && t && fx && cx1 && gImage && gSample);

    const bool layouts = dev().caps().backend == Backend::Vulkan;
    struct Step {
        const char* what;
        uint64_t barriers, memory, execution, transitions;
    };
    std::vector<Step> want = {
        {"fill x (nothing pending)", 0, 0, 0, 0},
        {"fill y (another resource)", 0, 0, 0, 0},
        {"copy x to o1 (read after write)", 1, 1, 0, 0},
        // Visible already on Vulkan. Metal's barrier orders and flushes for the encoder it is in only, so this pass's
        // encoder waits again, with the flush.
        {"copy x to o2 (already visible)", layouts ? 0u : 1u, layouts ? 0u : 1u, 0, 0},
        {"o1 to readback (read after write, by a copy)", 1, 1, 0, 0},
        {"fill x again (write after write and read)", 1, 1, 0, 0},
        {"copy y to o3 (read after write)", 1, 1, 0, 0},
        {"fill z (another resource)", 0, 0, 0, 0},
        {"copy w to o4 (w never written)", 0, 0, 0, 0},
        {"fill w (write after read)", 1, 0, 1, 0},
        {"write t (a storage texture)", layouts ? 1u : 0u, 0, 0, layouts ? 1u : 0u},
        // A storage-usage texture is in one state for every shader access (GENERAL on Vulkan): no transition.
        {"sample t (read after write)", 1, 1, 0, 0},
    };
    CommandEncoder* enc = dev().beginCommands();
    std::vector<SyncCounters> after;
    auto note = [&] { after.push_back(dev().syncCounters()); };
    auto run = [&](ComputePipeline* p, uint32_t index, BindGroup* g, uint32_t gx, uint32_t gy = 1) {
        BindGroup* gs[] = {g};
        ComputePass* c = enc->beginComputePass({gs, "count"});
        c->setPipeline(p);
        c->setBindGroup(index, g);
        c->dispatch(gx, gy);
        c->end();
        note();
    };
    const SyncCounters start = dev().syncCounters();
    run(fill, 0, fx, 1);
    run(fill, 0, fy, 1);
    run(copy, 1, cx1, 1);
    run(copy, 1, cx2, 1);
    enc->copyBufferToBuffer(o1, 0, rb, 0, 256);
    note();
    run(fill, 0, fx, 1);
    run(copy, 1, cy3, 1);
    run(fill, 0, fz, 1);
    run(copy, 1, cw4, 1);
    run(fill, 0, fw, 1);
    run(img, 2, gImage, 1, 1);
    run(sample, 3, gSample, 1, 1);
    const SyncCounters beforeSubmit = dev().syncCounters();
    dev().wait(dev().submit(enc));
    const SyncCounters end = dev().syncCounters();
    ASSERT_EQ(after.size(), want.size());
    SyncCounters prev = start;
    for (size_t i = 0; i < want.size(); ++i) {
        const SyncCounters& k = after[i];
        EXPECT_EQ(k.passes - prev.passes, 1u) << want[i].what;
        EXPECT_EQ(k.barriers - prev.barriers, want[i].barriers) << want[i].what;
        EXPECT_EQ(k.memoryDependencies - prev.memoryDependencies, want[i].memory) << want[i].what;
        EXPECT_EQ(k.executionDependencies - prev.executionDependencies, want[i].execution) << want[i].what;
        EXPECT_EQ(k.layoutTransitions - prev.layoutTransitions, want[i].transitions) << want[i].what;
        // A barrier with a layout change is the queue's full barrier, counted apart.
        EXPECT_EQ(k.layoutBarriers - prev.layoutBarriers, want[i].transitions ? 1u : 0u) << want[i].what;
        prev = k;
    }
    EXPECT_EQ(end.fullBarriers, start.fullBarriers) << "no full barrier";
    // The readback buffer's write is made visible to the host once, at the end of the submission (Vulkan); Metal's
    // shared memory needs nothing.
    EXPECT_EQ(end.hostBarriers - beforeSubmit.hostBarriers, layouts ? 1u : 0u);
    EXPECT_EQ(read<uint32_t>(rb)[10], 10u * 3u + 5u + 1u);
}

}  // namespace
}  // namespace battery
