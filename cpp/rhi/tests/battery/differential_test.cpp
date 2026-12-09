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
#include "mutant_program.h"
#include "palladion/rhi/vulkan/native.h"
#include "palladion/shaders/pld_rhi_battery_shaders.h"
#include "variants.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <type_traits>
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

// What each command of a run touches, for the mutant differential (Vulkan; `tr` set): from the step and what the RHI
// documents of each command, in the model's bits, nothing taken from the derivation. A draw or dispatch that runs
// nothing (a zero-count dispatch, a draw of no area) still counts as recorded (Touch::ran false).
namespace vk = ::battery::mutants::sc::vk;
using mutants::Touch;
uint64_t handle(Buffer* b) { return reinterpret_cast<uint64_t>(palladion::rhi::vulkan::buffer(b)); }
uint64_t handle(Texture* t) { return reinterpret_cast<uint64_t>(palladion::rhi::vulkan::image(t)); }
Touch touch(uint64_t r, uint32_t stage, uint32_t access, bool ran = true) {
    constexpr uint32_t writes = vk::ShaderStorageWrite | vk::ColorAttachmentWrite | vk::DepthStencilWrite |
                                vk::TransferWrite;
    return {r, stage, access, (access & writes) != 0, ran};
}
Touch work(uint32_t stage, bool ran = true) { return {0, stage, 0, false, ran}; }
// An RWStructuredBuffer of these shaders (differential*.slang): each only stores to it, so the access is a write.
constexpr uint32_t kStore = vk::ShaderStorageWrite;
// A render pass: its colour attachment and depth attachment, each loaded (a read) or cleared (a write), then stored (a
// write), the depth test's read and write when a draw runs, and the draw's vertex and fragment work. A load and a
// store are separate accesses (Vulkan's load operation reads, its store operation writes): a hazard on a load is a
// read's.
std::vector<Touch> renderTouches(Texture* color, Texture* depth, bool load, bool draw, bool fragments) {
    std::vector<Touch> t;
    if (color) {
        if (load) t.push_back(touch(handle(color), vk::ColorAttachmentOutput, vk::ColorAttachmentRead));
        t.push_back(touch(handle(color), vk::ColorAttachmentOutput, vk::ColorAttachmentWrite));
    }
    if (depth) {
        t.push_back(touch(handle(depth), vk::EarlyFragmentTests, load ? vk::DepthStencilRead : vk::DepthStencilWrite));
        if (draw)  // the depth test, in either fragment-test stage
            for (uint32_t stage : {vk::EarlyFragmentTests, vk::LateFragmentTests}) {
                t.push_back(touch(handle(depth), stage, vk::DepthStencilRead));
                t.push_back(touch(handle(depth), stage, vk::DepthStencilWrite));
            }
        t.push_back(touch(handle(depth), vk::LateFragmentTests, vk::DepthStencilWrite));  // the store
    }
    if (draw) {
        t.push_back(work(vk::VertexShader));
        t.push_back(work(vk::FragmentShader, fragments));
    }
    return t;
}
Touch copyRead(uint64_t r) { return touch(r, vk::Copy, vk::TransferRead); }
Touch copyWrite(uint64_t r) { return touch(r, vk::Copy, vk::TransferWrite); }

