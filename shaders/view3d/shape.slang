// The motion of the surfaces that change their shape during engine.shutter's shutter (view3d/shutter.h), which follows from
// no matrix: each of the view's samples of them gets, beside its depth and its draw's code, how far the place it shows goes
// on the screen over the view's part of the shutter, from where the surface's formula puts its corners at the two ends.
#include "draw_code.slang"
struct Ends {
    float4 clip[4];         // the draw's matrix to clip, column after column
    float4 from[4], to[4];  // object space to (x px, y px, 1, depth) times w
    float3 originHigh;      // of copies: all three from the scene's space about this origin, and whether the view turns front faces round
    uint mirrored;
    float3 originLow;
    uint extent;  // the raster target: width | height << 16
};
#ifdef SHAPE_COPIES
struct Place { float turn[9], high[3], low[3]; uint word; };  // places.slang's
struct Chunk { uint draw, place, looks, places, mesh, indices, triangles, points; };  // shade.slang's
struct Mesh { uint* now; uint* from; uint* to; uint* indices; };  // its points at the three steps, which are one for what keeps its shape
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
    float ahead;  // two quarters: positive for the first view, negative for the second; zero for explicit ends
    uint pad;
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
    float ahead;   // not 0: `from` and `to` are half the shutter apart, and the ends so much of their way before `now` and after it
    uint before;   // an eight-step pose: one or two of the three intervals precede this view; zero otherwise
    DescriptorHandle<Texture2D<float2>> nearest;  // in y, the code of each pixel's nearest draw, below 0 where its samples differ
    DescriptorHandle<Texture2D<uint2>> given;     // in y, one more than its thingOf (moved.slang)
};
#endif
[[vk::push_constant]] ConstantBuffer<ShapePush> g;

