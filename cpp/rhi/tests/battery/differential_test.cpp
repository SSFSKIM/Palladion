// The differential synchronisation generator (gate K2.d): seeded recordings over three buffers, a texture, a depth
// texture, a resource table's buffer and a resource that changes hands, built from what the RHI offers (declared writes
// at each stage with and without work: compute, vertex and fragment stores, colour and depth attachments, copies and
// clears, a Metal tile kernel through the native seam, no draw, a draw that rasterises nothing, a zero-count dispatch,
// an empty native pass; staged uploads before and inside encoders, after declarations; reads by blit, dispatch and
// draw, the vertex stage, vertex fetch, the fragment stage and a resource table; copy-queue encoders; hand-off,
// take-back and re-import; up to three submissions in flight and waits on them), run under derived synchronisation and
// in oracle mode, every read's capture compared. Writers spin before they write, so a reader that does not wait finds
// the old contents.
//
// A fixed seed set runs in the battery; PALLADION_DIFFERENTIAL_SEEDS and PALLADION_DIFFERENTIAL_FIRST_SEED widen it
// (the rhi-fuzz job). Each SyncMode::Mutation* reinstates one known hole of the derivation, and the fixed seeds must
// show those the hardware shows (DifferentialMutations). What the derivation emits is judged against the specifications
// by the symbolic checker (tests/sync_check_test.cpp), which witnesses every hole; this is the half that runs on a GPU.
#include "battery.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"
#include "variants.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <IOSurface/IOSurfaceRef.h>
#endif

namespace battery {
namespace {

namespace sh = palladion::rhi::battery;

constexpr uint32_t kSide = 128;                 // targets and the texture are kSide x kSide
constexpr uint32_t kWords = kSide * kSide;      // buffers hold one word per texel
constexpr uint64_t kBytes = uint64_t(kWords) * 4;
constexpr uint32_t kRowBytes = kSide * 4;
constexpr uint32_t kCellVertices = 256 * 6;     // the cell grid's draw
constexpr uint32_t kFixedSeeds = 24;
constexpr uint32_t kSlowSpin = 250000;  // a slow producer's iterations per word: milliseconds of work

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
    ComputeWrite, VertexWrite, FragmentWrite, ColorWrite, DepthWrite, TileWrite, Copy, Clear, Upload, UploadImage,
    // Readers, each into a capture of its own.
    ComputeRead, ComputeReadImage, VertexRead, AttributeRead, FragmentRead, FragmentReadImage, CopyRead, CopyReadImage,
    CopyReadDepth, TableRead,
    // Declared uses, no work.
    NativeEmpty,
    // Large uploads into a buffer of their own, staged ahead of what follows (a slow producer for an upload); large
    // copies between buffers of their own (what delays the copy after them in a copy-queue encoder); an upload of a
    // texture of its own, which every backend stages (so the uploads after it are staged too).
    BulkUpload, BulkCopy, StagedUpload,
    // The resource that changes hands (kOwned): written and read, handed off, read by its consumer once the hand-off
    // completed (Metal: the IOSurface on the CPU), taken back, imported anew (Metal).
    OwnedWrite, OwnedRead, HandOff, ConsumerRead, TakeBack, Reimport,
};
const char* opName(Op o) {
    static const char* names[] = {"begin", "begin copy-queue encoder", "submit", "wait",
                                  "compute write", "vertex-shader write", "fragment write", "colour write",
                                  "depth write", "tile write", "copy", "clear", "upload", "upload image",
                                  "compute read", "compute read image", "vertex-shader read", "vertex-fetch read",
                                  "fragment read", "fragment read image", "copy read", "copy read image",
                                  "copy read depth", "table read", "empty native pass", "bulk upload", "bulk copy",
                                  "staged upload", "owned write", "owned read", "hand off", "consumer read",
                                  "take back", "re-import"};
    return names[int(o)];
}
// A writer's draw or dispatch: it runs; it runs nothing (a zero-count dispatch, a draw of no area: the vertex stage
// runs, no fragment does); there is none.
enum class Work : uint8_t { Runs, Empty, None };

// Resources: buffers 0-2, the texture, the table's buffer, the depth texture, and the resource that changes hands
// (Metal: a texture over an IOSurface; Vulkan: an exported buffer).
constexpr uint8_t kTexture = 3, kTableData = 4, kDepth = 5, kOwned = 6;

struct Step {
    Op op = Op::Begin;
    uint8_t res = 0, src = 0;
    Work work = Work::Runs;
    bool load = false;          // colour and depth writes: load (else clear)
    uint32_t seed = 0, spin = 0;
    uint32_t back = 0;          // wait: for the submission this many before the latest
    std::vector<std::pair<uint8_t, NativeUse>> nativeUses;  // empty native pass: (resource, use)
};
using Script = std::vector<Step>;

const char* resName(uint8_t r) {
    static const char* res[] = {"A", "B", "C", "T", "D", "Z", "S"};
    return res[r];
}
std::string describe(const Step& st) {
    static const char* work[] = {"", " (runs nothing)", " (no draw or dispatch)"};
    std::string o = opName(st.op);
    switch (st.op) {
        case Op::Begin: case Op::BeginCopy: case Op::Submit: case Op::BulkUpload: case Op::BulkCopy:
        case Op::StagedUpload: break;
        case Op::Wait: o += " for the submission " + std::to_string(st.back) + " before the latest"; break;
        case Op::Copy: o += std::string(" ") + resName(st.src) + " -> " + resName(st.res); break;
        case Op::NativeEmpty:
            for (auto& [r, u] : st.nativeUses)
                o += std::string(" ") + resName(r) + (u.access == Access::Write ? " write" : " read") + "@0x" +
                     std::to_string(u.stages);
            break;
        default:
            o += std::string(" ") + resName(st.res);
            if (st.op == Op::ComputeWrite || st.op == Op::VertexWrite || st.op == Op::FragmentWrite ||
                st.op == Op::ColorWrite || st.op == Op::DepthWrite || st.op == Op::TileWrite ||
                st.op == Op::TableRead)
                o += work[int(st.work)];
            if (st.op == Op::ColorWrite || st.op == Op::DepthWrite) o += st.load ? " (load)" : " (clear)";
    }
    return o;
}
std::string describe(const Script& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) o += "  " + std::to_string(i) + ": " + describe(s[i]) + "\n";
    return o;
}

