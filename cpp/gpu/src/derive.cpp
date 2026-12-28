// The derivation and its lowering (derive.h).
#include "derive.h"

#include <algorithm>
#include <array>
#include <utility>

namespace palladion::gpu::detail {

uint32_t accessOf(uint32_t stages, bool read, bool write, bool structure) {
    uint32_t a = 0;
    if (structure) return (read ? kAccStructureRead : 0) | (write ? kAccStructureWrite : 0);
    if (stages & kStageStructure)
        a |= (read ? kAccShaderRead : 0) | (write ? kAccStructureRead | kAccStructureWrite : 0);
    if (stages & (kStageCompute | kStageVertex | kStageFragment | kStageTile))
        a |= (read ? kAccShaderRead : 0) | (write ? kAccShaderWrite : 0);
    if (stages & kStageColorTarget) a |= (read ? kAccColorRead : 0) | (write ? kAccColorWrite : 0);
    if (stages & kStageDepthTarget) a |= (read ? kAccDepthRead : 0) | (write ? kAccDepthWrite : 0);
    if (stages & kStageCopy) a |= (read ? kAccCopyRead : 0) | (write ? kAccCopyWrite : 0);
    if (stages & kStageIndirect) a |= read ? kAccIndirectRead : 0;
    if (stages & kStageHost) a |= read ? kAccHostRead : 0;
    if (stages & kStageIndex) a |= read ? kAccIndexRead : 0;
    return a;
}

namespace {

struct Group {
    uint32_t writeStages = 0, writeAccess = 0, readStages = 0;
    bool any() const { return (writeStages | readStages) != 0; }
    void fold(Group& from) {
        writeStages |= from.writeStages, writeAccess |= from.writeAccess, readStages |= from.readStages;
        from = {};
    }
};

struct SlotState {
    Group group[kOrigins];
    bool seedWrites = false, seedReads = false;
    int32_t lastWrite = -1, lastUse = -1;  // the last passes that wrote and used it (or a slot that had its memory)
    // Coverage: (stages, access) pairs a dependency naming every write so far has reached, in the current scope.
    struct Visible {
        uint32_t stages, access;
    };
    std::vector<Visible> visible;
    bool covers(uint32_t stages, uint32_t access) const {
        for (const Visible& v : visible)
            if ((v.stages & stages) == stages && (v.access & access) == access) return true;
        return false;
    }
    void addVisible(uint32_t stages, uint32_t access) {
        for (Visible& v : visible)
            if (v.stages == stages) {
                v.access |= access;
                return;
            }
        visible.push_back({stages, access});
    }
    bool writes() const {
        return seedWrites || group[0].writeStages || group[1].writeStages || group[2].writeStages;
    }
};

// The barriers recorded last, of one kind. Each is over all memory, and its second half reaches every later command of its
// scope, so it serves every slot whose obligations it names and that nothing has used since: passes that wait on
// different things and follow one another wait once. A pass looks this far back, which bounds the work of a graph.
class Recorded {
public:
    void add(int32_t pass, const Dep& d) {
        if (!d.any()) return;
        last_[next_++ % last_.size()] = {pass, d};
        all_.push_back({pass, d});
    }
    // Whether one of them, recorded after pass `after`, does what `d` asks.
    bool does(const Dep& d, int32_t after) const {
        for (const auto& [pass, r] : last_)
            if (pass > after && !(d.srcStages & ~r.srcStages) && !(d.srcAccess & ~r.srcAccess) && !(d.dstStages & ~r.dstStages) &&
                !(d.dstAccess & ~r.dstAccess))
                return true;
        return false;
    }
    // The same of all of them, for memory that changes hands: its last user may be long past. The latest such pass, or -1.
    int32_t since(const Dep& d, int32_t after) const {
        for (size_t i = all_.size(); i-- > 0 && all_[i].first > after;)
            if (const Dep& r = all_[i].second; !(d.srcStages & ~r.srcStages) && !(d.srcAccess & ~r.srcAccess) &&
                                               !(d.dstStages & ~r.dstStages) && !(d.dstAccess & ~r.dstAccess))
                return all_[i].first;
        return -1;
    }
    void clear() { *this = {}; }

private:
    std::array<std::pair<int32_t, Dep>, 16> last_ = none();
    size_t next_ = 0;
    std::vector<std::pair<int32_t, Dep>> all_;
    static std::array<std::pair<int32_t, Dep>, 16> none() {
        std::array<std::pair<int32_t, Dep>, 16> out;
        out.fill({-1, {}});
        return out;
    }
};

// The encoder a pass is recorded in on Metal, from the public decision (pass_graph.h, encoderUseOf).
Encoder encoderOf(EncoderUse u, bool& shareable) {
    shareable = u == EncoderUse::SharesCompute;
    switch (u) {
        case EncoderUse::OwnRender: return Encoder::Render;
        case EncoderUse::OwnCompute:
        case EncoderUse::SharesCompute: return Encoder::Compute;
        default: return Encoder::None;
    }
}

}  // namespace

std::shared_ptr<const Derivation> derive(const PassGraph& g, Api api, std::span<const std::vector<uint32_t>> earlier) {
    auto out = std::make_shared<Derivation>();
    Derivation& d = *out;
    d.api = api;
    d.invalid = validate(g);
    if (!d.invalid.empty()) return out;
    const uint32_t nSlots = uint32_t(g.slots.size());
    d.passes.resize(g.passes.size());
    d.slots.resize(nSlots);
    d.segmentHost.resize(g.segments.size());
    d.listOfPass.resize(g.passes.size());
    d.segmentOfList.resize(g.lists.size());
    d.step.resize(g.passes.size());
    uint32_t step = 0;
    std::vector<std::pair<int32_t, uint32_t>> begins;  // (the pass whose barrier it is, the slot)
    for (uint32_t s = 0; s < g.segments.size(); ++s)
        for (uint32_t l = g.segments[s].firstList; l < g.segments[s].firstList + g.segments[s].listCount; ++l)
            d.segmentOfList[l] = s;

    std::vector<SlotState> st(nSlots);
    // On Metal an encoder barrier serves what this encoder did, a consumer barrier what came before it, and each reaches its
    // own encoder only. On Vulkan a pass's one barrier serves both, for good.
    Recorded inside, before;
    for (uint32_t s = 0; s < nSlots; ++s) {
        const SlotDecl& sd = g.slots[s];
        if (sd.own == Ownership::FrameLocal && sd.carried) st[s].seedWrites = st[s].seedReads = true;
        // A product read here: its producer's writes. A product produced here: what an earlier, failed production
        // wrote and what its readers read, which may still be in flight (the product is produced again over them).
        if (sd.own == Ownership::SharedDerived) st[s].seedWrites = true, st[s].seedReads = sd.produced;
    }

    for (uint32_t l = 0; l < g.lists.size(); ++l) {
        const uint32_t seg = d.segmentOfList[l];
        // A new list: what the earlier lists left is of an earlier list now. A list is a command buffer of its own, so
        // on Metal it starts with no encoder and no coverage; a Vulkan barrier's scope runs on in submission order.
        for (SlotState& s : st) {
            s.group[kEarlierList].fold(s.group[kSameEncoder]);
            s.group[kEarlierList].fold(s.group[kEarlierEncoder]);
            if (api == Api::Metal) s.visible.clear();
        }
        bool open = false, openShareable = false;
        for (uint32_t p = g.lists[l].firstPass; p < g.lists[l].firstPass + g.lists[l].passCount; ++p) {
            d.listOfPass[p] = l;
            PassSync& ps = d.passes[p];
            const PassDecl& pd = g.passes[p];
            if (api == Api::Metal) {
                bool shareable = false;
                const EncoderUse use = encoderUseOf(g, p, DeviceClass::AppleTile);
                const Encoder e = encoderOf(use, shareable);
                if (e == Encoder::None) {
                    if (use == EncoderUse::EndsEncoder) open = false;
                } else if (!(open && shareable && openShareable)) {
                    ps.beginsEncoder = true;
                    ps.encoder = e;
                    open = true, openShareable = shareable;
                    inside.clear(), before.clear();
                    for (SlotState& s : st) {
                        s.group[kEarlierEncoder].fold(s.group[kSameEncoder]);
                        s.visible.clear();
                    }
                } else {
                    ps.encoder = e;
                }
            }
            ps.firstSeed = uint32_t(d.seeds.size());
            if (pd.flags & kPassBuildPinned) ps.upload = {kStageCopy, kAccCopyWrite, kStageStructure, kAccShaderRead};
            for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i) {
                const UseDecl& u = g.uses[i];
                SlotFacts& f = d.slots[u.slot];
                const bool first = f.firstPass < 0;
                if (first) f.firstPass = int32_t(p), f.firstSegment = int32_t(seg);
                f.lastPass = int32_t(p);
                if (f.segments.empty() || f.segments.back() != seg) f.segments.push_back(seg), f.stages.emplace_back();
                f.stages.back().all |= u.stages;
                if (u.access != Access::Write) f.stages.back().reads |= u.stages;
                if (u.access != Access::Read && (f.writes.empty() || f.writes.back() != p)) f.writes.push_back(p);
                if (u.access == Access::ReadWrite && u.stages == kStageCompute) f.bumpHeader = true;
                if (u.stages == 0) continue;  // a hand-off's use: its reader is outside the queue
                const bool read = u.access != Access::Write, write = u.access != Access::Read;
                const bool structure = g.slots[u.slot].kind == SlotKind::Structure;
                const uint32_t access = accessOf(u.stages, read, write, structure);
                SlotState& s = st[u.slot];
                const bool covered = !write && s.covers(u.stages, access);
                // A copy or fill on Vulkan has its own barrier directly before it: in that place alone #343's rule
                // (computeSrc) has been seen to hold against a driver fault that nobody has explained.
                const bool alone = api == Api::Vulkan && (u.stages & kTransferStages);
                for (int o = 0; o < kOrigins && !covered; ++o) {
                    const Group& left = s.group[o];
                    if (!left.writeStages && !(write && left.readStages)) continue;
                    const Dep need{left.writeStages | (write ? left.readStages : 0), left.writeAccess, u.stages, access};
                    // What came before the encoder is before every barrier recorded in it.
                    const int32_t after = api == Api::Metal && o != kSameEncoder ? -1 : write ? s.lastUse : s.lastWrite;
                    if (alone || !(api == Api::Metal && o != kSameEncoder ? before : inside).does(need, after)) ps.dep[o].merge(need);
                }
                if (write) {
                    if (s.seedWrites || s.seedReads)
                        d.seeds.push_back({u.slot, s.seedWrites, s.seedReads, u.stages, access});
                } else if (s.writes() && !covered) {
                    if (s.seedWrites) d.seeds.push_back({u.slot, true, false, u.stages, access});
                    s.addVisible(u.stages, access);
                }
                if (first && !earlier.empty() && !earlier[u.slot].empty()) {
                    // Memory that others had. What each of them leaves is waited for here, and stays among the slot's own
                    // obligations.
                    const bool texture = api == Api::Vulkan && g.slots[u.slot].kind == SlotKind::Texture;
                    int32_t used = -1, begin = texture ? int32_t(p) : -1;
                    Dep whole[kOrigins], open[kOrigins];
                    for (uint32_t e : earlier[u.slot]) {
                        const SlotState& had = st[e];
                        used = std::max(used, had.lastUse);
                        for (int o = 0; o < kOrigins; ++o) {
                            const Group& left = had.group[o];
                            if (!left.any()) continue;
                            const Dep need{left.writeStages | left.readStages, left.writeAccess, u.stages, access};
                            const bool prior = api == Api::Metal && o != kSameEncoder;
                            whole[o].merge(need);
                            if (alone || (prior ? before : inside).since(need, prior ? -1 : had.lastUse) < 0) open[o].merge(need);
                            s.group[o].writeStages |= left.writeStages, s.group[o].writeAccess |= left.writeAccess;
                            s.group[o].readStages |= left.readStages;
                        }
                    }
                    bool waits = false;
                    for (const Dep& x : open) waits |= x.any();
                    if (texture && !waits) {
                        // A texture begins from nothing in a barrier that waits for all who had its memory: one recorded
                        // since, where one does, else this pass's own.
                        Dep all;
                        for (const Dep& x : whole) all.merge(x);
                        // Not one of an earlier segment: other work may go between the two, and have the memory.
                        const int32_t head = int32_t(g.lists[g.segments[seg].firstList].firstPass);
                        const int32_t at = inside.since(all, std::max(used, head - 1));
                        if (at >= 0) begin = at;
                        else waits = true, std::copy(whole, whole + kOrigins, open);
                    }
                    if (waits)
                        for (int o = 0; o < kOrigins; ++o) ps.dep[o].merge(open[o]);
                    if (begin >= 0) begins.push_back({begin, u.slot});
                }
            }
            ps.seedCount = uint32_t(d.seeds.size()) - ps.firstSeed;
            Dep prior = ps.dep[kEarlierEncoder];
            prior.merge(ps.dep[kEarlierList]);
            if (api == Api::Vulkan) prior.merge(ps.dep[kSameEncoder]);
            step += prior.any() || ps.dep[kSameEncoder].any();
            d.step[p] = step;
            inside.add(int32_t(p), api == Api::Vulkan ? prior : ps.dep[kSameEncoder]);
            if (api == Api::Metal) before.add(int32_t(p), prior);
            for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i) {
                const UseDecl& u = g.uses[i];
                if (u.stages == 0) continue;
                const bool read = u.access != Access::Write, write = u.access != Access::Read;
                SlotState& s = st[u.slot];
                s.lastUse = int32_t(p);
                if (write) {
                    s.lastWrite = int32_t(p);
                    s.group[kSameEncoder].writeStages |= u.stages;
                    s.group[kSameEncoder].writeAccess |=
                        accessOf(u.stages, false, true, g.slots[u.slot].kind == SlotKind::Structure) & kAccWrites;
                    s.visible.clear();  // a new write is visible to no one yet
                    d.slots[u.slot].lastWritePass = int32_t(p);
                    d.slots[u.slot].lastWriteSegment = int32_t(seg);
                }
                if (read) s.group[kSameEncoder].readStages |= u.stages;
            }
        }
        // A segment's end: the host's view of its Readback slots (Vulkan).
        if (api == Api::Vulkan && l == g.segments[seg].firstList + g.segments[seg].listCount - 1) {
            for (uint32_t s = 0; s < nSlots; ++s) {
                const SlotDecl& sd = g.slots[s];
                if (sd.own != Ownership::FrameLocal || sd.kind != SlotKind::Bytes || sd.memory != Memory::Readback ||
                    d.slots[s].lastWriteSegment != int32_t(seg))
                    continue;
                uint32_t w = 0, wa = 0;
                for (const Group& gr : st[s].group) w |= gr.writeStages, wa |= gr.writeAccess;
                d.segmentHost[seg].merge({w, wa, kStageHost, kAccHostRead});
            }
        }
    }
    std::stable_sort(begins.begin(), begins.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& [p, slot] : begins) {
        PassSync& ps = d.passes[size_t(p)];
        if (!ps.beginCount++) ps.firstBegin = uint32_t(d.begins.size());
        d.begins.push_back(slot);
    }
    for (uint32_t s = 0; s < nSlots; ++s) {
        Obligations& f = d.slots[s].final;
        for (const Group& gr : st[s].group)
            f.writeStages |= gr.writeStages, f.writeAccess |= gr.writeAccess, f.readStages |= gr.readStages;
        f.seedWrites = st[s].seedWrites;
        f.seedReads = st[s].seedReads;
    }
    return out;
}

