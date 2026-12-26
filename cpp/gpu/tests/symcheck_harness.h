// The symbolic checker's harness (sync_model.h over what the layer records), shared by symcheck_test.cpp, whose seeded
// scenarios drive it, and lifecycle_test.cpp, whose enumerator does: a trace device the test plays the GPU on, each
// submission laid out as the backend records it, and each pass as what the GPU does (symcheck_test.cpp's header says
// how).
#pragma once

#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "../src/lives.h"
#include "builder.h"
#include "sync_model.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace palladion::gpu::symharness {

namespace sc = symcheck;
using namespace ::palladion::gpu::testing;
using trace::TraceDevice;

constexpr uint64_t KiB = 1024;

struct Config {
    sc::Api api = sc::Api::Vulkan;
    bool transfer = false;
    Mutation mutation = Mutation::None;
    SyncMode sync = SyncMode::Derived;
    // Off: the reclaim step runs only where the test calls Device::reclaim (the enumerator's sequences are replayed
    // exactly, so nothing may run on a thread of the device's own).
    bool reclaimThread = true;
    bool rays = false;
    // Every frame has a share of the queue's memory (gpu.h, "The queue's memory"), so recordings in flight use the same bytes.
    bool queue = false;
    // Slots of one graph share memory (gpu.h, "Slots that share memory").
    bool share = false;
};
inline const Config kVulkan{sc::Api::Vulkan, false}, kVulkanTransfer{sc::Api::Vulkan, true}, kMetal{sc::Api::Metal, false};
inline const char* nameOf(const Config& c) {
    return c.api == sc::Api::Metal ? "metal" : c.transfer ? "vulkan-transfer-queue" : "vulkan";
}

// ---- The mappings: how a backend encodes a dependency, in the model's bits ----------------------------------------

inline uint32_t vkStages(uint32_t s) {
    uint32_t v = 0;
    if (s & kStageCompute) v |= sc::vk::ComputeShader;
    if (s & kStageVertex) v |= sc::vk::VertexShader;
    if (s & (kStageFragment | kStageTile)) v |= sc::vk::FragmentShader;
    if (s & kStageColorTarget) v |= sc::vk::ColorAttachmentOutput;
    if (s & kStageDepthTarget) v |= sc::vk::EarlyFragmentTests | sc::vk::LateFragmentTests;
    if (s & kStageCopy) v |= sc::vk::Copy | sc::vk::Clear;  // copies at COPY, fills (vkCmdFillBuffer) at CLEAR
    if (s & kStageIndirect) v |= sc::vk::DrawIndirect;
    if (s & detail::kStageHost) v |= sc::vk::Host;
    if (s & kStageIndex) v |= sc::vk::IndexInput;
    if (s & kStageStructure) v |= sc::vk::StructureBuild;
    return v;
}
inline uint32_t vkAccess(uint32_t a) {
    uint32_t v = 0;
    if (a & detail::kAccShaderRead) v |= sc::vk::ShaderSampledRead | sc::vk::ShaderStorageRead;
    if (a & detail::kAccShaderWrite) v |= sc::vk::ShaderStorageWrite;
    if (a & detail::kAccColorRead) v |= sc::vk::ColorAttachmentRead;
    if (a & detail::kAccColorWrite) v |= sc::vk::ColorAttachmentWrite;
    if (a & detail::kAccDepthRead) v |= sc::vk::DepthStencilRead;
    if (a & detail::kAccDepthWrite) v |= sc::vk::DepthStencilWrite;
    if (a & detail::kAccCopyRead) v |= sc::vk::TransferRead;
    if (a & detail::kAccCopyWrite) v |= sc::vk::TransferWrite;
    if (a & detail::kAccIndirectRead) v |= sc::vk::IndirectCommandRead;
    if (a & detail::kAccHostRead) v |= sc::vk::HostRead;
    if (a & detail::kAccIndexRead) v |= sc::vk::IndexRead;
    if (a & detail::kAccStructureRead) v |= sc::vk::StructureRead;
    if (a & detail::kAccStructureWrite) v |= sc::vk::StructureWrite;
    return v;
}
inline uint32_t mtlStages(uint32_t s) {
    uint32_t m = 0;
    if (s & kStageCompute) m |= sc::mtl::Dispatch;
    if (s & kStageVertex) m |= sc::mtl::Vertex;
    if (s & (kStageFragment | kStageColorTarget | kStageDepthTarget)) m |= sc::mtl::Fragment;
    if (s & kStageCopy) m |= sc::mtl::Blit;
    if (s & kStageIndirect) m |= sc::mtl::Dispatch | sc::mtl::Vertex;
    if (s & kStageTile) m |= sc::mtl::Tile;
    if (s & kStageIndex) m |= sc::mtl::Vertex;  // the model's M7
    // A build is an encoder's command at a stage of its own (MTLStageAccelerationStructure) in the compute encoder; the
    // model needs only that it is neither the dispatches' nor the copies'.
    if (s & kStageStructure) m |= sc::mtl::StructureBuild;
    return m;
}

