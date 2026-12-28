// Where a pixel's place on a surface that changes its shape is when the shutter opens and when it closes, for one view in the middle:
// from the triangle that the view has there (way_of.slang), so that nothing is drawn once more. As shape.slang's fsShapeWays has it, which
// draws what is transparent, where no pixel says its triangle.
#pragma once
#include "way_of.slang"
struct Mesh { uint* vertices; uint* indices; };  // shade.slang's
// Of copies ChangingShape's `now`, `from` and `to` are where all their places are at the three steps (Place*), and `indices` where the
// frame's meshes are (Mesh*).
static const uint kCopies = ~0u;  // ChangingShape::first
// `triangle`: its number in the frame, less one; `middle`: the pixel's, in a picture of `size`. In px from there to the two ends, and its
// depths there over the one here.
void bentWay(ChangingShape* draw, uint triangle, uint bits, Chunk* copies, uint chunks, float2 middle, float2 size, out float4 ways, out float2 deep) {
    const ChangingShape shape = *draw;  // but for its `ends`: slangc 2026.23.1 asserts where a copy of them goes to both `placed` and `wayBetween`
    Way way;
    if (shape.first == kCopies) {
        const Chunk chunk = copies[(triangle >> bits) - chunks];
        const Mesh mesh = ((Mesh*)shape.indices)[chunk.mesh];
        CopyWay copy;
        wayOfCopy(draw->ends, (Place*)shape.now, (Place*)shape.from, (Place*)shape.to, chunk.place, shape.ahead < 0.0, copy);
        float3 now[3], first[3], last[3];
        for (uint k = 0u; k < 3u; ++k) {
            const float3 p = cornerIn((float*)mesh.vertices, mesh.indices[chunk.indices + 3u * (triangle & ((1u << bits) - 1u)) + k]);
            now[k] = cornerIn(copy.now, p), first[k] = cornerIn(copy.first, p), last[k] = cornerIn(copy.last, p);
        }
        way = wayBetween(draw->ends, now, first, last, middle, size, true);
    } else way = wayOf(shape, triangle - shape.first, middle, size, true);
    const float2 here = (0.5 + 0.5 * float2(way.now.x, -way.now.y) / way.now.w) * size, w = max(float2(way.from.z, way.to.z), 1e-3);
    ways = clamp(float4(way.from.xy / w.x, way.to.xy / w.y) - here.xyxy, -8192.0, 8192.0);
    deep = clamp(float2(way.from.w, way.to.w) / w / max(way.now.z / way.now.w, 1e-9), 0.0, 1024.0);
}