std::shared_ptr<const Derivation> Memo::get(const PassGraph& g, Api api, Hash128* shapeOut) {
    const Hash128 shape = shapeOf(g);
    if (shapeOut) *shapeOut = shape;
    {
        std::lock_guard<std::mutex> lock(m_);
        auto it = map_.find({shape, api});
        if (it != map_.end()) {
            hits_.fetch_add(1, std::memory_order_relaxed);
            return it->second;
        }
    }
    misses_.fetch_add(1, std::memory_order_relaxed);
    std::shared_ptr<const Derivation> d = derive(g, api);
    std::lock_guard<std::mutex> lock(m_);
    return map_.emplace(Key{shape, api}, std::move(d)).first->second;
}

size_t Memo::size() const {
    std::lock_guard<std::mutex> lock(m_);
    return map_.size();
}

void Memo::clear() {
    std::lock_guard<std::mutex> lock(m_);
    map_.clear();
}

Memo& Memo::process() {
    static Memo m;
    return m;
}

// ---------------------------------------------------------------------------------------------------------------------

namespace {

Command barrierCommand(Barrier::Kind kind, const Dep& dep, bool full = false) {
    Command c;
    c.kind = Command::Barrier;
    c.barrier = {kind, dep, full};
    return c;
}

// What pass `p` needs of what lies outside its list: earlier lists of the graph, and the seed (what an earlier graph
// left), resolved; less what the mutation removes.
Dep outsideDep(const Derivation& d, uint32_t p, Mutation mutation, const std::vector<Seed>& seeds) {
    const PassSync& ps = d.passes[p];
    Dep out = mutation == Mutation::EarlierList ? Dep{} : ps.dep[kEarlierList];
    for (uint32_t i = ps.firstSeed; i < ps.firstSeed + ps.seedCount; ++i) {
        const SeedRef& r = d.seeds[i];
        const Seed& s = seeds[r.slot];
        if (mutation == Mutation::Product && s.product) continue;
        if (mutation == Mutation::Carried && !s.product) continue;
        if (mutation == Mutation::CompletionAsVisibility && s.writerSeen) continue;
        const uint32_t src = (r.writes ? s.obligations.writeStages : 0) | (r.reads ? s.obligations.readStages : 0);
        out.merge({src, r.writes ? s.obligations.writeAccess : 0, r.dstStages, r.dstAccess});
    }
    return out;
}

// Issue #343's rule, a device rule on its evidence (Vulkan under Derived; the one place it is made): a derived barrier
// whose source names transfer stages alone (kTransferStages, derive.h) gains the compute stage, with shader-write
// access.
// - Valid by the specification on every driver: a wider source scope only orders more.
// - Why it exists: on two NVIDIA driver branches, 570.211.01 and 615.71.10, a copy read stale bytes behind a barrier
//   whose source named only transfer stages. COPY alone read wrong (VkCopyOrder's base and ImageWriter rows), and so did
//   ALL_TRANSFER (BBarrierAllTransfer on 615; ImageWriterAllTransfer and IWOneCopyBetweenAllTransfer on both): widening
//   within the transfer stages does not help. A source that also named another stage read right (BBarrierSourceWidened,
//   ImageWriterWideSrc and IWOneCopyBetweenWideSrc with all commands; on 570, graphs whose barriers carried compute and
//   copy in the source). Under this rule the fresh window, seeds 1..1024 (6,144 graphs), read clean on both, validated:
//   runs 20261213-110158-c12-n2-l40s-candidates-f144e06-2266 (570.211.01) and
//   20261213-110158-c12-n2-l4-candidates-3933eb2-2267 (615.71.10).
// - Untested: BLIT, RESOLVE and CLEAR-alone sources were never run on any driver; the layer records none.
// - A read-only source (a copy's read before a later write) is widened too, as in those runs.
// No barrier is added and none moves. Metal, the Oracle, the upload batch's barrier and a segment's host barrier are not
// derived here and are unchanged.
Command computeSrc(const Dep& dep) {
    Command c = barrierCommand(Barrier::Pipeline, dep);
    if (transferOnlySource(dep.srcStages)) {
        c.barrier.dep.srcStages |= kStageCompute, c.barrier.dep.srcAccess |= kAccShaderWrite;
        c.barrier.widened = true;
    }
    return c;
}

}  // namespace

