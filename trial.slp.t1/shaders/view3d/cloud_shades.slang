// How much of a lamp's light a cloud keeps from a place behind it (view3d/cloud_shade.h, engine.clouds.shade).
#pragma once
struct CloudShade {
    float4 across, down;  // rows: the view's world to texels of the largest picture
    float4 along;         // how far through the cloud, from the lamp: 0 where it begins, 1 where it ends
    float4 over;          // what the first two are over
    uint2 at, size;       // of that picture; the smaller ones stand below each other to its right
    float2 wide;          // the soft edge's radius in metres, x + y * how far
    uint levels, lamp;
    float much;           // how much of the cloud shows
    float pad0, pad1, pad2;
};
// So many of them, one after the other, and where the clouds lie that they are of.
struct CloudShadeGroup {
    float3 middle;
    float round;          // a ball around these
    float3 away;          // the way of the sun's light, and by how much their shade gets wider on it; below 0: they are asked always
    float wider;
    // Whether any of them may keep light from a box of places.
    bool shades(float3 at, float3 half) {
        if (wider < 0.0) return true;
        const float3 to = at - middle;
        const float along = dot(to, away), reach = round + length(half);
        return along > -reach && length(to - along * away) <= reach + wider * (along + reach);
    }
};
static const uint kShadeGroup = 16u;
struct CloudShadePictures {
    DescriptorHandle<Texture2D<float4>> all;
    DescriptorHandle<SamplerState> linear;
    float2 one;           // 1 / their size
    float4 look(CloudShade m, float2 p, uint level) {  // nothing is kept beside it
        const float2 size = float2(m.size >> level), at = p / float(1u << level);
        const uint2 corner = m.at + (level == 0u ? 0u : uint2(m.size.x, m.size.y - (m.size.y >> (level - 1u))));
        const float2 in = saturate(at + 0.5) * saturate(size + 0.5 - at);
        return in.x * in.y * all.SampleLevel(linear, (float2(corner) + clamp(at, 0.5, size - 0.5)) * one, 0.0);
    }
};
// Whether a cloud may keep any light from a box of places, by its middle and half its sides.
bool shadesBox(CloudShade m, float3 middle, float3 half) {
    const float3x3 rows = float3x3(m.across.xyz, m.down.xyz, m.along.xyz);
    const float3 at = mul(rows, middle) + float3(m.across.w, m.down.w, m.along.w), off = mul(abs(rows), half);
    if (at.z + off.z <= 0.0) return false;
    const float over = dot(m.over.xyz, middle) + m.over.w, more = dot(abs(m.over.xyz), half);
    if (over - more <= 1e-6 * over) return true;  // reaches the lamp's own plane
    const float soft = max(m.wide.x + m.wide.y * (at.z + off.z), 0.0) * max(length(m.across.xyz), length(m.down.xyz));
    // The ends of a quotient: the greater of the two of each side of it.
    const float2 low = at.xy - off.xy - soft, high = at.xy + off.xy + soft;
    const float2 first = min(low / (over - more), low / (over + more)), last = max(high / (over - more), high / (over + more));
    return all(last + 2.0 > 0.0) && all(first - 2.0 < float2(m.size));
}
// How much of the light a cloud lets by to p: that part of the lamp's disc which is seen from there, and as a pixel sees it whose sides
// on the surface are `right` and `down`.
float cloudLets(CloudShade m, CloudShadePictures pictures, float3 p, float3 right, float3 down) {
    const float4 here = float4(p, 1.0);
    const float over = dot(m.over, here), deep = dot(m.along, here);
    if (over <= 1e-6 || deep <= 0.0) return 1.0;
    const float2 at = float2(dot(m.across, here), dot(m.down, here)) / over;
    const float2 a = (float2(dot(m.across.xyz, right), dot(m.down.xyz, right)) - at * dot(m.over.xyz, right)) / over;
    const float2 b = (float2(dot(m.across.xyz, down), dot(m.down.xyz, down)) - at * dot(m.over.xyz, down)) / over;
    const float2 soft = max(max(m.wide.x + m.wide.y * deep, 0.0) * float2(length(m.across.xyz), length(m.down.xyz)) / over, 0.75);
    const float2 pad = soft + abs(a) + abs(b) + 1.0;
    if (any(at < -pad) || any(at > float2(m.size) + pad)) return 1.0;
    // Eight looks over the disc and over the pixel, each as wide as the way to the next one.
    const float la = length(a), lb = length(b), fine = max(max(0.6 * min(soft.x, soft.y), 0.4 * min(la, lb)), max(la, lb) / 6.0);
    const float level = clamp(log2(max(fine, 1.0)), 0.0, float(m.levels - 1u)), first = floor(level), t = level - first;
    float4 sum = float4(0);
    [ForceUnroll] for (uint k = 0u; k < 8u; ++k) {
        const float r = sqrt((float(k) + 0.5) / 8.0), turn = 2.39996323 * float(k);
        const float2 p = at + soft * r * float2(cos(turn), sin(turn)) + a * (frac(float(k) * 0.618033989 + 0.5) - 0.5) + b * ((float(k) + 0.5) / 8.0 - 0.5);
        float4 v = pictures.look(m, p, uint(first));
        if (t > 0.0) v = lerp(v, pictures.look(m, p, uint(first) + 1u), t);
        sum += v / 8.0;
    }
    const float4 w = max(1.0 - abs(4.0 * min(deep, 1.0) - float4(1.0, 2.0, 3.0, 4.0)), 0.0);
    return 1.0 - m.much * saturate(dot(sum, w));
}
