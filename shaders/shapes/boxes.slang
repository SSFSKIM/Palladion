// The box of each form of posed meshes over a shutter's steps (cpp/render/shapes form_boxes.h). A workgroup for each form, whose
// threads share its points out among them.
static const uint kFold = 32768;  // workgroups along x

// The forms of a mesh.
struct Forms {
    uint* points;   // of the first form at the first step: six words a point, its place first
    float* boxes;   // of the first form: its least x, y and z, and its greatest
    uint vertices, steps, step, form;  // of a form; and words from a step, and from a form, to the next
    uint first, pad;                   // the first form's number among all records'
};
struct Pass {
    Forms* records;
    uint base, end;     // the forms of this dispatch
    uint first, count;  // the records they lie in
};
[[vk::push_constant]] ConstantBuffer<Pass> gPass;

groupshared float3 sLeast[64];
groupshared float3 sMost[64];

[shader("compute")]
[numthreads(64, 1, 1)]
void shapesBoxes(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint unit = gPass.base + group.y * kFold + group.x;
    const bool in_it = unit < gPass.end;
    uint record = gPass.first;
    if (in_it) {
        for (uint n = gPass.count; n > 1;) {
            const uint half = n / 2;
            if (gPass.records[record + half].first <= unit) { record += half; n -= half; }
            else n = half;
        }
    }
    const float inf = asfloat(0x7F800000u);
    float3 least = inf, most = -inf;
    if (in_it) {
        const Forms m = gPass.records[record];
        uint* form = m.points + (unit - m.first) * m.form;
        for (uint s = 0; s < m.steps; ++s) {
            uint* at = form + s * m.step;
            for (uint i = thread.x; i < m.vertices; i += 64) {
                const float3 p = float3(asfloat(at[6 * i]), asfloat(at[6 * i + 1]), asfloat(at[6 * i + 2]));
                least = min(least, p), most = max(most, p);
            }
        }
    }
    sLeast[thread.x] = least, sMost[thread.x] = most;
    GroupMemoryBarrierWithGroupSync();
    if (thread.x != 0 || !in_it) return;
    for (uint k = 1; k < 64; ++k) least = min(least, sLeast[k]), most = max(most, sMost[k]);
    const Forms m = gPass.records[record];
    float* to = m.boxes + 6 * (unit - m.first);
    to[0] = least.x, to[1] = least.y, to[2] = least.z, to[3] = most.x, to[4] = most.y, to[5] = most.z;
}
