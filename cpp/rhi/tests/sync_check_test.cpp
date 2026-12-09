// The symbolic checker (sync_model.h) over random recordings: two buffers, a colour texture and a depth texture, both
// queues, every kind of operation the derivation sees (declared reads and writes at each stage, with and without work
// run, stores a shader skips, uploads before and inside an encoder, copy-queue encoders, empty native passes, depth
// attachments and Metal tile stages, submissions, completions the host observes).
//
// Each pass is generated twice over, independently:
// - what the backend declares to the derivation, as the backends build it (the Use values of src/common.h, the input
//   the derivation is judged on; a copy's and a clear's through the same helpers the backends call), and
// - what the GPU does: the trace, in the model's own stages and access types, from the interface's contract (rhi.h)
//   and the commands each backend records for it (a copy reads its source and writes its destination in Vulkan's COPY
//   stage, a clear is vkCmdFillBuffer in the CLEAR stage, on Metal both are blit work; a shader access happens in the
//   stage of the shader that makes it, an attachment's load and store in its attachment stage).
// The recording is then derived by src/common.* the way the backends drive it (device_vk.cpp, device_mtl.mm: batch ids,
// serials, orderings, upload batches, the wait each submission makes), laid out as the commands each backend records,
// and judged by the model. The harness is the one place that knows both the derivation's types and the model's.
//
// Every SyncMutation reinstates one known hole; the sweep must find the hazard that hole makes, on its backend.
#include "../src/common.h"
#include "sync_model.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace palladion::rhi::detail {
namespace {

namespace sc = symcheck;

struct CTex : TextureBase {
    SyncState sync;
};
struct CBuf : Buffer {
    SyncState sync;
};
struct CGroup : GroupBase {};
SyncState& stateOf(const Use& u) {
    return u.texture ? static_cast<CTex*>(u.texture)->sync : static_cast<CBuf*>(u.buffer)->sync;
}

// The backends' stage and access mappings of what the derivation emits (device_vk.cpp vkStages and vkAccess,
// device_mtl.mm mtlStages), into the model's bits: how a backend encodes a dependency.
uint32_t vkStagesOf(uint32_t s) {
    if (s & kUseAllCommands) return sc::vk::AllCommands;
    uint32_t v = 0;
    if (s & kUseVertexInput) v |= sc::vk::VertexInput;
    if (s & kUseVertexShader) v |= sc::vk::VertexShader;
    if (s & kUseFragmentShader) v |= sc::vk::FragmentShader;
    if (s & kUseComputeShader) v |= sc::vk::ComputeShader;
    if (s & kUseColorAttachment) v |= sc::vk::ColorAttachmentOutput;
    if (s & kUseDepthAttachment) v |= sc::vk::EarlyFragmentTests | sc::vk::LateFragmentTests;
    if (s & kUseCopy) v |= sc::vk::Copy;
    if (s & kUseClear) v |= sc::vk::Clear;
    return v;
}
uint32_t vkAccessOf(uint32_t a) {
    if (a == kAccAllMemory) return sc::vk::MemoryRead | sc::vk::MemoryWrite;
    uint32_t v = 0;
    if (a & kAccVertexAttribute) v |= sc::vk::VertexAttributeRead;
    if (a & kAccIndex) v |= sc::vk::IndexRead;
    if (a & kAccUniform) v |= sc::vk::UniformRead;
    if (a & kAccShaderRead) v |= sc::vk::ShaderSampledRead | sc::vk::ShaderStorageRead;
    if (a & kAccShaderWrite) v |= sc::vk::ShaderStorageWrite;
    if (a & kAccColorRead) v |= sc::vk::ColorAttachmentRead;
    if (a & kAccColorWrite) v |= sc::vk::ColorAttachmentWrite;
    if (a & kAccDepthRead) v |= sc::vk::DepthStencilRead;
    if (a & kAccDepthWrite) v |= sc::vk::DepthStencilWrite;
    if (a & kAccTransferRead) v |= sc::vk::TransferRead;
    if (a & kAccTransferWrite) v |= sc::vk::TransferWrite;
    return v;
}
uint32_t mtlStagesOf(uint32_t s) {
    uint32_t m = 0;
    if (s & (kUseVertexInput | kUseVertexShader)) m |= sc::mtl::Vertex;
    if (s & (kUseFragmentShader | kUseColorAttachment | kUseDepthAttachment)) m |= sc::mtl::Fragment;
    if (s & kUseComputeShader) m |= sc::mtl::Dispatch;
    if (s & (kUseCopy | kUseClear)) m |= sc::mtl::Blit;
    if (s & kUseTile) m |= sc::mtl::Tile;
    return m;
}
constexpr uint32_t kVkWrites = sc::vk::ShaderStorageWrite | sc::vk::ColorAttachmentWrite | sc::vk::DepthStencilWrite |
                               sc::vk::TransferWrite;

sc::Command syncCommand(const sc::Barrier& b) {
    sc::Command c;
    c.kind = sc::Command::Sync, c.barrier = b;
    return c;
}
sc::Command accessCommand(const sc::Op& op) {
    sc::Command c;
    c.kind = sc::Command::Access, c.op = op;
    return c;
}
sc::Command beginEncoder() {
    sc::Command c;
    c.kind = sc::Command::BeginEncoder;
    return c;
}
sc::Barrier barrier(sc::Barrier::Kind kind, uint32_t srcStages, uint32_t srcAccess, uint32_t dstStages,
                    uint32_t dstAccess, bool flush = false) {
    sc::Barrier b;
    b.kind = kind, b.srcStages = srcStages, b.srcAccess = srcAccess, b.dstStages = dstStages, b.dstAccess = dstAccess;
    b.flush = flush;
    return b;
}

// ---- The trace: what the GPU does, in the model's terms ----------------------------------------------------------

// The work of a pass, by kind: what ran (a draw that rasterises nothing runs vertex work only; an attachment's load and
// store run whether or not anything is drawn; a pass may run nothing).
enum Work : uint32_t {
    kVertexFetch = 1u << 0,
    kVertexShading = 1u << 1,
    kFragmentShading = 1u << 2,
    kDepthTests = 1u << 3,
    kColorOutput = 1u << 4,
    kComputeShading = 1u << 5,
    kTransfer = 1u << 6,
    kTileShading = 1u << 7,
};
// Where a pass may touch a resource: the work it belongs to, its stage on each API, the access types it may perform
// there (reads and writes), of which an execution performs a nonempty part. A shader's access, or a native pass's, may
// also not happen at all (a store a shader skips); fixed-function work (fetch, tests, attachments, copies, clears)
// touches what it names whenever it runs.
struct Place {
    uint32_t work;
    uint32_t vkStage, vkReads, vkWrites;
    uint32_t mtlStage;
};
Place place(uint32_t work, uint32_t vkStage, uint32_t vkReads, uint32_t vkWrites, uint32_t mtlStage) {
    return {work, vkStage, vkReads, vkWrites, mtlStage};
}
// A shader's access in one stage (rhi.h: a binding is touched by the stages that use it).
Place shaderPlace(uint32_t work, bool storage, bool uniform, bool writes) {
    const uint32_t vkStage = work == kVertexShading     ? sc::vk::VertexShader
                             : work == kFragmentShading ? sc::vk::FragmentShader
                                                        : sc::vk::ComputeShader;
    const uint32_t mtl = work == kVertexShading     ? sc::mtl::Vertex
                         : work == kFragmentShading ? sc::mtl::Fragment
                         : work == kTileShading     ? sc::mtl::Tile
                                                    : sc::mtl::Dispatch;
    const uint32_t reads = uniform   ? sc::vk::UniformRead
                           : storage ? sc::vk::ShaderStorageRead
                                     : sc::vk::ShaderSampledRead;
    return place(work, vkStage, reads, writes ? sc::vk::ShaderStorageWrite : 0u, mtl);
}

struct Config {
    sc::Api api = sc::Api::Vulkan;
    bool copyQueue = false;  // Vulkan: copy-queue encoders run on a queue of their own
    SyncMutation mutation = SyncMutation::None;
};

// One random recording, derived and laid out.
class Recording {
public:
    Recording(const Config& c, uint32_t seed) : cfg(c), vk(c.api == sc::Api::Vulkan), rng(seed) {
        program.api = c.api;
        texStorage = coin(0.5);
        table.hasTable = true;
        table.resources.push_back({nullptr, &buf[1], BindingType::StorageBufferReadOnly, kStageCompute, true, 0, 0});
    }
    sc::Program run();
    std::set<int> uploadPasses;  // the pass ids of the uploads' copies

    // A recording written by hand (the mutations' witnesses). Each pass touches every place it ran with every access
    // type it may perform there, and returns its pass id.
    void begin(bool copyOnly);
    int computeWrite(int b);
    int computeRead(int b);
    int idleFragmentWrite(int b);  // a render pass that declares a fragment-stage write of b and draws nothing
    int idleNativeFragmentWrite(int b);  // the same, from an empty native pass
    int copyBuffer(int from, int to);
    // The colour texture (sampled, no storage usage): an empty native pass declaring it a colour attachment, or
    // sampled by the fragment stage; a compute pass sampling it.
    int idleNativeColorAttachment();
    int idleNativeFragmentSample();
    int idleNativeComputeSample();
    int idleComputeSample();  // a compute pass that dispatches nothing
    int computeSample();
    int depthWrite();  // a render pass that tests and writes the depth attachment
    // A compute pass that samples the colour texture through a resource table whose first declaration is past: the
    // use is declared only with `declared` (rhi.h: no later use through a table is tracked).
    int tableSample(bool declared);
    // A compute pass reading buffer 1 through a resource table, driven as MtlEnc::beginComputePass and
    // VkEnc::beginComputePass drive it. Vulkan: the table's uses are declared until the table is synced for the
    // compute stage, which its first declaration makes it. Metal, by `settling`:
    enum class Settling {
        // The derivation: confirmTables (a submission succeeded once the host saw it complete and it did not
        // fail), the uses declared unless covered in this command buffer, releaseTables' producer barrier after the
        // pass's own barrier.
        Confirmed,
        // The same barrier, with the stage synced for good at its first declaration (the derivation before it).
        AtDeclaration,
        // No barrier, synced at the first declaration: the derivation before that, in a recording where every later
        // reader of the table follows a completion the host saw (it settled the table by that completion).
        NoBarrier,
    };
    int tableRead(bool ran, Settling settling = Settling::Confirmed);
    bool tableDeclared = false;  // the last tableRead declared the table's uses
    // Metal: the compute stage's pending settling submissions (GroupBase::tablePending), the storage they hold, and
    // whether it is synced.
    size_t tablePending() const { return table.tablePending[2].size(); }
    size_t tablePendingStorage() const { return table.tablePending[2].capacity(); }
    // A timestamp ends the open encoder's command buffer, and the encoder goes on in a new one (Metal).
    void split() { open->cmd = ++cmdIds; }
    // The open encoder is discarded, never submitted (with its device).
    void abandon() {
        if (open->settle) open->settle->abandoned = true;
        open.reset();
    }
    bool tableSynced() const { return table.tableSynced & kStageCompute; }
    int idleNativeCopySource();  // an empty native pass declaring the colour texture a copy source
    int clearOther();            // a render pass that clears the other colour texture and draws nothing
    int copyColor(int b);        // the colour texture copied into buffer b
    // The colour texture written as a render pass's attachment, and sampled by a draw's fragment shader (`ran`: the
    // draw produced fragments).
    int colorWrite(bool ran);
    int fragmentSample(bool ran);
    int upload(int r);  // r: a buffer, or 2 for the colour texture
    // `failed`: the submission fails before any of its encoder's commands run (none is in the program), and the host
    // learns it as a failure, never a success.
    void submit(bool failed = false);
    int observe(int through);  // the event it adds
    const sc::Program& recorded() const { return program; }

private:
    static constexpr int kColor = 2, kDepth = 3, kOther = 4;  // resources: buffers 0 and 1, then the textures
    const Config cfg;
    const bool vk;
    // splitmix64, mapped to choices by integer arithmetic: the same recording for a seed on every standard library
    // (the standard's distributions are not specified bit for bit).
    uint64_t rng;
    uint64_t next() {
        uint64_t z = (rng += 0x9E3779B97F4A7C15ull);
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return z ^ (z >> 31);
    }
    sc::Program program;
    CBuf buf[2];
    CTex color, depth;
    CTex other;  // a second colour texture, for the recordings by hand
    CGroup table;  // a resource table over buffer 1
    std::optional<sc::Barrier> afterBarrier;  // encoded after the next pass's own barrier
    bool texStorage = false;  // the colour texture has storage usage: shaders read and write it in one state
    bool exact = false;       // a recording by hand: no random trace

