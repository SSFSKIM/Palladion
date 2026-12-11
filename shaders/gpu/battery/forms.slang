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
