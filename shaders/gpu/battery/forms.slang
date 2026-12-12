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
// `mix` 0: thread i asks for (i % 5) + 1 words (the battery's mix); 1: one word each.
struct CostPush {
    BumpCounter* counter;
    uint* pool;
    uint n;
    uint form;
    uint mix;
    uint pad;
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

[shader("compute")]
[numthreads(64, 1, 1)]
void csBumpCost(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCost.n) return;  // n is a multiple of 64: every lane of a wave is active
    const uint words = gCost.mix == 0 ? t.x % 5u + 1u : 1u;
    uint at;
    if (gCost.form == 0) at = bumpTake(gCost.counter, words);
    else if (gCost.form == 1) at = takeBackForm(gCost.counter, words);
    else if (gCost.form == 2) at = waveTake(gCost.counter, words);
    else at = floorTake(gCost.counter, words);
    if (bumpRefused(at)) return;
    for (uint k = 0; k < words; ++k) gCost.pool[at + k] = t.x + 1u;
}

// The scripted order (csBumpScript's: A 10, B 5, C 3, D 4 words, from 2 of 10 words handed out) against each arm of
// the cost measurement, one thread: the rule's form, the floor form and wave aggregation (one lane: each request its
// own wave's range). Four first words each (kRefused: refused).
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
