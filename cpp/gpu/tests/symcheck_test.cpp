// The symbolic checker (sync_model.h) over what the layer records, on each lowering: Vulkan with one queue, Vulkan with
// the transfer queue, Metal.
//
// Scenarios run through the trace device, so what is judged is what the layer's own core and derivation produced: graphs
// recorded, bound and submitted as a frame loop would, cut into lists and segments at random, several frames in flight,
// successive graphs of a frame carrying what the earlier one kept (the carried slot's next first use drawn as a read
// and as a write), shared products produced in one graph and read in others, staged uploads into resident ranges that
// recordings pin, encoder surfaces written, handed off, written again by a retry and reused by later frames, and memory
// a finished frame used given to a later one. The test plays the GPU and completes submissions in order; each
// completion is the host's observation of it.
//
// The harness then lays each submission out as the backend records it (the lowered commands as the model's barriers)
// and each pass as what the GPU does: its declared uses at the stages each runs in, in the model's own stages and
// access types, from the layer's contract (gpu.h): a pass may run nothing (an empty dispatch), a draw may produce no
// fragment, a shader may skip a store; attachments load and store whenever the pass runs; copies, fills and uploads
// touch what they name. Memory is identified by its backend buffer and offset, which the trace device recycles as a
// real allocator does.
//
// Every Mutation of gpu.h reinstates one known hole; each has a hand-written witness here, and the sweep finds each.
#include "palladion/gpu/trace.h"

#include "../src/core.h"
#include "builder.h"
#include "list_heads.h"
#include "random_graph.h"
#include "sync_model.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <random>
#include <set>
#include <string>

namespace palladion::gpu {
namespace {

namespace sc = symcheck;
using namespace testing;
using trace::TraceDevice;

constexpr uint64_t KiB = 1024;

struct Config {
    sc::Api api = sc::Api::Vulkan;
    bool transfer = false;
    Mutation mutation = Mutation::None;
    SyncMode sync = SyncMode::Derived;
};
const Config kVulkan{sc::Api::Vulkan, false}, kVulkanTransfer{sc::Api::Vulkan, true}, kMetal{sc::Api::Metal, false};
const char* nameOf(const Config& c) {
    return c.api == sc::Api::Metal ? "metal" : c.transfer ? "vulkan-transfer-queue" : "vulkan";
}

// ---- The mappings: how a backend encodes a dependency, in the model's bits ----------------------------------------

uint32_t vkStages(uint32_t s) {
    uint32_t v = 0;
    if (s & kStageCompute) v |= sc::vk::ComputeShader;
    if (s & kStageVertex) v |= sc::vk::VertexShader;
    if (s & (kStageFragment | kStageTile)) v |= sc::vk::FragmentShader;
    if (s & kStageColorTarget) v |= sc::vk::ColorAttachmentOutput;
    if (s & kStageDepthTarget) v |= sc::vk::EarlyFragmentTests | sc::vk::LateFragmentTests;
    if (s & kStageCopy) v |= sc::vk::Copy | sc::vk::Clear;  // copies at COPY, fills (vkCmdFillBuffer) at CLEAR
    if (s & kStageIndirect) v |= sc::vk::DrawIndirect;
    if (s & detail::kStageHost) v |= sc::vk::Host;
    return v;
}
uint32_t vkAccess(uint32_t a) {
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
    return v;
}
uint32_t mtlStages(uint32_t s) {
    uint32_t m = 0;
    if (s & kStageCompute) m |= sc::mtl::Dispatch;
    if (s & kStageVertex) m |= sc::mtl::Vertex;
    if (s & (kStageFragment | kStageColorTarget | kStageDepthTarget)) m |= sc::mtl::Fragment;
    if (s & kStageCopy) m |= sc::mtl::Blit;
    if (s & kStageIndirect) m |= sc::mtl::Dispatch | sc::mtl::Vertex;
    if (s & kStageTile) m |= sc::mtl::Tile;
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
        o.budgets.frame = 1024 * KiB, o.budgets.resident = 256 * KiB, o.budgets.derived = 256 * KiB;
        o.budgets.surface = 256 * KiB;
        const DeviceClass cls = c.api == sc::Api::Metal ? DeviceClass::AppleTile : DeviceClass::VulkanCore;
        DeviceFacts facts = trace::factsFor(cls);
        facts.transferQueue = c.transfer;
        if (c.mutation != Mutation::None) setenv("PALLADION_GPU_MUTATIONS", "1", 1);
        t_ = TraceDevice::create(cls, facts, o);
        if (c.mutation != Mutation::None) unsetenv("PALLADION_GPU_MUTATIONS");
    }
    ~Harness() { EXPECT_EQ(t_->badFrees(), 0u) << "the core freed an allocation that was not alive"; }
    Device& d() { return t_->device(); }
    TraceDevice& trace() { return *t_; }

