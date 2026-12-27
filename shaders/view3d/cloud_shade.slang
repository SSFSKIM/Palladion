// A lit cloud as each of its lamps sees it: how much of the light stays in it (view3d/cloud_shade.h has what for).
//
//   csCloudShade  the largest picture: a line for each texel, from where the cloud's box begins for the lamp to where it ends
//   csSmaller     each smaller one: the mean of four texels of the one before
#include "cloud.slang"

struct Shade {
    float4 start, startX, startY;  // where a texel's line begins, in the cloud's cells, and what a texel to the side adds
    float4 way, wayX, wayY;        // and how it goes to its end
    uint2 at, size;
    uint cloud;
    float side;                    // a texel's, in cells, about the middle of the cloud
    uint levels, pad;
};
struct Push {
    Cloud* clouds;
    Shade* shades;
    uint shade, level;
    float2 one;                    // 1 / the size of the shapes' picture
    DescriptorHandle<Texture2D<float2>> form;
    DescriptorHandle<Texture2D<float4>> mood, noise;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<Texture2D<float4>> moved;  // of a frame in which a cloud grows
    DescriptorHandle<RWTexture2D<float4>> pictures;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csCloudShade(uint3 t : SV_DispatchThreadID) {
    const Shade s = g.shades[g.shade];
    if (any(t.xy >= s.size)) return;
    const Cloud c = g.clouds[s.cloud];
    const CloudShapes shapes = {g.one, g.form, g.mood, g.noise, g.linear, g.moved};
    const float2 at = float2(t.xy) + 0.5;
    const float3 start = s.start.xyz + s.startX.xyz * at.x + s.startY.xyz * at.y, way = s.way.xyz + s.wayX.xyz * at.x + s.wayY.xyz * at.y;
    // How many metres that is: the rows' inverse.
    const float3 x = c.own[0].xyz, y = c.own[1].xyz, z = c.own[2].xyz, yz = cross(y, z);
    const float metres = length(way.x * yz + way.y * cross(z, x) + way.z * cross(x, y)) / abs(dot(x, yz)), cells = length(way);
    const float3 slope = select(abs(way) < 1e-20, 1e-20, way), a = -start / slope, b = (float3(c.cells) - start) / slope, near = min(a, b), beyond = max(a, b);
    const float first = max(max(near.x, max(near.y, near.z)), 0.0), last = min(min(beyond.x, min(beyond.y, beyond.z)), 1.0);
    const float3 lose = cloudTaken(c);
    const float most = 14.0 / max(min(lose.x, min(lose.y, lose.z)), 1e-3);  // of an optical depth: nothing goes on
    const float step = max(s.side, 1.0) / cells, thick = c.thick * metres * step;
    float4 sums = float4(0);
    float sum = 0.0;
    [loop] for (float at = first + 0.5 * step; at < last && sum < most;) {
        const float2 v = shapes.look(c, start + way * at, 0.5 * s.side);
        if (v.x > 0.0) {
            sum += v.x * thick;
            // What lies up to each quarter of the way.
            sums = select(at < float4(0.25, 0.5, 0.75, 1.0), sum, sums);
        }
        at += v.x > 0.0 ? step : max(step, v.y / cells);
    }
    float4 left = float4(0);
    [ForceUnroll] for (uint k = 0u; k < 3u; ++k) left += exp(-sums * lose[k]) / 3.0;
    g.pictures.Store(s.at + t.xy, 1.0 - left);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csSmaller(uint3 t : SV_DispatchThreadID) {
    const Shade s = g.shades[g.shade];
    const uint level = g.level;
    if (any(t.xy >= s.size >> level)) return;
    const uint2 to = s.at + uint2(s.size.x, s.size.y - (s.size.y >> (level - 1u)));
    const uint2 from = s.at + (level == 1u ? 0u : uint2(s.size.x, s.size.y - (s.size.y >> (level - 2u))));
    float4 sum = float4(0);
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) sum += g.pictures.Load(from + 2u * t.xy + uint2(k & 1u, k >> 1u));
    g.pictures.Store(to + t.xy, 0.25 * sum);
}
