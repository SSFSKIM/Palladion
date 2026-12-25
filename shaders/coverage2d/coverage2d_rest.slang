// N5: where a pixel lies on the drawing at rest, through a net of triangles (paint_layout.h): the same bits as coverage2d's
// rest.cpp. `coverage2d_paint.slang` includes it, after `Row`.
#pragma once

struct RestPlace {
    float2 at;    // the pixel's number there, or the pixel's own
    float4 turn;  // what it gains by a pixel along x, then along y
};

// The word of a bent paint's net.
uint netOf(uint* table, uint4* places, Row row, uint kind) {
    if (kind == PAINT_FIELD) return places[row.more() + FIELD_NET / 4][FIELD_NET % 4];
    if (kind == PAINT_FORM) return table[row.at() + FORM_NET];
    return kind == PAINT_PICTURE || kind == PAINT_IMAGE || kind == PAINT_SOFT ? row.more() : table[row.more() + PLACE_NET];
}

// The square of how far a place is from the stretch that goes from 0 to `e`.
float offStretch(float2 q, float2 e) {
    const float s = clamp((q.x * e.x + q.y * e.y) * inverse((e.x * e.x + e.y * e.y) + asfloat(0x21800000u)), 0.0f, 1.0f);
    const float2 d = q - s * e;
    return d.x * d.x + d.y * d.y;
}

RestPlace restAt(uint* net, uint2 pixel) {
    const uint4 head = ((uint4*)net)[0], next = ((uint4*)net)[1];
    const int2 cell = clamp((int2(pixel) - int2(head.xy)) >> int(next[NET_SHIFT % 4]), int2(0), int2(head.zw) - 1);
    const uint2 list = *(uint2*)(net + (NET_HEADER + 2u * (uint(cell.y) * head[NET_COLUMNS] + uint(cell.x))));
    uint* names = net + (next[NET_LIST % 4] + list.x);
    uint4* triangles = (uint4*)(net + next[NET_TRIANGLES % 4]);
    const float2 p = float2(pixel);
    uint k = list.y, best = 0u;
    float most = -1.0e30f, l1 = 0.0f, l2 = 0.0f;
    float4 a = float4(0.0f), b = float4(0.0f);
    [loop] while (k != 0u && most < -NET_SLACK) {
        --k;
        const uint at = (TRIANGLE_WORDS / 4u) * names[k];
        const float4 u = asfloat(triangles[at]), v = asfloat(triangles[at + 1u]);
        const float one = (u.x * p.x + u.y * p.y) + u.z, two = (u.w * p.x + v.x * p.y) + v.y;
        const float least = min(min(one, two), (1.0f - one) - two);
        if (least > most) {
            most = least;
            l1 = one;
            l2 = two;
            best = at;
            a = u;
            b = v;
        }
    }
    // Outside of all, as a border's pixels are, that of the nearest in pixels: by their shares it would be a large one, though of
    // another limb. One that has folded over counts as if it lay a pixel farther off.
    const bool mirrored = next[NET_MIRRORED % 4] != 0u;
    float near_ = 1.0e38f;
    k = list.y > 1u && (most < -NET_SLACK || (a.x * b.x - a.y * a.w < 0.0f) != mirrored) ? list.y : 0u;
    [loop] while (k != 0u) {
        --k;
        const uint at = (TRIANGLE_WORDS / 4u) * names[k];
        const float4 u = asfloat(triangles[at]), v = asfloat(triangles[at + 1u]);
        const float one = (u.x * p.x + u.y * p.y) + u.z, two = (u.w * p.x + v.x * p.y) + v.y;
        const float det = u.x * v.x - u.y * u.w, by = inverse(abs(det)), per = det < 0.0f ? -by : by;
        const float2 e = float2(v.x * per, -(u.w * per)), f = float2(-(u.y * per), u.x * per);  // its sides from the first corner
        const float2 q = one * e + two * f;
        const float beside = min(min(offStretch(q, e), offStretch(q, f)), offStretch(q - e, f - e));
        const float off = (min(min(one, two), (1.0f - one) - two) >= -NET_SLACK ? 0.0f : beside) + ((det < 0.0f) != mirrored ? 1.0f : 0.0f);
        if (off < near_) {
            near_ = off;
            l1 = one;
            l2 = two;
            best = at;
            a = u;
            b = v;
        }
    }
    const float4 c = asfloat(triangles[best + 2u]);
    RestPlace r;
    r.at = clamp((b.zw + l1 * c.xy) + l2 * c.zw, float2(-NET_FAR), float2(NET_FAR));
    r.turn = float4(a.x * c.xy + a.w * c.zw, a.y * c.xy + b.x * c.zw);
    return r;
}