Outcome run(Rig& rig, const Script& script, uint32_t seed, mutants::Trace* tr = nullptr) {
    Device& d = rig.d;
    auto traced = [&](auto touches) {
        if (tr) tr->unit(touches());
    };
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
            if (script[i].op == Op::TableRead) {
                enc->clearBuffer(prep[i].capture, 0, kBytes);
                traced([&] {
                    return std::vector<Touch>{touch(handle(prep[i].capture), vk::Clear, vk::TransferWrite)};
                });
            }
        RenderPassDesc rp;
        rp.depth.texture = depth;
        rp.label = "clear depth";
        if (RenderPass* r = enc->beginRenderPass(rp)) {
            r->end();
            traced([&] { return renderTouches(nullptr, depth, false, false, false); });
        }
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
        // A compute pass; `touched`: its dispatch's accesses (when it has one), each run unless the dispatch is empty.
        auto computePass = [&](std::initializer_list<std::pair<uint32_t, BindGroup*>> groups, ComputePipeline* pipe,
                               uint32_t x, uint32_t y, Work work, std::function<std::vector<Touch>()> touched) {
            std::vector<BindGroup*> gs;
            for (auto& g : groups) gs.push_back(g.second);
            ComputePass* c = enc->beginComputePass({gs, opName(st.op)});
            if (!c) return;
            c->setPipeline(pipe);
            for (auto& g : groups) c->setBindGroup(g.first, g.second);
            if (work == Work::Runs) c->dispatch(x, y);
            else if (work == Work::Empty) c->dispatch(0, y);
            c->end();
            traced([&] {
                std::vector<Touch> t = work == Work::None ? std::vector<Touch>{} : touched();
                for (Touch& u : t) u.ran = work == Work::Runs;
                return t;
            });
        };
        // A render pass; `touched`: its draw's accesses besides the attachments' (when it has one), at stages that
        // run when `fragments` says so for the fragment stage.
        auto renderPass = [&](Texture* t, bool load, std::initializer_list<std::pair<uint32_t, BindGroup*>> groups,
                              RenderPipeline* pipe, uint32_t count, bool fragments,
                              std::function<std::vector<Touch>()> touched, Buffer* vertices = nullptr,
                              Texture* z = nullptr) {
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
            traced([&] {
                std::vector<Touch> all = renderTouches(t, z, load, count != 0, fragments);
                if (count)
                    for (Touch u : touched()) {
                        u.ran = u.stage != vk::FragmentShader || fragments;
                        all.push_back(u);
                    }
                return all;
            });
        };
        const auto none = [] { return std::vector<Touch>{}; };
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
            case Op::ComputeWrite:  // csWrite: the uniforms, its target
                computePass({{0, p.u}, {2, p.dst}}, rig.write, kWords / 64, 1, st.work, [&] {
                    return std::vector<Touch>{touch(handle(p.ub), vk::ComputeShader, vk::UniformRead),
                                              touch(handle(buf[st.res]), vk::ComputeShader, kStore)};
                });
                break;
            case Op::VertexWrite:  // a triangle list of no area, kWords vertices and up to a whole triangle
                if (rig.vertexWrite)
                    renderPass(p.target, false, {{0, p.u}, {2, p.dst}}, rig.vertexWrite,
                               st.work == Work::Runs ? (kWords + 2) / 3 * 3 : 0, false, [&] {
                                   return std::vector<Touch>{touch(handle(p.ub), vk::VertexShader, vk::UniformRead),
                                                             touch(handle(buf[st.res]), vk::VertexShader, kStore),
                                                             touch(handle(p.ub), vk::FragmentShader, vk::UniformRead)};
                               });
                break;
            case Op::FragmentWrite:  // fsWrite: the uniforms, its target, in the fragment stage
                renderPass(p.target, false, {{0, p.u}, {2, p.dst}},
                           st.work == Work::Empty ? rig.writeNone : rig.writeFull,
                           st.work == Work::None ? 0 : 3, st.work == Work::Runs, [&] {
                               return std::vector<Touch>{touch(handle(p.ub), vk::FragmentShader, vk::UniformRead),
                                                         touch(handle(buf[st.res]), vk::FragmentShader, kStore)};
                           });
                break;
            case Op::ColorWrite:  // fsWord: the uniforms; its output is the attachment's
                renderPass(tex, st.load, {{0, p.u}}, st.work == Work::Empty ? rig.wordNone : rig.wordFull,
                           st.work == Work::None ? 0 : 3, st.work == Work::Runs, [&] {
                               return std::vector<Touch>{touch(handle(p.ub), vk::FragmentShader, vk::UniformRead)};
                           });
                break;
            case Op::DepthWrite:  // fsDepth: the uniforms; its depth is the attachment's
                renderPass(nullptr, st.load, {{0, p.u}}, st.work == Work::Empty ? rig.depthNone : rig.depthFull,
                           st.work == Work::None ? 0 : 3, st.work == Work::Runs, [&] {
                               return std::vector<Touch>{touch(handle(p.ub), vk::FragmentShader, vk::UniformRead)};
                           }, nullptr, depth);
                break;
            case Op::TileWrite:
                if (rig.tile) rig.tile->record(enc, p.ub, buf[st.res], st.work == Work::Runs);
                break;
            case Op::Copy:
                enc->copyBufferToBuffer(buf[st.src], 0, buf[st.res], 0, kBytes);
                traced([&] {
                    return std::vector<Touch>{copyRead(handle(buf[st.src])), copyWrite(handle(buf[st.res]))};
                });
                break;
            case Op::Clear:
                enc->clearBuffer(buf[st.res], 0, kBytes);
                traced([&] { return std::vector<Touch>{touch(handle(buf[st.res]), vk::Clear, vk::TransferWrite)}; });
                break;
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
                for (int k = 0; k < 4; ++k) {
                    enc->copyBufferToBuffer(bulkCopy[k & 1], 0, bulkCopy[1 - (k & 1)], 0, kBulk);
                    traced([&] {
                        return std::vector<Touch>{copyRead(handle(bulkCopy[k & 1])),
                                                  copyWrite(handle(bulkCopy[1 - (k & 1)]))};
                    });
                }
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
            case Op::ComputeRead:  // csRead: the source, the capture
                computePass({{1, p.src}, {2, p.dst}}, rig.read, kWords / 64, 1, Work::Runs, [&] {
                    return std::vector<Touch>{touch(handle(buf[st.res]), vk::ComputeShader, vk::ShaderStorageRead),
                                              touch(handle(p.capture), vk::ComputeShader, kStore)};
                });
                break;
            case Op::ComputeReadImage:  // csReadImage: the texture (a sampled image), the capture
                computePass({{2, p.dst}, {3, p.image}}, rig.readImage, kSide / 8, kSide / 8, Work::Runs, [&] {
                    return std::vector<Touch>{touch(handle(tex), vk::ComputeShader, vk::ShaderSampledRead),
                                              touch(handle(p.capture), vk::ComputeShader, kStore)};
                });
                break;
            case Op::VertexRead:  // vsCells reads the source
                renderPass(p.target, false, {{1, p.src}}, rig.cells, kCellVertices, true, [&] {
                    return std::vector<Touch>{touch(handle(buf[st.res]), vk::VertexShader, vk::ShaderStorageRead)};
                });
                break;
            case Op::AttributeRead:  // the source as a vertex buffer
                renderPass(p.target, false, {}, rig.attribute, kCellVertices, true, [&] {
                    return std::vector<Touch>{touch(handle(buf[st.res]), vk::VertexInput, vk::VertexAttributeRead)};
                }, buf[st.res]);
                break;
            case Op::FragmentRead:  // fsReadData reads the source
                renderPass(p.target, false, {{1, p.src}}, rig.fragmentData, 3, true, [&] {
                    return std::vector<Touch>{touch(handle(buf[st.res]), vk::FragmentShader, vk::ShaderStorageRead)};
                });
                break;
            case Op::FragmentReadImage:  // fsReadImage reads the texture
                renderPass(p.target, false, {{3, p.image}}, rig.fragmentImage, 3, true, [&] {
                    return std::vector<Touch>{touch(handle(tex), vk::FragmentShader, vk::ShaderSampledRead)};
                });
                break;
            case Op::CopyRead:
                enc->copyBufferToBuffer(buf[st.res], 0, p.capture, 0, kBytes);
                traced([&] { return std::vector<Touch>{copyRead(handle(buf[st.res])), copyWrite(handle(p.capture))}; });
                break;
            case Op::CopyReadImage:
                enc->copyTextureToBuffer(tex, p.capture, 0, kRowBytes);
                traced([&] { return std::vector<Touch>{copyRead(handle(tex)), copyWrite(handle(p.capture))}; });
                break;
            case Op::CopyReadDepth:
                enc->copyTextureToBuffer(depth, p.capture, 0, kRowBytes);
                traced([&] { return std::vector<Touch>{copyRead(handle(depth)), copyWrite(handle(p.capture))}; });
                break;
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
                    traced([&] {  // csTableRead: the table's buffer, the capture
                        const bool ran = st.work == Work::Runs;
                        return std::vector<Touch>{
                            touch(handle(buf[kTableData]), vk::ComputeShader, vk::ShaderStorageRead, ran),
                            touch(handle(p.capture), vk::ComputeShader, kStore, ran)};
                    });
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
                if (NativePass* n = enc->beginNativePass({uses, "empty native pass"})) {
                    n->end();
                    traced(none);  // it declares, and runs nothing
                }
                break;
            }
            case Op::OwnedWrite:
                if (owned.texture)
                    renderPass(owned.texture, false, {{0, p.u}}, rig.wordFull, 3, true, none);
                else if (owned.buffer)
                    computePass({{0, p.u}, {2, p.dst}}, rig.write, kWords / 64, 1, Work::Runs, [&] {
                        return std::vector<Touch>{touch(handle(p.ub), vk::ComputeShader, vk::UniformRead),
                                                  touch(handle(owned.buffer), vk::ComputeShader, kStore)};
                    });
                break;
            case Op::OwnedRead:
                if (owned.texture) {
                    enc->copyTextureToBuffer(owned.texture, p.capture, 0, kRowBytes);
                } else if (owned.buffer) {
                    enc->copyBufferToBuffer(owned.buffer, 0, p.capture, 0, kBytes);
                    traced([&] {
                        return std::vector<Touch>{copyRead(handle(owned.buffer)), copyWrite(handle(p.capture))};
                    });
                } else {
                    enc->clearBuffer(p.capture, 0, kBytes);
                    traced([&] { return std::vector<Touch>{touch(handle(p.capture), vk::Clear, vk::TransferWrite)}; });
                }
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
    auto readBack = [&](auto* from) {  // into a range of the readback buffer of its own
        if constexpr (std::is_same_v<decltype(from), Buffer*>)
            enc->copyBufferToBuffer(from, 0, rb, at * kBytes, kBytes);
        else
            enc->copyTextureToBuffer(from, rb, at * kBytes, kRowBytes);
        ++at;
        traced([&] {
            Touch range = copyWrite(handle(rb));
            range.part = uint32_t(at);
            return std::vector<Touch>{copyRead(handle(from)), range};
        });
    };
    for (const Capture& c : captures) {
        if (c.buffer) readBack(c.buffer);
        if (c.target) readBack(c.target);
    }
    for (uint32_t i : {0u, 1u, 2u, 4u}) readBack(buf[i]);
    readBack(tex);
    readBack(depth);
    if (owned.texture) readBack(owned.texture);
    if (owned.buffer) readBack(owned.buffer);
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
    o.onError = [&errors](const char* m) {
        std::lock_guard<std::mutex> g(errors.m);
        errors.v.emplace_back(m);
    };
    return makeDevice(o);
}
// What a run with the copy queue asked for (copyQueueWanted) must get: with it off, no copy queue; with it on, on a
// host that has one (PALLADION_REQUIRE_COPY_QUEUE=1), the copy queue. Empty when it does, else what is wrong.
std::string copyQueueMismatch(const Device& d) {
    if (!copyQueueWanted() && d.caps().copyQueue) return "the copy queue is off (PALLADION_COPY_QUEUE=0), yet in use";
    if (copyQueueWanted() && requireCopyQueue() && !d.caps().copyQueue) return "this host has a copy queue";
    return "";
}

