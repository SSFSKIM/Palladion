// Where the first view of a shutter had what a second one shows (from_first.slang, many_first.slang).
#pragma once
// After the frame's values; frame.h's.
struct Was {
    float4 place[3];       // rows: from a point to its pixel and its depth in the first view, the pixel times the depth where
    SurfaceCamera camera;  // it is in perspective
    uint moves;            // whether some draw does: then three rows a draw follow, which take a point of its to where it
    uint draws;            // was, and view3d::chunk_draws
    uint pad0, pad1;
    CopiedPlaces copies;   // `then`: the first view's
};
CopiedPlaces* placesOf(Was* w) { return (CopiedPlaces*)(uint64_t(w) + 128u); }  // Metal takes no field's address
float3 pointOf(SurfaceCamera c, float2 px, float depth) {
    return c.origin + sight(c, px) * depth + (c.perspective == 0.0 ? c.across * px.x + c.down * px.y : 0.0);
}

// A surface's point and its plane as they were in the first view, where some draw moves between the two; `chunks`: view3d::chunk_draws.
void carriedBack(Was* was, uint* copies, uint* chunks, Surface s, inout float3 at, inout float3 flat) {
    float4* carry = (float4*)(was + 1);
    const uint draw = surfaceDraw(chunks, s);
    float4 rows[3] = { float4(1, 0, 0, 0), float4(0, 1, 0, 0), float4(0, 0, 1, 0) };
    if (draw < was->draws) rows[0] = carry[3u * draw], rows[1] = carry[3u * draw + 1u], rows[2] = carry[3u * draw + 2u];
    else if (copies != nullptr) {
        float4 back[3];
        if (copyCarried(copies, placesOf(was), copyOf(copies, placesOf(was), s.triangle), 0u, back)) rows = back;
    }
    at = turned(rows, at) + float3(rows[0].w, rows[1].w, rows[2].w);
    // Its plane by two ways along it, which any matrix takes with it.
    const float3 a = normalize(abs(flat.z) < .7 ? cross(flat, float3(0, 0, 1)) : cross(flat, float3(1, 0, 0))), b = cross(flat, a);
    const float3 n = cross(turned(rows, a), turned(rows, b));
    flat = dot(n, n) > 0.0 ? normalize(n) : flat;
}
