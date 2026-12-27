// The pass graph's shape and its rules (pass_graph.h).
#include "palladion/gpu/pass_graph.h"

#include <blake3.h>

#include <cstdio>
#include <cstring>
#include <string_view>

namespace palladion::gpu {

namespace {

// The shape's encoding: little-endian 32-bit words, each count before its items. Version 1.
struct ShapeWriter {
    blake3_hasher h;
    uint8_t buf[256];
    size_t n = 0;
    ShapeWriter() {
        blake3_hasher_init(&h);
        static constexpr std::string_view kDomain = "palladion.gpu.pass-graph-shape.v1";
        blake3_hasher_update(&h, kDomain.data(), kDomain.size());
    }
    void word(uint32_t v) {
        if (n + 4 > sizeof buf) flush();
        buf[n++] = uint8_t(v), buf[n++] = uint8_t(v >> 8), buf[n++] = uint8_t(v >> 16), buf[n++] = uint8_t(v >> 24);
    }
    void flush() {
        blake3_hasher_update(&h, buf, n);
        n = 0;
    }
    Hash128 finish() {
        flush();
        uint8_t out[16];
        blake3_hasher_finalize(&h, out, sizeof out);
        Hash128 r;
        std::memcpy(&r.lo, out, 8);
        std::memcpy(&r.hi, out + 8, 8);
        return r;
    }
};

}  // namespace

Hash128 shapeOf(const PassGraph& g) {
    ShapeWriter w;
    w.word(uint32_t(g.slots.size()));
    for (const SlotDecl& s : g.slots) {
        // One word per slot: ownership, kind and memory in bytes 0 to 2, then the flags.
        const uint32_t flags = uint32_t(s.carried) | uint32_t(s.kept) << 1 | uint32_t(s.produced) << 2 |
                               uint32_t(s.kind == SlotKind::Texture && (s.texture.usage & kTexTransient)) << 3 |
                               uint32_t(s.recorded) << 4;
        w.word(uint32_t(s.own) | uint32_t(s.kind) << 8 | uint32_t(s.memory) << 16);
        w.word(flags);
    }
    w.word(uint32_t(g.uses.size()));
    for (const UseDecl& u : g.uses) {
        w.word(u.slot);
        w.word(uint32_t(u.access));
        w.word(u.stages);
    }
    w.word(uint32_t(g.passes.size()));
    for (const PassDecl& p : g.passes) {
        w.word(uint32_t(p.kind));
        w.word(p.firstUse);
        w.word(p.useCount);
        w.word(p.flags);
        w.word(p.tileWidth | p.tileHeight << 16);
    }
    w.word(uint32_t(g.lists.size()));
    for (const ListDecl& l : g.lists) {
        w.word(l.firstPass);
        w.word(l.passCount);
    }
    w.word(uint32_t(g.segments.size()));
    for (const SegmentDecl& s : g.segments) {
        w.word(s.firstList);
        w.word(s.listCount);
    }
    return w.finish();
}

bool tileSizeStated(uint32_t width, uint32_t height) { return (width == 16 || width == 32) && height == 16; }

bool nativeIsRender(const PassGraph& g, uint32_t pass) {
    const PassDecl& p = g.passes[pass];
    for (uint32_t i = p.firstUse; i < p.firstUse + p.useCount; ++i)
        if (g.uses[i].stages & (kStageVertex | kStageFragment | kStageColorTarget | kStageDepthTarget | kStageTile))
            return true;
    return false;
}

EncoderUse encoderUseOf(const PassGraph& g, uint32_t pass, DeviceClass c) {
    if (c != DeviceClass::AppleTile) return EncoderUse::NoEncoders;
    switch (g.passes[pass].kind) {
        case PassKind::Compute:
        case PassKind::Copy:
        case PassKind::Fill:
        case PassKind::BuildStructures: return EncoderUse::SharesCompute;
        case PassKind::Render: return EncoderUse::OwnRender;
        case PassKind::Native: return nativeIsRender(g, pass) ? EncoderUse::OwnRender : EncoderUse::OwnCompute;
        case PassKind::Timestamp: return EncoderUse::EndsEncoder;
        case PassKind::HandOff: return EncoderUse::Nothing;
    }
    return EncoderUse::Nothing;
}

namespace {

class Checker {
public:
    Checker(const PassGraph& g, const GraphLabels* labels) : g_(g), labels_(labels) {}

    std::string run() {
        if (!structure()) return err_;
        if (!lists()) return err_;
        perPass();
        if (!err_.empty()) return err_;
        perSlot();
        return err_;
    }

private:
    const PassGraph& g_;
    const GraphLabels* labels_;
    std::string err_;