// The recording of one seed: what the host does, in order.
Script generate(uint32_t seed) {
    Rng r{0x5EED0000ull + seed};
    Script s;
    const uint32_t steps = 10 + r.below(26);
    bool open = false, copyQueue = false, textureUsed = false, tableMade = false, ownedMoved = false;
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
    auto waitFor = [&](uint32_t back) {
        Step w = step(Op::Wait);
        w.back = back;
        return w;
    };
    // The known holes' shapes, inserted between encoders, after the shapes that showed them on hardware in K2.c
    // (hazard_test.cpp): a slow producer, nothing else pending that would order it by chance, the reader at once.
    auto slowWrite = [&](uint8_t x, Op op = Op::ComputeWrite) {
        Step w = step(op, x);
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
    auto withWork = [&](Step st, Work w) {
        st.work = w;
        return st;
    };
    auto pattern = [&] {
        const uint8_t x = uint8_t(r.below(3)), y = uint8_t((x + 1 + r.below(2)) % 3), z = uint8_t(3 - x - y);
        static const Op kReaders[] = {Op::ComputeRead, Op::VertexRead, Op::AttributeRead, Op::FragmentRead,
                                      Op::CopyRead};
        const Op reader = kReaders[r.below(5)];
        std::vector<Step> p;
        uint32_t k = r.below(8);
        if ((k == 6 && tableMade) || (k == 7 && ownedMoved)) k = r.below(6);
        switch (k) {
            case 0:  // two readers of a slow write, each in a pass of its own
                p = {step(Op::Begin), slowWrite(x), step(reader, x), step(reader, x), step(Op::Submit)};
                break;
            case 1:  // a slow write, a declared write that runs nothing, a reader
                p = {step(Op::Begin), slowWrite(x), declaredNothing(x), step(reader, x), step(Op::Submit)};
                break;
            case 2:  // work in flight, a declared write that runs nothing, then an upload of the resource behind a
                     // staged one and large ones (so it is staged, and runs before the encoder), then a reader
                p = {step(Op::Begin),        slowWrite(z),         step(Op::Submit), step(Op::Begin),
                     declaredNothing(x),     step(Op::StagedUpload), step(Op::BulkUpload), step(Op::Upload, x),
                     step(reader, x),        step(Op::Submit)};
                break;
            case 3:  // a slow write the host sees complete, then a read in the next submission
                p = {step(Op::Begin), slowWrite(x), step(Op::Submit), waitFor(0), step(Op::Begin), step(reader, x),
                     step(Op::Submit)};
                break;
            case 4:  // a copy-queue write late behind a slow main-queue write and large copies; on main, a declared
                     // write that runs nothing, then a reader
                p = {step(Op::Begin), slowWrite(y), step(Op::Submit), step(Op::BeginCopy), step(Op::BulkCopy),
                     copyStep(x, y), step(Op::Submit), step(Op::Begin), declaredNothing(x), step(reader, x),
                     step(Op::Submit)};
                break;
            case 5:  // a main-queue write of its own, then a copy-queue write late behind a slow one and large
                     // copies, then a reader
                p = {step(Op::Begin), step(Op::ComputeWrite, x), slowWrite(y), step(Op::Submit), step(Op::BeginCopy),
                     step(Op::BulkCopy), copyStep(x, y), step(Op::Submit), step(Op::Begin), step(reader, x),
                     step(Op::Submit)};
                break;
            case 6:  // a slow write of the table's buffer, then a read through the table that runs, or that declares
                     // it and runs nothing; the submission completed (or not), then another read in the next, through
                     // the same table (each reader writes a capture of its own)
                tableMade = true;
                p = {step(Op::Begin), slowWrite(kTableData),
                     withWork(step(Op::TableRead, kTableData), r.chance(50) ? Work::Empty : Work::Runs),
                     step(Op::Submit)};
                if (r.chance(50)) p.push_back(waitFor(0));
                p.insert(p.end(), {step(Op::Begin), step(Op::TableRead, kTableData), step(Op::Submit)});
                break;
            default: {  // a slow write, the hand-off, the consumer's read once it completed, the take-back, a read;
                        // imported anew (Metal), then written and read again
                ownedMoved = true;
                p = {step(Op::Begin),        slowWrite(kOwned, Op::OwnedWrite), step(Op::HandOff, kOwned),
                     step(Op::Submit),       waitFor(0),                        step(Op::ConsumerRead, kOwned),
                     step(Op::Begin),        step(Op::TakeBack, kOwned),        step(Op::OwnedRead, kOwned),
                     step(Op::Submit)};
                if (r.chance(50)) p.push_back(step(Op::Reimport, kOwned));
                p.insert(p.end(), {step(Op::Begin), step(Op::OwnedRead, kOwned), slowWrite(kOwned, Op::OwnedWrite),
                                   step(Op::OwnedRead, kOwned), step(Op::Submit)});
                break;
            }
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
                s.push_back(r.chance(75) ? step(Op::Upload, b) : step(Op::UploadImage, kTexture));
            } else {
                s.push_back(waitFor(r.below(3)));
            }
            continue;
        }
        const uint32_t k = r.below(20);
        if (k < 12) {
            Step st;
            if (copyQueue) {  // copies only, of buffers and the colour texture (rhi.h)
                static const Op ops[] = {Op::Copy, Op::CopyRead, Op::Clear, Op::CopyReadImage};
                const Op op = ops[r.below(4)];
                st = step(op, op == Op::CopyReadImage ? kTexture : b);
                textureUsed = textureUsed || op == Op::CopyReadImage;
            } else {
                static const Op ops[] = {Op::ComputeWrite, Op::FragmentWrite, Op::ColorWrite,  Op::Copy,
                                         Op::Clear,        Op::ComputeRead,   Op::ComputeReadImage,
                                         Op::VertexRead,   Op::AttributeRead, Op::FragmentRead,
                                         Op::FragmentReadImage, Op::CopyRead, Op::CopyReadImage, Op::NativeEmpty,
                                         Op::ComputeWrite, Op::FragmentWrite, Op::NativeEmpty, Op::VertexWrite,
                                         Op::DepthWrite,   Op::CopyReadDepth, Op::TileWrite};
                const Op op = ops[r.below(sizeof ops / sizeof ops[0])];
                const bool image =
                    op == Op::ColorWrite || op == Op::ComputeReadImage || op == Op::FragmentReadImage ||
                    op == Op::CopyReadImage;
                const bool depth = op == Op::DepthWrite || op == Op::CopyReadDepth;
                st = step(op, image ? kTexture : depth ? kDepth : b);
                textureUsed = textureUsed || image;
            }
            if (st.op == Op::Copy) st.src = uint8_t((st.res + 1 + r.below(2)) % 3);
            if (st.op == Op::ComputeWrite || st.op == Op::FragmentWrite || st.op == Op::ColorWrite ||
                st.op == Op::DepthWrite)
                st.work = work();
            if (st.op == Op::VertexWrite || st.op == Op::TileWrite)  // no draw of no area here: it or none
                st.work = r.chance(60) ? Work::Runs : Work::None;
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
                    st.nativeUses.push_back({kTexture, u});
                    textureUsed = true;
                }
                if (r.chance(20)) {
                    NativeUse u;
                    u.stages = kNativeDepthAttachment;
                    u.access = r.chance(60) ? Access::Write : Access::Read;
                    st.nativeUses.push_back({kDepth, u});
                }
                if (st.nativeUses.empty()) continue;
            }
            s.push_back(st);
        } else if (k < 15) {
            if (!textureUsed && r.chance(30))
                s.push_back(step(Op::UploadImage, kTexture));
            else
                s.push_back(step(Op::Upload, b));
        } else if (k < 19) {
            s.push_back(step(Op::Submit));
            open = false;
        } else {
            s.push_back(waitFor(r.below(3)));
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
        depthFull = depth("vsFull");
        depthNone = depth("vsNone");
        // Storage writes from the vertex stage: Metal has them; Vulkan where the device does.
        vertexStores = d.caps().backend == Backend::Metal;
        for (auto& [k, v] : d.caps().manifest)
            if (k == "vertexPipelineStoresAndAtomics") vertexStores = v == "yes";
        if (vertexStores) vertexWrite = render("vsWrite", "fsWord", 0);
        // differential_table.slang's reader: the table in group 0, each reader's result in group 1.
        for (uint32_t g = 0; g < 2; ++g) lt[g] = keep(createBindGroupLayout(d, sh::differential_table(), g));
        tableMod = keep(createShaderModule(d, sh::differential_table()));
        if (tableMod) {
            ComputePipelineDesc cd;
            cd.compute = {tableMod, "csTableRead"};
            cd.bindGroupLayouts = lt;
            cd.label = "csTableRead";
            readTable = keep(d.createComputePipeline(cd));
        }
        tile = makeTileWriter(d);
    }
    ~Rig() {
        tile.reset();
        for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    }
    bool ok() const {
        return l[0] && l[1] && l[2] && l[3] && mod && write && read && readImage && writeFull && writeNone &&
               wordFull && wordNone && cells && attribute && fragmentData && fragmentImage && depthFull && depthNone &&
               (!vertexStores || vertexWrite) && lt[0] && lt[1] && readTable &&
               (!d.caps().tileMemory || tile);
    }
    // The read-only table over `data` (every element), and a reader's result group over `out`.
    BindGroup* table(Buffer* data) {
        std::vector<BindGroupEntry> e;
        for (uint32_t i = 0; i < 3; ++i) e.push_back(bindBuffer(0, data)), e.back().arrayElement = i;
        return d.createBindGroup({lt[0], e, "table"});
    }
    BindGroup* result(Buffer* out) {
        const BindGroupEntry e[] = {bindBuffer(0, out)};
        return d.createBindGroup({lt[1], e, "table result"});
    }
    BindGroupLayout* l[4] = {};
    ShaderModule* mod = nullptr;
    ComputePipeline *write = nullptr, *read = nullptr, *readImage = nullptr;
    RenderPipeline *writeFull = nullptr, *writeNone = nullptr, *wordFull = nullptr, *wordNone = nullptr,
                   *cells = nullptr, *attribute = nullptr, *fragmentData = nullptr, *fragmentImage = nullptr,
                   *depthFull = nullptr, *depthNone = nullptr, *vertexWrite = nullptr;
    bool vertexStores = false;
    BindGroupLayout* lt[2] = {};
    ShaderModule* tableMod = nullptr;
    ComputePipeline* readTable = nullptr;
    std::unique_ptr<TileWriter> tile;  // Metal with tile memory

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
    RenderPipeline* depth(const char* vs) {  // depth only: fsDepth's depth, always written
        RenderPipelineDesc pd;
        pd.vertex = {mod, vs};
        pd.fragment = {mod, "fsDepth"};
        pd.bindGroupLayouts = l;
        pd.depth.format = Format::Depth32Float;
        pd.depth.compare = CompareOp::Always;
        pd.depth.writeEnabled = true;
        pd.label = "fsDepth";
        return keep(d.createRenderPipeline(pd));
    }
};

