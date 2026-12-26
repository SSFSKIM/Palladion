// Where a pixel's place on a surface that changes its shape is when the shutter opens and when it closes, for one view in the middle:
// from the triangle that the view has there, whose corners are known at a quarter and at three quarters of the shutter too. So nothing
// is drawn once more. As shape.slang's fsShapeWays has it, which draws what is transparent, where no pixel says its triangle.
#pragma once
#include "shape_ends.slang"
struct Bent {  // a draw that changes its shape, in the order of their DrawEnds
    uint64_t now, from, to;  // its corners at the three, six floats each (float*); of copies all copies' places (Place*)
    uint64_t indices;        // three to a triangle (uint*); of copies the frame's meshes (Mesh*)
    uint first;              // the number of its first triangle, less one
    uint copies;
    uint2 none;
};
// `triangle`: its number, less one; `middle`: the pixel's. In px from there to the two ends, and its depths there over the one here.
void bentWay(Ends* ends, Bent* draw, uint triangle, uint bits, Chunk* copies, uint chunks, float2 middle, out float4 ways, out float2 deep) {
    const Bent of = *draw;
    float3 now[3], from[3], to[3];
    if (of.copies != 0u) {
        const Chunk chunk = copies[(triangle >> bits) - chunks];
        const Mesh mesh = ((Mesh*)of.indices)[chunk.mesh];
        for (uint c = 0u; c < 3u; ++c) {
            const float3 p = cornerAt((float*)mesh.vertices, mesh.indices[chunk.indices + 3u * (triangle & ((1u << bits) - 1u)) + c]);
            now[c] = float3(0.0);
            placed(ends, (Place*)of.now, chunk.place, p, now[c]);
            from[c] = to[c] = now[c];  // one that is not there at an end stays where the view has it
            const bool had = placed(ends, (Place*)of.from, chunk.place, p, from[c]), stays = placed(ends, (Place*)of.to, chunk.place, p, to[c]);
            if (!had) from[c] = 2.0 * now[c] - to[c];
            if (!stays) to[c] = 2.0 * now[c] - from[c];
        }
    } else {
        for (uint c = 0u; c < 3u; ++c) {
            const uint corner = ((uint*)of.indices)[3u * (triangle - of.first) + c];
            now[c] = cornerAt((float*)of.now, corner);
            from[c] = cornerAt((float*)of.from, corner);
            to[c] = cornerAt((float*)of.to, corner);
        }
    }
    // How much of each corner is there: in the plane of the raster, from the pixel's middle, times how far away it is. The nearest place
    // of the triangle where that lies beside it.
    float4 seen[3];
    const float2 size = float2(ends->extent & 65535u, ends->extent >> 16u);
    for (uint c = 0u; c < 3u; ++c) {
        const float4 clip = ends->clip[0] * now[c].x + ends->clip[1] * now[c].y + ends->clip[2] * now[c].z + ends->clip[3];
        seen[c] = float4((clip.w + float2(clip.x, -clip.y)) * (0.5 * size) - middle * clip.w, clip.w, clip.z);
    }
    float3 share = float3(seen[1].x * seen[2].y - seen[2].x * seen[1].y, seen[2].x * seen[0].y - seen[0].x * seen[2].y, seen[0].x * seen[1].y - seen[1].x * seen[0].y);
    if (dot(share, float3(seen[0].z, seen[1].z, seen[2].z)) < 0.0) share = -share;
    share = max(share, 0.0);
    const float all = share.x + share.y + share.z;
    share = all > 0.0 ? share / all : float3(1.0 / 3.0);
    float4 here = float4(0.0), before = float4(0.0), after = float4(0.0);
    for (uint c = 0u; c < 3u; ++c) {
        // At the ends it is where the parabola through all three leads.
        float3 a = from[c], b = to[c];
        const bool there = isThere(a) && isThere(b);
        a = there ? now[c] + 3.0 * (from[c] - now[c]) + (to[c] - now[c]) : now[c];
        b = there ? now[c] + 3.0 * (to[c] - now[c]) + (from[c] - now[c]) : now[c];
        here += share[c] * seen[c];
        before += share[c] * ended(a, ends->from);
        after += share[c] * ended(b, ends->to);
    }
    const float2 w = max(float2(before.z, after.z), 1e-3);
    const float depth = here.w / here.z;
    ways = clamp(float4(before.xy / w.x, after.xy / w.y) - (here.xyxy / here.z + middle.xyxy), -8192.0, 8192.0);
    deep = clamp(float2(before.w, after.w) / w / max(depth, 1e-9), 0.0, 1024.0);
}
