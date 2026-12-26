// A picture whose strands are found exactly, by rays, and lit by the cells: the light's own errors, without a drawing's.
#include "truth.slang"
#include "body.slang"
[shader("compute")]
[numthreads(8, 8, 1)]
void csSeen(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y + g.row >= g.height || t.y >= g.rows) return;
    const uint2 p = uint2(t.x, t.y + g.row);
    Random r = randomOf(p.x, p.y, g.seed);
    float4 sum = 0.0;
    for (uint k = 0; k < g.samples; ++k) {
        const float2 at = (float2(p) + r.two()) / float2(g.width, g.height) * 2.0 - 1.0;
        const float3 d = normalize(g.ahead + g.right * (at.x * g.tan_ * float(g.width) / float(g.height)) - g.up * (at.y * g.tan_));
        const Met m = follow(g.eye, d, 0.0, 1e6, -1);
        if (m.strand == -1) sum += float4(solidLit(m.place, m.normal), 1.0);
        else if (m.strand >= 0) sum += float4(strandLit(m.place, m.way, -d, colourAt(uint(m.strand), m.along), g.part), 1.0);
    }
    gSum[p.y * g.width + p.x] += sum;
}