// The resource that changes hands. Metal: a texture over a 4-byte-per-texel IOSurface, which the consumer reads on the
// CPU and the renderer can import anew; Vulkan: an exported buffer (no consumer reads it here: Vulkan's hand-off is
// the queue-family release and acquire, which need none). Null elsewhere (KosmicKrisp: no exported memory).
class Owned {
public:
    Owned(Device& dev, uint32_t seed) : d(dev) {
#ifdef __APPLE__
        if (d.caps().externalImages) {
            const int w = int(kSide), h = int(kSide), bpe = 4, bpr = int(kRowBytes);
            CFNumberRef n[4] = {CFNumberCreate(nullptr, kCFNumberIntType, &w),
                                CFNumberCreate(nullptr, kCFNumberIntType, &h),
                                CFNumberCreate(nullptr, kCFNumberIntType, &bpe),
                                CFNumberCreate(nullptr, kCFNumberIntType, &bpr)};
            const void* keys[] = {kIOSurfaceWidth, kIOSurfaceHeight, kIOSurfaceBytesPerElement, kIOSurfaceBytesPerRow};
            CFDictionaryRef props = CFDictionaryCreate(nullptr, keys, reinterpret_cast<const void**>(n), 4,
                                                       &kCFTypeDictionaryKeyCallBacks,
                                                       &kCFTypeDictionaryValueCallBacks);
            surface = IOSurfaceCreate(props);
            CFRelease(props);
            for (CFNumberRef x : n) CFRelease(x);
            if (surface) import();
            if (texture) {
                const std::vector<uint32_t> s = stamp(seed);
                d.writeTexture(texture, s.data(), kRowBytes);
            }
            return;
        }
#endif
        if (d.caps().externalMemory) {
            buffer = d.createBuffer({kBytes, kBufStorage | kBufCopySrc | kBufCopyDst | kBufExport, "owned"});
            const std::vector<uint32_t> s = stamp(seed);
            if (buffer) d.writeBuffer(buffer, 0, s.data(), kBytes);
        }
    }
    ~Owned() {
        if (texture) d.destroy(texture);
        if (buffer) d.destroy(buffer);
#ifdef __APPLE__
        if (surface) CFRelease(surface);
#endif
    }
    bool present() const { return texture || buffer; }
    // The consumer's read (Metal): the surface's words as the CPU sees them now.
    std::vector<uint32_t> consumerRead() const {
        std::vector<uint32_t> w;
#ifdef __APPLE__
        if (!surface) return w;
        w.resize(kWords);
        IOSurfaceLock(surface, kIOSurfaceLockReadOnly, nullptr);
        const auto* base = static_cast<const uint8_t*>(IOSurfaceGetBaseAddress(surface));
        const size_t bpr = IOSurfaceGetBytesPerRow(surface);
        for (uint32_t y = 0; y < kSide; ++y) std::memcpy(w.data() + y * kSide, base + y * bpr, kRowBytes);
        IOSurfaceUnlock(surface, kIOSurfaceLockReadOnly, nullptr);
#endif
        return w;
    }
    // Metal: the texture destroyed and the surface imported anew (the new one knows what the old one's work left).
    void reimport() {
#ifdef __APPLE__
        if (!texture) return;
        d.destroy(texture);
        texture = nullptr;
        import();
#endif
    }
    Texture* texture = nullptr;
    Buffer* buffer = nullptr;

private:
    Device& d;
#ifdef __APPLE__
    IOSurfaceRef surface = nullptr;
    void import() {
        texture = d.importTexture({Format::R32Uint, kSide, kSide, 1, kTexRenderAttachment | kTexCopySrc | kTexCopyDst,
                                   "owned"},
                                  {surface, 0});
    }
#endif
};