// ---- The harness ----------------------------------------------------------------------------------------------------

class Harness {
public:
    Harness(const Config& c, uint32_t seed, bool allRun = false) : cfg_(c), rng_(seed), allRun_(allRun) {
        DeviceOptions o;
        o.mutation = c.mutation;
        o.sync = c.sync;
        o.transferQueue = c.transfer;
        o.reclaimThread = c.reclaimThread;
        o.rays = c.rays;
        o.queueMemory = c.queue, o.shareMemory = c.share;
        o.budgets.frame = 1024 * KiB, o.budgets.resident = 256 * KiB, o.budgets.derived = 256 * KiB;
        o.budgets.surface = 256 * KiB;
        const DeviceClass cls = c.api == sc::Api::Metal ? DeviceClass::AppleTile : DeviceClass::VulkanCore;
        DeviceFacts facts = trace::factsFor(cls);
        facts.transferQueue = c.transfer;
        // The variable as it was is restored: the GPU battery, which runs a witness in its own process
        // (symcheck_witness.h), has it set for its own mutated devices.
        const char* was = std::getenv("PALLADION_GPU_MUTATIONS");
        const std::string before = was ? was : "";
        if (c.mutation != Mutation::None) setenv("PALLADION_GPU_MUTATIONS", "1", 1);
        t_ = TraceDevice::create(cls, facts, o);
        if (c.mutation != Mutation::None) {
            if (was) setenv("PALLADION_GPU_MUTATIONS", before.c_str(), 1);
            else unsetenv("PALLADION_GPU_MUTATIONS");
        }
        // A mutated device refuses indirect arguments a pass wrote (the hang rule); a trace device runs no kernel, so
        // here it records them and the checker judges what the mutation drops on the way to them.
        if (c.mutation != Mutation::None) detail::waiveIndirectHangRule(t_->device());
    }
    ~Harness() {
        t_->completeAll();  // what a case left pending, at a failed assertion: the close's contract (gpu.h, Device)
        EXPECT_EQ(t_->badFrees(), 0u) << "the core freed an allocation that was not alive";
    }
    Device& d() { return t_->device(); }
    bool rays() const { return cfg_.rays; }
    bool queue() const { return cfg_.queue; }
    bool share() const { return cfg_.share; }
    TraceDevice& trace() { return *t_; }

