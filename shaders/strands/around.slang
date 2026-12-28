// engine.strands.around: what of the light from all round comes to a view's surfaces, as engine.sky_light says it (shaders/sky/parts.slang), times what the strands
// about them let through; and what they send on of it to one among them (sent.h.slang).
import palladion.gpu.push;
#include "../view3d/surfaces.slang"
#include "../sky/parts.slang"
#include "open.h.slang"
#include "sent.h.slang"

struct AroundBody {
    float4 own[3];                // from the scene to its rows
    BodyHead* head;
    uint2* open;
    uint others, volume;          // records of the other product's `rest`, in every one; the first of its light's volumes of what comes from all sides
    [MayBeNull] uint4* knots;     // in every one: this product's, in form kKnottedForm
    StrandsWork* work;            // of engine.strands
    float2 perLight;
    float4 level;                 // how bright what comes there from all sides whatever stands about it: a fill and what surfaces send on, and before it how much more by x, y and z
    DescriptorHandle<Texture2D<float4>> sent;
    DescriptorHandle<SamplerState> smooth;
};
struct AroundHead {
    SurfaceCamera camera;
    uint bodies, room;            // records of `rest`
    uint pad[2];
    float4 bright;                // of the sky's light from overhead, from the horizon and from the ground
};
struct Push {
    AroundHead* head;
    AroundBody* bodies;
    uint4* others;                // Surfaces::rest
    uint4* rest;
    uint4* round;                 // the other product's
    [MayBeNull] uint4* knots;
    uint* most;                   // the most of `rest` that any pixel names, and `room`
    DescriptorHandle<RWTexture2D<float4>> light;
    DescriptorHandle<RWTexture2D<float4>> a;
    DescriptorHandle<RWTexture2D<float4>> b;
    DescriptorHandle<Texture2D<float4>> roundLight;
    DescriptorHandle<Texture2D<float4>> roundA;
    DescriptorHandle<Texture2D<float4>> roundB;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
groupshared uint groupRest;

// What comes to a surface through the strands about it, and from them.
void amongStrands(int2 p, Surface s, inout float4 part, inout Opens opens) {
    AroundHead* h = g.head;
    SurfaceCamera* camera = (SurfaceCamera*)h;
    if (!s.lit) return;
    const float3 place = surfacePoint(camera, p, s) + s.flat * (0.5 * surfacePixel(camera, s)), n = facing(s.normal, s.flat);
    // The middle ways of the half sphere's parts: overhead, about the horizon and below; and of all of it.
    const float3 ways[4] = { normalize(n + float3(0.0, 0.0, 1.01)), normalize(float3(n.xy, 0.0) + 0.02 * n), normalize(n - float3(0.0, 0.0, 1.01)), n };
    float4 more = 0.0;
    [loop] for (uint i = 0; i < h->bodies; ++i) {
        AroundBody* b = g.bodies + i;
        const float3 row = float3(dot(b->own[0], float4(place, 1.0)), dot(b->own[1], float4(place, 1.0)), dot(b->own[2], float4(place, 1.0)));
        const float4 open = opennessAt(b->open, b->head->least, b->head->most, (row - b->head->from) / b->head->cell * b->head->per);
        if (open.x >= 0.9999) continue;
        const float3 up = normalize(turned3(b->own, s.normal));
        float3 cell;
        const float sent = sentAt(b->work, row, openTo(open, up), cell);
        if (sent > 0.0) {
            const float4 all_ = float4(openSky(s.normal.z), 1.0);
            const float whole = kStrandPi * (dot(all_.xyz, h->bright.xyz) + max(b->level.w + dot(b->level.xyz, s.normal), 0.0));
            if (whole > 0.0) more += all_ * (sent * sentOn(b->sent, b->smooth, b->perLight, lightAt(cell), b->volume, up) / whole);
        }
        float4 share;
        [ForceUnroll] for (uint j = 0; j < 4u; ++j) {
            const float3 way = float3(dot(b->own[0].xyz, ways[j]), dot(b->own[1].xyz, ways[j]), dot(b->own[2].xyz, ways[j]));
            share[j] = openTo(open, normalize(way));
        }
        part *= share, opens.a *= share.w, opens.b *= share.w;
    }
    if (any(more > 0.0)) part = min(part + more, float4(openSky(s.normal.z), 1.0));
}
Surfaces surfacesOf() {
    const Surfaces o = { g.others, g.k, g.s, g.more };
    return o;
}
// A pixel's first surface, whose light lies in the textures; and those behind it.
void first(int2 p, Surface s) {
    float4 part = g.roundLight.Load(int3(p, 0));
    Opens opens = { g.roundA.Load(int3(p, 0)), g.roundB.Load(int3(p, 0)) };
    amongStrands(p, s, part, opens);
    g.light.Store(p, part), g.a.Store(p, opens.a), g.b.Store(p, opens.b);
}
void others(int2 p, uint count) {
    InterlockedMax(groupRest, g.more.Load(int3(p, 0)) + count - 1u);
    [loop] for (uint k = 1; k < count; ++k) {
        const Surface s = surfaceAt(surfacesOf(), p, k);
        const uint4 r = s.index < g.bodies->others ? g.round[s.index] : uint4(0u);
        float4 part = aroundOf(r.xy);
        Opens opens = opensOf(r.zw);
        amongStrands(p, s, part, opens);
        if (s.index < g.head->room) g.rest[s.index] = uint4(packAround(part), packOpens(opens));
    }
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csAround(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    AroundHead* h = g.head;
    if (at == 0u) groupRest = 0u;
    if (all(id.xy == 0u)) g.most[1] = h->room;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy < uint2(h->camera.width, h->camera.height))) {
        const int2 p = int2(id.xy);
        const uint count = surfaceCount(surfacesOf(), p);
        if (count == 0u) g.light.Store(p, 0.0), g.a.Store(p, 0.0), g.b.Store(p, 0.0);
        else first(p, surfaceAt(surfacesOf(), p, 0u));
        if (count > 1u) others(p, count);
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.most[0], groupRest);
}