// What one run of a script gave: every output in order (each capture, in recording order, then the resources'
// final contents), and the step each came from (-1: a final content).
struct Outcome {
    std::vector<uint32_t> words;
    std::vector<int> from;
    bool complete = false;  // every output was read back
    uint64_t gpuNs = 0;     // main-queue encoders, first to last timestamp, summed (0 without timestamps)
};

// A test-only pause after every submit (ms), to show that a witness does not lean on host timing.
uint32_t pauseAfterSubmit() {
    const char* v = std::getenv("PALLADION_DIFFERENTIAL_PAUSE_MS");
    return v && *v ? uint32_t(std::strtoul(v, nullptr, 10)) : 0;
}

Outcome run(Rig& rig, const Script& script, uint32_t seed) {
    Device& d = rig.d;
    std::vector<std::function<void()>> cleanup;
    auto keep = [&](auto* x) {
        if (x) cleanup.push_back([&d, x] { d.destroy(x); });
        return x;
    };
    Outcome out;
    const bool metal = d.caps().backend == Backend::Metal;
    // Buffers A, B, C and the table's: storage, vertex input, copy source and destination.
    Buffer* buf[5] = {};
    for (uint32_t i : {0u, 1u, 2u, 4u}) {
        buf[i] = keep(d.createBuffer({kBytes, kBufStorage | kBufVertex | kBufCopySrc | kBufCopyDst, "differential"}));
        const std::vector<uint32_t> w = stamp(seed * 7 + i);
        d.writeBuffer(buf[i], 0, w.data(), kBytes);
    }
    constexpr uint64_t kBulk = 16ull << 20;
    Buffer* bulk = nullptr;  // BulkUpload's, made on first use
    Buffer* bulkCopy[2] = {};  // BulkCopy's source and destination, made on first use
    Texture* staged = nullptr;  // StagedUpload's, made on first use
    Texture* tex = keep(d.createTexture({Format::R32Uint, kSide, kSide, 1,
                                         kTexRenderAttachment | kTexSampled | kTexCopySrc | kTexCopyDst,
                                         "differential texture"}));
    {
        const std::vector<uint32_t> w = stamp(seed * 7 + 3);
        d.writeTexture(tex, w.data(), kRowBytes);
    }
    Texture* depth = keep(d.createTexture({Format::Depth32Float, kSide, kSide, 1,
                                           kTexRenderAttachment | kTexCopySrc, "differential depth"}));
    Owned owned(d, seed * 7 + 6);
    // The table's group, made at the first table read (after the writes recorded before it) and bound by every one.
    BindGroup* tableGroup = nullptr;
    // Per step: its uniforms, its bind groups, its capture or scratch target.
    struct Prepared {
        Buffer* ub = nullptr;
        BindGroup *u = nullptr, *src = nullptr, *dst = nullptr, *image = nullptr;
        Buffer* capture = nullptr;
        Texture* target = nullptr;  // a reader's capture, or a writer's scratch
    };
    std::vector<Prepared> prep(script.size());
    // The captures in recording order: a buffer, a target, or words the consumer read on the CPU.
    struct Capture {
        int step;
        Buffer* buffer = nullptr;
        Texture* target = nullptr;
        std::vector<uint32_t> host;
    };
    std::vector<Capture> captures;
    BindGroup* srcOf[5] = {};
    BindGroup* dstOf[5] = {};
    for (uint32_t i : {0u, 1u, 2u, 4u}) {
        const BindGroupEntry s[] = {bindBuffer(0, buf[i])};
        srcOf[i] = keep(d.createBindGroup({rig.l[1], s, "source"}));
        dstOf[i] = keep(d.createBindGroup({rig.l[2], s, "target"}));
    }
    BindGroup* ownedDst = nullptr;
    if (owned.buffer) {
        const BindGroupEntry s[] = {bindBuffer(0, owned.buffer)};
        ownedDst = keep(d.createBindGroup({rig.l[2], s, "owned"}));
    }
    BindGroup* imageGroup;
    {
        const BindGroupEntry e[] = {bindTexture(0, tex)};
        imageGroup = keep(d.createBindGroup({rig.l[3], e, "image"}));
    }
    auto target = [&](const char* label) {
        return keep(d.createTexture({Format::R32Uint, kSide, kSide, 1, kTexRenderAttachment | kTexCopySrc, label}));
    };
    auto captureBuffer = [&]() {
        return keep(d.createBuffer({kBytes, kBufStorage | kBufCopySrc | kBufCopyDst, "capture"}));
    };
    for (size_t i = 0; i < script.size(); ++i) {
        const Step& st = script[i];
        Prepared& p = prep[i];
        const uint32_t up[4] = {st.seed, 0, st.spin, 0};
        p.ub = keep(d.createBuffer({16, kBufUniform | kBufCopyDst, "uniforms"}));
        d.writeBuffer(p.ub, 0, up, 16);
        const BindGroupEntry ue[] = {bindBuffer(0, p.ub)};
        p.u = keep(d.createBindGroup({rig.l[0], ue, "uniforms"}));
        if (st.res < 5 && st.res != kTexture) p.src = srcOf[st.res], p.dst = dstOf[st.res];
        if (st.res == kOwned) p.dst = ownedDst;
        p.image = imageGroup;
        switch (st.op) {
            case Op::ComputeRead: case Op::ComputeReadImage: {
                p.capture = captureBuffer();
                const BindGroupEntry ce[] = {bindBuffer(0, p.capture)};
                p.dst = keep(d.createBindGroup({rig.l[2], ce, "capture"}));
                break;
            }
            case Op::CopyRead: case Op::CopyReadImage: case Op::CopyReadDepth: case Op::TableRead: case Op::OwnedRead:
                p.capture = captureBuffer();
                break;
            case Op::VertexRead: case Op::AttributeRead: case Op::FragmentRead: case Op::FragmentReadImage:
                p.target = target("capture target");
                break;
            case Op::FragmentWrite: case Op::VertexWrite: case Op::OwnedWrite: p.target = target("scratch"); break;
            default: break;
        }
    }
    {  // the setup has landed: uploads, the depth texture and the table readers' captures cleared (one may run nothing)
        CommandEncoder* enc = d.beginCommands();
        for (size_t i = 0; i < script.size(); ++i)
            if (script[i].op == Op::TableRead) enc->clearBuffer(prep[i].capture, 0, kBytes);
        RenderPassDesc rp;
        rp.depth.texture = depth;
        rp.label = "clear depth";
        if (RenderPass* r = enc->beginRenderPass(rp)) r->end();
        d.wait(d.submit(enc));
    }

    std::vector<SubmitSerial> serials;
    std::vector<std::pair<SubmitSerial, bool>> timed;  // (serial, has timestamps)
    CommandEncoder* enc = nullptr;
    bool copyEncoder = false;
    const bool timestamps = d.caps().timestamps;
    const uint32_t pause = pauseAfterSubmit();
    for (size_t i = 0; i < script.size(); ++i) {
        const Step& st = script[i];
        const Prepared& p = prep[i];
        if (p.capture) captures.push_back({int(i), p.capture, nullptr, {}});
        switch (st.op) {
            case Op::VertexRead: case Op::AttributeRead: case Op::FragmentRead: case Op::FragmentReadImage:
                captures.push_back({int(i), nullptr, p.target, {}});
                break;
            default: break;
        }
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
                              RenderPipeline* pipe, uint32_t count, Buffer* vertices = nullptr, Texture* z = nullptr) {
            ColorAttachment ca[1];
            ca[0].texture = t;
            ca[0].load = load ? LoadOp::Load : LoadOp::Clear;
            std::vector<BindGroup*> gs;
            for (auto& g : groups) gs.push_back(g.second);
            Buffer* vbs[] = {vertices};
            RenderPassDesc rp;
            if (t) rp.color = ca;
            if (z) {
                rp.depth.texture = z;
                rp.depth.load = load ? LoadOp::Load : LoadOp::Clear;
            }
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
                if (pause) std::this_thread::sleep_for(std::chrono::milliseconds(pause));
                break;
            case Op::Wait:
                if (serials.size() > st.back) d.wait(serials[serials.size() - 1 - st.back]);
                break;
            case Op::ComputeWrite:
                computePass({{0, p.u}, {2, p.dst}}, rig.write, kWords / 64, 1, st.work);
                break;
            case Op::VertexWrite:  // a triangle list of no area, kWords vertices and up to a whole triangle
                if (rig.vertexWrite)
                    renderPass(p.target, false, {{0, p.u}, {2, p.dst}}, rig.vertexWrite,
                               st.work == Work::Runs ? (kWords + 2) / 3 * 3 : 0);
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
            case Op::DepthWrite:
                renderPass(nullptr, st.load, {{0, p.u}}, st.work == Work::Empty ? rig.depthNone : rig.depthFull,
                           st.work == Work::None ? 0 : 3, nullptr, depth);
                break;
            case Op::TileWrite:
                if (rig.tile) rig.tile->record(enc, p.ub, buf[st.res], st.work == Work::Runs);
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
            case Op::StagedUpload: {
                if (!staged) staged = keep(d.createTexture({Format::R32Uint, kSide, kSide, 1, kTexCopyDst, "staged"}));
                const std::vector<uint32_t> w = stamp(st.seed);
                d.writeTexture(staged, w.data(), kRowBytes);
                break;
            }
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
            case Op::CopyReadDepth: enc->copyTextureToBuffer(depth, p.capture, 0, kRowBytes); break;
            case Op::TableRead: {  // into its capture, through a result group of its own
                if (!tableGroup) tableGroup = keep(rig.table(buf[kTableData]));
                BindGroup* result = keep(rig.result(p.capture));
                BindGroup* gs[] = {tableGroup, result};
                if (ComputePass* c = enc->beginComputePass({gs, "table read"})) {
                    c->setPipeline(rig.readTable);
                    c->setBindGroup(0, tableGroup);
                    c->setBindGroup(1, result);
                    c->dispatch(st.work == Work::Runs ? kWords / 64 : 0);
                    c->end();
                }
                break;
            }
            case Op::NativeEmpty: {
                std::vector<NativeUse> uses;
                for (auto [r, u] : st.nativeUses) {
                    if (r == kTexture)
                        u.texture = tex;
                    else if (r == kDepth)
                        u.texture = depth;
                    else
                        u.buffer = buf[r];
                    uses.push_back(u);
                }
                if (NativePass* n = enc->beginNativePass({uses, "empty native pass"})) n->end();
                break;
            }
            case Op::OwnedWrite:
                if (owned.texture)
                    renderPass(owned.texture, false, {{0, p.u}}, rig.wordFull, 3);
                else if (owned.buffer)
                    computePass({{0, p.u}, {2, p.dst}}, rig.write, kWords / 64, 1, Work::Runs);
                break;
            case Op::OwnedRead:
                if (owned.texture)
                    enc->copyTextureToBuffer(owned.texture, p.capture, 0, kRowBytes);
                else if (owned.buffer)
                    enc->copyBufferToBuffer(owned.buffer, 0, p.capture, 0, kBytes);
                else
                    enc->clearBuffer(p.capture, 0, kBytes);
                break;
            case Op::HandOff:
                if (owned.texture) enc->handOff(owned.texture);
                if (owned.buffer) enc->handOff(owned.buffer);
                break;
            case Op::ConsumerRead:
                if (metal && owned.texture) captures.push_back({int(i), nullptr, nullptr, owned.consumerRead()});
                break;
            case Op::TakeBack:
                if (owned.texture) enc->takeBack(owned.texture);
                if (owned.buffer) enc->takeBack(owned.buffer);
                break;
            case Op::Reimport: owned.reimport(); break;
        }
    }

    // Everything back: the captures in recording order, then the resources as they ended.
    size_t gpuOutputs = 0;
    for (const Capture& c : captures) gpuOutputs += c.host.empty();
    const size_t finals = 6 + (owned.present() ? 1 : 0);
    Buffer* rb = keep(d.createBuffer({(gpuOutputs + finals) * kBytes, kBufReadback | kBufCopyDst,
                                      "differential readback"}));
    enc = d.beginCommands();
    uint64_t at = 0;
    for (const Capture& c : captures) {
        if (c.buffer) enc->copyBufferToBuffer(c.buffer, 0, rb, (at++) * kBytes, kBytes);
        if (c.target) enc->copyTextureToBuffer(c.target, rb, (at++) * kBytes, kRowBytes);
    }
    for (uint32_t i : {0u, 1u, 2u, 4u}) enc->copyBufferToBuffer(buf[i], 0, rb, (at++) * kBytes, kBytes);
    enc->copyTextureToBuffer(tex, rb, (at++) * kBytes, kRowBytes);
    enc->copyTextureToBuffer(depth, rb, (at++) * kBytes, kRowBytes);
    if (owned.texture) enc->copyTextureToBuffer(owned.texture, rb, (at++) * kBytes, kRowBytes);
    if (owned.buffer) enc->copyBufferToBuffer(owned.buffer, 0, rb, (at++) * kBytes, kBytes);
    d.wait(d.submit(enc));
    const auto* w = static_cast<const uint32_t*>(d.mapRead(rb));
    out.complete = w != nullptr && at == gpuOutputs + finals;
    if (w) {
        size_t g = 0;
        for (const Capture& c : captures) {
            const uint32_t* from = c.host.empty() ? w + (g++) * kWords : c.host.data();
            out.words.insert(out.words.end(), from, from + kWords);
            out.from.push_back(c.step);
        }
        out.words.insert(out.words.end(), w + g * kWords, w + (g + finals) * kWords);
        out.from.insert(out.from.end(), finals, -1);
    }
    for (auto [serial, has] : timed) {
        uint64_t ns[2] = {};
        if (has && d.readTimestamps(serial, ns)) out.gpuNs += ns[1] - ns[0];
    }
    for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    return out;
}

