import palladion.gpu.bump;
#include "tail_route.slang"

struct TailArgs {
    BumpCounter* queues;
    uint* args;
    uint4 quantum;
    uint firstPage;
    uint count;
    BumpCounter* nodes;
    uint stride;
    uint listQuantum;
    uint pad0, pad1;
};
[[vk::push_constant]] ConstantBuffer<TailArgs> gArgs;

// Flatten the four classes in order, then the short lists. Each group-count triple is written
// once, including every page past the live end of its queue.
void writePage(uint i, uint first) {
    uint page = i;
    uint groups = 0;
    for (uint k = 0; k <= kListQueue; ++k) {
        uint capacity = gArgs.queues[k].capacity;
        uint q = k < kListQueue ? gArgs.quantum[k] : gArgs.listQuantum;
        uint pages = tailPages(capacity, q);
        if (page < pages) {
            uint used = gArgs.queues[k].used.load(MemoryOrder.Relaxed);
            if (gArgs.nodes != nullptr)
                groups = requestedGroups(used, capacity, q, page, gArgs.nodes->restLo, gArgs.nodes->restHi);
            else
                groups = tailGroups(used, capacity, q, page);
            // A group takes one ticket, but for lists.slang's eight pixels and tail_fours.slang's four.
            if (k == kListQueue) groups = (groups + 7) / 8;
            else if (k == 0) groups = (groups + first - 1) / first;
            if ((gArgs.pad0 >> k & 1u) != 0u) groups = 0;
            break;
        }
        page -= pages;
    }
    gArgs.args[3 * i] = groups;
    gArgs.args[3 * i + 1] = 1;
    gArgs.args[3 * i + 2] = 1;
}

[shader("compute")]
[numthreads(32, 1, 1)]
void csTailArgs(uint3 tid : SV_DispatchThreadID) {
    for (uint i = tid.x; i < gArgs.count; i += gArgs.stride)
        writePage(gArgs.firstPage + i, 1);
}
// The same where the first class is tail_fours.slang's.
[shader("compute")]
[numthreads(32, 1, 1)]
void csFoursArgs(uint3 tid : SV_DispatchThreadID) {
    for (uint i = tid.x; i < gArgs.count; i += gArgs.stride)
        writePage(gArgs.firstPage + i, 4);
}