    std::shared_ptr<Frame> admit(std::vector<std::shared_ptr<Surface>> surfaces = {}) {
        Reservation r;
        r.scratch = 16 * KiB, r.stream = 4 * KiB, r.readback = 8 * KiB, r.textures = 16 * KiB, r.surfaces = surfaces;
        Admission a = d().admit(d().frameBudget(), r);
        EXPECT_TRUE(a.frame) << a.what;
        return a.frame;
    }
    // Records every pass of every list (attachments as the uses say), with the stream regions the graph names.
    std::shared_ptr<Recording> record(const std::shared_ptr<Frame>& f, const PassGraph& g, const Bindings& b = {}) {
        for (const SlotDecl& s : g.slots)
            if (s.own == Ownership::FrameLocal && s.kind == SlotKind::Bytes && s.memory == Memory::Stream)
                EXPECT_FALSE(f->stream(s.key, s.bytes).empty());
        auto r = d().record(f, g, b);
        ++graphs_;
        EXPECT_EQ(r->state(), RecordingState::Recording) << r->refusal();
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
                        list->render(p, atts)->end();
                        break;
                    }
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
    // Completes the oldest pending submission: the host observes it.
    bool complete() {
        noteSubmissions();
        const auto pending = t_->pending();
        if (pending.empty()) return false;
        t_->complete(pending.front());
        observed_.push_back({int(order_.size()), pending.front()});
        lastObserved_ = std::max(lastObserved_, pending.front());
        return true;
    }
    void completeAll() {
        while (complete()) {
        }
    }
    std::shared_ptr<ResidentRange> upload(const std::string& label) {
        auto r = d().allocate(d().residentBudget(), 256, label);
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

private:
    void noteSubmissions() {
        for (Serial s : t_->submitted())
            if (s > lastNoted_) order_.push_back(s), lastNoted_ = s;
        // Under the oracle, submit waits for its submission: the host has seen it, and all before it, complete.
        if (cfg_.sync == SyncMode::Oracle)
            for (Serial s = lastObserved_ + 1; s <= t_->device().finished() && s <= lastNoted_; ++s)
                if (std::find(order_.begin(), order_.end(), s) != order_.end())
                    observed_.push_back({int(order_.size()), s}), lastObserved_ = s;
    }
    int resource(uint64_t buffer, uint64_t offset) {
        auto [it, fresh] = resources_.emplace(std::make_pair(buffer, offset), int(resources_.size()) + 1);
        return it->second;
    }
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
};

// The op of one access, at a layer stage bit, in the model's stage and access types. `family`: what a shader reaches it
// as (0 bytes, 1 a sampled or storage texture); a target stage is an attachment, a copy stage a transfer.
void Harness::op(std::vector<sc::Command>& out, int res, uint32_t stage, bool write, uint32_t family, int passId) {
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
            default: break;
        }
        if (stage == kStageColorTarget) c.op.access = write ? sc::vk::ColorAttachmentWrite : sc::vk::ColorAttachmentRead;
        else if (stage == kStageDepthTarget) c.op.access = write ? sc::vk::DepthStencilWrite : sc::vk::DepthStencilRead;
        else if (stage == kStageCopy) c.op.access = write ? sc::vk::TransferWrite : sc::vk::TransferRead;
        else if (stage == kStageIndirect) c.op.access = sc::vk::IndirectCommandRead;
        else c.op.access = write ? sc::vk::ShaderStorageWrite : family ? sc::vk::ShaderSampledRead : sc::vk::ShaderStorageRead;
    }
    out.push_back(c);
}

void Harness::passOps(std::vector<sc::Command>& out, const detail::SegmentRec& seg, uint32_t p, int passId,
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
        const int res = resource(place.buffer, place.offset);
        const uint32_t family = g.slots[u.slot].kind == SlotKind::Texture ? 1 : 0;
        const bool r = u.access != Access::Write, w = u.access != Access::Read;
        // Rule 3's claim, which is the lowering's: a slot whose contents are dead when the graph starts (frame-local and
        // not carried, a product produced here, a surface) is read only where the graph wrote it, so its first writing
        // use does write.
        const SlotDecl& sd = g.slots[u.slot];
        const bool dead = (sd.own == Ownership::FrameLocal && !sd.carried && sd.memory != Memory::Stream) ||
                          (sd.own == Ownership::SharedDerived && sd.produced) || sd.own == Ownership::EncoderSurface;
        const bool firstWrite = w && dead && writtenInGraph_.insert({seg.recording, u.slot}).second;
        bool forced = false;
        for (uint32_t bit = 1; bit <= kStageTile; bit <<= 1) {
            if (!(u.stages & bit)) continue;
            bool runs = ran;
            bool optional = true;  // a shader's access may be skipped
            if (firstWrite && !forced && bit != kStageIndirect) {
                forced = true;
                if (r) op(reads, res, bit, false, family, passId);
                op(writes, res, bit, true, family, passId);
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
            if (r && (!optional || chance(80))) op(reads, res, bit, false, family, passId);
            if (w && bit != kStageIndirect && (!optional || chance(80))) op(writes, res, bit, true, family, passId);
        }
    }
    // Resident memory the recording pinned, read by some of its passes that ran shaders.
    if (ran && (pd.kind == PassKind::Compute || pd.kind == PassKind::Render || pd.kind == PassKind::Native))
        for (uint64_t range : pinned)
            if (chance(40)) {
                const uint32_t stage = pd.kind == PassKind::Render ? (fragments && chance(50) ? kStageFragment : kStageVertex)
                                                                   : kStageCompute;
                if (pd.kind == PassKind::Render && !vertices) continue;
                op(reads, resource(range, 0), stage, false, 0, passId);
            }
    out.insert(out.end(), reads.begin(), reads.end());
    out.insert(out.end(), writes.begin(), writes.end());
    fill_ = false;
}

