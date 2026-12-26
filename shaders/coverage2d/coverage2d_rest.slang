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

float2 placeIn(float4 b, float4 c, float l1, float l2) { return clamp((b.zw + l1 * c.xy) + l2 * c.zw, float2(-NET_FAR), float2(NET_FAR)); }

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
    // A border's pixels may lie beside all: theirs is the place in the last triangle that is within NET_BESIDE of them, or in the
    // nearest. By its shares it would be a large one, though of another limb. And where the net has folded over, they may be held by
    // what lies under the border, of quite another place, or by what has folded over, which is the other side of a cloth.
    const bool held = most >= -NET_SLACK;
    const uint folds = next[NET_FOLDED % 4] & NET_FOLDS;
    if (held ? folds != 0u : list.y > 1u) {
        const uint over = held ? k + 1u : 0u;
        const float2 first = placeIn(b, asfloat(triangles[best + 2u]), l1, l2);
        float near_ = held ? asfloat(0x21800000u) : 1.0e38f;
        k = list.y;
        [loop] while (k > over) {
            --k;
            const uint at = (TRIANGLE_WORDS / 4u) * names[k];
            const float4 u = asfloat(triangles[at]), v = asfloat(triangles[at + 1u]), w = asfloat(triangles[at + 2u]);
            const float one = (u.x * p.x + u.y * p.y) + u.z, two = (u.w * p.x + v.x * p.y) + v.y;
            const float det = u.x * v.x - u.y * u.w, by = inverse(abs(det)), per = det < 0.0f ? -by : by;
            const float2 e = float2(v.x * per, -(u.w * per)), f = float2(-(u.y * per), u.x * per);  // its sides from the first corner
            const float2 q = one * e + two * f;
            const float beside = min(min(offStretch(q, e), offStretch(q, f)), offStretch(q - e, f - e));
            const bool folded = folds != 0u && (det < 0.0f) == (folds == NET_FOLDS_BACK);
            const float off = max(beside - NET_BESIDE * NET_BESIDE, 0.0f) + (folded ? 1.0f : 0.0f);
            const float2 d = placeIn(v, w, one, two) - first;
            if (off < near_ && (!held || d.x * d.x + d.y * d.y > NET_ANOTHER * NET_ANOTHER)) {
                near_ = off;
                l1 = one;
                l2 = two;
                best = at;
                a = u;
                b = v;
            }
        }
    }
    const float4 c = asfloat(triangles[best + 2u]);
    RestPlace r;
    r.at = placeIn(b, c, l1, l2);
    r.turn = float4(a.x * c.xy + a.w * c.zw, a.y * c.xy + b.x * c.zw);
    if ((next[NET_FOLDED % 4] & NET_SMOOTH) != 0u) {
        uint4* turns = (uint4*)net + (next[NET_TRIANGLES % 4] / 4u - (best + 3u));
        const float s1 = clamp(l1, 0.0f, 1.0f), s2 = clamp(l2, 0.0f, 1.0f - s1), s0 = (1.0f - s1) - s2;
        r.turn = (s0 * asfloat(turns[0]) + s1 * asfloat(turns[1])) + s2 * asfloat(turns[2]);
    }
    return r;
}
