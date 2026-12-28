// engine.strands.shares: what of each of three lamps comes to a view's surfaces, as engine.lamp_shares says it (shaders/shadows), times what the strands between
// let through (shade.h.slang); and to one among the strands what they send on of it (sent.h.slang).
//
//   csShares   hands on what the other says, and lists the tiles of 8 px in which strands can have a part: that is a small part of most pictures
//   csAmong    does those
import palladion.gpu.push;
#include "../view3d/surfaces.slang"
#include "shade.h.slang"
#include "sent.h.slang"
#include "open.h.slang"

struct ShareBody {                // of a body that throws shade, as it stands in this view
    float4 own[3];                // from the scene to its rows
    uint lamp[3];                 // of the three: 1 + its place among the frame's
    uint which[3];                // and its part of the picture
    uint body;
    uint light[3];                // and its light's volumes in the cells
    uint2* open;                  // engine.strands.open's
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
    uint* most;                   // the most of `rest` that any pixel names, and `room`; from kListAt on how many tiles are listed, as a dispatch's arguments, and they
    uint sharesRoom, pad;         // records of `shares`
    StrandsWork* work;            // of engine.strands
    DescriptorHandle<RWTexture2D<uint>> light;
    DescriptorHandle<Texture2D<uint>> first;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<float2>> shade;
    DescriptorHandle<SamplerState> smooth;
    DescriptorHandle<Texture2D<float4>> sent;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
groupshared uint groupRest, groupReached;
static const uint kListAt = 4u;

// Whether a body's strands can stand between a place and one of the lamps, or send light there: far fewer places than a picture has.
bool reached(ShareBody* b, float3 place) {
    const float3 row = mapped(b->own, place);
    StrandsWork* w = g.work + b->body;
    const float3 cell = (row - w->from) / w->cell * w->per;
    if (all(cell >= w->least - 1.0) && all(cell <= w->most + 1.0)) return true;
    [ForceUnroll] for (uint j = 0; j < 3u; ++j)
        if (b->lamp[j] != 0u) {
            const StrandShade s = g.shades[b->body * kStrandLamps + b->lamp[j] - 1u];
            const float4 p = float4((row - s.cells.xyz) * s.cells.w, 1.0);
            const float depth = dot(s.z, p), wide = s.deep != 0.0 ? depth : 1.0;
            if (s.on != 0u && depth > s.from && abs(dot(s.x, p)) < 1.02 * wide && abs(dot(s.y, p)) < 1.02 * wide) return true;
        }
    return false;
}
uint amongStrands(int2 p, Surface s, uint word) {
    SharesHead* h = g.head;
    ShareBody* bodies = (ShareBody*)(h + 1);
    SurfaceCamera* camera = (SurfaceCamera*)h;
    if (!s.lit) return word;
    float3 share = float3(word & 1023u, word >> 10 & 1023u, word >> 20 & 1023u);
    const float3 place = surfacePoint(camera, p, s) + s.flat * (0.5 * surfacePixel(camera, s));
    float3 more = 0.0;
    [loop] for (uint i = 0; i < h->bodies; ++i) {
        ShareBody* b = bodies + i;
        const float3 row = mapped(b->own, place);
        [ForceUnroll] for (uint j = 0; j < 3u; ++j)
            if (b->lamp[j] != 0u && share[j] > 0.0) share[j] *= shadeAt(g.shades[b->body * kStrandLamps + b->lamp[j] - 1u], g.shade, g.smooth, h->perTexel, b->which[j], row);
        StrandsWork* w = g.work + b->body;
        const float3 n = normalize(turned3(b->own, s.normal));
        float3 cell;
        const float sent = sentAt(w, row, openTo(opennessAt(b->open, w->least, w->most, (row - w->from) / w->cell * w->per), n), cell);
        if (!(sent > 0.0)) continue;
        const LightAt in = lightAt(cell);
        [ForceUnroll] for (uint j = 0; j < 3u; ++j) {
            if (b->lamp[j] == 0u) continue;
            const LampSeen l = lampSeen(h->lamp[j], place);
            const float faces = dot(l.way, s.normal);
            if (faces > 0.02) more[j] += sent * sentOn(g.sent, g.smooth, h->perLight, in, b->light[j], n) / max(skyLuma(l.light) * max(faces, 0.15), 1e-9);
        }
    }
    const uint3 u = uint3(min(share + 1023.0 * more, 1023.0) + 0.5);
    return u.x | u.y << 10 | u.z << 20;
}

// Where the plane of a surface at such a depth has the middle of a pixel.
float3 middleOf(SurfaceCamera c, int2 p, float depth) {
    const float2 at = float2(p) + 0.5;
    return c.origin + c.ahead * depth + (c.across * at.x + c.down * at.y) * (c.perspective != 0.0 ? depth : 1.0);
}
bool anyReached(float3 place) {
    ShareBody* bodies = (ShareBody*)(g.head + 1);
    [loop] for (uint i = 0; i < g.head->bodies; ++i)
        if (reached(bodies + i, place)) return true;
    return false;
}
uint otherShare(uint index) { return g.shares != nullptr && index < g.sharesRoom ? g.shares[index] : ~0u; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csShares(uint3 group : SV_GroupID, uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    SharesHead* h = g.head;
    const uint mode = h->pad[0];  // TRIAL
    if (mode == 3u) { g.light.Store(int2(id.xy), ~0u); return; }
    if (mode == 2u) { g.light.Store(int2(id.xy), g.first.Load(int3(id.xy, 0))); return; }
    if (mode == 4u) { g.light.Store(int2(id.xy), g.first.Load(int3(id.xy, 0)) + g.k.Load(int3(id.xy, 0)).y); return; }
    if (at == 0u) groupRest = 0u, groupReached = 0u;
    if (all(id.xy == 0u)) g.most[1] = h->room, g.most[kListAt + 1u] = 1u, g.most[kListAt + 2u] = 1u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy < uint2(h->camera.width, h->camera.height))) {
        const int2 p = int2(id.xy);
        const uint2 k = g.k.Load(int3(p, 0));
        const uint count = k.y >> 28;
        g.light.Store(p, count == 0u || g.shares == nullptr ? ~0u : g.first.Load(int3(p, 0)));
        bool near = mode != 1u && count != 0u && anyReached(middleOf(h->camera, p, asfloat(k.x)));
        if (count > 1u) {
            const uint from = g.more.Load(int3(p, 0));
            InterlockedMax(groupRest, from + count - 1u);
            [loop] for (uint j = from; j < from + count - 1u; ++j) {
                near = near || anyReached(middleOf(h->camera, p, asfloat(g.others[j].x)));
                if (j < h->room) g.rest[j] = otherShare(j);
            }
        }
        if (near) InterlockedOr(groupReached, 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (at != 0u) return;
    if (groupRest != 0u) InterlockedMax(g.most[0], groupRest);
    if (groupReached != 0u) {
        uint to;
        InterlockedAdd(g.most[kListAt], 1u, to);
        g.most[kListAt + 4u + to] = group.x | group.y << 16;
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csAmong(uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    SharesHead* h = g.head;
    const uint tile = g.most[kListAt + 4u + group.x];
    const int2 p = int2(uint2(tile & 0xffffu, tile >> 16) * 8u + uint2(at & 7u, at >> 3));
    if (any(uint2(p) >= uint2(h->camera.width, h->camera.height))) return;
    const Surfaces surfaces = { g.others, g.k, g.s, g.more };
    const uint count = surfaceCount(surfaces, p);
    [loop] for (uint j = 0; j < count; ++j) {
        const Surface s = surfaceAt(surfaces, p, j);
        const uint word = amongStrands(p, s, j != 0u ? otherShare(s.index) : g.shares == nullptr ? ~0u : g.first.Load(int3(p, 0)));
        if (j == 0u) g.light.Store(p, word);
        else if (s.index < h->room) g.rest[s.index] = word;
    }
}
