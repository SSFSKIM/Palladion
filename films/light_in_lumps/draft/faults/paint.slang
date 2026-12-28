// What all painted scenes share: noise, a smooth enlargement, soft light.
#pragma once
import palladion.shader;

float hash1(float2 c, uint n) { return random(77u, n, int3(int2(c), 0)); }
float vnoise(float2 p, uint n) {
    const float2 i = floor(p), f = p - i, u = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(hash1(i, n), hash1(i + float2(1, 0), n), u.x), lerp(hash1(i + float2(0, 1), n), hash1(i + float2(1, 1), n), u.x), u.y);
}
float fbm(float2 p, uint n) {
    float s = 0.0, a = 0.5;
    for (int k = 0; k < 5; ++k) { s += a * vnoise(p, n + uint(k)); p = float2(1.6 * p.x + 1.2 * p.y, 1.6 * p.y - 1.2 * p.x) + 3.7; a *= 0.5; }
    return s;
}
float lum(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }

// The picture at `px`, texels of a cell whose corner is `at0`, by Catmull and Rom's curve: enlarged without the blur of a plain one.
float4 smooth_(Tex2D t, Sampler s, float2 px, float2 at0, float2 cell, float2 whole) {
    const float2 q = clamp(px, 1.5, cell - 1.5) - 0.5, i = floor(q), f = q - i;
    const float2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f)), w1 = 1.0 + f * f * (-2.5 + 1.5 * f), w2 = f * (0.5 + f * (2.0 - 1.5 * f)), w3 = f * f * (-0.5 + 0.5 * f);
    const float2 w12 = w1 + w2, o12 = w2 / w12;
    const float2 a = at0 + 0.5, c0 = clamp(i - 1.0, 0.0, cell - 1.0) + a, c1 = i + o12 + a, c3 = clamp(i + 2.0, 0.0, cell - 1.0) + a;
    float4 r = 0.0;
    r += t.SampleLevel(s, float2(c0.x, c1.y) / whole, 0.0) * w0.x * w12.y;
    r += t.SampleLevel(s, float2(c1.x, c0.y) / whole, 0.0) * w12.x * w0.y;
    r += t.SampleLevel(s, float2(c1.x, c1.y) / whole, 0.0) * w12.x * w12.y;
    r += t.SampleLevel(s, float2(c3.x, c1.y) / whole, 0.0) * w3.x * w12.y;
    r += t.SampleLevel(s, float2(c1.x, c3.y) / whole, 0.0) * w12.x * w3.y;
    const float n = w12.x * w0.y + w0.x * w12.y + w12.x * w12.y + w3.x * w12.y + w12.x * w3.y;
    return clamp(r / n, 0.0, 1.0);
}
// The same, painted on: an edge of the enlarged picture is drawn together until it is crisp again, and strokes too fine
// for the picture lie along its forms. What a painter who enlarges a sketch would do.
float4 cubic(Tex2D t, Sampler s, float2 px, float2 at0, float2 cell, float2 whole) {
    static const float r = 1.15;
    float l[9];
    for (int k = 0; k < 9; ++k) {
        const float2 q = clamp(px + r * float2(float(k % 3) - 1.0, float(k / 3) - 1.0), 1.0, cell - 1.0) + at0;
        l[k] = dot(t.SampleLevel(s, q / whole, 0.0).rgb, float3(0.35, 0.5, 0.15));
    }
    const float2 g = float2((l[2] + 2.0 * l[5] + l[8]) - (l[0] + 2.0 * l[3] + l[6]), (l[6] + 2.0 * l[7] + l[8]) - (l[0] + 2.0 * l[1] + l[2])) / 8.0;
    const float m = length(g); const float2 n = g / max(m, 1e-5);
    const float xx = l[3] - 2.0 * l[4] + l[5], yy = l[1] - 2.0 * l[4] + l[7], xy = 0.25 * (l[0] + l[8] - l[2] - l[6]);
    const float bend = n.x * n.x * xx + 2.0 * n.x * n.y * xy + n.y * n.y * yy;
    const float step = 0.62 * smoothstep(0.006, 0.05, m) * clamp(-1.6 * bend / max(m, 0.012), -1.0, 1.0);
    float4 c = smooth_(t, s, px + n * step, at0, cell, whole);
    const float mean = (l[1] + l[3] + l[5] + l[7]) * 0.25;
    c.rgb += clamp(0.55 * (l[4] - mean), -0.05, 0.05);
    const float2 along = lerp(float2(0.92, 0.39), float2(-n.y, n.x), smoothstep(0.003, 0.02, m));
    const float2 b = float2(dot(px, along), dot(px, float2(-along.y, along.x)));
    const float brush = vnoise(b * float2(0.16, 1.9), 211u) + 0.6 * vnoise(b * float2(0.30, 3.7), 212u) - 0.8;
    c.rgb *= 1.0 + 0.085 * brush * smoothstep(0.02, 0.2, l[4]);
    return float4(saturate(c.rgb), c.a);
}
// Distance from p to the piece of line a-b, and how far along it.
float2 piece(float2 p, float2 a, float2 b) {
    const float2 d = b - a; const float h = saturate(dot(p - a, d) / max(dot(d, d), 1e-9));
    return float2(length(p - a - d * h), h);
}
