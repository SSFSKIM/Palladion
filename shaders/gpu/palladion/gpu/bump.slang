// The bump allocator (gpu.h, "The bump helper"; the design's 4.6 as ruled on 2026-12-12; the plan's residues 31 and
// 35): a pool's words handed out to requests many threads make at once, one atomic 32-bit add per request and no loop.
// Two forms, each a kernel's to declare at record (gpu.h, BumpPool::form):
//
// bumpTake, the unguarded add (compute stages). A request of n words adds n to the use counter and is granted
// [old, old + n) when old + n is within the capacity, refused otherwise. An increment is never taken back, so the
// ranges granted are disjoint whatever the sizes and the interleaving. The demand is the use counter plus the demand
// counter; the pool overflowed when the use counter passed the capacity. Sound while the use counter cannot wrap, which
// the layer checks at record: capacity + threads x largest request < 2^32.
//
// bumpTakeGuarded, the guarded add (any stage; required at a rasterised one, whose invocations no recording call
// knows). It reads the use counter first and, when that is at or beyond the capacity, makes no add; otherwise it makes
// the one add, granted when the counter before it is at most capacity - n. Every refused request, either way, adds its
// size to the demand counter. The pool overflowed when the demand counter is non-zero, and a retry is sized by the
// capacity plus the demand counter, so correctness does not rest on the use counter not wrapping (gpu.h); the record-
// time check takes a stated bound on invocations in flight (kBumpInFlight).
//
// Either way, a refused thread makes no further request of that pool in that pass, writes nothing through the refused
// request, and calls bumpRest once with what it would still have asked (an Exact kernel) or not at all (LowerBound).
// An indirect dispatch's kernel guards its declared maximum thread count, pushed to it, before touching memory.
module bump;

public struct BumpCounter {
    public uint used;      // the use counter
    public uint capacity;  // words the pool holds (the CPU sets it)
    public uint restLo;    // the demand counter, low word
    public uint restHi;    // and high word
};

static const uint kRefused = 0xFFFFFFFFu;

// Adds `words` to the demand counter, carrying into its high word.
void countDemand(BumpCounter* c, uint words) {
    uint lo;
    InterlockedAdd(c->restLo, words, lo);
    if (lo + words < lo) InterlockedAdd(c->restHi, 1u);  // this add wrapped the low word: exactly one thread sees it
}

// The unguarded add: the first word of `words` granted to this request, or kRefused.
public uint bumpTake(BumpCounter* c, uint words) {
    uint old;
    InterlockedAdd(c->used, words, old);
    const uint capacity = c->capacity;
    return old <= capacity && words <= capacity - old ? old : kRefused;
}

// The guarded add: the first word of `words` granted to this request, or kRefused (its size then counted as demand).
// The first read is a plain one: whatever it returns, the add's own return decides, and a value at or past the capacity
// refuses and counts the request, which only condemns the pass.
public uint bumpTakeGuarded(BumpCounter* c, uint words) {
    const uint capacity = c->capacity;
    if (c->used < capacity) {
        uint old;
        InterlockedAdd(c->used, words, old);
        if (words <= capacity && old <= capacity - words) return old;
    }
    countDemand(c, words);
    return kRefused;
}

// After a refusal, once: what this thread would still have asked of the pool past its refused request.
public void bumpRest(BumpCounter* c, uint words) {
    if (words != 0) countDemand(c, words);
}

public bool bumpRefused(uint taken) { return taken == kRefused; }
