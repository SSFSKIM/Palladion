// The differential synchronisation generator (gate K2.d): seeded recordings over three buffers and a texture, built
// from what the RHI offers (declared writes at each stage with and without work: no draw, a draw that rasterises
// nothing, a zero-count dispatch, an empty native pass; staged uploads before and inside encoders, after declarations;
// reads by blit, dispatch and draw, the vertex stage, vertex fetch and the fragment stage; copy-queue encoders; up to
// three submissions in flight and waits on them), run under derived synchronisation and in oracle mode, every read's
// capture compared. Writers spin before they write, so a reader that does not wait finds the old contents.
//
// A fixed seed set runs in the battery; PALLADION_DIFFERENTIAL_SEEDS and PALLADION_DIFFERENTIAL_FIRST_SEED widen it
// (the rhi-fuzz job). Each SyncMode::Mutation* reinstates one known hole of the derivation, and the fixed seeds must
// show those the hardware shows (DifferentialMutations). What the derivation emits is judged against the specifications
// by the symbolic checker (tests/sync_check_test.cpp), which witnesses every hole; this is the half that runs on a GPU.
#include "battery.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"

#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

constexpr uint32_t kSide = 128;                 // targets and the texture are kSide x kSide
constexpr uint32_t kWords = kSide * kSide;      // buffers hold one word per texel
constexpr uint64_t kBytes = uint64_t(kWords) * 4;
constexpr uint32_t kRowBytes = kSide * 4;
constexpr uint32_t kCellVertices = 256 * 6;     // the cell grid's draw
constexpr uint32_t kFixedSeeds = 24;
constexpr uint32_t kSlowSpin = 1000000;  // a slow producer's iterations per word: milliseconds of work