    bool fail(int rule, const std::string& what) {
        if (err_.empty()) err_ = "rule " + std::to_string(rule) + ": " + what;
        return false;
    }
    std::string slot(uint32_t s) const {
        std::string r = "slot " + std::to_string(s);
        if (labels_ && s < labels_->slots.size() && !labels_->slots[s].empty()) r += " '" + labels_->slots[s] + "'";
        return r;
    }
    std::string pass(uint32_t p) const {
        std::string r = "pass " + std::to_string(p);
        if (labels_ && p < labels_->passes.size() && !labels_->passes[p].empty()) r += " '" + labels_->passes[p] + "'";
        return r;
    }

    bool structure() {
        uint32_t next = 0;
        for (uint32_t p = 0; p < g_.passes.size(); ++p) {
            const PassDecl& d = g_.passes[p];
            if (uint32_t(d.kind) > uint32_t(PassKind::BuildStructures)) return fail(0, pass(p) + " has an unknown kind");
            if (d.firstUse != next) return fail(0, pass(p) + "'s uses do not follow the previous pass's");
            if (uint64_t(d.firstUse) + d.useCount > g_.uses.size()) return fail(0, pass(p) + "'s uses run past the graph's");
            if (d.flags & ~uint32_t(kPassNoAddress | kPassIndexPinned | kPassBuildPinned)) return fail(0, pass(p) + " has an unknown flag");
            next = d.firstUse + d.useCount;
        }
        if (next != g_.uses.size()) return fail(0, "a use belongs to no pass");
        for (uint32_t i = 0; i < g_.uses.size(); ++i) {
            const UseDecl& u = g_.uses[i];
            if (u.slot >= g_.slots.size()) return fail(0, "use " + std::to_string(i) + " names no slot");
            if (uint32_t(u.access) > uint32_t(Access::ReadWrite)) return fail(0, "use " + std::to_string(i) + " has an unknown access");
            if (u.stages & kStageIndex)
                return fail(8, "use " + std::to_string(i) + " of " + slot(u.slot) +
                                   " names kStageIndex: an indexed draw reads its indices from a pinned resident range "
                                   "(kPassIndexPinned); its slot source is not built");
            if (u.stages & ~(kStagesPhase1 | kStageStructure))
                return fail(8, "use " + std::to_string(i) + " of " + slot(u.slot) + " names a stage Phase 1 does not have");
        }
        for (uint32_t s = 0; s < g_.slots.size(); ++s) {
            const SlotDecl& d = g_.slots[s];
            if (uint32_t(d.own) > uint32_t(Ownership::EncoderSurface) || uint32_t(d.kind) > uint32_t(SlotKind::Structure) ||
                uint32_t(d.memory) > uint32_t(Memory::Readback))
                return fail(0, slot(s) + " has an unknown ownership, kind or memory");
            if (d.kind == SlotKind::Structure && d.own == Ownership::EncoderSurface)
                return fail(0, slot(s) + " is an encoder surface that holds acceleration structures");
            if (d.memory != Memory::Scratch && !(d.own == Ownership::FrameLocal && d.kind == SlotKind::Bytes))
                return fail(0, slot(s) + " names a memory, which only a frame-local byte slot has");
            if (d.recorded && d.memory != Memory::Stream)
                return fail(0, slot(s) + " is written as it is recorded, which only a frame-local stream slot is");
        }
        return true;
    }

    bool lists() {
        uint32_t next = 0;
        for (uint32_t l = 0; l < g_.lists.size(); ++l) {
            const ListDecl& d = g_.lists[l];
            if (d.passCount == 0) return fail(1, "list " + std::to_string(l) + " is empty");
            if (d.firstPass != next) return fail(1, "list " + std::to_string(l) + " does not follow the previous list");
            next = d.firstPass + d.passCount;
            if (next > g_.passes.size()) return fail(1, "list " + std::to_string(l) + " runs past the graph's passes");
        }
        if (next != g_.passes.size()) return fail(1, "a pass belongs to no list");
        next = 0;
        for (uint32_t s = 0; s < g_.segments.size(); ++s) {
            const SegmentDecl& d = g_.segments[s];
            if (d.listCount == 0) return fail(1, "segment " + std::to_string(s) + " is empty");
            if (d.firstList != next) return fail(1, "segment " + std::to_string(s) + " does not follow the previous segment");
            next = d.firstList + d.listCount;
            if (next > g_.lists.size()) return fail(1, "segment " + std::to_string(s) + " runs past the graph's lists");
        }
        if (next != g_.lists.size()) return fail(1, "a list belongs to no segment");
        return true;
    }