    std::shared_ptr<Frame> admit(std::vector<std::shared_ptr<Surface>> surfaces = {}) {
        Reservation r;
        r.scratch = 16 * KiB, r.stream = 4 * KiB, r.readback = 8 * KiB, r.textures = 16 * KiB, r.surfaces = surfaces;
        if (cfg_.queue) r.queueScratch = r.queueTextures = 16 * KiB;
        Admission a = d().admit(d().frameBudget(), r);
        EXPECT_TRUE(a.frame) << a.what;
        return a.frame;
    }
    // Records every pass of every list (attachments as the uses say), with the stream regions the graph names. A Render
    // pass flagged kPassIndexPinned draws three indices from one of `indexRanges` (each pinned first; ResidentUsage::
    // Index ranges), the pass's index modulo their count.
    std::shared_ptr<Recording> record(const std::shared_ptr<Frame>& f, const PassGraph& g, const Bindings& b = {},
                                      const std::vector<std::shared_ptr<ResidentRange>>& indexRanges = {}) {
        for (const SlotDecl& s : g.slots)
            if (s.own == Ownership::FrameLocal && s.kind == SlotKind::Bytes && s.memory == Memory::Stream)
                EXPECT_FALSE(f->stream(s.key, s.bytes).bytes.empty());
        auto r = d().record(f, g, b);
        ++graphs_;
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        std::vector<Pin> indexPins;
        for (const auto& range : indexRanges) indexPins.push_back(r->pin(range));
        if (!indexRanges.empty() && !indexPipe_) {
            RenderPipelineDesc rp;
            rp.module = trace::module("symcheck indexed", false, true), rp.vertex = "vs", rp.fragment = "fs";
            rp.colors.push_back({Format::RGBA8Unorm});
            indexPipe_ = d().renderPipeline(rp);
        }
        for (uint32_t l = 0; l < g.lists.size() && r->state() == RecordingState::Recording; ++l) {
            List* list = r->list(l);
            for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) {
                const PassDecl& pd = g.passes[p];
                switch (pd.kind) {
                    case PassKind::Compute: list->compute(p)->end(); break;
                    // The checker runs nothing: its Native passes are declared mutation-safe so a mutated Apple
                    // device records them (the hang rule's refusal is core_test's).
                    case PassKind::Native: list->native(p, NativeSafety::MutationSafe)->end(); break;
                    case PassKind::Render: {
                        std::vector<Attachment> atts;
                        for (uint32_t i = 0; i < pd.useCount; ++i) {
                            const UseDecl& u = g.uses[pd.firstUse + i];
                            if (!(u.stages & (kStageColorTarget | kStageDepthTarget))) continue;
                            Attachment a;
                            a.use = i, a.load = u.access != Access::Write, a.store = u.access != Access::Read;
                            atts.push_back(a);
                        }
                        PassEncoder* e = list->render(p, atts);
                        if (e && (pd.flags & kPassIndexPinned) && !indexPins.empty())
                            e->drawIndexed(indexPipe_.get(), nullptr, 0,
                                           IndexSource::pinned(indexPins[p % indexPins.size()]), 3);
                        if (e) e->end();
                        break;
                    }
                    case PassKind::BuildStructures: list->build(p)->end(); break;
                    case PassKind::Copy: list->copy(p, 0, 0, 16); break;
                    case PassKind::Fill: list->fill(p, 0, 16, 0); break;
                    case PassKind::HandOff: list->handOff(p); break;
                    case PassKind::Timestamp: list->timestamp(p); break;
                }
            }
            list->end();
        }
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
        return r;
    }
    Serial submit(std::vector<SegmentRef> refs) {
        const Serial s = d().submit(refs);
        EXPECT_NE(s, 0u);
        for (const SegmentRef& r : refs) EXPECT_NE(r.recording->state(), RecordingState::Refused) << r.recording->refusal();
        noteSubmissions();
        return s;
    }
    // Completes the oldest pending submission (cleanly, or failed with the device's verdict `what`): the host observes
    // it.
    bool complete(bool failed = false, const std::string& what = {}) {
        noteSubmissions();
        const auto pending = t_->pending();
        if (pending.empty()) return false;
        t_->complete(pending.front(), failed, what);
        observed_.push_back({int(order_.size()), pending.front()});
        lastObserved_ = std::max(lastObserved_, pending.front());
        return true;
    }
    void completeAll() {
        while (complete()) {
        }
    }
    std::shared_ptr<ResidentRange> upload(const std::string& label, ResidentUsage usage = ResidentUsage::Bytes) {
        auto r = d().allocate(d().residentBudget(), 256, label, {}, usage);
        auto s = d().stage(r);
        EXPECT_FALSE(s->bytes().empty());
        EXPECT_TRUE(s->commit());
        noteSubmissions();  // the transfer queue's submission is made at once
        return r;
    }
    Serial flush() {
        const Serial s = d().flushUploads();
        noteSubmissions();
        return s;
    }

    sc::Program program();
    std::vector<sc::Violation> check() { return sc::check(program()); }
    int graphs() const { return graphs_; }
    // The resources of every use a laid-out pass declared at kStageIndirect, on either API (Metal's commands record an
    // indirect read as a dispatch's or a vertex stage's, so the program alone cannot name them there).
    const std::set<int>& indirectResources() const { return indirect_; }

    // Notes the submissions made since the last call (a test that calls Device::submit itself calls this after it).
    void noteSubmissions() {
        for (Serial s : t_->submitted())
            if (s > lastNoted_) order_.push_back(s), lastNoted_ = s;
        // Under the oracle, submit waits for its submission: the host has seen it, and all before it, complete.
        if (cfg_.sync == SyncMode::Oracle)
            for (Serial s = lastObserved_ + 1; s <= t_->device().finished() && s <= lastNoted_; ++s)
                if (std::find(order_.begin(), order_.end(), s) != order_.end())
                    observed_.push_back({int(order_.size()), s}), lastObserved_ = s;
    }
