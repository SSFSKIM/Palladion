// The box of each form of posed meshes over a shutter's steps, and how far the form stretches the mesh (cpp/render/shapes form.h). A
// workgroup for each form, whose threads share its points and its triangles out among them.
static const uint kFold = 32768;  // workgroups along x
static const uint kBox = 7;       // form.h's kBoxBytes, in words

// The forms of a mesh.
struct Forms {
    uint* points;   // of the first form at the first step: six words a point, its place first
    float* boxes;   // of the first form: its least x, y and z, its greatest, and the stretch
    uint* rest;     // the mesh that the forms bend, six words a point too; null: they are as it is posed, and stretch nothing
    uint* indices;
    uint vertices, steps, step, form;  // of a form; and words from a step, and from a form, to the next
    uint first, triangles;             // the first form's number among all records'
    uint restSteps, restStep;          // of `rest`, and words from one to the next
};
struct Pass {
    Forms* records;
    uint base, end;     // the forms of this dispatch
    uint first, count;  // the records they lie in
};
[[vk::push_constant]] ConstantBuffer<Pass> gPass;

groupshared float3 sLeast[64];
groupshared float3 sMost[64];
groupshared float sStretch[64];

float3 pointIn(uint* at, uint i) { return float3(asfloat(at[6 * i]), asfloat(at[6 * i + 1]), asfloat(at[6 * i + 2])); }
bool there(float3 p) { return all((asuint(p) & 0x7F800000u) != 0x7F800000u); }
// The square of the most that a way along a triangle grows by, from two of its sides at rest to the same two bent: the greater
// eigenvalue of what takes the one's lengths and angle to the other's. Of a triangle that is nearly a line, by its sides alone.
float stretched(float3 a, float3 b, float3 x, float3 y) {
    const float aa = dot(a, a), bb = dot(b, b), ab = dot(a, b), xx = dot(x, x), yy = dot(y, y), xy = dot(x, y);
    const float area = aa * bb - ab * ab, cc = aa + bb - 2.0 * ab, zz = xx + yy - 2.0 * xy;
    if (area > 1e-6 * aa * bb) {
        const float half = .5 * (bb * xx + aa * yy - 2.0 * ab * xy) / area, both = max(xx * yy - xy * xy, 0.0) / area;
        return half + sqrt(max(half * half - both, 0.0));
    }
    return max(aa > 0.0 ? xx / aa : 0.0, max(bb > 0.0 ? yy / bb : 0.0, cc > 0.0 ? zz / cc : 0.0));
}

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
    float stretch = 0.0;  // its square
    if (in_it) {
        const Forms m = gPass.records[record];
        uint* form = m.points + (unit - m.first) * m.form;
        for (uint s = 0; s < m.steps; ++s) {
            uint* at = form + s * m.step;
            for (uint i = thread.x; i < m.vertices; i += 64) {
                const float3 p = pointIn(at, i);
                if (!there(p)) continue;  // a formula's that has no point there: it draws no triangle
                least = min(least, p), most = max(most, p);
            }
            if (m.rest == nullptr) continue;
            uint* flat = m.rest + min(s, m.restSteps - 1) * m.restStep;
            for (uint t = thread.x; t < m.triangles; t += 64) {
                const uint i = m.indices[3 * t], j = m.indices[3 * t + 1], k = m.indices[3 * t + 2];
                const float3 p = pointIn(at, i), a = pointIn(flat, i);
                const float grows = stretched(pointIn(flat, j) - a, pointIn(flat, k) - a, pointIn(at, j) - p, pointIn(at, k) - p);
                if (there(grows)) stretch = max(stretch, grows);
            }
        }
    }
    sLeast[thread.x] = least, sMost[thread.x] = most, sStretch[thread.x] = stretch;
    GroupMemoryBarrierWithGroupSync();
    if (thread.x != 0 || !in_it) return;
    for (uint k = 1; k < 64; ++k) least = min(least, sLeast[k]), most = max(most, sMost[k]), stretch = max(stretch, sStretch[k]);
    const Forms m = gPass.records[record];
    float* to = m.boxes + kBox * (unit - m.first);
    to[0] = least.x, to[1] = least.y, to[2] = least.z, to[3] = most.x, to[4] = most.y, to[5] = most.z, to[6] = stretch > 0.0 ? sqrt(stretch) : 1.0;
}
