// The symbolic checker (sync_model.h) over random recordings: two buffers and a texture, both queues, every kind of
// operation the derivation sees (declared reads and writes at each stage, with and without work run, uploads before and
// inside an encoder, copy-queue encoders, empty native passes, submissions, completions the host observes). Each
// recording is derived by src/common.* the way the backends drive it (device_vk.cpp, device_mtl.mm: batch ids,
// serials, orderings, upload batches, the wait each submission makes), laid out as the commands each backend records,
// and judged by the model. The harness mirrors the backends' recording; it is the one place that knows both the
// derivation's types and the model's.
//
// Every SyncMutation reinstates one known hole; the sweep must find a hazard under each.
#include "../src/common.h"
#include "sync_model.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <map>
#include <optional>
#include <random>
#include <span>
#include <string>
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
SyncState& stateOf(const Use& u) {
    return u.texture ? static_cast<CTex*>(u.texture)->sync : static_cast<CBuf*>(u.buffer)->sync;
}

// The backends' stage and access mappings (device_vk.cpp vkStages and vkAccess, device_mtl.mm mtlStages), into the
// model's bits.
uint32_t vkStagesOf(uint32_t s) {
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
// The Vulkan accesses an operation in one stage can perform.
uint32_t vkAccessIn(uint32_t stage) {
    switch (stage) {
        case sc::vk::VertexInput: return sc::vk::VertexAttributeRead | sc::vk::IndexRead;
        case sc::vk::VertexShader:
        case sc::vk::FragmentShader:
        case sc::vk::ComputeShader:
            return sc::vk::UniformRead | sc::vk::ShaderSampledRead | sc::vk::ShaderStorageRead |
                   sc::vk::ShaderStorageWrite;
        case sc::vk::EarlyFragmentTests:
        case sc::vk::LateFragmentTests: return sc::vk::DepthStencilRead | sc::vk::DepthStencilWrite;
        case sc::vk::ColorAttachmentOutput: return sc::vk::ColorAttachmentRead | sc::vk::ColorAttachmentWrite;
        default: return sc::vk::TransferRead | sc::vk::TransferWrite;
    }
}
constexpr uint32_t kVkWrites = sc::vk::ShaderStorageWrite | sc::vk::ColorAttachmentWrite | sc::vk::DepthStencilWrite |
                               sc::vk::TransferWrite;
uint32_t mtlStagesOf(uint32_t s) {
    uint32_t m = 0;
    if (s & (kUseVertexInput | kUseVertexShader)) m |= sc::mtl::Vertex;
    if (s & (kUseFragmentShader | kUseColorAttachment | kUseDepthAttachment)) m |= sc::mtl::Fragment;
    if (s & kUseComputeShader) m |= sc::mtl::Dispatch;
    if (s & (kUseCopy | kUseClear)) m |= sc::mtl::Blit;
    if (s & kUseTile) m |= sc::mtl::Tile;
    return m;
}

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
    }
    sc::Program run();

private:
    const Config cfg;
    const bool vk;
    std::mt19937 rng;
    sc::Program program;
    CBuf buf[2];
    CTex tex;
    bool texStorage = false;  // the texture has storage usage: shaders read and write it in one state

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
    uint64_t batchIds = 0, scopes = 0;
    SubmitSerial lastSerial = 0, completed = 0;
    std::vector<SubmitSerial> serialOf;  // per event (0: an observation)
    int passes = 0;

    bool coin(double p) { return std::uniform_real_distribution<double>(0, 1)(rng) < p; }
    int pick(int n) { return std::uniform_int_distribution<int>(0, n - 1)(rng); }
    int resourceOf(const Use& u) const { return u.texture ? 2 : u.buffer == &buf[0] ? 0 : 1; }
    // Vulkan: one ordering for the device (device_vk.cpp VkDev::ordering). Metal: per encoder (MtlDev::ordering).
    Ordering ordering(uint64_t scope) const {
        if (vk) return {0, lastSerial + 2, completed, cfg.mutation};
        return {scope, lastSerial + 1, completed, cfg.mutation};
    }
    SameLayout same() const { return vk ? sameVulkanLayout : noLayouts; }

    void barriers(std::vector<sc::Command>& cmds, const Derived& d, std::span<const Transition> transitions);
    void ops(std::vector<sc::Command>& cmds, const Use& u, uint32_t ran, int pass);
    void pass(std::vector<Use> uses, uint32_t ran);
    void computePass();
    void renderPass();
    void nativePass();
    void copy();
    void upload();
    std::vector<sc::Command> uploadCommands();
    int addSubmission(int queue, std::vector<sc::Command> cmds, std::span<const QueueWait> waits, int mainUpTo);
    void submit();
    void observe();
};

