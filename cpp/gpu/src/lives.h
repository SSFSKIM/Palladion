// Where a recording's slots lie in memory they share, by the passes in which each lives (gpu.h, "Slots that share
// memory"): a pure function of the graph and of the sizes the backend gives its textures. It places slots inside one block
// of each kind of memory; where that block lies is its caller's. What a frame reserves for a graph, what a growth for it
// asks, what record places and the dependencies it records all come from here, so they cannot differ.
#pragma once

#include "derive.h"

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
// Lives whose steps meet never overlap in memory. Deterministic.
Packed pack(std::span<const Life>);

constexpr uint64_t kApart = ~uint64_t(0);

struct Layout {
    std::shared_ptr<const Derivation> derived;  // with the dependencies that sharing adds
    std::vector<uint64_t> offset;               // per slot: its place in its kind's block, or kApart: memory of its own
    struct Block {
        uint64_t bytes = 0, align = 1, live = 0, apart = 0;
        uint32_t slots = 0;
    };
    std::array<Block, kLifeKinds> block;
    uint32_t waits = 0, waitsApart = 0;  // the passes that wait, and those that would without sharing
};
// Whether a slot of a graph may share: GPU-only memory of the frame's own that holds nothing before the graph or after it.
// Not a Structure's: the device keeps objects by where one lies.
bool shares(const SlotDecl&);
// Its size and alignment for a slot that shares; of 0 bytes, it takes none.
using Footprint = std::function<Life(const SlotDecl&)>;
// `base`: the graph's own derivation (Memo), valid. No slot shares where `on` is false.
std::shared_ptr<const Layout> layoutOf(const PassGraph&, std::shared_ptr<const Derivation> base, const Footprint&, bool on);

}  // namespace palladion::gpu::detail
