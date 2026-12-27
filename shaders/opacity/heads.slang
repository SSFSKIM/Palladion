// What a pass that follows rays is given while it writes what they go through, and while it reads what that takes
// (shaders/rays/asks.slang, cpp/render/opacity/rounds.h).
#include "../rays/ray_asks.slang"

struct HeadsPush {
    RayAsks* writes;
    RayAsks* reads;
    uint64_t values, lists, words;
    uint keys, room, instances, pad;
};
[[vk::push_constant]] ConstantBuffer<HeadsPush> gHeads;

[shader("compute")]
[numthreads(1, 1, 1)]
void csHeads() {
    RayAsks a;
    a.values = gHeads.values, a.lists = (OpacityAsks*)gHeads.lists, a.words = (uint*)gHeads.words;
    a.keys = gHeads.keys, a.room = gHeads.room, a.instances = gHeads.instances;
    a.phase = kAsksWrite, *gHeads.writes = a;
    a.phase = kAsksRead, *gHeads.reads = a;
}