struct Corner {
    float4 pos : SV_Position;
    // A thin face can cover a sample without covering the pixel centre. Extrapolating to the centre can put
    // either end behind the camera and send a motion of thousands of pixels through the shutter's tile lists.
    // Interpolate both ends at a covered place, still once per fragment.
    centroid float4 here : HERE;  // SV_Position itself ignores centroid; same coordinates as from and to
    centroid float4 from : FROM;
    centroid float4 to : TO;
#ifdef SHAPE_COPIES
    nointerpolation uint faces : FACES;  // the draw << 2 | whether its back faces are left out << 1 | its front faces
    nointerpolation uint thing : THING;  // thingOf
#endif
};
float4 here(float4 clip) {
    const float2 size = float2(g.ends->extent & 65535u, g.ends->extent >> 16u);
    return float4((clip.w + float2(clip.x, -clip.y)) * (0.5 * size), clip.w, clip.z);
}
float4 ended(float3 p, float4 rows[4]) {
    const float4 q = float4(p, 1.0);
    return float4(dot(rows[0], q), dot(rows[1], q), dot(rows[2], q), dot(rows[3], q));
}
bool has(float3 p) { return abs(p.x) + abs(p.y) + abs(p.z) < 1e30; }
#ifdef SHAPE_COPIES
// The axes of the same two sides, without their lengths. A child can be flat, or reflected.
// Its stretch is not lost: we only use the basis to find the turn between the two placements.
struct Axes { float3 x, y, z; };
Axes axesOf(Place a) {
    Axes o;
    o.x = float3(a.turn[0], a.turn[1], a.turn[2]);
    o.y = float3(a.turn[3], a.turn[4], a.turn[5]);
    o.z = float3(a.turn[6], a.turn[7], a.turn[8]);
    return o;
}
float3 corner(Axes a, float3 p) { return a.x * p.x + a.y * p.y + a.z * p.z; }
float3 centre(Place a) {
    precise float3 high = float3(a.high[0], a.high[1], a.high[2]) - g.ends->originHigh;
    precise float3 low = float3(a.low[0], a.low[1], a.low[2]) - g.ends->originLow;
    precise float3 middle = high + low;
    return middle;
}
float sq(float3 p) { return dot(p, p); }
bool basis(inout Axes a, float3 normal) {
    if (!(sq(normal) > 0.0)) return false;
    a.x = normalize(a.x);
    a.z = normalize(normal);
    a.y = cross(a.z, a.x);
    return true;
}
// Unit quaternion for the shorter turn, from the trace and skew part of B A^T. At half
// a revolution those both vanish, but the axis itself is fixed by the turn.
float4 turnOf(Axes a, Axes b) {
    const float4 still = float4(0, 0, 0, 1);
    if (all(a.x == b.x) && all(a.y == b.y) && all(a.z == b.z)) return still;
    float3 n = cross(a.x, a.y), m = cross(b.x, b.y);
    if (!(min(sq(n), sq(m)) > 0.0)) {
        n = cross(a.x, a.z), m = cross(b.x, b.z);
        if (!(min(sq(n), sq(m)) > 0.0)) {
            a.x = a.y, b.x = b.y;
            n = cross(a.x, a.z), m = cross(b.x, b.z);
        }
    }
    if (!basis(a, n) || !basis(b, m)) return still;
    const float3 v = cross(a.x, b.x) + cross(a.y, b.y) + cross(a.z, b.z);
    const float w = 1.0 + dot(a.x, b.x) + dot(a.y, b.y) + dot(a.z, b.z);
    if (w > 1e-6) return normalize(float4(v, w));
    float3 axis = a.x + b.x;
    if (sq(axis) < sq(a.y + b.y)) axis = a.y + b.y;
    if (sq(axis) < sq(a.z + b.z)) axis = a.z + b.z;
    return float4(normalize(axis) * (dot(axis, v) < 0.0 ? -1.0 : 1.0), 0.0);
}
float3 turn(float3 p, float3 axis, float w) {
    return p + 2.0 * cross(axis, cross(axis, p) + w * p);
}
// Only for views a half-shutter apart. Centre each span on its own view. First undo the
// relative rotation to measure growth, with it how the thing itself changes its shape, then rotate by half the angle either way. The
// origin moves in a straight line, as in scene::Between for an ordinary draw.
void quarter(Place a, Place b, float3 atFirst, float3 atLast, out float3 from, out float3 to) {
    const Axes l = axesOf(a), r = axesOf(b);
    const float4 q = turnOf(l, r);
    const float3 x = corner(l, atFirst), y = corner(r, atLast);
    const bool first = g.ahead > 0.0;
    const float3 own = first ? x : y;
    const float3 growth = .5 * (first ? turn(y, -q.xyz, q.w) - x : y - turn(x, q.xyz, q.w));
    const float4 h = normalize(q + float4(0, 0, 0, 1));
    const float3 here = first ? centre(a) : centre(b), shift = .5 * (centre(b) - centre(a));
    from = here - shift + turn(own - growth, -h.xyz, h.w);
    to = here + shift + turn(own + growth, h.xyz, h.w);
}