// The Readback slots whose last write lies in a segment of submission `serial`: what the host reads in that segment's
// hook once it has seen the submission complete.
std::vector<int> Harness::hostReads(Serial serial) {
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

sc::Program Harness::program() {
    noteSubmissions();
    sc::Program p;
    p.api = cfg_.api;
    std::map<Serial, int> eventOf;
    size_t nextObserve = 0;
    int passIds = 0;
    auto barrier = [&](const detail::Barrier& b, std::vector<sc::Command>& out) {
        sc::Command c;
        c.kind = sc::Command::Sync;
        if (cfg_.api == sc::Api::Vulkan) {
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
        sc::Event e;
        e.kind = sc::Event::Submit;
        e.submission.queue = int(rec->queue);
        for (const detail::SubmissionRec::Wait& w : rec->waits)
            e.submission.waits.push_back({eventOf.at(w.serial), vkStages(w.stages)});
        auto& cmds = e.submission.commands;
        auto lay = [&](const std::vector<detail::Command>& list, const detail::SegmentRec* seg) {
            for (const detail::Command& c : list) {
                if (c.kind == detail::Command::BeginEncoder) {
                    sc::Command b;
                    b.kind = sc::Command::BeginEncoder;
                    cmds.push_back(b);
                } else if (c.kind == detail::Command::Barrier) {
                    barrier(c.barrier, cmds);
                } else if (c.kind == detail::Command::Upload) {
                    op(cmds, resource(rec->uploads[c.pass].range, 0), kStageCopy, true, 0, ++passIds);
                } else {
                    passOps(cmds, *seg, c.pass, ++passIds, seg->pinned);
                }
            }
        };
        lay(rec->head, nullptr);
        for (const detail::SegmentRec& seg : rec->segments) {
            for (const auto& list : seg.lists) lay(list, &seg);
            lay(seg.end, &seg);
        }
        eventOf[order_[i]] = int(p.events.size());
        p.events.push_back(std::move(e));
    }
    while (nextObserve < observed_.size()) {
        sc::Event e;
        e.kind = sc::Event::Observe;
        e.observe.through = eventOf.at(observed_[nextObserve].second);
        e.observe.reads = hostReads(observed_[nextObserve].second);
        p.events.push_back(e);
        ++nextObserve;
    }
    return p;
}

// ---- The scenario ---------------------------------------------------------------------------------------------------

// One seed's scenario: frames of successive graphs, products, uploads and surfaces, in a random interleaving of
// recording, submission and completion.
void runScenario(Harness& h, uint32_t seed, bool metal, bool streamIndirect) {
    std::mt19937 rng(seed * 2654435761u + 17);
    auto pick = [&](uint32_t n) { return uint32_t(std::uniform_int_distribution<uint32_t>(0, n - 1)(rng)); };
    auto coin = [&](int percent) { return int(pick(100)) < percent; };
    Device& d = h.d();

    struct Unit {
        std::shared_ptr<Recording> rec;
        uint32_t next = 0;  // its next segment to submit
        std::vector<std::shared_ptr<Recording>> after;  // recordings whose every segment goes first
        // A recording whose kept Readback slot this one carries: its segments settle first (the CPU reads the slot in
        // their hooks; a write of it is refused before then).
        std::shared_ptr<Recording> settledFirst;
    };
    std::vector<Unit> units;
    auto ready = [&](const Unit& u) {
        if (u.next >= u.rec->segments() || u.rec->state() != RecordingState::Recording) return false;
        if (u.settledFirst && u.settledFirst->state() == RecordingState::Submitted) return false;
        for (auto& a : u.after) {
            for (const Unit& o : units)
                if (o.rec == a && o.next < o.rec->segments()) return false;
        }
        return true;
    };
    auto submitSome = [&]() {
        std::vector<size_t> can;
        for (size_t i = 0; i < units.size(); ++i)
            if (ready(units[i])) can.push_back(i);
        if (can.empty()) return false;
        std::shuffle(can.begin(), can.end(), rng);
        std::vector<SegmentRef> refs;
        std::vector<size_t> taken;
        const uint32_t n = 1 + pick(3);
        for (size_t i : can) {
            if (refs.size() >= n) break;
            Unit& u = units[i];
            const uint32_t k = 1 + pick(std::min<uint32_t>(2, u.rec->segments() - u.next));
            for (uint32_t s = 0; s < k; ++s) refs.push_back({u.rec, u.next + s});
            u.next += k;
            taken.push_back(i);
        }
        h.submit(refs);
        return true;
    };
    // Submits and completes until nothing is left to submit (a unit may wait for another's completion).
    auto drain = [&]() {
        for (;;) {
            while (submitSome()) {
            }
            h.completeAll();
            if (!submitSome()) break;
        }
    };
    auto churn = [&]() {
        // Interleave: submit what is ready and complete some of it.
        for (uint32_t i = pick(3); i > 0; --i) submitSome();
        for (uint32_t i = pick(3); i > 0; --i) h.complete();
    };

    // Products: each produced by a graph of its own frame, then read by others.
    struct Prod {
        std::shared_ptr<Product> p;
        std::shared_ptr<Recording> producer;
        uint32_t components = 1;
    };
    std::vector<Prod> products;
    std::vector<std::shared_ptr<Frame>> producerFrames;
    for (uint32_t i = pick(3); i > 0; --i) {
        // One component or two, each written by its own slot (so, often, in different segments).
        const uint32_t components = coin(40) ? 2 : 1;
        std::vector<ComponentDesc> comps(components, ComponentDesc{SlotKind::Bytes, 256, {}, "c"});
        auto p = d.product(d.derivedBudget(), comps, "product " + std::to_string(i));
        GenOptions o;
        o.metal = metal, o.surfaces = false, o.keepSome = false, o.indirectFromStreamOnly = streamIndirect;
        GenSlot made;
        made.role = GenSlot::ProductMade;
        o.required.assign(components, made);
        GenGraph gg = randomGraph(rng, o);
        auto frame = h.admit();
        producerFrames.push_back(frame);
        Bindings b;
        b.slots.resize(gg.graph.slots.size());
        for (uint32_t c = 0; c < components; ++c) b.slots[c] = {p, c, nullptr, 0};
        auto r = h.record(frame, gg.graph, b);
        units.push_back({r, 0, {}, nullptr});
        products.push_back({p, r, components});
        frame->release();
        churn();
    }
    // Uploads, some now and some later.
    std::vector<std::shared_ptr<ResidentRange>> ranges;
    for (uint32_t i = pick(3); i > 0; --i) ranges.push_back(h.upload("range"));
    if (coin(30)) h.flush();

    // Frames, at most two in flight, each of one to three successive graphs.
    const uint32_t frames = 1 + pick(4);
    auto surfaces = h.trace().surfaces(Format::RGBA8Unorm, 8, 8, 2);
    for (uint32_t fi = 0; fi < frames; ++fi) {
        std::shared_ptr<Surface> surface;
        for (auto& s : surfaces)
            if (s->state() == SurfaceState::Free && coin(60)) {
                surface = s;
                break;
            }
        auto frame = h.admit(surface ? std::vector<std::shared_ptr<Surface>>{surface} : std::vector<std::shared_ptr<Surface>>{});
        if (!frame) {
            h.completeAll();
            continue;
        }
        const uint32_t graphs = 1 + pick(3);
        struct KeptKey {
            uint32_t key;
            bool texture, readback;
        };
        std::vector<KeptKey> keptKeys;
        std::set<uint32_t> readbackKeys;  // kept keys whose memory is a Readback slot's
        std::shared_ptr<Recording> previous;
        for (uint32_t gi = 0; gi < graphs; ++gi) {
            GenOptions o;
            o.metal = metal, o.surfaces = false, o.indirectFromStreamOnly = streamIndirect;
            o.firstKey = 100 + gi * 100;
            // Carry some of what the previous graph kept: its first use drawn as a read or a write.
            bool carriesReadback = false;
            for (auto [key, texture, readback] : keptKeys)
                if (coin(70)) {
                    carriesReadback |= readback;
                    GenSlot c;
                    c.role = GenSlot::Carried, c.key = key, c.carriedTexture = texture, c.kept = coin(50);
                    o.required.push_back(c);
                }
            // Products: read one whose producer is recorded.
            std::vector<size_t> reads;
            for (size_t pi = 0; pi < products.size(); ++pi)
                if (coin(40) && products[pi].p->state() != ProductState::Failed) {
                    GenSlot r;
                    r.role = GenSlot::ProductRead;
                    o.required.push_back(r);
                    reads.push_back(pi);
                }
            // The surface, when the frame holds it and it may be written.
            const bool writeSurface = surface && (surface->state() == SurfaceState::Held ||
                                                  (surface->state() == SurfaceState::Finished &&
                                                   surface->finishedBy() <= d.finished())) &&
                                      coin(60);
            if (writeSurface) {
                GenSlot s;
                s.role = GenSlot::Surface;
                o.required.push_back(s);
            }
            GenGraph gg = randomGraph(rng, o);
            Bindings b;
            b.slots.resize(gg.graph.slots.size());
            size_t readIndex = 0;
            std::vector<std::shared_ptr<Recording>> after;
            if (previous) after.push_back(previous);
            for (uint32_t s = 0; s < gg.slots.size(); ++s) {
                if (gg.slots[s].role == GenSlot::ProductRead) {
                    const Prod& pr = products[reads[readIndex++]];
                    b.slots[s] = {pr.p, pick(pr.components), nullptr, 0};
                    after.push_back(pr.producer);
                }
                if (gg.slots[s].role == GenSlot::Surface) b.slots[s] = {nullptr, 0, surface, 0};
            }
            auto r = h.record(frame, gg.graph, b);
            // Pins: some of the uploaded ranges.
            for (auto& range : ranges)
                if (coin(50)) EXPECT_TRUE(r->pin(range).ok());
            units.push_back({r, 0, after, carriesReadback ? previous : nullptr});
            keptKeys.clear();
            for (uint32_t s = 0; s < gg.graph.slots.size(); ++s)
                if (gg.graph.slots[s].kept)
                    keptKeys.push_back({gg.graph.slots[s].key, gg.graph.slots[s].kind == SlotKind::Texture,
                                        gg.graph.slots[s].memory == Memory::Readback ||
                                            (gg.graph.slots[s].carried && readbackKeys.count(gg.graph.slots[s].key))});
            readbackKeys.clear();
            for (const KeptKey& k : keptKeys)
                if (k.readback) readbackKeys.insert(k.key);
            previous = r;
            if (coin(30)) ranges.push_back(h.upload("late range"));
            churn();
            // A retry that writes the surface again waits for the earlier hand-off's completion.
            if (surface && surface->state() == SurfaceState::Finished && coin(50)) {
                drain();
            }
        }
        // The frame loop: everything of the frame submitted; the surface given when it may be, then released.
        frame->release();
        if (coin(50)) {
            drain();
            if (surface && surface->give()) surface->released();
        }
        churn();
    }
    drain();
    for (auto& s : surfaces)
        if (s->state() == SurfaceState::Finished || s->state() == SurfaceState::ConsumerHeld) {
            s->give();
            s->released();
        }
}

std::string firstFindings(const Config& c, uint32_t seed, const sc::Program& p, const std::vector<sc::Violation>& v) {
    std::string s = std::string(nameOf(c)) + " seed " + std::to_string(seed) + ":\n";
    for (size_t i = 0; i < v.size() && i < 5; ++i) s += "  " + v[i].what + "\n";
    s += sc::describe(p);
    return s;
}

constexpr uint32_t kSeeds = 3000;

void sweep(const Config& c, uint32_t seeds = kSeeds) {
    int findings = 0, graphs = 0, hostReads = 0;
    std::string first;
    for (uint32_t seed = 1; seed <= seeds; ++seed) {
        Harness h(c, seed);
        runScenario(h, seed, c.api == sc::Api::Metal, false);
        if (::testing::Test::HasFatalFailure()) return;
        const sc::Program p = h.program();
        const auto v = sc::check(p);
        if (!v.empty() && first.empty()) first = firstFindings(c, seed, p, v);
        findings += int(v.size());
        graphs += h.graphs();
        for (const sc::Event& e : p.events)
            if (e.kind == sc::Event::Observe) hostReads += int(e.observe.reads.size());
    }
    ::testing::Test::RecordProperty("graphs", graphs);
    ::testing::Test::RecordProperty("host-reads", hostReads);
    EXPECT_GT(hostReads, int(seeds)) << "Readback slots read by the host are judged";
    EXPECT_GE(graphs, int(3 * seeds));
    EXPECT_EQ(findings, 0) << first;
}

TEST(SymCheck, EveryHazardIsOrderedOnVulkan) { sweep(kVulkan); }
TEST(SymCheck, EveryHazardIsOrderedOnVulkanWithTheTransferQueue) { sweep(kVulkanTransfer); }
TEST(SymCheck, EveryHazardIsOrderedOnMetal) { sweep(kMetal); }
// The oracle (a full dependency before every pass), the reference the battery compares Derived with, on fewer seeds.
TEST(SymCheck, EveryHazardIsOrderedUnderTheOracle) {
    for (Config c : {kVulkan, kVulkanTransfer, kMetal}) {
        c.sync = SyncMode::Oracle;
        sweep(c, 1000);
    }
}

// ---- The host's reads ----------------------------------------------------------------------------------------------

// The model judges a host read: on Vulkan the write needs a barrier to HOST/HOST_READ before the signal the host saw;
// on Metal the completion is enough (M6). And the lowering emits that barrier at the end of a segment holding a
// Readback slot's last write.
TEST(SymCheckHost, AReadbackIsVisibleToTheHostOnlyThroughItsBarrierOnVulkan) {
    for (bool barrier : {false, true}) {
        sc::Program p;
        sc::Event sub;
        sub.kind = sc::Event::Submit;
        sc::Command w;
        w.kind = sc::Command::Access;
        w.op.resource = 1, w.op.stage = sc::vk::ComputeShader, w.op.access = sc::vk::ShaderStorageWrite, w.op.write = true;
        w.op.pass = 1;
        sub.submission.commands.push_back(w);
        if (barrier) {
            sc::Command b;
            b.kind = sc::Command::Sync;
            b.barrier = {sc::Barrier::Pipeline, sc::vk::ComputeShader, sc::vk::ShaderStorageWrite, sc::vk::Host,
                         sc::vk::HostRead, false};
            sub.submission.commands.push_back(b);
        }
        p.events.push_back(sub);
        sc::Event obs;
        obs.kind = sc::Event::Observe;
        obs.observe.through = 0, obs.observe.reads = {1};
        p.events.push_back(obs);
        EXPECT_EQ(sc::check(p).empty(), barrier) << sc::describe(p);
        p.api = sc::Api::Metal;
        p.events[0].submission.commands.resize(1);
        p.events[0].submission.commands[0].op.stage = sc::mtl::Dispatch;
        EXPECT_TRUE(sc::check(p).empty()) << "M6";
    }
    // Before the host saw the submission complete, nothing makes it visible.
    sc::Program p;
    sc::Event sub;
    sub.kind = sc::Event::Submit;
    sc::Command w;
    w.op.resource = 1, w.op.stage = sc::vk::ComputeShader, w.op.access = sc::vk::ShaderStorageWrite, w.op.write = true;
    sub.submission.commands.push_back(w);
    sc::Event earlier;
    earlier.kind = sc::Event::Submit;
    p.events = {earlier, sub};
    sc::Event obs;
    obs.kind = sc::Event::Observe;
    obs.observe.through = 0, obs.observe.reads = {1};
    p.events.push_back(obs);
    EXPECT_FALSE(sc::check(p).empty());
}

TEST(SymCheckHost, TheLoweringEndsAReadbacksSegmentWithTheHostBarrier) {
    Harness h(kVulkan, 1, true);
    Builder b;
    const uint32_t s = b.scratch(), rb = b.readback();
    b.compute({{s, W, kStageCompute}});
    b.compute({{s, R, kStageCompute}, {rb, W, kStageCompute}});
    auto f = h.admit();
    auto r = h.record(f, b.build());
    h.submit({{r, 0}});
    h.completeAll();
    const sc::Program p = h.program();
    int reads = 0;
    for (const sc::Event& e : p.events)
        if (e.kind == sc::Event::Observe) reads += int(e.observe.reads.size());
    EXPECT_EQ(reads, 1);
    EXPECT_TRUE(sc::check(p).empty()) << sc::describe(p);
    // Without the segment's last barrier (the host one), the read is not made visible.
    sc::Program q = p;
    for (sc::Event& e : q.events)
        if (e.kind == sc::Event::Submit) {
            auto& c = e.submission.commands;
            for (size_t i = c.size(); i-- > 0;)
                if (c[i].kind == sc::Command::Sync && (c[i].barrier.dstStages & sc::vk::Host)) c.erase(c.begin() + long(i));
        }
    EXPECT_FALSE(sc::check(q).empty()) << sc::describe(q);
}

// ---- The mutations ----------------------------------------------------------------------------------------------------

Config mutated(Config c, Mutation m) {
    c.mutation = m;
    return c;
}

// A witness: the scenario has no finding on the unmutated device and at least one on the mutated one (of `kind`, when
// given), with every optional access run.
using Scenario = void (*)(Harness&);
void witness(const Config& c, Mutation m, Scenario scenario, int kind = -1) {
    {
        Harness h(c, 1, true);
        scenario(h);
        const sc::Program p = h.program();
        const auto v = sc::check(p);
        EXPECT_TRUE(v.empty()) << firstFindings(c, 0, p, v);
    }
    Harness h(mutated(c, m), 1, true);
    scenario(h);
    const sc::Program p = h.program();
    const auto v = sc::check(p);
    const bool found = std::any_of(v.begin(), v.end(), [&](const sc::Violation& x) { return kind < 0 || int(x.kind) == kind; });
    EXPECT_TRUE(found) << nameOf(c) << " under " << mutationName(m) << ":\n" << sc::describe(p);
}

// The passes of one list: a write, then its reader.
void inList(Harness& h) {
    Builder b;
    const uint32_t s = b.scratch();
    b.compute({{s, W, kStageCompute}});
    b.compute({{s, R, kStageCompute}});
    auto f = h.admit();
    auto r = h.record(f, b.build());
    h.submit({{r, 0}});
    h.completeAll();
}
// A reader in a later list of the same segment, and one in a later segment submitted on its own.
void earlierList(Harness& h) {
    Builder b;
    const uint32_t s = b.scratch(), t = b.scratch();
    b.compute({{s, W, kStageCompute}, {t, W, kStageCompute}});
    b.render({{s, R, kStageVertex}});
    b.compute({{t, R, kStageCompute}});
    auto f = h.admit();
    auto r = h.record(f, b.lists({1, 2}).segments({2}).build());
    h.submit({{r, 0}});
    h.submit({{r, 1}});
    h.completeAll();
}
// A product made by one frame's graph and read by another's, submitted after it before either completes.
void productRead(Harness& h) {
    auto prod = h.d().product(h.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "c"}}, "witness product");
    Builder pb;
    const uint32_t made = pb.product(true);
    pb.compute({{made, W, kStageCompute}});
    Bindings mb;
    mb.slots = {{prod, 0, nullptr, 0}};
    auto f1 = h.admit();
    auto producer = h.record(f1, pb.build(), mb);
    Builder rb;
    const uint32_t read = rb.product(false), out = rb.scratch();
    rb.compute({{read, R, kStageCompute}, {out, W, kStageCompute}});
    Bindings ab;
    ab.slots = {{prod, 0, nullptr, 0}, {}};
    auto f2 = h.admit();
    auto reader = h.record(f2, rb.build(), ab);
    h.submit({{producer, 0}});
    h.submit({{reader, 0}});
    h.completeAll();
}
// The same, with the producer's completion seen before the reader is recorded.
void productReadAfterCompletion(Harness& h) {
    auto prod = h.d().product(h.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "c"}}, "witness product");
    Builder pb;
    const uint32_t made = pb.product(true);
    pb.compute({{made, W, kStageCompute}});
    Bindings mb;
    mb.slots = {{prod, 0, nullptr, 0}};
    auto f1 = h.admit();
    auto producer = h.record(f1, pb.build(), mb);
    h.submit({{producer, 0}});
    h.completeAll();
    Builder rb;
    const uint32_t read = rb.product(false), out = rb.scratch();
    rb.compute({{read, R, kStageCompute}, {out, W, kStageCompute}});
    Bindings ab;
    ab.slots = {{prod, 0, nullptr, 0}, {}};
    auto f2 = h.admit();
    auto reader = h.record(f2, rb.build(), ab);
    h.submit({{reader, 0}});
    h.completeAll();
}
// A kept slot written then read by one graph; the next graph of the frame carries it and reads it.
void carriedGraphs(Harness& h, Access next) {
    Builder a;
    const uint32_t k = a.scratch(256, 7);
    a.slot(k).kept = true;
    a.compute({{k, W, kStageCompute}});
    a.render({{k, R, kStageFragment}});
    Builder b;
    const uint32_t c = b.scratch(256, 7);
    b.slot(c).carried = true;
    b.compute({{c, next, kStageCompute}});
    auto f = h.admit();
    auto r1 = h.record(f, a.build());
    auto r2 = h.record(f, b.build());
    h.submit({{r1, 0}});
    h.submit({{r2, 0}});
    h.completeAll();
}
void carriedRead(Harness& h) { carriedGraphs(h, R); }
// Its next first use a write, which must follow the earlier graph's read.
void carriedWrite(Harness& h) { carriedGraphs(h, W); }
// A staged upload into a resident range, read by the next submission's graph that pins it.
void uploadRead(Harness& h) {
    auto range = h.upload("witness range");
    Builder b;
    const uint32_t out = b.scratch();
    b.compute({{out, W, kStageCompute}});
    auto f = h.admit();
    auto r = h.record(f, b.build());
    EXPECT_TRUE(r->pin(range).ok());
    h.submit({{r, 0}});
    h.completeAll();
}

