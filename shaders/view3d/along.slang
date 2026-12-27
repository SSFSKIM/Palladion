// A lobe as one read of light that comes by direction: where it looks on the whole, and how narrow it is.
#pragma once
struct Along {
    float3 way;   // unit
    float sharp;  // the weight of a direction d is exp(sharp * (dot(way, d) - 1)); 0: from all sides alike
};
// What a surface of normal `n` mirrors to the eye, by GGX's `width`: the way that the lobe's middle has once the surface shuts out
// what is under it.
[ForceInline]  // as around_light.slang's openAround
Along alongLobe(float3 n, float3 toEye, float width) {
    const float nv = dot(n, toEye), left = 1.0 - width;
    Along o;
    o.way = normalize(lerp(n, 2.0 * nv * n - toEye, left * (sqrt(left) + width)));
    o.sharp = .5 / max(width * width * max(nv, .25), 1e-8);
    return o;
}
// One of `rays` that share such a lobe between them: narrower by its share.
Along alongRay(float3 way, float width, float rays) {
    const Along o = { way, .5 * rays / max(width * width, 1e-8) };
    return o;
}