// Vulkan: one vkCmdPipelineBarrier2 whose memory barriers are dependencies of their own, and an image barrier per
// transition (VkDev::record). Metal: one consumer barrier, the union of the dependencies (MtlDev::plan).
void Recording::barriers(std::vector<sc::Command>& cmds, const Derived& d, std::span<const Transition> transitions) {
    if (vk) {
        for (const Dependency& m : d.memory)
            cmds.push_back(syncCommand(barrier(sc::Barrier::Pipeline, vkStagesOf(m.srcStages),
                                               vkAccessOf(m.srcAccess), vkStagesOf(m.dstStages),
                                               vkAccessOf(m.dstAccess))));
        for (const Transition& t : transitions) {
            sc::Barrier b = barrier(sc::Barrier::Pipeline, vkStagesOf(t.dep.srcStages), vkAccessOf(t.dep.srcAccess),
                                    vkStagesOf(t.dep.dstStages), vkAccessOf(t.dep.dstAccess));
            b.transition = 2;
            cmds.push_back(syncCommand(b));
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

// The operations a use performs in the stages that ran.
void Recording::ops(std::vector<sc::Command>& cmds, const Use& u, uint32_t ran, int pass) {
    const int r = resourceOf(u);
    if (vk) {
        for (uint32_t s = vkStagesOf(u.stages & ran); s; s &= s - 1) {
            const uint32_t stage = s & ~(s - 1);
            const uint32_t access = vkAccessOf(u.access) & vkAccessIn(stage);
            cmds.push_back(accessCommand({r, stage, access, (access & kVkWrites) != 0, pass}));
        }
        return;
    }
    uint32_t writes = 0;
    for (uint32_t s = u.stages & ran; s; s &= s - 1)
        if (u.write && (s & ~(s - 1)) != kUseVertexInput) writes |= mtlStagesOf(s & ~(s - 1));
    for (uint32_t s = mtlStagesOf(u.stages & ran); s; s &= s - 1) {
        const uint32_t stage = s & ~(s - 1);
        cmds.push_back(accessCommand({r, stage, 0, (writes & stage) != 0, pass}));
    }
}

// A pass or copy of the open encoder (VkEnc::barrier, MtlEnc::plan): its barrier, then what ran.
void Recording::pass(std::vector<Use> uses, uint32_t ran) {
    EXPECT_EQ(mergeUses(uses), nullptr);
    Derived d;
    derive(d, uses, open->queue, open->id, true, same(), stateOf, ordering(++scopes));
    for (const Use& u : uses) open->usedTexture = open->usedTexture || u.texture;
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
    const int p = ++passes;
    for (const Use& u : uses) ops(open->cmds, u, ran, p);
}

Use use(Buffer* b, uint32_t stages, uint32_t access, bool write) {
    Use u;
    u.buffer = b;
    u.stages = stages, u.access = access, u.write = write;
    return u;
}
Use use(Texture* t, uint32_t stages, uint32_t access, bool write, TextureState state, bool discard = false) {
    Use u;
    u.texture = t;
    u.stages = stages, u.access = access, u.write = write, u.state = state, u.discard = discard;
    return u;
}

void Recording::computePass() {
    std::vector<Use> uses;
    for (CBuf& b : buf)
        if (coin(0.5))
            uses.push_back(coin(0.4)   ? use(&b, kUseComputeShader, kAccShaderRead | kAccShaderWrite, true)
                           : coin(0.5) ? use(&b, kUseComputeShader, kAccUniform, false)
                                       : use(&b, kUseComputeShader, kAccShaderRead, false));
    if (coin(0.5)) {
        if (texStorage && coin(0.4))
            uses.push_back(use(&tex, kUseComputeShader, kAccShaderRead | kAccShaderWrite, true, TextureState::Storage));
        else
            uses.push_back(use(&tex, kUseComputeShader, kAccShaderRead, false,
                               texStorage ? TextureState::Storage : TextureState::Sampled));
    }
    if (uses.empty()) return;
    pass(uses, coin(0.75) ? kUseComputeShader : 0u);
}

void Recording::renderPass() {
    static constexpr uint32_t kShader[] = {kUseVertexShader, kUseFragmentShader, kUseVertexShader | kUseFragmentShader};
    std::vector<Use> uses;
    for (CBuf& b : buf) {
        if (!coin(0.5)) continue;
        switch (pick(4)) {
            case 0: uses.push_back(use(&b, kUseVertexInput, coin(0.5) ? kAccVertexAttribute : kAccIndex, false)); break;
            case 1: uses.push_back(use(&b, kShader[pick(3)], kAccUniform, false)); break;
            case 2: uses.push_back(use(&b, kShader[pick(3)], kAccShaderRead, false)); break;
            default: uses.push_back(use(&b, kShader[pick(2)], kAccShaderRead | kAccShaderWrite, true)); break;
        }
    }
    if (coin(0.6)) {
        const TextureState read = texStorage ? TextureState::Storage : TextureState::Sampled;
        switch (pick(texStorage ? 3 : 2)) {
            case 0:
                uses.push_back(use(&tex, kUseColorAttachment, kAccColorRead | kAccColorWrite, true,
                                   TextureState::ColorAttachment, coin(0.3)));
                break;
            case 1: uses.push_back(use(&tex, kShader[pick(3)], kAccShaderRead, false, read)); break;
            default:
                uses.push_back(use(&tex, kUseFragmentShader, kAccShaderRead | kAccShaderWrite, true,
                                   TextureState::Storage));
                break;
        }
    }
    if (uses.empty()) return;
    // What drew: vertices or none, fragments only from vertices, attachments loaded and stored or not.
    uint32_t ran = 0;
    if (coin(0.8)) ran |= kUseVertexInput | kUseVertexShader | (coin(0.75) ? kUseFragmentShader : 0u);
    if (coin(0.8)) ran |= kUseColorAttachment;
    pass(uses, ran);
}

// A native pass: declared uses (appendNativeUses' shape), any of whose stages may run nothing; often none runs.
void Recording::nativePass() {
    std::vector<Use> uses;
    uint32_t declared = 0;
    for (CBuf& b : buf) {
        if (!coin(0.5)) continue;
        static constexpr uint32_t kStages[] = {kUseVertexInput, kUseVertexShader, kUseFragmentShader,
                                               kUseComputeShader, kUseCopy};
        uint32_t stages = 0;
        while (!stages)
            for (uint32_t s : kStages)
                if (coin(0.3)) stages |= s;
        const bool write = coin(0.5);
        uint32_t access = 0;
        if (stages & kUseVertexInput) access |= kAccVertexAttribute | kAccIndex;
        if (stages & (kUseVertexShader | kUseFragmentShader | kUseComputeShader))
            access |= kAccShaderRead | kAccUniform | (write ? kAccShaderWrite : 0u);
        if (stages & kUseCopy) access |= kAccTransferRead | (write ? kAccTransferWrite : 0u);
        uses.push_back(use(&b, stages, access, write));
        declared |= stages;
    }
    if (coin(0.5)) {
        Use u;
        switch (pick(3)) {
            case 0: {
                static constexpr uint32_t kShader[] = {kUseVertexShader, kUseFragmentShader, kUseComputeShader,
                                                       kUseVertexShader | kUseFragmentShader};
                const bool write = texStorage && coin(0.5);
                u = use(&tex, kShader[pick(4)], kAccShaderRead | (write ? kAccShaderWrite : 0u), write,
                        write || texStorage ? TextureState::Storage : TextureState::Sampled);
                break;
            }
            case 1:
                u = use(&tex, kUseColorAttachment, kAccColorRead | (coin(0.7) ? kAccColorWrite : 0u), false,
                        TextureState::ColorAttachment);
                u.write = (u.access & kAccColorWrite) != 0;
                break;
            default: {
                const bool write = coin(0.5);
                u = use(&tex, kUseCopy, kAccTransferRead | (write ? kAccTransferWrite : 0u), write,
                        write ? TextureState::CopyDst : TextureState::CopySrc);
                break;
            }
        }
        uses.push_back(u);
        declared |= u.stages;
    }
    if (uses.empty()) return;
    uint32_t ran = 0;
    if (!coin(0.3))
        for (uint32_t s = declared; s; s &= s - 1)
            if (coin(0.6)) ran |= s & ~(s - 1);
    pass(uses, ran);
}

// A copy or clear (copies only on a copy-queue encoder, and only of buffers there).
void Recording::copy() {
    const int kinds = open->copyOnly ? 2 : 3;
    switch (pick(kinds)) {
        case 0: {
            const int s = pick(2);
            pass({copySourceUse(&buf[s]), copyDestinationUse(&buf[1 - s])}, kUseCopy);
            break;
        }
        case 1: pass({clearUse(&buf[pick(2)])}, kUseClear); break;
        default:
            pass({use(&tex, kUseCopy, kAccTransferRead, false, TextureState::CopySrc),
                  copyDestinationUse(&buf[pick(2)])},
                 kUseCopy);
            break;
    }
}

// writeBuffer or writeTexture, staged (VkDev::addUpload, MtlDev::addUpload): it runs before the open encoder.
void Recording::upload() {
    const int r = pick(open && open->usedTexture ? 2 : 3);  // writeTexture refuses a texture the encoder used
    const Use u = r < 2 ? uploadUse(&buf[r])
                        : use(&tex, kUseCopy, kAccTransferWrite, true, TextureState::CopyDst, true);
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
    uploads.push_back({r, one.intra, ++passes});
}

// The uploads' commands, ahead of the encoder (VkDev::recordUploads; MtlDev::submit's uploads encoder).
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
void Recording::submit() {
    Enc e = std::move(*open);
    open.reset();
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
    uploadBatch = 0;
    uploadSync = {};
}

// The host sees every submission through one of them complete.
void Recording::observe() {
    std::vector<int> later;
    for (int e = 0; e < int(serialOf.size()); ++e)
        if (serialOf[e] > completed) later.push_back(e);
    if (later.empty()) return;
    const int through = later[pick(int(later.size()))];
    completed = serialOf[through];
    sc::Event ev;
    ev.kind = sc::Event::Observe;
    ev.observe.through = through;
    program.events.push_back(ev);
    serialOf.push_back(0);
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

// ---- The model on recordings written by hand: its rules, one each, against what the specifications say -------------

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
int hazards(const sc::Program& p) {
    int n = 0;
    for (const sc::Violation& v : sc::check(p)) n += v.cls == sc::Violation::Hazard;
    return n;
}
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
}

TEST(SyncModel, ASemaphoreWaitCoversLaterSubmissionsOfItsQueue) {
    sc::Program p{sc::Api::Vulkan,
                  {submission(1, {vkWrite(0, Copy, TransferWrite)}), submission(0, {}, {{0, Copy}}),
                   submission(0, {vkRead(0, Copy, TransferRead)})}};
    EXPECT_EQ(hazards(p), 0);
    p.events[1].submission.waits[0].stages = ComputeShader;
    EXPECT_EQ(hazards(p), 1) << "a wait at other stages";
}

TEST(SyncModel, AMetalConsumerBarrierOrdersOnlyEarlierEncoders) {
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
    EXPECT_EQ(hazards(m), 1) << "Metal states no visibility for completion";
}

TEST(SyncModel, ALayoutTransitionIsInNoStage) {
    sc::Barrier t = barrier(sc::Barrier::Pipeline, ComputeShader, ShaderStorageWrite, FragmentShader,
                            ShaderSampledRead);
    t.transition = 0;
    sc::Program p{sc::Api::Vulkan,
                  {submission(0, {vkWrite(0, ComputeShader, ShaderStorageWrite), syncCommand(t),
                                  vkBarrier(FragmentShader, 0, VertexShader, ShaderSampledRead),
                                  vkRead(0, VertexShader, ShaderSampledRead)})}};
    const std::vector<sc::Violation> v = sc::check(p);
    ASSERT_EQ(v.size(), 1u) << "the transition reaches only its own barrier's second scope";
    EXPECT_EQ(v[0].cls, sc::Violation::Transition);
    sc::Barrier t2 = t;
    t2.srcStages = FragmentShader, t2.dstStages = ComputeShader;
    p.events[0].submission.commands = {syncCommand(t), syncCommand(t2), vkRead(0, ComputeShader, ShaderSampledRead)};
    EXPECT_TRUE(sc::check(p).empty()) << "transitions of one queue run in submission order";
}

struct Outcome {
    int hazards = 0, transitions = 0;
    std::string first;  // the first hazard, with its program
};
Outcome judge(const Config& c, uint32_t seed) {
    Recording r(c, seed);
    const sc::Program p = r.run();
    Outcome o;
    for (const sc::Violation& v : sc::check(p)) {
        if (v.cls == sc::Violation::Transition) {
            ++o.transitions;
            continue;
        }
        if (!o.hazards++) o.first = v.what + "\n" + sc::describe(p);
    }
    return o;
}

const Config kConfigs[] = {{sc::Api::Vulkan, false}, {sc::Api::Vulkan, true}, {sc::Api::Metal, false}};
const char* nameOf(const Config& c) {
    return c.api == sc::Api::Metal ? "metal" : c.copyQueue ? "vulkan-copy-queue" : "vulkan";
}
constexpr uint32_t kSeeds = 3000;

TEST(SyncCheck, EveryHazardOfTheDerivationIsOrdered) {
    for (const Config& c : kConfigs) {
        int transitions = 0, programs = 0;
        for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
            const Outcome o = judge(c, seed);
            transitions += o.transitions;
            programs += o.transitions > 0;
            ASSERT_EQ(o.hazards, 0) << nameOf(c) << " seed " << seed << ": " << o.first;
        }
        ::testing::Test::RecordProperty(std::string(nameOf(c)) + "_transition_findings", transitions);
        ::testing::Test::RecordProperty(std::string(nameOf(c)) + "_programs_with_transition_findings", programs);
    }
}

// Each known hole, reinstated, is found within the sweep (on the configurations where it is a hole).
class SyncMutations : public ::testing::TestWithParam<SyncMutation> {};
TEST_P(SyncMutations, AreFound) {
    for (Config c : kConfigs) {
        c.mutation = GetParam();
        for (uint32_t seed = 1; seed <= kSeeds; ++seed)
            if (judge(c, seed).hazards) {
                ::testing::Test::RecordProperty("found_by", std::string(nameOf(c)) + " seed " + std::to_string(seed));
                return;
            }
    }
    ADD_FAILURE() << "no recording shows the hole";
}
std::string mutationName(const ::testing::TestParamInfo<SyncMutation>& i) {
    static const char* names[] = {"None", "SecondReaderUnordered", "DeclaredWriteReplaces", "LateUploadDropped",
                                  "CompletionRetiresWrites", "DeclaredWriteDropsWait", "OwnWriteMasksOtherQueue"};
    return names[int(i.param)];
}
INSTANTIATE_TEST_SUITE_P(Holes, SyncMutations,
                         ::testing::Values(SyncMutation::SecondReaderUnordered, SyncMutation::DeclaredWriteReplaces,
                                           SyncMutation::LateUploadDropped, SyncMutation::CompletionRetiresWrites,
                                           SyncMutation::DeclaredWriteDropsWait,
                                           SyncMutation::OwnWriteMasksOtherQueue),
                         mutationName);

}  // namespace
}  // namespace palladion::rhi::detail
