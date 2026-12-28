// engine.strands.shares: what of each of three lamps comes to a view's surfaces, as engine.lamp_shares says it (shaders/shadows), times what the strands between
// let through (shade.h.slang); and to one among the strands what they send on of it (sent.h.slang).
import palladion.gpu.push;
#include "../view3d/surfaces.slang"
#include "shade.h.slang"
#include "sent.h.slang"

struct ShareBody {                // of a body that throws shade, as it stands in this view
    float4 own[3];                // from the scene to its rows
    uint lamp[3];                 // of the three: 1 + its place among the frame's
    uint which[3];                // and its part of the picture
    uint body;
    uint light[3];                // and its light's volumes in the cells
    uint pad[2];
};
struct SharesHead {
    SurfaceCamera camera;
    uint bodies, room;            // records of `rest`
    uint pad[2];
    float2 perTexel, perLight;
    StrandLamp lamp[3];
};
struct Push {
    SharesHead* head;             // then the ShareBody
    StrandShade* shades;
    uint4* others;                // Surfaces::rest
    uint* rest;
    [MayBeNull] uint* shares;     // of what else stands in their way
    uint* most;                   // the most of `rest` that any pixel names, and `room`
    uint sharesRoom, pad;         // records of `shares`
    StrandsWork* work;            // of engine.strands
    DescriptorHandle<RWTexture2D<uint>> light;
    DescriptorHandle<Texture2D<uint>> first;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float>> shade;
    DescriptorHandle<SamplerState> smooth;
    DescriptorHandle<Texture2D<float4>> sent;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
groupshared uint groupRest;

[shader("compute")]
[numthreads(8, 8, 1)]
void csShares(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    SharesHead* h = g.head;
    if (at == 0u) groupRest = 0u;
    if (all(id.xy == 0u)) g.most[1] = h->room;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy < uint2(h->camera.width, h->camera.height))) {
        const int2 p = int2(id.xy);
        const Surfaces surfaces = { g.others, g.k, g.s, g.more };
        const uint count = surfaceCount(surfaces, p);
        if (count > 1u) InterlockedMax(groupRest, g.more.Load(int3(p, 0)) + count - 1u);
        if (count == 0u) g.light.Store(p, ~0u);
        ShareBody* bodies = (ShareBody*)(h + 1);
        SurfaceCamera* camera = (SurfaceCamera*)h;
        [loop] for (uint k = 0; k < count; ++k) {
            const Surface s = surfaceAt(surfaces, p, k);
            uint word = g.shares == nullptr ? ~0u : k == 0u ? g.first.Load(int3(p, 0)) : s.index < g.sharesRoom ? g.shares[s.index] : ~0u;
            if (s.lit) {
                float3 share = float3(word & 1023u, word >> 10 & 1023u, word >> 20 & 1023u);
                const float3 place = surfacePoint(camera, p, s) + s.flat * (0.5 * surfacePixel(camera, s));
                float3 more = 0.0;
                [loop] for (uint i = 0; i < h->bodies; ++i) {
                    ShareBody* b = bodies + i;
                    const float3 row = mapped(b->own, place);
                    [ForceUnroll] for (uint j = 0; j < 3u; ++j)
                        if (b->lamp[j] != 0u && share[j] > 0.0) share[j] *= shadeAt(g.shades[b->body * kStrandLamps + b->lamp[j] - 1u], g.shade, g.smooth, h->perTexel, b->which[j], row);
                    float3 cell;
                    if (!sentAt(g.work + b->body, row, cell)) continue;
                    const LightAt in = lightAt(cell);
                    const float3 n = normalize(turned3(b->own, s.normal));
                    [ForceUnroll] for (uint j = 0; j < 3u; ++j) {
                        if (b->lamp[j] == 0u) continue;
                        const LampSeen l = lampSeen(h->lamp[j], place);
                        const float faces = dot(l.way, s.normal);
                        if (faces > 0.02) more[j] += sentOn(g.sent, g.smooth, h->perLight, in, b->light[j], n) / max(skyLuma(l.light) * max(faces, 0.15), 1e-9);
                    }
                }
                const uint3 u = uint3(min(share + 1023.0 * more, 1023.0) + 0.5);
                word = u.x | u.y << 10 | u.z << 20;
            }
            if (k == 0u) g.light.Store(p, word);
            else if (s.index < h->room) g.rest[s.index] = word;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.most[0], groupRest);
}
