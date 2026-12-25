// Where a recording's slots lie in memory they share, by the passes in which each lives (gpu.h, "Slots that share
// memory"): a pure function of the graph and of the sizes the backend gives its textures. It places slots inside one block
// of each kind of memory; where that block lies is its caller's. What a frame reserves for a graph, what a growth for it
// asks, what record places and the dependencies it records all come from here, so they cannot differ.
#pragma once

#include "derive.h"

#include <algorithm>
#include <array>
#include <functional>
#include <span>

namespace palladion::gpu::detail {

// The kinds of memory in which slots share: byte slots, and textures.
enum class LifeKind : uint8_t { Bytes, Textures };
constexpr size_t kLifeKinds = 2;

struct Life {
    uint32_t first = 0, last = 0;  // the steps in which it is used (Derivation::step)
    uint64_t bytes = 0, align = 1;
};
struct Packed {
    std::vector<uint64_t> offset;  // per life
    uint64_t bytes = 0;            // the end of the last
    uint64_t align = 1;            // a multiple of each of theirs
    uint64_t live = 0;             // the most that lives in one step: no placement takes less
    uint64_t apart = 0;            // what they take side by side
};
// Where a thing of `bytes` can begin at or after `at`: aligned, and with `border` across no multiple of it (a thing larger than
// the border begins at one).
inline uint64_t fitAt(uint64_t at, uint64_t bytes, uint64_t align, uint64_t border) {
    at = (at + align - 1) / align * align;
    if (!border || at / border == (at + std::max<uint64_t>(bytes, 1) - 1) / border || at % border == 0) return at;
    return ((at / border + 1) * border + align - 1) / align * align;
}
// Lives whose steps meet never overlap in memory; nothing lies across a multiple of `border` (0: none), and the bytes left
// free before one count. Deterministic.
Packed pack(std::span<const Life>, uint64_t border = 0);

constexpr uint64_t kApart = ~uint64_t(0);

// Which memory a slot shares in: none (one of its own), the frame's, or the queue's (gpu.h, "The queue's memory"). Slots of
// two of them never share.
enum class LifeClass : uint8_t { Apart, Frame, Queue };
constexpr size_t kLifeClasses = 2;  // those that share

struct Layout {
    std::shared_ptr<const Derivation> derived;  // with the dependencies that sharing adds
    std::vector<LifeClass> of;                  // per slot
    std::vector<uint64_t> offset;               // per slot: its place in its block; none, apart: kApart
    struct Block {
        uint64_t bytes = 0, align = 1, live = 0, apart = 0;  // Packed's
        uint32_t slots = 0;
    };
    Block block[kLifeClasses][kLifeKinds];
    const Block& blockOf(LifeClass c, LifeKind k) const { return block[size_t(c) - 1][size_t(k)]; }
    uint32_t sharing = 0;                // the slots with bytes that another has too, before or after
    uint32_t waits = 0, waitsApart = 0;  // the passes that wait, and those that would without sharing
};
inline LifeKind lifeKindOf(const SlotDecl& d) { return d.kind == SlotKind::Texture ? LifeKind::Textures : LifeKind::Bytes; }
// Whether a slot of a graph may share: GPU-only memory of the frame's own that holds nothing before the graph or after it.
// Not a Structure's: the device keeps objects by where one lies.
bool shares(const SlotDecl&);
// Its size and alignment for a slot that shares; of 0 bytes, it takes none.
using Footprint = std::function<Life(const SlotDecl&)>;
// `base`: the graph's own derivation (Memo), valid. `of`: per slot its class; empty: every slot lies apart. Without
// `share`, a class's slots lie in its block side by side. `textureBorder`: pack's, for textures, from their block's start.
std::shared_ptr<const Layout> layoutOf(const PassGraph&, std::shared_ptr<const Derivation> base, const Footprint&, std::vector<LifeClass> of,
                                       bool share, uint64_t textureBorder = 0);

}  // namespace palladion::gpu::detail