// The seed window: PALLADION_DIFFERENTIAL_FIRST_SEED (default 1) and PALLADION_DIFFERENTIAL_SEEDS (default the fixed
// set), each a whole number, the window within 1..2^32 - 1. False, with the reason, otherwise.
struct Window {
    uint32_t first = 1, count = kFixedSeeds;
};
bool seedWindow(Window& w, std::string& error) {
    auto read = [&](const char* name, uint32_t& v) {
        const char* s = std::getenv(name);
        if (!s || !*s) return true;
        char* end = nullptr;
        const unsigned long long x = std::strtoull(s, &end, 10);
        if (*end || *s == '-' || x > UINT32_MAX) {
            error = std::string(name) + "='" + s + "' is not a whole number below 2^32";
            return false;
        }
        v = uint32_t(x);
        return true;
    };
    if (!read("PALLADION_DIFFERENTIAL_FIRST_SEED", w.first) || !read("PALLADION_DIFFERENTIAL_SEEDS", w.count))
        return false;
    if (w.first == 0 || w.count == 0 || uint64_t(w.first) + w.count - 1 > UINT32_MAX) {
        error = "the seed window " + std::to_string(w.first) + " + " + std::to_string(w.count) +
                " is empty or leaves 1..2^32 - 1";
        return false;
    }
    return true;
}

