// The tree over items in the order of their keys: leaves and cells as stretches of it, and the pairs above the cells by their
// keys' shared beginnings (Karras 2012). Each cell and each pair is found by itself, so it is the same in every run.
#include "work.slang"

groupshared uint gHeads[kRuns];
groupshared uint gSum[512];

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
uint64_t* keysOf() { return g.swapped != 0 ? g.work->keysOther : g.work->keys; }
// The smallest size whose cells begin at item i, counted in doublings; kGrowths + 1 and more: all of them do.
uint beginsAt(uint i) {
    if (i == 0) return kGrowths + 1;
    const uint differs = uint(63 - sharedBits(keysOf()[i], keysOf()[i - 1]));  // the highest bit that does
    return keysOf()[i] == keysOf()[i - 1] ? ~0u : min(differs / 3, kGrowths + 1);
}

// Of a block, how many leaves would begin in it at each size.
[shader("compute")]
[numthreads(256, 1, 1)]
void csRuns(uint3 group: SV_GroupID, uint lane: SV_GroupIndex) {
    Work* w = g.work;
    if (lane < kRuns) gHeads[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    for (uint k = 0; k < kBlock / 256; ++k) {
        const uint i = group.x * kBlock + 4 * lane + k;
        if (i >= w->items[0] || keysOf()[i] == kNoKey) break;
        InterlockedAdd(gHeads[kGrowths + 3], 1);
        const uint s = beginsAt(i);
        if (s != ~0u) InterlockedAdd(gHeads[min(s, kGrowths)], 1);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane <= kGrowths) {
        uint all = 0;
        for (uint s = lane; s <= kGrowths; ++s) all += gHeads[s];
        w->runs[group.x * kRuns + lane] = all;
    }
    if (lane == kGrowths + 3) w->runs[group.x * kRuns + lane] = gHeads[lane];
}

// The smallest size at which leaves and cells fit, where each block's begin, and how much there is for the passes after it.
[shader("compute")]
[numthreads(256, 1, 1)]
void csRoom(uint lane: SV_GroupIndex) {
    Work* w = g.work;
    const uint blocks = upTo(w->items[0], kBlock), each = upTo(blocks, 256), first = lane * each, end = min(first + each, blocks);
    if (lane < kRuns) gHeads[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    for (uint s = 0; s < kRuns; ++s) {
        if (s == kGrowths + 1 || s == kGrowths + 2) continue;
        uint own = 0;
        for (uint b = first; b < end; ++b) own += w->runs[b * kRuns + s];
        InterlockedAdd(gHeads[s], own);
    }
    GroupMemoryBarrierWithGroupSync();
    uint growth = 0;
    while (growth + 1 < kGrowths && (gHeads[growth] > w->leafRoom || gHeads[growth + 1] > w->room)) ++growth;
    // Where no size holds them all, each cell is one leaf, and the last that there is room for has all the items after it.
    const bool fits = gHeads[growth] <= w->leafRoom && gHeads[growth + 1] <= w->room;
    const uint cells = min(gHeads[growth + 1], min(w->room, w->leafRoom)), leaves = fits ? gHeads[growth] : cells;
    for (uint k = 0; k < 2; ++k) {
        uint own = 0;
        for (uint b = first; b < end; ++b) own += w->runs[b * kRuns + growth + (fits ? k : 1)];
        uint sum = before(lane, own);
        for (uint b = first; b < end; ++b) {
            const uint of = w->runs[b * kRuns + growth + (fits ? k : 1)];
            // Its own two numbers come last, and are read no more as counts: `growth + k` is below them.
            w->runs[b * kRuns + kGrowths + 1 + k] = sum;
            sum += of;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane != 0) return;
    Head h;
    h.items = gHeads[kGrowths + 3], h.growth = growth, h.leaves = leaves, h.cells = cells, h.pairs = max(cells, 1u) - 1;
    h.root = cells == 0 ? ~0u : cells == 1 ? w->room : 0, h.room = w->room, h.leafRoom = w->leafRoom;
    *w->head = h;
    setArgs(w->args, kArgsLeaves, upTo(leaves, 64)), setArgs(w->args, kArgsCells, upTo(cells, 64)), setArgs(w->args, kArgsAll, upTo(h.pairs + cells + leaves, 64));
}

[shader("compute")]
[numthreads(256, 1, 1)]
void csLeaves(uint3 group: SV_GroupID, uint lane: SV_GroupIndex) {
    Work* w = g.work;
    const uint many = w->head->items, growth = w->head->growth, leaves = w->head->leaves;
    const bool one = leaves == w->head->cells;  // each cell is one leaf
    uint begins[4], own = 0;  // leaves, and cells from bit 16 on
    for (uint k = 0; k < 4; ++k) {
        const uint i = group.x * kBlock + 4 * lane + k;
        const uint s = i < many ? beginsAt(i) : ~0u;
        begins[k] = s == ~0u || s < growth || (one && s == growth) ? 0 : s > growth ? 0x10001u : 1u;
        own += begins[k];
    }
    uint had = before(lane, own);
    const uint leaf0 = w->runs[group.x * kRuns + kGrowths + 1], cell0 = w->runs[group.x * kRuns + kGrowths + 2];
    for (uint k = 0; k < 4; ++k) {
        if (begins[k] == 0) continue;
        const uint i = group.x * kBlock + 4 * lane + k, leaf = leaf0 + (had & 0xffff);
        had += begins[k];
        const uint cell = cell0 + (had >> 16) - 1;
        if (leaf >= leaves) continue;  // no size held them all
        w->leaves[leaf].first = i, w->leaves[leaf].cell = cell;
        if (begins[k] > 1) w->cells[cell].first = leaf, w->cellKeys[cell] = keysOf()[i] >> (3 * growth + 3);
    }
}

// How many items each leaf holds.
[shader("compute")]
[numthreads(64, 1, 1)]
void csEnds(uint3 id: SV_DispatchThreadID) {
    Work* w = g.work;
    if (id.x >= w->head->leaves) return;
    w->leaves[id.x].count = (id.x + 1 < w->head->leaves ? w->leaves[id.x + 1].first : w->head->items) - w->leaves[id.x].first;
}

int shared(Work* w, int a, int b) { return b < 0 || b >= int(w->head->cells) ? -1 : sharedBits(w->cellKeys[a], w->cellKeys[b]); }

// Each cell, and the pair of its number.
[shader("compute")]
[numthreads(64, 1, 1)]
void csPairs(uint3 id: SV_DispatchThreadID) {
    Work* w = g.work;
    const uint cells = w->head->cells;
    if (id.x >= cells) return;
    const uint shift = 3 * w->head->growth + 3;
    const uint64_t key = w->cellKeys[id.x];
    w->cells[id.x].count = (id.x + 1 < cells ? w->cells[id.x + 1].first : w->head->leaves) - w->cells[id.x].first;
    w->cells[id.x].body = 3 * w->bits < 64 ? uint(key >> (3 * w->bits - shift)) : 0;
    w->cells[id.x].name = hash(uint(key) ^ hash(uint(key >> 32) + 32 * shift));
    if (id.x + 1 >= cells) return;
    const int k = int(id.x), way = shared(w, k, k + 1) > shared(w, k, k - 1) ? 1 : -1, least = shared(w, k, k - way);
    int reach = 2;
    while (shared(w, k, k + reach * way) > least) reach *= 2;
    int far = 0;
    for (int t = reach / 2; t > 0; t /= 2)
        if (shared(w, k, k + (far + t) * way) > least) far += t;
    const int end = k + far * way, first = min(k, end), last = max(k, end), all = shared(w, first, last);
    int split = first, step = last - first;
    do {
        step = (step + 1) / 2;
        if (split + step < last && shared(w, first, split + step) > all) split += step;
    } while (step > 1);
    Pair p;
    p.left = split == first ? w->room + uint(split) : uint(split);
    p.right = split + 1 == last ? w->room + uint(last) : uint(split + 1);
    p.first = uint(first), p.last = uint(last);
    w->pairs[k] = p;
    w->levels[k] = uint64_t(kLevels - 1 - uint(all) / kSharedSteps);
}

// Where the pairs of each level lie in `levelOrder`, whose digits' sums are the order's.
[shader("compute")]
[numthreads(1, 1, 1)]
void csLevels() {
    Work* w = g.work;
    uint sum = 0;
    for (uint l = 0; l < kLevels; ++l) {
        const uint of = w->head->pairs != 0 ? w->counts[w->blocks * 256 + l] : 0;
        w->levelStarts[l] = sum, sum += of;
        setArgs(w->args, kArgsLevels + l, upTo(of, 64));
    }
}
