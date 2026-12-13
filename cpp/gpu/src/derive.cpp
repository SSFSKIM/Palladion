// The derivation and its lowering (derive.h).
#include "derive.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace palladion::gpu::detail {

uint32_t accessOf(uint32_t stages, bool read, bool write) {
    uint32_t a = 0;
    if (stages & (kStageCompute | kStageVertex | kStageFragment | kStageTile))
        a |= (read ? kAccShaderRead : 0) | (write ? kAccShaderWrite : 0);
    if (stages & kStageColorTarget) a |= (read ? kAccColorRead : 0) | (write ? kAccColorWrite : 0);
    if (stages & kStageDepthTarget) a |= (read ? kAccDepthRead : 0) | (write ? kAccDepthWrite : 0);
    if (stages & kStageCopy) a |= (read ? kAccCopyRead : 0) | (write ? kAccCopyWrite : 0);
    if (stages & kStageIndirect) a |= read ? kAccIndirectRead : 0;
    if (stages & kStageHost) a |= read ? kAccHostRead : 0;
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
    // SCRATCH (release): per origin, the last pass that wrote the slot, and the last that used it (-1: none).
    int32_t lastW[kOrigins] = {-1, -1, -1}, lastA[kOrigins] = {-1, -1, -1};
    void foldLast(int to, int from) {
        if (lastW[from] >= 0) lastW[to] = lastW[from];
        if (lastA[from] >= 0) lastA[to] = lastA[from];
        lastW[from] = lastA[from] = -1;
    }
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
            s.foldLast(kEarlierList, kEarlierEncoder);
            s.foldLast(kEarlierList, kSameEncoder);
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
                        s.foldLast(kEarlierEncoder, kSameEncoder);
                        s.visible.clear();
                    }
                } else {
                    ps.encoder = e;
                }
            }
            ps.firstSeed = uint32_t(d.seeds.size());
            for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i) {
                const UseDecl& u = g.uses[i];
                SlotFacts& f = d.slots[u.slot];
                if (f.firstPass < 0) f.firstPass = int32_t(p), f.firstSegment = int32_t(seg);
                if (f.segments.empty() || f.segments.back() != seg) f.segments.push_back(seg);
                if (u.access == Access::ReadWrite && u.stages == kStageCompute) f.bumpHeader = true;
                if (u.stages == 0) continue;  // a hand-off's use: its reader is outside the queue
                const bool read = u.access != Access::Write, write = u.access != Access::Read;
                const uint32_t access = accessOf(u.stages, read, write);
                SlotState& s = st[u.slot];
                // SCRATCH (release): each part goes after its last source; per use, the union after the last of all.
                Dep useAll;
                int32_t useLast = -1;
                const auto after = [&](int o, int32_t q, const Dep& part) {
                    if (api != Api::Vulkan || q < 0) return;
                    std::vector<AfterPart>& v = d.passes[uint32_t(q)].after;
                    const bool inList = o == kSameEncoder;
                    if (!v.empty() && v.back().dependent == p && v.back().inList == inList) v.back().dep.merge(part);
                    else v.push_back({p, inList, part});
                    useAll.merge(part);
                    useLast = std::max(useLast, q);
                };
                if (write) {
                    for (int o = 0; o < kOrigins; ++o)
                        if (s.group[o].any()) {
                            const Dep part{s.group[o].writeStages | s.group[o].readStages, s.group[o].writeAccess,
                                           u.stages, access};
                            ps.dep[o].merge(part);
                            after(o, s.lastA[o], part);
                        }
                    if (s.seedWrites || s.seedReads)
                        d.seeds.push_back({u.slot, s.seedWrites, s.seedReads, u.stages, access});
                } else if (s.writes() && !s.covers(u.stages, access)) {
                    for (int o = 0; o < kOrigins; ++o)
                        if (s.group[o].writeStages) {
                            const Dep part{s.group[o].writeStages, s.group[o].writeAccess, u.stages, access};
                            ps.dep[o].merge(part);
                            after(o, s.lastW[o], part);
                        }
                    if (s.seedWrites) d.seeds.push_back({u.slot, true, false, u.stages, access});
                    s.addVisible(u.stages, access);
                }
                if (useLast >= 0) {
                    std::vector<AfterPart>& v = d.passes[uint32_t(useLast)].afterLast;
                    const bool inList = d.listOfPass[uint32_t(useLast)] == l;
                    if (!v.empty() && v.back().dependent == p && v.back().inList == inList) v.back().dep.merge(useAll);
                    else v.push_back({p, inList, useAll});
                }
            }
            ps.seedCount = uint32_t(d.seeds.size()) - ps.firstSeed;
            for (uint32_t i = pd.firstUse; i < pd.firstUse + pd.useCount; ++i) {
                const UseDecl& u = g.uses[i];
                if (u.stages == 0) continue;
                const bool read = u.access != Access::Write, write = u.access != Access::Read;
                SlotState& s = st[u.slot];
                s.lastA[kSameEncoder] = int32_t(p);
                if (write) {
                    s.lastW[kSameEncoder] = int32_t(p);
                    s.group[kSameEncoder].writeStages |= u.stages;
                    s.group[kSameEncoder].writeAccess |= accessOf(u.stages, false, true);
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
    // SCRATCH (+iw, +iw-src): image-to-buffer copies, from the graph.
    const auto imageToBuffer = [&](uint32_t p) {
        const PassDecl& pd = g.passes[p];
        if (pd.kind != PassKind::Copy || pd.useCount != 2) return false;
        int src = -1, dst = -1;
        for (uint32_t i = 0; i < 2; ++i) (g.uses[pd.firstUse + i].access == Access::Read ? src : dst) = int(i);
        return src >= 0 && dst >= 0 && g.slots[g.uses[pd.firstUse + uint32_t(src)].slot].kind == SlotKind::Texture &&
               g.slots[g.uses[pd.firstUse + uint32_t(dst)].slot].kind == SlotKind::Bytes;
    };
    for (const ListDecl& ld : g.lists) {
        bool seen = false;
        for (uint32_t p = ld.firstPass; p < ld.firstPass + ld.passCount; ++p) {
            d.passes[p].imageCopyEarlierInList = seen;
            if (!imageToBuffer(p)) continue;
            seen = true;
            for (uint32_t q = p + 1; q < ld.firstPass + ld.passCount; ++q)
                if (g.passes[q].kind == PassKind::Copy || g.passes[q].kind == PassKind::Fill)
                    d.passes[p].imageCopyBeforeTransfer = true;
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

}  // namespace

// ---- SCRATCH: the rule candidates ----------------------------------------------------------------------------------

RuleCandidate ruleCandidate() {
    static const RuleCandidate c = [] {
        const char* v = std::getenv("PALLADION_GPU_RULE_CANDIDATE");
        if (!v || !*v) return RuleCandidate::Head;
        constexpr int kCount = int(RuleCandidate::TodayComputeSrc) + 1;
        for (int i = 0; i < kCount; ++i)
            if (std::strcmp(v, ruleCandidateName(RuleCandidate(i))) == 0) return RuleCandidate(i);
        std::fprintf(stderr, "palladion gpu: PALLADION_GPU_RULE_CANDIDATE='%s' is not a rule candidate; accepted:", v);
        for (int i = 0; i < kCount; ++i) std::fprintf(stderr, " %s", ruleCandidateName(RuleCandidate(i)));
        std::fprintf(stderr, " (unset: head)\n");
        std::fflush(stderr);
        std::_Exit(2);
    }();
    return c;
}

const char* ruleCandidateName(RuleCandidate c) {
    switch (c) {
        case RuleCandidate::Today: return "today";
        case RuleCandidate::Head: return "head";
        case RuleCandidate::Release: return "release";
        case RuleCandidate::ReleaseLast: return "release-last";
        case RuleCandidate::TodayIw: return "today+iw";
        case RuleCandidate::HeadIw: return "head+iw";
        case RuleCandidate::TodayWideDst: return "today+wide-dst";
        case RuleCandidate::TodayWideSrc: return "today+wide-src";
        case RuleCandidate::TodayIwSrc: return "today+iw-src";
        case RuleCandidate::HeadIwSrc: return "head+iw-src";
        case RuleCandidate::TodayComputeSrc: return "today+compute-src";
    }
    return "?";
}

namespace {

bool headForm(RuleCandidate c) {
    return c == RuleCandidate::Head || c == RuleCandidate::HeadIw || c == RuleCandidate::HeadIwSrc;
}
bool releaseForm(RuleCandidate c) { return c == RuleCandidate::Release || c == RuleCandidate::ReleaseLast; }
bool iwForm(RuleCandidate c) { return c == RuleCandidate::TodayIw || c == RuleCandidate::HeadIw; }
bool iwSrcForm(RuleCandidate c) { return c == RuleCandidate::TodayIwSrc || c == RuleCandidate::HeadIwSrc; }

// A Vulkan pipeline barrier of the derivation, widened as the candidate says. `afterImageCopy`: an image-to-buffer copy
// precedes it in its list (+iw-src).
Command vkBarrier(const Dep& dep, bool afterImageCopy) {
    Command c = barrierCommand(Barrier::Pipeline, dep);
    const RuleCandidate rc = ruleCandidate();
    if (rc == RuleCandidate::TodayWideSrc || (iwSrcForm(rc) && afterImageCopy && dep.srcStages == kStageCopy)) {
        c.barrier.dep.srcStages = kStagesAll, c.barrier.dep.srcAccess = kAccDevice;
        c.barrier.wide |= 1;
    }
    if (rc == RuleCandidate::TodayComputeSrc && dep.srcStages == kStageCopy) {
        c.barrier.dep.srcStages |= kStageCompute, c.barrier.dep.srcAccess |= kAccShaderWrite;
        c.barrier.wide |= 4;  // counted as widened; recorded from the dependency's own bits
    }
    if (rc == RuleCandidate::TodayWideDst) {
        c.barrier.dep.dstStages = kStagesAll, c.barrier.dep.dstAccess = kAccDevice;
        c.barrier.wide |= 2;
    }
    return c;
}

// The pass's seeds' part of what lies outside its list (outsideDep without the earlier lists).
Dep seedDep(const Derivation& d, uint32_t p, Mutation mutation, const std::vector<Seed>& seeds) {
    const PassSync& ps = d.passes[p];
    Dep out;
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

}  // namespace

Dep headDep(const Derivation& d, uint32_t p, SyncMode mode, Mutation mutation, const std::vector<Seed>& seeds) {
    if (d.api != Api::Vulkan || mode == SyncMode::Oracle) return {};
    const RuleCandidate rc = ruleCandidate();
    if (headForm(rc)) return outsideDep(d, p, mutation, seeds);
    if (releaseForm(rc)) return seedDep(d, p, mutation, seeds);
    return {};
}

void lowerAfter(std::vector<Command>& out, const Derivation& d, uint32_t p, SyncMode mode, Mutation mutation) {
    if (d.api != Api::Vulkan || mode == SyncMode::Oracle) return;
    const RuleCandidate rc = ruleCandidate();
    const PassSync& ps = d.passes[p];
    if (releaseForm(rc)) {
        Dep a;
        for (const AfterPart& part : rc == RuleCandidate::Release ? ps.after : ps.afterLast) {
            if (mutation == Mutation::InList && part.inList) continue;
            if (mutation == Mutation::EarlierList && !part.inList) continue;
            a.merge(part.dep);
        }
        if (a.any()) out.push_back(vkBarrier(a, false));
    }
    if (iwForm(rc) && ps.imageCopyBeforeTransfer)
        out.push_back(vkBarrier({kStageCopy, kAccCopyWrite, kStageCopy, kAccCopyRead}, false));
}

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

bool outsideAtHead(Api api, SyncMode mode) {
    return api == Api::Vulkan && mode != SyncMode::Oracle && headForm(ruleCandidate());
}

void lowerListHead(std::vector<Command>& out, const PassGraph& g, const Derivation& d, uint32_t list, SyncMode mode,
                   Mutation mutation, const std::vector<Seed>& seeds) {
    const ListDecl& l = g.lists[list];
    Dep head;
    for (uint32_t p = l.firstPass; p < l.firstPass + l.passCount; ++p) head.merge(headDep(d, p, mode, mutation, seeds));
    if (head.any()) out.push_back(vkBarrier(head, false));
}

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
        } else if (ps.encoder != Encoder::None) {
            out.push_back(barrierCommand(Barrier::Consumer, kFullDep, true));
            if (!ps.beginsEncoder) out.push_back(barrierCommand(Barrier::Encoder, kFullDep, true));
        }
    } else {
        Dep same = ps.dep[kSameEncoder], earlierEncoder = ps.dep[kEarlierEncoder];
        if (mutation == Mutation::InList) same = earlierEncoder = {};
        if (outsideAtHead(d.api, mode)) {
            // Vulkan: what lies outside the list is at its head; here only what its own earlier passes did.
            Dep all = same;
            all.merge(earlierEncoder);
            if (all.any()) out.push_back(vkBarrier(all, ps.imageCopyEarlierInList));
        } else if (d.api == Api::Vulkan && releaseForm(ruleCandidate())) {
            // SCRATCH (release): every in-graph dependency is after its last source (lowerAfter), the seeds' at the head.
        } else if (d.api == Api::Vulkan) {
            // SCRATCH (today and its variants): every dependency of the pass merged into one barrier directly before it.
            Dep all = same;
            all.merge(earlierEncoder);
            all.merge(outsideDep(d, p, mutation, seeds));
            if (all.any()) out.push_back(vkBarrier(all, ps.imageCopyEarlierInList));
        } else {
            Dep prior = earlierEncoder;
            prior.merge(outsideDep(d, p, mutation, seeds));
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
    lowerListHead(out, g, d, list, mode, mutation, seeds);
    const ListDecl& l = g.lists[list];
    for (uint32_t p = l.firstPass; p < l.firstPass + l.passCount; ++p) {
        lowerPass(out, d, p, mode, mutation, seeds);
        lowerAfter(out, d, p, mode, mutation);
    }
}

void lowerSegmentEnd(std::vector<Command>& out, const Derivation& d, uint32_t segment, SyncMode mode) {
    if (d.api != Api::Vulkan) return;
    if (mode == SyncMode::Oracle) {
        out.push_back(barrierCommand(Barrier::Pipeline, {kStagesAll, kAccDevice, kStageHost, kAccHostRead}));
    } else if (d.segmentHost[segment].any()) {
        out.push_back(barrierCommand(Barrier::Pipeline, d.segmentHost[segment]));
    }
}

void lowerUploadBatch(std::vector<Command>& out, Api api, SyncMode mode, Mutation mutation) {
    if (mutation == Mutation::Upload && mode != SyncMode::Oracle) return;
    const Dep dep{kStageCopy, kAccCopyWrite, kStagesAll, kAccDevice & ~kAccWrites};
    out.push_back(barrierCommand(api == Api::Vulkan ? Barrier::Pipeline : Barrier::Producer,
                                 mode == SyncMode::Oracle ? kFullDep : dep, mode == SyncMode::Oracle));
}

}  // namespace palladion::gpu::detail
