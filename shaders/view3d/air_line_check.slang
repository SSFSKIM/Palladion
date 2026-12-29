// Fixture only (view3d/tests/air_line_gpu_test.cpp): what air.slang says of any line of sight, from the eye or through an open lens; and
// a walk through a body whose lines a formula has, a ball of even mist.
#include "air.slang"
struct Ask {
    AirLine line;
    float s;
    uint open;
};
struct Said {
    float4 light, plain, adds, hides;  // as AirSum has them
};
struct AsksPush {
    AirHead* air;
    BodyAt* bodies;
    Ask* asks;
    Said* said;
    uint count, pad;
};
[[vk::push_constant]] ConstantBuffer<AsksPush> gAsks;
BodyAt* viewBodies(AirHead* air) { return gAsks.bodies; }
[shader("compute")]
[numthreads(64, 1, 1)]
void csAsks(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gAsks.count) return;
    const Ask a = gAsks.asks[t.x];
    AirSum o;
    if (a.open != 0u) o = airSum(gAsks.air, a.line, a.s);
    else o = airSum(gAsks.air, a.line.place, a.s);
    Said said;
    said.light = float4(o.light, o.weight), said.plain = float4(o.plain, o.left), said.adds = float4(o.adds, o.open), said.hides = float4(o.hides, 0.0);
    gAsks.said[t.x] = said;
}

struct Walk {
    float4 eye, across, up, ahead;  // air.h's AirSight, in the space where the ball is the unit one; the picture's shift is the w of `across` and `up`
    float4 colour;                  // and how much mist it is through its middle
    float2 scale;                   // a texel, of the picture's -1..1
    BodyRange range;
    uint row, tiles;                // of BODY_SIDE texels: in a row, and in all
    uint2 pad;
};
struct WalkPush {
    Walk* walk;
    uint* places;
    DescriptorHandle<RWTexture2D<float4>> whole;
};
[[vk::push_constant]] ConstantBuffer<WalkPush> gWalk;
[shader("compute")]
[numthreads(BODY_SIDE, BODY_SIDE, 1)]
void csWalk(uint3 t : SV_DispatchThreadID, uint3 group : SV_GroupID) {
    const Walk w = *gWalk.walk;
    const uint tile = group.y * w.row + group.x;
    gWalk.places[tile] = tile;
    gWalk.places[bodyLies(w.tiles, w.tiles) + tile] = 0xffff0000u;  // anywhere
    const float2 q = (float2(t.xy) + 0.5) * w.scale + float2(-1.0, 1.0) - float2(w.across.w, w.up.w);
    const float3 along = w.ahead.xyz + q.x * w.across.xyz + q.y * w.up.xyz;
    const float a = dot(along, along), b = dot(w.eye.xyz, along), left = b * b - a * (dot(w.eye.xyz, w.eye.xyz) - 1.0);
    float4 whole = float4(0);
    if (left > 0.0) {
        const float reach = sqrt(left) / a, cover = 1.0 - exp(-w.colour.a * reach * sqrt(a));
        whole = float4(cover * w.colour.rgb, cover);
        // Where it begins, and where it ends with all of it: between them it grows as through even mist.
        uint* record = gWalk.places + bodyRecords(w.tiles) + ((tile * BODY_SIDE + t.y % BODY_SIDE) * BODY_SIDE + t.x % BODY_SIDE) * BODY_RECORD;
        record[0] = w.range.code(-b / a - reach) | w.range.code(-b / a + reach) << 16;
        [ForceUnroll] for (uint k = 1u; k < BODY_RECORD; ++k) record[k] = ~0u;
    }
    gWalk.whole[t.xy] = whole;
}