private:
    int resource(uint64_t buffer, uint64_t offset) {
        auto [it, fresh] = resources_.emplace(std::make_pair(buffer, offset), int(resources_.size()) + 1);
        return it->second;
    }
    // The parts of slot `s` of a segment that can meet another slot's bytes, each a resource: its units of the layer's
    // alignment, where every slot begins. So two slots that lie over each other in part share some resources and not others.
    std::vector<int> resourcesOf(const detail::SegmentRec& seg, uint32_t s) {
        const SlotDecl& sd = seg.graph->slots[s];
        const uint64_t bytes = sd.kind == SlotKind::Texture ? textureBytes(sd.texture) : sd.bytes;
        std::vector<int> out;
        const bool here = (seg.inQueue && (*seg.inQueue)[s]) || (cfg_.share && sd.own == Ownership::FrameLocal);
        for (uint64_t at = 0; at == 0 || (here && at < bytes); at += 256)
            out.push_back(resource(seg.slotPlace[s].buffer, seg.slotPlace[s].offset + at));
        return out;
    }
    void deaths(std::vector<sc::Command>& out, const detail::SegmentRec& seg, bool dropped, int passId);
    void begins(std::vector<sc::Command>& out, const detail::SegmentRec& seg, const detail::Dep& dep, uint32_t pass, int passId);
    void takenOver(const detail::SegmentRec& seg);
    // Whether texture slot `s` begins in a pass's own barrier (Derivation::begins).
    static bool beginsLater(const detail::SegmentRec& seg, uint32_t s) { return std::ranges::count(seg.derived->begins, s) != 0; }
    bool chance(int percent) { return allRun_ || int(std::uniform_int_distribution<int>(0, 99)(rng_)) < percent; }
    void passOps(std::vector<sc::Command>& out, const detail::SegmentRec& seg, uint32_t pass, int passId,
                 const std::vector<uint64_t>& pinned);
    void op(std::vector<sc::Command>& out, int res, uint32_t stage, bool write, uint32_t family, int passId);
    std::vector<int> hostReads(Serial serial);

    Config cfg_;
    std::mt19937 rng_;
    bool allRun_;
    std::unique_ptr<TraceDevice> t_;
    std::vector<Serial> order_;                     // submissions in the order made
    std::vector<std::pair<int, Serial>> observed_;  // (submissions made before it, serial seen complete)
    Serial lastNoted_ = 0, lastObserved_ = 0;
    std::map<std::pair<uint64_t, uint64_t>, int> resources_;
    int graphs_ = 0;
    bool fill_ = false;  // the pass being laid out is a fill (vkCmdFillBuffer runs at CLEAR)
    std::set<std::pair<uint64_t, uint32_t>> writtenInGraph_;  // (recording, slot) whose first write was laid out
    std::set<int> indirect_;
    std::shared_ptr<Pipeline> indexPipe_;  // the indexed draws' (record)
};

// The op of one access, at a layer stage bit, in the model's stage and access types. `family`: what a shader reaches it
// as (0 bytes, 1 a sampled or storage texture, 2 an acceleration structure); a target stage is an attachment, a copy stage a transfer.
inline void Harness::op(std::vector<sc::Command>& out, int res, uint32_t stage, bool write, uint32_t family, int passId) {
    sc::Command c;
    c.kind = sc::Command::Access;
    c.op.resource = res, c.op.write = write, c.op.pass = passId;
    if (cfg_.api == sc::Api::Metal) {
        c.op.stage = stage == kStageIndirect ? sc::mtl::Dispatch : mtlStages(stage);
    } else {
        switch (stage) {
            case kStageCompute: c.op.stage = sc::vk::ComputeShader; break;
            case kStageVertex: c.op.stage = sc::vk::VertexShader; break;
            case kStageFragment:
            case kStageTile: c.op.stage = sc::vk::FragmentShader; break;
            case kStageColorTarget: c.op.stage = sc::vk::ColorAttachmentOutput; break;
            case kStageDepthTarget: c.op.stage = chance(50) ? sc::vk::EarlyFragmentTests : sc::vk::LateFragmentTests; break;
            case kStageCopy: c.op.stage = fill_ ? sc::vk::Clear : sc::vk::Copy; break;
            case kStageIndirect: c.op.stage = sc::vk::DrawIndirect; break;
            case kStageIndex: c.op.stage = sc::vk::IndexInput; break;
            case kStageStructure: c.op.stage = sc::vk::StructureBuild; break;
            default: break;
        }
        if (stage == kStageColorTarget) c.op.access = write ? sc::vk::ColorAttachmentWrite : sc::vk::ColorAttachmentRead;
        else if (stage == kStageDepthTarget) c.op.access = write ? sc::vk::DepthStencilWrite : sc::vk::DepthStencilRead;
        else if (stage == kStageCopy) c.op.access = write ? sc::vk::TransferWrite : sc::vk::TransferRead;
        else if (stage == kStageIndirect) c.op.access = sc::vk::IndirectCommandRead;
        else if (stage == kStageIndex) c.op.access = sc::vk::IndexRead;
        else if (family == 2 || (stage == kStageStructure && write))  // a build's scratch is written as a structure is
            c.op.access = write ? sc::vk::StructureWrite : sc::vk::StructureRead;
        else c.op.access = write ? sc::vk::ShaderStorageWrite : family ? sc::vk::ShaderSampledRead : sc::vk::ShaderStorageRead;
    }
    out.push_back(c);
}

