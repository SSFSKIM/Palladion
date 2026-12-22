// One view of engine.shutter (view3d/shutter.h) from its raster: each pixel's light, as the stored view has it, and beside
// it the nearest sample's motion on the screen over the view's part of the shutter and its depth, which tells which of two
// surfaces is nearer. Every triangle of a draw moves as the draw does, so a place's motion follows from its depth and its
// draw, and the raster interpolates nothing for it.
#include "half16.slang"
#include "palladion/msaa.slang"
#include "draw_code.slang"

// Where the draw's surface at p = (x px, y px, depth, 1) is at one end of the interval: (x + dot(dx, p), y + dot(dy, p))
// / (1 + dot(dw, p)) with dx, dy as x' - x: all zero for one that stands still.
struct End { float4 dx, dy, dw; };
struct DrawMotion { End from, to; };
struct MotionPush {
    DrawMotion* draws;
    uint2 size;
    float scale;  // of the way between the two ends, where the later one is short of the interval's
    uint firstRow;
    DescriptorHandle<Texture2DMS<float4>> color;
    DescriptorHandle<Texture2DMS<float>> depth;
    DescriptorHandle<WTexture2D<float4>> ow;
    DescriptorHandle<WTexture2D<float4>> s;
    DescriptorHandle<WTexture2D<float2>> motion;
    DescriptorHandle<WTexture2D<float>> near;
};
[[vk::push_constant]] ConstantBuffer<MotionPush> g;

float2 shift(End e, float4 p) {
    const float w = dot(e.dw, p);
    return (float2(dot(e.dx, p), dot(e.dy, p)) - p.xy * w) / max(1.0 + w, 1e-3);  // behind the camera there: far off
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csMotion(uint3 id : SV_DispatchThreadID) {
    const int2 xy = int2(id.xy) + int2(0, int(g.firstRow));
    if (any(uint2(xy) >= g.size)) return;
    float4 ow = float4(0);
    float3 s = float3(0);
    float near = -1.0, code = 0.0;
    for (int k = 0; k < 4; ++k) {
        const float4 c = loadMS(g.color, xy, k);
        const float z = loadMS(g.depth, xy, k);
        if (c.w > 0.0) {
            s += c.rgb;
            ow.w += 1.0;
        } else ow.rgb += c.rgb;
        if (z > near) {
            near = z;
            code = c.w;
        }
    }
    float2 motion = float2(0);
    if (code != 0.0) {
        const DrawMotion d = g.draws[drawOf(code)];
        const float4 p = float4(float2(xy) + 0.5, near, 1.0);
        motion = clamp((shift(d.to, p) - shift(d.from, p)) * g.scale, -8192.0, 8192.0);
    }
    g.ow.Store(xy, roundHalf4(ow * 0.25));
    g.s.Store(xy, float4(roundHalf3(s * 0.25), 0.0));
    g.motion.Store(xy, motion);
    g.near.Store(xy, code != 0.0 ? near : -1.0);  // farther than any surface
}