    struct Batch {
        int queue, event;
    };
    std::map<uint64_t, Batch> batches;  // submitted batches
    struct Enc {
        uint64_t id = 0;
        int queue = 0;
        bool copyOnly = false;
        std::vector<sc::Command> cmds;
        std::vector<QueueWait> waits;
        bool usedTexture = false;
        uint64_t cmd = 0;                     // Metal: the command buffer being recorded (a device-wide id)
        std::shared_ptr<TableSettle> settle;  // Metal: the submission's settling of tables
    };
    std::optional<Enc> open;
    struct PendingUpload {
        int resource;
        Dependency intra;
        int pass;
    };
    std::vector<PendingUpload> uploads;
    uint64_t uploadBatch = 0;
    UploadSync uploadSync;
    std::vector<Transition> uploadTransitions;
    uint64_t batchIds = 0, scopes = 0, cmdIds = 0;
    SubmitSerial lastSerial = 0, completed = 0;
    std::set<SubmitSerial> failedSerials;

public:
    // Metal: submissions whose outcome has not arrived though the host saw them complete (their feedback is late, so a
    // later one's outcome can arrive first).
    std::set<SubmitSerial> lateOutcomes;
    SubmitSerial lastSubmitted() const { return lastSerial; }

private:
    std::vector<SubmitSerial> serialOf;  // per event (0: an observation)
    int passes = 0;

    // One resource's part in a pass: its declaration and where the pass may touch it.
    struct Part {
        Use use;
        int resource;
        std::vector<Place> places;
        bool declared = true;  // false: touched without a declaration (a table's element after its first, rhi.h)
    };

    bool coin(double p) { return double(next() >> 11) * 0x1.0p-53 < p; }
    int pick(int n) { return int((next() >> 32) * uint64_t(n) >> 32); }
    // Vulkan: one ordering for the device (device_vk.cpp VkDev::ordering). Metal: per encoder (MtlDev::ordering).
    Ordering ordering(uint64_t scope) const {
        if (vk) return {0, lastSerial + 2, completed, cfg.mutation};
        return {scope, lastSerial + 1, completed, cfg.mutation};
    }
    SameLayout same() const { return vk ? sameVulkanLayout : noLayouts; }
    TextureState colorShaderState() const { return texStorage ? TextureState::Storage : TextureState::Sampled; }

