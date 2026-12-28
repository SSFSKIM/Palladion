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
// knows). It reads the use counter first, by an atomic load, and, when that is at or beyond the capacity, makes no add;
// otherwise it makes the one add, granted when the counter before it is at most capacity - n. A request refused at the
// read adds its size to the demand counter; one refused after its add adds only its part beyond the capacity, the use
// counter holding the rest. The pool overflowed when the demand counter is non-zero, and capacity + demand counter is
// the demand, so correctness does not rest on the use counter not wrapping (gpu.h); the record-time check takes a
// stated bound on invocations in flight (kBumpInFlight).
//
// Either way, a refused thread makes no further request of that pool in that pass, writes nothing through the refused
// request, and calls bumpRest once with what it would still have asked (an Exact kernel) or not at all (LowerBound).
// An indirect dispatch's kernel guards its declared maximum thread count, pushed to it, before touching memory.
module bump;

public struct BumpCounter {
    public Atomic<uint> used;  // the use counter: every access atomic (device scope, relaxed)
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
    const uint old = c->used.add(words, MemoryOrder.Relaxed);
    const uint capacity = c->capacity;
    return old <= capacity && words <= capacity - old ? old : kRefused;
}

// The guarded add: the first word of `words` granted to this request, or kRefused (what it adds to the demand counter
// then counted). The read is an atomic load, as the other threads' adds to the word are atomic: whatever it returns, a
// value below the capacity leads to the add, whose own return decides.
public uint bumpTakeGuarded(BumpCounter* c, uint words) {
    const uint capacity = c->capacity;
    if (c->used.load(MemoryOrder.Relaxed) >= capacity) {
        countDemand(c, words);  // no add: the whole request
        return kRefused;
    }
    const uint before = c->used.add(words, MemoryOrder.Relaxed);
    if (words <= capacity && before <= capacity - words) return before;
    // Refused after its add: the use counter took the part within the capacity, the demand counter takes the rest.
    countDemand(c, before >= capacity ? words : before + words - capacity);
    return kRefused;
}

// After a refusal, once: what this thread would still have asked of the pool past its refused request.
public void bumpRest(BumpCounter* c, uint words) {
    if (words != 0) countDemand(c, words);
}

public bool bumpRefused(uint taken) { return taken == kRefused; }