void lowerPass(std::vector<Command>& out, const Derivation& d, uint32_t p, SyncMode mode, Mutation mutation,
               const std::vector<Seed>& seeds) {
    const PassSync& ps = d.passes[p];
    if (ps.beginsEncoder) {
        Command c;
        c.kind = Command::BeginEncoder;
        c.encoder = ps.encoder;
        out.push_back(c);
    }
    if (mode == SyncMode::Oracle) {
        if (d.api == Api::Vulkan) {
            out.push_back(barrierCommand(Barrier::Pipeline, kFullDep, true));
            out.back().barrier.begins = ps.beginCount != 0;
        } else if (ps.encoder != Encoder::None) {
            out.push_back(barrierCommand(Barrier::Consumer, kFullDep, true));
            if (!ps.beginsEncoder) out.push_back(barrierCommand(Barrier::Encoder, kFullDep, true));
        }
    } else {
        Dep same = ps.dep[kSameEncoder], earlierEncoder = ps.dep[kEarlierEncoder];
        if (mutation == Mutation::InList) same = earlierEncoder = {};
        Dep outside = outsideDep(d, p, mutation, seeds);
        if (mutation != Mutation::Upload) outside.merge(ps.upload);
        if (d.api == Api::Vulkan) {
            // Vulkan: every dependency of the pass, inside its list and outside it, merged into one barrier before it.
            Dep all = same;
            all.merge(earlierEncoder);
            all.merge(outside);
            if (all.any() || ps.beginCount) {
                out.push_back(computeSrc(all));
                out.back().barrier.begins = ps.beginCount != 0;
            }
        } else {
            // Metal: what earlier encoders and lists did, before this encoder; what this encoder did, inside it.
            Dep prior = earlierEncoder;
            prior.merge(outside);
            if (prior.any()) out.push_back(barrierCommand(Barrier::Consumer, prior));
            if (same.any()) out.push_back(barrierCommand(Barrier::Encoder, same));
        }
    }
    Command c;
    c.kind = Command::Pass;
    c.pass = p;
    out.push_back(c);
}