// The oracle's outcome per seed. The fixed seeds' are kept for the suite (the mutation suite reuses them; reset() in
// its TearDownTestSuite); a wider window's are computed, compared and dropped.
struct Oracle {
    std::map<uint32_t, Outcome> kept;
    std::unique_ptr<Device> dev;
    std::unique_ptr<Rig> rig;
    void reset() {
        kept.clear();
        rig.reset();
        dev.reset();
    }
};
Oracle& oracle() {
    static Oracle o;
    return o;
}
Outcome oracleOutcome(uint32_t seed) {
    Oracle& o = oracle();
    if (auto it = o.kept.find(seed); it != o.kept.end()) return it->second;
    if (!o.dev) {
        DeviceOptions opt;
        opt.sync = SyncMode::Oracle;
        o.dev = makeDevice(opt);
        if (o.dev) o.rig = std::make_unique<Rig>(*o.dev);
    }
    Outcome w;
    if (o.rig && o.rig->ok()) w = run(*o.rig, generate(seed), seed);
    EXPECT_EQ(o.dev ? o.dev->errorCount() : 1u, 0u) << "errors on the oracle's device, seed " << seed;
    if (seed <= kFixedSeeds) o.kept[seed] = w;
    return w;
}

// A device of the run's backend with the copy queue, whose errors (reported on any thread) are collected.
struct Errors {
    std::mutex m;
    std::vector<std::string> v;
    size_t size() {
        std::lock_guard<std::mutex> g(m);
        return v.size();
    }
    std::vector<std::string> since(size_t i) {
        std::lock_guard<std::mutex> g(m);
        return {v.begin() + std::ptrdiff_t(std::min(i, v.size())), v.end()};
    }
};
std::unique_ptr<Device> deviceFor(SyncMode mode, Errors& errors) {
    DeviceOptions o;
    o.sync = mode;
    o.copyQueue = true;
    o.onError = [&errors](const char* m) {
        std::lock_guard<std::mutex> g(errors.m);
        errors.v.emplace_back(m);
    };
    return makeDevice(o);
}

