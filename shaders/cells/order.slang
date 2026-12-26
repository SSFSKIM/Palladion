// Items by their keys: eight bits a pass, from the lowest on, those of one key in the order they came in. Each pass counts how
// many of a block have each digit, sums over the blocks before it, and puts every item in its place. It has no waves and
// nothing that waits on another group, so it is the same on every device.
#include "work.slang"

groupshared uint gCount[256];
groupshared uint gSum[512];

uint64_t* fromKeys() { return g.swapped != 0 ? g.work->keysOther : g.work->keys; }
uint64_t* toKeys() { return g.swapped != 0 ? g.work->keys : g.work->keysOther; }
uint digitOf(uint64_t key) { return uint(key >> (8 * g.pass_)) & 255; }

// How many blocks of items there are, for the passes after it.
[shader("compute")]
[numthreads(1, 1, 1)]
void csGiven() {
    Work* w = g.work;
    setArgs(w->args, kArgsBlocks, upTo(w->items[0], kBlock));
}

[shader("compute")]
[numthreads(256, 1, 1)]
void csCount(uint3 group: SV_GroupID, uint lane: SV_GroupIndex) {
    Work* w = g.work;
    const uint many = w->items[0];
    gCount[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    for (uint k = 0; k < kBlock / 256; ++k) {
        const uint i = group.x * kBlock + k * 256 + lane;
        if (i < many) InterlockedAdd(gCount[digitOf(fromKeys()[i])], 1);
    }
    GroupMemoryBarrierWithGroupSync();
    w->counts[group.x * 256 + lane] = gCount[lane];
}

// The sum of gSum over the lanes before each. `half`: which half of it holds the numbers.
uint before(uint lane, uint own) {
    gSum[lane] = own;
    uint half_ = 0;
    for (uint by = 1; by < 256; by *= 2) {
        GroupMemoryBarrierWithGroupSync();
        const uint v = gSum[half_ + lane] + (lane >= by ? gSum[half_ + lane - by] : 0);
        half_ ^= 256;
        gSum[half_ + lane] = v;
    }
    GroupMemoryBarrierWithGroupSync();
    return gSum[half_ + lane] - own;
}

// A group a digit: what of it lies in the blocks before each, in place of how many each has; and how many there are in all.
[shader("compute")]
[numthreads(256, 1, 1)]
void csBefore(uint3 group: SV_GroupID, uint lane: SV_GroupIndex) {
    Work* w = g.work;
    const uint blocks = upTo(w->items[0], kBlock), each = upTo(blocks, 256), first = lane * each, end = min(first + each, blocks);
    uint own = 0;
    for (uint b = first; b < end; ++b) own += w->counts[b * 256 + group.x];
    uint sum = before(lane, own);
    if (lane == 255) w->counts[w->blocks * 256 + group.x] = sum + own;
    for (uint b = first; b < end; ++b) {
        const uint of = w->counts[b * 256 + group.x];
        w->counts[b * 256 + group.x] = sum;
        sum += of;
    }
}

groupshared uint gMask[256 * 8];  // by digit: which lanes hold one
groupshared uint gTo[256];

[shader("compute")]
[numthreads(256, 1, 1)]
void csPlace(uint3 group: SV_GroupID, uint lane: SV_GroupIndex) {
    Work* w = g.work;
    const uint many = w->items[0];
    gTo[lane] = before(lane, w->counts[w->blocks * 256 + lane]) + w->counts[group.x * 256 + lane];
    for (uint k = 0; k < kBlock / 256; ++k) {
        for (uint j = 0; j < 8; ++j) gMask[8 * lane + j] = 0;
        GroupMemoryBarrierWithGroupSync();
        const uint i = group.x * kBlock + k * 256 + lane;
        const bool there = i < many;
        uint64_t key = 0;
        uint digit = 0;
        if (there) {
            key = fromKeys()[i], digit = digitOf(key);
            InterlockedOr(gMask[8 * digit + lane / 32], 1u << (lane & 31));
        }
        GroupMemoryBarrierWithGroupSync();
        if (there) {
            uint to = gTo[digit] + countbits(gMask[8 * digit + lane / 32] & ((1u << (lane & 31)) - 1));
            for (uint j = 0; j < lane / 32; ++j) to += countbits(gMask[8 * digit + j]);
            toKeys()[to] = key;
            const uint item = g.pass_ == 0 ? i : (g.swapped != 0 ? w->orderOther : w->order)[i];
            (g.swapped != 0 ? w->order : w->orderOther)[to] = item;
        }
        GroupMemoryBarrierWithGroupSync();
        uint had = 0;
        for (uint j = 0; j < 8; ++j) had += countbits(gMask[8 * lane + j]);
        gTo[lane] += had;
    }
}
