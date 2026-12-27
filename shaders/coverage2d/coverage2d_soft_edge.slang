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

// A record's cell, of the pixel of the number `pixel`.
struct EdgeCell {
    int2 at;
    uint* list;
    uint count;
    int turns;
    __init(uint* w, int2 pixel) {
        uint4* head = (uint4*)w;
        const uint4 h0 = head[0], h1 = head[1];  // by the places of EDGE_*
        at = clamp((pixel - asint(h0.xy)) >> int(h1.x), int2(0), int2(h0.zw) - 1);
        const uint2 cell = *(uint2*)(w + EDGE_HEADER + 2u * (uint(at.y) * h0.z + uint(at.x)));
        list = w + h1.y + cell.x;
        count = cell.y >> 8;
        turns = int(cell.y & 255u) - 128;
    }
};
// The share of the outline that a kernel of the radius `half_` about `q` has.
float edgeInside(uint* w, EdgeCell cell, float2 q, float half_) {
    uint4* head = (uint4*)w;
    const int2 corner = asint(head[0].xy);
    const uint shift = head[1].x, flags = head[2].z;
    uint4* pieces = (uint4*)(w + head[1].z);
    int turns = cell.turns;
    const float per = inverse(half_), p = per * per, square = half_ * half_;
    const float2 m = float2(corner + (((2 * cell.at + 1) << int(shift)) >> 1)) + float2(EDGE_MIDDLE_X, EDGE_MIDDLE_Y);
    const float2 o = m - q;
    float terms = 0.0f;
    [loop] for (uint i = 0u; i < cell.count; ++i) {
        const float4 s = asfloat(pieces[cell.list[i]]);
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
    return clamp(share, 0.0f, 1.0f);
}

float softDepth(float share, float offset, float over_) {
    const float t = 0.5f * depthOf(share);
    return t > -0.5f && t < 0.5f ? clamp((t + offset) * over_, -0.5f, 0.5f) : t;
}
// `own`: the depths that a pixel sees which is as wide as it is high, `stretch`: that this one does.
float4 softColour(uint* table, uint4* head, float t, float own, float stretch) {
    if (!(t < 0.5f)) return float4(0.0f);
    const uint4 h3 = head[3];
    const float4 h4 = asfloat(head[4]);
    const EdgeEnds ends = { h4.x, h4.y, h4.z };
    // Past the softness a depth no longer says how far the rim lies: there a long pixel sees no more of it than a flat one.
    const float span = max(own, min(stretch, 4.0f - 8.0f * abs(t)));
    const float4 of = edgeColour(List(table + h3.z, h3.w), ends, t, span, 0.0f);
    const float alpha = clamp(of.w * kWhole, 0.0f, 1.0f);
    return float4(clamp(of.xyz * kWhole, float3(0.0f), float3(alpha)), alpha);
}

// What the draw's colour is multiplied by. `w`: the edge's record; `fine`: a plane's PLANE_FINE.
uint4 softEdgeAt(uint* table, uint4* places, uint* w, PixelPlace p, float fine) {
    uint4* head = (uint4*)w;
    const uint4 h1 = head[1], h2 = head[2], h3 = head[3];
    const uint flags = h2.z;
    const float2 q = p.on.at + float2(EDGE_AT_X, EDGE_AT_Y);
    const EdgeCell cell = EdgeCell(w, int2(floor(p.on.at)));

    float half_ = asfloat(h2.w);
    if (h2.x != 0u && (cell.count != 0u || LEANS(p))) {
        uint4* about = (uint4*)(w + h1.w);
        float sum = 0.0f, all_ = 0.0f;
        [loop] for (uint i = 0u; i < h2.x; ++i) {
            const float3 a = asfloat(about[i].xyz);
            const float2 d = q - a.xy;
            const float k = inverse((d.x * d.x + d.y * d.y) + asfloat(0x35800000u));  // 2^-20
            sum = sum + k * a.z;
            all_ = all_ + k;
        }
        half_ = sum * inverse(all_);
    }
    const bool stops = (flags & EDGE_STOPS) != 0u;
    float hard = EDGE_LEAST, least = 1.0f, along = 1.0f, share = 0.0f;  // `least`: the pixel's shorter side
#ifdef LIGHT
    Ellipse e;
    float reads = 1.0f;
    if (p.leans) {
        e = ellipseOf(p.on.turn);
        least = clamp(e.least, 1.0f, fine);
        hard = EDGE_LEAST * least;
    }
#endif
    half_ = max(half_, hard);
    const float per = inverse(half_);
#ifdef LIGHT
    if (p.leans) {
        reads = clamp((e.most * 0.666666687f) * per, 1.0f, EDGE_ALONG);
        if (!stops) reads = ceil(reads);
        along = e.most * inverse(reads);
    }
#endif
    float own = 0.5f * per, offset = 0.0f, over_ = 1.0f;
    if (LEANS(p)) own = own * least;
    float stretch = own;
    if (LEANS(p)) stretch = 0.5f * per * max(along, least);
    if (h3.x != 0u) {
        const float2 g = grainOn(places + (h3.x - 1u), p);
        const float much = (asfloat(h3.y) * g.y) * (1.0f - hard * per);
        over_ = inverse(max(1.0f - much, stretch));
        offset = much * (g.x - 0.5f);
        own = own * over_;
        stretch = stretch * over_;
    }
#ifdef LIGHT
    if (p.leans) {
        const float2 first = float2(asint(head[0].xy)), all_ = float2(head[0].zw << h1.x);
        float4 sum = float4(0.0f);
        [loop] for (uint k = 0u; float(k) < reads; ++k) {
            const float weight = min(1.0f, reads - float(k));
            const float2 u = p.on.at + ((float(k) - 0.5f * (reads - weight)) * along) * e.way, in_ = floor(u) - first;
            if (!(in_.x >= 0.0f && in_.y >= 0.0f && in_.x < all_.x && in_.y < all_.y)) continue;
            const float part = edgeInside(w, EdgeCell(w, int2(floor(u))), u + float2(EDGE_AT_X, EDGE_AT_Y), half_);
            if (!stops || reads == 1.0f) share = share + part;
            else {
                const float4 of = softColour(table, head, softDepth(part, offset, over_), own, stretch);
                if (!(of.w > 0.0f)) continue;
                const float by = weight * of.w;
                const float3 c = min(float3(1.0f), of.xyz * inverse(of.w));
                sum.xyz = sum.xyz + by * float3(lightOf(c.x), lightOf(c.y), lightOf(c.z));
                sum.w = sum.w + by;
            }
        }
        if (stops && reads > 1.0f) {
            if (!(sum.w > 0.0f)) return uint4(0u);
            const float3 c = clamp(sum.xyz * inverse(sum.w), float3(0.0f), float3(1.0f));
            const float alpha = min(1.0f, sum.w * inverse(reads));
            return fixed4Of(float4(float3(codeOf(c.x), codeOf(c.y), codeOf(c.z)) * alpha, alpha));
        }
        if (!stops) share = clamp(share * inverse(reads), 0.0f, 1.0f);
    } else
#endif
    {
        share = edgeInside(w, cell, q, half_);
    }
    if (!stops && h3.x == 0u) return uint4(fixedOf(share));
    const float t = softDepth(share, offset, over_);
    if (!stops) return uint4(fixedOf(clamp(shareAt(2.0f * t), 0.0f, 1.0f)));
    return fixed4Of(softColour(table, head, t, own, stretch));
}