inline void Harness::passOps(std::vector<sc::Command>& out, const detail::SegmentRec& seg, uint32_t p, int passId,
                      const std::vector<uint64_t>& pinned) {
    const PassGraph& g = *seg.graph;
    const PassDecl& pd = g.passes[p];
    if (pd.kind == PassKind::HandOff || pd.kind == PassKind::Timestamp) return;
    // What ran. A render pass instance always runs its attachments' loads and stores; its draws may run no vertex,
    // and its vertices may produce no fragment. A dispatch or a native pass may run nothing; a shader may skip an
    // access. Copies and fills always run.
    const bool fixed = pd.kind == PassKind::Copy || pd.kind == PassKind::Fill;
    fill_ = pd.kind == PassKind::Fill;
    const bool ran = fixed || chance(85);
    const bool vertices = pd.kind == PassKind::Render ? chance(85) : ran;
    const bool fragments = vertices && chance(75);
    std::vector<sc::Command> reads, writes;
    for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i) {
        const UseDecl& u = g.uses[i];
        const Location& place = seg.slotPlace[u.slot];
        if (!place.buffer) continue;  // memoryless
        const std::vector<int> res = resourcesOf(seg, u.slot);
        const auto access = [&](std::vector<sc::Command>& to, uint32_t bit, bool write, uint32_t as) {
            for (int part : res) op(to, part, bit, write, as, passId);
        };
        if (u.stages & kStageIndirect) indirect_.insert(res.begin(), res.end());
        const uint32_t family = g.slots[u.slot].kind == SlotKind::Texture     ? 1
                                : g.slots[u.slot].kind == SlotKind::Structure ? 2
                                                                              : 0;
        const bool r = u.access != Access::Write, w = u.access != Access::Read;
        // Rule 3's claim, which is the lowering's: a slot whose contents are dead when the graph starts (frame-local and
        // not carried, a product produced here, a surface) is read only where the graph wrote it, so its first writing
        // use does write.
        const SlotDecl& sd = g.slots[u.slot];
        const bool dead = (sd.own == Ownership::FrameLocal && !sd.carried && sd.memory != Memory::Stream) ||
                          (sd.own == Ownership::SharedDerived && sd.produced) || sd.own == Ownership::EncoderSurface;
        const bool firstWrite = w && dead && writtenInGraph_.insert({seg.recording, u.slot}).second;
        bool forced = false;
        for (uint32_t bit = 1; bit <= kStageStructure; bit <<= 1) {
            if (!(u.stages & bit)) continue;
            bool runs = ran;
            bool optional = true;  // a shader's access may be skipped
            if (firstWrite && !forced && bit != kStageIndirect) {
                forced = true;
                if (r) access(reads, bit, false, family);
                access(writes, bit, true, family);
                continue;
            }
            if (bit == kStageColorTarget || bit == kStageDepthTarget) {
                runs = pd.kind == PassKind::Render ? true : ran;  // a render pass instance's loads and stores
                optional = false;
            }
            if (bit == kStageVertex) runs = pd.kind == PassKind::Render ? vertices : ran;
            if (bit == kStageFragment || bit == kStageTile) runs = pd.kind == PassKind::Render ? fragments : ran;
            if (bit == kStageIndirect) runs = pd.kind == PassKind::Render ? vertices : ran, optional = false;
            if (bit == kStageCopy) runs = true, optional = false;
            if (!runs) continue;
            if (r && (!optional || chance(80))) access(reads, bit, false, family);
            if (w && bit != kStageIndirect && (!optional || chance(80))) access(writes, bit, true, family);
        }
    }
    // An indexed draw's fetch of its indices, as the trace device recorded the draw: fixed-function work that runs
    // whenever the pass's draws run vertices, before any of its shaders.
    if (pd.kind == PassKind::Render && (pd.flags & kPassIndexPinned) && vertices)
        for (const TraceDevice::IndexedDraw& x : t_->indexedDraws())
            if (x.recording == seg.recording && x.pass == p)
                op(reads, resource(x.buffer, 0), kStageIndex, false, 0, passId);
    std::vector<uint64_t> held = pinned;
    for (const auto& group : seg.pinnedGroups) held.insert(held.end(), group->begin(), group->end());
    // Resident memory the recording pinned, read by some of its passes that ran shaders.
    if (ran && (pd.kind == PassKind::Compute || pd.kind == PassKind::Render || pd.kind == PassKind::Native))
        for (uint64_t range : held)
            if (chance(40)) {
                const uint32_t stage = pd.kind == PassKind::Render ? (fragments && chance(50) ? kStageFragment : kStageVertex)
                                                                   : kStageCompute;
                if (pd.kind == PassKind::Render && !vertices) continue;
                op(reads, resource(range, 0), stage, false, 0, passId);
            }
    if (ran && (pd.flags & kPassBuildPinned))  // a build's vertices, indices and transforms
        for (uint64_t range : pinned)
            if (chance(40)) op(reads, resource(range, 0), kStageStructure, false, 0, passId);
    out.insert(out.end(), reads.begin(), reads.end());
    out.insert(out.end(), writes.begin(), writes.end());
    fill_ = false;
}

