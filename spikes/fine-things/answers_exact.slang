// What a light of 1 from one way makes at a cell of a body, by paths: all the light that has come round there, over all ways that it comes by, and what of the
// light itself arrives; the mean over places in the cell. Beside what engine.strands.body has of the same (its Answer).
#include "base.slang"
static const uint kPlaces = 256u;
StructuredBuffer<float4> gAt;         // so many places in each cell, and the strands' piece that each lies on, which hides nothing from it, or -1
StructuredBuffer<float4> gFromWay;    // unit
static Lamp sLamp[1];
#define gLamps sLamp
#include "truth.slang"
#undef gLamps

[shader("compute")]
[numthreads(64, 1, 1)]
void csAnswer(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.rows) return;
    const uint i = g.row + t.x;
    Random r = randomOf(i, 77u, g.seed);
    sLamp[0].at = gFromWay[i].xyz, sLamp[0].kind = 1u, sLamp[0].size = 0.0, sLamp[0].casts = 1u, sLamp[0].light = 1.0;
    float4 sum = 0.0;
    for (uint k = 0; k < g.samples; ++k) {
        const float4 at = gAt[i * kPlaces + min(uint(r.one() * float(kPlaces)), kPlaces - 1u)];
        const float3 p = at.xyz;
        const int on = int(at.w);
        const float2 of = r.two();
        const float z = 1.0 - 2.0 * of.x, side = sqrt(max(1.0 - z * z, 0.0)), turn = 2.0 * PI * of.y;
        bool met;
        sum.rgb += light1(p, float3(side * cos(turn), side * sin(turn), z), r, 0.0, on, met) * (4.0 * PI);
        sum.a += reaches(p, sLamp[0].at, 0.0, 1e6, on) ? 1.0 : 0.0;
    }
    gSum[i] += sum;
}
