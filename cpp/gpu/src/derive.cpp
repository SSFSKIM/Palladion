// The derivation and its lowering (derive.h).
#include "derive.h"
#include "palladion/gpu/gpu.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace palladion::gpu::detail {

bool arm(const char* name) {
    static const std::string all = [] {
        const char* e = std::getenv("PALLADION_GPU_ARM");
        if (e && *e) std::fprintf(stderr, "[gpu] measurement arm: %s\n", e);
        return "," + std::string(e ? e : "") + ",";
    }();
    return all.find("," + std::string(name) + ",") != std::string::npos;
}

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

std::shared_ptr<const Derivation> derive(const PassGraph& g, Api api) {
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
    for (uint32_t s = 0; s < g.segments.size(); ++s)
        for (uint32_t l = g.segments[s].firstList; l < g.segments[s].firstList + g.segments[s].listCount; ++l)
            d.segmentOfList[l] = s;

    std::vector<SlotState> st(nSlots);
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
                if (f.firstPass < 0) f.firstPass = int32_t(p), f.firstSegment = int32_t(seg);
                if (f.segments.empty() || f.segments.back() != seg) f.segments.push_back(seg);
                if (u.access == Access::ReadWrite && u.stages == kStageCompute) f.bumpHeader = true;
                if (u.stages == 0) continue;  // a hand-off's use: its reader is outside the queue
                const bool read = u.access != Access::Write, write = u.access != Access::Read;
                const bool structure = g.slots[u.slot].kind == SlotKind::Structure;
                const uint32_t access = accessOf(u.stages, read, write, structure);
                SlotState& s = st[u.slot];
                if (write) {
                    for (int o = 0; o < kOrigins; ++o)
                        if (s.group[o].any())
                            ps.dep[o].merge({s.group[o].writeStages | s.group[o].readStages, s.group[o].writeAccess,
                                             u.stages, access});
                    if (s.seedWrites || s.seedReads)
                        d.seeds.push_back({u.slot, s.seedWrites, s.seedReads, u.stages, access});
                } else if (s.writes() && !s.covers(u.stages, access)) {
                    for (int o = 0; o < kOrigins; ++o)
                        if (s.group[o].writeStages)
                            ps.dep[o].merge({s.group[o].writeStages, s.group[o].writeAccess, u.stages, access});
                    if (s.seedWrites) d.seeds.push_back({u.slot, true, false, u.stages, access});
                    s.addVisible(u.stages, access);
                }
            }
            ps.seedCount = uint32_t(d.seeds.size()) - ps.firstSeed;
            for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i) {
                const UseDecl& u = g.uses[i];
                if (u.stages == 0) continue;
                const bool read = u.access != Access::Write, write = u.access != Access::Read;
                SlotState& s = st[u.slot];
                if (write) {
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
    if (arm("slots") && d->invalid.empty()) {
        // The frame's own device memory: all its slots, against the most that live at one pass (a slot lives from its first
        // use to its last; a kept or carried one all along). And what the dependencies of a pass are made of.
        std::vector<uint64_t> live(g.passes.size() + 1);
        uint64_t sum = 0, structures = 0;
        for (uint32_t i = 0; i < g.slots.size(); ++i) {
            const SlotDecl& sd = g.slots[i];
            if (sd.own != Ownership::FrameLocal || (sd.kind == SlotKind::Bytes && sd.memory != Memory::Scratch) ||
                (sd.kind == SlotKind::Texture && (sd.texture.usage & kTexTransient)))
                continue;
            const uint64_t bytes = sd.kind == SlotKind::Texture ? textureBytes(sd.texture) : sd.bytes;
            uint32_t from = ~0u, to = 0;
            for (uint32_t p = 0; p < g.passes.size(); ++p)
                for (uint32_t u = g.passes[p].firstUse; u < g.passes[p].firstUse + g.passes[p].useCount; ++u)
                    if (g.uses[u].slot == i) from = std::min(from, p), to = p;
            if (from == ~0u) continue;
            if (sd.kept || sd.carried) from = 0, to = uint32_t(g.passes.size()) - 1;
            sum += bytes, structures += sd.kind == SlotKind::Structure ? bytes : 0;
            for (uint32_t p = from; p <= to; ++p) live[p] += bytes;
        }
        uint32_t encoders = 0, inside = 0, before = 0, seeded = 0, kinds[16] = {};
        for (uint32_t p = 0; p < g.passes.size(); ++p) {
            const PassSync& ps = d->passes[p];
            encoders += ps.beginsEncoder, inside += ps.dep[kSameEncoder].any();
            before += ps.dep[kEarlierEncoder].any() || ps.dep[kEarlierList].any();
            seeded += ps.seedCount != 0;
            ++kinds[uint32_t(g.passes[p].kind) & 15];
        }
        std::fprintf(stderr,
                     "[gpu] graph: %zu passes (compute %u, render %u, copy %u, fill %u), %zu lists, %u encoders; passes behind a dependency "
                     "in their encoder %u, on earlier encoders or lists %u, on earlier graphs %u; scratch slots %.1f MB, most at once %.1f MB\n",
                     g.passes.size(), kinds[0], kinds[1], kinds[2], kinds[3], g.lists.size(), encoders, inside, before, seeded,
                     double(sum) / 1e6, double(*std::max_element(live.begin(), live.end())) / 1e6);
    }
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
    static const bool nowiden = arm("nowiden");
    if (!nowiden && transferOnlySource(dep.srcStages)) {
        c.barrier.dep.srcStages |= kStageCompute, c.barrier.dep.srcAccess |= kAccShaderWrite;
        c.barrier.widened = true;
    }
    return c;
}

}  // namespace

void lowerPass(std::vector<Command>& out, const Derivation& d, uint32_t p, SyncMode mode, Mutation mutation,
               const std::vector<Seed>& seeds) {
    static const bool fullsync = arm("fullsync"), fence = arm("fence");
    if (fullsync) mode = SyncMode::Oracle;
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
            if (all.any()) out.push_back(computeSrc(all));
        } else {
            // Metal: what earlier encoders and lists did, before this encoder; what this encoder did, inside it.
            if (fence && earlierEncoder.any()) out.push_back(barrierCommand(Barrier::Fence, earlierEncoder)), earlierEncoder = {};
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
