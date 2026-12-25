// Seeded random pass graphs that keep validate's rules, from a vocabulary that covers every stage as writer and as
// reader, every pass kind, and slots of every ownership; cut into lists and segments at random. Every byte slot is
// 256 bytes and every texture 8x8 of a 4-byte format, so frame memory is carved into equal blocks and a recycled arena
// gives the same blocks again (tests/symcheck_test.cpp sees memory reused through them).
#pragma once

#include "palladion/gpu/pass_graph.h"

#include <algorithm>
#include <cstdint>
#include <random>
#include <vector>

namespace palladion::gpu::testing {

struct GenSlot {
    enum Role : uint8_t { Scratch, Readback, Stream, Texture, Depth, Carried, ProductRead, ProductMade, Surface, Structure };
    Role role = Scratch;
    bool carriedTexture = false;  // Carried: a texture (else bytes)
    uint32_t key = 0;             // frame-local
    bool kept = false;
    bool transient = false;  // Texture/Depth: a transient attachment
};

struct GenOptions {
    bool metal = false;  // allow the tile stage in native passes
    uint32_t minPasses = 2, maxPasses = 10;
    // Slots the graph must have, besides those it draws: carried slots (by key, bytes or texture, with whether the
    // first use reads), products read and produced.
    std::vector<GenSlot> required;
    uint32_t extraSlots = 5;  // drawn from Scratch, Readback, Stream, Texture, Depth
    bool keepSome = true;     // mark some frame-local slots kept
    uint32_t firstKey = 1000;
    bool surfaces = true;
    bool timestamps = true;
    bool indirectFromStreamOnly = false;  // a mutated Apple device's rule (gpu.h, Mutation)
    bool builds = false;  // two acceleration structures, Build passes and the kernels that ask them (a device's rays)
};

struct GenGraph {
    PassGraph graph;
    std::vector<GenSlot> slots;  // per graph slot
};

inline GenGraph randomGraph(std::mt19937& rng, const GenOptions& o) {
    auto pick = [&](uint32_t n) { return uint32_t(std::uniform_int_distribution<uint32_t>(0, n - 1)(rng)); };
    auto coin = [&](int percent) { return int(pick(100)) < percent; };
    GenGraph out;
    std::vector<GenSlot> slots = o.required;
    uint32_t key = o.firstKey;
    const uint32_t extra = 1 + pick(o.extraSlots);
    for (uint32_t i = 0; i < extra; ++i) {
        GenSlot s;
        const uint32_t r = pick(o.surfaces ? 6 : 5);
        s.role = r == 0 ? GenSlot::Scratch : r == 1 ? GenSlot::Readback : r == 2 ? GenSlot::Stream
                 : r == 3 ? GenSlot::Texture : r == 4 ? GenSlot::Depth : GenSlot::Surface;
        s.transient = (s.role == GenSlot::Texture || s.role == GenSlot::Depth) && coin(15);
        slots.push_back(s);
    }
    if (o.builds)
        for (int i = 0; i < 2; ++i) slots.push_back({.role = GenSlot::Structure});
    for (GenSlot& s : slots)
        if (s.role != GenSlot::ProductRead && s.role != GenSlot::ProductMade && s.role != GenSlot::Surface &&
            s.role != GenSlot::Carried)
            s.key = key++;
    // Slot declarations.
    PassGraph& g = out.graph;
    auto isTexture = [](const GenSlot& s) {
        return s.role == GenSlot::Texture || s.role == GenSlot::Depth || s.role == GenSlot::Surface ||
               (s.role == GenSlot::Carried && s.carriedTexture);
    };
    for (const GenSlot& s : slots) {
        SlotDecl d;
        d.key = s.key;
        d.bytes = 256;
        switch (s.role) {
            case GenSlot::Scratch: break;
            case GenSlot::Readback: d.memory = Memory::Readback; break;
            case GenSlot::Stream: d.memory = Memory::Stream; break;
            case GenSlot::Carried: d.carried = true; break;
            case GenSlot::ProductRead: d.own = Ownership::SharedDerived; break;
            case GenSlot::ProductMade: d.own = Ownership::SharedDerived, d.produced = true; break;
            case GenSlot::Surface: d.own = Ownership::EncoderSurface; break;
            case GenSlot::Structure: d.kind = SlotKind::Structure; break;
            default: break;
        }
        if (isTexture(s)) {
            d.kind = SlotKind::Texture;
            d.bytes = 0;
            d.texture.width = d.texture.height = 8;
            d.texture.format = s.role == GenSlot::Depth ? Format::Depth32Float : Format::RGBA8Unorm;
            d.texture.usage = s.role == GenSlot::Depth ? kTexDepthTarget
                                                       : kTexColorTarget | kTexStorage | kTexSampled | kTexCopySrc | kTexCopyDst;
            if (s.transient) d.texture.usage |= kTexTransient;
        }
        d.kept = s.kept;
        g.slots.push_back(d);
    }
    // Per slot: written yet (in this graph), retired (a surface after its hand-off).
    const uint32_t n = uint32_t(g.slots.size());
    std::vector<bool> written(n, false), done(n, false), used(n, false);
    auto mayRead = [&](uint32_t s) {
        const GenSlot& gs = slots[s];
        if (done[s]) return false;
        if (gs.role == GenSlot::Stream || gs.role == GenSlot::Carried || gs.role == GenSlot::ProductRead) return true;
        return bool(written[s]);
    };
    auto mayWrite = [&](uint32_t s) {
        const GenSlot& gs = slots[s];
        return !done[s] && gs.role != GenSlot::Stream && gs.role != GenSlot::ProductRead;
    };
    auto byteSlot = [&](uint32_t s) { return g.slots[s].kind == SlotKind::Bytes; };
    auto structure = [&](uint32_t s) { return g.slots[s].kind == SlotKind::Structure; };
    auto indirectOk = [&](uint32_t s) { return !o.indirectFromStreamOnly || slots[s].role == GenSlot::Stream; };
    const uint32_t passes = o.minPasses + pick(o.maxPasses - o.minPasses + 1);
    // Required slots must be used: visit them first in random passes.
    uint32_t draws = 0;
    for (uint32_t p = 0; p < passes && draws < 1000; ++p, ++draws) {
        PassDecl pd;
        pd.firstUse = uint32_t(g.uses.size());
        std::vector<UseDecl> uses;
        auto has = [&](uint32_t s) {
            return std::any_of(uses.begin(), uses.end(), [&](const UseDecl& u) { return u.slot == s; });
        };
        // A use of slot s: Access chosen from what the rules allow.
        auto access = [&](uint32_t s, bool allowWrite) -> int {
            const bool r = mayRead(s), w = allowWrite && mayWrite(s);
            if (!r && !w) return -1;
            if (!w) return int(Access::Read);
            const GenSlot& gs = slots[s];
            const bool mustWriteFirst = !written[s] && gs.role != GenSlot::Carried;
            if (mustWriteFirst) return int(Access::Write);
            if (!r) return int(Access::Write);
            const uint32_t c = pick(3);
            return int(c == 0 ? Access::Read : c == 1 ? Access::Write : Access::ReadWrite);
        };
        const bool build = o.builds && coin(30);
        const uint32_t kind = build ? 12 : pick(o.timestamps ? 12 : 11);
        if (build) {  // one structure or both, from byte slots, with scratch, or one read by the other's build
            pd.kind = PassKind::BuildStructures;
            if (coin(50)) pd.flags = kPassBuildPinned;
            for (uint32_t s = 0; s < n; ++s) {
                if (!structure(s) || !coin(70)) continue;
                const int a = access(s, true);
                uses.push_back({s, Access(a), kStageStructure});
            }
            for (uint32_t k = 0, m = pick(3); k < m && !uses.empty(); ++k) {
                const uint32_t s = pick(n);
                if (has(s) || !byteSlot(s)) continue;
                const int a = access(s, true);
                if (a < 0) continue;
                uint32_t stages = Access(a) == Access::Write && coin(30) ? uint32_t(kStageCopy) : uint32_t(kStageStructure);
                // What tells it which clusters to make.
                if (Access(a) == Access::Read && !o.metal && coin(30) && indirectOk(s)) stages |= kStageIndirect;
                uses.push_back({s, Access(a), stages});
            }
        } else if (kind <= 3) {  // compute: 1 to 3 uses at the compute stage, maybe indirect arguments
            pd.kind = PassKind::Compute;
            if (coin(10)) pd.flags = kPassNoAddress;
            for (uint32_t k = 0, m = 1 + pick(3); k < m; ++k) {
                const uint32_t s = pick(n);
                if (has(s) || slots[s].role == GenSlot::Depth || slots[s].transient) continue;
                if ((pd.flags & kPassNoAddress) && byteSlot(s)) continue;
                const int a = access(s, !structure(s));
                if (a < 0) continue;
                uint32_t stages = kStageCompute;
                if (Access(a) == Access::Read && byteSlot(s) && coin(25) && indirectOk(s)) stages |= kStageIndirect;
                if (stages & kStageIndirect && coin(50)) stages = kStageIndirect;
                uses.push_back({s, Access(a), stages});
            }
        } else if (kind <= 6) {  // render: targets, then vertex and fragment uses
            pd.kind = PassKind::Render;
            bool depthTarget = false;  // a pass has one
            for (uint32_t s = 0; s < n; ++s) {
                const GenSlot& gs = slots[s];
                const bool color = gs.role == GenSlot::Texture || gs.role == GenSlot::Surface ||
                                   (gs.role == GenSlot::Carried && gs.carriedTexture);
                const bool depth = gs.role == GenSlot::Depth;
                if (!(color || depth) || done[s] || !coin(35) || (depth && depthTarget)) continue;
                if (gs.transient && used[s]) continue;
                int a = access(s, true);
                if (a < 0) continue;
                if (gs.transient) a = int(Access::Write);
                if (Access(a) == Access::Read && !depth) continue;  // a colour target is written
                uses.push_back({s, Access(a), depth ? uint32_t(kStageDepthTarget) : uint32_t(kStageColorTarget)});
                depthTarget |= depth;
            }
            for (uint32_t k = 0, m = pick(3); k < m; ++k) {
                const uint32_t s = pick(n);
                if (has(s) || slots[s].role == GenSlot::Depth || slots[s].transient || structure(s)) continue;
                const uint32_t st = pick(3);
                uint32_t stages = st == 0 ? kStageVertex : st == 1 ? kStageFragment : kStageVertex | kStageFragment;
                const int a = access(s, true);
                if (a < 0) continue;
                if (Access(a) == Access::Read && byteSlot(s) && coin(20) && indirectOk(s)) stages |= kStageIndirect;
                uses.push_back({s, Access(a), stages});
            }
        } else if (kind == 7) {  // copy
            pd.kind = PassKind::Copy;
            const uint32_t a = pick(n), b = pick(n);
            if (a != b && !structure(a) && !structure(b) && mayRead(a) && mayWrite(b) && (byteSlot(a) || byteSlot(b)) && !slots[a].transient &&
                !slots[b].transient && slots[a].role != GenSlot::Depth && slots[b].role != GenSlot::Depth) {
                uses.push_back({a, Access::Read, kStageCopy});
                uses.push_back({b, Access::Write, kStageCopy});
            }
        } else if (kind == 8) {  // fill
            pd.kind = PassKind::Fill;
            const uint32_t s = pick(n);
            if (byteSlot(s) && mayWrite(s)) uses.push_back({s, Access::Write, kStageCopy});
        } else if (kind <= 10) {  // native: compute-like, or render-like with the tile stage on Metal
            pd.kind = PassKind::Native;
            const bool render = coin(50);
            for (uint32_t k = 0, m = 1 + pick(3); k < m; ++k) {
                const uint32_t s = pick(n);
                if (has(s) || slots[s].transient || structure(s)) continue;
                const bool depth = slots[s].role == GenSlot::Depth;
                int a = access(s, true);
                if (a < 0) continue;
                uint32_t stages = kStageCompute;
                if (render) {
                    const uint32_t st = pick(o.metal ? 4 : 3);
                    stages = depth ? kStageDepthTarget
                             : st == 0 ? kStageFragment
                             : st == 1 ? (g.slots[s].kind == SlotKind::Texture ? kStageColorTarget : kStageFragment)
                             : st == 2 ? kStageVertex
                                       : kStageTile;
                    if (stages == kStageColorTarget && Access(a) == Access::Read) stages = kStageFragment;
                } else if (depth) {
                    continue;
                }
                uses.push_back({s, Access(a), stages});
            }
        } else if (kind == 11) {
            pd.kind = PassKind::Timestamp;
        }
        if (pd.kind != PassKind::Timestamp && uses.empty()) {
            --p;  // draw again
            continue;
        }
        for (const UseDecl& u : uses) {
            if (u.access != Access::Read) written[u.slot] = true;
            used[u.slot] = true;
        }
        pd.useCount = uint32_t(uses.size());
        g.uses.insert(g.uses.end(), uses.begin(), uses.end());
        g.passes.push_back(pd);
    }
    // Every required slot used; one compute pass for each that was not.
    for (uint32_t s = 0; s < n; ++s) {
        if (used[s] || done[s]) continue;
        const GenSlot& gs = slots[s];
        if (gs.role == GenSlot::Depth || gs.transient) {
            PassDecl pd{PassKind::Render, uint32_t(g.uses.size()), 1, 0};
            g.uses.push_back({s, Access::Write, gs.role == GenSlot::Depth ? uint32_t(kStageDepthTarget) : uint32_t(kStageColorTarget)});
            g.passes.push_back(pd);
        } else {
            if (gs.role == GenSlot::Structure) {
                PassDecl pd{PassKind::BuildStructures, uint32_t(g.uses.size()), 1, 0};
                g.uses.push_back({s, Access::Write, kStageStructure});
                g.passes.push_back(pd);
                used[s] = true;
                continue;
            }
            const int a = mayRead(s) && !mayWrite(s) ? int(Access::Read)
                          : (!written[s] && gs.role != GenSlot::Carried) ? int(Access::Write)
                          : int(pick(3));
            PassDecl pd{PassKind::Compute, uint32_t(g.uses.size()), 1, 0};
            g.uses.push_back({s, Access(a), kStageCompute});
            g.passes.push_back(pd);
            if (Access(a) != Access::Read) written[s] = true;
        }
        used[s] = true;
    }
    // Surfaces end with one hand-off naming them all.
    std::vector<uint32_t> surfaces;
    for (uint32_t s = 0; s < n; ++s)
        if (slots[s].role == GenSlot::Surface) surfaces.push_back(s);
    if (!surfaces.empty()) {
        PassDecl pd{PassKind::HandOff, uint32_t(g.uses.size()), uint32_t(surfaces.size()), 0};
        for (uint32_t s : surfaces) g.uses.push_back({s, Access::Read, 0});
        g.passes.push_back(pd);
    }
    // Kept: some frame-local slots that are not streams or transient.
    for (uint32_t s = 0; s < n; ++s) {
        const GenSlot& gs = slots[s];
        const bool frame = gs.role == GenSlot::Scratch || gs.role == GenSlot::Readback || gs.role == GenSlot::Texture ||
                           gs.role == GenSlot::Depth || gs.role == GenSlot::Carried;
        if (frame && !gs.transient && (gs.kept || (o.keepSome && coin(30)))) g.slots[s].kept = slots[s].kept = true;
    }
    // Cuts.
    const uint32_t np = uint32_t(g.passes.size());
    for (uint32_t p = 0; p < np;) {
        const uint32_t len = 1 + pick(std::min<uint32_t>(4, np - p));
        g.lists.push_back({p, len});
        p += len;
    }
    const uint32_t nl = uint32_t(g.lists.size());
    for (uint32_t l = 0; l < nl;) {
        const uint32_t len = 1 + pick(std::min<uint32_t>(3, nl - l));
        g.segments.push_back({l, len});
        l += len;
    }
    out.slots = slots;
    return out;
}

}  // namespace palladion::gpu::testing
