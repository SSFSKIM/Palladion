import palladion.gpu.bump;
#include "tail_route.slang"

struct TailArgs {
    BumpCounter* queues;
    uint* args;
    uint4 quantum;
    uint firstPage;
    uint count;
    BumpCounter* nodes;
};
[[vk::push_constant]] ConstantBuffer<TailArgs> gArgs;

// Flatten the four classes in order. Each group-count triple is written
// once, including every page past the live end of its queue.
[shader("compute")]
[numthreads(32, 1, 1)]
void csTailArgs(uint3 tid : SV_DispatchThreadID) {
    if (tid.x >= gArgs.count) return;
    uint i = gArgs.firstPage + tid.x;
    uint page = i;
    uint groups = 0;
    for (uint k = 0; k < 4; ++k) {
        uint capacity = gArgs.queues[k].capacity;
        uint q = gArgs.quantum[k];
        uint pages = tailPages(capacity, q);
        if (page < pages) {
            uint used = gArgs.queues[k].used.load(MemoryOrder.Relaxed);
            if (gArgs.nodes != nullptr)
                groups = requestedGroups(used, capacity, q, page, gArgs.nodes->restLo, gArgs.nodes->restHi);
            else
                groups = tailGroups(used, capacity, q, page);
            break;
        }
        page -= pages;
    }
    gArgs.args[3 * i] = groups;
    gArgs.args[3 * i + 1] = 1;
    gArgs.args[3 * i + 2] = 1;
}
