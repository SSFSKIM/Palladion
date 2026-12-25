//! targets spirv
// Study 16, a trial: a view's pixels whose colour is read from pictures of the same film at stated frames (keys), each two held
// against each other (csKeep); the view's surfaces without those pixels (csMask), so that every pass of light, material and shading
// skips them; and the picture put together (csMerge). csTake and csStore carry a key from the frame that drew it to those that read it.
#include "../view3d/surfaces.slang"

struct KeyPlace {
    SurfaceCamera camera;
    float4 from, ahead, x, y;
};
struct Keep {
    SurfaceCamera camera;     // of the view, its margin in it
    uint width, height, draws, chunksAt;   // in words from here
    uint matricesAt, sharp;                // three rows of four for each draw and then one for the copies, a key after the other
    float threshold, least;
    float4 level[8];          // x: how far between the two it lies
    KeyPlace key[16];
};
struct Push {
    Keep* f;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<float4>> colourA;
    DescriptorHandle<Texture2D<uint2>> planeA;
    DescriptorHandle<Texture2D<float4>> colourB;
    DescriptorHandle<Texture2D<uint2>> planeB;
    DescriptorHandle<RWTexture2D<float4>> kept;
    uint level, a, b, first;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float3 code(float3 v) {
    v = saturate(v);
    return 255.0 * select(v <= .0031308, 12.92 * v, 1.055 * pow(max(v, 1e-9), 1.0 / 2.4) - .055);
}
// Whether texel `q` of a key shows the surface: at the point `at` with the normal `flat`.
bool same(Keep* f, uint key, uint2 kk, int2 q, float3 at, float3 flat, float side) {
    const float depth = asfloat(kk.x);
    if (dot(fromOctahedral(kk.y & 0xfffffffu, 14), flat) < .9) return false;
    const float2 px = float2(q) + .5;
    const SurfaceCamera c = f->key[key].camera;
    const float3 aside = c.across * px.x + c.down * px.y;
    return abs(dot(c.origin + c.ahead * depth + aside * (c.perspective != 0.0 ? depth : 1.0) - at, flat)) < 1.5 * side;
}
// What key `key` shows at the surface: its colour, and how much of the four texels about it is that surface.
float4 readKey(Keep* f, uint key, DescriptorHandle<Texture2D<float4>> colour, DescriptorHandle<Texture2D<uint2>> plane, uint draw, float3 point, float3 normal) {
    float4* m = (float4*)((uint*)f + f->matricesAt) + 3u * (key * (f->draws + 1u) + draw);
    if (all(m[0] == 0.0)) return 0.0;
    const float4 one = float4(point, 1.0);
    const float3 at = float3(dot(m[0], one), dot(m[1], one), dot(m[2], one));
    const float3 flat = normalize(float3(dot(m[0].xyz, normal), dot(m[1].xyz, normal), dot(m[2].xyz, normal)));
    const KeyPlace p = f->key[key];
    const float3 way = at - p.from.xyz;
    const float deep = p.camera.perspective != 0.0 ? dot(way, p.ahead.xyz) : 1.0;
    if (!(deep > 0.0)) return 0.0;
    const float2 px = float2(dot(way, p.x.xyz), dot(way, p.y.xyz)) / deep;
    const int2 size = int2(p.camera.width, p.camera.height);
    if (any(px < 0.0) || any(px >= float2(size))) return 0.0;
    const float side = p.camera.perspective != 0.0 ? p.camera.pixel * deep : p.camera.pixel;
    const float2 t = px - .5, base = floor(t), w = t - base;
    float4 sum = 0.0;
    for (uint i = 0; i < 4; ++i) {
        const int2 d = int2(i & 1u, i >> 1), q = clamp(int2(base) + d, 0, size - 1);
        const float2 share = select(d == 1, w, 1.0 - w);
        const float weight = share.x * share.y;
        if (weight < 1e-3) continue;
        const float4 c = colour.Load(int3(q, 0));
        if (c.a < .5 || !same(f, key, plane.Load(int3(q, 0)), q, at, flat, side)) continue;
        sum += weight * float4(c.rgb, 1.0);
    }
    if (sum.a < f->least) return 0.0;
    sum.rgb /= sum.a;
    if (f->sharp == 0u || sum.a < .998) return sum;
    float4 a[2];
    const float4 cube[2] = { float4(1.0, w.x, w.x * w.x, w.x * w.x * w.x), float4(1.0, w.y, w.y * w.y, w.y * w.y * w.y) };
    [ForceUnroll] for (uint i = 0; i < 2; ++i)
        a[i] = float4(dot(cube[i], float4(0, -.5, 1, -.5)), dot(cube[i], float4(1, 0, -2.5, 1.5)), dot(cube[i], float4(0, .5, 2, -1.5)), dot(cube[i], float4(0, 0, -.5, .5)));
    float3 more = 0.0, low = 1e9, high = 0.0;
    for (uint y = 0; y < 4; ++y)
        for (uint x = 0; x < 4; ++x) {
            const int2 q = int2(base) + int2(x, y) - 1;
            if (any(q < 0) || any(q >= size)) return sum;
            const float4 c = colour.Load(int3(q, 0));
            if (c.a < .5 || !same(f, key, plane.Load(int3(q, 0)), q, at, flat, side)) return sum;
            more += a[0][x] * a[1][y] * c.rgb;
            if (x - 1u < 2u && y - 1u < 2u) { low = min(low, c.rgb); high = max(high, c.rgb); }
        }
    return float4(clamp(more, low, high), 1.0);  // no brighter and no darker than the four about it
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csKeep(uint3 id : SV_DispatchThreadID) {
    Keep* f = g.f;
    const int2 p = int2(id.xy);
    if (any(id.xy >= uint2(f->width, f->height))) return;
    if (g.first == 0u && g.kept.Load(p).a > 0.0) return;
    float4 o = 0.0;
    const uint2 kk = g.k.Load(int3(p, 0));
    if (kk.y >> 28 == 1u) {
        const Surface s = unpackSurface(kk, g.s.Load(int3(p, 0)), kFirstSurface);
        if (s.lit && s.samples == 15u) {
            const float3 at = surfacePoint(&f->camera, p, s);
            const uint draw = min(drawIn((uint*)f + f->chunksAt, s.triangle), f->draws);
            const float4 a = readKey(f, g.a, g.colourA, g.planeA, draw, at, s.flat);
            const float4 b = g.a == g.b ? 0.0 : readKey(f, g.b, g.colourB, g.planeB, draw, at, s.flat);
            if (a.a > 0.0 && b.a > 0.0) {
                const float3 off = abs(code(a.rgb) - code(b.rgb));
                if (max(off.r, max(off.g, off.b)) < f->threshold) o = float4(lerp(a.rgb, b.rgb, f->level[g.level].x), 1.0 + float(g.level));
            } else if (a.a > 0.0 || b.a > 0.0) {
                o = float4(a.a > 0.0 ? a.rgb : b.rgb, 1.0 + float(g.level));
            }
        }
    }
    if (g.first != 0u || o.a > 0.0) g.kept.Store(p, o);
}

struct MaskPush {
    uint4* rest;
    uint4* outRest;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float4>> kept;
    DescriptorHandle<RWTexture2D<uint2>> outK;
    DescriptorHandle<RWTexture2D<uint2>> outS;
    DescriptorHandle<RWTexture2D<uint>> outMore;
    uint width, height, room, pad;
};
[[vk::push_constant]] ConstantBuffer<MaskPush> m;
[shader("compute")]
[numthreads(8, 8, 1)]
void csMask(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (any(id.xy >= uint2(m.width, m.height))) return;
    uint2 k = m.k.Load(int3(p, 0));
    if (m.kept.Load(int3(p, 0)).a > 0.0) k.y &= 0xfffffffu;
    const uint count = k.y >> 28;
    if (count > 1u) {
        const uint more = m.more.Load(int3(p, 0));
        if (more + count - 1u > m.room) k.y = k.y & 0xfffffffu | 1u << 28;
        else for (uint i = 0; i + 1u < count; ++i) m.outRest[more + i] = m.rest[more + i];
        m.outMore.Store(p, more);
    }
    m.outK.Store(p, k);
    if (count != 0u) m.outS.Store(p, m.s.Load(int3(p, 0)));
}

struct MergePush {
    uint4* store;     // of the lit picture, four of each for a pixel with an edge
    uint4* outStore;
    DescriptorHandle<Texture2D<float4>> kept;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> light;
    DescriptorHandle<Texture2D<uint>> edge;
    DescriptorHandle<RWTexture2D<float4>> outOW;
    DescriptorHandle<RWTexture2D<float4>> outLight;
    DescriptorHandle<RWTexture2D<uint>> outEdge;
    uint width, height, room, show;
};
[[vk::push_constant]] ConstantBuffer<MergePush> n;
[shader("compute")]
[numthreads(8, 8, 1)]
void csMerge(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (any(id.xy >= uint2(n.width, n.height))) return;
    const float4 kept = n.kept.Load(int3(p, 0));
    if (kept.a > 0.0) {
        n.outOW.Store(p, float4(0, 0, 0, 1));
        n.outLight.Store(p, float4(n.show != 0u ? lerp(kept.rgb, float3(0, .3, 0), .5) : kept.rgb, 1.0));
        n.outEdge.Store(p, 0u);
        return;
    }
    uint edge = n.edge.Load(int3(p, 0));
    if (edge != 0u) {
        if (edge > n.room) edge = 0u;
        else for (uint i = 0; i < 4; ++i) n.outStore[4u * (edge - 1u) + i] = n.store[4u * (edge - 1u) + i];
    }
    const float4 light = n.light.Load(int3(p, 0));
    n.outOW.Store(p, n.ow.Load(int3(p, 0)));
    n.outLight.Store(p, n.show != 0u ? float4(lerp(light.rgb, float3(.6, 0, 0), .5), light.a) : light);
    n.outEdge.Store(p, edge);
}

float2 halves(uint w) { return f16tof32(uint2(w & 0xffffu, w >> 16)); }
struct CarryPush {
    uint4* bytes;     // a pixel: the colour in halves, its alpha 1 where the pixel is one lit surface; then its plane
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> light;
    DescriptorHandle<RWTexture2D<float4>> colour;
    DescriptorHandle<RWTexture2D<uint2>> plane;
    uint width, height;
};
[[vk::push_constant]] ConstantBuffer<CarryPush> c;
[shader("compute")]
[numthreads(8, 8, 1)]
void csTake(uint3 id : SV_DispatchThreadID) {
    const int2 p = int2(id.xy);
    if (any(id.xy >= uint2(c.width, c.height))) return;
    const uint2 k = c.k.Load(int3(p, 0));
    const float4 light = c.light.Load(int3(p, 0));
    const bool one = k.y >> 28 == 1u && (c.s.Load(int3(p, 0)).x >> 22 & 15u) == 15u && c.ow.Load(int3(p, 0)).a > .5;
    c.bytes[id.y * c.width + id.x] = uint4(packHalf2x16(light.rg), packHalf2x16(float2(light.b, one ? 1.0 : 0.0)), k);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csStore(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= uint2(c.width, c.height))) return;
    const uint4 w = c.bytes[id.y * c.width + id.x];
    c.colour.Store(int2(id.xy), float4(halves(w.x), halves(w.y)));
    c.plane.Store(int2(id.xy), w.zw);
}

struct CountPush {
    uint* words;   // by level + 1 the pixels taken there; at 0 the fresh ones, at 9 those of several surfaces, at 10 the tiles with a fresh one, at 11 the tiles with a thing in them
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<float4>> kept;
    uint width, height;
};
[[vk::push_constant]] ConstantBuffer<CountPush> h;
groupshared uint had[12];
[shader("compute")]
[numthreads(8, 8, 1)]
void csCount(uint3 id : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    if (lane < 12u) had[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const int2 p = int2(id.xy);
    if (all(id.xy < uint2(h.width, h.height))) {
        const uint count = h.k.Load(int3(p, 0)).y >> 28;
        const uint level = uint(h.kept.Load(int3(p, 0)).a + .5);
        if (count != 0u) { InterlockedAdd(had[level], 1u); InterlockedAdd(had[11], 1u); }
        if (count > 1u) InterlockedAdd(had[9], 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane >= 12u) return;
    const uint n = lane == 10u ? (had[0] != 0u ? 1u : 0u) : lane == 11u ? (had[11] != 0u ? 1u : 0u) : had[lane];
    if (n != 0u) InterlockedAdd(h.words[lane], n);
}
