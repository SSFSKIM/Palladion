//! targets spirv
// What engine.lamp_shares.clouds gave a view, beside the same asked in the clouds themselves: a line from each surface to many points
// of the lamp, in steps of half a cell. For its tests (cpp/render/shadows/tests/clouds_gpu_test.cpp).
import palladion.gpu.push;
#include "../view3d/surfaces.slang"
#include "../view3d/cloud.slang"

struct Lamp { float3 at; float half_u; float3 u; float half_v; float3 v; uint kind; };  // kind: 0 a sun (`at`: the way to it), 1 a rectangle, 3 a ball
struct Look {
    SurfaceCamera camera;
    float2 one;
    uint clouds, lamps, exact, pad0, pad1, pad2;
    Lamp lamp[3];
};  // the clouds follow
struct Seen { float4 picture, exact, arrives, arrived; };  // check.slang's
struct Push {
    Look* look;
    Seen* seen;
    uint row, pad;
    DescriptorHandle<Texture2D<uint>> shares;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<float2>> form;
    DescriptorHandle<Texture2D<float4>> mood, noise;
    DescriptorHandle<SamplerState> linear;
};
[[vk::push_constant]] ConstantBuffer<Push> gCheckClouds;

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
        const uint word = gCheckClouds.shares.Load(int3(p, 0));
        o.picture = float4(here, 1.0), o.arrives = float4(float3(word & 1023u, word >> 10u & 1023u, word >> 20u & 1023u) / 1023.0, s.depth), o.arrived = float4(0.0, 0.0, 0.0, s.depth);
        float3 right, down;
        sides(l->camera, sight(l->camera, float2(p) + s.place), s.depth, s.flat, right, down);
        const CloudShapes shapes = {l->one, gCheckClouds.form, gCheckClouds.mood, gCheckClouds.noise, gCheckClouds.linear, gCheckClouds.mood};
        for (uint j = 0u; j < l->lamps; ++j) {
            const Lamp a = l->lamp[j];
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