// splitmix64: the same recordings on every standard library.
struct Rng {
    uint64_t s;
    uint32_t next() {
        uint64_t z = (s += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return uint32_t((z ^ (z >> 31)) >> 32);
    }
    uint32_t below(uint32_t n) { return uint32_t((uint64_t(next()) * n) >> 32); }
    bool chance(uint32_t percent) { return below(100) < percent; }
};

enum class Op : uint8_t {
    Begin, BeginCopy, Submit, Wait,
    // Writers (Work says what ran).
    ComputeWrite, FragmentWrite, ColorWrite, Copy, Clear, Upload, UploadImage,
    // Readers, each into a capture of its own.
    ComputeRead, ComputeReadImage, VertexRead, AttributeRead, FragmentRead, FragmentReadImage, CopyRead, CopyReadImage,
    // Declared uses, no work.
    NativeEmpty,
    // Large uploads into a buffer of their own, staged ahead of what follows (a slow producer for an upload); large
    // copies between buffers of their own (what delays the copy after them in a copy-queue encoder).
    BulkUpload, BulkCopy,
};
const char* opName(Op o) {
    static const char* names[] = {"begin", "begin copy-queue encoder", "submit", "wait",
                                  "compute write", "fragment write", "colour write", "copy", "clear", "upload",
                                  "upload image", "compute read", "compute read image", "vertex-shader read",
                                  "vertex-fetch read", "fragment read", "fragment read image", "copy read",
                                  "copy read image", "empty native pass", "bulk upload",
                                  "bulk copy"};
    return names[int(o)];
}
// A writer's draw or dispatch: it runs; it runs nothing (a zero-count dispatch, a draw of no area: the vertex stage
// runs, no fragment does); there is none.
enum class Work : uint8_t { Runs, Empty, None };

struct Step {
    Op op = Op::Begin;
    uint8_t res = 0, src = 0;  // buffers 0-2; the texture is 3
    Work work = Work::Runs;
    bool load = false;          // colour write: load (else clear)
    uint32_t seed = 0, spin = 0;
    uint32_t back = 0;          // wait: for the submission this many before the latest
    std::vector<std::pair<uint8_t, NativeUse>> nativeUses;  // empty native pass: (resource, use)
};
using Script = std::vector<Step>;

std::string describe(const Script& s) {
    std::string o;
    static const char* res[] = {"A", "B", "C", "T"};
    static const char* work[] = {"", " (runs nothing)", " (no draw or dispatch)"};
    for (const Step& st : s) {
        o += std::string("  ") + opName(st.op);
        switch (st.op) {
            case Op::Begin: case Op::BeginCopy: case Op::Submit: case Op::BulkUpload: case Op::BulkCopy: break;
            case Op::Wait: o += " for the submission " + std::to_string(st.back) + " before the latest"; break;
            case Op::Copy: o += std::string(" ") + res[st.src] + " -> " + res[st.res]; break;
            case Op::NativeEmpty:
                for (auto& [r, u] : st.nativeUses)
                    o += std::string(" ") + res[r] + (u.access == Access::Write ? " write" : " read") + "@0x" +
                         std::to_string(u.stages);
                break;
            default:
                o += std::string(" ") + res[st.res];
                if (st.op == Op::ComputeWrite || st.op == Op::FragmentWrite || st.op == Op::ColorWrite)
                    o += work[int(st.work)];
                if (st.op == Op::ColorWrite) o += st.load ? " (load)" : " (clear)";
        }
        o += "\n";
    }
    return o;
}

// The recording of one seed: what the host does, in order.
Script generate(uint32_t seed) {
    Rng r{0x5EED0000ull + seed};
    Script s;
    const uint32_t steps = 10 + r.below(26);
    bool open = false, copyQueue = false, textureUsed = false;
    auto work = [&] { return r.chance(50) ? Work::Runs : r.chance(50) ? Work::Empty : Work::None; };
    auto step = [&](Op op, uint8_t res = 0) {
        Step st;
        st.op = op;
        st.res = res;
        st.seed = r.next();
        st.spin = (r.chance(50) ? 20000u : 100000u);
        return st;
    };
    auto copyStep = [&](uint8_t dst, uint8_t src) {
        Step st = step(Op::Copy, dst);
        st.src = src;
        return st;
    };
    // The known holes' shapes, inserted between encoders, after the shapes that showed them on hardware in K2.c
    // (hazard_test.cpp): a slow producer, nothing else pending that would order it by chance, the reader at once.
    auto slowWrite = [&](uint8_t x) {
        Step w = step(Op::ComputeWrite, x);
        w.spin = kSlowSpin;
        return w;
    };
    auto declaredNothing = [&](uint8_t x) {  // an empty native pass declaring a write of x in a stage that runs nothing
        Step w = step(Op::NativeEmpty);
        NativeUse u;
        u.stages = r.chance(50) ? kNativeVertex : kNativeFragment;
        u.access = Access::Write;
        w.nativeUses.push_back({x, u});
        return w;
    };
    auto pattern = [&] {
        const uint8_t x = uint8_t(r.below(3)), y = uint8_t((x + 1 + r.below(2)) % 3), z = uint8_t(3 - x - y);
        static const Op kReaders[] = {Op::ComputeRead, Op::VertexRead, Op::AttributeRead, Op::FragmentRead,
                                      Op::CopyRead};
        const Op reader = kReaders[r.below(5)];
        std::vector<Step> p;
        switch (r.below(6)) {
            case 0:  // two readers of a slow write, each in a pass of its own
                p = {step(Op::Begin), slowWrite(x), step(reader, x), step(reader, x), step(Op::Submit)};
                break;
            case 1:  // a slow write, a declared write that runs nothing, a reader
                p = {step(Op::Begin), slowWrite(x), declaredNothing(x), step(reader, x), step(Op::Submit)};
                break;
            case 2:  // work in flight (so uploads are staged), a declared write that runs nothing, then an upload of
                     // the resource behind large ones (it runs before the encoder), then a reader
                p = {step(Op::Begin), slowWrite(z), step(Op::Submit), step(Op::Begin), declaredNothing(x),
                     step(Op::BulkUpload), step(Op::Upload, x), step(reader, x), step(Op::Submit)};
                break;
            case 3:  // a slow write the host sees complete, then a read in the next submission
                p = {step(Op::Begin), slowWrite(x), step(Op::Submit), step(Op::Wait), step(Op::Begin), step(reader, x),
                     step(Op::Submit)};
                break;
            case 4:  // a copy-queue write late behind a slow main-queue write and large copies; on main, a declared
                     // write that runs nothing, then a reader
                p = {step(Op::Begin), slowWrite(y), step(Op::Submit), step(Op::BeginCopy), step(Op::BulkCopy),
                     copyStep(x, y), step(Op::Submit), step(Op::Begin), declaredNothing(x), step(reader, x),
                     step(Op::Submit)};
                break;
            default:  // a main-queue write of its own, then a copy-queue write late behind a slow one and large
                      // copies, then a reader
                p = {step(Op::Begin), step(Op::ComputeWrite, x), slowWrite(y), step(Op::Submit), step(Op::BeginCopy),
                     step(Op::BulkCopy), copyStep(x, y), step(Op::Submit), step(Op::Begin), step(reader, x),
                     step(Op::Submit)};
                break;
        }
        s.insert(s.end(), p.begin(), p.end());
    };
    for (uint32_t i = 0; i < steps; ++i) {
        const uint8_t b = uint8_t(r.below(3));
        if (!open && r.chance(30)) {
            pattern();
            continue;
        }
        if (!open) {
            const uint32_t k = r.below(10);
            if (k < 6) {
                copyQueue = r.chance(20);
                s.push_back(step(copyQueue ? Op::BeginCopy : Op::Begin));
                open = true;
                textureUsed = false;
            } else if (k < 9) {
                s.push_back(r.chance(75) ? step(Op::Upload, b) : step(Op::UploadImage, 3));
            } else {
                Step w = step(Op::Wait);
                w.back = r.below(3);
                s.push_back(w);
            }
            continue;
        }
        const uint32_t k = r.below(20);
        if (k < 12) {
            Step st;
            if (copyQueue) {
                static const Op ops[] = {Op::Copy, Op::CopyRead, Op::Clear};
                st = step(ops[r.below(3)], b);
            } else {
                static const Op ops[] = {Op::ComputeWrite, Op::FragmentWrite, Op::ColorWrite,  Op::Copy,
                                         Op::Clear,        Op::ComputeRead,   Op::ComputeReadImage,
                                         Op::VertexRead,   Op::AttributeRead, Op::FragmentRead,
                                         Op::FragmentReadImage, Op::CopyRead, Op::CopyReadImage, Op::NativeEmpty,
                                         Op::ComputeWrite, Op::FragmentWrite, Op::NativeEmpty};
                const Op op = ops[r.below(sizeof ops / sizeof ops[0])];
                const bool image =
                    op == Op::ColorWrite || op == Op::ComputeReadImage || op == Op::FragmentReadImage ||
                    op == Op::CopyReadImage;
                st = step(op, image ? 3 : b);
                textureUsed = textureUsed || image;
            }
            if (st.op == Op::Copy) st.src = uint8_t((st.res + 1 + r.below(2)) % 3);
            if (st.op == Op::ComputeWrite || st.op == Op::FragmentWrite || st.op == Op::ColorWrite) st.work = work();
            st.load = r.chance(50);
            if (st.op == Op::NativeEmpty) {
                for (uint8_t x = 0; x < 3; ++x)
                    if (r.chance(50)) {
                        static const uint32_t kStages[] = {kNativeVertexInput, kNativeVertex, kNativeFragment,
                                                           kNativeCompute, kNativeCopy};
                        NativeUse u;
                        while (!u.stages)
                            for (uint32_t st2 : kStages)
                                if (r.chance(30)) u.stages |= st2;
                        u.access = r.chance(60) ? Access::Write : Access::Read;
                        st.nativeUses.push_back({x, u});
                    }
                if (r.chance(40)) {
                    NativeUse u;
                    static const uint32_t kKinds[] = {kNativeVertex, kNativeFragment, kNativeCompute,
                                                      kNativeColorAttachment, kNativeCopy};
                    u.stages = kKinds[r.below(5)];
                    // Shader stages read it (it has no storage usage); an attachment or a copy may write it.
                    u.access = (u.stages & (kNativeColorAttachment | kNativeCopy)) && r.chance(60) ? Access::Write
                                                                                                   : Access::Read;
                    st.nativeUses.push_back({3, u});
                    textureUsed = true;
                }
                if (st.nativeUses.empty()) continue;
            }
            s.push_back(st);
        } else if (k < 15) {
            if (!textureUsed && r.chance(30))
                s.push_back(step(Op::UploadImage, 3));
            else
                s.push_back(step(Op::Upload, b));
        } else if (k < 19) {
            s.push_back(step(Op::Submit));
            open = false;
        } else {
            Step w = step(Op::Wait);
            w.back = r.below(3);
            s.push_back(w);
        }
    }
    if (open) s.push_back(step(Op::Submit));
    return s;
}

std::vector<uint32_t> stamp(uint32_t seed) {
    std::vector<uint32_t> w(kWords);
    for (uint32_t i = 0; i < kWords; ++i) w[i] = (i * 2246822519u) ^ seed;
    return w;
}

// The pipelines, on one device.
class Rig {
public:
    Device& d;
    explicit Rig(Device& dev) : d(dev) {
        const ShaderSource& src = sh::differential();
        for (uint32_t g = 0; g < 4; ++g) l[g] = keep(createBindGroupLayout(d, src, g));
        mod = keep(createShaderModule(d, src));
        write = compute("csWrite");
        read = compute("csRead");
        readImage = compute("csReadImage");
        writeFull = render("vsFull", "fsWrite", 0);
        writeNone = render("vsNone", "fsWrite", 0);
        wordFull = render("vsFull", "fsWord");
        wordNone = render("vsNone", "fsWord");
        cells = render("vsCells", "fsCells");
        static const VertexAttribute attrs[] = {{0, VertexFormat::Uint, 0}};
        static const VertexBufferLayout layout[] = {{4, StepMode::Vertex, attrs}};
        attribute = render("vsAttribute", "fsCells", 0xF, layout);
        fragmentData = render("vsFull", "fsReadData");
        fragmentImage = render("vsFull", "fsReadImage");
    }
    ~Rig() {
        for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    }
    bool ok() const {
        return l[0] && l[1] && l[2] && l[3] && mod && write && read && readImage && writeFull && writeNone &&
               wordFull && wordNone && cells && attribute && fragmentData && fragmentImage;
    }
    BindGroupLayout* l[4] = {};
    ShaderModule* mod = nullptr;
    ComputePipeline *write = nullptr, *read = nullptr, *readImage = nullptr;
    RenderPipeline *writeFull = nullptr, *writeNone = nullptr, *wordFull = nullptr, *wordNone = nullptr,
                   *cells = nullptr, *attribute = nullptr, *fragmentData = nullptr, *fragmentImage = nullptr;

private:
    std::vector<std::function<void()>> cleanup;
    template <class T>
    T* keep(T* x) {
        if (x) cleanup.push_back([this, x] { d.destroy(x); });
        return x;
    }
    ComputePipeline* compute(const char* entry) {
        ComputePipelineDesc cd;
        cd.compute = {mod, entry};
        cd.bindGroupLayouts = l;
        cd.label = entry;
        return keep(d.createComputePipeline(cd));
    }
    RenderPipeline* render(const char* vs, const char* fs, uint32_t writeMask = 0xF,
                           std::span<const VertexBufferLayout> vl = {}) {
        ColorTargetState ct[1] = {colorTarget(Format::R32Uint)};
        ct[0].writeMask = writeMask;
        RenderPipelineDesc pd;
        pd.vertex = {mod, vs};
        pd.fragment = {mod, fs};
        pd.bindGroupLayouts = l;
        pd.vertexBuffers = vl;
        pd.colorTargets = ct;
        pd.label = fs;
        return keep(d.createRenderPipeline(pd));
    }
};

// What one run of a script gave: every capture, then the resources' final contents.
struct Outcome {
    std::vector<uint32_t> words;
    uint64_t gpuNs = 0;  // main-queue encoders, first to last timestamp, summed (0 without timestamps)
};

Outcome run(Rig& rig, const Script& script, uint32_t seed) {
    Device& d = rig.d;
    std::vector<std::function<void()>> cleanup;
    auto keep = [&](auto* x) {
        if (x) cleanup.push_back([&d, x] { d.destroy(x); });
        return x;
    };
    Outcome out;
    Buffer* buf[3];
    for (uint32_t i = 0; i < 3; ++i) {
        buf[i] = keep(d.createBuffer({kBytes, kBufStorage | kBufVertex | kBufCopySrc | kBufCopyDst, "differential"}));
        const std::vector<uint32_t> w = stamp(seed * 7 + i);
        d.writeBuffer(buf[i], 0, w.data(), kBytes);
    }
    constexpr uint64_t kBulk = 16ull << 20;
    Buffer* bulk = nullptr;  // BulkUpload's, made on first use
    Buffer* bulkCopy[2] = {};  // BulkCopy's source and destination, made on first use
    Texture* tex = keep(d.createTexture({Format::R32Uint, kSide, kSide, 1,
                                         kTexRenderAttachment | kTexSampled | kTexCopySrc | kTexCopyDst,
                                         "differential texture"}));
    {
        const std::vector<uint32_t> w = stamp(seed * 7 + 3);
        d.writeTexture(tex, w.data(), kRowBytes);
    }
    // Per step: its uniforms, its bind groups, its capture or scratch target.
    struct Prepared {
        BindGroup *u = nullptr, *src = nullptr, *dst = nullptr, *image = nullptr;
        Buffer* capture = nullptr;
        Texture* target = nullptr;  // a reader's capture, or a writer's scratch
    };
    std::vector<Prepared> prep(script.size());
    std::vector<Buffer*> captures;
    std::vector<Texture*> captureTargets;
    BindGroup* srcOf[3];
    BindGroup* dstOf[3];
    for (uint32_t i = 0; i < 3; ++i) {
        const BindGroupEntry s[] = {bindBuffer(0, buf[i])};
        srcOf[i] = keep(d.createBindGroup({rig.l[1], s, "source"}));
        dstOf[i] = keep(d.createBindGroup({rig.l[2], s, "target"}));
    }
    BindGroup* imageGroup;
    {
        const BindGroupEntry e[] = {bindTexture(0, tex)};
        imageGroup = keep(d.createBindGroup({rig.l[3], e, "image"}));
    }
    auto target = [&](const char* label) {
        return keep(d.createTexture({Format::R32Uint, kSide, kSide, 1, kTexRenderAttachment | kTexCopySrc, label}));
    };
    for (size_t i = 0; i < script.size(); ++i) {
        const Step& st = script[i];
        Prepared& p = prep[i];
        const uint32_t up[4] = {st.seed, 0, st.spin, 0};
        Buffer* ub = keep(d.createBuffer({16, kBufUniform | kBufCopyDst, "uniforms"}));
        d.writeBuffer(ub, 0, up, 16);
        const BindGroupEntry ue[] = {bindBuffer(0, ub)};
        p.u = keep(d.createBindGroup({rig.l[0], ue, "uniforms"}));
        if (st.res < 3) p.src = srcOf[st.res], p.dst = dstOf[st.res];
        p.image = imageGroup;
        switch (st.op) {
            case Op::ComputeRead: case Op::ComputeReadImage: case Op::CopyRead: case Op::CopyReadImage: {
                p.capture = keep(d.createBuffer({kBytes, kBufStorage | kBufCopySrc | kBufCopyDst, "capture"}));
                captures.push_back(p.capture);
                const BindGroupEntry ce[] = {bindBuffer(0, p.capture)};
                p.dst = keep(d.createBindGroup({rig.l[2], ce, "capture"}));
                break;
            }
            case Op::VertexRead: case Op::AttributeRead: case Op::FragmentRead: case Op::FragmentReadImage:
                p.target = target("capture target");
                captureTargets.push_back(p.target);
                break;
            case Op::FragmentWrite: p.target = target("scratch"); break;
            default: break;
        }
    }
    d.wait(d.submit(d.beginCommands()));  // the setup has landed

    std::vector<SubmitSerial> serials;
    std::vector<std::pair<SubmitSerial, bool>> timed;  // (serial, has timestamps)
    CommandEncoder* enc = nullptr;
    bool copyEncoder = false;
    const bool timestamps = d.caps().timestamps;
    for (size_t i = 0; i < script.size(); ++i) {
        const Step& st = script[i];
        const Prepared& p = prep[i];
        auto computePass = [&](std::initializer_list<std::pair<uint32_t, BindGroup*>> groups, ComputePipeline* pipe,
                               uint32_t x, uint32_t y, Work work) {
            std::vector<BindGroup*> gs;
            for (auto& g : groups) gs.push_back(g.second);
            ComputePass* c = enc->beginComputePass({gs, opName(st.op)});
            if (!c) return;
            c->setPipeline(pipe);
            for (auto& g : groups) c->setBindGroup(g.first, g.second);
            if (work == Work::Runs) c->dispatch(x, y);
            else if (work == Work::Empty) c->dispatch(0, y);
            c->end();
        };
        auto renderPass = [&](Texture* t, bool load, std::initializer_list<std::pair<uint32_t, BindGroup*>> groups,
                              RenderPipeline* pipe, uint32_t count, Buffer* vertices = nullptr) {
            ColorAttachment ca[1];
            ca[0].texture = t;
            ca[0].load = load ? LoadOp::Load : LoadOp::Clear;
            std::vector<BindGroup*> gs;
            for (auto& g : groups) gs.push_back(g.second);
            Buffer* vbs[] = {vertices};
            RenderPassDesc rp;
            rp.color = ca;
            rp.bindGroups = gs;
            if (vertices) rp.vertexBuffers = vbs;
            rp.label = opName(st.op);
            RenderPass* r = enc->beginRenderPass(rp);
            if (!r) return;
            r->setPipeline(pipe);
            for (auto& g : groups) r->setBindGroup(g.first, g.second);
            if (vertices) r->setVertexBuffer(0, vertices);
            if (count) r->draw(count);
            r->end();
        };
        switch (st.op) {
            case Op::Begin:
            case Op::BeginCopy:
                while (serials.size() >= 3 && !d.completed(serials[serials.size() - 3]))  // three in flight at most
                    d.wait(serials[serials.size() - 3]);
                copyEncoder = st.op == Op::BeginCopy;
                enc = d.beginCommands(copyEncoder ? Queue::Copy : Queue::Main);
                if (timestamps && !copyEncoder) enc->writeTimestamp();
                break;
            case Op::Submit:
                if (timestamps && !copyEncoder) enc->writeTimestamp();
                serials.push_back(d.submit(enc));
                timed.push_back({serials.back(), timestamps && !copyEncoder});
                enc = nullptr;
                break;
            case Op::Wait:
                if (serials.size() > st.back) d.wait(serials[serials.size() - 1 - st.back]);
                break;
            case Op::ComputeWrite:
                computePass({{0, p.u}, {2, p.dst}}, rig.write, kWords / 64, 1, st.work);
                break;
            case Op::FragmentWrite:
                renderPass(p.target, false, {{0, p.u}, {2, p.dst}},
                           st.work == Work::Empty ? rig.writeNone : rig.writeFull,
                           st.work == Work::None ? 0 : 3);
                break;
            case Op::ColorWrite:
                renderPass(tex, st.load, {{0, p.u}}, st.work == Work::Empty ? rig.wordNone : rig.wordFull,
                           st.work == Work::None ? 0 : 3);
                break;
            case Op::Copy: enc->copyBufferToBuffer(buf[st.src], 0, buf[st.res], 0, kBytes); break;
            case Op::Clear: enc->clearBuffer(buf[st.res], 0, kBytes); break;
            case Op::Upload: {
                const std::vector<uint32_t> w = stamp(st.seed);
                d.writeBuffer(buf[st.res], 0, w.data(), kBytes);
                break;
            }
            case Op::BulkUpload: {
                static const std::vector<uint8_t> bytes(kBulk, 0x5a);
                if (!bulk) bulk = keep(d.createBuffer({kBulk, kBufCopyDst, "bulk"}));
                for (int k = 0; k < 6; ++k) d.writeBuffer(bulk, 0, bytes.data(), kBulk);
                break;
            }
            case Op::BulkCopy:
                for (Buffer*& b : bulkCopy)
                    if (!b) b = keep(d.createBuffer({kBulk, kBufCopySrc | kBufCopyDst, "bulk copy"}));
                for (int k = 0; k < 4; ++k)
                    enc->copyBufferToBuffer(bulkCopy[k & 1], 0, bulkCopy[1 - (k & 1)], 0, kBulk);
                break;
            case Op::UploadImage: {
                const std::vector<uint32_t> w = stamp(st.seed);
                d.writeTexture(tex, w.data(), kRowBytes);
                break;
            }
            case Op::ComputeRead:
                computePass({{1, p.src}, {2, p.dst}}, rig.read, kWords / 64, 1, Work::Runs);
                break;
            case Op::ComputeReadImage:
                computePass({{2, p.dst}, {3, p.image}}, rig.readImage, kSide / 8, kSide / 8, Work::Runs);
                break;
            case Op::VertexRead: renderPass(p.target, false, {{1, p.src}}, rig.cells, kCellVertices); break;
            case Op::AttributeRead: renderPass(p.target, false, {}, rig.attribute, kCellVertices, buf[st.res]); break;
            case Op::FragmentRead: renderPass(p.target, false, {{1, p.src}}, rig.fragmentData, 3); break;
            case Op::FragmentReadImage: renderPass(p.target, false, {{3, p.image}}, rig.fragmentImage, 3); break;
            case Op::CopyRead: enc->copyBufferToBuffer(buf[st.res], 0, p.capture, 0, kBytes); break;
            case Op::CopyReadImage: enc->copyTextureToBuffer(tex, p.capture, 0, kRowBytes); break;
            case Op::NativeEmpty: {
                std::vector<NativeUse> uses;
                for (auto [r, u] : st.nativeUses) {
                    if (r < 3)
                        u.buffer = buf[r];
                    else
                        u.texture = tex;
                    uses.push_back(u);
                }
                if (NativePass* n = enc->beginNativePass({uses, "empty native pass"})) n->end();
                break;
            }
        }
    }

    // Everything back: the captures, then the resources as they ended.
    const size_t n = captures.size() + captureTargets.size() + 4;
    Buffer* rb = keep(d.createBuffer({n * kBytes, kBufReadback | kBufCopyDst, "differential readback"}));
    enc = d.beginCommands();
    uint64_t at = 0;
    for (Buffer* c : captures) enc->copyBufferToBuffer(c, 0, rb, (at++) * kBytes, kBytes);
    for (Texture* t : captureTargets) enc->copyTextureToBuffer(t, rb, (at++) * kBytes, kRowBytes);
    for (Buffer* b : buf) enc->copyBufferToBuffer(b, 0, rb, (at++) * kBytes, kBytes);
    enc->copyTextureToBuffer(tex, rb, (at++) * kBytes, kRowBytes);
    d.wait(d.submit(enc));
    const auto* w = static_cast<const uint32_t*>(d.mapRead(rb));
    if (w) out.words.assign(w, w + n * kWords);
    for (auto [serial, has] : timed) {
        uint64_t ns[2] = {};
        if (has && d.readTimestamps(serial, ns)) out.gpuNs += ns[1] - ns[0];
    }
    for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    return out;
}

uint32_t envOr(const char* name, uint32_t fallback) {
    const char* v = std::getenv(name);
    return v && *v ? uint32_t(std::strtoul(v, nullptr, 10)) : fallback;
}
uint32_t firstSeed() { return envOr("PALLADION_DIFFERENTIAL_FIRST_SEED", 1); }
uint32_t seedCount() { return envOr("PALLADION_DIFFERENTIAL_SEEDS", kFixedSeeds); }

// The oracle's outcome per seed, computed once per test suite (reset() in its TearDownTestSuite).
struct Oracle {
    std::map<uint32_t, std::vector<uint32_t>> words;
    std::unique_ptr<Device> dev;
    std::unique_ptr<Rig> rig;
    void reset() {
        words.clear();
        rig.reset();
        dev.reset();
    }
};
Oracle& oracle() {
    static Oracle o;
    return o;
}
const std::vector<uint32_t>& oracleWords(uint32_t seed) {
    Oracle& o = oracle();
    auto it = o.words.find(seed);
    if (it != o.words.end()) return it->second;
    if (!o.dev) {
        DeviceOptions opt;
        opt.sync = SyncMode::Oracle;
        o.dev = makeDevice(opt);
        if (o.dev) o.rig = std::make_unique<Rig>(*o.dev);
    }
    std::vector<uint32_t>& w = o.words[seed];
    if (o.rig && o.rig->ok()) w = run(*o.rig, generate(seed), seed).words;
    EXPECT_EQ(o.dev ? o.dev->errorCount() : 1u, 0u) << "errors on the oracle's device";
    return w;
}

std::unique_ptr<Device> deviceFor(SyncMode mode, std::vector<std::string>& errors) {
    DeviceOptions o;
    o.sync = mode;
    o.copyQueue = true;
    o.onError = [&errors](const char* m) { errors.emplace_back(m); };
    return makeDevice(o);
}

// The first differing word, for a failure message.
std::string firstDifference(const std::vector<uint32_t>& got, const std::vector<uint32_t>& want) {
    size_t i = 0;
    while (i < got.size() && i < want.size() && got[i] == want[i]) ++i;
    if (i == got.size() && i == want.size()) return "";
    return "output " + std::to_string(i / kWords) + " (captures in recording order, then A, B, C, T) word " +
           std::to_string(i % kWords) + ": " + (i < got.size() ? std::to_string(got[i]) : "missing") +
           " where the oracle has " + (i < want.size() ? std::to_string(want[i]) : "nothing");
}

class Differential : public Case {
public:
    static void TearDownTestSuite() { oracle().reset(); }
};

TEST_F(Differential, FixedSeedsGiveTheOraclesResults) {
    std::vector<std::string> errors;
    std::unique_ptr<Device> dd = deviceFor(SyncMode::Derived, errors);
    ASSERT_TRUE(dd);
    if (requireCopyQueue()) ASSERT_TRUE(dd->caps().copyQueue) << "this host has a copy queue";
    Rig rig(*dd);
    ASSERT_TRUE(rig.ok());
    uint64_t gpuNs = 0;
    const uint32_t first = firstSeed(), count = seedCount();
    for (uint32_t seed = first; seed < first + count; ++seed) {
        const Script script = generate(seed);
        const Outcome got = run(rig, script, seed);
        gpuNs += got.gpuNs;
        const std::vector<uint32_t>& want = oracleWords(seed);
        ASSERT_FALSE(want.empty()) << "the oracle ran nothing";
        const std::string diff = firstDifference(got.words, want);
        EXPECT_TRUE(diff.empty()) << "seed " << seed << ": " << diff << "\n" << describe(script);
        ASSERT_TRUE(errors.empty()) << "seed " << seed << ": " << errors.front() << "\n" << describe(script);
    }
    const SyncCounters k = dd->syncCounters();
    recordObservation("differential.seeds", std::to_string(first) + ".." + std::to_string(first + count - 1));
    recordObservation("differential.copy-queue", dd->caps().copyQueue ? "yes" : "no");
    recordObservation("differential.barriers", std::to_string(k.barriers));
    recordObservation("differential.memory-dependencies", std::to_string(k.memoryDependencies));
    recordObservation("differential.layout-transitions", std::to_string(k.layoutTransitions));
    recordObservation("differential.queue-waits", std::to_string(k.queueWaits));
    if (gpuNs) recordGpuTime("differential", gpuNs);
}

// Each known hole, reinstated, on the fixed seeds: a seed shows it with a capture off the oracle's or a validation
// error. Required where the hardware shows it (K2.d's measurements): on Metal (Apple M1 Max, M2 Pro), a declared write
// that replaces and the late upload; on the L4, the own write that masks the copy queue's. Elsewhere what the run saw
// is recorded. Not seen on that hardware: the second reader and completion's visibility (Apple GPUs order and keep
// coherent what the header does not promise); on the L4 the late upload, the dropped copy-queue wait and the declared
// write that replaces (its driver orders them; validation, which chains through stage masks, flags the last only on
// the odd seed).
class DifferentialMutations : public Case, public ::testing::WithParamInterface<SyncMode> {
public:
    static void TearDownTestSuite() { oracle().reset(); }
};
TEST_P(DifferentialMutations, AreSeen) {
    const SyncMode mode = GetParam();
    std::vector<std::string> errors;
    std::unique_ptr<Device> md = deviceFor(mode, errors);
    ASSERT_TRUE(md);
    const bool metal = md->caps().backend == Backend::Metal;
    if (!metal && mode == SyncMode::MutationSecondReaderUnordered) GTEST_SKIP() << "a Metal 4 hole";
    if (!md->caps().copyQueue &&
        (mode == SyncMode::MutationDeclaredWriteDropsWait || mode == SyncMode::MutationOwnWriteMasksOtherQueue))
        GTEST_SKIP() << "a copy-queue hole, and this device has none";
    Rig rig(*md);
    ASSERT_TRUE(rig.ok());
    uint32_t wrong = 0;
    std::string seeds;  // the first ten that went wrong (a capture, or a validation error)
    const uint32_t first = firstSeed(), count = seedCount();
    for (uint32_t seed = first; seed < first + count; ++seed) {
        const size_t before = errors.size();
        const bool differs = run(rig, generate(seed), seed).words != oracleWords(seed);
        if ((differs || errors.size() > before) && wrong++ < 10)
            seeds += (seeds.empty() ? "" : " ") + std::to_string(seed) + (differs ? "" : "v");
    }
    const std::string seen = std::to_string(wrong) + " of " + std::to_string(count) + " seeds wrong" +
                             (wrong ? " (" + seeds + (wrong > 10 ? " ..." : "") + ")" : "") + ", " +
                             std::to_string(errors.size()) + " validation errors, " +
                             std::to_string(md->syncCounters().barriers) + " barriers";
    recordObservation(
        std::string("differential.mutation.") + testing::UnitTest::GetInstance()->current_test_info()->name(), seen);
    const bool l4 = !metal && requireCopyQueue();
    const bool required =
        (metal && (mode == SyncMode::MutationDeclaredWriteReplaces || mode == SyncMode::MutationLateUploadDropped)) ||
        (l4 && mode == SyncMode::MutationOwnWriteMasksOtherQueue);
    if (required) EXPECT_GT(wrong, 0u) << "the hole did not show on the fixed seeds";
}
std::string modeName(const ::testing::TestParamInfo<SyncMode>& i) {
    switch (i.param) {
        case SyncMode::MutationSecondReaderUnordered: return "SecondReaderUnordered";
        case SyncMode::MutationDeclaredWriteReplaces: return "DeclaredWriteReplaces";
        case SyncMode::MutationLateUploadDropped: return "LateUploadDropped";
        case SyncMode::MutationCompletionRetiresWrites: return "CompletionRetiresWrites";
        case SyncMode::MutationDeclaredWriteDropsWait: return "DeclaredWriteDropsWait";
        default: return "OwnWriteMasksOtherQueue";
    }
}
INSTANTIATE_TEST_SUITE_P(Holes, DifferentialMutations,
                         ::testing::Values(SyncMode::MutationSecondReaderUnordered,
                                           SyncMode::MutationDeclaredWriteReplaces,
                                           SyncMode::MutationLateUploadDropped,
                                           SyncMode::MutationCompletionRetiresWrites,
                                           SyncMode::MutationDeclaredWriteDropsWait,
                                           SyncMode::MutationOwnWriteMasksOtherQueue),
                         modeName);


}  // namespace
}  // namespace battery