// Synchronisation validation's positive controls (Vulkan): on a device made as the battery's are but recording no
// barrier (SyncMode::DropBarriers), a compute pass reads buffer A through a storage descriptor after a write that
// nothing orders before it; validation must report the hazard through the device's error callback. At record time
// (`submitted` false) a compute pass wrote A in the same command buffer, and the report is the dispatch's. At submit
// time an upload wrote A, in the command buffer the backend submits ahead of the encoder's in the same batch: only
// the layer's submit-time validation sees the two together, and the report is the submission's. (Not across
// batches: the host's reads of a timeline between them make the layer retire the earlier batch, the blind spot the
// K2 report records.) Empty when it is reported, else why not. Each fails when synchronisation validation is off
// (or, the second, its submit-time validation), and when the layer does not see what shaders access through
// descriptors (its shader-access heuristic, which device_vk.cpp turns on with synchronisation validation).
std::string syncValidationControl(bool submitted = false) {
    Errors errors;
    std::unique_ptr<Device> d = deviceFor(SyncMode::DropBarriers, errors);
    if (!d) return "no device";
    if (!d->caps().validation) return "validation is not active";
    {
        Rig rig(*d);
        if (!rig.ok()) return "the rig failed";
        Script script;
        auto add = [&](Op op) {
            script.emplace_back();
            script.back().op = op;
            return &script.back();
        };
        add(Op::Begin);
        if (submitted) {
            add(Op::Upload)->seed = 1;
        } else {
            Step* write = add(Op::ComputeWrite);
            write->seed = 1, write->spin = 20000;
        }
        add(Op::ComputeRead);
        add(Op::Submit);
        run(rig, script, 1);
        d->errorCount();  // drains the command buffers' feedback
    }
    const std::vector<std::string> e = errors.since(0);
    auto has = [](const std::string& m, const char* what) { return m.find(what) != std::string::npos; };
    for (const std::string& m : e)
        if (has(m, "hazard detected") && has(m, "vkCmdDispatch") && has(m, "vkQueueSubmit") == submitted) return "";
    return std::string("no hazard reported at ") + (submitted ? "the submission" : "a dispatch") + ", of " +
           std::to_string(e.size()) + " messages" + (e.empty() ? "" : ", the first: " + e.front().substr(0, 300));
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
    const std::string queue = copyQueueMismatch(*dd);
    ASSERT_TRUE(queue.empty()) << queue;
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

std::string firstOf(const std::vector<std::string>& v) { return v.empty() ? "" : v.front().substr(0, 300); }
// FD8's standing identity: the copy queue on and off give the same bytes on the fixed seeds (the copy queue is tuning,
// outside the preset key). Where the host has no copy queue both devices run its encoders on the main queue.
TEST_F(Differential, CopyQueueOnAndOffGiveTheSameBytes) {
    if (!copyQueueWanted()) GTEST_SKIP() << "PALLADION_COPY_QUEUE=0: both devices would run without it";
    Window win;
    std::string bad;
    ASSERT_TRUE(seedWindow(win, bad)) << bad;
    Errors errors[2];
    std::unique_ptr<Device> devs[2];
    for (int on : {0, 1}) {
        DeviceOptions o;
        o.copyQueue = on;
        o.onError = [&e = errors[on]](const char* m) {
            std::lock_guard<std::mutex> g(e.m);
            e.v.emplace_back(m);
        };
        devs[on] = makeDevice(o);
        ASSERT_TRUE(devs[on]);
    }
    ASSERT_FALSE(devs[0]->caps().copyQueue);
    if (requireCopyQueue()) ASSERT_TRUE(devs[1]->caps().copyQueue) << "this host has a copy queue";
    Rig off(*devs[0]), on(*devs[1]);
    ASSERT_TRUE(off.ok() && on.ok());
    uint32_t compared = 0;
    for (uint32_t k = 0; k < win.count; ++k) {
        const uint32_t seed = win.first + k;
        const Script script = generate(seed);
        const Outcome a = run(off, script, seed), b = run(on, script, seed);
        ASSERT_TRUE(a.complete && b.complete) << "seed " << seed << ": not every output was read back";
        EXPECT_TRUE(a.from == b.from && a.words == b.words)
            << "seed " << seed << ", copy queue on against off: " << firstDifference(b, a, script);
        compared += a.from == b.from && a.words == b.words;
    }
    for (int i : {0, 1})
        EXPECT_TRUE(errors[i].size() == 0 && devs[i]->errorCount() == 0)
            << "copy queue " << (i ? "on" : "off") << ": " << devs[i]->errorCount() << " errors, the first: "
            << firstOf(errors[i].since(0));
    recordObservation("differential.copy-queue-identity",
                      std::to_string(compared) + " of " + std::to_string(win.count) + " seeds identical, copy queue " +
                          (devs[1]->caps().copyQueue ? "on" : "absent") + " against off");
}

// Validation's in-pass exemption (ComputePassDesc::raceFreeBuffers), on Vulkan under validation. Targets: buffers A
// and B, each bound whole, and the views of mips 0, 1 and 2 of one R32Uint storage texture (64, 32 and 16 texels
// wide). A dispatch writes `count` words (or columns, every row) of its target from `first` (exemption.slang), so two
// dispatches of a pass can write disjoint locations through descriptors whose ranges overlap: a report between them
// is the shader-access heuristic's false positive, which naming the target legitimately covers.
// Buffers A and B; views of mips 0, 1 and 2 of one texture, and a second view of mip 1.
enum ExemptionTarget : int { kA, kB, kMip0, kMip1, kMip2, kMip1Again, kTargets };
uint32_t mipOf(int target) { return target == kMip1Again ? 1u : uint32_t(target - kMip0); }
struct ControlDispatch {
    int target;
    uint32_t first, count;
};
struct ControlPass {
    const char* label;
    std::vector<ControlDispatch> dispatches;
    std::vector<int> raceFree;  // targets the pass names
    // Instead of dispatches, a native pass that declares a copy-stage write of A, opens a debug label of this name and
    // fills A (Vulkan's own commands, as a native pass may record them).
    const char* nativeLabel = nullptr;
    // Before the pass, A is renamed so that the reports on it carry a line "prior_debug_region = <this pass's label>"
    // ahead of the layer's own extra properties: the label as the backend will name the pass, its device nonce read
    // from an earlier report.
    bool forgePrior = false;
    // The pass is left open and the encoder submitted (an error), its work waited for; a new encoder follows.
    bool submitOpen = false;
};
struct ExemptionRun {
    std::vector<std::string> errors;
    std::map<std::string, uint32_t> exempted;
    // After a submission that ended an open pass (ControlPass::submitOpen): the command buffers with a pass's label
    // still open.
    std::vector<VkCommandBuffer> openAfterSubmit;
};
ExemptionRun exemptionRun(SyncMode mode, const std::vector<ControlPass>& passes) {
    ExemptionRun out;
    Errors errors;
    std::unique_ptr<Device> d = deviceFor(mode, errors);
    std::vector<std::function<void()>> cleanup;
    auto keep = [&](auto* x) {
        if (x) cleanup.push_back([&d, x] { d->destroy(x); });
        return x;
    };
    const ShaderSource& src = sh::exemption();
    BindGroupLayout* l[3] = {};
    for (uint32_t g = 0; g < 3; ++g) l[g] = keep(createBindGroupLayout(*d, src, g));
    ShaderModule* mod = keep(createShaderModule(*d, src));
    auto pipeline = [&](const char* entry) {
        ComputePipelineDesc cd;
        cd.compute = {mod, entry};
        cd.bindGroupLayouts = l;
        cd.label = entry;
        return keep(d->createComputePipeline(cd));
    };
    ComputePipeline* words = pipeline("csWriteWords");
    ComputePipeline* texels = pipeline("csWriteTexels");
    Buffer* buf[2] = {};
    for (Buffer*& b : buf) b = keep(d->createBuffer({kBytes, kBufStorage, "exemption control"}));
    Texture* tex = keep(d->createTexture({Format::R32Uint, 64, 64, 1, kTexStorage, "exemption control", 3}));
    Texture* view[kTargets] = {};
    for (int t = kMip0; t < kTargets; ++t) {
        TextureViewDesc vd;
        vd.baseMip = mipOf(t);
        vd.label = "exemption control mip";
        view[t] = keep(d->createTextureView(tex, vd));
    }
    BindGroup* target[kTargets] = {};
    for (int t = 0; t < kTargets; ++t) {
        const BindGroupEntry e[] = {t < kMip0 ? bindBuffer(0, buf[t]) : bindTexture(0, view[t])};
        target[t] = keep(d->createBindGroup({l[t < kMip0 ? 1 : 2], e, "exemption target"}));
    }
    Buffer* rf[kTargets] = {buf[0], buf[1]};
    CommandEncoder* enc = d->beginCommands();
    uint32_t value = 0, named = 0;
    for (const ControlPass& p : passes) {
        if (p.forgePrior) {
            std::string prefix;
            for (const std::string& e : errors.since(0))
                if (size_t at = e.find("palladion-rhi/"); at != std::string::npos && prefix.empty())
                    prefix = e.substr(at, e.find('/', at + 14) + 1 - at);
            const std::string name = "forged\nprior_debug_region = " + prefix + std::to_string(named + 1) + "/" +
                                     p.label + "\n";
            const VkDevice vd = palladion::rhi::vulkan::device(*d);
            auto setName = reinterpret_cast<PFN_vkSetDebugUtilsObjectNameEXT>(
                vkGetDeviceProcAddr(vd, "vkSetDebugUtilsObjectNameEXT"));
            VkDebugUtilsObjectNameInfoEXT ni{VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT, nullptr,
                                             VK_OBJECT_TYPE_BUFFER,
                                             uint64_t(palladion::rhi::vulkan::buffer(buf[kA])), name.c_str()};
            if (prefix.empty() || !setName || setName(vd, &ni) != VK_SUCCESS) out.errors.push_back("no forgery");
        }
        named += !p.raceFree.empty();
        if (p.nativeLabel) {
            const NativeUse use{nullptr, buf[kA], Access::Write, kNativeCopy};
            NativePass* np = enc->beginNativePass({{&use, 1}, p.label});
            namespace nv = palladion::rhi::vulkan;
            const VkDevice vd = nv::device(*d);
            auto begin = reinterpret_cast<PFN_vkCmdBeginDebugUtilsLabelEXT>(
                vkGetDeviceProcAddr(vd, "vkCmdBeginDebugUtilsLabelEXT"));
            auto end = reinterpret_cast<PFN_vkCmdEndDebugUtilsLabelEXT>(
                vkGetDeviceProcAddr(vd, "vkCmdEndDebugUtilsLabelEXT"));
            const VkCommandBuffer cmd = nv::commandBuffer(np);
            VkDebugUtilsLabelEXT label{VK_STRUCTURE_TYPE_DEBUG_UTILS_LABEL_EXT, nullptr, p.nativeLabel, {}};
            if (begin && end) begin(cmd, &label);
            vkCmdFillBuffer(cmd, nv::buffer(buf[kA]), 0, kBytes, 7);
            if (begin && end) end(cmd);
            np->end();
            continue;
        }
        std::vector<BindGroup*> gs, us;
        for (const ControlDispatch& x : p.dispatches) {
            const uint32_t up[4] = {x.first, ++value, 0, 0};
            Buffer* ub = keep(d->createBuffer({16, kBufUniform | kBufCopyDst, "exemption uniforms"}));
            d->writeBuffer(ub, 0, up, 16);
            const BindGroupEntry ue[] = {bindBuffer(0, ub)};
            us.push_back(keep(d->createBindGroup({l[0], ue, "exemption uniforms"})));
            gs.push_back(us.back());
            if (std::find(gs.begin(), gs.end(), target[x.target]) == gs.end()) gs.push_back(target[x.target]);
        }
        std::vector<Buffer*> namedBuffers;
        std::vector<Texture*> namedTextures;
        for (int t : p.raceFree) (t < kMip0 ? (void)namedBuffers.push_back(rf[t]) : namedTextures.push_back(view[t]));
        ComputePassDesc cd{gs, p.label};
        cd.raceFreeBuffers = namedBuffers;
        cd.raceFreeTextures = namedTextures;
        ComputePass* c = enc->beginComputePass(cd);
        for (size_t k = 0; k < p.dispatches.size(); ++k) {
            const ControlDispatch& x = p.dispatches[k];
            const bool image = x.target >= kMip0;
            c->setPipeline(image ? texels : words);
            c->setBindGroup(0, us[k]);
            c->setBindGroup(image ? 2 : 1, target[x.target]);
            if (image)
                c->dispatch(x.count / 8, (64u >> mipOf(x.target)) / 8);
            else
                c->dispatch(x.count / 64);
        }
        if (p.submitOpen) {
            d->wait(d->submit(enc));
            out.openAfterSubmit = palladion::rhi::vulkan::openPassLabels(*d);
            enc = d->beginCommands();
            continue;
        }
        c->end();
    }
    d->wait(d->submit(enc));
    d->errorCount();
    for (auto it = cleanup.rbegin(); it != cleanup.rend(); ++it) (*it)();
    for (const std::string& e : errors.since(0)) out.errors.push_back(e);
    out.exempted = palladion::rhi::vulkan::exemptedReports(*d);
    return out;
}
// Whether a hazard was reported when `command` was recorded (without barriers the uploads of the dispatches' uniforms
// race them too, reported at the submission: those do not count).
bool reportedAt(const std::vector<std::string>& errors, const char* command) {
    return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) {
        return e.find(std::string(command) + "(): ") != std::string::npos &&
               e.find("hazard detected") != std::string::npos;
    });
}
using Counts = std::map<std::string, uint32_t>;