// At the dependency a recording begins to use the queue's memory with, on Vulkan: each of its images there leaves UNDEFINED,
// which writes the image's memory after what the dependency waits for and before what waits for it. So the write stands
// between two of the same dependency (the caller lays the first), and stands alone where the mutation left none.
inline void Harness::deaths(std::vector<sc::Command>& out, const detail::SegmentRec& seg, bool dropped, int passId) {
    if (cfg_.api != sc::Api::Vulkan) return;
    const PassGraph& g = *seg.graph;
    const SegmentDecl& sd = g.segments[seg.segment];
    const uint32_t first = g.lists[sd.firstList].firstPass, last = g.lists[sd.firstList + sd.listCount - 1].firstPass +
                                                                   g.lists[sd.firstList + sd.listCount - 1].passCount;
    std::set<uint32_t> dead;  // of the segment, or of the recording where its segments go together
    for (uint32_t p = 0; p < g.passes.size(); ++p)
        for (uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i) {
            const uint32_t s = g.uses[i].slot;
            if ((*seg.inQueue)[s] && !beginsLater(seg, s) && g.slots[s].kind == SlotKind::Texture && (!g.pieces || (p >= first && p < last)))
                dead.insert(s);
        }
    size_t told = 0;
    for (const TraceDevice::QueueHead& h : t_->queueHeads())
        if (h.recording == seg.recording && h.pass >= first && h.pass < last) told += h.dead.size();
    EXPECT_EQ(told, dead.size()) << "the backend was not told of every image that begins there";
    if (dead.empty()) return;
    fill_ = false;
    for (uint32_t s : dead)
        for (int part : resourcesOf(seg, s)) op(out, part, kStageCopy, true, 1, passId);
    if (dropped) return;
    sc::Command c;
    c.kind = sc::Command::Sync;
    c.barrier.srcStages = c.barrier.dstStages = sc::vk::AllCommands;
    c.barrier.srcAccess = c.barrier.dstAccess = sc::vk::MemoryRead | sc::vk::MemoryWrite;
    out.push_back(c);
}

// The same of the textures that begin in pass `pass`'s barrier, whose memory others of the graph had: behind the barrier's
// first scope and before its second, which is the pass's and not all commands'.
inline void Harness::begins(std::vector<sc::Command>& out, const detail::SegmentRec& seg, const detail::Dep& dep, uint32_t pass, int passId) {
    const detail::PassSync& ps = seg.derived->passes[pass];
    size_t told = 0;
    for (const TraceDevice::QueueHead& h : t_->begins())
        if (h.recording == seg.recording && h.pass == pass) told += h.dead.size();
    EXPECT_EQ(told, ps.beginCount) << "the backend was not told of every texture that begins there";
    if (cfg_.api != sc::Api::Vulkan) return;
    const bool full = dep == detail::kFullDep;
    sc::Command c;
    c.kind = sc::Command::Sync;
    c.barrier.srcStages = full ? sc::vk::AllCommands : vkStages(dep.srcStages);
    c.barrier.srcAccess = full ? sc::vk::MemoryRead | sc::vk::MemoryWrite : vkAccess(dep.srcAccess);
    c.barrier.dstStages = sc::vk::Transition, c.barrier.dstAccess = sc::vk::TransitionWrite;
    if (c.barrier.srcStages) out.push_back(c);
    for (uint32_t i = 0; i < ps.beginCount; ++i)
        for (int part : resourcesOf(seg, seg.derived->begins[ps.firstBegin + i])) {
            sc::Command w;
            w.op.resource = part, w.op.write = true, w.op.pass = passId;
            w.op.stage = sc::vk::Transition, w.op.access = sc::vk::TransitionWrite;
            out.push_back(w);
        }
    c.barrier.srcStages = sc::vk::Transition, c.barrier.srcAccess = sc::vk::TransitionWrite;
    c.barrier.dstStages = full ? sc::vk::AllCommands : vkStages(dep.dstStages);
    c.barrier.dstAccess = full ? sc::vk::MemoryRead | sc::vk::MemoryWrite : vkAccess(dep.dstAccess);
    if (c.barrier.dstStages) out.push_back(c);
}

