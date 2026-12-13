// A structural judge of the Vulkan lowering (issue #343; the plan's #343 item, ruling 2): in every command buffer a
// submission holds, a barrier that orders a use after something an EARLIER command buffer did is that command buffer's
// first command. The rule is a device rule apart from the specification's (the symbolic checker judges sufficiency by
// the specification; this judges placement), kept because a driver was seen to read wrong when that barrier came later.
//
// It shares nothing with the derivation (src/derive.*): the hazards are found from the declared uses of what the
// layer submitted, by memory identity (a slot's backend buffer and offset), and each barrier is read as recorded.
//   - The command buffers of a submission, as the Vulkan backend makes them (device_vk.cpp, VkBackend::submit): the head
//     (when it has commands), then per segment each list and the segment's end (when it has commands).
//   - A hazard: a use and an earlier use of the same memory, at least one a write, the earlier in an earlier command
//     buffer (of this submission or an earlier one). A frame-local slot that is not carried starts dead in each graph
//     (its earlier uses were another frame's, ordered by completion before the memory was given again), as does a
//     surface; a product's and a carried slot's earlier uses are kept.
//   - The barrier that orders it: the first barrier after the earlier use, in submission order, whose scopes contain
//     the hazard (source stages and, for a write, its access; destination stages and the use's access), in the layer's
//     stage and access bits. Chains are not followed: a barrier that orders a hazard only through a chain is not what
//     the lowering emits for it.
//   - A violation: that barrier lies in the using command buffer and is not its first command. A hazard no barrier
//     orders this way is not this judge's (the symbolic checker's); neither is a hazard inside one command buffer.
// The head's upload copies write resident ranges, which no use names (a kernel reads them by address): their barrier is
// the head's own, after them, and nothing here judges it.
#pragma once

#include "../src/core.h"

#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace palladion::gpu::listheads {

struct Report {
    std::vector<std::string> violations;
    uint64_t commandBuffers = 0, lists = 0, barriers = 0;
    uint64_t outsideHazards = 0;     // hazards on an earlier command buffer's use
    uint64_t orderedByListHead = 0;  // of those, ordered by the using list's first command
    uint64_t orderedEarlier = 0;     // ordered by a barrier of an earlier command buffer
    uint64_t largestHead = 0;        // per list, the barriers' count of stage and access bits at its first command
    uint64_t largestAny = 0;         // SCRATCH: the same count over every barrier of a list
    uint64_t widened = 0;            // SCRATCH: barriers a rule candidate widened (Barrier::wide)
};

// The access types of a use, the judge's own mapping from the layer's stage bits (gpu.h's contract: a shader stage
// reads and writes storage, a target stage its attachment, the copy stage transfers, the indirect stage reads
// arguments), not derive.cpp's accessOf: a bit missing there would otherwise vanish from what is judged too.
inline uint32_t judgeAccess(uint32_t stages, bool read, bool write) {
    uint32_t a = 0;
    if (stages & (kStageCompute | kStageVertex | kStageFragment | kStageTile))
        a |= (read ? detail::kAccShaderRead : 0u) | (write ? detail::kAccShaderWrite : 0u);
    if (stages & kStageColorTarget) a |= (read ? detail::kAccColorRead : 0u) | (write ? detail::kAccColorWrite : 0u);
    if (stages & kStageDepthTarget) a |= (read ? detail::kAccDepthRead : 0u) | (write ? detail::kAccDepthWrite : 0u);
    if (stages & kStageCopy) a |= (read ? detail::kAccCopyRead : 0u) | (write ? detail::kAccCopyWrite : 0u);
    if (stages & kStageIndirect) a |= read ? detail::kAccIndirectRead : 0u;
    return a;
}

