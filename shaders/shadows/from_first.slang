// The second view of a blurred frame takes the first one's light (cpp/render/shadows): each surface goes to where it stood
// in the first view and takes what arrives at the up to four pixels about it there that lie on its plane. One that finds
// none is listed, and csOwn asks for it.
//
// It is asked for the whole shutter in the first view, so what is taken needs no change but the place.
import palladion.gpu.push;
#include "trace.slang"
#include "arrives.slang"

// After the frame's values, so many bytes from them as their first point's pad0 says; frame.h's.
struct Was {
    float4 place[3];       // rows: from a point to its pixel and its depth in the first view, the pixel times the depth where
    SurfaceCamera camera;  // it is in perspective
    uint moves;            // whether some draw does: then three rows a draw follow, which take a point of its to where it
    uint draws;            // was, and view3d::chunk_draws
    uint pad0, pad1;
    CopiedPlaces copies;   // `then`: the first view's
};
CopiedPlaces* placesOf(Was* w) { return (CopiedPlaces*)(uint64_t(w) + 128u); }  // Metal takes no field's address
struct FromFirst {
    ShadowFrame* frame;
    uint* own;           // shared_rays.slang's
    uint* rest;
    uint4* others;       // Surfaces::rest
    uint4* wasOthers;
    uint* wasRest;
    uint* turn;          // kTileHead words: of shared_rays.slang's `tiles` what csOwn takes, kTurn
    [MayBeNull] uint* copies;  // the product of engine.copies, where copies move
    uint firstRow;       // of tiles, where the device draws the picture in parts (rays/parts.h)
    uint wasRoom;        // records of `wasRest`
    DescriptorHandle<RWTexture2D<uint>> light;
    DescriptorHandle<Texture2D<uint>> wasLight;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<uint2>> wasK;
    DescriptorHandle<Texture2D<uint>> wasMore;
};
[[vk::push_constant]] ConstantBuffer<FromFirst> gFrom;

groupshared uint groupRest;

