// The judgement (sharing.h).
#include "sharing.h"

#include <algorithm>
#include <array>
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

    // What stands before each pass, and which encoder it is in: on Metal a dependency reaches its own encoder alone.
    std::vector<std::vector<Barrier>> before;
    std::vector<uint32_t> encoder;
    const auto lower = [&] {
        const std::vector<detail::Seed> none(g.slots.size());
        uint32_t at = 0;
        for (uint32_t p = 0; p < g.passes.size(); ++p) {
            std::vector<Command> out;
            detail::lowerPass(out, r.derived, p, r.sync, r.mutation, none);
            before.emplace_back();
            for (const Command& c : out) {
                if (c.kind == Command::BeginEncoder) ++at;
                if (c.kind == Command::Barrier) before.back().push_back(c.barrier);
            }
            encoder.push_back(at);
        }
    };
    // Which stages of a pass wait for stage `from` of an earlier one, for what that wrote or for what it read: by the dependencies
    // that stand after the earlier up to before the later, on Metal those in the later's encoder, of the kind that reaches it from
    // where the earlier is. Many pairs of slots ask the same of the same two passes, so all of a pass's answers are worked out
    // once, each from the one for the pass before.
    using Reach = std::array<uint32_t, 32>;  // by the bit of `from`
    std::vector<std::vector<std::array<Reach, 2>>> reached(g.passes.size());  // by the earlier, the later, and whether it wrote
    const auto waits = [&](const PassUse& a, const PassUse& b, uint32_t from) {
        auto& row = reached[a.pass];
        if (row.empty()) {
            row.resize(g.passes.size());
            std::array<std::array<Reach, 2>, 2> sum{};  // by whether the dependency is one within an encoder
            for (uint32_t p = a.pass + 1; p < g.passes.size(); ++p) {
                if (!vulkan && encoder[p] != encoder[p - 1]) sum = {};
                for (const Barrier& x : before[p])
                    for (uint32_t s = x.dep.srcStages; s; s &= s - 1)
                        for (const uint32_t wrote : {0u, 1u})
                            if (!wrote || (x.dep.srcAccess & detail::kAccWrites))
                                sum[!vulkan && x.kind == Barrier::Encoder][wrote][std::countr_zero(s)] |= x.dep.dstStages;
                row[p] = sum[!vulkan && encoder[a.pass] == encoder[p]];
            }
        }
        return row[b.pass][a.writes][std::countr_zero(from)];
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
            if (before.empty()) lower();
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