constexpr int kRAW = int(sc::Violation::ReadAfterWrite), kWAR = int(sc::Violation::WriteAfterRead);

TEST(SymCheckWitness, InList) {
    witness(kVulkan, Mutation::InList, inList, kRAW);
    witness(kMetal, Mutation::InList, inList, kRAW);
}
TEST(SymCheckWitness, EarlierList) {
    witness(kVulkan, Mutation::EarlierList, earlierList, kRAW);
    witness(kMetal, Mutation::EarlierList, earlierList, kRAW);
}
TEST(SymCheckWitness, Product) {
    witness(kVulkan, Mutation::Product, productRead, kRAW);
    witness(kMetal, Mutation::Product, productRead, kRAW);
}
TEST(SymCheckWitness, CarriedReadAndTheWriteAfterARead) {
    witness(kVulkan, Mutation::Carried, carriedRead, kRAW);
    witness(kMetal, Mutation::Carried, carriedRead, kRAW);
    witness(kVulkan, Mutation::Carried, carriedWrite, kWAR);
    witness(kMetal, Mutation::Carried, carriedWrite, kWAR);
}
TEST(SymCheckWitness, Upload) {
    witness(kVulkan, Mutation::Upload, uploadRead, kRAW);
    witness(kMetal, Mutation::Upload, uploadRead, kRAW);
}
TEST(SymCheckWitness, TransferWait) { witness(kVulkanTransfer, Mutation::TransferWait, uploadRead, kRAW); }
TEST(SymCheckWitness, CompletionAsVisibility) {
    witness(kMetal, Mutation::CompletionAsVisibility, productReadAfterCompletion, kRAW);
}

