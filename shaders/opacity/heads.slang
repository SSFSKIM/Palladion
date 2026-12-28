// What a pass that follows rays is given while it writes what they go through, and while it reads what that takes; and before
// each such round none of its askers has asked (shaders/rays/asks.slang, cpp/render/opacity/rounds.h).
#include "../rays/ray_asks.slang"

struct HeadsPush {
    RayAsks* writes;
    RayAsks* reads;
    uint64_t values, lists, words;
    uint keys, room;
    uint across;  // threads of a row
    uint first;   // of a frame's rounds: nothing is known of how many words were wanted
    uint instances[8];
};
[[vk::push_constant]] ConstantBuffer<HeadsPush> gHeads;

[shader("compute")]
[numthreads(64, 1, 1)]
void csHeads(uint3 id : SV_DispatchThreadID) {
    uint* words = (uint*)gHeads.words;
    const uint i = id.y * gHeads.across + id.x;
    if (i >= kAsksHead + gHeads.keys) return;
    if (i >= kAsksHead) {
        words[i] = 0u;
        return;
    }
    if (i != 0u) return;
    words[1] = gHeads.first != 0u ? 0u : max(words[0], words[1]);
    words[0] = 0u, words[2] = gHeads.room - kAsksHead - gHeads.keys, words[3] = 0u;
    RayAsks a;
    a.values = gHeads.values, a.lists = (OpacityAsks*)gHeads.lists, a.words = words;
    a.keys = gHeads.keys, a.room = gHeads.room, a.pad = 0u;
    [ForceUnroll] for (uint k = 0; k < 8u; ++k) a.instances[k] = gHeads.instances[k];
    a.phase = kAsksWrite, *gHeads.writes = a;
    a.phase = kAsksRead, *gHeads.reads = a;
}