void lowerQueueHead(std::vector<Command>& out, size_t from, Api api, Mutation mutation) {
    const Barrier::Kind kind = api == Api::Vulkan ? Barrier::Pipeline : Barrier::Consumer;
    const bool dropped = mutation == Mutation::QueueMemory;
    const auto own = [&](const Command& c) { return c.kind == Command::Barrier && c.barrier.kind == kind && !c.barrier.full; };
    bool begins = false;  // the pass's own textures begin in the one that takes its place
    if (!dropped) {
        for (size_t i = from; i < out.size(); ++i) begins |= own(out[i]) && out[i].barrier.begins;
        out.erase(std::remove_if(out.begin() + std::ptrdiff_t(from), out.end(), own), out.end());
    }
    size_t at = from;
    while (at < out.size() && out[at].kind == Command::BeginEncoder) ++at;
    Command c = barrierCommand(kind, dropped ? Dep{} : kFullDep);
    c.barrier.queue = true, c.barrier.begins = begins;
    out.insert(out.begin() + std::ptrdiff_t(at), c);
}

void lowerList(std::vector<Command>& out, const PassGraph& g, const Derivation& d, uint32_t list, SyncMode mode,
               Mutation mutation, const std::vector<Seed>& seeds) {
    const ListDecl& l = g.lists[list];
    for (uint32_t p = l.firstPass; p < l.firstPass + l.passCount; ++p) lowerPass(out, d, p, mode, mutation, seeds);
}