// The first differing word, for a failure message: the output, the step whose capture it is, and the word.
std::string firstDifference(const Outcome& got, const Outcome& want, const Script& script) {
    size_t i = 0;
    while (i < got.words.size() && i < want.words.size() && got.words[i] == want.words[i]) ++i;
    if (i == got.words.size() && i == want.words.size()) return "";
    const size_t output = i / kWords;
    const int step = output < want.from.size() ? want.from[output] : -1;
    std::string where = step >= 0 ? "the capture of step " + std::to_string(step) + " (" +
                                        describe(script[size_t(step)]) + ")"
                                  : "a final content (A, B, C, D, T, Z, then S where there is one)";
    return "output " + std::to_string(output) + ", " + where + ", word " + std::to_string(i % kWords) + ": " +
           (i < got.words.size() ? std::to_string(got.words[i]) : "missing") + " where the oracle has " +
           (i < want.words.size() ? std::to_string(want.words[i]) : "nothing");
}

class Differential : public Case {
public:
    static void TearDownTestSuite() { oracle().reset(); }
};

TEST_F(Differential, FixedSeedsGiveTheOraclesResults) {
    Window win;
    std::string bad;
    ASSERT_TRUE(seedWindow(win, bad)) << bad;
    Errors errors;
    std::unique_ptr<Device> dd = deviceFor(SyncMode::Derived, errors);
    ASSERT_TRUE(dd);
    if (requireCopyQueue()) ASSERT_TRUE(dd->caps().copyQueue) << "this host has a copy queue";
    Rig rig(*dd);
    ASSERT_TRUE(rig.ok());
    uint64_t gpuNs = 0;
    for (uint32_t k = 0; k < win.count; ++k) {
        const uint32_t seed = win.first + k;
        const Script script = generate(seed);
        const Outcome got = run(rig, script, seed);
        gpuNs += got.gpuNs;
        const uint32_t deviceErrors = dd->errorCount();  // drains the command buffers' feedback too
        const Outcome want = oracleOutcome(seed);
        ASSERT_TRUE(want.complete) << "the oracle ran nothing, seed " << seed;
        ASSERT_TRUE(got.complete) << "seed " << seed << ": not every output was read back\n" << describe(script);
        const std::string diff = firstDifference(got, want, script);
        EXPECT_TRUE(diff.empty()) << "seed " << seed << ": " << diff << "\n" << describe(script);
        const std::vector<std::string> e = errors.since(0);
        ASSERT_TRUE(e.empty() && deviceErrors == 0)
            << "seed " << seed << ": " << deviceErrors << " errors" << (e.empty() ? "" : ", the first: " + e.front())
            << "\n" << describe(script);
    }
    const SyncCounters k = dd->syncCounters();
    EXPECT_EQ(k.fullBarriers, 0u) << "derived synchronisation recorded a full barrier";
    recordObservation("differential.seeds", std::to_string(win.first) + ".." +
                                                std::to_string(win.first + (win.count - 1)));
    recordObservation("differential.copy-queue", dd->caps().copyQueue ? "yes" : "no");
    recordObservation("differential.barriers", std::to_string(k.barriers));
    recordObservation("differential.memory-dependencies", std::to_string(k.memoryDependencies));
    recordObservation("differential.layout-transitions", std::to_string(k.layoutTransitions));
    recordObservation("differential.layout-barriers", std::to_string(k.layoutBarriers));
    recordObservation("differential.queue-waits", std::to_string(k.queueWaits));
    if (gpuNs) recordGpuTime("differential", gpuNs);
}