    void perPass() {
        constexpr uint32_t kRenderStages =
            kStageVertex | kStageFragment | kStageColorTarget | kStageDepthTarget | kStageIndirect | kStageTile;
        constexpr uint32_t kTargets = kStageColorTarget | kStageDepthTarget;
        for (uint32_t p = 0; p < g_.passes.size() && err_.empty(); ++p) {
            const PassDecl& d = g_.passes[p];
            const UseDecl* u = g_.uses.data() + d.firstUse;
            // Rule 2.
            for (uint32_t i = 0; i < d.useCount; ++i)
                for (uint32_t j = i + 1; j < d.useCount; ++j)
                    if (u[i].slot == u[j].slot) {
                        fail(2, pass(p) + " names " + slot(u[i].slot) + " twice");
                        return;
                    }
            // Rule 8.
            bool tiles = false;
            for (uint32_t i = 0; i < d.useCount; ++i) {
                const UseDecl& x = u[i];
                const SlotDecl& s = g_.slots[x.slot];
                const std::string where = pass(p) + "'s use of " + slot(x.slot);
                if (d.kind == PassKind::HandOff) {
                    if (s.own != Ownership::EncoderSurface) return void(fail(8, where + ": a hand-off names encoder surfaces only"));
                    if (x.access != Access::Read || x.stages != 0)
                        return void(fail(8, where + ": a hand-off's use is a Read with no stage"));
                    continue;
                }
                if (x.stages == 0) return void(fail(8, where + " names no stage"));
                if ((x.stages & kStageTile) && d.kind != PassKind::Native && d.kind != PassKind::Render)
                    return void(fail(8, where + ": the tile stage is a render or a native pass's only"));
                tiles |= (x.stages & kStageTile) != 0;
                if ((x.stages & kTargets) && s.kind != SlotKind::Texture)
                    return void(fail(8, where + ": a target stage needs a texture slot"));
                if ((x.stages & kStageIndirect) && (x.access != Access::Read || s.kind != SlotKind::Bytes))
                    return void(fail(8, where + ": indirect arguments are a Read of a byte slot"));
                if ((x.stages & kStageStructure) && d.kind != PassKind::BuildStructures)
                    return void(fail(8, where + ": the structure stage is a Build pass's only"));
                if (s.kind == SlotKind::Structure && d.kind != PassKind::BuildStructures &&
                    (x.stages != kStageCompute || x.access != Access::Read))
                    return void(fail(8, where + ": outside a Build pass an acceleration structure is a Read at the "
                                                "compute stage (rays are asked from compute kernels only)"));
                if (d.kind == PassKind::BuildStructures && (x.stages & kStageCopy) &&
                    (x.stages != kStageCopy || x.access != Access::Write || s.kind != SlotKind::Bytes))
                    return void(fail(8, where + ": at the copy stage a Build pass writes compacted sizes, a Write of a "
                                                "byte slot at that stage alone"));
                uint32_t allowed = kStagesPhase1;
                switch (d.kind) {
                    case PassKind::Compute: allowed = kStageCompute | kStageIndirect; break;
                    case PassKind::Render: allowed = kRenderStages; break;
                    case PassKind::Copy:
                    case PassKind::Fill: allowed = kStageCopy; break;
                    case PassKind::BuildStructures: allowed = kStageStructure | kStageCopy; break;
                    default: break;
                }
                if (x.stages & ~allowed) return void(fail(8, where + " names a stage its pass's kind does not have"));
            }
            const std::string tile = std::to_string(d.tileWidth) + " x " + std::to_string(d.tileHeight);
            if (tiles && d.kind == PassKind::Render) {
                if (!tileSizeStated(d.tileWidth, d.tileHeight))
                    return void(fail(8, pass(p) + " has a tile stage and tiles of " + tile + ": 16 x 16 or 32 x 16"));
            } else if (d.tileWidth || d.tileHeight) {
                return void(fail(8, pass(p) + " gives tiles of " + tile + ", which only a Render pass with a tile stage has"));
            }
            if ((d.flags & kPassIndexPinned) && d.kind != PassKind::Render)
                return void(fail(8, pass(p) + " is flagged kPassIndexPinned: only a Render pass draws indexed"));
            if ((d.flags & kPassBuildPinned) && d.kind != PassKind::BuildStructures)
                return void(fail(8, pass(p) + " is flagged kPassBuildPinned: only a Build pass builds"));
            if (d.kind == PassKind::Timestamp && d.useCount != 0) return void(fail(8, pass(p) + ": a timestamp has no use"));
            if (d.kind == PassKind::Fill &&
                (d.useCount != 1 || u[0].access != Access::Write || g_.slots[u[0].slot].kind != SlotKind::Bytes))
                return void(fail(8, pass(p) + ": a fill is one Write of a byte slot"));
            if (d.kind == PassKind::Copy) {
                // A ReadWrite of a texture keeps the levels that the copy doesn't write.
                const auto writes = [&](const UseDecl& x) {
                    return x.access == Access::Write || (x.access == Access::ReadWrite && g_.slots[x.slot].kind == SlotKind::Texture);
                };
                bool ok = d.useCount == 2 && ((u[0].access == Access::Read && writes(u[1])) || (u[1].access == Access::Read && writes(u[0])));
                if (ok)
                    ok = g_.slots[u[0].slot].kind == SlotKind::Bytes || g_.slots[u[1].slot].kind == SlotKind::Bytes;
                if (!ok)
                    return void(fail(8, pass(p) + ": a copy is a Read and a Write, of two byte slots or a texture and a byte slot"));
            }
            // Rule 9.
            if (d.flags & kPassNoAddress)
                for (uint32_t i = 0; i < d.useCount; ++i)
                    if (g_.slots[u[i].slot].kind == SlotKind::Bytes)
                        return void(fail(9, pass(p) + " is handed no address and uses the byte " + slot(u[i].slot)));
        }
    }

