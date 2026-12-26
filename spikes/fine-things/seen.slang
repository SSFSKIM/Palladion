// A picture whose strands are found exactly, by rays, and lit by the cells: the light's own errors, without a drawing's.
#include "truth.slang"
#include "body.slang"
float4 atPoint(StructuredBuffer<float4> of, uint strand, float along) {
    const float x = along * float(g.points - 1u), i = min(floor(x), float(g.points - 2u));
    return lerp(of[strand * g.points + uint(i)], of[strand * g.points + uint(i) + 1u], x - i);
}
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
        if (m.strand == -1 && (g.part & 4u) == 0u) sum += float4(solidLit(m.place, m.normal), 1.0);
        else if (m.strand >= 0) sum += float4(strandLit(m.place, m.way, -d, colourAt(uint(m.strand), m.along), atPoint(gNear, uint(m.strand), m.along), atPoint(gFit, uint(m.strand), m.along), g.part), 1.0);
    }
    gSum[p.y * g.width + p.x] += sum;
}

struct Place { float3 at; uint piece; float3 way; float along; float3 v; uint strand; };
StructuredBuffer<Place> gAt;
RWStructuredBuffer<float4> gHeld;  // the cells' light of lamp 0 at a place, its ways, and what the strand there makes of both parts
[shader("compute")]
[numthreads(64, 1, 1)]
void csHeld(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.rows) return;
    const Place p = gAt[t.x];
    const float3 in = (p.at - gGrid.from) / (gGrid.cell * float3(gGrid.size)), c = colourAt(p.strand, p.along);
    float4 light = gLight[0].SampleLevel(gLinear, in, 0.0), way = gWay[0].SampleLevel(gLinear, in, 0.0);
    float3 e, b;
    across(p.way, p.v, e, b);
    light.w = gOwn[0].SampleLevel(gLinear, in, 0.0).y * nearLets(atPoint(gNear, p.strand, p.along), normalize(gLamps[0].at - p.at));
    if (g.part == 1u) putRight(light, way, atPoint(gNear, p.strand, p.along), atPoint(gFit, p.strand, p.along), p.way, e, b, false);
    gHeld[t.x * 4u] = light, gHeld[t.x * 4u + 1u] = way;
    gHeld[t.x * 4u + 2u] = float4(strandLit(p.at, p.way, p.v, c, atPoint(gNear, p.strand, p.along), atPoint(gFit, p.strand, p.along), 1u), 0.0), gHeld[t.x * 4u + 3u] = float4(strandLit(p.at, p.way, p.v, c, atPoint(gNear, p.strand, p.along), atPoint(gFit, p.strand, p.along), 2u), 0.0);
}

StructuredBuffer<float4> gTold;  // light and ways of each place, as gHeld has them
[shader("compute")]
[numthreads(64, 1, 1)]
void csAnswer(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.rows) return;
    const Place p = gAt[t.x];
    const Strand look = strandOf(g.roughness, g.tilt, g.specular);
    float3 e, b;
    across(p.way, p.v, e, b);
    const StrandSeen seen = strandSeen(look, dot(p.v, p.way));
    gHeld[t.x] = float4(answers(look, seen, rowAt(seen.cosine), strandLoss(look, colourAt(p.strand, p.along)), heldAt(gTold[t.x * 2u], gTold[t.x * 2u + 1u], p.way), e), 0.0);
}

// The cells' own numbers for lamp 0 where a strand is seen, as pictures: g.part says which.
[shader("compute")]
[numthreads(8, 8, 1)]
void csFields(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y + g.row >= g.height || t.y >= g.rows) return;
    const uint2 p = uint2(t.x, t.y + g.row);
    Random r = randomOf(p.x, p.y, g.seed);
    const float2 at = (float2(p) + r.two()) / float2(g.width, g.height) * 2.0 - 1.0;
    const float3 d = normalize(g.ahead + g.right * (at.x * g.tan_ * float(g.width) / float(g.height)) - g.up * (at.y * g.tan_));
    const Met m = follow(g.eye, d, 0.0, 1e6, -1);
    if (m.strand < 0) return;
    const float3 in = (m.place - gGrid.from) / (gGrid.cell * float3(gGrid.size));
    const float4 light = gLight[0].SampleLevel(gLinear, in, 0.0), way = gWay[0].SampleLevel(gLinear, in, 0.0);
    const Held h = heldAt(light, way, m.way);
    const Cell c = cellAt(m.place, 0.0);
    float along;
    mainWay(c, m.way, 3u, along);
    float3 o = 0.0;
    if (g.part == 0u) o = gOwn[0].SampleLevel(gLinear, in, 0.0).x;
    if (g.part == 1u) o = light.rgb;
    if (g.part == 2u) o = length(h.side);
    if (g.part == 3u) o = sqrt(h.spread);
    if (g.part == 4u) o = along;
    if (g.part == 5u) o = min(c.all, 10.0) * .1;
    if (g.part == 6u) o = m.way * .5 + .5;
    if (g.part == 7u) o = max(dot(h.side, -d), 0.0);
    gSum[p.y * g.width + p.x] += float4(o, 1.0);
}
