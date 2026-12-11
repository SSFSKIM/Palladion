// Derived synchronisation (sync.h).
#include "sync.h"

#include <algorithm>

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
        UseRec rec{r, u.stages, accessFor(u.stages, read, write), write, u.access == Access::Overwrite};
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

void ListSync::reset(SyncMode mode) {
    mode_ = mode;
    locals_.clear();
    passes_ = 0;
}

ListSync::Local& ListSync::local(ResourceSync* r, bool& fresh) {
    for (Local& l : locals_)
        if (l.res == r) {
            fresh = false;
            return l;
        }
    fresh = true;
    locals_.push_back({});
    locals_.back().res = r;
    return locals_.back();
}

Dep ListSync::pass(std::span<const UseRec> uses) {
    Dep dep;
    const bool first = passes_++ == 0;
    for (const UseRec& u : uses) {
        bool fresh = false;
        Local& l = local(u.res, fresh);
        if (fresh) {
            l.first = u;
        } else {
            dep.merge(consume(l.o, u));
        }
        produce(l.o, u);
        l.read |= (u.access & ~kAccWrites) != 0;
        l.wrote |= u.write;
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
