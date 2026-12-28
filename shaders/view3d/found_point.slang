// A surface's point as a package's shader is handed it (palladion.shader's MaterialPoint), from the triangle that is seen there:
// for the kernels round the authors' code (found_points.slang), and for find_materials.slang where another pass reads the points
// too. The includer has scene_types.slang's records, triangles.slang and surfaces.slang.
#pragma once
#include "corner_values.slang"
#include "moved_place.slang"
// `chunk`: its triangle's; `position`: its point's, in the view's space; `of`: says what its draw's corners hold, and of a cut face
// (scene::Draw3::inside_of), in `bits`, how many words past it three rows lie, the way into its body's own space, and then
// the light that its body is said to send inside; else 0. `moved`: movedWord's, or 0.
MaterialPoint pointOf(Shaded* v, Chunk chunk, ImageHead* of, Surface s, float3 position, int2 p, uint reads, uint moved, out float3 ownNormal) {
    const Placed place = placeOf(v, chunk);
    const Corners t = cornersOf(v, s.triangle, chunk, place);
    float3 wx, wy, w = sharesAt(t, float2(p) + s.place, float2(v->step[0].size.xy), wx, wy);
    const bool onto = unpackMoved(moved, w);
    if (!onto) w = nearestIn(w, wx, wy);  // the surface's point may lie past its edge
    MaterialPoint at = {};
    at.position = position;
    at.own = t.point(w);
    at.front = t.front != place.mirrored;
    const float side = at.front ? 1.0 : -1.0;
    at.flatNormal = s.flat;
    ownNormal = t.normal(w);
    const float3 n = place.normal(ownNormal) * side;
    const float size = max(length(n), 1e-30);
    at.normal = onto ? s.normal : n / size;
    const float3 nx = place.normal(t.normal(wx)) * side / size, ny = place.normal(t.normal(wy)) * side / size;
    at.normalX = nx - at.normal * dot(at.normal, nx), at.normalY = ny - at.normal * dot(at.normal, ny);
    readMesh(at, of, t, place, w, wx, wy, reads);
    return at;
}
// What the material reads of the mesh, at the corners' shares `w`; `wx` and `wy`: how these change to the next pixels.
void readMesh(inout MaterialPoint at, ImageHead* of, Corners t, Placed place, float3 w, float3 wx, float3 wy, uint reads) {
    if (of->bits != 0u) {  // its triangles are too thin to tell a place by
        let rows = (uint*)of + of->bits;
        [ForceUnroll] for (uint r = 0u; r < 3u; ++r)
            at.own[r] = dot(float4(asfloat(rows[4u * r]), asfloat(rows[4u * r + 1u]), asfloat(rows[4u * r + 2u]), asfloat(rows[4u * r + 3u])), float4(at.position, 1.0));
        at.color = 1.0;
        return;
    }
    const ImageHead head = *of;
    const uint rest = head.place[0];
    if (rest != 0u) {  // its corners have been moved, each by its own way: where they were lies beside them, or in the mesh
        uint* places = head.place[1] != 0u ? t.vertices + rest : head.skin + rest;
        const uint3 k = t.at * (head.place[1] != 0u ? head.place[1] : 3u);
        const float3 a = float3(asfloat(places[k.x]), asfloat(places[k.x + 1u]), asfloat(places[k.x + 2u]));
        const float3 b = float3(asfloat(places[k.y]), asfloat(places[k.y + 1u]), asfloat(places[k.y + 2u]));
        const float3 c = float3(asfloat(places[k.z]), asfloat(places[k.z + 1u]), asfloat(places[k.z + 2u]));
        at.own = a * w.x + b * w.y + c * w.z;
        at.ownX = (b - a) * wx.y + (c - a) * wx.z, at.ownY = (b - a) * wy.y + (c - a) * wy.z;  // (a pixel's changes add up to 0)
    }
    if ((reads & (kReadsUv | kReadsUv2 | kReadsColor | kReadsValue)) == 0u) return;
    [ForceUnroll] for (uint set = 0u; set < 2u; ++set) {
        if ((reads & (set == 0u ? kReadsUv : kReadsUv2)) == 0u) continue;
        const float2 a = cornerUv(head, t.vertices, t.at.x, set), b = cornerUv(head, t.vertices, t.at.y, set) - a, c = cornerUv(head, t.vertices, t.at.z, set) - a;
        const float2 uv = a + b * w.y + c * w.z, ux = b * wx.y + c * wx.z, uy = b * wy.y + c * wy.z;
        if (set == 0u) at.uv = uv, at.uvX = ux, at.uvY = uy;
        else at.uv2 = uv, at.uv2X = ux, at.uv2Y = uy;
    }
    if ((reads & kReadsColor) != 0u) {
        uint* colours = head.skin + head.color;
        const float4 a = cornerColour(colours, t.at.x), b = cornerColour(colours, t.at.y), c = cornerColour(colours, t.at.z);
        at.color = a * w.x + b * w.y + c * w.z;
        at.colorX = (b - a) * wx.y + (c - a) * wx.z, at.colorY = (b - a) * wy.y + (c - a) * wy.z;
    }
    if ((reads & kReadsValue) != 0u) {
        uint* values = t.vertices + head.value;
        const float3 v = asfloat(uint3(values[t.at.x], values[t.at.y], values[t.at.z]));
        at.value = dot(w, v);
        at.valueX = (v.y - v.x) * wx.y + (v.z - v.x) * wx.z, at.valueY = (v.y - v.x) * wy.y + (v.z - v.x) * wy.z;
    }
    if ((reads & kReadsUv) != 0u) {
        float4 a;
        float3 on;
        if (hasTangents(head)) {
            a = cornerTangent(head, t.vertices, t.at.x);
            on = a.xyz * w.x + cornerTangent(head, t.vertices, t.at.y).xyz * w.y + cornerTangent(head, t.vertices, t.at.z).xyz * w.z;
        } else a = triangleTangent(head, t, 0u), on = a.xyz;
        const float3 along = place.way(on);
        if (dot(along, along) > 0.0) at.tangent = float4(normalize(along), a.w * place.side);
    }
}
MaterialPoint pointOf(Shaded* v, Chunk chunk, ImageHead* of, Surface s, float3 position, int2 p, uint reads, uint moved) {
    float3 unused;
    return pointOf(v, chunk, of, s, position, p, reads, moved, unused);
}