// ---- Issue #343's structural rule (list_heads.h) ----------------------------------------------------------------------

// Every submission the harness's device made, in order.
std::vector<std::shared_ptr<const detail::SubmissionRec>> submissions(Harness& h) {
    std::vector<std::shared_ptr<const detail::SubmissionRec>> out;
    for (Serial s : h.trace().submitted()) out.push_back(h.trace().submission(s));
    return out;
}

// #343's minimal graph: list 0 [fill S0; copy S0 -> S1], list 1 [copy S0 -> R2; copy S1 -> R3].
void minimal343(Harness& h) {
    Builder b;
    const uint32_t s0 = b.scratch(), s1 = b.scratch(), r2 = b.readback(), r3 = b.readback();
    b.fill(s0), b.copy(s0, s1), b.copy(s0, r2), b.copy(s1, r3);
    auto f = h.admit();
    auto r = h.record(f, b.lists({2}).build());
    h.submit({{r, 0}});
    h.completeAll();
}
// The same over a segment's end, both segments in one submission.
void acrossAnEnd343(Harness& h) {
    Builder b;
    const uint32_t s0 = b.scratch(), s1 = b.scratch(), r1 = b.readback(), r2 = b.readback(), r3 = b.readback();
    b.fill(s0), b.copy(s0, r1), b.copy(s0, s1), b.copy(s0, r2), b.copy(s1, r3);
    auto f = h.admit();
    auto r = h.record(f, b.lists({3}).segments({1}).build());
    h.submit({{r, 0}, {r, 1}});
    h.completeAll();
}
// Uses of what an earlier graph left, each after its list's first command, the earlier graph in the same submission:
// a product's reader and a carried slot's reader and writer.
void seededAfterFirst(Harness& h) {
    auto prod = h.d().product(h.d().derivedBudget(), {{SlotKind::Bytes, 256, {}, "c"}}, "list-heads product");
    Builder pb;
    const uint32_t made = pb.product(true), k = pb.scratch(256, 7);
    pb.slot(k).kept = true;
    pb.compute({{made, W, kStageCompute}, {k, W, kStageCompute}});
    pb.render({{k, R, kStageFragment}});
    Bindings mb;
    mb.slots = {{prod, 0, nullptr, 0}, {}};
    auto f = h.admit();
    auto producer = h.record(f, pb.build(), mb);
    Builder rb;
    const uint32_t read = rb.product(false), out = rb.scratch(), c = rb.scratch(256, 7);
    rb.slot(c).carried = true;
    rb.compute({{out, W, kStageCompute}});
    rb.copy(read, out);
    rb.compute({{c, R, kStageCompute}, {out, W, kStageCompute}});
    rb.compute({{c, W, kStageCompute}});
    Bindings ab;
    ab.slots = {{prod, 0, nullptr, 0}, {}, {}};
    auto reader = h.record(f, rb.build(), ab);
    h.submit({{producer, 0}, {reader, 0}});
    h.completeAll();
}

