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

uint takeBackForm(BumpCounter* c, uint words) {
    bumpCount(c, words);
    uint old;
    InterlockedAdd(c->claimed, words, old);
    if (old <= c->capacity && words <= c->capacity - old) return old;
    uint back;
    InterlockedAdd(c->claimed, 0u - words, back);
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