bool isThere(Place at) {
    const Axes a = axesOf(at);
    return any(a.x != 0.0) || any(a.y != 0.0) || any(a.z != 0.0);
}
// Where a place puts a point, from the origin; false where the copy is not there at that step.
bool placed(Place* places, uint place, float3 p, inout float3 to) {
    const Place at = places[place];
    if (!isThere(at)) return false;
    to = corner(axesOf(at), p) + centre(at);
    return true;
}
float3 pointIn(uint* points, uint i) { return float3(asfloat(points[i]), asfloat(points[i + 1u]), asfloat(points[i + 2u])); }
[shader("vertex")]
Corner vsShape(uint v : SV_VertexID) {
    Corner o;
    o.pos = float4(2.0, 2.0, 2.0, 1.0), o.here = o.from = o.to = float4(0.0, 0.0, 1.0, 0.0), o.faces = o.thing = 0u;
    const uint triangle = g.first + v / 3u, k = triangle & ((1u << g.bits) - 1u);
    const Chunk chunk = g.chunks[triangle >> g.bits];
    if (k >= chunk.triangles) return o;
    const Mesh mesh = g.meshes[chunk.mesh];
    const uint i = chunk.points + 6u * mesh.indices[chunk.indices + 3u * k + v % 3u];
    const float3 p = pointIn(mesh.now, i);
    float3 now;
    if (!placed(g.now, chunk.place, p, now)) return o;
    o.pos = g.ends->clip[0] * now.x + g.ends->clip[1] * now.y + g.ends->clip[2] * now.z + g.ends->clip[3];
    o.here = here(o.pos);
    float3 from = now, to = now;  // one that is not there at an end stays where the view has it
    const float3 a = pointIn(mesh.from, i), b = pointIn(mesh.to, i);
    if (g.ahead == 0.0) {
        placed(g.from, chunk.place, has(a) ? a : p, from), placed(g.to, chunk.place, has(b) ? b : p, to);
    } else if (isThere(g.from[chunk.place]) && isThere(g.to[chunk.place])) {
        const bool both = has(a) && has(b);  // without its place at an end a corner goes as the copy does
        quarter(g.from[chunk.place], g.to[chunk.place], both ? a : p, both ? b : p, from, to);
    }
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
float4 there(float* points, uint i, float3 now, float side, float4 rows[4]) {
    float3 p = at(points, i);
    if (g.ahead != 0.0) p = now + g.ahead * side * (at(g.to, i) - at(g.from, i));
    if (!has(p)) p = now;
    return ended(p, rows);
}
[shader("vertex")]
Corner vsShape(uint v : SV_VertexID) {
    const uint i = g.indices[v];
    const float3 p = at(g.now, i);
    Corner o;
    o.pos = g.ends->clip[0] * p.x + g.ends->clip[1] * p.y + g.ends->clip[2] * p.z + g.ends->clip[3];
    o.here = here(o.pos);
    o.from = there(g.from, i, p, -1.0, g.ends->from);
    o.to = there(g.to, i, p, 1.0, g.ends->to);
    return o;
}
bool left(Corner i, bool front) { return g.cull != 0u && front == (g.cull == 2u); }
float codeOf(Corner i) { return g.code; }
uint thingIn(Corner i, float code) { return drawOf(code); }
#endif
bool shows(Corner i, bool front) {
    if (left(i, front)) return false;
    const float code = codeOf(i);
    if (g.under == 1u && abs(g.nearest.Load(int3(int2(i.pos.xy), 0)).y) == code) return false;
    return !(g.under == 2u && g.given.Load(int3(int2(i.pos.xy), 0)).y == thingIn(i, code) + 1u);
}
[shader("fragment")]
float4 fsShape(Corner i, bool front : SV_IsFrontFace) : SV_Target0 {
    if (!shows(i, front)) discard;
    const float2 a = i.from.xy / max(i.from.z, 1e-3), b = i.to.xy / max(i.to.z, 1e-3);
    float2 way = b - a;
#ifndef SHAPE_COPIES
    // A change of pose can jump across the view. If one side hardly moves by comparison, follow
    // that local motion instead of sweeping over the gap. Compare both slopes over the full chord.
    if (g.before != 0u && dot(way, way) > 16.0) {
        const float2 at = i.here.xy / max(i.here.z, 1e-3);
        const float2 left = (at - a) * (3.0 / float(g.before)), right = (b - at) * (3.0 / float(3u - g.before));
        const float2 local = dot(left, left) < dot(right, right) ? left : right;
        if (dot(way, way) > 16.0 * dot(local, local)) way = local;
    }
#endif
    return float4(clamp(way * g.scale, -8192.0, 8192.0), i.here.w / i.here.z, codeOf(i));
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
    const float depth = i.here.w / i.here.z;
    Ways o;
    o.places = clamp(float4(i.from.xy / w.x, i.to.xy / w.y) - (i.here.xyxy / i.here.z), -8192.0, 8192.0);
    o.depths = float4(clamp(float2(i.from.w, i.to.w) / w / max(depth, 1e-9), 0.0, 1024.0), depth, codeOf(i));
    return o;
}