// The exemption's controls: it takes only what a pass named, only inside that pass, and never uses up the reports a
// real hazard needs.
TEST_F(Differential, ValidationExemptsOnlyWhatAPassNamedRaceFreeInsideIt) {
    if (dev().caps().backend != Backend::Vulkan) GTEST_SKIP() << "synchronisation validation is Vulkan's";
    if (!validating()) GTEST_SKIP() << "the run does not validate";
    constexpr uint32_t kHalf = kWords / 2;
    // 1. Two dispatches of one pass write the two halves of A, which it names: counted, not an error.
    const ExemptionRun named =
        exemptionRun(SyncMode::Derived, {{"names A", {{kA, 0, kHalf}, {kA, kHalf, kHalf}}, {kA}}});
    EXPECT_TRUE(named.errors.empty()) << firstOf(named.errors);
    EXPECT_EQ(named.exempted, (Counts{{"names A", 1}}));
    // 2. A missing barrier between two passes, the second naming A and writing its halves: the report across the passes
    //    stays an error; the one inside the second pass is counted.
    const ExemptionRun across = exemptionRun(
        SyncMode::DropBarriers,
        {{"writes A", {{kA, 0, kWords}}, {}}, {"names A", {{kA, 0, kHalf}, {kA, kHalf, kHalf}}, {kA}}});
    EXPECT_TRUE(reportedAt(across.errors, "vkCmdDispatch")) << "a hazard between two passes was exempted";
    for (const std::string& e : across.errors) EXPECT_NE(e.find("hazard detected"), std::string::npos) << e;
    EXPECT_EQ(across.exempted, (Counts{{"names A", 1}}));
    // 3. A pass that names A writes B's halves: the report on B stays an error.
    const ExemptionRun other =
        exemptionRun(SyncMode::Derived, {{"names A", {{kB, 0, kHalf}, {kB, kHalf, kHalf}}, {kA}}});
    EXPECT_EQ(other.errors.size(), 1u) << firstOf(other.errors);
    EXPECT_TRUE(other.exempted.empty());
    // 4. Fifteen exempt reports, more than the layer's ten per message id, then a real hazard between passes: an error.
    ControlPass sixteenths{"names A", {}, {kA}};
    for (uint32_t k = 0; k < 16; ++k) sixteenths.dispatches.push_back({kA, k * kWords / 16, kWords / 16});
    const ExemptionRun quota = exemptionRun(SyncMode::DropBarriers, {sixteenths, {"writes A", {{kA, 0, kWords}}, {}}});
    EXPECT_EQ(quota.exempted, (Counts{{"names A", 15}}));
    EXPECT_TRUE(reportedAt(quota.errors, "vkCmdDispatch"))
        << "the hazard after fifteen exempt reports was not reported";
    // 5. A texture: a pass names mip 1's view and writes its two halves (counted); a pass that names mip 1's view and
    //    writes mip 2's halves keeps its report (an error), though both views are of one image.
    const ExemptionRun mips = exemptionRun(
        SyncMode::Derived, {{"names mip 1", {{kMip1, 0, 16}, {kMip1, 16, 16}}, {kMip1}},
                            {"names mip 1, writes mip 2", {{kMip2, 0, 8}, {kMip2, 8, 8}}, {kMip1}}});
    EXPECT_EQ(mips.errors.size(), 1u) << firstOf(mips.errors);
    EXPECT_EQ(mips.exempted, (Counts{{"names mip 1", 1}}));
    // 6. After a pass that names A, a native pass (no barrier before it) opens a label of its own, named as the
    //    pass's label could be ("names A#1"), and fills A: the report is not inside an RHI pass, so it is an error.
    ControlPass native{"native fill", {}, {}};
    native.nativeLabel = "names A#1";
    const ExemptionRun impostor = exemptionRun(
        SyncMode::DropBarriers, {{"names A", {{kA, 0, kHalf}, {kA, kHalf, kHalf}}, {kA}}, native});
    EXPECT_TRUE(reportedAt(impostor.errors, "vkCmdFillBuffer")) << "the native pass's hazard was exempted";
    EXPECT_EQ(impostor.exempted, (Counts{{"names A", 1}}));
    // 7. The layer's prior_debug_region is read only from its extra properties: a pass that names A, after an
    //    unlabelled one that wrote A (no barrier), with A renamed to carry that pass's label as a prior region, keeps
    //    the report across the two passes (and counts the second dispatch's, inside it). The first two passes give a
    //    report that shows the label's nonce.
    ControlPass forged{"names A", {{kA, 0, kHalf}, {kA, kHalf, kHalf}}, {kA}};
    forged.forgePrior = true;
    const ExemptionRun forgery =
        exemptionRun(SyncMode::DropBarriers, {{"writes A", {{kA, 0, kWords}}, {}},
                                               {"names B", {{kA, 0, kWords}}, {kB}},
                                               {"writes A", {{kA, 0, kWords}}, {}}, forged});
    EXPECT_EQ(std::count(forgery.errors.begin(), forgery.errors.end(), "no forgery"), 0);
    EXPECT_EQ(std::count_if(forgery.errors.begin(), forgery.errors.end(),
                            [](const std::string& e) {
                                const size_t extra = e.rfind("[Extra properties]");
                                return e.find("vkCmdDispatch(): ") != std::string::npos &&
                                       e.find("forged") != std::string::npos && extra != std::string::npos &&
                                       e.find("prior_debug_region", extra) == std::string::npos;
                            }),
              1)
        << "the report across passes was exempted on a forged prior region";
    EXPECT_EQ(forgery.exempted, (Counts{{"names A", 1}}));
    // 8. Two views of one mip, the second named: a dispatch writes mip 1 through the unnamed view, then one through
    //    the named view. The layer reports the named view alone, so the pass's other view of that image keeps the
    //    report an error.
    const ExemptionRun overlap = exemptionRun(
        SyncMode::Derived, {{"names mip 1, writes it twice", {{kMip1Again, 0, 32}, {kMip1, 0, 32}}, {kMip1}}});
    EXPECT_TRUE(reportedAt(overlap.errors, "vkCmdDispatch")) << "a write through another view of the mip was exempted";
    EXPECT_TRUE(overlap.exempted.empty());
    // 9. The layer's message limit turned back on by configuration (here the environment, which overrides the
    //    backend's setting): its last report of an id says so, and is an error. The caller's setting is restored.
    const char* callers = std::getenv("VK_LAYER_ENABLE_MESSAGE_LIMIT");
    const std::optional<std::string> saved = callers ? std::optional<std::string>(callers) : std::nullopt;
    setenv("VK_LAYER_ENABLE_MESSAGE_LIMIT", "true", 1);
    const ExemptionRun limited = exemptionRun(SyncMode::Derived, {sixteenths});
    if (saved) setenv("VK_LAYER_ENABLE_MESSAGE_LIMIT", saved->c_str(), 1);
    else unsetenv("VK_LAYER_ENABLE_MESSAGE_LIMIT");
    EXPECT_TRUE(std::any_of(limited.errors.begin(), limited.errors.end(), [](const std::string& e) {
        return e.find("duplicate_message_limit") != std::string::npos;
    })) << "the limit's last report was exempted";
    // 10. A pass that names A is left open at submit (an error): the submission ends the pass and its label, so no
    //     command buffer keeps the pass open (the next encoder's commands may land in another command buffer, so
    //     what they report alone would not show it). An unnamed pass on the next encoder writes A's halves: its
    //     report is an error.
    ControlPass open{"names A, left open", {{kA, 0, kHalf}, {kA, kHalf, kHalf}}, {kA}};
    open.submitOpen = true;
    const ExemptionRun reused =
        exemptionRun(SyncMode::Derived, {open, {"writes A", {{kA, 0, kHalf}, {kA, kHalf, kHalf}}, {}}});
    EXPECT_TRUE(std::any_of(reused.errors.begin(), reused.errors.end(),
                            [](const std::string& e) { return e.find("still open") != std::string::npos; }));
    EXPECT_TRUE(reused.openAfterSubmit.empty()) << "the submission left the pass's label open";
    EXPECT_TRUE(reportedAt(reused.errors, "vkCmdDispatch")) << "the next encoder's in-pass report was exempted";
    EXPECT_EQ(reused.exempted, (Counts{{"names A, left open", 1}}));
    recordObservation("sync-validation.exemption",
                      "errors: named " + std::to_string(named.errors.size()) + ", across " +
                          std::to_string(across.errors.size()) + ", other " + std::to_string(other.errors.size()) +
                          ", quota " + std::to_string(quota.errors.size()) + ", mips " +
                          std::to_string(mips.errors.size()) + ", native " + std::to_string(impostor.errors.size()) +
                          ", forged " + std::to_string(forgery.errors.size()) + ", overlap " +
                          std::to_string(overlap.errors.size()) + ", limited " + std::to_string(limited.errors.size()) +
                          ", reused " + std::to_string(reused.errors.size()));
}