// The head's exact form: a list whose passes need only what earlier lists wrote, from two sources, records exactly one
// barrier, its first command, with these masks (written out here, not computed by the code under test): a regression
// that kept the head and also lowered each pass's outside dependency again, or lost an access bit, fails here even
// where the placement judge passes.
TEST(ListHeads, AListThatNeedsOnlyOutsideWritesRecordsOneBarrierFirst) {
    Harness h(kVulkan, 1, true);
    Builder b;
    const uint32_t a = b.scratch(), bb = b.scratch(), d = b.scratch(), e = b.scratch();
    b.compute({{a, W, kStageCompute}});   // list 0
    b.fill(bb);
    b.compute({{a, R, kStageCompute}, {d, W, kStageCompute}});  // list 1: no hazard between its two passes
    b.copy(bb, e);
    auto f = h.admit();
    auto r = h.record(f, b.lists({2}).build());
    h.submit({{r, 0}});
    const auto subs = submissions(h);
    ASSERT_EQ(subs.size(), 1u);
    ASSERT_EQ(subs[0]->segments.size(), 1u);
    ASSERT_EQ(subs[0]->segments[0].lists.size(), 2u);
    const std::vector<detail::Command>& list1 = subs[0]->segments[0].lists[1];
    uint32_t barriers = 0;
    for (const detail::Command& c : list1) barriers += c.kind == detail::Command::Barrier;
    EXPECT_EQ(barriers, 1u) << "list 1 records its outside dependencies once";
    ASSERT_FALSE(list1.empty());
    ASSERT_EQ(list1[0].kind, detail::Command::Barrier);
    const detail::Dep want{kStageCompute | kStageCopy, detail::kAccShaderWrite | detail::kAccCopyWrite,
                           kStageCompute | kStageCopy, detail::kAccShaderRead | detail::kAccCopyRead};
    const detail::Dep& got = list1[0].barrier.dep;
    EXPECT_EQ(got.srcStages, want.srcStages);
    EXPECT_EQ(got.srcAccess, want.srcAccess);
    EXPECT_EQ(got.dstStages, want.dstStages);
    EXPECT_EQ(got.dstAccess, want.dstAccess);
    h.completeAll();
}

