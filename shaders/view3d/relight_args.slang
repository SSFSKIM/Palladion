// Written once with the capture, read as indirect commands by each new
// lighting. Never issue an overflowed list or a group past the page bound.
import palladion.gpu.bump;
struct RelightArgs {
    BumpCounter* header;
    uint* args;
    uint pageSize;
    uint pages;
};
[[vk::push_constant]] ConstantBuffer<RelightArgs> gLaunch;

[shader("compute")]
[numthreads(32, 1, 1)]
void csRelightArgs(uint3 t : SV_DispatchThreadID) {
    uint i = t.x;
    if (i >= gLaunch.pages) return;
    uint used = gLaunch.header->used.load(MemoryOrder.Relaxed);
    uint capacity = gLaunch.header->capacity;
    bool valid = (gLaunch.header->restLo | gLaunch.header->restHi) == 0u && used <= capacity;
    uint n = valid ? used / 11u : 0u;
    uint start = gLaunch.pageSize * i;
    uint active = start < n ? min(n - start, gLaunch.pageSize) : 0u;
    gLaunch.args[3 * i] = (active + 63) / 64;
    gLaunch.args[3 * i + 1] = 1;
    gLaunch.args[3 * i + 2] = 1;
}
