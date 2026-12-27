//! targets spirv
// What engine.lamp_shares.clouds or engine.many_lamps.clouds gave a view, and what it was made from, beside what the clouds themselves
// let by: a line from each surface to many points of the lamp, in steps of half a cell. For its tests (cpp/render/shadows/tests/clouds_gpu_test.cpp).
import palladion.gpu.push;
#include "../view3d/surfaces.slang"
#include "../view3d/cloud.slang"
#include "many_arrives.slang"

struct Lamp { float3 at; float half_u; float3 u; float half_v; float3 v; uint kind; };  // kind: 0 a sun (`at`: the way to it), 1 a rectangle, 3 a ball
struct Look {
    SurfaceCamera camera;
    float2 one;
    uint clouds, lamps, exact;
    uint many, names;  // whether one product holds many lamps, and which of its the three are, eight bits each
    uint pad;
    Lamp lamp[3];
};  // the clouds follow
struct Seen { float4 picture, before, arrives, arrived; };  // check.slang's
struct Push {
    Look* look;
    Seen* seen;
    uint row, had;  // `had`: whether there is a `before`
    DescriptorHandle<Texture2D<uint2>> shares, before;  // a first surface's; without any before, 0
    ManyTile* tables;
    ManyTile* tablesBefore;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<float2>> form;
    DescriptorHandle<Texture2D<float4>> mood, noise;
    DescriptorHandle<SamplerState> linear;
    uint2 aloneRoom;  // lone surfaces that `tables` and `tablesBefore` hold
};
[[vk::push_constant]] ConstantBuffer<Push> gCheckClouds;

float3 told(Look* l, DescriptorHandle<Texture2D<uint2>> shares, ManyTile* tables, uint aloneRoom, int2 p, Surface s, float3 here) {
    if (l->many == 0u) {
        const uint word = shares.Load(int3(p, 0)).x;
        return float3(word & 1023u, word >> 10u & 1023u, word >> 20u & 1023u) / 1023.0;
    }
    ManyShares of;
    of.across = (l->camera.width + 7u) / 8u, of.down = (l->camera.height + 7u) / 8u;
    of.tiles = tables, of.rest = nullptr, of.first = shares, of.room = 0u, of.aloneRoom = aloneRoom;
    of.blocks = uint(sizeof(ManyTile)) * of.across * of.down, of.alone = of.blocks + 4u * 4u * kLampBlockWords * of.across * of.down;
    const ManyKnown known = manyAt(of, l->camera, p, s, here);
    return float3(known.share(l->names & 255u).x, known.share(l->names >> 8u & 255u).x, known.share(l->names >> 16u & 255u).x);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csCheckClouds(uint3 id : SV_DispatchThreadID) {
    Look* l = gCheckClouds.look;
    const uint2 px = uint2(id.x, id.y + gCheckClouds.row);
    if (any(px >= uint2(l->camera.width, l->camera.height))) return;
    const int2 p = int2(px);
    Seen o = {};
    const uint2 k = gCheckClouds.k.Load(int3(p, 0));
    if (k.y >> 28 != 0u) {
        const Surface s = unpackSurface(k, gCheckClouds.s.Load(int3(p, 0)), kFirstSurface);
        const float3 here = surfacePoint(&l->camera, p, s);
        o.picture = float4(here, 1.0), o.before = float4(1.0), o.arrived = float4(0.0, 0.0, 0.0, s.depth);
        o.arrives = float4(told(l, gCheckClouds.shares, gCheckClouds.tables, gCheckClouds.aloneRoom.x, p, s, here), s.depth);
        if (gCheckClouds.had != 0u) o.before.xyz = told(l, gCheckClouds.before, gCheckClouds.tablesBefore, gCheckClouds.aloneRoom.y, p, s, here);
        float3 right, down;
        sides(l->camera, sight(l->camera, float2(p) + s.place), s.depth, s.flat, right, down);
        const CloudShapes shapes = {l->one, gCheckClouds.form, gCheckClouds.mood, gCheckClouds.noise, gCheckClouds.linear, gCheckClouds.mood};
        for (uint j = 0u; j < l->lamps; ++j) {
            Lamp a = l->lamp[j];
            if (a.kind == 3u) {  // as wide from wherever it is seen
                const float3 off = normalize(a.at - here);
                a.u = normalize(cross(off, abs(off.z) < 0.9 ? float3(0.0, 0.0, 1.0) : float3(1.0, 0.0, 0.0))), a.v = cross(a.u, off);
            }
            float got = 0.0;
            for (uint n = 0u; n < l->exact; ++n) {
                const float part = (float(n) + 0.5) / float(l->exact), turn = 2.39996323 * float(n);
                const float2 on = a.kind == 1u ? float2(2.0 * part - 1.0, 2.0 * frac(float(n) * 0.754877666 + 0.5) - 1.0) : sqrt(part) * float2(cos(turn), sin(turn));
                const float3 from = here + right * (frac(float(n) * 0.569840291 + 0.5) - 0.5) + down * (frac(float(n) * 0.362159 + 0.25) - 0.5);
                const float3 to = a.at + a.u * (on.x * a.half_u) + a.v * (on.y * a.half_v), way = a.kind == 0u ? normalize(to) : normalize(to - from);
                const float far = a.kind == 0u ? 1e30 : length(to - from);
                float left = 1.0;
                for (uint m = 0u; m < l->clouds; ++m) {
                    const Cloud c = ((Cloud*)(l + 1))[m];
                    const float3 g = cloudPlace(c, from), w = cloudWay(c, way), d = select(abs(w) < 1e-20, 1e-20, w), x = -g / d, y = (float3(c.cells) - g) / d;
                    const float3 near = min(x, y), beyond = max(x, y);
                    const float first = max(max(near.x, max(near.y, near.z)), 0.0), last = min(min(beyond.x, min(beyond.y, beyond.z)), far), step = 0.5 / length(w);
                    float depth = 0.0;
                    [loop] for (float at = first + 0.5 * step; at < last;) {
                        const float2 v = shapes.look(c, g + w * at, 0.25);
                        depth += v.x * c.thick * step;
                        at += v.x > 0.0 ? step : max(step, v.y / length(w));
                    }
                    left *= dot(exp(-depth * cloudTaken(c)), float3(1.0 / 3.0));
                }
                got += left / float(l->exact);
            }
            o.arrived[j] = got;
        }
    }
    gCheckClouds.seen[px.y * l->camera.width + px.x] = o;
}
