// N5: how much of a pixel lies inside a draw's soft edge (paint_layout.h EDGE_*): the same bits as coverage2d's
// edge_read.cpp, in its order, which says how. `coverage2d_paint.slang` includes it, after the images and the edge's colour.
#pragma once

float turnOf(float x, float y) {
    const float ax = abs(x), most = max(ax, y), a = min(ax, y) * inverse(most + asfloat(0x21800000u)), s = a * a;  // 2^-60
    float r = 0.159151319f + s * (-0.0529386049f + s * (0.0308031618f + s * (-0.0185304953f + s * (0.00837978952f + s * -0.00186543346f))));
    r = r * a;
    if (y > ax) r = 0.25f - r;
    return x < 0.0f ? 0.5f - r : r;
}
float shareAt(float x) {
    const float q = x * x;
    return 0.5f - 0.5f * (x * (1.0f + (1.0f - q) * (1.0369949f + q * (-0.6574193f + q * (0.09123444f + q * 0.02826383f)))));
}
float depthOf(float share) {
    const float part = min(share, 1.0f - share);
    if (!(part > 0.0f)) return share > 0.5f ? -1.0f : 1.0f;
    const float root = (2.0f * part) * inverseRoot(2.0f * part), z = root * inverseRoot(root);
    const float x = (1.0f - z) * (1.0f + z * (0.60061914f + z * (-0.88853264f + z * (3.0883722f + z * (-3.9341006f + z * 2.106125f)))));
    return share > 0.5f ? -x : x;
}

// What the draw's colour is multiplied by. `w`: the edge's record.
uint4 softEdgeAt(uint* table, uint4* places, uint* w, uint2 pixel, RestPlace at) {
    uint4* head = (uint4*)w;
    const uint4 h0 = head[0], h1 = head[1], h2 = head[2], h3 = head[3];  // by the places of EDGE_*
    const int2 corner = asint(h0.xy);
    const uint shift = h1.x;
    const int2 c = clamp((int2(pixel) - corner) >> int(shift), int2(0), int2(h0.zw) - 1);
    const float2 q = float2(pixel) + float2(EDGE_AT_X, EDGE_AT_Y);
    const uint2 cell = *(uint2*)(w + EDGE_HEADER + 2u * (uint(c.y) * h0.z + uint(c.x)));
    uint* list = w + h1.y + cell.x;
    uint4* pieces = (uint4*)(w + h1.z);
    const uint count = cell.y >> 8, flags = h2.z;
    int turns = int(cell.y & 255u) - 128;

    float half_ = asfloat(h2.w);
    if (h2.x != 0u && count != 0u) {
        uint4* about = (uint4*)(w + h1.w);
        float sum = 0.0f, all_ = 0.0f;
        [loop] for (uint i = 0u; i < h2.x; ++i) {
            const float3 p = asfloat(about[i].xyz);
            const float2 d = q - p.xy;
            const float k = inverse((d.x * d.x + d.y * d.y) + asfloat(0x35800000u));  // 2^-20
            sum = sum + k * p.z;
            all_ = all_ + k;
        }
        half_ = sum * inverse(all_);
    }
    half_ = max(half_, EDGE_LEAST);
    const float per = inverse(half_), p = per * per, square = half_ * half_;
    const float2 m = float2(corner + (((2 * c + 1) << int(shift)) >> 1)) + float2(EDGE_MIDDLE_X, EDGE_MIDDLE_Y);
    const float2 o = m - q;
    float terms = 0.0f;
    [loop] for (uint i = 0u; i < count; ++i) {
        const float4 s = asfloat(pieces[list[i]]);
        const float2 e = s.zw - s.xy, v = s.xy - q;
        const float side = e.y * v.x - e.x * v.y;
        const bool left = side > 0.0f;
        const bool from_ = o.x * v.y - o.y * v.x > 0.0f, to_ = o.x * (s.w - q.y) - o.y * (s.z - q.x) > 0.0f;
        const bool beyond = e.x * (m.y - s.y) - e.y * (m.x - s.x) > 0.0f;
        if (from_ != to_ && left != beyond) turns += left ? 1 : -1;
        const float length2 = e.x * e.x + e.y * e.y, one = inverseRoot(length2);
        const float2 u = e * one;
        const float h = abs(side) * one, rest = square - h * h;
        if (!(rest > 0.0f)) continue;
        const float wide = rest * inverseRoot(rest), start = v.x * u.x + v.y * u.y;
        const float v0 = clamp(start, -wide, wide), v1 = clamp(start + length2 * one, -wide, wide);
        if (!(v1 > v0)) continue;
        const float r = (h * h) * p, k0 = -3.0f + r * (3.0f - r), k1 = (3.0f - 2.0f * r) * 0.333333343f;
        const float s0 = (v0 * v0) * p, s1 = (v1 * v1) * p;
        const float g0 = v0 * (k0 + s0 * (k1 - 0.2f * s0)), g1 = v1 * (k0 + s1 * (k1 - 0.2f * s1));
        const float term = turnOf(h * h + v0 * v1, h * (v1 - v0)) + ((h * p) * (g1 - g0)) * asfloat(0x3E22F983u);  // 1 / 2 pi
        terms = left ? terms + term : terms - term;
    }
    float share = abs(float(turns) - terms);
    if ((flags & EDGE_EVEN_ODD) != 0u) {
        share = share - 2.0f * floor(0.5f * share);
        share = share > 1.0f ? 2.0f - share : share;
    }
    share = clamp(share, 0.0f, 1.0f);
    const bool colours = (flags & EDGE_STOPS) != 0u;
    if (!colours && h3.x == 0u) return uint4(fixedOf(share));
    if (!(share > 0.0f)) return uint4(0u);  // past the edge's end, whatever its last colour is

    float t = 0.5f * depthOf(share), stretch = 0.5f * per;
    if (h3.x != 0u) {
        const uint4 g = imageAt(places + (h3.x - 1u), float4(1.0f), fineOf(at.at));
        const float light = float(((g.x + g.y) + g.z) >> 4) * asfloat(0x34AAAAABu);  // a third of 2^-20
        const float much = asfloat(h3.y) * (1.0f - EDGE_LEAST * per), over_ = inverse(max(1.0f - much, stretch));
        if (t > -0.5f && t < 0.5f) t = clamp((t + much * (light - 0.5f)) * over_, -0.5f, 0.5f);
        stretch = stretch * over_;
    }
    if (!colours) return uint4(fixedOf(clamp(shareAt(2.0f * t), 0.0f, 1.0f)));
    const float4 h4 = asfloat(head[4]);
    const EdgeEnds ends = { h4.x, h4.y, h4.z };
    const float4 of = edgeColour(List(table + h3.z, h3.w), ends, t, stretch, 0.0f);
    const float alpha = clamp(of.w * kWhole, 0.0f, 1.0f);
    return fixed4Of(float4(clamp(of.xyz * kWhole, float3(0.0f), float3(alpha)), alpha));
}