float3 pointOf(SurfaceCamera c, float2 px, float depth) {
    return c.origin + sight(c, px) * depth + (c.perspective == 0.0 ? c.across * px.x + c.down * px.y : 0.0);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csFromFirst(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    ShadowFrame* f = gFrom.frame;
    Was* was = (Was*)(uint64_t(f) + uint64_t(asuint(f->point[0][0].pad0)));
    float4* carry = (float4*)(was + 1);
    uint* chunks = (uint*)(carry + 3u * was->draws);
    id.y += 8u * gFrom.firstRow;
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) {
        gFrom.own[1] = gFrom.own[2] = 1u, gFrom.turn[kTurn] = 0u, gFrom.turn[kTurn + 1u] = 0u;
        gFrom.own[kOwnGiven] = f->list, gFrom.own[kOwnGiven + 1u] = f->room;
    }
    const int2 p = int2(id.xy);
    if (all(id.xy < uint2(f->camera.width, f->camera.height))) {
        const Surfaces surfaces = { gFrom.others, gFrom.k, gFrom.s, gFrom.more };
        const uint count = surfaceCount(surfaces, p);
        if (count > 1u) InterlockedMax(groupRest, gFrom.more.Load(int3(p, 0)) + count - 1u);
        if (count == 0u) gFrom.light.Store(p, ~0u);
        for (uint k = 0; k < count; ++k) {
            const Surface s = surfaceAt(surfaces, p, k);
            uint answer = ~0u;
            if (s.lit) {
                const uint mine = lightsOf(f, s.triangle);
                Spot spot = spotOf(f, id.xy, s);
                const Spot spotNow = spot;
                float3 flat = s.flat;
                if (was->moves != 0u) {
                    const uint draw = surfaceDraw(chunks, s);
                    float4 rows[3] = { float4(1, 0, 0, 0), float4(0, 1, 0, 0), float4(0, 0, 1, 0) };
                    if (draw < was->draws) rows[0] = carry[3u * draw], rows[1] = carry[3u * draw + 1u], rows[2] = carry[3u * draw + 2u];
                    else if (gFrom.copies != nullptr) {
                        float4 back[3];
                        CopiedPlaces* places = placesOf(was);
                        if (copyCarried(gFrom.copies, places, copyOf(gFrom.copies, places, s.triangle), places->then[0], back)) rows = back;
                    }
                    spot.at = turned(rows, spot.at) + float3(rows[0].w, rows[1].w, rows[2].w);
                    // Its plane by two ways along it, which any matrix takes with it.
                    const float3 a = normalize(abs(flat.z) < .7 ? cross(flat, float3(0, 0, 1)) : cross(flat, float3(1, 0, 0))), b = cross(flat, a);
                    const float3 n = cross(turned(rows, a), turned(rows, b));
                    flat = dot(n, n) > 0.0 ? normalize(n) : flat;
                }
                const float4 v = float4(spot.at, 1.0);
                const float3 there = float3(dot(was->place[0], v), dot(was->place[1], v), dot(was->place[2], v));
                float3 light = 0.0;
                float3 weight = 0.0;
                if (there.z > 0.0) {
                    const float2 px = (was->camera.perspective != 0.0 ? there.xy / there.z : there.xy) - 0.5;
                    const int2 corner = int2(floor(px));
                    const float2 part = px - float2(corner);
                    // How far off the plane a neighbour may lie: two thirds of the way across a pixel along the surface.
                    const float near = 1.0 / (length(spot.across) * 1.5 + 1e-4);
                    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
                        const int2 q = corner + int2(c & 1u, c >> 1);
                        const float w = ((c & 1u) != 0u ? part.x : 1.0 - part.x) * ((c >> 1) != 0u ? part.y : 1.0 - part.y);
                        if (w < .02 || any(q < 0) || q.x >= int(was->camera.width) || q.y >= int(was->camera.height)) continue;
                        uint2 key = gFrom.wasK.Load(int3(q, 0));
                        const uint many = key.y >> 28;
                        const uint more = many > 1u ? gFrom.wasMore.Load(int3(q, 0)) : 0u;
                        for (uint j = 0; j < many; ++j) {
                            if (j != 0u) key = gFrom.wasOthers[more + j - 1u].xy;
                            // The point of its plane in the middle of its pixel, from this surface's own.
                            const float3 other = pointOf(was->camera, float2(q) + 0.5, asfloat(key.x));
                            const float on = saturate(1.0 - abs(dot(other - spot.at, flat)) * near);
                            if (on <= 0.0 || dot(fromOctahedral(key.y & 0xfffffffu, 14), flat) <= .9) continue;
                            const uint word = j == 0u ? gFrom.wasLight.Load(int3(q, 0)) : more + j - 1u < gFrom.wasRoom ? gFrom.wasRest[more + j - 1u] : ~0u;
                            const float3 much = select(notAsked(word), float3(0.0), float3(w * on));
                            light += float3(word & 1023u, word >> 10 & 1023u, word >> 20 & 1023u) * much;
                            weight += much;
                            break;
                        }
                    }
                }
                // What it finds of none of them it asks itself, of the lamps that it faces.
                uint asks = 0u;
                answer = 0u;
                for (uint j = 0; j < 3u; ++j) {
                    if (weight[j] <= .2 && j < f->lamps && (mine >> j & 1u) != 0u && everFaces(f, j, spotNow)) asks |= 1u << j;
                    answer |= (weight[j] > .2 ? uint(min(light[j] / weight[j], 1023.0) + 0.5) : kNotAskedBits) << (10u * j);
                }
                if (asks != 0u) {
                    uint o;
                    InterlockedAdd(gFrom.own[kOwnCount], 1u, o);
                    if (o < f->list) {
                        if (opensGroup(o)) InterlockedAdd(gFrom.own[0], 1u);
                        gFrom.own[kOwnHead + 2u * o] = id.x | id.y << 16;
                        gFrom.own[kOwnHead + 2u * o + 1u] = k | asks << 2 | 3u << 5;
                    }
                }
            }
            if (k == 0u) gFrom.light.Store(p, answer);
            else if (s.index < f->room) gFrom.rest[s.index] = answer;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(gFrom.own[kOwnRest], groupRest);
}
