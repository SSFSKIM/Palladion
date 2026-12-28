// The judgement (sharing.h).
#include "sharing.h"

#include <algorithm>
#include <bit>
#include <vector>

namespace palladion::gpu::trace {
namespace {

using detail::Api;
using detail::Barrier;
using detail::Command;

struct PassUse {
    uint32_t pass = 0, stages = 0;
    bool writes = false;
};

struct Span {
    uint32_t slot = 0;
    uint64_t buffer = 0, begin = 0, end = 0;
};

bool region(const SlotDecl& d) { return d.kind == SlotKind::Bytes && d.memory == Memory::Stream; }

}  // namespace

SharingVerdict judgeSharing(const detail::Placed& r, const std::function<uint64_t(const TextureDesc&)>& bytes) {
    SharingVerdict v;
    const PassGraph& g = r.graph;
    const bool vulkan = r.derived.api == Api::Vulkan;
    std::vector<std::vector<PassUse>> uses(g.slots.size());
    for (uint32_t p = 0; p < g.passes.size(); ++p)
        for (uint32_t i = g.passes[p].firstUse; i < g.passes[p].firstUse + g.passes[p].useCount; ++i)
            uses[g.uses[i].slot].push_back({p, g.uses[i].stages, g.uses[i].access != Access::Read});

    std::vector<Span> spans;
    for (uint32_t s = 0; s < g.slots.size(); ++s) {
        const SlotDecl& d = g.slots[s];
        if (d.own != Ownership::FrameLocal || !r.places[s].buffer || uses[s].empty()) continue;
        if (d.kind == SlotKind::Texture && (d.texture.usage & kTexTransient) && !vulkan) continue;  // tile memory
        const uint64_t n = d.kind == SlotKind::Texture ? bytes(d.texture) : d.bytes;
        if (n) spans.push_back({s, r.places[s].buffer, r.places[s].offset, r.places[s].offset + n});
    }
    std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.buffer != b.buffer ? a.buffer < b.buffer : a.begin < b.begin; });

    // The passes before which a dependency stands, in their order: by whether it is one within an encoder, whether it waits for what
    // was written too, the stage it waits for and the one that waits. Not the answers for every two passes: a frame of the views has
    // thousands, so that those are gigabytes.
    std::vector<std::vector<uint32_t>> stands;
    const auto among = [](bool within, bool wrote, uint32_t from, uint32_t to) {
        return ((within * 2u + wrote) * 32 + uint32_t(std::countr_zero(from))) * 32 + uint32_t(std::countr_zero(to));
    };
    std::vector<uint32_t> encoder, begins;  // each pass's encoder, and the first pass of that
    const auto lower = [&] {
        const std::vector<detail::Seed> none(g.slots.size());
        stands.resize(4 * 32 * 32);
        uint32_t at = 0;
        for (uint32_t p = 0; p < g.passes.size(); ++p) {
            std::vector<Command> out;
            detail::lowerPass(out, r.derived, p, r.sync, r.mutation, none);
            for (const Command& c : out) {
                if (c.kind == Command::BeginEncoder) ++at;
                if (c.kind != Command::Barrier) continue;
                const Barrier& x = c.barrier;
                for (uint32_t from = x.dep.srcStages; from; from &= from - 1)
                    for (uint32_t to = x.dep.dstStages; to; to &= to - 1)
                        for (const bool wrote : {false, true}) {
                            if (wrote && !(x.dep.srcAccess & detail::kAccWrites)) continue;
                            auto& list = stands[among(!vulkan && x.kind == Barrier::Encoder, wrote, from, to)];
                            if (list.empty() || list.back() != p) list.push_back(p);
                        }
            }
            begins.push_back(p && encoder.back() == at ? begins.back() : p);
            encoder.push_back(at);
        }
    };
    // Which stages of a pass wait for stage `from` of an earlier one: by the dependencies that stand after the earlier up to before
    // the later, on Metal, where one reaches its own encoder alone, those in the later's, of the kind that reaches it from where the
    // earlier is.
    const auto waits = [&](const PassUse& a, const PassUse& b, uint32_t from) {
        const uint32_t first = vulkan ? a.pass + 1 : std::max(a.pass + 1, begins[b.pass]);
        uint32_t met = 0;
        for (uint32_t to = b.stages; to; to &= to - 1) {
            const auto& list = stands[among(!vulkan && encoder[a.pass] == encoder[b.pass], a.writes, from, to)];
            const auto next = std::ranges::lower_bound(list, first);
            if (next != list.end() && *next <= b.pass) met |= to & -to;
        }
        return met;
    };
    const auto name = [&](uint32_t s) { return "slot " + std::to_string(s) + " (key " + std::to_string(g.slots[s].key) + ")"; };

    for (size_t i = 0; i < spans.size(); ++i)
        for (size_t j = i + 1; j < spans.size() && spans[j].buffer == spans[i].buffer && spans[j].begin < spans[i].end; ++j) {
            uint32_t a = spans[i].slot, b = spans[j].slot;
            if (region(g.slots[a]) && region(g.slots[b]) && g.slots[a].key == g.slots[b].key) continue;  // one region, named twice
            ++v.pairs;
            if (uses[b].front().pass < uses[a].front().pass) std::swap(a, b);
            const std::string both = name(a) + " and " + name(b) + " have bytes in common";
            if (uses[a].back().pass >= uses[b].front().pass) {
                v.fault = both + " and live at once: passes " + std::to_string(uses[a].front().pass) + " to " + std::to_string(uses[a].back().pass) + " and " +
                          std::to_string(uses[b].front().pass) + " to " + std::to_string(uses[b].back().pass);
                return v;
            }
            if (vulkan && g.slots[b].kind == SlotKind::Texture && !std::ranges::count(r.derived.begins, b)) {
                v.fault = both + ", and the later, a texture, does not begin in its first pass's dependency";
                return v;
            }
            if (stands.empty()) lower();
            for (const PassUse& x : uses[a])
                for (const PassUse& y : uses[b]) {
                    if (!x.writes && !y.writes) continue;
                    for (uint32_t from = x.stages; from; from &= from - 1)
                        if (const uint32_t to = y.stages & ~waits(x, y, from)) {
                            v.fault = both + ", and pass " + std::to_string(y.pass) + " of the later does not wait for pass " + std::to_string(x.pass) +
                                      " of the earlier (stages " + std::to_string(to & -to) + " and " + std::to_string(from & -from) + ")";
                            return v;
                        }
                }
        }
    return v;
}

}  // namespace palladion::gpu::trace