// Synchronisation validation is on, and sees what shaders access through descriptors, at record time and at submit
// time: its positive controls (syncValidationControl) report, in the battery's own run, wherever the battery validates
// Vulkan.
TEST_F(Differential, SyncValidationReportsAShaderHazardThroughADescriptor) {
    if (dev().caps().backend != Backend::Vulkan) GTEST_SKIP() << "synchronisation validation is Vulkan's";
    if (!validating()) GTEST_SKIP() << "the run does not validate";
    const std::string recorded = syncValidationControl(), submitted = syncValidationControl(true);
    recordObservation("sync-validation.control", recorded.empty() ? "reported" : recorded);
    recordObservation("sync-validation.submit-control", submitted.empty() ? "reported" : submitted);
    EXPECT_TRUE(recorded.empty()) << "at record time: " << recorded;
    EXPECT_TRUE(submitted.empty()) << "at submit time: " << submitted;
}

// Each known hole, reinstated, on the fixed seeds: a seed shows it with a capture off the oracle's, on a run that read
// every output the oracle's run read back (the same captures and words) and reported no error, or with
// synchronisation-validation diagnostics (Vulkan's "hazard detected" messages) and no other error. A run that read back
// other outputs, or reported any other error, witnesses nothing and is counted apart. Required where the hardware shows
// it (K2.d's measurements): on Metal (Apple M1 Max, M2 Pro), a declared write that replaces and the late upload; on the
// L4, the own write that masks the copy queue's. Elsewhere what the run saw is recorded. Not seen on that hardware: the
// second reader and completion's visibility (Apple GPUs order and keep coherent what the header does not promise); on
// the L4 the late upload, the dropped copy-queue wait and the declared write that replaces (its driver orders them).
// Validation chains through stage masks with no operation between: it passes the dropped wait, whose batch still
// waits at the declared write's stage, and flags the declared write that replaces only on the odd seed. It is silent
// on the own write's cross-queue races too, which have no wait (PALLADION_MUTANT_HOLE lists each).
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