// A texture whose memory another slot of its graph had before begins behind that one's passes, in a pass's barrier: set up at
// the head of a submission or of the recording, it would be written over before its first use.
inline void Harness::takenOver(const detail::SegmentRec& seg) {
    const PassGraph& g = *seg.graph;
    std::vector<int> first(g.slots.size(), -1), last(g.slots.size(), -1);
    for (uint32_t p = 0; p < g.passes.size(); ++p)
        for (uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i) {
            const uint32_t s = g.uses[i].slot;
            if (first[s] < 0) first[s] = int(p);
            last[s] = int(p);
        }
    std::map<int, int> usedLast;  // resource -> the last pass of the slot that is over soonest there
    for (uint32_t s = 0; s < g.slots.size(); ++s)
        if (last[s] >= 0 && detail::shares(g.slots[s]))
            for (int r : resourcesOf(seg, s)) {
                const auto [it, fresh] = usedLast.emplace(r, last[s]);
                if (!fresh) it->second = std::min(it->second, last[s]);
            }
    for (uint32_t s = 0; s < g.slots.size(); ++s) {
        if (last[s] < 0 || g.slots[s].kind != SlotKind::Texture || !detail::shares(g.slots[s]) || beginsLater(seg, s)) continue;
        for (int r : resourcesOf(seg, s)) EXPECT_GE(usedLast[r], first[s]) << "texture slot " << s << " is set up before another has its memory";
    }
}

// The Readback slots whose last write lies in a segment of submission `serial`: what the host reads in that segment's
// hook once it has seen the submission complete.
inline std::vector<int> Harness::hostReads(Serial serial) {
    std::vector<int> out;
    auto rec = t_->submission(serial);
    if (!rec) return out;
    for (const detail::SegmentRec& seg : rec->segments) {
        const PassGraph& g = *seg.graph;
        for (uint32_t s = 0; s < g.slots.size(); ++s) {
            const SlotDecl& sd = g.slots[s];
            if (sd.own != Ownership::FrameLocal || sd.memory != Memory::Readback || !seg.slotPlace[s].buffer) continue;
            int32_t last = -1;
            for (uint32_t si = 0; si < g.segments.size(); ++si)
                for (uint32_t l = g.segments[si].firstList; l < g.segments[si].firstList + g.segments[si].listCount; ++l)
                    for (uint32_t pi = g.lists[l].firstPass; pi < g.lists[l].firstPass + g.lists[l].passCount; ++pi)
                        for (uint32_t u = 0; u < g.passes[pi].useCount; ++u) {
                            const UseDecl& use = g.uses[g.passes[pi].firstUse + u];
                            if (use.slot == s && use.access != Access::Read) last = int32_t(si);
                        }
            if (last == int32_t(seg.segment)) out.push_back(resource(seg.slotPlace[s].buffer, seg.slotPlace[s].offset));
        }
    }
    return out;
}

