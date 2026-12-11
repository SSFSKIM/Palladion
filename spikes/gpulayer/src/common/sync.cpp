// Derived synchronisation (sync.h).
#include "sync.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace palladion::gpu::detail {

bool Obligations::covers(uint32_t stages, uint32_t access) const {
    for (uint8_t i = 0; i < visibleCount; ++i)
        if ((visible[i].stages & stages) == stages && (visible[i].access & access) == access) return true;
    return false;
}

void Obligations::addVisible(uint32_t stages, uint32_t access) {
    for (uint8_t i = 0; i < visibleCount; ++i)
        if (visible[i].stages == stages) {
            visible[i].access |= access;
            return;
        }
    if (visibleCount < 4) {
        visible[visibleCount++] = {stages, access};
        return;
    }
    // Full: forget the oldest (a later use then gets a dependency it may not need: conservative).
    std::rotate(visible, visible + 1, visible + 4);
    visible[3] = {stages, access};
}

uint32_t accessFor(uint32_t stages, bool read, bool write) {
    uint32_t a = 0;
    if (stages & (kStageCompute | kStageVertex | kStageFragment)) a |= (read ? kAccShaderRead : 0) | (write ? kAccShaderWrite : 0);
    if (stages & kStageColorTarget) a |= (read ? kAccColorRead : 0) | (write ? kAccColorWrite : 0);
    if (stages & kStageDepthTarget) a |= (read ? kAccDepthRead : 0) | (write ? kAccDepthWrite : 0);
    if (stages & kStageCopy) a |= (read ? kAccCopyRead : 0) | (write ? kAccCopyWrite : 0);
    if (stages & kStageIndirect) a |= read ? kAccIndirect : 0;
    if (stages & kUseHost) a |= read ? kAccHostRead : 0;
    return a;
}

void mergeUses(std::span<const Use> uses, std::vector<UseRec>& out, ResourceSync* (*resOf)(const Use&)) {
    out.clear();
    for (const Use& u : uses) {
        ResourceSync* r = resOf(u);
        if (!r) continue;
        const bool read = u.access == Access::Read || u.access == Access::ReadWrite;
        const bool write = u.access != Access::Read;
        const Ownership own = u.region ? u.region->ownership : u.texture ? u.texture->ownership : Ownership::Tracked;
        UseRec rec{r, u.stages, accessFor(u.stages, read, write), write, u.access == Access::Overwrite, own};
        auto it = std::find_if(out.begin(), out.end(), [&](const UseRec& x) { return x.res == r; });
        if (it == out.end()) {
            out.push_back(rec);
        } else {
            it->stages |= rec.stages;
            it->access |= rec.access;
            it->overwrite = it->overwrite && rec.overwrite;  // overwrite only if every use of it in the pass is one
            it->write |= rec.write;
        }
    }
}

namespace {

// What a use needs of obligations `o`, and the use recorded into them.
Dep consume(Obligations& o, const UseRec& u) {
    Dep d;
    if (u.write) {
        if (o.writeStages | o.readStages) d = {o.writeStages | o.readStages, o.writeAccess, u.stages, u.access};
    } else if (o.writeStages && !o.covers(u.stages, u.access)) {
        d = {o.writeStages, o.writeAccess, u.stages, u.access};
        o.addVisible(u.stages, u.access);
    }
    return d;
}

void produce(Obligations& o, const UseRec& u) {
    const uint32_t reads = u.access & ~kAccWrites;
    if (u.write) {
        o.writeStages |= u.stages;
        o.writeAccess |= u.access & kAccWrites;
        o.visibleCount = 0;  // a new write is visible to no one yet
    }
    if (reads) o.readStages |= u.stages;
}

constexpr Dep kFull{kUseAllStages, kAccAll & ~kAccHostRead, kUseAllStages, kAccAll & ~kAccHostRead};

}  // namespace

bool ShapeMemo::find(uint32_t node, const std::vector<uint32_t>& key, uint32_t& child, Dep& dep) const {
    std::lock_guard<std::mutex> g(m_);
    for (const Edge& e : nodes_[node])
        if (e.key == key) {
            child = e.child;
            dep = e.dep;
            return true;
        }
    return false;
}

uint32_t ShapeMemo::insert(uint32_t node, const std::vector<uint32_t>& key, const Dep& dep) {
    std::lock_guard<std::mutex> g(m_);
    for (const Edge& e : nodes_[node])
        if (e.key == key) return e.child;
    const uint32_t child = uint32_t(nodes_.size());
    nodes_.emplace_back();
    nodes_[node].push_back({key, dep, child});
    return child;
}

size_t ShapeMemo::edges() const {
    std::lock_guard<std::mutex> g(m_);
    return nodes_.size() - 1;
}

ShapeMemo& defaultMemo(SyncMode mode) {
    static ShapeMemo memos[8];
    return memos[size_t(mode) % 8];
}

void ListSync::release() {
    for (Local& l : locals_)
        if (l.pinned) {
            l.res->pins.fetch_sub(1, std::memory_order_acq_rel);
            l.pinned = false;
        }
}

void ListSync::reset(SyncMode mode) {
    release();
    mode_ = mode;
    memo_ = &defaultMemo(mode);
    node_ = 0;
    offTrie_ = false;
    locals_.clear();
    passes_ = 0;
}

ListSync::Local& ListSync::local(ResourceSync* r, bool& fresh, uint32_t& ordinal) {
    for (size_t i = 0; i < locals_.size(); ++i)
        if (locals_[i].res == r) {
            fresh = false;
            ordinal = uint32_t(i);
            return locals_[i];
        }
    fresh = true;
    ordinal = uint32_t(locals_.size());
    locals_.push_back({});
    locals_.back().res = r;
    return locals_.back();
}

