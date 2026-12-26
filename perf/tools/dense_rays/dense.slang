// The kernels of dense.cpp: shapes that change from frame to frame, their structures for rays, and rays asked of them.
struct Box { float3 low, high; };
struct Tile { uint first, points, triangles, pad; };  // a cluster's first corner, its corners, its triangles
struct Push {
    float4 toClip[4];
    float3 eye, right, up, ahead, sun;
    uint* grid;        // the grid's point that a point is, or a corner's point; compare: where it counts
    float* points;     // `stride` floats each
    uint* indices;     // three a triangle
    float* to;         // what a kernel writes
    float* seen;       // for each pixel: a place and the normal towards the eye there, 0 where nothing is; compare: the right answers
    float2* fold;      // the sheet's course, for a cloth
    Tile* tiles;
    Box* boxes;
    uint8_t* bytes;    // a cluster's triangles, by its own corners
    uint nx, ny, count, stride, shape, width, height, order;
    float amount, extent_x, extent_y, slack;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float3 at(uint i) { float* p = g.points + g.stride * i; return float3(p[0], p[1], p[2]); }

// ---- the shapes, from the grid's point and `amount`, how far they are from rest
static const float kPi = 3.14159265;
float3 sea(float2 p) {
    float3 o = float3(p, 0);
    [loop] for (uint k = 0; k < 24; ++k) {
        const float wave = 30.0 * pow(0.01, k / 23.0), r = frac(sin(k * 12.9898 + 4.0) * 43758.547);
        const float turn = (r - 0.5) * 2.4 + 1.3;
        const float2 d = float2(cos(turn), sin(turn));
        const float high = g.amount * 0.5 * wave / 30.0, phase = 2 * kPi * dot(d, p) / wave + 6.28 * frac(r * 91.7);
        o.z += high * sin(phase);
        o.xy += 0.5 * high * d * cos(phase);
    }
    return o;
}
// A ball pulled into a long tube that is bent and wrung.
float3 tube(float2 uv) {
    const float a = g.amount, round = 2 * kPi * uv.x + 2 * kPi * a * (uv.y - 0.5), lat = (uv.y - 0.5) * (kPi - 0.02);
    const float half_ = 1 + 8 * a, along = sin(lat) * half_, r = cos(lat) / sqrt(half_), bend = 1.5 * kPi * a;
    const float x = r * cos(round), y = r * sin(round);
    if (bend < 1e-3) return float3(x, y, along);
    const float rho = 2 * half_ / bend, t = along / rho;
    return float3(rho - (rho - x) * cos(t), y, (rho - x) * sin(t));
}
// A sheet laid in eight folds, with small wrinkles.
float3 cloth(uint ix, float2 p) {
    const float2 c = g.fold[ix];
    return float3(c.x, p.y, c.y) + 0.02 * g.amount * float3(0, sin(p.x * 9), sin(p.x * 5 + p.y * 7) + sin(p.y * 11));
}
// A sheet whose points a whirl carries round: neighbours at rest come to lie far apart.
float3 whirl(float2 p) {
    const float r = length(p), turn = g.amount * 6 * kPi * exp(-r * r / 6.0), c = cos(turn), s = sin(turn);
    return float3(c * p.x - s * p.y, s * p.x + c * p.y, 0.25 * sin(2.1 * p.x) * cos(1.7 * p.y));
}
float3 posed(uint grid) {
    const uint ix = grid % g.nx, iy = grid / g.nx;
    const float2 uv = float2(ix, iy) / float2(g.nx - 1, g.ny - 1), p = (uv - 0.5) * float2(g.extent_x, g.extent_y);
    if (g.shape == 0) return sea(p);
    if (g.shape == 1) return tube(uv);
    if (g.shape == 2) return cloth(ix, p);
    return whirl(p);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csPose(uint3 group : SV_GroupID, uint t : SV_GroupIndex) {
    const uint i = 64 * (group.x + 65535 * group.y) + t;
    if (i >= g.count) return;
    float3 p = posed(g.grid[i]);
    if (g.order == 7) {  // holes, some of single points and some over many clusters
        const uint2 q = uint2(g.grid[i] % g.nx, g.grid[i] / g.nx);
        if (length(float2(q % 200u) - 100) < 20 + 60 * frac(sin(float(q.x / 200 + 31 * (q.y / 200))) * 4711.3) || (q.x * 7919u + q.y * 104729u) % 977u == 0) p.x = asfloat(0x7FC00000u);
    }
    if (g.order == 8 && g.grid[i] == g.nx * (g.ny / 2) + g.nx / 2) p.x = asfloat(0x7FC00000u);  // one hole
    float* to = g.to + g.stride * i;
    to[0] = p.x, to[1] = p.y, to[2] = p.z;
    if (g.stride == 6) to[3] = 0, to[4] = 0, to[5] = 1;  // room for a normal; nothing here reads it
}
// today's: a triangle's corners, one after another
[shader("compute")]
[numthreads(64, 1, 1)]
void csCorners(uint3 group : SV_GroupID, uint t : SV_GroupIndex) {
    const uint i = 64 * (group.x + 65535 * group.y) + t;
    if (i >= g.count) return;
    [unroll] for (uint k = 0; k < 3; ++k) {
        const float3 p = at(g.indices[3 * i + k]);
        float* to = g.to + 9 * i + 3 * k;
        to[0] = p.x, to[1] = p.y, to[2] = p.z;
    }
}
// Each cluster's corners in one run, and its box. A group is a cluster.
groupshared float3 low[64], high[64];
[shader("compute")]
[numthreads(64, 1, 1)]
void csGather(uint3 group : SV_GroupID, uint t : SV_GroupIndex) {
    const uint k0 = group.x + 65535 * group.y;
    if (k0 >= g.count) return;
    const Tile c = g.tiles[k0];
    float3 lo = 1e30, hi = -1e30;
    for (uint i = t; i < c.points; i += 64) {
        const float3 p = at(g.grid[c.first + i]);
        float* to = g.to + 3 * (c.first + i);
        to[0] = p.x, to[1] = p.y, to[2] = p.z;
        lo = min(lo, p), hi = max(hi, p);
    }
    lo = WaveActiveMin(lo), hi = WaveActiveMax(hi);
    if (WaveIsFirstLane()) low[t] = lo, high[t] = hi; else low[t] = 1e30, high[t] = -1e30;
    GroupMemoryBarrierWithGroupSync();
    if (t == 0) {
        for (uint k = 1; k < 64; ++k) low[0] = min(low[0], low[k]), high[0] = max(high[0], high[k]);
        g.boxes[k0] = { low[0], high[0] };
    }
}

// ---- rays
[[vk::binding(0, 0)]] RaytracingAccelerationStructure scene;
float3 ahead(uint2 px) {
    const float2 s = (float2(px) + 0.5) / float2(g.width, g.height) * 2 - 1;
    return normalize(g.ahead + s.x * g.right - s.y * g.up);
}
float2 noise(uint2 px, uint k) {
    uint3 v = uint3(px, k) * 1664525u + 1013904223u;
    v.x += v.y * v.z, v.y += v.z * v.x, v.z += v.x * v.y, v ^= v >> 16;
    v.x += v.y * v.z, v.y += v.z * v.x, v.z += v.x * v.y;
    return float2(v.xy >> 8) * exp2(-24.0);
}
float closest(float3 from, float3 dir, out uint triangle, out float2 where) {
    RayDesc r = { from, 0, dir, 1e4 };
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, r);
    q.Proceed();
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return -1;
    triangle = q.CommittedPrimitiveIndex(), where = q.CommittedTriangleBarycentrics();
    return q.CommittedRayT();
}
bool blocked(float3 from, float3 dir) {
    RayDesc r = { from, 0, dir, 1e4 };
    RayQuery<RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, r);
    q.Proceed();
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT;
}
bool here(uint2 px, out float3 p, out float3 n) {
    float* s = g.seen + 6 * (px.y * g.width + px.x);
    p = float3(s[0], s[1], s[2]), n = float3(s[3], s[4], s[5]);
    return any(n != 0);
}
float3 hemisphere(float3 n, float2 u) {
    const float s = n.z >= 0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a;
    const float3 x = float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x), y = float3(b, s + n.y * n.y * a, -n.y);
    const float r = sqrt(u.x), f = 2 * kPi * u.y;
    return normalize(r * cos(f) * x + r * sin(f) * y + sqrt(max(0.0, 1 - u.x)) * n);
}
// the picture's own rays, from which `seen` is made with the reference's structure
[shader("compute")]
[numthreads(8, 8, 1)]
void csSeen(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.height) return;
    uint tri; float2 b;
    float* s = g.to + 6 * (t.y * g.width + t.x);
    const float3 d = ahead(t.xy);
    const float far = closest(g.eye, d, tri, b);
    float3 p = 0, n = 0;
    if (far >= 0) {
        const float3 x = at(g.indices[3 * tri]), y = at(g.indices[3 * tri + 1]), z = at(g.indices[3 * tri + 2]);
        n = normalize(cross(y - x, z - x));
        if (dot(n, d) > 0) n = -n;
        p = x + b.x * (y - x) + b.y * (z - x) + g.slack * n;
    }
    s[0] = p.x, s[1] = p.y, s[2] = p.z, s[3] = n.x, s[4] = n.y, s[5] = n.z;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFirst(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.height) return;
    uint tri; float2 b;
    g.to[t.y * g.width + t.x] = closest(g.eye, ahead(t.xy), tri, b);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csShadow(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.height) return;
    float3 p, n;
    float o = 0;
    if (here(t.xy, p, n) && dot(n, g.sun) > 0) o = blocked(p, g.sun) ? 1 : 2;
    g.to[t.y * g.width + t.x] = o;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csSky(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.height) return;
    float3 p, n;
    uint o = 0;
    if (here(t.xy, p, n))
        for (uint k = 0; k < 4; ++k) o |= blocked(p, hemisphere(n, noise(t.xy, k))) ? 1u << k : 0;
    g.to[t.y * g.width + t.x] = o;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFill(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.width || t.y >= g.height) return;
    float3 p, n;
    float o = -1;
    uint tri; float2 b;
    if (here(t.xy, p, n)) o = closest(p, hemisphere(n, noise(t.xy, 9)), tri, b);
    g.to[t.y * g.width + t.x] = o;
}
// A hit's triangle, from the ray query's numbers: `order` triangles for each cluster before it. Whether it is the right
// one shows in the place it gives.
float place_off(uint2 px, bool by_cluster) {
    RayDesc r = { g.eye, 0, ahead(px), 1e4 };
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(scene, RAY_FLAG_NONE, 0xFF, r);
    q.Proceed();
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return -1;
    const uint tri = q.CommittedPrimitiveIndex() + g.order * (by_cluster ? uint(q.CommittedClusterID()) : q.CommittedGeometryIndex());
    const float2 b = q.CommittedTriangleBarycentrics();
    const float3 x = at(g.indices[3 * tri]), y = at(g.indices[3 * tri + 1]), z = at(g.indices[3 * tri + 2]);
    return distance(x + b.x * (y - x) + b.y * (z - x), r.Origin + q.CommittedRayT() * r.Direction);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csByGeometry(uint3 t : SV_DispatchThreadID) { if (t.x < g.width && t.y < g.height) g.to[t.y * g.width + t.x] = place_off(t.xy, false); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csByCluster(uint3 t : SV_DispatchThreadID) { if (t.x < g.width && t.y < g.height) g.to[t.y * g.width + t.x] = place_off(t.xy, true); }
// counts: answers that differ at all; those that are more than a hundred-thousandth off; those that hit where the other
// misses; the largest share that two hits differ by, in millionths. `order` 1: words of bits, told apart bit by bit.
[shader("compute")]
[numthreads(64, 1, 1)]
void csCompare(uint3 group : SV_GroupID, uint t : SV_GroupIndex) {
    const uint i = 64 * (group.x + 65535 * group.y) + t;
    if (i >= g.count) return;
    const float a = g.to[i], b = g.seen[i];
    if (asuint(a) == asuint(b)) return;
    InterlockedAdd(g.grid[0], 1);
    if (g.order == 1) { InterlockedAdd(g.grid[2], countbits(uint(a) ^ uint(b))); return; }
    if ((a < 0) != (b < 0)) { InterlockedAdd(g.grid[2], 1); return; }
    const float off = abs(a - b) / max(abs(b), 1e-2);
    if (off > 1e-5) InterlockedAdd(g.grid[1], 1);
    InterlockedMax(g.grid[3], uint(min(off, 1000.0) * 1e6));
}

// ---- the raster of triangle numbers
float4 clip(float3 p) { return g.toClip[0] * p.x + g.toClip[1] * p.y + g.toClip[2] * p.z + g.toClip[3]; }
struct Out { float4 pos : SV_Position; nointerpolation uint id : ID; };
[shader("vertex")]
Out vsPull(uint v : SV_VertexID) {
    Out o;
    o.id = v / 3 + 1;
    o.pos = clip(at(g.indices[v]));
    return o;
}
[shader("fragment")]
uint fsPull(Out i) : SV_Target0 { return i.id; }
[shader("vertex")]
float4 vsIndexed(uint v : SV_VertexID) : SV_Position { return clip(at(v)); }
[shader("fragment")]
uint fsPrimitive(uint t : SV_PrimitiveID) : SV_Target0 { return t + 1; }
struct Vert { float4 pos : SV_Position; };
struct Prim { nointerpolation uint id : ID; };
[shader("fragment")]
uint fsMesh(Vert v, Prim p) : SV_Target0 { return p.id; }
bool in_view(Box b) {
    const float4 c = clip((b.low + b.high) / 2);
    const float3 e = (b.high - b.low) / 2;
    const float4 x = g.toClip[0], y = g.toClip[1], z = g.toClip[2];
    const float4 v = float4(c.w + c.x, c.w - c.x, c.w + c.y, c.w - c.y);
    const float4 a = abs(float4(x.w + x.x, x.w - x.x, x.w + x.y, x.w - x.y)) * e.x + abs(float4(y.w + y.x, y.w - y.x, y.w + y.y, y.w - y.y)) * e.y +
                     abs(float4(z.w + z.x, z.w - z.x, z.w + z.y, z.w - z.y)) * e.z;
    return all(v + a >= 0.0);
}
// a cluster of `order` triangles a group, left out where it lies outside the view
[shader("mesh")]
[numthreads(64, 1, 1)]
[outputtopology("triangle")]
void msTile(uint3 group : SV_GroupID, uint t : SV_GroupIndex, out indices uint3 tris[128], out vertices Vert verts[81], out primitives Prim prims[128]) {
    const uint k = group.x + 1024 * group.y;
    const bool in = k < g.count && in_view(g.boxes[k]);
    const Tile c = g.tiles[k];
    SetMeshOutputCounts(in ? c.points : 0, in ? c.triangles : 0);
    if (!in) return;
    [unroll] for (uint h = 0; h < 2; ++h) {
        const uint i = t + 64 * h;
        if (i < c.points) verts[i].pos = clip(at(g.grid[c.first + i]));
        if (i < c.triangles) {
            uint8_t* b = g.bytes + 3 * (g.order * k + i);
            tris[i] = uint3(b[0], b[1], b[2]);
            prims[i].id = g.order * k + i + 1;
        }
    }
}
