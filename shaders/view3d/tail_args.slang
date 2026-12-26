import palladion.gpu.push;
import palladion.gpu.bump;
#include "tail_route.slang"

struct TailArgs {
    BumpCounter* queues;
    uint* args;
    uint4 quantum;
    uint firstPage;
    uint count;
    [MayBeNull] BumpCounter* nodes;
    uint stride;
    uint listQuantum;
    uint pad0, pad1;
};
[[vk::push_constant]] ConstantBuffer<TailArgs> gArgs;

// Flatten the four classes in order, then the short lists. Each group-count triple is written
// once, including every page past the live end of its queue.
static const uint kMiddlePixels = 1;  // a group's of lists of 33 to 128 links (bind.py)
void writePage(uint i, uint first, uint second) {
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
            else if (k == 1) groups = (groups + second - 1) / second;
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
        writePage(gArgs.firstPage + i, 1, 1);
}
// The same where the first two classes are tail_fours.slang's.
[shader("compute")]
[numthreads(32, 1, 1)]
void csFoursArgs(uint3 tid : SV_DispatchThreadID) {
    for (uint i = tid.x; i < gArgs.count; i += gArgs.stride)
        writePage(gArgs.firstPage + i, 4, kMiddlePixels);
}