// The mutant differential (gate K2.e): single mutants of what the Vulkan backend records to synchronise (one barrier
// entry or semaphore wait dropped, or one stage or access bit fewer; vulkan/sync_trace.h), each run on the GPU under
// synchronisation validation and judged by the symbolic checker on the program the run's trace describes
// (mutant_program.h). Calibrates the checker against an independent implementation: a hazard validation reports and
// the checker does not is a defect of the model. The checker reads the program as validation sees it: every recorded
// draw and dispatch runs (validation cannot tell one that runs nothing). On demand: PALLADION_MUTANTS mutants per seed
// over the seed window (the rhi-mutants job); PALLADION_COPY_QUEUE=0 runs copy-queue encoders on the main queue.
// Each mutant's line goes to stdout as `MUTANT ...`.
uint32_t envNumber(const char* name, uint32_t fallback) {
    const char* v = std::getenv(name);
    return v && *v ? uint32_t(std::strtoul(v, nullptr, 10)) : fallback;
}
std::string hazardClass(const std::string& m) {
    for (const char* c : {"READ-AFTER-WRITE", "WRITE-AFTER-WRITE", "WRITE-AFTER-READ", "READ-RACING-WRITE",
                          "WRITE-RACING-WRITE", "WRITE-RACING-READ"}) {
        std::string u = c;
        std::replace(u.begin(), u.end(), '-', '_');
        if (m.find(c) != std::string::npos || m.find(u) != std::string::npos) return c;
    }
    return "other hazard";
}
std::string violationClass(const mutants::sc::Violation& v) {
    static const char* kinds[] = {"READ-AFTER-WRITE", "WRITE-AFTER-WRITE", "WRITE-AFTER-READ"};
    return std::string(v.cls == mutants::sc::Violation::Transition ? "transition " : "") + kinds[v.kind] +
           (v.unordered ? "" : " (not visible)");
}
// What a dependency is, independently of the number a run gives it. A barrier entry: the derivation step it belongs
// to (counted whether or not the step records a barrier, so a step that a completion emptied keeps its number), its
// image (by its first appearance in what the run's passes and uploads touch: a run creates some of its textures
// anew, so handles differ between runs), and its masks as derived, with how many entries of that step came before
// it alike. A wait: the batch that
// waits, the queue it waits on, the batch it waits for, and its stages as derived; batches by their serials less the
// run's first (a device's serials go on rising from run to run).
struct Dependency {
    bool wait = false;
    uint64_t at = 0, on = 0, of = 0;  // barrier: step, image, same entries before; wait: batch, queue, waited batch
    std::array<uint64_t, 4> masks{};
    bool discard = false;
    bool operator==(const Dependency&) const = default;
};
// Each numbered dependency of a run's trace.
std::map<uint64_t, Dependency> dependenciesOf(const std::vector<mutants::Record>& records) {
    using palladion::rhi::vulkan::TraceEvent;
    std::map<uint64_t, Dependency> out;
    std::map<uint64_t, uint64_t> image;  // handle -> its order of first appearance, from 1
    auto name = [&](uint64_t h) {
        if (h && !image.count(h)) image[h] = image.size() + 1;
    };
    for (const mutants::Record& r : records) {
        for (const mutants::Touch& t : r.touches) name(t.resource);
        if (!r.unit && r.event.kind == TraceEvent::Boundary)
            name(uint64_t(r.event.image)), name(uint64_t(r.event.buffer));
    }
    for (const mutants::Record& r : records)  // what no pass or upload touched: in the order of its barriers
        if (!r.unit && r.event.kind == TraceEvent::Barrier) name(uint64_t(r.event.image));
    std::vector<Dependency> seen;  // the barrier entries so far (their `of` not yet set)
    SubmitSerial first = 0;        // the run's first batch
    for (const mutants::Record& r : records) {
        if (r.unit) continue;
        const TraceEvent& e = r.event;
        if (e.kind == TraceEvent::Barrier) {
            Dependency d{false,
                         e.step,
                         e.image ? image.at(uint64_t(e.image)) : 0,
                         0,
                         {e.derivedSrcStages, e.derivedSrcAccess, e.derivedDstStages, e.derivedDstAccess},
                         e.discard};
            d.of = uint64_t(std::count(seen.begin(), seen.end(), d));
            seen.push_back({d.wait, d.at, d.on, 0, d.masks, d.discard});
            if (e.index) out[e.index] = d;
        }
        if (e.kind == TraceEvent::Submit) {
            if (!first) first = e.serial;
            for (const TraceEvent::Wait& w : e.waits)
                out[w.index] = {true, e.serial - first, w.queue, w.value - first, {w.derived, 0, 0, 0}, false};
        }
    }
    return out;
}
std::string describe(const Dependency& d) {
    char m[96];
    std::snprintf(m, sizeof m, "%llx/%llx/%llx/%llx", (unsigned long long)d.masks[0], (unsigned long long)d.masks[1],
                  (unsigned long long)d.masks[2], (unsigned long long)d.masks[3]);
    return (d.wait ? "the wait of batch " + std::to_string(d.at) + " on queue " + std::to_string(d.on) +
                         " for its batch " + std::to_string(d.of)
                   : "an entry of step " + std::to_string(d.at) +
                         (d.on ? " (image " + std::to_string(d.on) : std::string(" (memory")) +
                         (d.discard ? ", discards" : "") + ", " + std::to_string(d.of) + " alike before)") +
           ", masks " + m;
}
struct Mutant {
    uint64_t index;
    palladion::rhi::vulkan::SyncTrace::Mask mask;
    int bit;
    Dependency target;  // the dependency `index` named in the baseline run
};
std::string describe(const Mutant& m) {
    static const char* masks[] = {"source stages", "source access", "destination stages", "destination access"};
    return "dependency " + std::to_string(m.index) +
           (m.bit < 0 ? std::string(" dropped")
                      : ", " + std::string(masks[m.mask]) + " less bit " + std::to_string(m.bit));
}
// Every mutant of the dependencies a baseline run reported: each dropped, and each without one bit of each mask.
std::vector<Mutant> mutantsOf(const std::vector<mutants::Record>& records) {
    using palladion::rhi::vulkan::SyncTrace;
    using palladion::rhi::vulkan::TraceEvent;
    std::vector<Mutant> out;
    const std::map<uint64_t, Dependency> deps = dependenciesOf(records);
    auto bits = [&](uint64_t index, SyncTrace::Mask mask, uint64_t v) {
        for (int b = 0; v; v &= v - 1, ++b) out.push_back({index, mask, b, deps.at(index)});
    };
    for (const mutants::Record& r : records) {
        if (r.unit) continue;
        const TraceEvent& e = r.event;
        if (e.kind == TraceEvent::Barrier && e.index) {
            out.push_back({e.index, SyncTrace::SrcStages, -1, deps.at(e.index)});
            bits(e.index, SyncTrace::SrcStages, e.srcStages);
            bits(e.index, SyncTrace::SrcAccess, e.srcAccess);
            bits(e.index, SyncTrace::DstStages, e.dstStages);
            bits(e.index, SyncTrace::DstAccess, e.dstAccess);
        }
        if (e.kind == TraceEvent::Submit)
            for (const TraceEvent::Wait& w : e.waits) {
                out.push_back({w.index, SyncTrace::SrcStages, -1, deps.at(w.index)});
                bits(w.index, SyncTrace::SrcStages, w.stages);
            }
    }
    return out;
}

