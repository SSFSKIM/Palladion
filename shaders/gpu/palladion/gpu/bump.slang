// The bump allocator (gpu.h, SegmentEvent::reject): a slot's words handed out to requests made by many threads at
// once, with an exact count of what did not fit. A request that finds the slot exhausted takes its increment back and
// adds itself to a 64-bit count of what was refused (two words and a carry), so `used` never passes `capacity` once
// every request has returned, nothing wraps, and the demand read back (used + refused) is exact: an owner sizes its
// retry from it.
//
// `used` may stand above `capacity` while refused requests are in flight, by at most their sum: the owner keeps
// capacity plus the largest request times the requests that can be in flight at once below 2^32.
module bump;

public struct BumpCounter {
    public uint used;       // words handed out
    public uint capacity;   // words the slot holds (the CPU sets it)
    public uint refusedLo;  // words refused, low word
    public uint refusedHi;  // and high word
};

static const uint kRefused = 0xFFFFFFFFu;

// The first word of `words` taken for this request, or kRefused.
public uint bumpTake(BumpCounter* c, uint words) {
    uint old;
    InterlockedAdd(c->used, words, old);
    if (old <= c->capacity && words <= c->capacity - old) return old;
    uint back;
    InterlockedAdd(c->used, 0u - words, back);
    uint lo;
    InterlockedAdd(c->refusedLo, words, lo);
    if (lo + words < lo) {  // this add wrapped the low word: exactly one request sees each wrap
        uint hi;
        InterlockedAdd(c->refusedHi, 1u, hi);
    }
    return kRefused;
}

public bool bumpRefused(uint taken) { return taken == kRefused; }