inline sc::Program Harness::program() {
    noteSubmissions();
    sc::Program p;
    p.api = cfg_.api;
    std::map<Serial, int> eventOf;
    size_t nextObserve = 0;
    int passIds = 0;
    auto barrier = [&](const detail::Barrier& b, std::vector<sc::Command>& out) {
        sc::Command c;
        c.kind = sc::Command::Sync;
        if (cfg_.api == sc::Api::Vulkan && b.dep == detail::kFullDep) {
            // As the backend records the full dependency (device_vk.cpp, recordBarrier).
            c.barrier.kind = sc::Barrier::Pipeline;
            c.barrier.srcStages = c.barrier.dstStages = sc::vk::AllCommands;
            c.barrier.srcAccess = c.barrier.dstAccess = sc::vk::MemoryRead | sc::vk::MemoryWrite;
        } else if (cfg_.api == sc::Api::Vulkan) {
            c.barrier.kind = sc::Barrier::Pipeline;
            c.barrier.srcStages = vkStages(b.dep.srcStages), c.barrier.dstStages = vkStages(b.dep.dstStages);
            c.barrier.srcAccess = vkAccess(b.dep.srcAccess), c.barrier.dstAccess = vkAccess(b.dep.dstAccess);
        } else {
            c.barrier.kind = b.kind == detail::Barrier::Consumer ? sc::Barrier::Consumer
                             : b.kind == detail::Barrier::Producer ? sc::Barrier::Producer
                                                                   : sc::Barrier::Encoder;
            c.barrier.srcStages = mtlStages(b.dep.srcStages), c.barrier.dstStages = mtlStages(b.dep.dstStages);
            c.barrier.flush = true;  // the layer encodes every barrier with MTL4VisibilityOptionDevice
        }
        if (c.barrier.srcStages && c.barrier.dstStages) out.push_back(c);
    };
    for (size_t i = 0; i < order_.size(); ++i) {
        while (nextObserve < observed_.size() && size_t(observed_[nextObserve].first) <= i) {
            sc::Event e;
            e.kind = sc::Event::Observe;
            e.observe.through = eventOf.at(observed_[nextObserve].second);
            e.observe.reads = hostReads(observed_[nextObserve].second);
            p.events.push_back(e);
            ++nextObserve;
        }
        auto rec = t_->submission(order_[i]);
        // Its record went with a lost device (TraceDevice::lose): it never ran, nor did anything submitted after it.
        if (!rec) break;
        sc::Event e;
        e.kind = sc::Event::Submit;
        e.submission.queue = int(rec->queue);
        for (const detail::SubmissionRec::Wait& w : rec->waits)
            e.submission.waits.push_back({eventOf.at(w.serial), vkStages(w.stages)});
        auto& cmds = e.submission.commands;
        auto lay = [&](const std::vector<detail::Command>& list, const detail::SegmentRec* seg) {
            for (size_t i = 0; i < list.size(); ++i) {
                const detail::Command& c = list[i];
                if (c.kind == detail::Command::BeginEncoder) {
                    sc::Command b;
                    b.kind = sc::Command::BeginEncoder;
                    cmds.push_back(b);
                } else if (c.kind == detail::Command::Barrier) {
                    barrier(c.barrier, cmds);
                    if (c.barrier.queue) deaths(cmds, *seg, c.barrier.dep != detail::kFullDep, ++passIds);
                    size_t next = i;
                    while (c.barrier.begins && list[next].kind != detail::Command::Pass) ++next;
                    if (c.barrier.begins) begins(cmds, *seg, c.barrier.dep, list[next].pass, ++passIds);
                } else if (c.kind == detail::Command::Upload) {
                    op(cmds, resource(rec->uploads[c.pass].range, 0), kStageCopy, true, 0, ++passIds);
                } else {
                    passOps(cmds, *seg, c.pass, ++passIds, seg->pinned);
                }
            }
        };
        lay(rec->head, nullptr);
        for (const detail::SegmentRec& seg : rec->segments) {
            if (cfg_.share && cfg_.api == sc::Api::Vulkan && cfg_.mutation == Mutation::None) takenOver(seg);
            for (const auto& list : seg.lists) lay(list, &seg);
            lay(seg.end, &seg);
        }
        eventOf[order_[i]] = int(p.events.size());
        p.events.push_back(std::move(e));
    }
    while (nextObserve < observed_.size()) {
        if (!eventOf.count(observed_[nextObserve].second)) {  // a submission after a loss: it never ran
            ++nextObserve;
            continue;
        }
        sc::Event e;
        e.kind = sc::Event::Observe;
        e.observe.through = eventOf.at(observed_[nextObserve].second);
        e.observe.reads = hostReads(observed_[nextObserve].second);
        p.events.push_back(e);
        ++nextObserve;
    }
    return p;
}

inline std::string firstFindings(const Config& c, uint32_t seed, const sc::Program& p, const std::vector<sc::Violation>& v) {
    std::string s = std::string(nameOf(c)) + " seed " + std::to_string(seed) + ":\n";
    for (size_t i = 0; i < v.size() && i < 5; ++i) s += "  " + v[i].what + "\n";
    s += sc::describe(p);
    return s;
}

}  // namespace palladion::gpu::symharness