    void barriers(std::vector<sc::Command>& cmds, const Derived& d, std::span<const Transition> transitions);
    void pass(std::vector<Part> parts, uint32_t ran, bool opaque = false);
    void computePass();
    void renderPass();
    void nativePass();
    void copy();
    void upload();
    std::vector<sc::Command> uploadCommands();
    int addSubmission(int queue, std::vector<sc::Command> cmds, std::span<const QueueWait> waits, int mainUpTo);
    void observe();
};

// Vulkan: one vkCmdPipelineBarrier2 whose memory barriers are dependencies of their own, and an image barrier per
// transition (VkDev::record, VkDev::imageBarrier). Metal: one consumer barrier, the union of the dependencies
// (MtlDev::plan).
void Recording::barriers(std::vector<sc::Command>& cmds, const Derived& d, std::span<const Transition> transitions) {
    if (vk) {
        const size_t first = cmds.size();  // the command's entries: one place in submission order
        auto entry = [&](sc::Barrier b) {
            b.sameCommand = cmds.size() > first;
            cmds.push_back(syncCommand(b));
        };
        for (const Dependency& m : d.memory)
            entry(barrier(sc::Barrier::Pipeline, vkStagesOf(m.srcStages), vkAccessOf(m.srcAccess),
                          vkStagesOf(m.dstStages), vkAccessOf(m.dstAccess)));
        for (const Transition& t : transitions) {
            sc::Barrier b = barrier(sc::Barrier::Pipeline, vkStagesOf(t.dep.srcStages), vkAccessOf(t.dep.srcAccess),
                                    vkStagesOf(t.dep.dstStages), vkAccessOf(t.dep.dstAccess));
            b.image = t.texture == &color ? kColor : t.texture == &other ? kOther : kDepth;
            b.discard = t.fromUndefined;
            entry(b);
        }
        return;
    }
    sc::Barrier b = barrier(sc::Barrier::Consumer, 0, 0, 0, 0);
    for (const Dependency& m : d.memory) {
        b.srcStages |= mtlStagesOf(m.srcStages);
        b.dstStages |= mtlStagesOf(m.dstStages);
        b.flush = b.flush || m.srcAccess;
    }
    if (b.srcStages) cmds.push_back(syncCommand(b));
}

// A pass or copy of the open encoder (VkEnc::barrier, MtlEnc::plan): its barrier, then what ran, resource by resource,
// then, for each stage that ran and touched no resource, its work alone (no access, but it links chains).
void Recording::pass(std::vector<Part> parts, uint32_t ran, bool opaque) {
    std::vector<Use> uses;
    for (const Part& p : parts)
        if (p.declared) uses.push_back(p.use);
    EXPECT_EQ(mergeUses(uses), nullptr);
    Derived d;
    derive(d, uses, open->queue, open->id, true, same(), stateOf, ordering(++scopes));
    for (const Part& p : parts) open->usedTexture = open->usedTexture || p.resource >= kColor;
    if (vk) {
        for (const QueueWait& w : d.waits) {
            auto it = std::find_if(open->waits.begin(), open->waits.end(),
                                   [&](const QueueWait& x) { return x.batch == w.batch; });
            if (it == open->waits.end())
                open->waits.push_back(w);
            else
                it->dstStages |= w.dstStages;
        }
    } else {
        open->cmds.push_back(beginEncoder());  // each pass and copy opens a Metal encoder of its own
    }
    barriers(open->cmds, d, d.transitions);
    if (afterBarrier) open->cmds.push_back(syncCommand(*afterBarrier)), afterBarrier.reset();
    const int id = ++passes;
    constexpr uint32_t kShading = kVertexShading | kFragmentShading | kComputeShading | kTileShading;
    uint32_t touched = 0, ranStages = 0;  // stages, on this API
    for (const Part& p : parts)
        for (const Place& pl : p.places) {
            if (!(ran & pl.work)) continue;  // the work did not run
            const uint32_t stage = vk ? pl.vkStage : pl.mtlStage;
            ranStages |= stage;
            if (!exact && (opaque || (pl.work & kShading)) && coin(0.15)) continue;  // it ran, and did not touch it
            uint32_t access = exact ? pl.vkReads | pl.vkWrites : 0u;
            while (!access) {
                if (pl.vkReads && coin(0.7)) access |= pl.vkReads;
                if (pl.vkWrites && coin(0.7)) access |= pl.vkWrites;
            }
            const bool write = (access & kVkWrites) != 0;
            touched |= stage;
            open->cmds.push_back(accessCommand(vk ? sc::Op{p.resource, pl.vkStage, access, write, id}
                                                  : sc::Op{p.resource, pl.mtlStage, 0, write, id}));
        }
    // A draw's or dispatch's shaders run whether or not they touch a declared resource.
    if (ran & kVertexShading) ranStages |= vk ? uint32_t(sc::vk::VertexShader) : uint32_t(sc::mtl::Vertex);
    if (ran & kFragmentShading) ranStages |= vk ? uint32_t(sc::vk::FragmentShader) : uint32_t(sc::mtl::Fragment);
    if (ran & kComputeShading) ranStages |= vk ? uint32_t(sc::vk::ComputeShader) : uint32_t(sc::mtl::Dispatch);
    for (uint32_t s = ranStages & ~touched; s; s &= s - 1)
        open->cmds.push_back(accessCommand(sc::Op{-1, s & ~(s - 1), 0, false, id}));
}

Use declared(Buffer* b, uint32_t stages, uint32_t access, bool write) {
    Use u;
    u.buffer = b;
    u.stages = stages, u.access = access, u.write = write;
    return u;
}
Use declared(Texture* t, uint32_t stages, uint32_t access, bool write, TextureState state, bool discard = false) {
    Use u;
    u.texture = t;
    u.stages = stages, u.access = access, u.write = write, u.state = state, u.discard = discard;
    return u;
}

// A compute pass: bind groups read and write buffers and textures in the compute stage (appendGroupUses' shape).
void Recording::computePass() {
    std::vector<Part> parts;
    for (int i = 0; i < 2; ++i) {
        if (!coin(0.5)) continue;
        const int k = pick(3);
        parts.push_back({declared(&buf[i], kUseComputeShader,
                                  k == 0 ? kAccShaderRead | kAccShaderWrite : k == 1 ? kAccUniform : kAccShaderRead,
                                  k == 0),
                         i, {shaderPlace(kComputeShading, true, k == 1, k == 0)}});
    }
    if (coin(0.5)) {
        const bool write = texStorage && coin(0.4);
        parts.push_back({declared(&color, kUseComputeShader, kAccShaderRead | (write ? kAccShaderWrite : 0u), write,
                                  colorShaderState()),
                         kColor, {shaderPlace(kComputeShading, texStorage, false, write)}});
    } else if (coin(0.3)) {
        parts.push_back({declared(&depth, kUseComputeShader, kAccShaderRead, false, TextureState::Sampled), kDepth,
                         {shaderPlace(kComputeShading, false, false, false)}});
    }
    if (parts.empty()) return;
    pass(parts, coin(0.75) ? kComputeShading : 0u);
}

void Recording::renderPass() {
    static constexpr uint32_t kShader[] = {kUseVertexShader, kUseFragmentShader, kUseVertexShader | kUseFragmentShader};
    auto shaderPlaces = [](uint32_t stages, bool storage, bool uniform, bool writes) {
        std::vector<Place> ps;
        if (stages & kUseVertexShader) ps.push_back(shaderPlace(kVertexShading, storage, uniform, writes));
        if (stages & kUseFragmentShader) ps.push_back(shaderPlace(kFragmentShading, storage, uniform, writes));
        return ps;
    };
    std::vector<Part> parts;
    for (int i = 0; i < 2; ++i) {
        if (!coin(0.5)) continue;
        switch (pick(4)) {
            case 0: {
                const bool index = coin(0.5);
                parts.push_back({declared(&buf[i], kUseVertexInput, index ? kAccIndex : kAccVertexAttribute, false), i,
                                 {place(kVertexFetch, sc::vk::VertexInput,
                                        index ? sc::vk::IndexRead : sc::vk::VertexAttributeRead, 0, sc::mtl::Vertex)}});
                break;
            }
            case 1: {
                const uint32_t s = kShader[pick(3)];
                parts.push_back({declared(&buf[i], s, kAccUniform, false), i, shaderPlaces(s, false, true, false)});
                break;
            }
            case 2: {
                const uint32_t s = kShader[pick(3)];
                parts.push_back({declared(&buf[i], s, kAccShaderRead, false), i, shaderPlaces(s, true, false, false)});
                break;
            }
            default: {
                const uint32_t s = kShader[pick(3)];
                parts.push_back({declared(&buf[i], s, kAccShaderRead | kAccShaderWrite, true), i,
                                 shaderPlaces(s, true, false, true)});
                break;
            }
        }
    }
    if (coin(0.6)) {
        switch (pick(texStorage ? 3 : 2)) {
            case 0:  // the colour attachment: loaded (or cleared) and stored at colour output
                parts.push_back({declared(&color, kUseColorAttachment, kAccColorRead | kAccColorWrite, true,
                                          TextureState::ColorAttachment, coin(0.3)),
                                 kColor,
                                 {place(kColorOutput, sc::vk::ColorAttachmentOutput, sc::vk::ColorAttachmentRead,
                                        sc::vk::ColorAttachmentWrite, sc::mtl::Fragment)}});
                break;
            case 1: {
                const uint32_t s = kShader[pick(3)];
                parts.push_back({declared(&color, s, kAccShaderRead, false, colorShaderState()), kColor,
                                 shaderPlaces(s, texStorage, false, false)});
                break;
            }
            default:
                parts.push_back({declared(&color, kUseFragmentShader, kAccShaderRead | kAccShaderWrite, true,
                                          TextureState::Storage),
                                 kColor, shaderPlaces(kUseFragmentShader, true, false, true)});
                break;
        }
    }
    if (coin(0.4)) {
        // The depth attachment, tested (and written) in the early and late fragment tests, or sampled.
        const std::vector<Place> tests = {
            place(kDepthTests, sc::vk::EarlyFragmentTests, sc::vk::DepthStencilRead, sc::vk::DepthStencilWrite,
                  sc::mtl::Fragment),
            place(kDepthTests, sc::vk::LateFragmentTests, sc::vk::DepthStencilRead, sc::vk::DepthStencilWrite,
                  sc::mtl::Fragment)};
        switch (pick(3)) {
            case 0:
                parts.push_back({declared(&depth, kUseDepthAttachment, kAccDepthRead | kAccDepthWrite, true,
                                          TextureState::DepthAttachment, coin(0.3)),
                                 kDepth, tests});
                break;
            case 1: {
                std::vector<Place> readOnly = tests;
                for (Place& p : readOnly) p.vkWrites = 0;
                parts.push_back(
                    {declared(&depth, kUseDepthAttachment, kAccDepthRead, false, TextureState::DepthReadOnly), kDepth,
                     readOnly});
                break;
            }
            default:
                parts.push_back({declared(&depth, kUseFragmentShader, kAccShaderRead, false, TextureState::Sampled),
                                 kDepth, shaderPlaces(kUseFragmentShader, false, false, false)});
                break;
        }
    }
    if (parts.empty()) return;
    // What drew: vertices or none, fragments only from vertices; attachments loaded and stored or not.
    uint32_t ran = 0;
    if (coin(0.8)) ran |= kVertexFetch | kVertexShading | (coin(0.75) ? kFragmentShading : 0u);
    if (coin(0.8)) ran |= kColorOutput;
    if (coin(0.8)) ran |= kDepthTests;
    pass(parts, ran);
}

// A native pass: declared uses (appendNativeUses' shape), any of whose work may run nothing; often none runs.
void Recording::nativePass() {
    std::vector<Part> parts;
    uint32_t works = 0;
    for (int i = 0; i < 2; ++i) {
        if (!coin(0.5)) continue;
        struct Kind {
            uint32_t native, use, work;
        };
        std::vector<Kind> kinds = {{kNativeVertexInput, kUseVertexInput, kVertexFetch},
                                   {kNativeVertex, kUseVertexShader, kVertexShading},
                                   {kNativeFragment, kUseFragmentShader, kFragmentShading},
                                   {kNativeCompute, kUseComputeShader, kComputeShading},
                                   {kNativeCopy, kUseCopy, kTransfer}};
        if (!vk) kinds.push_back({kNativeTile, kUseTile, kTileShading});
        const bool write = coin(0.5);
        Use u;
        u.buffer = &buf[i];
        u.write = write;
        std::vector<Place> places;
        while (!u.stages)
            for (const Kind& k : kinds)
                if (coin(0.3)) {
                    u.stages |= k.use;
                    works |= k.work;
                    if (k.work == kVertexFetch)
                        places.push_back(place(kVertexFetch, sc::vk::VertexInput,
                                               sc::vk::VertexAttributeRead | sc::vk::IndexRead, 0, sc::mtl::Vertex));
                    else if (k.work == kTransfer)
                        places.push_back(place(kTransfer, sc::vk::Copy, sc::vk::TransferRead,
                                               write ? uint32_t(sc::vk::TransferWrite) : 0u, sc::mtl::Blit));
                    else
                        places.push_back(shaderPlace(k.work, true, false, write));
                }
        if (u.stages & kUseVertexInput) u.access |= kAccVertexAttribute | kAccIndex;
        if (u.stages & (kUseVertexShader | kUseFragmentShader | kUseComputeShader | kUseTile))
            u.access |= kAccShaderRead | kAccUniform | (write ? kAccShaderWrite : 0u);
        if (u.stages & kUseCopy) u.access |= kAccTransferRead | (write ? kAccTransferWrite : 0u);
        parts.push_back({u, i, places});
    }
    if (coin(0.5)) {
        switch (pick(vk ? 3 : 4)) {
            case 0: {
                static constexpr uint32_t kShader[] = {kUseVertexShader, kUseFragmentShader, kUseComputeShader};
                const uint32_t s = kShader[pick(3)];
                const uint32_t w = s == kUseVertexShader ? kVertexShading : s == kUseFragmentShader ? kFragmentShading
                                                                                                    : kComputeShading;
                const bool write = texStorage && coin(0.5);
                parts.push_back({declared(&color, s, kAccShaderRead | (write ? kAccShaderWrite : 0u), write,
                                          write ? TextureState::Storage : colorShaderState()),
                                 kColor, {shaderPlace(w, texStorage, false, write)}});
                works |= w;
                break;
            }
            case 1: {
                const bool write = coin(0.7);
                parts.push_back({declared(&color, kUseColorAttachment, kAccColorRead | (write ? kAccColorWrite : 0u),
                                          write, TextureState::ColorAttachment),
                                 kColor,
                                 {place(kColorOutput, sc::vk::ColorAttachmentOutput, sc::vk::ColorAttachmentRead,
                                        write ? uint32_t(sc::vk::ColorAttachmentWrite) : 0u, sc::mtl::Fragment)}});
                works |= kColorOutput;
                break;
            }
            case 2: {
                const bool write = coin(0.5);
                parts.push_back({declared(&depth, kUseDepthAttachment, kAccDepthRead | (write ? kAccDepthWrite : 0u),
                                          write, write ? TextureState::DepthAttachment : TextureState::DepthReadOnly),
                                 kDepth,
                                 {place(kDepthTests, sc::vk::EarlyFragmentTests, sc::vk::DepthStencilRead,
                                        write ? uint32_t(sc::vk::DepthStencilWrite) : 0u, sc::mtl::Fragment)}});
                works |= kDepthTests;
                break;
            }
            default: {  // Metal: a tile function reads and writes the colour texture's imageblock
                parts.push_back({declared(&color, kUseTile, kAccShaderRead | kAccShaderWrite, true,
                                          TextureState::Storage),
                                 kColor, {shaderPlace(kTileShading, true, false, true)}});
                works |= kTileShading;
                break;
            }
        }
    }
    if (parts.empty()) return;
    uint32_t ran = 0;
    if (!coin(0.3))
        for (uint32_t w = works; w; w &= w - 1)
            if (coin(0.6)) ran |= w & ~(w - 1);
    pass(parts, ran, true);
}

// A copy or clear (rhi.h: a copy-queue encoder records copies only, of buffers and colour textures). The declaration
// is what the backends declare (the same helpers); the trace is the command's: a copy reads its source and writes its
// destination in Vulkan's COPY stage (vkCmdCopyBuffer, vkCmdCopyImageToBuffer), a clear writes in the CLEAR stage
// (vkCmdFillBuffer); on Metal both are blit work.
void Recording::copy() {
    const Place reads = place(kTransfer, sc::vk::Copy, sc::vk::TransferRead, 0, sc::mtl::Blit);
    const Place writes = place(kTransfer, sc::vk::Copy, 0, sc::vk::TransferWrite, sc::mtl::Blit);
    switch (pick(3)) {
        case 0: {
            const int s = pick(2);
            pass({{copySourceUse(&buf[s]), s, {reads}}, {copyDestinationUse(&buf[1 - s]), 1 - s, {writes}}},
                 kTransfer);
            break;
        }
        case 1: {
            const int b = pick(2);
            pass({{clearUse(&buf[b]), b, {place(kTransfer, sc::vk::Clear, 0, sc::vk::TransferWrite, sc::mtl::Blit)}}},
                 kTransfer);
            break;
        }
        default: {  // a copy-queue encoder copies colour textures only
            const bool fromDepth = !open->copyOnly && coin(0.3);
            const int b = pick(2);
            pass({{copySourceUse(fromDepth ? static_cast<Texture*>(&depth) : &color), fromDepth ? kDepth : kColor,
                   {reads}},
                  {copyDestinationUse(&buf[b]), b, {writes}}},
                 kTransfer);
            break;
        }
    }
}

// writeBuffer or writeTexture, staged (VkDev::addUpload, MtlDev::addUpload): it runs before the open encoder.
void Recording::upload() { upload(pick(open && open->usedTexture ? 2 : 3)); }  // writeTexture refuses a used texture
int Recording::upload(int r) {
    const Use u = r < 2 ? uploadUse(&buf[r]) : uploadUse(static_cast<Texture*>(&color));
    if (!uploadBatch) uploadBatch = ++batchIds;
    UploadSync one;
    deriveUpload(one, u, uploadBatch, open ? open->id : 0, same(), stateOf(u), ordering(0));
    for (const Dependency& m : one.leading.memory) uploadSync.leading.add(m);
    if (vk) {
        const std::vector<Transition>& t = one.leading.transitions;
        uploadTransitions.insert(uploadTransitions.end(), t.begin(), t.end());
        for (const QueueWait& w : one.leading.waits) {
            auto it = std::find_if(uploadSync.leading.waits.begin(), uploadSync.leading.waits.end(),
                                   [&](const QueueWait& x) { return x.batch == w.batch; });
            if (it == uploadSync.leading.waits.end())
                uploadSync.leading.waits.push_back(w);
            else
                it->dstStages |= w.dstStages;
        }
    }
    uploadSync.trailing.merge(one.trailing);
    uploads.push_back({r == 2 ? kColor : r, one.intra, ++passes});
    uploadPasses.insert(passes);
    return passes;
}

// The uploads' commands, ahead of the encoder (VkDev::recordUploads; MtlDev::submit's uploads encoder): each upload is
// a copy from staging, in Vulkan's COPY stage (vkCmdCopyBuffer, vkCmdCopyBufferToImage), blit work on Metal.
std::vector<sc::Command> Recording::uploadCommands() {
    std::vector<sc::Command> cmds;
    if (!vk) cmds.push_back(beginEncoder());
    barriers(cmds, uploadSync.leading, uploadTransitions);
    for (const PendingUpload& u : uploads) {
        if (const Dependency& d = u.intra; d.srcStages) {
            if (vk)
                cmds.push_back(syncCommand(barrier(sc::Barrier::Pipeline, vkStagesOf(d.srcStages),
                                                   vkAccessOf(d.srcAccess), vkStagesOf(d.dstStages),
                                                   vkAccessOf(d.dstAccess))));
            else  // within the uploads' encoder
                cmds.push_back(syncCommand(barrier(sc::Barrier::Encoder, mtlStagesOf(d.srcStages), 0,
                                                   mtlStagesOf(d.dstStages), 0, d.srcAccess != 0)));
        }
        cmds.push_back(accessCommand({u.resource, vk ? uint32_t(sc::vk::Copy) : uint32_t(sc::mtl::Blit),
                                      vk ? uint32_t(sc::vk::TransferWrite) : 0u, true, u.pass}));
    }
    if (const Dependency& t = uploadSync.trailing; t.srcStages) {
        cmds.push_back(syncCommand(vk ? barrier(sc::Barrier::Pipeline, vkStagesOf(t.srcStages),
                                                vkAccessOf(t.srcAccess), vkStagesOf(t.dstStages),
                                                vkAccessOf(t.dstAccess))
                                      : barrier(sc::Barrier::Producer, mtlStagesOf(t.srcStages), 0,
                                                mtlStagesOf(t.dstStages), 0, true)));
    }
    uploads.clear();
    uploadTransitions.clear();
    return cmds;
}

// One submission (VkDev::submitBatch): it waits for the latest batch of the other queue among those named, at the
// union of their stages, and for the main queue's upload submission `mainUpTo` (an event; -1: none).
int Recording::addSubmission(int queue, std::vector<sc::Command> cmds, std::span<const QueueWait> waits, int mainUpTo) {
    sc::Event ev;
    ev.submission.queue = queue;
    ev.submission.commands = std::move(cmds);
    if (vk) {
        int latest = -1;
        uint32_t stages = 0;
        for (const QueueWait& w : waits) {
            auto it = batches.find(w.batch);
            EXPECT_NE(it, batches.end()) << "a wait on a batch not yet submitted";
            if (it == batches.end() || it->second.queue == queue) continue;
            latest = std::max(latest, it->second.event);
            stages |= w.dstStages;
        }
        if (mainUpTo >= 0 && queue != 0) {
            latest = std::max(latest, mainUpTo);
            stages |= kUseCopy | kUseClear;
        }
        if (latest >= 0) ev.submission.waits.push_back({latest, vkStagesOf(stages)});
    }
    program.events.push_back(std::move(ev));
    serialOf.push_back(++lastSerial);
    return int(program.events.size()) - 1;
}

// VkDev::submit, MtlDev::submit: the uploads go first, in the encoder's submission or (a copy-queue encoder) in one
// of their own on the main queue that the encoder's waits for.
void Recording::submit(bool failed) {
    Enc e = std::move(*open);
    open.reset();
    if (failed) e.cmds.clear();
    const bool uploaded = !uploads.empty();
    std::vector<sc::Command> up = uploaded ? uploadCommands() : std::vector<sc::Command>{};
    int event;
    if (vk && e.queue == 1) {
        int uploadEvent = -1;
        if (uploaded) {
            uploadEvent = addSubmission(0, std::move(up), uploadSync.leading.waits, -1);
            batches[uploadBatch] = {0, uploadEvent};
        }
        event = addSubmission(1, std::move(e.cmds), e.waits, uploadEvent);
    } else {
        up.insert(up.end(), e.cmds.begin(), e.cmds.end());
        std::vector<QueueWait> waits = e.waits;
        waits.insert(waits.end(), uploadSync.leading.waits.begin(), uploadSync.leading.waits.end());
        event = addSubmission(0, std::move(up), waits, -1);
        if (uploaded) batches[uploadBatch] = {0, event};
    }
    batches[e.id] = {e.queue, event};
    if (e.settle) e.settle->serial = serialOf[event];
    if (failed) failedSerials.insert(serialOf[event]);
    uploadBatch = 0;
    uploadSync = {};
}

// The host sees every submission through one of them complete.
void Recording::observe() {
    std::vector<int> later;
    for (int e = 0; e < int(serialOf.size()); ++e)
        if (serialOf[e] > completed) later.push_back(e);
    if (!later.empty()) observe(later[pick(int(later.size()))]);
}
int Recording::observe(int through) {
    completed = serialOf[through];
    sc::Event ev;
    ev.kind = sc::Event::Observe;
    ev.observe.through = through;
    program.events.push_back(ev);
    serialOf.push_back(0);
    return int(program.events.size()) - 1;
}

void Recording::begin(bool copyOnly) {
    exact = true;
    texStorage = false;
    Enc e;
    e.id = ++batchIds;
    e.copyOnly = copyOnly;
    e.queue = copyOnly && vk && cfg.copyQueue ? 1 : 0;
    e.cmd = ++cmdIds;
    open = std::move(e);
}
int Recording::computeWrite(int b) {
    pass({{declared(&buf[b], kUseComputeShader, kAccShaderRead | kAccShaderWrite, true), b,
           {shaderPlace(kComputeShading, true, false, true)}}},
         kComputeShading);
    return passes;
}
int Recording::computeRead(int b) {
    pass({{declared(&buf[b], kUseComputeShader, kAccShaderRead, false), b,
           {shaderPlace(kComputeShading, true, false, false)}}},
         kComputeShading);
    return passes;
}
int Recording::idleFragmentWrite(int b) {
    pass({{declared(&buf[b], kUseFragmentShader, kAccShaderRead | kAccShaderWrite, true), b,
           {shaderPlace(kFragmentShading, true, false, true)}}},
         0);
    return passes;
}
int Recording::idleNativeFragmentWrite(int b) {
    Use u;
    u.buffer = &buf[b];
    u.write = true;
    u.stages = kUseFragmentShader;
    u.access = kAccShaderRead | kAccUniform | kAccShaderWrite;  // appendNativeUses' shape
    pass({{u, b, {shaderPlace(kFragmentShading, true, false, true)}}}, 0, true);
    return passes;
}
int Recording::idleNativeColorAttachment() {
    pass({{declared(&color, kUseColorAttachment, kAccColorRead | kAccColorWrite, true, TextureState::ColorAttachment),
           kColor,
           {place(kColorOutput, sc::vk::ColorAttachmentOutput, sc::vk::ColorAttachmentRead,
                  sc::vk::ColorAttachmentWrite, sc::mtl::Fragment)}}},
         0, true);
    return passes;
}
int Recording::idleNativeFragmentSample() {
    pass({{declared(&color, kUseFragmentShader, kAccShaderRead, false, TextureState::Sampled), kColor,
           {shaderPlace(kFragmentShading, false, false, false)}}},
         0, true);
    return passes;
}
int Recording::idleNativeComputeSample() {
    pass({{declared(&color, kUseComputeShader, kAccShaderRead, false, TextureState::Sampled), kColor,
           {shaderPlace(kComputeShading, false, false, false)}}},
         0, true);
    return passes;
}
int Recording::idleComputeSample() {
    pass({{declared(&color, kUseComputeShader, kAccShaderRead, false, TextureState::Sampled), kColor,
           {shaderPlace(kComputeShading, false, false, false)}}},
         0);
    return passes;
}
int Recording::computeSample() {
    pass({{declared(&color, kUseComputeShader, kAccShaderRead, false, TextureState::Sampled), kColor,
           {shaderPlace(kComputeShading, false, false, false)}}},
         kComputeShading);
    return passes;
}
int Recording::tableSample(bool declaredUse) {
    Part p{declared(&color, kUseComputeShader, kAccShaderRead, false, TextureState::Sampled), kColor,
           {shaderPlace(kComputeShading, false, false, false)}};
    p.declared = declaredUse;
    pass({p}, kComputeShading);
    return passes;
}
int Recording::tableRead(bool ran, Settling settling) {
    BindGroup* groups[] = {&table};
    if (!vk)
        confirmTables(groups, [&](SubmitSerial s) {
            return s > completed || lateOutcomes.count(s) ? SettleOutcome::Pending
                   : failedSerials.count(s)              ? SettleOutcome::Failed
                                                         : SettleOutcome::Succeeded;
        });
    std::vector<Use> uses;
    appendGroupUses(uses, table, kStageCompute, vk ? 0 : open->cmd);
    Part p{uses.empty() ? declared(&buf[1], kUseComputeShader, kAccShaderRead, false) : uses[0], 1,
           {shaderPlace(kComputeShading, true, false, false)}};
    p.declared = tableDeclared = !uses.empty();
    if (vk) {
        markTablesSynced(groups, kStageCompute);
    } else {
        const Dependency d = releaseTables(groups, kStageCompute, stateOf, open->cmd, open->settle);
        if (settling != Settling::Confirmed) markTablesSynced(groups, kStageCompute);
        if (settling != Settling::NoBarrier && d.srcStages)
            afterBarrier =
                barrier(sc::Barrier::Producer, mtlStagesOf(d.srcStages), 0, mtlStagesOf(d.dstStages), 0, true);
    }
    pass({p}, ran ? uint32_t(kComputeShading) : 0u);
    return passes;
}
int Recording::idleNativeCopySource() {
    pass({{copySourceUse(&color), kColor, {place(kTransfer, sc::vk::Copy, sc::vk::TransferRead, 0, sc::mtl::Blit)}}}, 0,
         true);
    return passes;
}
int Recording::clearOther() {
    pass({{declared(&other, kUseColorAttachment, kAccColorWrite, true, TextureState::ColorAttachment, true), kOther,
           {place(kColorOutput, sc::vk::ColorAttachmentOutput, 0, sc::vk::ColorAttachmentWrite, sc::mtl::Fragment)}}},
         kColorOutput);
    return passes;
}
int Recording::colorWrite(bool ran) {
    pass({{declared(&color, kUseColorAttachment, kAccColorRead | kAccColorWrite, true, TextureState::ColorAttachment),
           kColor,
           {place(kColorOutput, sc::vk::ColorAttachmentOutput, sc::vk::ColorAttachmentRead,
                  sc::vk::ColorAttachmentWrite, sc::mtl::Fragment)}}},
         ran ? uint32_t(kColorOutput) : 0u);
    return passes;
}
int Recording::fragmentSample(bool ran) {
    pass({{declared(&color, kUseFragmentShader, kAccShaderRead, false, TextureState::Sampled), kColor,
           {shaderPlace(kFragmentShading, false, false, false)}}},
         ran ? uint32_t(kFragmentShading) : 0u);
    return passes;
}
int Recording::copyColor(int b) {
    pass({{copySourceUse(&color), kColor, {place(kTransfer, sc::vk::Copy, sc::vk::TransferRead, 0, sc::mtl::Blit)}},
          {copyDestinationUse(&buf[b]), b, {place(kTransfer, sc::vk::Copy, 0, sc::vk::TransferWrite, sc::mtl::Blit)}}},
         kTransfer);
    return passes;
}
int Recording::depthWrite() {
    pass({{declared(&depth, kUseDepthAttachment, kAccDepthRead | kAccDepthWrite, true, TextureState::DepthAttachment),
           kDepth,
           {place(kDepthTests, sc::vk::EarlyFragmentTests, sc::vk::DepthStencilRead, sc::vk::DepthStencilWrite,
                  sc::mtl::Fragment)}}},
         kDepthTests);
    return passes;
}
int Recording::copyBuffer(int from, int to) {
    const Place reads = place(kTransfer, sc::vk::Copy, sc::vk::TransferRead, 0, sc::mtl::Blit);
    const Place writes = place(kTransfer, sc::vk::Copy, 0, sc::vk::TransferWrite, sc::mtl::Blit);
    pass({{copySourceUse(&buf[from]), from, {reads}}, {copyDestinationUse(&buf[to]), to, {writes}}}, kTransfer);
    return passes;
}

sc::Program Recording::run() {
    const int steps = 8 + pick(32);
    for (int i = 0; i < steps; ++i) {
        if (!open) {
            const int k = pick(8);
            if (k < 5) {
                Enc e;
                e.id = ++batchIds;
                e.copyOnly = coin(0.25);
                e.queue = e.copyOnly && vk && cfg.copyQueue ? 1 : 0;
                open = std::move(e);
            } else if (k < 7) {
                upload();
            } else {
                observe();
            }
            continue;
        }
        const int k = pick(20);
        if (k < 10) {
            if (open->copyOnly) {
                copy();
            } else {
                switch (pick(4)) {
                    case 0: computePass(); break;
                    case 1: renderPass(); break;
                    case 2: nativePass(); break;
                    default: copy(); break;
                }
            }
        } else if (k < 13) {
            upload();
        } else if (k < 17) {
            submit();
        } else {
            observe();
        }
    }
    if (!open && !uploads.empty()) {
        Enc e;
        e.id = ++batchIds;
        open = std::move(e);
    }
    if (open) submit();
    return program;
}

// ---- The model on recordings written by hand: its rules, one each, and the review's counterexamples ----------------

sc::Event submission(int queue, std::vector<sc::Command> cmds, std::vector<sc::Submission::Wait> waits = {}) {
    sc::Event e;
    e.submission.queue = queue;
    e.submission.commands = std::move(cmds);
    e.submission.waits = std::move(waits);
    return e;
}
sc::Event observation(int through) {
    sc::Event e;
    e.kind = sc::Event::Observe;
    e.observe.through = through;
    return e;
}
sc::Command vkWrite(int r, uint32_t stage, uint32_t access) { return accessCommand({r, stage, access, true, 0}); }
sc::Command vkRead(int r, uint32_t stage, uint32_t access) { return accessCommand({r, stage, access, false, 0}); }
sc::Command vkBarrier(uint32_t src, uint32_t srcAccess, uint32_t dst, uint32_t dstAccess) {
    return syncCommand(barrier(sc::Barrier::Pipeline, src, srcAccess, dst, dstAccess));
}
sc::Command vkImageBarrier(int image, uint32_t src, uint32_t srcAccess, uint32_t dst, uint32_t dstAccess,
                           bool discard = false) {
    sc::Barrier b = barrier(sc::Barrier::Pipeline, src, srcAccess, dst, dstAccess);
    b.image = image, b.discard = discard;
    return syncCommand(b);
}
int count(const sc::Program& p, sc::Violation::Class cls) {
    int n = 0;
    for (const sc::Violation& v : sc::check(p)) n += v.cls == cls;
    return n;
}
int hazards(const sc::Program& p) { return count(p, sc::Violation::Hazard); }
using namespace sc::vk;

TEST(SyncModel, ABarrierChainRunsOnlyThroughOperations) {
    // Compute writes; Compute -> Fragment; Fragment -> Vertex; the vertex shader reads.
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, ComputeShader, ShaderStorageWrite),
                                  vkBarrier(ComputeShader, ShaderStorageWrite, FragmentShader, ShaderStorageRead),
                                  vkBarrier(FragmentShader, 0, VertexShader, ShaderStorageRead),
                                  vkRead(0, VertexShader, ShaderStorageRead)})}};
    EXPECT_EQ(hazards(p), 1) << "no fragment shading ran between the barriers: no chain";
    p.events[0].submission.commands.insert(p.events[0].submission.commands.begin() + 2,
                                           vkRead(1, FragmentShader, ShaderStorageRead));
    EXPECT_EQ(hazards(p), 0) << "fragment shading of anything links the chain, and the write is made visible";
    p.events[0].submission.commands[2] = accessCommand({-1, FragmentShader, 0, false, 0});
    EXPECT_TRUE(sc::check(p).empty()) << "so does fragment shading that touches no resource";
}