// Of a product in form kKnottedForm: csApart does the pixels whose light lies apart, and says as that one which they are; csKnots the knots, each by the surface
// of its own pixel.
Knots knotsAt(uint4* at) {
    const Knots o = { at, uint2(g.head->camera.width, g.head->camera.height) };
    return o;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csApart(uint3 group : SV_GroupID, uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    AroundHead* h = g.head;
    if (at == 0u) groupRest = 0u;
    if (all(id.xy == 0u)) g.most[1] = h->room;
    GroupMemoryBarrierWithGroupSync();
    const Knots knots = knotsAt(g.knots);
    if (at < 2u && all(group.xy < knots.tiles())) {
        const uint word = 2u * (group.y * knots.tiles().x + group.x) + at;
        ((uint*)g.bodies->knots)[word] = ((uint*)g.knots)[word];
    }
    if (all(id.xy < knots.size)) {
        const int2 p = int2(id.xy);
        const uint count = surfaceCount(surfacesOf(), p);
        if (count != 0u && knots.apart(p)) first(p, surfaceAt(surfacesOf(), p, 0u));
        if (count > 1u) others(p, count);
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.most[0], groupRest);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csKnots(uint3 id : SV_DispatchThreadID) {
    const Knots knots = knotsAt(g.knots);
    const uint2 many = knots.count();
    if (any(id.xy >= many)) return;
    const uint at = knots.first() + id.y * many.x + id.x;
    const int2 p = int2(id.xy * kKnotsApart);
    uint4 its = g.knots[at];
    if (surfaceCount(surfacesOf(), p) != 0u) {
        float4 part = aroundOf(its.xy);
        Opens opens = opensOf(its.zw);
        amongStrands(p, surfaceAt(surfacesOf(), p, 0u), part, opens);
        its = uint4(packAround(part), packOpens(opens));
    }
    g.bodies->knots[at] = its;
}
