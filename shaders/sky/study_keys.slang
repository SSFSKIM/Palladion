// Study 16, a trial: where a surface of a frame is in a picture of another frame (a key).
#pragma once
struct KeyPlace {
    SurfaceCamera camera;
    float4 from, ahead, x, y;
};
struct Keep {
    SurfaceCamera camera;     // of the view, its margin in it
    uint width, height, draws, chunksAt;   // in words from here
    uint matricesAt, sharp;                // three rows of four for each draw and then one for the copies, a key after the other
    float threshold, least;
    float4 level[8];          // x: how far between the two it lies
    KeyPlace key[16];
};
// Whether texel `q` of a key shows the surface: at the point `at` with the normal `flat`.
bool same(Keep* f, uint key, uint2 kk, int2 q, float3 at, float3 flat, float side) {
    const float depth = asfloat(kk.x);
    if (dot(fromOctahedral(kk.y & 0xfffffffu, 14), flat) < .9) return false;
    const float2 px = float2(q) + .5;
    const SurfaceCamera c = f->key[key].camera;
    const float3 aside = c.across * px.x + c.down * px.y;
    return abs(dot(c.origin + c.ahead * depth + aside * (c.perspective != 0.0 ? depth : 1.0) - at, flat)) < 1.5 * side;
}
// The surface's point, its normal and its place in the picture of key `key`; false where that can't show it.
bool placed(Keep* f, uint key, uint draw, float3 point, float3 normal, out float3 at, out float3 flat, out float2 px, out float side) {
    float4* m = (float4*)((uint*)f + f->matricesAt) + 3u * (key * (f->draws + 1u) + draw);
    at = 0.0;
    flat = 0.0;
    px = 0.0;
    side = 0.0;
    if (all(m[0] == 0.0)) return false;
    const float4 one = float4(point, 1.0);
    at = float3(dot(m[0], one), dot(m[1], one), dot(m[2], one));
    flat = normalize(float3(dot(m[0].xyz, normal), dot(m[1].xyz, normal), dot(m[2].xyz, normal)));
    const KeyPlace p = f->key[key];
    const float3 way = at - p.from.xyz;
    const float deep = p.camera.perspective != 0.0 ? dot(way, p.ahead.xyz) : 1.0;
    if (!(deep > 0.0)) return false;
    px = float2(dot(way, p.x.xyz), dot(way, p.y.xyz)) / deep;
    side = p.camera.perspective != 0.0 ? p.camera.pixel * deep : p.camera.pixel;
    return all(px >= 0.0) && all(px < float2(p.camera.width, p.camera.height));
}