TEST(SyncModel, ExecutionScopesTakeInLogicallyEarlierAndLaterStages) {
    // The review's item 4: a vertex-shader read, an execution-only FRAGMENT -> COMPUTE barrier, a compute write.
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkRead(0, VertexShader, ShaderStorageRead),
                                  vkBarrier(FragmentShader, 0, ComputeShader, 0),
                                  vkWrite(0, ComputeShader, ShaderStorageWrite)})}};
    EXPECT_EQ(hazards(p), 0) << "the vertex shader is logically earlier than the fragment shader";
    // Access scopes stay on the named stages: a write in the vertex shader is not made available by a FRAGMENT source.
    sc::Program q{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, VertexShader, ShaderStorageWrite),
                                  vkBarrier(FragmentShader, ShaderStorageWrite, ComputeShader, ShaderStorageRead),
                                  vkRead(0, ComputeShader, ShaderStorageRead)})}};
    const std::vector<sc::Violation> v = sc::check(q);
    ASSERT_EQ(v.size(), 1u);
    EXPECT_FALSE(v[0].unordered) << "ordered, not made visible";
}

TEST(SyncModel, VisibilityIsJudgedPerAccessType) {
    // The review's item 7: one barrier makes the write visible to storage reads, another to storage writes.
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, ComputeShader, ShaderStorageWrite),
                                  vkBarrier(ComputeShader, ShaderStorageWrite, ComputeShader, ShaderStorageRead),
                                  vkBarrier(ComputeShader, ShaderStorageWrite, ComputeShader, ShaderStorageWrite),
                                  vkWrite(0, ComputeShader, ShaderStorageRead | ShaderStorageWrite)})}};
    EXPECT_EQ(hazards(p), 0);
}

