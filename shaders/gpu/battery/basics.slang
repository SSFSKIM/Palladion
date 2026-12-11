//! mutation-safe
// The battery's single-purpose kernels (cpp/gpu/tests/battery/basics_test.cpp): arenas, copies, the table and every
// pointer form, a target drawn in parts, indirect work, the bump allocator, timed work. Integer and closed-form; every
// bound and index from the thread id and the pushed block (the hang rule).
import common;
import palladion.gpu.table;
import palladion.gpu.bump;

struct WritePush {
    uint* dst;
    uint* src;  // csScaleAdd
    uint n;
    uint salt;
    uint scale;
    uint iters;
};
[[vk::push_constant]] ConstantBuffer<WritePush> gWrite;

// dst[i] = pldMix(i, 0, salt, i), after `iters` rounds of work.
[shader("compute")]
[numthreads(64, 1, 1)]
void csWrite(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gWrite.n) return;
    gWrite.dst[t.x] = pldBusy(pldMix(t.x, 0u, gWrite.salt, t.x), gWrite.iters);
}

// dst[i] = src[i] * scale + salt.
[shader("compute")]
[numthreads(64, 1, 1)]
void csScaleAdd(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gWrite.n) return;
    gWrite.dst[t.x] = gWrite.src[t.x] * gWrite.scale + gWrite.salt;
}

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

// The bump allocator: thread i asks for (i % 5) + 1 words and writes its words where it got them.
struct BumpPush {
    BumpCounter* counter;
    uint* pool;
    uint n;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<BumpPush> gBump;

[shader("compute")]
[numthreads(64, 1, 1)]
void csBump(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gBump.n) return;
    const uint words = t.x % 5u + 1u;
    const uint at = bumpTake(gBump.counter, words);
    if (bumpRefused(at)) return;
    for (uint k = 0; k < words; ++k) gBump.pool[at + k] = t.x + 1u;
}

// A rectangle in a target: a full-target triangle whose fragments write `value` (the render area scissors it), and a
// fragment-stage read of a word to add.
struct DrawPush {
    uint* add;   // read at the fragment stage (0 flags: none)
    uint value;
    uint flags;  // 1: read add[0]
};
[[vk::push_constant]] ConstantBuffer<DrawPush> gDraw;

struct VsPos {
    float4 position : SV_Position;
};

[shader("vertex")]
VsPos vsFull(uint vid : SV_VertexID) {
    VsPos o;
    o.position = float4(vid == 1 ? 3.0 : -1.0, vid == 2 ? 3.0 : -1.0, 0.5, 1.0);
    return o;
}

[shader("fragment")]
uint fsValue(VsPos i) : SV_Target0 {
    return gDraw.value + ((gDraw.flags & 1u) != 0 ? gDraw.add[0] : 0u) + uint(i.position.y) * 0u;
}
