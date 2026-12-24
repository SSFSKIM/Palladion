// The motion of the surfaces that change their shape during engine.shutter's shutter (view3d/shutter.h), which follows from
// no matrix: each of the view's samples of them gets, beside its depth and its draw's code, how far the place it shows goes
// on the screen over the view's part of the shutter, from where the surface's formula puts its corners at the two ends.
#include "draw_code.slang"
struct Ends {
    float4 clip[4];         // the draw's matrix to clip, column after column
    float4 from[3], to[3];  // object space to (x px, y px, 1) times w
    float3 originHigh;      // of copies: all three from the scene's space about this origin, and whether the view turns front faces round
    uint mirrored;
    float3 originLow;
    uint pad;
};
#ifdef SHAPE_COPIES
struct Place { float turn[9], high[3], low[3]; uint word; };  // places.slang's
struct Chunk { uint draw, place, looks, places, mesh, indices, triangles; };  // shade.slang's
struct Mesh { uint* vertices; uint* indices; };
static const uint kFlagDoubleSided = 512u;
struct ShapePush {
    Ends* ends;
    Chunk* chunks;
    Mesh* meshes;
    Place* now;    // the copies' at the view's step, and at the two ends
    Place* from;
    Place* to;
    uint first;    // one less than the first triangle's number, counted from the first chunk
    uint bits;
    float scale;
    uint under;
    DescriptorHandle<Texture2D<float2>> nearest;
    DescriptorHandle<Texture2D<uint2>> given;
};
#else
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
    DescriptorHandle<Texture2D<float2>> nearest;  // in y, the code of each pixel's nearest draw
    DescriptorHandle<Texture2D<uint2>> given;     // in y, one more than its thingOf (moved.slang)
};
#endif
[[vk::push_constant]] ConstantBuffer<ShapePush> g;

struct Corner {
    float4 pos : SV_Position;
    float3 from : FROM;
    float3 to : TO;
#ifdef SHAPE_COPIES
    nointerpolation uint faces : FACES;  // the draw << 2 | whether its back faces are left out << 1 | its front faces
    nointerpolation uint thing : THING;  // thingOf
#endif
};
float3 ended(float3 p, float4 rows[3]) {
    const float4 q = float4(p, 1.0);
    return float3(dot(rows[0], q), dot(rows[1], q), dot(rows[2], q));
}
#ifdef SHAPE_COPIES
// Where a place puts a point, from the origin; false where the copy is not there at that step.
bool placed(Place* places, uint place, float3 p, inout float3 to) {
    const Place at = places[place];
    float3 x = float3(at.turn[0], at.turn[1], at.turn[2]), y = float3(at.turn[3], at.turn[4], at.turn[5]), z = float3(at.turn[6], at.turn[7], at.turn[8]);
    if (all(x == 0.0) && all(y == 0.0) && all(z == 0.0)) return false;
    precise float3 high = float3(at.high[0], at.high[1], at.high[2]) - g.ends->originHigh;
    precise float3 low = float3(at.low[0], at.low[1], at.low[2]) - g.ends->originLow;
    precise float3 middle = high + low;
    to = x * p.x + y * p.y + z * p.z + middle;
    return true;
}
[shader("vertex")]
Corner vsShape(uint v : SV_VertexID) {
    Corner o;
    o.pos = float4(2.0, 2.0, 2.0, 1.0), o.from = o.to = float3(0.0, 0.0, 1.0), o.faces = o.thing = 0u;
    const uint triangle = g.first + v / 3u, k = triangle & ((1u << g.bits) - 1u);
    const Chunk chunk = g.chunks[triangle >> g.bits];
    if (k >= chunk.triangles) return o;
    const Mesh mesh = g.meshes[chunk.mesh];
    float* at = (float*)(mesh.vertices + 6u * mesh.indices[chunk.indices + 3u * k + v % 3u]);
    const float3 p = float3(at[0], at[1], at[2]);
    float3 now;
    if (!placed(g.now, chunk.place, p, now)) return o;
    o.pos = g.ends->clip[0] * now.x + g.ends->clip[1] * now.y + g.ends->clip[2] * now.z + g.ends->clip[3];
    float3 from = now, to = now;  // one that is not there at an end stays where the view has it
    placed(g.from, chunk.place, p, from), placed(g.to, chunk.place, p, to);
    o.from = ended(from, g.ends->from), o.to = ended(to, g.ends->to);
    const bool mirrored = (g.now[chunk.place].word & 1u) != g.ends->mirrored;
    o.faces = chunk.draw << 2 | ((chunk.places & kFlagDoubleSided) != 0u ? 0u : mirrored ? 1u : 2u);
    o.thing = thingOf(chunk.draw, chunk.place);
    return o;
}
bool left(Corner i, bool front) { return (i.faces & (front ? 1u : 2u)) != 0u; }
float codeOf(Corner i) { return drawCode(i.faces >> 2, false); }
uint thingIn(Corner i, float code) { return i.thing; }
#else
float3 at(float* points, uint i) { return float3(points[6u * i], points[6u * i + 1u], points[6u * i + 2u]); }
// A corner that the surface doesn't have at that end stays where the view has it.
float3 there(float* points, uint i, float3 now, float4 rows[3]) {
    float3 p = at(points, i);
    if (!(abs(p.x) + abs(p.y) + abs(p.z) < 1e30)) p = now;
    return ended(p, rows);
}
[shader("vertex")]
Corner vsShape(uint v : SV_VertexID) {
    const uint i = g.indices[v];
    const float3 p = at(g.now, i);
    Corner o;
    o.pos = g.ends->clip[0] * p.x + g.ends->clip[1] * p.y + g.ends->clip[2] * p.z + g.ends->clip[3];
    o.from = there(g.from, i, p, g.ends->from);
    o.to = there(g.to, i, p, g.ends->to);
    return o;
}
bool left(Corner i, bool front) { return g.cull != 0u && front == (g.cull == 2u); }
float codeOf(Corner i) { return g.code; }
uint thingIn(Corner i, float code) { return drawOf(code); }
#endif
[shader("fragment")]
float4 fsShape(Corner i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (left(i, front)) discard;
    const float code = codeOf(i);
    if (g.under == 1u && g.nearest.Load(int3(int2(i.pos.xy), 0)).y == code) discard;
    if (g.under == 2u && g.given.Load(int3(int2(i.pos.xy), 0)).y == thingIn(i, code) + 1u) discard;
    const float2 way = i.to.xy / max(i.to.z, 1e-3) - i.from.xy / max(i.from.z, 1e-3);
    return float4(clamp(way * g.scale, -8192.0, 8192.0), i.pos.z, code);
}