TEST(SyncModel, AnImageBarriersAccessScopesAreItsImage) {
    // The review's item 1: an image barrier of B does not make a write of A available or visible.
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, ComputeShader, ShaderStorageWrite),
                                  vkImageBarrier(1, ComputeShader, ShaderStorageWrite, FragmentShader,
                                                 ShaderStorageRead),
                                  vkRead(0, FragmentShader, ShaderStorageRead)})}};
    const std::vector<sc::Violation> v = sc::check(p);
    ASSERT_EQ(v.size(), 1u);
    EXPECT_EQ(v[0].cls, sc::Violation::Hazard);
    EXPECT_FALSE(v[0].unordered) << "its execution scopes still order the read";
}

TEST(SyncModel, ASemaphoreWaitCoversLaterSubmissionsOfItsQueue) {
    sc::Program p{sc::Api::Vulkan,
                  {submission(1, {vkWrite(0, Copy, TransferWrite)}), submission(0, {}, {{0, Copy}}),
                   submission(0, {vkRead(0, Copy, TransferRead)})}};
    EXPECT_EQ(hazards(p), 0);
    p.events[1].submission.waits[0].stages = ComputeShader;
    EXPECT_EQ(hazards(p), 1) << "a wait at other stages";
}

TEST(SyncModel, OnlyAWaitAtAllCommandsOrdersALayoutTransition) {
    // cmdbuffers' note on pWaitDstStageMask: a wait at COLOR_ATTACHMENT_OUTPUT, then, first, an image barrier from
    // COLOR_ATTACHMENT_OUTPUT that transitions the image the other queue wrote. By the letter the transition is in no
    // stage, so in no scope of a wait at that stage: the other queue's write is not ordered before it.
    sc::Program p{sc::Api::Vulkan,
                  {submission(1, {vkWrite(0, Copy, TransferWrite)}),
                   submission(0,
                              {vkImageBarrier(0, ColorAttachmentOutput, 0, ColorAttachmentOutput,
                                              ColorAttachmentRead | ColorAttachmentWrite),
                               vkWrite(0, ColorAttachmentOutput, ColorAttachmentRead | ColorAttachmentWrite)},
                              {{0, ColorAttachmentOutput}})}};
    std::vector<sc::Violation> v = sc::check(p);
    ASSERT_FALSE(v.empty());
    EXPECT_TRUE(v[0].cls == sc::Violation::Transition && v[0].unordered && v[0].earlier.queue == 1);
    // A wait at ALL_COMMANDS holds the transition ("all operations performed by all commands"), from UNDEFINED too.
    p.events[1].submission.waits[0].stages = AllCommands;
    EXPECT_TRUE(sc::check(p).empty());
    p.events[1].submission.commands[0].barrier.discard = true;
    EXPECT_TRUE(sc::check(p).empty()) << "from UNDEFINED";
    // A memory barrier from the wait's stages, nothing run between, then a compute read of what the other queue
    // wrote, is no chain. The model review's repro (round 2).
    sc::Program q{sc::Api::Vulkan,
                  {submission(1, {vkWrite(0, Copy, TransferWrite)}),
                   submission(0,
                              {vkBarrier(VertexShader, 0, ComputeShader, ShaderStorageRead),
                               vkRead(0, ComputeShader, ShaderStorageRead)},
                              {{0, VertexShader}})}};
    EXPECT_EQ(hazards(q), 1);
    // Nor through an unrelated image's transition.
    q.events[1].submission.commands[0] = vkImageBarrier(1, VertexShader, 0, ComputeShader, ShaderStorageRead);
    v = sc::check(q);
    ASSERT_EQ(v.size(), 1u);
    EXPECT_TRUE(v[0].cls == sc::Violation::Hazard && v[0].unordered && v[0].earlier.queue == 1);
}

TEST(SyncModel, AScopeAtAllCommandsHoldsTheOtherBarriersTransitions) {
    // Image 0 transitioned by a barrier to the compute shader (none runs); a memory barrier from ALL_COMMANDS to the
    // fragment shader; a fragment read of image 0. The transition is in the second barrier's first scope only through
    // ALL_COMMANDS ("all operations performed by all commands").
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkImageBarrier(0, ComputeShader, 0, ComputeShader, ShaderSampledRead, true),
                                  vkBarrier(AllCommands, 0, FragmentShader, ShaderSampledRead),
                                  vkRead(0, FragmentShader, ShaderSampledRead)})}};
    EXPECT_TRUE(sc::check(p).empty());
    p.events[0].submission.commands[1] = vkBarrier(ComputeShader, 0, FragmentShader, ShaderSampledRead);
    const std::vector<sc::Violation> v = sc::check(p);
    ASSERT_EQ(v.size(), 1u) << "from the compute shader: the transition is in no stage";
    EXPECT_TRUE(v[0].cls == sc::Violation::Transition && v[0].unordered);
}

TEST(SyncModel, EntriesOfOneBarrierCommandDoNotOrderEachOther) {
    // The delta review's repro: queue 1 writes A; queue 0 waits at COPY, copies something else, then one
    // vkCmdPipelineBarrier2 holds B's transition at ALL_COMMANDS and A's from no stage. B's entry would chain the wait
    // into A's transition through the copy, but its scopes reach the commands before and after it, not its siblings:
    // A's transition does not follow queue 1's write.
    const uint32_t mem = MemoryRead | MemoryWrite;
    sc::Command a = vkImageBarrier(0, 0, 0, Copy, TransferRead);
    a.barrier.sameCommand = true;
    sc::Program p{sc::Api::Vulkan,
                  {submission(1, {vkWrite(0, Copy, TransferWrite)}),
                   submission(0,
                              {vkRead(2, Copy, TransferRead), vkImageBarrier(1, AllCommands, mem, AllCommands, mem),
                               a},
                              {{0, Copy}})}};
    std::vector<sc::Violation> v = sc::check(p);
    ASSERT_FALSE(v.empty());
    EXPECT_TRUE(v[0].later.transition && v[0].later.resource == 0 && v[0].earlier.queue == 1 && v[0].unordered)
        << v[0].what;
    // As two commands, the first's second scope holds the second's transition: ordered.
    p.events[1].submission.commands[2].barrier.sameCommand = false;
    v = sc::check(p);
    EXPECT_TRUE(std::none_of(v.begin(), v.end(), [](const sc::Violation& x) { return x.unordered; }))
        << (v.empty() ? "" : v[0].what);
}

TEST(SyncModel, AWaitMakesWritesVisibleOnlyAtTheStagesItNames) {
    // The model review's repro (round 2): a wait at the vertex shader orders a later fragment read, and makes the
    // other queue's write visible to it only at the stages it names.
    sc::Program p{sc::Api::Vulkan,
                  {submission(1, {vkWrite(0, Copy, TransferWrite)}),
                   submission(0, {vkRead(0, FragmentShader, ShaderStorageRead)}, {{0, VertexShader}})}};
    const std::vector<sc::Violation> v = sc::check(p);
    ASSERT_EQ(v.size(), 1u);
    EXPECT_FALSE(v[0].unordered);
    p.events[1].submission.waits[0].stages = FragmentShader;
    EXPECT_TRUE(sc::check(p).empty());
}

TEST(SyncModel, ASignalFollowsTheEarlierSignalsOfItsQueue) {
    // The model review's repro (round 2): queue 1 waits for queue 0's write in an empty batch, then signals again in
    // another empty one; queue 2 waits for the second signal.
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, ComputeShader, ShaderStorageWrite)}), submission(1, {}, {{0, Copy}}),
                   submission(1, {}), submission(2, {vkRead(0, Copy, TransferRead)}, {{2, Copy}})}};
    EXPECT_TRUE(sc::check(p).empty());
}

TEST(SyncModel, AnEmptyBatchRelaysWhatItWaitedFor) {
    // The review's item 6: queue 1 waits for queue 0, runs nothing, and queue 2 waits for it.
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, ComputeShader, ShaderStorageWrite)}), submission(1, {}, {{0, Copy}}),
                   submission(2, {vkRead(0, Copy, TransferRead)}, {{1, Copy}})}};
    EXPECT_EQ(hazards(p), 0);
}

TEST(SyncModel, AMetalConsumerBarrierOrdersOnlyEarlierEncoders) {
    // M1 follows the header ("the current command encoder"); Apple's online article on consumer barriers gives
    // beforeStages the later passes too, under which this program's second case would be ordered.
    const sc::Command consumer =
        syncCommand(barrier(sc::Barrier::Consumer, sc::mtl::Dispatch, 0, sc::mtl::Dispatch, 0, true));
    const sc::Command write = accessCommand({0, sc::mtl::Dispatch, 0, true, 1});
    const sc::Command read = accessCommand({0, sc::mtl::Dispatch, 0, false, 2});
    sc::Program p{sc::Api::Metal, {submission(0, {beginEncoder(), write, beginEncoder(), consumer, read})}};
    EXPECT_EQ(hazards(p), 0);
    p.events[0].submission.commands.erase(p.events[0].submission.commands.begin() + 2);
    EXPECT_EQ(hazards(p), 1) << "the write is in the barrier's own encoder";
    sc::Program q{sc::Api::Metal,
                  {submission(0, {beginEncoder(), write, beginEncoder(), consumer, accessCommand({1, sc::mtl::Blit}),
                                  beginEncoder(), read})}};
    EXPECT_EQ(hazards(q), 1) << "a reader in a later encoder needs a barrier of its own";
}