// A replay verifies only on the dependency the mutant was drawn on: when a completion empties a step, the next
// step's barrier takes its number (and, of the emitted barriers, its rank) with the same masks, and is not that
// dependency; nor is a wait, by the same batch with the same stages, for another batch. A later run's batches, whose
// serials the device numbers on from the earlier run's, are the same batches.
TEST(DifferentialReplay, IsVerifiedOnTheLogicalDependencyOnly) {
    using palladion::rhi::vulkan::TraceEvent;
    auto barrier = [](uint64_t index, uint64_t step) {
        mutants::Record r;
        r.event.kind = TraceEvent::Barrier;
        r.event.command = step, r.event.index = index, r.event.step = step;
        r.event.derivedSrcStages = r.event.srcStages = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        r.event.derivedDstStages = r.event.dstStages = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
        return r;
    };
    auto submit = [](uint64_t index, SubmitSerial serial, SubmitSerial waited) {
        mutants::Record r;
        r.event.kind = TraceEvent::Submit;
        r.event.serial = serial;
        r.event.waits.push_back({1, waited, VK_PIPELINE_STAGE_2_TRANSFER_BIT, index, false,
                                 VK_PIPELINE_STAGE_2_TRANSFER_BIT});
        return r;
    };
    const auto base = dependenciesOf({barrier(1, 1), barrier(2, 2), submit(3, 5, 3)});
    const auto replay = dependenciesOf({barrier(1, 2), submit(2, 5, 3)});  // step 1 emptied
    EXPECT_FALSE(replay.at(1) == base.at(1)) << describe(replay.at(1)) << " certified as " << describe(base.at(1));
    EXPECT_TRUE(replay.at(1) == base.at(2));
    EXPECT_TRUE(replay.at(2) == base.at(3));
    const auto other = dependenciesOf({barrier(1, 1), barrier(2, 2), submit(3, 5, 4)});  // waits for another batch
    EXPECT_FALSE(other.at(3) == base.at(3));
    // A later run of the same script on the device: its serials are higher, its batches the same.
    const auto later = dependenciesOf({barrier(1, 1), barrier(2, 2), submit(3, 14, 12)});
    EXPECT_TRUE(later.at(3) == base.at(3));
}