// The rule over hand-made cases and the checker's random scenarios (frames, carried slots, products, uploads, the
// transfer queue), on the Vulkan lowering. Each hand-made case orders at least one outside use itself.
TEST(ListHeads, NoListOrdersAnOutsideUseAfterItsFirstCommand) {
    for (Scenario scenario : {minimal343, acrossAnEnd343, seededAfterFirst, earlierList, productRead, carriedRead, carriedWrite,
                        uploadRead}) {
        Harness h(kVulkan, 1, true);
        scenario(h);
        const listheads::Report r = listheads::judge(submissions(h));
        EXPECT_TRUE(r.violations.empty()) << r.violations.front();
        if (scenario == minimal343 || scenario == acrossAnEnd343 || scenario == seededAfterFirst)
            EXPECT_GT(r.orderedByListHead + r.violations.size(), 0u) << "a hand-made case orders no outside use itself";
    }
    for (const Config& c : {kVulkan, kVulkanTransfer}) {
        uint64_t hazards = 0, byHead = 0;
        std::string first;
        size_t violations = 0;
        for (uint32_t seed = 1; seed <= 1000; ++seed) {
            Harness h(c, seed);
            runScenario(h, seed, false, false);
            if (::testing::Test::HasFatalFailure()) return;
            const listheads::Report r = listheads::judge(submissions(h));
            hazards += r.outsideHazards, byHead += r.orderedByListHead;
            violations += r.violations.size();
            if (!r.violations.empty() && first.empty()) first = "seed " + std::to_string(seed) + ": " + r.violations.front();
        }
        EXPECT_EQ(violations, 0u) << nameOf(c) << ", first: " << first;
        EXPECT_GT(hazards, 0u) << nameOf(c);
        EXPECT_GT(byHead + violations, 0u) << nameOf(c) << ": no list orders an outside use itself";
    }
}