void lowerSegmentEnd(std::vector<Command>& out, const Derivation& d, uint32_t segment, SyncMode mode) {
    if (d.api != Api::Vulkan) return;
    if (mode == SyncMode::Oracle) {
        out.push_back(barrierCommand(Barrier::Pipeline, {kStagesAll, kAccDevice, kStageHost, kAccHostRead}));
    } else if (d.segmentHost[segment].any()) {
        out.push_back(barrierCommand(Barrier::Pipeline, d.segmentHost[segment]));
    }
}

void lowerUploadBatch(std::vector<Command>& out, Api api, SyncMode mode, Mutation mutation, bool index) {
    if (mutation == Mutation::Upload && mode != SyncMode::Oracle) return;
    Dep dep{kStageCopy, kAccCopyWrite, kStagesAll, kAccDevice & ~kAccWrites};
    // An index fetch is no shader stage's read: on Vulkan it runs at INDEX_INPUT, logically before the vertex shader, so
    // a destination naming the shader stages does not reach it. Only an Index range's copy names it, so every other
    // upload's dependency is unchanged. (The Oracle's full dependency reaches it on both APIs: ALL_COMMANDS on Vulkan,
    // the vertex stage on Metal.)
    if (index) dep.dstStages |= kStageIndex, dep.dstAccess |= kAccIndexRead;
    out.push_back(barrierCommand(api == Api::Vulkan ? Barrier::Pipeline : Barrier::Producer,
                                 mode == SyncMode::Oracle ? kFullDep : dep, mode == SyncMode::Oracle));
}

}  // namespace palladion::gpu::detail
