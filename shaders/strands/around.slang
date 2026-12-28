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
    uint others, volume, pad[2];  // records of the other product's `rest`, in every one; the first of its light's volumes of what comes from all sides
    StrandsWork* work;            // of engine.strands
    float2 perLight;
    DescriptorHandle<Texture2D<float4>> sent;
    DescriptorHandle<SamplerState> smooth;
};
struct AroundHead {
    SurfaceCamera camera;
    uint bodies, room;            // records of `rest`
    uint knotted, pad;            // whether the other product is in form kKnottedForm
    float4 bright;                // of the sky's light from overhead, from the horizon and from the ground, and of a fill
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

[shader("compute")]
[numthreads(8, 8, 1)]
void csAround(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    AroundHead* h = g.head;
    SurfaceCamera* camera = (SurfaceCamera*)h;
    if (at == 0u) groupRest = 0u;
    if (all(id.xy == 0u)) g.most[1] = h->room;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy < uint2(h->camera.width, h->camera.height))) {
        const int2 p = int2(id.xy);
        const Surfaces surfaces = { g.others, g.k, g.s, g.more };
        const uint count = surfaceCount(surfaces, p);
        if (count > 1u) InterlockedMax(groupRest, g.more.Load(int3(p, 0)) + count - 1u);
        if (count == 0u) g.light.Store(p, 0.0), g.a.Store(p, 0.0), g.b.Store(p, 0.0);
        [loop] for (uint k = 0; k < count; ++k) {
            const Surface s = surfaceAt(surfaces, p, k);
            float4 part;
            Opens opens;
            const Knots knots = { g.knots, uint2(h->camera.width, h->camera.height) };
            if (k != 0u) {
                const uint4 r = s.index < g.bodies->others ? g.round[s.index] : uint4(0u);
                part = aroundOf(r.xy), opens = opensOf(r.zw);
            } else if (h->knotted != 0u && !knots.apart(p)) knots.between(p, part, opens);
            else part = g.roundLight.Load(int3(p, 0)), opens.a = g.roundA.Load(int3(p, 0)), opens.b = g.roundB.Load(int3(p, 0));
            if (s.lit) {
                const float3 place = surfacePoint(camera, p, s) + s.flat * (0.5 * surfacePixel(camera, s)), n = facing(s.normal, s.flat);
                // The middle ways of the half sphere's parts: overhead, about the horizon and below; and of all of it.
                const float3 ways[4] = { normalize(n + float3(0.0, 0.0, 1.01)), normalize(float3(n.xy, 0.0) + 0.02 * n), normalize(n - float3(0.0, 0.0, 1.01)), n };
                float4 more = 0.0;
                [loop] for (uint i = 0; i < h->bodies; ++i) {
                    AroundBody* b = g.bodies + i;
                    const float3 row = float3(dot(b->own[0], float4(place, 1.0)), dot(b->own[1], float4(place, 1.0)), dot(b->own[2], float4(place, 1.0)));
                    const float4 open = opennessAt(b->open, b->head->least, b->head->most, (row - b->head->from) / b->head->cell * b->head->per);
                    float3 cell;
                    if (sentAt(b->work, row, cell)) {
                        const float4 all_ = float4(openSky(s.normal.z), 1.0);
                        const float whole = kStrandPi * dot(all_, h->bright);
                        if (whole > 0.0) more += all_ * (sentOn(b->sent, b->smooth, b->perLight, lightAt(cell), b->volume, normalize(turned3(b->own, s.normal))) / whole);
                    }
                    if (open.x >= 0.9999) continue;
                    float4 share;
                    [ForceUnroll] for (uint j = 0; j < 4u; ++j) {
                        const float3 way = float3(dot(b->own[0].xyz, ways[j]), dot(b->own[1].xyz, ways[j]), dot(b->own[2].xyz, ways[j]));
                        share[j] = saturate(open.x + 0.6667 * dot(open.yzw, normalize(way)));  // over a half sphere by the cosine
                    }
                    part *= share, opens.a *= share.w, opens.b *= share.w;
                }
                if (any(more > 0.0)) part = min(part + more, float4(openSky(s.normal.z), 1.0));
            }
            if (k == 0u) g.light.Store(p, part), g.a.Store(p, opens.a), g.b.Store(p, opens.b);
            else if (s.index < h->room) g.rest[s.index] = uint4(packAround(part), packOpens(opens));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.most[0], groupRest);
}
