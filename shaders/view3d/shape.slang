// The motion of the surfaces that change their shape during engine.shutter's shutter (view3d/shutter.h), which follows from
// no matrix: each of the view's samples of them gets, beside its depth and its draw's code, how far the place it shows goes
// on the screen over the view's part of the shutter, from where the surface's formula puts its corners at the two ends.
#include "draw_code.slang"
struct Ends {
    float4 clip[4];         // the draw's matrix to clip, column after column
    float4 from[4], to[4];  // object space to (x px, y px, 1, depth) times w
};
struct ShapePush {
    Ends* ends;
    float* now;    // six floats a corner: the view's step, and the two ends
    float* from;
    float* to;
    uint* indices;
    float scale;   // of the way between the two ends, as motion.slang's
    float code;    // draw_code.slang's
    uint cull;     // 0: both faces are drawn; else one more than whether the front faces are the culled ones
    uint under;    // of the layer under the nearest surfaces: not where the draw is a pixel's nearest, which `nearest` has (1) or `given` (2)
    float ahead;   // not 0: `from` and `to` are half the shutter apart, and the ends so much of their way before `now` and after it
    uint none;
    DescriptorHandle<Texture2D<float2>> nearest;  // in y, the code of each pixel's nearest draw
    DescriptorHandle<Texture2D<uint2>> given;     // in y, one more than it (surfaces.slang)
};
[[vk::push_constant]] ConstantBuffer<ShapePush> g;

struct Corner {
    float4 pos : SV_Position;
    float4 from : FROM;
    float4 to : TO;
};
float3 at(float* points, uint i) { return float3(points[6u * i], points[6u * i + 1u], points[6u * i + 2u]); }
bool has(float3 p) { return abs(p.x) + abs(p.y) + abs(p.z) < 1e30; }
// A corner that the surface doesn't have at that end stays where the view has it.
float4 there(float* points, uint i, float3 now, float side, float4 rows[4]) {
    float3 p = at(points, i);
    if (g.ahead != 0.0) p = now + g.ahead * side * (at(g.to, i) - at(g.from, i));
    if (!has(p)) p = now;
    const float4 q = float4(p, 1.0);
    return float4(dot(rows[0], q), dot(rows[1], q), dot(rows[2], q), dot(rows[3], q));
}
[shader("vertex")]
Corner vsShape(uint v : SV_VertexID) {
    const uint i = g.indices[v];
    const float3 p = at(g.now, i);
    Corner o;
    o.pos = g.ends->clip[0] * p.x + g.ends->clip[1] * p.y + g.ends->clip[2] * p.z + g.ends->clip[3];
    o.from = there(g.from, i, p, -1.0, g.ends->from);
    o.to = there(g.to, i, p, 1.0, g.ends->to);
    return o;
}
bool shows(Corner i, bool front) {
    if (g.cull != 0u && front == (g.cull == 2u)) return false;
    if (g.under == 1u && g.nearest.Load(int3(int2(i.pos.xy), 0)).y == g.code) return false;
    return !(g.under == 2u && g.given.Load(int3(int2(i.pos.xy), 0)).y == drawOf(g.code) + 1u);
}
[shader("fragment")]
float4 fsShape(Corner i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (!shows(i, front)) discard;
    const float2 way = i.to.xy / max(i.to.z, 1e-3) - i.from.xy / max(i.from.z, 1e-3);
    return float4(clamp(way * g.scale, -8192.0, 8192.0), i.pos.z, g.code);
}
// For one view in the middle of the shutter, the two halves apart: where each sample is when the shutter opens and when it
// closes, in px from here, and its depth there, each over the one it has here (the raster's, which falls with the distance).
struct Ways {
    float4 places : SV_Target0;  // from, then to
    float4 depths : SV_Target1;  // from, to, then as fsShape's: this depth and the draw's code
};
[shader("fragment")]
Ways fsShapeWays(Corner i, bool front : SV_IsFrontFace) {
    if (!shows(i, front)) discard;
    const float2 w = max(float2(i.from.z, i.to.z), 1e-3);
    Ways o;
    o.places = clamp(float4(i.from.xy / w.x, i.to.xy / w.y) - i.pos.xyxy, -8192.0, 8192.0);
    o.depths = float4(clamp(float2(i.from.w, i.to.w) / w / max(i.pos.z, 1e-9), 0.0, 1024.0), i.pos.z, g.code);
    return o;
}
