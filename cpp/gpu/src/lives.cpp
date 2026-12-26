// The placement (lives.h).
#include "lives.h"

#include "core.h"

#include <algorithm>
#include <numeric>

namespace palladion::gpu::detail {
namespace {

bool meet(const Life& a, const Life& b) { return a.first <= b.last && b.first <= a.last; }

// One after another in `order`, each at the lowest place, or in the closest-fitting gap, that is free while it lives.
uint64_t place(std::span<const Life> lives, std::span<const uint32_t> order, bool closest, uint64_t border, std::vector<uint64_t>& offset) {
    std::vector<uint32_t> byPlace;  // those placed, by offset
    uint64_t end = 0;
    for (uint32_t i : order) {
        const Life& l = lives[i];
        uint64_t at = 0, best = ~uint64_t(0), slack = ~uint64_t(0);
        for (uint32_t j : byPlace) {
            if (!meet(l, lives[j])) continue;
            const uint64_t start = clearOfBorder((at + l.align - 1) / l.align * l.align, l.bytes, border);
            if (start + l.bytes <= offset[j] && offset[j] - at < slack) {
                best = start, slack = offset[j] - at;
                if (!closest) break;
            }
            at = std::max(at, offset[j] + lives[j].bytes);
        }
        offset[i] = best != ~uint64_t(0) ? best : clearOfBorder((at + l.align - 1) / l.align * l.align, l.bytes, border);
        end = std::max(end, offset[i] + l.bytes);
        byPlace.insert(std::upper_bound(byPlace.begin(), byPlace.end(), offset[i], [&](uint64_t o, uint32_t j) { return o < offset[j]; }), i);
    }
    return end;
}

}  // namespace

Packed pack(std::span<const Life> lives, uint64_t border) {
    Packed out;
    out.offset.assign(lives.size(), 0);
    uint32_t steps = 0;
    for (const Life& l : lives) steps = std::max(steps, l.last + 1), out.align = std::lcm(out.align, l.align), out.apart += l.bytes;
    std::vector<int64_t> change(steps + 1, 0);
    for (const Life& l : lives) change[l.first] += int64_t(l.bytes), change[l.last + 1] -= int64_t(l.bytes);
    int64_t now = 0;
    for (int64_t c : change) out.live = std::max(out.live, uint64_t(now += c));
    // No order is the best for every graph, and each is cheap: the smallest of a few, the first that no placement can beat.
    std::vector<uint32_t> order(lives.size());
    std::iota(order.begin(), order.end(), 0u);
    const auto span = [&](uint32_t i) { return uint64_t(lives[i].last - lives[i].first + 1); };
    const std::function<bool(uint32_t, uint32_t)> orders[] = {
        [&](uint32_t, uint32_t) { return false; },  // as they come: the best where all live at once
        [&](uint32_t a, uint32_t b) { return lives[a].bytes > lives[b].bytes; },
        [&](uint32_t a, uint32_t b) { return double(lives[a].bytes) * double(span(a)) > double(lives[b].bytes) * double(span(b)); },
        [&](uint32_t a, uint32_t b) { return span(a) != span(b) ? span(a) > span(b) : lives[a].bytes > lives[b].bytes; },
        [&](uint32_t a, uint32_t b) { return lives[a].first != lives[b].first ? lives[a].first < lives[b].first : lives[a].bytes > lives[b].bytes; },
    };
    std::vector<uint64_t> offset(lives.size());
    out.bytes = ~uint64_t(0);
    for (const auto& before : orders) {
        std::vector<uint32_t> o = order;
        std::stable_sort(o.begin(), o.end(), before);
        for (bool closest : {false, true}) {
            const uint64_t end = place(lives, o, closest, border, offset);
            if (end < out.bytes) out.bytes = end, out.offset = offset;
            if (out.bytes <= out.live) return out;
        }
    }
    return out;
}

bool shares(const SlotDecl& d) {
    return d.own == Ownership::FrameLocal && d.kind != SlotKind::Structure && d.memory == Memory::Scratch && !d.kept && !d.carried;
}

std::shared_ptr<const Layout> layoutOf(const PassGraph& g, std::shared_ptr<const Derivation> base, const Footprint& footprint, std::vector<LifeClass> of,
                                       bool share, uint64_t textureBorder) {
    auto out = std::make_shared<Layout>();
    out->offset.assign(g.slots.size(), kApart);
    out->of.assign(g.slots.size(), LifeClass::Apart);
    out->derived = base;
    const Derivation& d = *base;
    const auto waits = [](const std::vector<uint32_t>& step) {
        uint32_t n = 0;
        for (size_t p = 0; p < step.size(); ++p) n += step[p] != (p ? step[p - 1] : 0);
        return n;
    };
    out->waits = out->waitsApart = waits(d.step);
    if (of.empty()) return out;
    std::vector<std::vector<uint32_t>> earlier(g.slots.size());
    bool any = false;
    for (const LifeClass c : {LifeClass::Frame, LifeClass::Queue})
        for (size_t k = 0; k < kLifeKinds; ++k) {
            std::vector<Life> lives;
            std::vector<uint32_t> slot;
            for (uint32_t s = 0; s < g.slots.size(); ++s) {
                const SlotDecl& sd = g.slots[s];
                if (of[s] != c || lifeKindOf(sd) != LifeKind(k) || d.slots[s].firstPass < 0) continue;
                Life l = footprint(sd);
                if (!l.bytes) continue;
                if (share && c == LifeClass::Frame) l.first = d.step[size_t(d.slots[s].firstPass)], l.last = d.step[size_t(d.slots[s].lastPass)];
                lives.push_back(l), slot.push_back(s);
            }
            if (lives.empty()) continue;
            const Packed p = pack(lives, LifeKind(k) == LifeKind::Textures ? textureBorder : 0);
            // Nothing gained: each place of its own, which finds room in a frame where one block of them all may not.
            if (c == LifeClass::Frame && p.bytes >= p.apart) continue;
            Layout::Block& b = out->block[size_t(c) - 1][k];
            b.bytes = p.bytes, b.align = p.align, b.live = p.live, b.apart = p.apart, b.slots = uint32_t(lives.size());
            for (size_t i = 0; i < lives.size(); ++i) {
                bool with = false;
                out->offset[slot[i]] = p.offset[i], out->of[slot[i]] = c;
                for (size_t j = 0; j < lives.size(); ++j)
                    if (j != i && p.offset[j] < p.offset[i] + lives[i].bytes && p.offset[i] < p.offset[j] + lives[j].bytes) {
                        with = true;
                        if (lives[j].last < lives[i].first) earlier[slot[i]].push_back(slot[j]), any = true;
                    }
                out->sharing += with;
            }
        }
    if (!any) return out;
    out->derived = derive(g, d.api, earlier);
    out->waits = waits(out->derived->step);
    return out;
}

}  // namespace palladion::gpu::detail