TEST(SyncModel, AMetalProducerBarrierTakesInPriorEncoders) {
    // M2 (the header: "the current encoder (and prior encoders)").
    sc::Program p{sc::Api::Metal,
                  {submission(0, {beginEncoder(), accessCommand({0, sc::mtl::Dispatch, 0, true, 1}), beginEncoder(),
                                  syncCommand(barrier(sc::Barrier::Producer, sc::mtl::Dispatch, 0, sc::mtl::Dispatch,
                                                      0, true)),
                                  beginEncoder(), accessCommand({0, sc::mtl::Dispatch, 0, false, 2})})}};
    EXPECT_EQ(hazards(p), 0);
}

TEST(SyncModel, AMetalFlushReachesWhatItIsOrderedBefore) {
    // The review's item 10: the flush is ordered before the fragment read through blit work and a second barrier.
    sc::Program p{sc::Api::Metal,
                  {submission(0, {beginEncoder(), accessCommand({0, sc::mtl::Dispatch, 0, true, 1}), beginEncoder(),
                                  syncCommand(barrier(sc::Barrier::Consumer, sc::mtl::Dispatch, 0, sc::mtl::Blit, 0,
                                                      true)),
                                  accessCommand({1, sc::mtl::Blit, 0, true, 2}), beginEncoder(),
                                  syncCommand(barrier(sc::Barrier::Consumer, sc::mtl::Blit, 0, sc::mtl::Fragment, 0)),
                                  accessCommand({0, sc::mtl::Fragment, 0, false, 3})})}};
    EXPECT_EQ(hazards(p), 0);
}

TEST(SyncModel, ACompletionTheHostSawOrdersAndOnVulkanMakesVisible) {
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, ComputeShader, ShaderStorageWrite)}), observation(0),
                   submission(0, {vkRead(0, FragmentShader, ShaderSampledRead)})}};
    EXPECT_EQ(hazards(p), 0) << "the next submission's visibility operation covers all device access";
    p.events.erase(p.events.begin() + 1);
    EXPECT_EQ(hazards(p), 1) << "not observed: no dependency";
    sc::Program m{sc::Api::Metal,
                  {submission(0, {beginEncoder(), accessCommand({0, sc::mtl::Dispatch, 0, true, 1})}), observation(0),
                   submission(0, {beginEncoder(), accessCommand({0, sc::mtl::Fragment, 0, false, 2})})}};
    EXPECT_EQ(hazards(m), 1) << "Metal states no visibility for completion (M4)";
}

TEST(SyncModel, ALayoutTransitionIsInNoStage) {
    // From UNDEFINED, so the transition alone is the last write.
    const sc::Command t =
        vkImageBarrier(0, ComputeShader, ShaderStorageWrite, FragmentShader, ShaderSampledRead, true);
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, ComputeShader, ShaderStorageWrite), t,
                                  vkBarrier(FragmentShader, 0, VertexShader, ShaderSampledRead),
                                  vkRead(0, VertexShader, ShaderSampledRead)})}};
    const std::vector<sc::Violation> v = sc::check(p);
    ASSERT_EQ(v.size(), 1u) << "the transition reaches only its own barrier's second scope";
    EXPECT_EQ(v[0].cls, sc::Violation::Transition);
    p.events[0].submission.commands = {t, vkImageBarrier(0, FragmentShader, ShaderSampledRead, ComputeShader,
                                                         ShaderSampledRead),
                                       vkRead(0, ComputeShader, ShaderSampledRead)};
    // The two transitions are ordered (V2b); the read is ordered after the second one only. By the letter (an
    // application "must not rely on ordering of image layout transitions to influence ordering of other commands") the
    // first one is not ordered before the read through the second: stricter than practice.
    const std::vector<sc::Violation> w = sc::check(p);
    ASSERT_EQ(w.size(), 1u);
    EXPECT_TRUE(w[0].earlier.transition && w[0].earlier.command == 0 && !w[0].later.transition);
}

TEST(SyncModel, TransitionOrderOrdersOnlyTransitions) {
    // The review's item 2: transition A to destination NONE, transition B to FRAGMENT, a fragment read of A.
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkImageBarrier(0, 0, 0, 0, 0, true), vkImageBarrier(1, 0, 0, FragmentShader, 0, true),
                                  vkRead(0, FragmentShader, ShaderSampledRead)})}};
    const std::vector<sc::Violation> v = sc::check(p);
    ASSERT_EQ(v.size(), 1u);
    EXPECT_TRUE(v[0].earlier.transition && v[0].earlier.resource == 0 && v[0].unordered);
}

TEST(SyncModel, AReadAfterAPreservingTransitionSeesTheWriteBeforeIt) {
    // The review's item 3: compute writes A; A's transition from NONE keeps its contents; the fragment stage samples.
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, ComputeShader, ShaderStorageWrite),
                                  vkImageBarrier(0, 0, 0, FragmentShader, ShaderSampledRead),
                                  vkRead(0, FragmentShader, ShaderSampledRead)})}};
    EXPECT_EQ(hazards(p), 1) << "the compute write is not ordered before the sample";
    p.events[0].submission.commands[1].barrier.discard = true;
    EXPECT_EQ(hazards(p), 0) << "a transition from UNDEFINED drops the contents: only it is the last write";
}

TEST(SyncModel, AWriteAfterATransitionFromUndefinedStillNeedsTheWriteBeforeIt) {
    // The model review's repro (round 2): compute writes image A; A's transition from UNDEFINED makes nothing
    // available; compute writes A. The transition may discard, so the first write is still a write-after-write hazard.
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, ComputeShader, ShaderStorageWrite),
                                  vkImageBarrier(0, ComputeShader, 0, ComputeShader, ShaderStorageWrite, true),
                                  vkWrite(0, ComputeShader, ShaderStorageWrite)})}};
    const std::vector<sc::Violation> v = sc::check(p);
    ASSERT_EQ(hazards(p), 1);
    for (const sc::Violation& x : v)
        if (x.cls == sc::Violation::Hazard)
            EXPECT_TRUE(x.kind == sc::Violation::WriteAfterWrite && !x.unordered && x.earlier.command == 0 &&
                        x.later.command == 2);
    p.events[0].submission.commands[1].barrier.srcAccess = ShaderStorageWrite;
    EXPECT_TRUE(sc::check(p).empty());
}

// ---- The sweep ------------------------------------------------------------------------------------------------------

struct Outcome {
    sc::Program recorded;
    std::vector<sc::Violation> violations;
    std::set<int> uploadPasses;
    std::string program;
};
Outcome judge(const Config& c, uint32_t seed) {
    Recording r(c, seed);
    sc::Program p = r.run();
    std::vector<sc::Violation> v = sc::check(p);
    std::string d = sc::describe(p);
    return {std::move(p), std::move(v), r.uploadPasses, std::move(d)};
}

// A transition finding of the shape the model's V2b leaves open (the V2b paragraph, task-4 report): the earlier end is
// a layout transition T1; another transition of the same image follows it on that queue before the later end; and no
// barrier before the later end could order the pair: no operation that the model orders after T1 (by any chain,
// semaphores included) precedes the later end on its queue outside its own pass (Violation::orderable). Every other
// finding is direct: a barrier would have ordered it (or, with no later transition, T1's own barrier's second scope),
// and the derivation left it unordered.
bool throughALaterTransition(const sc::Program& p, const sc::Violation& v) {
    if (!v.earlier.transition || v.orderable) return false;
    const std::pair<int, int> from{v.earlier.event, v.earlier.command}, to{v.later.event, v.later.command};
    for (int e = v.earlier.event; e <= v.later.event; ++e) {
        const sc::Event& ev = p.events[size_t(e)];
        if (ev.kind != sc::Event::Submit || ev.submission.queue != v.earlier.queue) continue;
        const auto& cmds = ev.submission.commands;
        for (int c = 0; c < int(cmds.size()); ++c) {
            const std::pair<int, int> at{e, c};
            const sc::Command& x = cmds[size_t(c)];
            if (x.kind == sc::Command::Sync && x.barrier.image == v.earlier.resource && from < at && at < to)
                return true;
        }
    }
    return false;
}

const Config kVulkan{sc::Api::Vulkan, false}, kVulkanCopy{sc::Api::Vulkan, true}, kMetal{sc::Api::Metal, false};
const char* nameOf(const Config& c) {
    return c.api == sc::Api::Metal ? "metal" : c.copyQueue ? "vulkan-copy-queue" : "vulkan";
}
constexpr uint32_t kSeeds = 3000;

TEST(SyncCheck, EveryHazardOfTheDerivationIsOrdered) {
    // No finding of either class on any configuration. A V2b-class one (ordered only through a later transition of
    // the image, which the model does not credit) is held to zero too: a layout change's full barrier leaves none, and
    // one coming back means a narrower rule came back (src/common.cpp deriveOne).
    for (const Config& c : {kVulkan, kVulkanCopy, kMetal}) {
        int findings = 0;
        std::string found;  // the first few, by class, seed and endpoints, with the first one's program
        for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
            const Outcome o = judge(c, seed);
            for (const sc::Violation& v : o.violations) {
                const bool v2b = v.cls == sc::Violation::Transition && throughALaterTransition(o.recorded, v);
                if (findings == 0) found += o.program + "\n";
                if (++findings <= 10)
                    found += std::string(v2b ? "V2b" : "direct") + ", seed " + std::to_string(seed) + ": " + v.what +
                             "\n";
            }
        }
        EXPECT_EQ(findings, 0) << nameOf(c) << ":\n" << found;
    }
}

// Each known hole, reinstated, on a short recording written for it: without the mutation it has no hazard; with it, its
// hazards are exactly the ones the hole makes, each named by its kind and its two ends.
struct WitnessEnd {
    int queue, pass;
};
struct Witness {
    sc::Violation::Kind kind;
    bool unordered;
    WitnessEnd earlier, later;
    bool observedBetween = false;
};
std::vector<sc::Violation> hazardsOf(const sc::Program& p) {
    std::vector<sc::Violation> h;
    for (const sc::Violation& v : sc::check(p))
        if (v.cls == sc::Violation::Hazard) h.push_back(v);
    return h;
}
// Records `script` without and with `m`: the first has no hazard; the second has exactly one, the `Witness` the script
// returns (its passes are the recording's pass ids).
template <class Script>
void expectWitness(Config c, SyncMutation m, Script script) {
    {
        Recording r(c, 0);
        script(r);
        const std::vector<sc::Violation> h = hazardsOf(r.recorded());
        EXPECT_TRUE(h.empty()) << "derived: " << (h.empty() ? "" : h[0].what) << "\n" << sc::describe(r.recorded());
    }
    c.mutation = m;
    Recording r(c, 0);
    const Witness want = script(r);
    const std::vector<sc::Violation> h = hazardsOf(r.recorded());
    ASSERT_EQ(h.size(), 1u) << sc::describe(r.recorded());
    const sc::Violation& v = h[0];
    EXPECT_EQ(v.kind, want.kind) << v.what;
    EXPECT_EQ(v.unordered, want.unordered) << v.what;
    EXPECT_TRUE(v.earlier.write && v.earlier.queue == want.earlier.queue && v.earlier.pass == want.earlier.pass)
        << v.what;
    EXPECT_TRUE(v.later.queue == want.later.queue && v.later.pass == want.later.pass) << v.what;
    if (want.observedBetween) {  // the host saw the write's submission complete before the read's
        const auto& ev = r.recorded().events;
        EXPECT_TRUE(std::any_of(ev.begin() + v.earlier.event, ev.begin() + v.later.event,
                                [](const sc::Event& e) { return e.kind == sc::Event::Observe; }))
            << v.what;
    }
}
using K = sc::Violation;

TEST(SyncTransitions, AWiderScopeCoversALaterUseOnlyWithoutAnEarlierChange) {
    // The branch review's repro (round 1): upload the colour texture; an empty native pass declares it a colour
    // attachment; another samples it in the fragment stage; a depth attachment is written; compute samples the colour
    // texture. The second change's wider scope covers compute, but the first change is ordered before the compute read
    // only through the depth work and a barrier from the attachment stages, which the read must keep.
    for (const Config& c : {kVulkan, kVulkanCopy}) {
        Recording r(c, 0);
        r.begin(false);
        r.upload(2);
        r.idleNativeColorAttachment();
        r.idleNativeFragmentSample();
        r.depthWrite();
        r.computeSample();
        r.submit();
        const std::vector<sc::Violation> v = sc::check(r.recorded());
        EXPECT_TRUE(v.empty()) << (v.empty() ? "" : v[0].what) << "\n" << sc::describe(r.recorded());
    }
}

