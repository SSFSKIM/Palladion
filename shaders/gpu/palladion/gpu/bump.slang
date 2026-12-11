// The bump allocator (gpu.h, SegmentEvent::reject; the plan's residue 31): a slot's words handed out to requests made
// by many threads at once. It never wraps and never hands out overlapping words: its use counter only grows, counted
// in 64 bits, a request that does not fit whole is refused, and the counter read back is the exact demand a retry is
// sized from.
//
// Two counters. `demand` (two words and a carry) is the use counter: every request adds its words, fitting or not, so
// once every request has returned it is the exact demand, and each wrap of its low word is carried by the one request
// whose add wrapped it. `claimed` is the cursor the words are handed out from: a request takes [old, old + words) by a
// compare-and-swap of `claimed` from old to old + words, and only when that range ends within the capacity, so
// `claimed` only grows, never passes the capacity and never wraps, and the ranges are disjoint. Each loop of the swap
// either claims or sees `claimed` grown, so it ends. (A fetch-and-add taken back on failure hands two requests the
// same words when the take-back lands between two others' adds.)
module bump;

public struct BumpCounter {
    public uint demandLo;  // words asked for, low word
    public uint demandHi;  // and high word
    public uint claimed;   // words handed out; at most `capacity`
    public uint capacity;  // words the slot holds (the CPU sets it)
};

static const uint kRefused = 0xFFFFFFFFu;

// Adds `words` to the demand.
public void bumpCount(BumpCounter* c, uint words) {
    uint lo;
    InterlockedAdd(c->demandLo, words, lo);
    if (lo + words < lo) {  // this add wrapped the low word: exactly one request sees each wrap
        uint hi;
        InterlockedAdd(c->demandHi, 1u, hi);
    }
}

// The first word of `words` taken for this request, or kRefused.
public uint bumpTake(BumpCounter* c, uint words) {
    bumpCount(c, words);
    const uint capacity = c->capacity;
    uint old;
    InterlockedAdd(c->claimed, 0u, old);  // an atomic read
    while (old <= capacity && words <= capacity - old) {
        uint seen;
        InterlockedCompareExchange(c->claimed, old, old + words, seen);
        if (seen == old) return old;
        old = seen;  // grown since: try again from there
    }
    return kRefused;
}

public bool bumpRefused(uint taken) { return taken == kRefused; }