// Judges the submissions in the order made.
inline Report judge(const std::vector<std::shared_ptr<const detail::SubmissionRec>>& subs) {
    Report out;
    struct Use {
        uint64_t seq, cb;
        uint32_t stages;
        bool write;
    };
    struct Bar {
        uint64_t seq, cb;
        uint32_t index;
        detail::Dep dep;
    };
    std::map<std::pair<uint64_t, uint64_t>, std::vector<Use>> history;
    std::vector<Bar> bars;
    uint64_t seq = 0, cb = 0;
    std::set<std::pair<uint64_t, uint32_t>> seen;  // (recording, slot) used already
    auto popcount = [](uint32_t v) { return uint64_t(__builtin_popcount(v)); };
    for (const auto& rec : subs) {
        if (!rec || rec->mark || rec->queue != 0) continue;
        auto lay = [&](const std::vector<detail::Command>& cmds, const detail::SegmentRec* seg, const std::string& where,
                       bool isList) {
            if (cmds.empty()) return;
            const uint64_t me = ++cb;
            ++out.commandBuffers;
            out.lists += isList;
            for (uint32_t i = 0; i < cmds.size(); ++i) {
                const detail::Command& c = cmds[i];
                ++seq;
                if (c.kind == detail::Command::Barrier) {
                    bars.push_back({seq, me, i, c.barrier.dep});
                    ++out.barriers;
                    out.widened += c.barrier.wide != 0;
                    if (isList) {
                        const detail::Dep& d = c.barrier.dep;
                        out.largestAny = std::max(out.largestAny, popcount(d.srcStages) + popcount(d.srcAccess) +
                                                                      popcount(d.dstStages) + popcount(d.dstAccess));
                    }
                    if (isList && i == 0) {
                        const detail::Dep& d = c.barrier.dep;
                        out.largestHead = std::max(out.largestHead, popcount(d.srcStages) + popcount(d.srcAccess) +
                                                                        popcount(d.dstStages) + popcount(d.dstAccess));
                    }
                    continue;
                }
                if (c.kind != detail::Command::Pass || !seg) continue;
                const PassGraph& g = *seg->graph;
                const PassDecl& pd = g.passes[c.pass];
                for (uint32_t u = pd.firstUse; u < pd.firstUse + pd.useCount; ++u) {
                    const UseDecl& use = g.uses[u];
                    if (use.stages == 0) continue;  // a hand-off: its reader is outside the queue
                    const Location& at = seg->slotPlace[use.slot];
                    if (!at.buffer) continue;
                    const std::pair<uint64_t, uint64_t> key{at.buffer, at.offset};
                    const SlotDecl& sd = g.slots[use.slot];
                    const bool dead = (sd.own == Ownership::FrameLocal && !sd.carried) ||
                                      sd.own == Ownership::EncoderSurface;
                    if (seen.insert({seg->recording, use.slot}).second && dead) history[key].clear();
                    const bool read = use.access != Access::Write, write = use.access != Access::Read;
                    for (const Use& v : history[key]) {
                        if (v.cb == me || !(v.write || write)) continue;
                        ++out.outsideHazards;
                        const uint32_t srcAccess = v.write ? judgeAccess(v.stages, false, true) : 0;
                        const uint32_t dstAccess = judgeAccess(use.stages, read, write);
                        const Bar* first = nullptr;
                        for (const Bar& b : bars) {
                            if (b.seq <= v.seq) continue;
                            if ((b.dep.srcStages & v.stages) == v.stages && (b.dep.srcAccess & srcAccess) == srcAccess &&
                                (b.dep.dstStages & use.stages) == use.stages &&
                                (b.dep.dstAccess & dstAccess) == dstAccess) {
                                first = &b;
                                break;
                            }
                        }
                        if (!first) continue;
                        if (first->cb != me) {
                            ++out.orderedEarlier;
                        } else if (first->index == 0) {
                            ++out.orderedByListHead;
                        } else {
                            out.violations.push_back(
                                "submission " + std::to_string(rec->serial) + ", " + where + ": pass " +
                                std::to_string(c.pass) + "'s use of slot " + std::to_string(use.slot) + " (stages " +
                                std::to_string(use.stages) + (write ? ", writes" : ", reads") +
                                ") after a use in an earlier command buffer (stages " + std::to_string(v.stages) +
                                (v.write ? ", a write" : ", a read") + ") is ordered by the barrier at command " +
                                std::to_string(first->index) + " of its command buffer, not its first");
                        }
                    }
                }
                for (uint32_t u = pd.firstUse; u < pd.firstUse + pd.useCount; ++u) {
                    const UseDecl& use = g.uses[u];
                    const Location& at = seg->slotPlace[use.slot];
                    if (use.stages == 0 || !at.buffer) continue;
                    history[{at.buffer, at.offset}].push_back({seq, me, use.stages, use.access != Access::Read});
                }
            }
        };
        lay(rec->head, nullptr, "the head", false);
        for (const detail::SegmentRec& seg : rec->segments) {
            const PassGraph& g = *seg.graph;
            for (size_t l = 0; l < seg.lists.size(); ++l)
                lay(seg.lists[l], &seg,
                    "recording " + std::to_string(seg.recording) + " list " +
                        std::to_string(g.segments[seg.segment].firstList + l),
                    true);
            lay(seg.end, &seg, "recording " + std::to_string(seg.recording) + " segment " +
                                   std::to_string(seg.segment) + "'s end",
                false);
        }
    }
    return out;
}

}  // namespace palladion::gpu::listheads
