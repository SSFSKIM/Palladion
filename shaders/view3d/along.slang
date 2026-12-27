// A polished lobe as one read of light that comes by direction: where it looks on the whole, and how narrow it is. Whatever holds
// light by direction is asked in these words, so that a surface mirrors all of it alike: the places' (lamps_of.slang), a sky's picture.
#pragma once
struct Along {
    float3 way;   // unit
    float sharp;  // a way d counts by exp(sharp (dot(d, way) - 1)); 0: all sides alike
};
// The lobe of a surface of normal n as wide as `width` (GGX's alpha): the way that most of what it mirrors comes from (Lagarde
// 2014), and about the Gaussian that a reflected GGX is.
Along alongLobe(float3 n, float3 toEye, float width) {
    const float nv = dot(n, toEye), s = saturate(1.0 - width), square = max(width * width, 1e-6);
    Along o;
    o.way = normalize(lerp(n, n * (2.0 * nv) - toEye, s * (sqrt(s) + width)));
    o.sharp = 0.5 / (square * max(nv, 0.25));
    return o;
}
// From one way alone.
Along alongRay(float3 way) {
    Along o = { way, 1e6 };
    return o;
}
// What air or a cloud throws towards the eye, whose way on from there is `on`: by g, the mean cosine of its scattering (Henyey and
// Greenstein's), about the Gaussian that has the same; 0 is from all sides alike.
Along alongPhase(float3 on, float g) {
    const float a = min(abs(g), 0.99);
    Along o = { g < 0.0 ? -on : on, a * (3.0 - a * a) / (1.0 - a * a) };
    return o;
}
// As wide as the two together.
float wider(float a, float b) { return a * b / max(a + b, 1e-6); }