// The sweep finds each mutation: seeds of the random scenarios have findings on the mutated device (how many is
// recorded as a property of the test, the sweep's detection rate).
void sweepFinds(const Config& c, Mutation m) {
    const Config mc = mutated(c, m);
    int found = 0;
    for (uint32_t seed = 1; seed <= kSeeds; ++seed) {
        Harness h(mc, seed);
        runScenario(h, seed, c.api == sc::Api::Metal, c.api == sc::Api::Metal);
        if (::testing::Test::HasFatalFailure()) return;
        if (!sc::check(h.program()).empty()) ++found;
    }
    ::testing::Test::RecordProperty(std::string(nameOf(c)) + "-" + mutationName(m), found);
    EXPECT_GT(found, 0) << "no seed of " << kSeeds << " finds " << mutationName(m) << " on " << nameOf(c);
}

TEST(SymCheckSweep, FindsEachMutation) {
    for (Mutation m : {Mutation::InList, Mutation::EarlierList, Mutation::Product, Mutation::Carried, Mutation::Upload}) {
        sweepFinds(kVulkan, m);
        sweepFinds(kMetal, m);
    }
    sweepFinds(kVulkanTransfer, Mutation::TransferWait);
    sweepFinds(kMetal, Mutation::CompletionAsVisibility);
}

}  // namespace
}  // namespace palladion::gpu