    void perSlot() {
        const uint32_t n = uint32_t(g_.slots.size());
        // Uses of each slot in execution order (the pass order).
        std::vector<std::vector<uint32_t>> usesOf(n);
        std::vector<std::vector<uint32_t>> passOf(n);
        for (uint32_t p = 0; p < g_.passes.size(); ++p)
            for (uint32_t i = g_.passes[p].firstUse; i < g_.passes[p].firstUse + g_.passes[p].useCount; ++i) {
                usesOf[g_.uses[i].slot].push_back(i);
                passOf[g_.uses[i].slot].push_back(p);
            }
        for (uint32_t s = 0; s < n && err_.empty(); ++s) {
            const SlotDecl& d = g_.slots[s];
            const std::vector<uint32_t>& us = usesOf[s];
            const bool frame = d.own == Ownership::FrameLocal;
            const bool stream = frame && d.kind == SlotKind::Bytes && d.memory == Memory::Stream;
            bool writes = false;
            for (uint32_t i : us) writes |= g_.uses[i].access != Access::Read;
            const Access first = us.empty() ? Access::Read : g_.uses[us[0]].access;
            // Rule 5.
            if ((d.carried || d.kept) && !frame) return void(fail(5, slot(s) + " is carried or kept and not frame-local"));
            if ((d.carried || d.kept) && stream) return void(fail(5, slot(s) + " is a stream slot, which is neither carried nor kept"));
            if (us.empty() && !(d.carried && d.kept)) return void(fail(5, slot(s) + " has no use and does not pass through"));
            // Rule 4.
            if (stream && writes) return void(fail(4, slot(s) + " is a stream slot with a writing use"));
            // Rule 3.
            if (frame && !d.carried && !stream && !us.empty() && first != Access::Write)
                return void(fail(3, slot(s) + " is not carried and its first use is not a Write"));
            // Rule 6.
            if (d.produced && d.own != Ownership::SharedDerived) return void(fail(6, slot(s) + " is produced and not shared-derived"));
            if (d.own == Ownership::SharedDerived && !d.produced && writes)
                return void(fail(6, slot(s) + " is a product read here and has a writing use"));
            if (d.own == Ownership::SharedDerived && d.produced && first != Access::Write)
                return void(fail(6, slot(s) + " is produced here and its first use is not a Write"));
            // Rule 7.
            if (d.own == Ownership::EncoderSurface) {
                if (first != Access::Write) return void(fail(7, slot(s) + " is an encoder surface whose first use is not a Write"));
                uint32_t handOffs = 0, at = 0;
                for (size_t k = 0; k < us.size(); ++k)
                    if (g_.passes[passOf[s][k]].kind == PassKind::HandOff) ++handOffs, at = uint32_t(k);
                if (handOffs != 1) return void(fail(7, slot(s) + " is named by " + std::to_string(handOffs) + " hand-offs, not one"));
                if (at + 1 != us.size()) return void(fail(7, slot(s) + " is used after its hand-off"));
            }
            // Rule 10.
            if (d.kind == SlotKind::Texture && (d.texture.usage & kTexTransient)) {
                if (!frame || d.kept || d.carried) return void(fail(10, slot(s) + " is transient and not a frame-local slot of one graph"));
                bool whole = !us.empty();
                for (size_t k = 0; whole && k < us.size(); ++k) {
                    const PassKind kind = g_.passes[passOf[s][k]].kind;
                    whole = g_.uses[us[k]].access == Access::Write && (kind == PassKind::Render || kind == PassKind::Native);
                }
                if (!whole) return void(fail(10, slot(s) + " is transient and has a use that is no Write of a render or native pass"));
            }
        }
    }
};

}  // namespace

std::string validate(const PassGraph& g) { return Checker(g, nullptr).run(); }
std::string validate(const PassGraph& g, const GraphLabels& labels) { return Checker(g, &labels).run(); }

}  // namespace palladion::gpu
