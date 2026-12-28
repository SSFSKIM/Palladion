// Kernels whose addresses or indices come from memory (forms.slang has no mutation-safe mark: no negative control runs
// it, and a mutated device on an Apple GPU refuses it): every pointer form the layer's Slang allows, and the bump
// allocator, whose writes go where a counter in GPU memory says, and whose cost arms read counts the GPU wrote
// (basics_test.cpp).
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

// A texture read through a sampler, both handles in memory (Device::samplerHandle): each thread its place, how far a pixel
// reaches there, and what it read.
struct Sampled {
    float2 at, across, down, pad;
    float4 got;
    DescriptorHandle<Texture2D<float4>> texture;
    DescriptorHandle<SamplerState> sampler;
};
struct SampledPush {
    Sampled* reads;
    float4* to;
    uint n;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<SampledPush> gSampled;
[shader("compute")]
[numthreads(1, 1, 1)]
void csSampled(uint3 t : SV_GroupID) {
    const Sampled s = gSampled.reads[t.x];
    gSampled.to[t.x] = nonuniform(s.texture).SampleGrad(nonuniform(s.sampler), s.at, s.across, s.down);
}

// The bump allocator: thread i asks for (i % 5) + 1 words and writes its words where it got them, by the form `form`
// names: 0 the unguarded add (bumpTake), 1 the take-back form gpu.h rules out (a fetch-and-add, taken back on failure;
// the test's own negative control: it can hand two requests the same words), 2 the guarded add (bumpTakeGuarded).
struct BumpPush {
    BumpCounter* counter;
    uint* pool;
    uint n;
    uint form;
};
[[vk::push_constant]] ConstantBuffer<BumpPush> gBump;

// The take-back form's three atomic steps on the use counter, so a test can also run them in an order it chooses. It
// counts no demand.
uint takeBackAdd(BumpCounter* c, uint words) { return c->used.add(words, MemoryOrder.Relaxed); }
bool takeBackFits(BumpCounter* c, uint old, uint words) { return old <= c->capacity && words <= c->capacity - old; }
void takeBackReturn(BumpCounter* c, uint words) { c->used.sub(words, MemoryOrder.Relaxed); }

uint takeBackForm(BumpCounter* c, uint words) {
    const uint old = takeBackAdd(c, words);
    if (takeBackFits(c, old, words)) return old;
    takeBackReturn(c, words);
    return 0xFFFFFFFFu;
}

uint bumpByForm(BumpCounter* c, uint form, uint words) {
    if (form == 1) return takeBackForm(c, words);
    if (form == 2) return bumpTakeGuarded(c, words);
    return bumpTake(c, words);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csBump(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gBump.n) return;
    const uint words = t.x % 5u + 1u;
    const uint at = bumpByForm(gBump.counter, gBump.form, words);
    if (bumpRefused(at)) return;
    for (uint k = 0; k < words; ++k) gBump.pool[at + k] = t.x + 1u;
}

// The interleaving that breaks the take-back form, scripted in one thread so it happens on every executor and every
// run: with 2 of 10 words handed out, A (10 words) adds and does not fit; B (5) adds and does not fit; A takes its 10
// back; C (3) adds and fits, taking [7, 10); B takes its 5 back; D (4) adds and fits, taking [5, 9), which overlaps C's.
// The same four requests in the same order through the unguarded add: A's add passes the capacity, so all four are
// refused and the use counter ends at 24; and through the guarded add: A adds and is refused, counting the 2 of its
// words past the capacity, and B, C and D find the counter past the capacity, make no add and are counted whole: the
// demand counter ends at 14, the use counter at 12.
struct ScriptPush {
    BumpCounter* takeBack;  // each counter starts at used 2, capacity 10, demand 0
    BumpCounter* unguarded;
    BumpCounter* guarded;
    uint* out;  // the four requests' first words (kRefused: refused): take-back's, then the unguarded's, the guarded's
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
    const uint sizes[4] = { 10u, 5u, 3u, 4u };
    for (uint i = 0; i < 4; ++i) {
        gScript.out[4 + i] = bumpTake(gScript.unguarded, sizes[i]);
        gScript.out[8 + i] = bumpTakeGuarded(gScript.guarded, sizes[i]);
    }
}

// The guarded add's refusals (gpu.h, the bump helper), on two threads of one group, against counters of capacity 10:
// `gap` at 8, thread 0 asks 3 (refused after its add: 1 word past the capacity is counted); `cross` at 8, both threads
// ask 3 (in lockstep both read 8 and add; one after the other, the second finds 11 and makes no add: either way 4 words
// are counted); `full` at 10, thread 0 asks 2 (refused at the read: counted whole, the use counter unchanged).
struct GuardedPush {
    BumpCounter* gap;
    BumpCounter* cross;
    BumpCounter* full;
    uint* out;  // what each request got: gap's, cross's two, full's
};
[[vk::push_constant]] ConstantBuffer<GuardedPush> gGuarded;

[shader("compute")]
[numthreads(2, 1, 1)]
void csBumpGuardedRefusals(uint3 t : SV_DispatchThreadID) {
    if (t.x == 0) gGuarded.out[0] = bumpTakeGuarded(gGuarded.gap, 3u);
    gGuarded.out[1 + t.x] = bumpTakeGuarded(gGuarded.cross, 3u);
    if (t.x == 0) gGuarded.out[3] = bumpTakeGuarded(gGuarded.full, 2u);
}

// An indirect dispatch's guard (gpu.h, BumpPool::maxThreads): thread i, below the maximum pushed to it, asks for
// (i % 5) + 1 words by the unguarded add; a thread at or beyond it returns before it touches memory. csWriteArgs writes
// the dispatch's group counts on the GPU, above that maximum.
struct GuardPush {
    BumpCounter* counter;
    uint* pool;
    uint maxThreads;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<GuardPush> gGuard;

[shader("compute")]
[numthreads(64, 1, 1)]
void csBumpGuard(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gGuard.maxThreads) return;  // the guard
    const uint words = t.x % 5u + 1u;
    const uint at = bumpTake(gGuard.counter, words);
    if (bumpRefused(at)) return;
    for (uint k = 0; k < words; ++k) gGuard.pool[at + k] = t.x + 1u;
}

struct ArgsPush {
    uint* args;
    uint x, y, z, pad;
};
[[vk::push_constant]] ConstantBuffer<ArgsPush> gArgsOut;

[shader("compute")]
[numthreads(1, 1, 1)]
void csWriteArgs(uint3 t : SV_DispatchThreadID) {
    gArgsOut.args[0] = gArgsOut.x;
    gArgsOut.args[1] = gArgsOut.y;
    gArgsOut.args[2] = gArgsOut.z;
}

// The bump helper's cost under the owner's rule (BumpCost.*, run without validation), and the stress of refused
// threads' rest (Bump.ARefusedThreadsRestMakesTheDemandExact, any validation). Forms:
//   0: the unguarded add (bumpTake), shipped for compute stages.
//   1: the take-back form (a fetch-and-add, taken back on failure), the floor of what one atomic per request costs; it
//      can hand out overlapping words, so it is a reference only.
//   2: the guarded add (bumpTakeGuarded), shipped for rasterised stages; measured here on a compute dispatch, the
//      figure the composite's writer rules the helper's one form on.
// The compare-and-swap form the ruling replaced is not kept: its figures are in the report (gate run 20261212-043330),
// its command buffer timed out on Metal, and on the L4 it cost about 80 s of each run.
// `mix` 0: thread i asks for (i % 5) + 1 words (the battery's mix); 1: one word each; 2: `loops` requests per thread,
// in a loop, of mixed sizes: request id r = i * loops + k asks for (r % 5) + 1 words and marks them r + 1 (checked as
// mix 0 over every request). In every form a thread stops at its first refusal; forms 0 and 2 then add the rest of its
// requests to the demand counter (an Exact kernel). One-word requests cannot make the take-back form overlap (its first
// refusal finds the pool full, and held words never return), so only mixed sizes give its reference a chance to fail.
struct CostPush {
    BumpCounter* counter;
    uint* pool;
    uint n;
    uint form;
    uint mix;
    uint loops;
};
[[vk::push_constant]] ConstantBuffer<CostPush> gCost;

uint costTake(uint words) { return bumpByForm(gCost.counter, gCost.form, words); }

[shader("compute")]
[numthreads(64, 1, 1)]
void csBumpCost(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCost.n) return;
    if (gCost.mix == 2) {
        for (uint k = 0; k < gCost.loops; ++k) {
            const uint id = t.x * gCost.loops + k;
            const uint words = id % 5u + 1u;
            const uint at = costTake(words);
            if (bumpRefused(at)) {
                if (gCost.form == 0 || gCost.form == 2) {
                    uint rest = 0;
                    for (uint j = k + 1; j < gCost.loops; ++j) rest += (t.x * gCost.loops + j) % 5u + 1u;
                    bumpRest(gCost.counter, rest);
                }
                return;
            }
            for (uint w = 0; w < words; ++w) gCost.pool[at + w] = id + 1u;
        }
        return;
    }
    const uint words = gCost.mix == 0 ? t.x % 5u + 1u : 1u;
    const uint at = costTake(words);
    if (bumpRefused(at)) return;
    for (uint k = 0; k < words; ++k) gCost.pool[at + k] = t.x + 1u;
}