TEST(SyncTransitions, RoundTwosReprosAreOrdered) {
    // The branch review's repros (round 2): upload the colour texture; an empty native pass declares it a colour
    // attachment; another declares it for a compute sample; (an empty compute pass samples it;) a depth attachment is
    // written; compute samples the colour texture. The first change is ordered before the read only through the depth
    // work and a barrier after it, which neither the second change's declared stage nor a barrier recorded before the
    // depth work may stand in for.
    for (const Config& c : {kVulkan, kVulkanCopy})
        for (const bool emptyRead : {false, true}) {
            Recording r(c, 0);
            r.begin(false);
            r.upload(2);
            r.idleNativeColorAttachment();
            r.idleNativeComputeSample();
            if (emptyRead) r.idleComputeSample();
            r.depthWrite();
            r.computeSample();
            r.submit();
            const std::vector<sc::Violation> v = sc::check(r.recorded());
            EXPECT_TRUE(v.empty()) << (emptyRead ? "with the empty read: " : "") << (v.empty() ? "" : v[0].what)
                                   << "\n" << sc::describe(r.recorded());
        }
}

TEST(SyncTransitions, TheSweepCallsAFindingABarrierWouldFixDirect) {
    // Programs by hand, whatever the derivation records. A colour texture (2) is uploaded, changes layout for a
    // colour attachment (T1, second scope the attachment stages) and for a compute sample (T2) with nothing run.
    auto uploadAndTwoChanges = [] {
        return std::vector<sc::Command>{
            vkWrite(2, Copy, TransferWrite),
            vkImageBarrier(2, Copy, TransferWrite, ColorAttachmentOutput | EarlyFragmentTests | LateFragmentTests,
                           ColorAttachmentRead | ColorAttachmentWrite),
            vkImageBarrier(2, 0, 0, ComputeShader, ShaderSampledRead)};
    };
    auto expectDirect = [](const sc::Program& p, const char* what) {
        const std::vector<sc::Violation> v = sc::check(p);
        bool transition = false;
        for (const sc::Violation& x : v) {
            transition = transition || x.earlier.transition;
            EXPECT_FALSE(throughALaterTransition(p, x)) << what << ": " << x.what << "\n" << sc::describe(p);
        }
        EXPECT_TRUE(transition) << what << ": no finding from T1\n" << sc::describe(p);
    };
    {  // Round 2: depth work runs in T1's second scope; the compute sample has no barrier after it.
        std::vector<sc::Command> c = uploadAndTwoChanges();
        c.push_back(vkWrite(3, EarlyFragmentTests, DepthStencilWrite));
        c.push_back(vkRead(2, ComputeShader, ShaderSampledRead));
        expectDirect(sc::Program{sc::Api::Vulkan, {submission(0, c)}}, "work in the scope");
    }
    {  // Round 3: T1 reaches a copy on the main queue through the copy queue's wait and signal (semaphores), outside
       // T1's stages; the sample after it has no barrier.
        expectDirect(sc::Program{sc::Api::Vulkan,
                                 {submission(0, uploadAndTwoChanges()), submission(1, {}, {{0, Copy}}),
                                  submission(0, {vkWrite(0, Copy, TransferWrite), vkRead(2, ComputeShader,
                                                                                          ShaderSampledRead)},
                                             {{1, Copy}})}},
                     "a semaphore chain");
    }
}

TEST(SyncTransitions, RoundThreesReprosAreOrdered) {
    // The branch review's repros (round 3), on Vulkan and with the copy queue. A table: upload the colour texture; an
    // empty native pass declares it a colour attachment; an empty compute pass declares the table that holds it; a
    // depth attachment is written; compute samples it through the table, undeclared (Vulkan's table cache).
    for (const Config& c : {kVulkan, kVulkanCopy}) {
        Recording r(c, 0);
        r.begin(false);
        r.upload(2);
        r.idleNativeColorAttachment();
        r.idleComputeSample();
        r.depthWrite();
        r.tableSample(false);
        r.submit();
        const std::vector<sc::Violation> v = sc::check(r.recorded());
        EXPECT_TRUE(v.empty()) << "table: " << (v.empty() ? "" : v[0].what) << "\n" << sc::describe(r.recorded());
    }
    // A copy: upload the colour texture; an empty compute pass samples it; an empty native pass declares it a copy
    // source; another colour texture is cleared without a draw (work in the first change's second scope, at a stage
    // logically later than the ones it names); the colour texture is copied.
    for (const Config& c : {kVulkan, kVulkanCopy}) {
        Recording r(c, 0);
        r.begin(false);
        r.upload(2);
        r.idleComputeSample();
        r.idleNativeCopySource();
        r.clearOther();
        r.copyColor(0);
        r.submit();
        const std::vector<sc::Violation> v = sc::check(r.recorded());
        EXPECT_TRUE(v.empty()) << "copy: " << (v.empty() ? "" : v[0].what) << "\n" << sc::describe(r.recorded());
    }
}

TEST(SyncTables, AMetalTableIsSettledByAProducerBarrierNotByCompletion) {
    // The table hole traced on Metal (both MSL routes): compute writes the table's buffer; a pass declares the table
    // and dispatches nothing, so its consumer barrier orders nothing; the host sees the submission complete; in the
    // next encoder a reader of the table declares nothing of it. Settled by completion (the derivation before), the
    // write is ordered (V5) but never made visible (M4): the negative control. Settled by releaseTables' producer
    // barrier, it is, after a completion or within the submission. Vulkan's pipeline barrier is queue-wide already.
    using K = sc::Violation::Kind;
    using S = Recording::Settling;
    auto run = [](const Config& c, S settling, bool completes) {
        Recording r(c, 0);
        r.begin(false);
        const int w = r.computeWrite(1);
        r.tableRead(false, settling);
        if (completes) {
            r.submit();
            r.observe(0);
            r.begin(false);
        }
        const int read = r.tableRead(true, settling);
        r.submit();
        return std::make_tuple(sc::check(r.recorded()), w, read, sc::describe(r.recorded()));
    };
    {
        const auto [v, w, read, listing] = run(kMetal, S::NoBarrier, true);
        ASSERT_EQ(v.size(), 1u) << listing;
        EXPECT_EQ(v[0].kind, K::ReadAfterWrite);
        EXPECT_FALSE(v[0].unordered) << v[0].what;  // ordered by the completion, not made visible
        EXPECT_EQ(v[0].earlier.pass, w);
        EXPECT_EQ(v[0].later.pass, read);
        EXPECT_EQ(v[0].later.resource, 1);
    }
    for (const Config& c : {kMetal, kVulkan})
        for (const bool completes : {true, false}) {
            const auto [v, w, read, listing] = run(c, S::Confirmed, completes);
            EXPECT_TRUE(v.empty()) << (v.empty() ? "" : v[0].what) << "\n" << listing;
        }
}

TEST(SyncTables, AMetalTableSettledByASubmissionNotYetSucceededIsDeclaredAgain) {
    // Metal: compute writes the table's buffer (submission 1); a pass declares the table first in submission 2, which
    // fails before its producer barrier runs; a reader of the table in submission 3, recorded while 2 is in flight or
    // after the host saw 2 fail. With the stage synced for good at its first declaration (AtDeclaration), the reader
    // declares nothing and the write is not ordered before it, or (2 seen complete) ordered and not made visible: the
    // negative control. Under the derivation the reader declares the table again, as 2 has not succeeded; once 2
    // succeeds, a later reader relies on 2's barrier.
    using K = sc::Violation::Kind;
    using S = Recording::Settling;
    auto run = [](S settling, bool seen, bool fails) {
        Recording r(kMetal, 0);
        r.begin(false);
        const int w = r.computeWrite(1);
        r.submit();
        r.begin(false);
        r.tableRead(true, settling);
        r.submit(fails);
        if (seen) r.observe(1);
        r.begin(false);
        const int read = r.tableRead(true, settling);
        const bool declared = r.tableDeclared;
        r.submit();
        return std::make_tuple(sc::check(r.recorded()), w, read, sc::describe(r.recorded()), declared);
    };
    for (const bool seen : {false, true}) {
        const auto [v, w, read, listing, declared] = run(S::AtDeclaration, seen, true);
        ASSERT_EQ(v.size(), 1u) << listing;
        EXPECT_EQ(v[0].kind, K::ReadAfterWrite);
        EXPECT_EQ(v[0].unordered, !seen) << v[0].what;
        EXPECT_EQ(v[0].earlier.pass, w);
        EXPECT_EQ(v[0].later.pass, read);
    }
    for (const bool seen : {false, true})
        for (const bool fails : {true, false}) {
            const auto [v, w, read, listing, declared] = run(S::Confirmed, seen, fails);
            EXPECT_TRUE(v.empty()) << (v.empty() ? "" : v[0].what) << "\n" << listing;
            EXPECT_EQ(declared, fails || !seen) << "seen " << seen << ", fails " << fails;
        }
}

TEST(SyncTables, APipelineAheadOfTheOutcomesConfirmsTheFirstSuccessToArrive) {
    // Metal: compute writes the table's buffer; then reader after reader, one submission each, reads it through the
    // table, the host seeing each submission complete `lag` submissions behind. Sampled coverage of the outcomes'
    // arrival, at every lag from 1 to 24: no failure, the oldest, a middle, the newest of those in flight when the first
    // outcome arrives, those three, the older half, all; with every outcome in order, with the oldest's late (it
    // arrives two submissions after its completion, after the next one's), and with the oldest's and a middle one's
    // late; with each reader one command buffer, or split by a timestamp (it reads, a timestamp ends its command
    // buffer, it reads again). At every read, exactly:
    // - the stage is synced, and no read declares the table, from the first read after the first success arrives
    //   (the first to arrive confirms), and never before it, so never on a failure;
    // - before it, every read declares the table, the second piece of a split one too (coverage is the command
    //   buffer's), and the pending set holds one serial per submission whose outcome is not yet known, this one
    //   included (a split adds none); after it, none, its storage freed;
    // - the checker finds every read ordered and made visible.
    for (int lag = 1; lag <= 24; ++lag) {
        const int mid = lag / 2, last = lag - 1;
        std::vector<std::set<int>> failing = {{}, {0}, {mid}, {last}, {0, mid, last}};
        std::set<int> half, all;
        for (int j = 0; j < lag; ++j) {
            if (j <= mid) half.insert(j);
            all.insert(j);
        }
        failing.push_back(half);
        failing.push_back(all);
        const std::vector<std::set<int>> lateness = {{}, {0}, {0, mid}};
        for (const std::set<int>& fails : failing)
            for (const std::set<int>& late : lateness)
                for (const bool split : {false, true}) {
                    // Reader j's outcome is known at reader k once the host saw it complete and its feedback is in.
                    auto known = [&](int j, int k) { return k >= j + lag + (late.count(j) ? 2 : 0); };
                    std::string where = "lag " + std::to_string(lag) + (split ? ", split" : "") + ", failing";
                    for (int j : fails) where += " " + std::to_string(j);
                    where += ", late";
                    for (int j : late) where += " " + std::to_string(j);
                    Recording r(kMetal, 0);
                    r.begin(false);
                    r.computeWrite(1);
                    r.submit();
                    std::vector<int> events;  // the readers' submissions
                    std::vector<SubmitSerial> serials;
                    const int readers = 2 * lag + 5;
                    for (int k = 0; k < readers; ++k) {
                        if (k >= lag) r.observe(events[k - lag]);
                        for (int j : late)
                            if (j < k && known(j, k)) r.lateOutcomes.erase(serials[j]);
                        bool confirmed = false;
                        size_t pending = 1;  // this submission
                        for (int j = 0; j < k; ++j) {
                            confirmed = confirmed || (known(j, k) && !fails.count(j));
                            pending += !known(j, k);
                        }
                        const std::string at = where + ", reader " + std::to_string(k);
                        for (int piece = 0; piece < (split ? 2 : 1); ++piece) {
                            if (piece == 0) r.begin(false);
                            else r.split();
                            r.tableRead(true);
                            ASSERT_EQ(r.tableDeclared, !confirmed) << at << ", piece " << piece;
                            ASSERT_EQ(r.tableSynced(), confirmed) << at;
                            ASSERT_EQ(r.tablePending(), confirmed ? 0 : pending) << at << ", piece " << piece;
                            if (confirmed) ASSERT_EQ(r.tablePendingStorage(), 0u) << at;
                        }
                        r.submit(fails.count(k) != 0);
                        events.push_back(int(r.recorded().events.size()) - 1);
                        serials.push_back(r.lastSubmitted());
                        if (late.count(k)) r.lateOutcomes.insert(serials[k]);
                    }
                    const std::vector<sc::Violation> v = sc::check(r.recorded());
                    ASSERT_TRUE(v.empty()) << where << ": " << (v.empty() ? "" : v[0].what) << "\n"
                                           << sc::describe(r.recorded());
                }
    }
}