// Each known hole, reinstated, on the fixed seeds: a seed shows it with a capture off the oracle's, on a run that read
// every output the oracle's run read back (the same captures and words) and reported no error, or with
// synchronisation-validation diagnostics (Vulkan's "hazard detected" messages) and no other error. A run that read back
// other outputs, or reported any other error, witnesses nothing and is counted apart. Required where the hardware shows
// it (K2.d's measurements): on Metal (Apple M1 Max, M2 Pro), a declared write that replaces and the late upload; on the
// L4, the own write that masks the copy queue's. Elsewhere what the run saw is recorded. Not seen on that hardware: the
// second reader and completion's visibility (Apple GPUs order and keep coherent what the header does not promise); on
// the L4 the late upload, the dropped copy-queue wait and the declared write that replaces (its driver orders them;
// validation, which chains through stage masks, flags the last only on the odd seed).
class DifferentialMutations : public Case, public ::testing::WithParamInterface<SyncMode> {
public:
    static void TearDownTestSuite() { oracle().reset(); }
};
TEST_P(DifferentialMutations, AreSeen) {
    const SyncMode mode = GetParam();
    Window win;
    std::string bad;
    ASSERT_TRUE(seedWindow(win, bad)) << bad;
    Errors errors;
    std::unique_ptr<Device> md = deviceFor(mode, errors);
    ASSERT_TRUE(md);
    const bool metal = md->caps().backend == Backend::Metal;
    if (!metal && mode == SyncMode::MutationSecondReaderUnordered) GTEST_SKIP() << "a Metal 4 hole";
    if (!md->caps().copyQueue &&
        (mode == SyncMode::MutationDeclaredWriteDropsWait || mode == SyncMode::MutationOwnWriteMasksOtherQueue))
        GTEST_SKIP() << "a copy-queue hole, and this device has none";
    Rig rig(*md);
    ASSERT_TRUE(rig.ok());
    uint32_t wrong = 0, diagnosed = 0, failed = 0;
    std::string seeds;  // the first ten that showed it ("v": by a diagnostic only)
    std::string firstOther;
    for (uint32_t k = 0; k < win.count; ++k) {
        const uint32_t seed = win.first + k;
        const size_t before = errors.size();
        const Outcome got = run(rig, generate(seed), seed);
        md->errorCount();  // drains the command buffers' feedback into `errors`
        const std::vector<std::string> e = errors.since(before);
        const Outcome want = oracleOutcome(seed);
        // A run witnesses nothing unless both outcomes are complete, the run read back the oracle's outputs (the
        // same captures, of the same steps, and the same number of words: a resource the run alone failed to make
        // is no witness), and every error it reported is a hazard diagnostic; then it shows the hole by its bytes
        // (no error) or by its diagnostics.
        const bool hazardsOnly = std::all_of(e.begin(), e.end(), [](const std::string& m) {
            return m.find("hazard detected") != std::string::npos;
        });
        const bool sameOutputs =
            got.complete && want.complete && got.from == want.from && got.words.size() == want.words.size();
        if (!sameOutputs || !hazardsOnly) {
            if (firstOther.empty())
                firstOther = "seed " + std::to_string(seed) + ": " +
                             (!sameOutputs ? "incomplete, or other outputs than the oracle's"
                                           : "an error: " + e.front().substr(0, 300));
            ++failed;
            continue;
        }
        const bool differs = e.empty() && got.words != want.words;
        if (!differs && e.empty()) continue;
        wrong += differs;
        diagnosed += !differs;
        if (wrong + diagnosed <= 10)
            seeds += (seeds.empty() ? "" : " ") + std::to_string(seed) + (differs ? "" : "v");
    }
    const std::string seen = std::to_string(wrong) + " of " + std::to_string(win.count) + " seeds wrong, " +
                             std::to_string(diagnosed) + " more diagnosed" +
                             (wrong + diagnosed ? " (" + seeds + (wrong + diagnosed > 10 ? " ..." : "") + ")" : "") +
                             ", " + std::to_string(failed) + " runs with other errors or incomplete" +
                             (firstOther.empty() ? "" : " (" + firstOther + ")") + ", " +
                             std::to_string(errors.size()) + " errors, " +
                             std::to_string(md->syncCounters().barriers) + " barriers";
    recordObservation(
        std::string("differential.mutation.") + testing::UnitTest::GetInstance()->current_test_info()->name(), seen);
    const bool l4 = !metal && requireCopyQueue();
    const bool required =
        (metal && (mode == SyncMode::MutationDeclaredWriteReplaces || mode == SyncMode::MutationLateUploadDropped)) ||
        (l4 && mode == SyncMode::MutationOwnWriteMasksOtherQueue);
    if (required) EXPECT_GT(wrong + diagnosed, 0u) << "the hole did not show on the fixed seeds: " << seen;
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