Dep ListSync::pass(std::span<const UseRec> uses) {
    const bool first = passes_++ == 0;
    // The pass's key in the memo, and its locals (made on first use, pinned when resident or shared).
    key_.clear();
    struct Hit {
        uint32_t index;  // into locals_ (which a later use of the pass may grow: no pointers)
        bool fresh;
    };
    Hit hits[64];
    size_t n = 0;
    std::vector<Hit> more;
    for (const UseRec& u : uses) {
        bool fresh = false;
        uint32_t ordinal = 0;
        Local& l = local(u.res, fresh, ordinal);
        if (fresh) {
            l.first = u;
            if (u.own == Ownership::Resident || u.own == Ownership::SharedDerived) {
                u.res->pins.fetch_add(1, std::memory_order_acq_rel);
                l.pinned = true;
            }
        }
        key_.insert(key_.end(), {ordinal, u.stages, u.access, uint32_t(u.write) | uint32_t(u.overwrite) << 1, uint32_t(u.own)});
        if (n < 64) hits[n++] = {ordinal, fresh};
        else more.push_back({ordinal, fresh});
    }
    auto at = [&](size_t i) -> Hit& { return i < 64 ? hits[i] : more[i - 64]; };
    // The barrier: from the memo when the list's shape so far is known, else derived from the locals.
    Dep dep;
    uint32_t child = 0;
    const bool known = !offTrie_ && memo_ && memo_->find(node_, key_, child, dep);
    if (memo_) memo_->count(known);
    if (!known || std::getenv("PGL_SYNC_CHECK")) {
        Dep fresh;
        for (size_t i = 0; i < uses.size(); ++i)
            if (!at(i).fresh) fresh.merge(consume(locals_[at(i).index].o, uses[i]));
        if (known && (fresh.srcStages != dep.srcStages || fresh.dstStages != dep.dstStages ||
                      fresh.srcAccess != dep.srcAccess || fresh.dstAccess != dep.dstAccess))
            std::fprintf(stderr, "gpu: sync check: the memo's barrier differs from the derivation's at pass %llu\n",
                         (unsigned long long)passes_);
        if (!known) dep = fresh;
    }
    if (!known && memo_ && !offTrie_) {
        node_ = memo_->insert(node_, key_, dep);
    } else if (known) {
        node_ = child;
    }
    // A barrier is global: every earlier write of its source stages and accesses is now visible to its destination.
    if (dep.any())
        for (Local& l : locals_)
            if (l.o.writeStages && (l.o.writeStages & ~dep.srcStages) == 0 && (l.o.writeAccess & ~dep.srcAccess) == 0)
                l.o.addVisible(dep.dstStages, dep.dstAccess);
    for (size_t i = 0; i < uses.size(); ++i) {
        Local& l = locals_[at(i).index];
        produce(l.o, uses[i]);
        l.read |= (uses[i].access & ~kAccWrites) != 0;
        l.wrote |= uses[i].write;
    }
    switch (mode_) {
        case SyncMode::Oracle: return first ? Dep{} : kFull;  // the join covers the first pass
        case SyncMode::DropPassBarriers: return {};
        default: return dep;
    }
}

Dep ListSync::join(SubmitSerial completed) {
    if (mode_ == SyncMode::Oracle) return kFull;
    Dep dep;
    for (const Local& l : locals_) {
        const ResourceSync& r = *l.res;
        // Frame memory whose slot was just acquired: the frame that last used it completed and its contents are dead
        // (FrameSlot::acquire), so nothing is owed. Otherwise (the same frame's earlier list) the rules below apply.
        if (l.first.own == Ownership::FrameLocal && r.dead.load(std::memory_order_acquire)) continue;
        const Obligations& g = r.global;
        const bool writesDone = r.writeSerial <= completed;
        const bool readsDone = r.readSerial <= completed;
        const bool owesWrites = g.writeStages != 0;
        const bool owesReads = g.readStages != 0 && !readsDone;  // reads only order later writes; completion retires them
        bool need = false;
        if (l.first.write && l.first.overwrite) {
            // Old contents dead: only ordering against writes and reads still running.
            need = (owesWrites && !writesDone) || owesReads;
        } else {
            const bool retireForReads = mode_ == SyncMode::RetireWritesForReads && writesDone;
            need = (owesWrites && !retireForReads) || (l.wrote && owesReads);
        }
        if (need) dep.merge({g.writeStages | g.readStages, g.writeAccess, kUseAllStages, kAccAll & ~kAccHostRead});
    }
    if (mode_ == SyncMode::DropListJoins) return {};
    return dep;
}

void ListSync::commit(SubmitSerial serial) {
    for (Local& l : locals_) {
        ResourceSync& r = *l.res;
        r.dead.store(false, std::memory_order_release);
        // Whatever the global state owed, it is discharged for all later work: by the join (whose destination is every
        // stage and access), or because it was dead (an overwrite of completed work), or because there was none. What
        // the resource owes later work is the list's own obligations.
        if (l.wrote) {
            r.global = l.o;
            r.writeSerial = serial;
        } else {
            // Read only: the join (if any) discharged older writes; the list adds reads.
            Obligations o = r.global;
            if (o.writeStages) {
                // A read-only list of a resource with writes always joined (above), which covered them for every stage.
                o.writeStages = 0;
                o.writeAccess = 0;
                o.visibleCount = 0;
            }
            o.readStages |= l.o.readStages;
            r.global = o;
        }
        if (l.read) r.readSerial = serial;
    }
}

}  // namespace palladion::gpu::detail
