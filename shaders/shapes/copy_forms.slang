// Which form of its mesh each row's copy of a thing has, as the frame's table says it (cpp/render/shapes form.h, engine.copy_forms).
static const uint kFold = 32768;  // workgroups along x

struct Pass {
    [MayBeNull] uint* from;  // of each row its form; null: a row has its own
    uint* to;
    uint rows, pad;
};
[[vk::push_constant]] ConstantBuffer<Pass> gPass;

[shader("compute")]
[numthreads(64, 1, 1)]
void copyForms(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint row = 64 * (group.y * kFold + group.x) + thread.x;
    if (row >= gPass.rows) return;
    uint form = row;
    if (gPass.from != nullptr) form = gPass.from[row];
    gPass.to[row] = form;
}
