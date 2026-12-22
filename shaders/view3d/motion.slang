// One view of engine.shutter (view3d/shutter.h) from its raster: each pixel's light, as the stored view has it, and beside
// it the nearest sample's motion on the screen over the view's part of the shutter and its depth, which tells which of two
// surfaces is nearer. Every triangle of a draw moves as the draw does, so a place's motion follows from its depth and its
// draw, and the raster interpolates nothing for it. A group is a tile, whose distinct motions it lists.
#include "half16.slang"
#include "palladion/msaa.slang"
#include "draw_code.slang"
#include "distinct.slang"
#include "palladion/light32.slang"

// Where the draw's surface at p = (x px, y px, depth, 1) is at one end of the interval: (x + dot(dx, p), y + dot(dy, p))
// / (1 + dot(dw, p)) with dx, dy as x' - x: all zero for one that stands still.
struct End { float4 dx, dy, dw; };
struct DrawMotion { End from, to; };
struct MotionPush {
    DrawMotion* draws;
    uint2 size;
    float scale;  // of the way between the two ends, where the later one is short of the interval's
    float tolerance;  // px between motions that count as one
    List* own;        // the tile's list, row after row; csUnder's: the tiles it resolves, a word each
    DescriptorHandle<Texture2DMS<float4>> color;
    DescriptorHandle<Texture2DMS<float>> depth;
    DescriptorHandle<WTexture2D<float4>> ow;
    DescriptorHandle<WTexture2D<float4>> s;
    DescriptorHandle<WTexture2D<uint>> light;  // in place of both with one light (regions/shutter.slang's ONE_LIGHT)
    DescriptorHandle<WTexture2D<float2>> motion;
    DescriptorHandle<WTexture2D<float2>> near;  // the depth and the draw's code, 0 where there is none
};
[[vk::push_constant]] ConstantBuffer<MotionPush> g;

float2 shift(End e, float4 p) {
    const float w = dot(e.dw, p);
    return (float2(dot(e.dx, p), dot(e.dy, p)) - p.xy * w) / max(1.0 + w, 1e-3);  // behind the camera there: far off
}

// What a pixel of the raster holds, and its motion.
float2 resolve<let one : bool>(int2 xy) {
    float4 c[4];
    for (int k = 0; k < 4; ++k) c[k] = loadMS(g.color, xy, k);
    float4 ow = float4(0);
    float3 s = float3(0);
    for (int k = 0; k < 4; ++k) {
        if (c[k].w > 0.0) {
            s += c[k].rgb;
            ow.w += 1.0;
        } else ow.rgb += c[k].rgb;
    }
    float near = loadMS(g.depth, xy, 0), code = c[0].w;
    // Inside a surface one sample's depth stands for the four.
    if (any(float3(c[1].w, c[2].w, c[3].w) != code))
        for (int k = 1; k < 4; ++k) {
            const float z = loadMS(g.depth, xy, k);
            if (z > near) {
                near = z;
                code = c[k].w;
            }
        }
    float2 motion = float2(0);
    if (code != 0.0) {
        const DrawMotion d = g.draws[drawOf(code)];
        const float4 p = float4(float2(xy) + 0.5, near, 1.0);
        motion = clamp((shift(d.to, p) - shift(d.from, p)) * g.scale, -8192.0, 8192.0);
    }
    if (one) g.light.Store(xy, packLight(s * 0.25, ow.w * 0.25));
    else {
        g.ow.Store(xy, roundHalf4(ow * 0.25));
        g.s.Store(xy, float4(roundHalf3(s * 0.25), 0.0));
    }
    g.motion.Store(xy, motion);
    g.near.Store(xy, float2(code != 0.0 ? near : -1.0, abs(code)));  // -1: farther than any surface
    return motion;
}
void tile<let one : bool>(uint2 group, uint2 place, uint i) {
    const uint2 xy = group * 16u + place;
    const bool ours = all(xy < g.size);
    if (i == 0u) sharedGlass = 0u;
    sharedMotion[i] = 0u;
    if (ours) sharedMotion[i] = packed(resolve<one>(int2(xy)));
    GroupMemoryBarrierWithGroupSync();
    distinct(i, ours, kMost, g.tolerance, g.own + group.y * ((g.size.x + 15u) / 16u) + group.x);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotion(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<false>(gid.xy, lid.xy, i); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csMotionOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) { tile<true>(gid.xy, lid.xy, i); }

// The layer under the nearest surfaces, in the tiles that it was drawn in; its motions are listed nowhere.
void under<let one : bool>(uint group, uint2 place) {
    const uint across = (g.size.x + 15u) / 16u, at = ((uint*)g.own)[group];
    const uint2 xy = uint2(at % across, at / across) * 16u + place;
    if (all(xy < g.size)) resolve<one>(int2(xy));
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csUnder(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<false>(gid.x, lid.xy); }
[shader("compute")]
[numthreads(16, 16, 1)]
void csUnderOne(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) { under<true>(gid.x, lid.xy); }
