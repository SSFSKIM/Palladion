// GPU-sized work: a kernel writes indirect arguments; another allocates from a bump allocator.
struct ArgsPush {
    uint* args;   // 3 words: groups x, y, z
    uint groups;
};
[[vk::push_constant]] ConstantBuffer<ArgsPush> gArgs;

[shader("compute")]
[numthreads(1, 1, 1)]
void csWriteArgs(uint3 t : SV_DispatchThreadID) {
    gArgs.args[0] = gArgs.groups;
    gArgs.args[1] = 1;
    gArgs.args[2] = 1;
}

struct BumpState { uint next; uint capacity; uint overflowed; uint pad; };
struct BumpPush {
    BumpState* state;
    uint* data;     // capacity words
    uint perThread; // words each thread allocates
    uint threads;
};
[[vk::push_constant]] ConstantBuffer<BumpPush> gBump;

[shader("compute")]
[numthreads(64, 1, 1)]
void csBump(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gBump.threads) return;
    uint at;
    InterlockedAdd(gBump.state->next, gBump.perThread, at);
    if (at + gBump.perThread > gBump.state->capacity) {
        InterlockedOr(gBump.state->overflowed, 1u);
        return;
    }
    for (uint i = 0; i < gBump.perThread; ++i) gBump.data[at + i] = t.x + 1u;
}