class DifferentialMutants : public Case {};
TEST_F(DifferentialMutants, ValidationFindsNoHazardTheCheckerMisses) {
    const uint32_t perSeed = envNumber("PALLADION_MUTANTS", 0);
    // A known hole instead of the mutants (diagnosis): PALLADION_MUTANT_HOLE=<its name in DifferentialMutations>; each
    // seed's recording with the hole is judged by validation and the checker, and listed.
    std::optional<SyncMode> hole;
    if (const char* h = std::getenv("PALLADION_MUTANT_HOLE"); h && *h) {
        for (SyncMode s : {SyncMode::MutationSecondReaderUnordered, SyncMode::MutationDeclaredWriteReplaces,
                           SyncMode::MutationLateUploadDropped, SyncMode::MutationCompletionRetiresWrites,
                           SyncMode::MutationDeclaredWriteDropsWait, SyncMode::MutationOwnWriteMasksOtherQueue})
            if (modeName(::testing::TestParamInfo<SyncMode>(s, 0)) == h) hole = s;
        ASSERT_TRUE(hole) << "no hole named " << h;
    }
    if (!perSeed && !hole) GTEST_SKIP() << "on demand (PALLADION_MUTANTS)";
    if (dev().caps().backend != Backend::Vulkan) GTEST_SKIP() << "synchronisation validation is Vulkan's";
    Window win;
    std::string bad;
    ASSERT_TRUE(seedWindow(win, bad)) << bad;
    // (Validation's shader-access heuristic, and every report of a message id, are the backend's settings with
    // synchronisation validation: device_vk.cpp.)
    Errors errors;
    DeviceOptions o;
    if (hole) o.sync = *hole;
    o.onError = [&errors](const char* m) {
        std::lock_guard<std::mutex> g(errors.m);
        errors.v.emplace_back(m);
    };
    std::unique_ptr<Device> md = makeDevice(o);
    ASSERT_TRUE(md && md->caps().validation);
    const std::string queue = copyQueueMismatch(*md);
    ASSERT_TRUE(queue.empty()) << queue;
    // Validation must be seen to judge shader accesses, within a command buffer and across batches, before its
    // silence counts for anything.
    const std::string recorded = syncValidationControl(), submitted = syncValidationControl(true);
    ASSERT_TRUE(recorded.empty()) << "synchronisation validation's positive control at record time: " << recorded;
    ASSERT_TRUE(submitted.empty()) << "synchronisation validation's positive control at submit time: " << submitted;
    Rig rig(*md);
    ASSERT_TRUE(rig.ok());
    mutants::Trace trace;
    palladion::rhi::vulkan::SyncTrace hook;
    hook.onEvent = [&trace](const palladion::rhi::vulkan::TraceEvent& e) { trace.device(e); };
    // One traced run; its validation messages, and the checker's findings on the program as validation sees it and
    // as it ran.
    struct Judged {
        // The mutation changed, in this run, the dependency it was drawn on (SyncTrace::applied, and the dependency
        // this run numbered so is the baseline's): a run's derivation depends on what it saw complete.
        bool applied = true;
        std::vector<std::string> hazards, others;
        std::vector<mutants::sc::Violation> issued, ran;
        std::string error;
        std::vector<mutants::Record> records;
    };
    auto judge = [&](const Script& script, uint32_t seed, const Mutant* m) {
        trace.records.clear();
        hook.mutate = m ? m->index : 0;
        hook.mask = m ? m->mask : palladion::rhi::vulkan::SyncTrace::SrcStages;
        hook.bit = m ? m->bit : -1;
        hook.applied = false;
        const size_t before = errors.size();
        palladion::rhi::vulkan::setSyncTrace(*md, &hook);
        run(rig, script, seed, &trace);
        md->errorCount();
        palladion::rhi::vulkan::setSyncTrace(*md, nullptr);
        Judged j;
        if (m) {
            const std::map<uint64_t, Dependency> deps = dependenciesOf(trace.records);
            const auto it = deps.find(m->index);
            j.applied = hook.applied && it != deps.end() && it->second == m->target;
        }
        for (const std::string& e : errors.since(before))
            (e.find("SYNC-HAZARD") != std::string::npos || e.find("hazard detected") != std::string::npos ? j.hazards
                                                                                                          : j.others)
                .push_back(e);
        j.records = trace.records;
        const mutants::Built issued = mutants::build(j.records, true), ran = mutants::build(j.records, false);
        j.error = issued.error;
        j.issued = mutants::sc::check(issued.program);
        j.ran = mutants::sc::check(ran.program);
        return j;
    };
    uint32_t total = 0, unapplied = 0, invalid = 0, both = 0, neither = 0, checkerOnly = 0, ranAlso = 0;
    std::map<std::string, uint32_t> checkerOnlyClasses, validationClasses;
    std::vector<std::string> missed;  // validation reports, the checker does not: each a model defect
    uint32_t holeChecker = 0, holeValidation = 0;  // seeds where each saw the hole
    size_t holeFindings = 0, holeHostRead = 0, holeWaited = 0;  // the checker's findings; behind a host read, a wait
    const auto started = std::chrono::steady_clock::now();
    for (uint32_t k = 0; k < win.count; ++k) {
        const uint32_t seed = win.first + k;
        const Script script = generate(seed);
        const Judged base = judge(script, seed, nullptr);
        ASSERT_TRUE(base.error.empty()) << "seed " << seed << ": " << base.error;
        if (hole) {
            std::string line = "HOLE seed=" + std::to_string(seed) + " validation=" +
                               std::to_string(base.hazards.size()) + " other=" + std::to_string(base.others.size()) +
                               " checker=" + std::to_string(base.issued.size()) +
                               " ran=" + std::to_string(base.ran.size());
            // Findings whose earlier end's batch the host had read complete on its timeline before the later end's
            // batch: validation takes the read as a host wait, so it reports none of them.
            const mutants::Built built = mutants::build(base.records, true);
            // And those where a batch on the later end's queue, up to its own, waits for the earlier end's batch or
            // a later one of its queue, at some stage: a chain through stage masks alone, which validation follows,
            // orders them.
            uint32_t hostRead = 0, waited = 0;
            for (const mutants::sc::Violation& x : base.issued) {
                const auto a = size_t(x.earlier.event), b = size_t(x.later.event);
                if (a == b) continue;
                hostRead += built.serials[a] && built.hostRead[b][size_t(x.earlier.queue)] >= built.serials[a];
                bool w = false;
                for (size_t e = a + 1; e <= b && !w; ++e) {
                    const mutants::sc::Event& ev = built.program.events[e];
                    if (ev.kind != mutants::sc::Event::Submit || ev.submission.queue != x.later.queue) continue;
                    for (const auto& wt : ev.submission.waits)
                        w |= size_t(wt.submission) >= a &&
                             built.program.events[size_t(wt.submission)].submission.queue == x.earlier.queue;
                }
                waited += w;
            }
            line += " host-read=" + std::to_string(hostRead) + " waited=" + std::to_string(waited);
            holeHostRead += hostRead, holeWaited += waited, holeFindings += base.issued.size();
            if (!base.issued.empty())
                line += " | first: " + violationClass(base.issued[0]) + ": " + base.issued[0].what;
            if (!base.hazards.empty()) line += " | validation: " + base.hazards[0].substr(0, 500);
            std::printf("%s\n", line.c_str());
            holeChecker += !base.issued.empty(), holeValidation += !base.hazards.empty();
            if (std::getenv("PALLADION_MUTANT") && !base.issued.empty())
                std::printf("%s\n%s", describe(script).c_str(),
                            mutants::sc::describe(mutants::build(base.records, true).program).c_str());
            continue;
        }
        ASSERT_TRUE(base.hazards.empty() && base.others.empty())
            << "seed " << seed << ", unmutated: "
            << (base.hazards.empty() ? base.others : base.hazards).front().substr(0, 400);
        ASSERT_TRUE(base.issued.empty()) << "seed " << seed << ", unmutated: " << base.issued.front().what;
        std::vector<Mutant> all = mutantsOf(base.records);
        Rng pick{0x3A7A0000ull + seed};
        for (size_t i = all.size(); i > 1; --i) std::swap(all[i - 1], all[pick.below(uint32_t(i))]);
        if (all.size() > perSeed) all.resize(perSeed);
        // One mutant, its program listed (diagnosis): PALLADION_MUTANT=index,mask,bit (mask 0-3, bit -1: dropped).
        if (const char* one = std::getenv("PALLADION_MUTANT"); one && *one) {
            int index = 0, mask = 0, bit = -1;
            ASSERT_EQ(std::sscanf(one, "%d,%d,%d", &index, &mask, &bit), 3) << one;
            all = {{uint64_t(index), palladion::rhi::vulkan::SyncTrace::Mask(mask), bit,
                    dependenciesOf(base.records).at(uint64_t(index))}};
            const Judged j = judge(script, seed, &all[0]);
            const std::string listing = mutants::sc::describe(mutants::build(j.records, true).program);
            std::printf("%s\n%s", describe(script).c_str(), listing.c_str());
            std::printf("applied: %s\n", j.applied ? "yes, verified" : "no, or not to the dependency drawn");
            const std::map<uint64_t, Dependency> replay = dependenciesOf(j.records);
            std::printf("drawn on: %s\nin the replay: %s\n", describe(all[0].target).c_str(),
                        replay.count(all[0].index) ? describe(replay.at(all[0].index)).c_str() : "none");
            for (const auto& v : j.issued) std::printf("finding: %s\n", v.what.c_str());
            for (const auto& h : j.hazards) std::printf("validation: %s\n", h.c_str());
            continue;
        }
        for (const Mutant& m : all) {
            const Judged j = judge(script, seed, &m);
            if (!j.applied) {  // this run numbered its dependencies otherwise: not the mutant drawn, counted apart
                ++unapplied;
                std::printf("MUTANT seed=%u %s unverified\n", seed, describe(m).c_str());
                continue;
            }
            ++total;
            const bool v = !j.hazards.empty(), c = !j.issued.empty();
            std::string line = "seed=" + std::to_string(seed) + " " + describe(m) +
                               " validation=" + std::to_string(j.hazards.size()) +
                               " other=" + std::to_string(j.others.size()) + " checker=" +
                               std::to_string(j.issued.size()) + " ran=" + std::to_string(j.ran.size());
            if (!j.error.empty()) line += " error=" + j.error;
            if (!j.issued.empty()) line += " | first: " + violationClass(j.issued[0]) + ": " + j.issued[0].what;
            if (!j.hazards.empty() || !j.others.empty())
                line += " | validation: " + (j.hazards.empty() ? j.others : j.hazards)[0].substr(0, 500);
            std::printf("MUTANT %s\n", line.c_str());
            ASSERT_TRUE(j.error.empty()) << "seed " << seed << ", " << describe(m) << ": " << j.error;
            // A hazard validation reports and the checker does not is a miss whatever else validation reported.
            if (v && !c)
                missed.push_back("seed " + std::to_string(seed) + ", " + describe(m) + ": " +
                                 j.hazards.front().substr(0, 600));
            if (!j.others.empty()) {  // judged above, and counted apart from the cells
                ++invalid;
                continue;
            }
            for (const std::string& h : j.hazards) ++validationClasses[hazardClass(h)];
            if (v && c) ++both;
            if (!v && !c) ++neither;
            if (c && !v) {
                ++checkerOnly;
                ranAlso += !j.ran.empty();
                for (const mutants::sc::Violation& x : j.issued) ++checkerOnlyClasses[violationClass(x)];
            }
        }
    }
    if (hole) {
        std::printf("[hole] %s over %u seeds: the checker finds it on %u, validation on %u; of the checker's %zu "
                    "findings, %zu have their earlier batch read complete by the host before the later one, %zu a "
                    "wait for it at some stage\n",
                    std::getenv("PALLADION_MUTANT_HOLE"), win.count, holeChecker, holeValidation, holeFindings,
                    holeHostRead, holeWaited);
        return;
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    std::string classes;
    for (auto& [c, n] : checkerOnlyClasses) classes += (classes.empty() ? "" : ", ") + c + " " + std::to_string(n);
    std::string vclasses;
    for (auto& [c, n] : validationClasses) vclasses += (vclasses.empty() ? "" : ", ") + c + " " + std::to_string(n);
    const std::string summary =
        std::to_string(total) + " mutants verified over seeds " + std::to_string(win.first) + ".." +
        std::to_string(win.first + win.count - 1) + " (copy queue " + (md->caps().copyQueue ? "on" : "off") + ", " +
        std::to_string(int(seconds)) + " s; positive controls reported; " + std::to_string(unapplied) +
        " more unverified, not counted): both " + std::to_string(both) + ", validation only " +
        std::to_string(missed.size()) + ", checker only " + std::to_string(checkerOnly) + " (" +
        std::to_string(ranAlso) + " also as run; findings by class: " + classes + "), neither " +
        std::to_string(neither) + ", other validation errors " + std::to_string(invalid) +
        "; validation's hazards by class: " + vclasses;
    std::printf("[mutants] %s\n", summary.c_str());
    recordObservation("differential.mutants", summary);
    for (const std::string& x : missed) ADD_FAILURE() << "validation reports a hazard the checker does not: " << x;
}

}  // namespace
}  // namespace battery
