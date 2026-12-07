// Palladion S3 spike — derived synchronisation for the Metal 4 backend (rhi-caps workstream).
//
// Metal 4 tracks no hazards. The first round put a consumer queue barrier after all stages before every pass
// (SyncMode::Full). Here every texture and buffer carries a State, a pass declares what it touches (attachments,
// the bind groups it will set, copy operands), and the encoder derives one of two things:
//   * SyncMode::Derived — one consumer queue barrier whose "after" stages are those of the pending writes the pass
//     reads or overwrites and of the pending reads it overwrites, and whose "before" stages are the stages of this
//     pass that touch them; no barrier when the pass depends on nothing. A queue barrier is global (it waits for
//     every earlier pass at those stages), so this narrows by stage, not by resource.
//   * SyncMode::Fences — every pass updates its own MTLFence after its stages; a pass waits, before the stages that
//     need it, on the fences of exactly the passes that last wrote what it reads, and (for writes) of the passes
//     that read or wrote it since. This is the resource-precise form: unrelated passes may overlap.
// Uploads staged in a separate command buffer end with a producer barrier, so passes declare nothing about them.
#pragma once
#import <Metal/Metal.h>

#include <cstdint>
#include <vector>

namespace rhi::mtlsync {

struct State {
    MTLStages writeStages = 0;      // stages of the last write
    uint64_t writePass = 0;         // pass that did it (0 = none); Fences
    MTLStages readStages = 0;       // stages that read since
    std::vector<uint64_t> readers;  // passes that read since (Fences); capped
    bool readersOverflow = false;
};

struct Use { State* st; MTLStages stages; bool write; };

struct Counters { uint64_t passes = 0, barriers = 0, passesWithoutSync = 0, fenceWaits = 0, fenceUpdates = 0, fallbackBarriers = 0; };

constexpr size_t kMaxReaders = 16;

class Batch {
public:
    void add(State* st, MTLStages stages, bool write) {
        for (Use& u : uses_)
            if (u.st == st) { u.stages |= stages; u.write |= write; return; }
        uses_.push_back({st, stages, write});
    }

    // SyncMode::Derived. Encodes at most one consumer barrier on enc and advances the states.
    void emitBarrier(id<MTL4CommandEncoder> enc, Counters& c) {
        MTLStages after = 0, before = 0;
        for (Use& u : uses_) {
            State& st = *u.st;
            MTLStages a = st.writeStages | (u.write ? st.readStages : 0);
            if (a) { after |= a; before |= u.stages; }
            if (u.write) { st.writeStages = u.stages; st.readStages = 0; }
            else st.readStages |= u.stages;
        }
        uses_.clear();
        c.passes++;
        if (!after) { c.passesWithoutSync++; return; }
        [enc barrierAfterQueueStages:after beforeStages:before visibilityOptions:MTL4VisibilityOptionDevice];
        c.barriers++;
    }

    // SyncMode::Fences. Encodes the waits of pass `pass` on enc (fences[p % fences.size()] belongs to pass p) and
    // advances the states. The caller updates fences[pass % size] when the pass ends.
    void emitFences(id<MTL4CommandEncoder> enc, uint64_t pass, const std::vector<id<MTLFence>>& fences, Counters& c) {
        struct Wait { uint64_t pass; MTLStages before; };
        std::vector<Wait> waits;
        MTLStages fallbackAfter = 0, fallbackBefore = 0;
        auto wait = [&](uint64_t p, MTLStages before) {
            if (!p) return;
            for (Wait& w : waits) if (w.pass == p) { w.before |= before; return; }
            waits.push_back({p, before});
        };
        for (Use& u : uses_) {
            State& st = *u.st;
            wait(st.writePass, u.stages);
            if (u.write) {
                for (uint64_t r : st.readers) wait(r, u.stages);
                if (st.readersOverflow) { fallbackAfter |= st.readStages; fallbackBefore |= u.stages; }
                st.writeStages = u.stages; st.writePass = pass; st.readStages = 0; st.readers.clear(); st.readersOverflow = false;
            } else {
                st.readStages |= u.stages;
                if (st.readers.empty() || st.readers.back() != pass) {
                    if (st.readers.size() < kMaxReaders) st.readers.push_back(pass);
                    else st.readersOverflow = true;
                }
            }
        }
        uses_.clear();
        c.passes++;
        if (waits.empty() && !fallbackAfter) c.passesWithoutSync++;
        for (Wait& w : waits) {
            [enc waitForFence:fences[w.pass % fences.size()] beforeEncoderStages:w.before];
            c.fenceWaits++;
        }
        if (fallbackAfter) {
            [enc barrierAfterQueueStages:fallbackAfter beforeStages:fallbackBefore visibilityOptions:MTL4VisibilityOptionDevice];
            c.fallbackBarriers++;
        }
    }

private:
    std::vector<Use> uses_;
};

} // namespace rhi::mtlsync
