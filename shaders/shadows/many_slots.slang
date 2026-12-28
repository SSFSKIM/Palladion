// What the kernels of many lamps share about a tile's slots (many_arrives.slang has the slots themselves): a surface's shares by slot,
// which lamp a slot is for, and what another tile knows of the same lamps.
#pragma once
#include "many_arrives.slang"

// The head of `work`: how many surfaces ask for themselves and how many of those are taken; the most of `rest` that a pixel
// names; how many asked for a ManyAlone; and what there was room for of the three. Then what was asked, for who measures.
static const uint kOwnMany = 7u, kTaken = 8u, kRestMost = 9u, kAlones = 10u, kGivenOwn = 11u, kGivenRest = 12u, kGivenAlone = 13u, kAskedSlots = 14u, kAskedRays = 15u, kWorkHead = 16u;
// Of a surface that asks for itself, two words: its pixel; and its number there, 2 bits, along which way it goes on to share,
// 2, whether it has none of the tile's slots and asks all lamps, 1, and for each slot by how many rays it asks, 3 bits (raysOf).
static const uint kAsksAll = 1u << 4, kRaysAt = 5u;
// Lists a surface that asks for itself.
bool opensOwn(uint o) { return (o & (o < 32768u ? 63u : 255u)) == 0u; }
void listFor(uint* work, uint* owns, uint* list, uint room, uint2 p, uint what) {
    uint o;
    InterlockedAdd(work[kOwnMany], 1u, o);
    if (o >= room) return;
    if (opensOwn(o)) InterlockedAdd(owns[0], 1u);
    list[2u * o] = p.x | p.y << 16, list[2u * o + 1u] = what;
}
float shareIn(uint2 light, uint k) { return float(tenBits(light, k)) * (1.0 / 1023.0); }
uint2 inTen(uint v, uint k) { return k < 3u ? uint2(v << (10u * k), 0u) : uint2(0u, v << (10u * (k - 3u))); }

// The share of a slot whose lamp a surface doesn't face, and so has asked nothing of: as good as none, in this number of the ten bits. A
// second view, whose surfaces lie a little otherwise, asks for itself what the first so says that it doesn't know (many_first.slang).
static const uint kNotAskedShare = 1u;
uint2 packShare(float v, uint k) {  // of what was asked, so never that number
    const uint share = uint(saturate(v) * 1023.0 + .5);
    return inTen(share == kNotAskedShare ? 0u : share, k);
}

// The lamps of a tile's slots, and how a ray of the last one finds whose it is where more than one share that.
struct Slots {
    uint2 names, rest;
    uint many;
    uint lamp(uint k) { return slotLamp(names, k) - 1u; }
    uint part(uint k) { return slotPart(names, k); }
    bool shared(uint k) { return k == kLastSlot && any(rest != 0u); }
};
Slots slotsOf(ManyTile t) {
    Slots o = { t.slots, t.rest, 0u };
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) if (slotLamp(t.slots, k) != 0u) o.many = k + 1u;
    if (any(t.rest != 0u)) o.many = kSlots;
    return o;
}
// What another tile knows of this one's lamps: for each slot of this, four bits: its slot there; or that all of the lamp's
// light arrives, or none; or that its blocks know; or that the two can't be compared.
static const uint kThereOpen = 6u, kThereDark = 7u, kThereBlocks = 8u, kThereNot = 9u;
uint thereOf(Slots mine, ManyTile t) {
    uint o = 0u;
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) {
            if (k >= mine.many) continue;
        uint v = kThereDark;
        if (mine.shared(k)) v = any(t.rest != 0u) ? kLastSlot : kThereNot;
        else {
            const uint name = tenBits(mine.names, k), lamp = (name & 127u) - 1u;
            if (name == 0u) v = kThereNot;
            else if (hasLamp(t.open, lamp)) v = kThereOpen;
            else if (hasLamp(t.part, lamp)) v = kThereBlocks;
            else if (hasLamp(t.rest, lamp)) v = kLastSlot;
            else [ForceUnroll] for (uint j = 0; j < kSlots; ++j)  // the same part, or its both
                if (slotLamp(t.slots, j) == lamp + 1u && (tenBits(t.slots, j) == name || slotPart(t.slots, j) != 2u)) v = j;
        }
        o |= v << (4u * k);
    }
    return o;
}
static const uint kSame = 0x543210u;
