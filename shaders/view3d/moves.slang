// How a draw moves on the screen over a view's part of the shutter (view3d::DrawMotion): every triangle of a draw moves as the
// draw does, so a place's motion follows from its depth and its draw; one that changes its shape has it drawn (shape.slang).
#pragma once
#include "palladion/msaa.slang"
// Where the draw's surface at p = (x px, y px, depth, 1) is at one end of the interval: (x + dot(dx, p), y + dot(dy, p))
// / (1 + dot(dw, p)) with dx, dy as x' - x: all zero for one that stands still.
struct End { float4 dx, dy, dw; };
struct DrawMotion { End from, to; };  // a large from.dw.w: the draw changes its shape
bool changes(DrawMotion d) { return d.from.dw.w > 1e29; }
// Of the draw with this code at a pixel, by shape.slang: its nearest sample's.
float2 shapeMotion(DescriptorHandle<Texture2DMS<float4>> shapes, int2 xy, float code) {
    float2 motion = float2(0);
    float near = -1.0;
    for (int k = 0; k < 4; ++k) {
        const float4 s = loadMS(shapes, xy, k);
        if (s.w == abs(code) && s.z > near) { near = s.z; motion = s.xy; }
    }
    return motion;
}
float2 shift(End e, float4 p) {
    const float w = dot(e.dw, p);
    return (float2(dot(e.dx, p), dot(e.dy, p)) - p.xy * w) / max(1.0 + w, 1e-3);  // behind the camera there: far off
}
// In px, from the raster's depth there.
float2 motionOf(DrawMotion d, int2 xy, float depth, float scale) {
    const float4 p = float4(float2(xy) + 0.5, depth, 1.0);
    return clamp((shift(d.to, p) - shift(d.from, p)) * scale, -8192.0, 8192.0);
}
