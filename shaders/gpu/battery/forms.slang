// Kernels whose addresses or indices come from memory (forms.slang has no mutation-safe mark: no negative control runs
// it, and a mutated device on an Apple GPU refuses it): every pointer form the layer's Slang allows, and the bump
// allocator, whose writes go where a counter in GPU memory says (basics_test.cpp).
import palladion.gpu.table;
import palladion.gpu.bump;

// The pointer forms the layer's Slang allows (the plan's M2, "Pointer forms"): a pointer in the pushed block, a pointer
// field read from memory, indexing through a pointer, a store through a pointer read from memory, and a handle from a
// table index.
struct Node {
    uint value;
    uint pad;
    uint* target;  // where this node's result goes
};
struct PointerPush {
    Node* nodes;      // a pointer in the pushed block
    uint64_t table;   // Device::tableAddress()
    uint n;
    uint tableIndex;  // a resident texture of n texels in one row
    uint width;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<PointerPush> gPointer;

[shader("compute")]
[numthreads(64, 1, 1)]
void csPointers(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x;
    if (i >= gPointer.n) return;
    const Node node = gPointer.nodes[i];  // indexing
    const Texture2D<uint> tex = tableHandle<Texture2D<uint>>(gPointer.table, gPointer.tableIndex);
    const uint texel = tex.Load(int3(int(i % gPointer.width), int(i / gPointer.width), 0));
    node.target[i] = node.value * 3u + texel;  // a pointer field read from memory, and a store through it
}

// The bump allocator: thread i asks for (i % 5) + 1 words and writes its words where it got them. `takeBack` runs the
// form gpu.h rules out (a fetch-and-add, taken back on failure), the test's own negative control: it can hand two
// requests the same words.
struct BumpPush {
    BumpCounter* counter;
    uint* pool;
    uint n;
    uint takeBack;
};
[[vk::push_constant]] ConstantBuffer<BumpPush> gBump;

// The take-back form's three atomic steps, so a test can also run them in an order it chooses.
uint takeBackAdd(BumpCounter* c, uint words) {
    bumpCount(c, words);
    uint old;
    InterlockedAdd(c->claimed, words, old);
    return old;
}
bool takeBackFits(BumpCounter* c, uint old, uint words) { return old <= c->capacity && words <= c->capacity - old; }
void takeBackReturn(BumpCounter* c, uint words) {
    uint back;
    InterlockedAdd(c->claimed, 0u - words, back);
}

uint takeBackForm(BumpCounter* c, uint words) {
    const uint old = takeBackAdd(c, words);
    if (takeBackFits(c, old, words)) return old;
    takeBackReturn(c, words);
    return 0xFFFFFFFFu;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csBump(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gBump.n) return;
    const uint words = t.x % 5u + 1u;
    const uint at = gBump.takeBack != 0 ? takeBackForm(gBump.counter, words) : bumpTake(gBump.counter, words);
    if (bumpRefused(at)) return;
    for (uint k = 0; k < words; ++k) gBump.pool[at + k] = t.x + 1u;
}


// The interleaving that breaks the take-back form, scripted in one thread so it happens on every executor and every
// run: with 2 of 10 words handed out, A (10 words) adds and does not fit; B (5) adds and does not fit; A takes its 10
// back; C (3) adds and fits, taking [7, 10); B takes its 5 back; D (4) adds and fits, taking [5, 9), which overlaps C's.
// The same four requests in the same order through bumpTake: A refused, B takes [2, 7), C [7, 10), D refused.
struct ScriptPush {
    BumpCounter* takeBack;  // both counters start at claimed 2, capacity 10
    BumpCounter* rule;
    uint* out;              // the four requests' first words (kRefused: refused), the take-back form's then the rule's
};
[[vk::push_constant]] ConstantBuffer<ScriptPush> gScript;

[shader("compute")]
[numthreads(1, 1, 1)]
void csBumpScript(uint3 t : SV_DispatchThreadID) {
    BumpCounter* c = gScript.takeBack;
    const uint a = takeBackAdd(c, 10u);
    const uint b = takeBackAdd(c, 5u);
    if (!takeBackFits(c, a, 10u)) takeBackReturn(c, 10u);
    const uint cc = takeBackAdd(c, 3u);
    if (!takeBackFits(c, b, 5u)) takeBackReturn(c, 5u);
    const uint d = takeBackAdd(c, 4u);
    gScript.out[0] = takeBackFits(c, a, 10u) ? a : 0xFFFFFFFFu;
    gScript.out[1] = takeBackFits(c, b, 5u) ? b : 0xFFFFFFFFu;
    gScript.out[2] = takeBackFits(c, cc, 3u) ? cc : 0xFFFFFFFFu;
    gScript.out[3] = takeBackFits(c, d, 4u) ? d : 0xFFFFFFFFu;
    gScript.out[4] = bumpTake(gScript.rule, 10u);
    gScript.out[5] = bumpTake(gScript.rule, 5u);
    gScript.out[6] = bumpTake(gScript.rule, 3u);
    gScript.out[7] = bumpTake(gScript.rule, 4u);
}

// The bump helper's cost under the owner's rule (BumpCost.*, run without validation): the rule's form as shipped
// (bumpTake: a compare-and-swap loop per request) beside two candidates, none of which bump.slang ships until C12's
// writer rules on their figures.
//   form 0: bumpTake.
//   form 1: the take-back form (a fetch-and-add, taken back on failure), the floor of what one atomic per request
//           costs; it can hand out overlapping words, so it is a reference only.
//   form 2: wave aggregation. The wave's first lane adds the wave's summed demand once and claims the wave's whole
//           range by one compare-and-swap loop; each lane takes its offset in that range by prefix sum. A wave whose
//           range does not fit falls back to bumpTake's loop per lane (without counting again), so a later small
//           request still fits and the cursor ends within a request of the capacity, as under bumpTake.
//   form 3: the floor form. One fetch-and-add per request on a counter that only grows; a request is handed out iff
//           old + words <= capacity, and the overshoot is never handed out. The counter is the demand (below 2^32: see
//           the report on the bound), so the 64-bit demand is not counted beside it.
// `mix` 0: thread i asks for (i % 5) + 1 words (the battery's mix); 1: one word each; 2: `loops` requests per thread,
// in a loop, of mixed sizes: request id r = i * loops + k asks for (r % 5) + 1 words and marks them r + 1 (checked as
// mix 0 over every request). One-word requests cannot make the take-back form overlap (its first refusal finds the pool
// full, and held words never return), so only mixed sizes give its reference a chance to fail.
struct CostPush {
    BumpCounter* counter;
    uint* pool;
    uint n;
    uint form;
    uint mix;
    uint loops;
};
[[vk::push_constant]] ConstantBuffer<CostPush> gCost;

// bumpTake's claim without its count: [old, old + words) by compare-and-swap, or kRefused.
uint claimWhole(BumpCounter* c, uint words) {
    const uint capacity = c->capacity;
    uint old;
    InterlockedAdd(c->claimed, 0u, old);
    while (old <= capacity && words <= capacity - old) {
        uint seen;
        InterlockedCompareExchange(c->claimed, old, old + words, seen);
        if (seen == old) return old;
        old = seen;
    }
    return 0xFFFFFFFFu;
}

uint waveTake(BumpCounter* c, uint words) {
    const uint total = WaveActiveSum(words);
    const uint prefix = WavePrefixSum(words);
    uint base = 0xFFFFFFFFu;
    if (WaveIsFirstLane()) {
        bumpCount(c, total);
        base = claimWhole(c, total);
    }
    base = WaveReadLaneFirst(base);
    if (base != 0xFFFFFFFFu) return base + prefix;
    return claimWhole(c, words);
}

uint floorTake(BumpCounter* c, uint words) {
    uint old;
    InterlockedAdd(c->claimed, words, old);
    return old <= c->capacity && words <= c->capacity - old ? old : 0xFFFFFFFFu;
}

uint costTake(uint words) {
    if (gCost.form == 0) return bumpTake(gCost.counter, words);
    if (gCost.form == 1) return takeBackForm(gCost.counter, words);
    if (gCost.form == 2) return waveTake(gCost.counter, words);
    return floorTake(gCost.counter, words);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csBumpCost(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCost.n) return;  // n is a multiple of 64: every lane of a wave is active
    if (gCost.mix == 2) {
        for (uint k = 0; k < gCost.loops; ++k) {
            const uint id = t.x * gCost.loops + k;
            const uint words = id % 5u + 1u;
            const uint at = costTake(words);
            if (bumpRefused(at)) continue;
            for (uint w = 0; w < words; ++w) gCost.pool[at + w] = id + 1u;
        }
        return;
    }
    const uint words = gCost.mix == 0 ? t.x % 5u + 1u : 1u;
    const uint at = costTake(words);
    if (bumpRefused(at)) return;
    for (uint k = 0; k < words; ++k) gCost.pool[at + k] = t.x + 1u;
}

// A sequential value check, not a control for a race: csBumpScript's requests (A 10, B 5, C 3, D 4 words, from 2 of
// 10 handed out) replayed one after another in one thread on each arm of the cost measurement (the rule's form, the
// floor form, wave aggregation with one lane). The exact positions and demand per arm; the take-back form would pass
// it too.
struct ArmsPush {
    BumpCounter* counters;  // three, each from claimed 2, capacity 10, demand 0
    uint* out;
};
[[vk::push_constant]] ConstantBuffer<ArmsPush> gArms;

[shader("compute")]
[numthreads(1, 1, 1)]
void csBumpScriptArms(uint3 t : SV_DispatchThreadID) {
    const uint sizes[4] = { 10u, 5u, 3u, 4u };
    for (uint i = 0; i < 4; ++i) {
        gArms.out[i] = bumpTake(gArms.counters + 0, sizes[i]);
        gArms.out[4 + i] = floorTake(gArms.counters + 1, sizes[i]);
        gArms.out[8 + i] = waveTake(gArms.counters + 2, sizes[i]);
    }
}

// A control for the CAS arm: a losing interleaving of two requests on the rule's form, split into the read and the
// compare-and-swap and replayed in one thread. X (5 words) reads the cursor (2); Y (3 words) claims [2, 5); X's
// compare-and-swap from its stale 2 is rejected (it sees 5) and its retry claims [5, 10). The same order with the swap
// replaced by a plain store of the stale value (the "blind" form, which nothing ships) hands X [2, 7), over Y's words.
struct CasScriptPush {
    BumpCounter* cas;    // claimed 2, capacity 10
    BumpCounter* blind;  // the same
    uint* out;           // X's read, Y's first word, what X's swap saw, X's first word, the cursor; then the blind form's
};
[[vk::push_constant]] ConstantBuffer<CasScriptPush> gCas;

[shader("compute")]
[numthreads(1, 1, 1)]
void csBumpCasScript(uint3 t : SV_DispatchThreadID) {
    BumpCounter* c = gCas.cas;
    uint xOld;
    InterlockedAdd(c->claimed, 0u, xOld);  // X reads
    const uint y = claimWhole(c, 3u);      // Y claims whole
    uint seen;
    InterlockedCompareExchange(c->claimed, xOld, xOld + 5u, seen);  // X's stale swap
    const uint x = seen == xOld ? xOld : claimWhole(c, 5u);         // rejected: X retries from the cursor
    gCas.out[0] = xOld;
    gCas.out[1] = y;
    gCas.out[2] = seen;
    gCas.out[3] = x;
    gCas.out[4] = c->claimed;
    BumpCounter* b = gCas.blind;
    const uint bxOld = b->claimed;  // X reads
    const uint by = b->claimed;     // Y reads and stores
    b->claimed = by + 3u;
    b->claimed = bxOld + 5u;        // X stores from its stale read
    gCas.out[5] = by;
    gCas.out[6] = bxOld;
    gCas.out[7] = b->claimed;
}