TEST(SyncTables, AnIdleGroupConfirmsWhenBoundAgainAndAnAbandonedSettlingAddsNoSerial) {
    // Metal. Idle: two readers settle the table (two serials pending); the group is unused across five submissions
    // whose outcomes, and the readers', all arrive. Its set is not touched meanwhile (no registry: two still pending);
    // bound again, it is confirmed before its uses are appended: no declaration, nothing pending, storage freed. With
    // both readers failed, bound again it declares, and only its own serial is pending.
    for (const bool fails : {false, true}) {
        Recording r(kMetal, 0);
        r.begin(false);
        r.computeWrite(1);
        r.submit();
        for (int k = 0; k < 2; ++k) {
            r.begin(false);
            r.tableRead(true);
            EXPECT_TRUE(r.tableDeclared);
            EXPECT_EQ(r.tablePending(), size_t(k + 1));
            r.submit(fails);
        }
        for (int k = 0; k < 5; ++k) {
            r.begin(false);
            r.computeRead(0);
            r.submit();
        }
        r.observe(int(r.recorded().events.size()) - 1);
        EXPECT_EQ(r.tablePending(), 2u) << "an idle group's set is touched only when it is bound";
        r.begin(false);
        r.tableRead(true);
        EXPECT_EQ(r.tableDeclared, fails);
        EXPECT_EQ(r.tableSynced(), !fails);
        EXPECT_EQ(r.tablePending(), fails ? 1u : 0u);
        if (!fails) EXPECT_EQ(r.tablePendingStorage(), 0u);
        r.submit();
        const std::vector<sc::Violation> v = sc::check(r.recorded());
        EXPECT_TRUE(v.empty()) << (v.empty() ? "" : v[0].what) << "\n" << sc::describe(r.recorded());
    }
    // Abandoned: an encoder settles the table and is discarded, never submitted (pending, with no serial). The next
    // reader's encoder declares the table (another command buffer) and its record replaces the abandoned one: one
    // pending. Once its outcome arrives, a reader confirms.
    Recording r(kMetal, 0);
    r.begin(false);
    r.computeWrite(1);
    r.submit();
    r.begin(false);
    r.tableRead(true);
    EXPECT_EQ(r.tablePending(), 1u);
    r.abandon();
    r.begin(false);
    r.tableRead(true);
    EXPECT_TRUE(r.tableDeclared);
    EXPECT_EQ(r.tablePending(), 1u) << "the abandoned settling still counted";
    r.submit();
    r.observe(int(r.recorded().events.size()) - 1);
    r.begin(false);
    r.tableRead(true);
    EXPECT_FALSE(r.tableDeclared);
    EXPECT_EQ(r.tablePending(), 0u);
    r.submit();
    const std::vector<sc::Violation> v = sc::check(r.recorded());
    EXPECT_TRUE(v.empty()) << (v.empty() ? "" : v[0].what) << "\n" << sc::describe(r.recorded());
}

TEST(SyncTransitions, KsFrameCycleIsOrderedWithOrWithoutWorkBetweenItsChanges) {
    // K6's attachments, frame after frame (Vulkan): written as an attachment, then sampled by a draw and by a
    // dispatch in one layout, so two layout changes a frame. K6 states that work on the image follows each change
    // before the next; the rule does not lean on it, so the reads also run nothing.
    for (const bool work : {true, false}) {
        Recording r(kVulkan, 0);
        constexpr int kFrames = 3;
        for (int frame = 0; frame < kFrames; ++frame) {
            r.begin(false);
            r.colorWrite(true);
            r.fragmentSample(work);
            if (work)
                r.computeSample();
            else
                r.idleComputeSample();
            r.submit();
        }
        int changes = 0;
        for (const sc::Event& e : r.recorded().events)
            for (const sc::Command& c : e.submission.commands)
                changes += c.kind == sc::Command::Sync && c.barrier.image >= 0;
        EXPECT_EQ(changes, 2 * kFrames) << "to the attachment layout, then to the sampled one, each frame";
        const std::vector<sc::Violation> v = sc::check(r.recorded());
        EXPECT_TRUE(v.empty()) << (work ? "" : "no work between: ") << (v.empty() ? "" : v[0].what) << "\n"
                               << sc::describe(r.recorded());
    }
}

TEST(SyncMutationWitness, SecondReaderUnordered) {
    // Metal: a compute write, then two readers, each in an encoder of its own. The second reader, not the first, is
    // unordered: it counted the first reader's barrier, which orders only its own encoder (M1).
    expectWitness(kMetal, SyncMutation::SecondReaderUnordered, [](Recording& r) {
        r.begin(false);
        const int w = r.computeWrite(0);
        r.computeRead(0);
        const int second = r.computeRead(0);
        r.submit();
        return Witness{K::ReadAfterWrite, true, {0, w}, {0, second}};
    });
}

TEST(SyncMutationWitness, DeclaredWriteReplaces) {
    // A compute write; a render pass that declares a fragment-stage write and draws nothing; a compute read. The read
    // waits only for the declared stage, in which nothing ran: the compute write is unordered.
    for (const Config& c : {kVulkan, kMetal})
        expectWitness(c, SyncMutation::DeclaredWriteReplaces, [](Recording& r) {
            r.begin(false);
            const int w = r.computeWrite(0);
            r.idleFragmentWrite(0);
            const int read = r.computeRead(0);
            r.submit();
            return Witness{K::ReadAfterWrite, true, {0, w}, {0, read}};
        });
}

TEST(SyncMutationWitness, LateUploadDropped) {
    // An empty native pass declares a fragment-stage write; an upload staged after it runs before the encoder; a
    // compute read waits only for the declared stage: the upload's copy is unordered.
    for (const Config& c : {kVulkan, kMetal})
        expectWitness(c, SyncMutation::LateUploadDropped, [](Recording& r) {
            r.begin(false);
            r.idleNativeFragmentWrite(0);
            const int up = r.upload(0);
            const int read = r.computeRead(0);
            r.submit();
            return Witness{K::ReadAfterWrite, true, {0, up}, {0, read}};
        });
}

TEST(SyncMutationWitness, CompletionRetiresWrites) {
    // Metal: a compute write; the host sees its submission complete; a compute read in the next one. Ordered (V5), and
    // with the write retired the read has no flushing barrier: not made visible (M4).
    expectWitness(kMetal, SyncMutation::CompletionRetiresWrites, [](Recording& r) {
        r.begin(false);
        const int w = r.computeWrite(0);
        r.submit();
        r.observe(0);
        r.begin(false);
        const int read = r.computeRead(0);
        r.submit();
        return Witness{K::ReadAfterWrite, false, {0, w}, {0, read}, true};
    });
}

TEST(SyncMutationWitness, DeclaredWriteDropsWait) {
    // Vulkan with the copy queue: the copy queue writes A; on the main queue a render pass declares a fragment-stage
    // write of A and draws nothing (its wait is at the fragment stage), then a compute read of A. The declared write
    // dropped the copy queue's write, so the read's batch waits at the fragment stage only: unordered.
    expectWitness(kVulkanCopy, SyncMutation::DeclaredWriteDropsWait, [](Recording& r) {
        r.begin(true);
        const int w = r.copyBuffer(1, 0);
        r.submit();
        r.begin(false);
        r.idleFragmentWrite(0);
        const int read = r.computeRead(0);
        r.submit();
        return Witness{K::ReadAfterWrite, true, {1, w}, {0, read}};
    });
}

TEST(SyncMutationWitness, OwnWriteMasksOtherQueue) {
    // Vulkan with the copy queue: the main queue writes A; the copy queue overwrites it; a main-queue read of A waits
    // for no copy-queue batch, as the main queue's own write masks the other queue's: unordered after the copy, while
    // the main queue's own write stays ordered.
    expectWitness(kVulkanCopy, SyncMutation::OwnWriteMasksOtherQueue, [](Recording& r) {
        r.begin(false);
        r.computeWrite(0);
        r.submit();
        r.begin(true);
        const int w = r.copyBuffer(1, 0);
        r.submit();
        r.begin(false);
        const int read = r.computeRead(0);
        r.submit();
        return Witness{K::ReadAfterWrite, true, {1, w}, {0, read}};
    });
}

// Each known hole, reinstated, must also make a hazard of its kind on its own backend within the sweep.
struct Expected {
    SyncMutation mutation;
    std::vector<Config> on;
    const char* hazard;
    bool (*matches)(const sc::Violation&, const std::set<int>& uploadPasses);
};
const Expected kExpected[] = {
    {SyncMutation::SecondReaderUnordered, {kMetal}, "a read not ordered after the write before it",
     [](const sc::Violation& v, const std::set<int>&) {
         return v.kind == sc::Violation::ReadAfterWrite && v.unordered;
     }},
    {SyncMutation::DeclaredWriteReplaces, {kVulkan, kMetal}, "an access not ordered after a write that ran",
     [](const sc::Violation& v, const std::set<int>&) { return v.earlier.write && v.unordered; }},
    {SyncMutation::LateUploadDropped, {kVulkan, kMetal}, "an access not ordered after an upload's write",
     [](const sc::Violation& v, const std::set<int>& up) { return up.count(v.earlier.pass) && v.unordered; }},
    {SyncMutation::CompletionRetiresWrites, {kMetal}, "a read ordered after a write but not made visible",
     [](const sc::Violation& v, const std::set<int>&) {
         return v.kind == sc::Violation::ReadAfterWrite && !v.unordered;
     }},
    {SyncMutation::DeclaredWriteDropsWait, {kVulkanCopy},
     "a main-queue access not ordered after a copy-queue write",
     [](const sc::Violation& v, const std::set<int>&) {
         return v.earlier.write && v.earlier.queue == 1 && v.later.queue == 0 && v.unordered;
     }},
    {SyncMutation::OwnWriteMasksOtherQueue, {kVulkanCopy},
     "a main-queue access not ordered after a copy-queue write",
     [](const sc::Violation& v, const std::set<int>&) {
         return v.earlier.write && v.earlier.queue == 1 && v.later.queue == 0 && v.unordered;
     }},
};

class SyncMutations : public ::testing::TestWithParam<Expected> {};
TEST_P(SyncMutations, MakeTheirHazard) {
    const Expected& e = GetParam();
    for (Config c : e.on) {
        c.mutation = e.mutation;
        uint32_t found = 0;
        for (uint32_t seed = 1; seed <= kSeeds && !found; ++seed) {
            const Outcome o = judge(c, seed);
            for (const sc::Violation& v : o.violations)
                if (v.cls == sc::Violation::Hazard && e.matches(v, o.uploadPasses)) found = seed;
        }
        EXPECT_NE(found, 0u) << nameOf(c) << ": no recording shows " << e.hazard;
        ::testing::Test::RecordProperty(std::string("found_by_") + nameOf(c), std::to_string(found));
    }
}
std::string mutationName(const ::testing::TestParamInfo<Expected>& i) {
    static const char* names[] = {"None", "SecondReaderUnordered", "DeclaredWriteReplaces", "LateUploadDropped",
                                  "CompletionRetiresWrites", "DeclaredWriteDropsWait", "OwnWriteMasksOtherQueue"};
    return names[int(i.param.mutation)];
}
INSTANTIATE_TEST_SUITE_P(Holes, SyncMutations, ::testing::ValuesIn(kExpected), mutationName);

}  // namespace
}  // namespace palladion::rhi::detail
