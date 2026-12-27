// N5: the paint by the distance from a border that several pictures give together: the same bits as `field_at` of
// coverage2d's paint.cpp, in its order. `coverage2d_paint.slang` includes it, after the other paints.
#pragma once

float lengthOf(float2 v) { return rootOf((v.x * v.x + v.y * v.y) + asfloat(0x21800000u)); }  // 2^-60
int2 fineOf(float2 pixel) { return int2(floor(pixel * 256.0f + 0.5f)); }  // in 256ths, for imageAt

uint4 fieldAt(uint* table, uint4* places, Row row, PixelPlace place) {
    const RestPlace p = place.at;
    uint4* head = places + row.more();
    const float4 whole_ = asfloat(head[FIELD_OFFSET / 4]);
    const uint4 more = head[FIELD_SETS / 4];
    const uint sets = more[FIELD_SETS % 4];
    float d = whole_[FIELD_OFFSET % 4], s = whole_[FIELD_SOFTNESS % 4], parts = 0.0f;
    float2 g = float2(0.0f), h = float2(0.0f);  // the slope along the paint's own axes, and what of it a pixel meets
    [loop] for (uint k = 0u; k < sets; ++k) {
        uint4* w = head + k * (PICTURE_WORDS / 4u);
        const uint4 from = w[0], by = w[FIELD_SLOPE / 4];
        const float4 turn = asfloat(w[PICTURE_TURN / 4]);
        const uint2 size = uint2(by[PICTURE_SIZE % 4] & 0xFFFFu, by[PICTURE_SIZE % 4] >> 16);
        const float2 at = (turn.xy * p.at.x + turn.zw * p.at.y) + asfloat(from.zw);
        const float2 held = clamp(at, float2(0.0f), float2(size - 2u));  // to a cell inside the picture's edge
        const float2 whole = min(floor(held), float2(size - 3u));
        const float a = held.x - whole.x, b = held.y - whole.y, e = 1.0f - a, f = 1.0f - b;
        const float p0 = 0.5f * (e * e), p2 = 0.5f * (a * a), p1 = (1.0f - p0) - p2;
        const float q0 = 0.5f * (f * f), q2 = 0.5f * (b * b);
        const float3 q = float3(q0, (1.0f - q0) - q2, q2), r = float3(-f, f - b, b);
        uint* cells = addressOf(from.xy);
        uint word = uint(whole.y) * size.x + uint(whole.x);
        float distance = 0.0f, soft = 0.0f, du = 0.0f, dv = 0.0f;
        [ForceUnroll] for (uint m = 0u; m < 3u; ++m) {
            const float2 c0 = cellsOf(cells[word]), c1 = cellsOf(cells[word + 1u]), c2 = cellsOf(cells[word + 2u]);
            const float2 along = (p0 * c0 + p1 * c1) + p2 * c2;
            distance = distance + q[m] * along.x;
            dv = dv + r[m] * along.x;
            du = du + q[m] * ((a * c2.x - e * c0.x) + (e - a) * c1.x);
            soft = soft + q[m] * along.y;
            word += size.x;
        }
        const float2 slope = asfloat(by.xy) * float2(du, dv);
        d = d + asfloat(by[FIELD_DISTANCE % 4]) * distance;
        s = s + asfloat(w[FIELD_SOFT / 4][FIELD_SOFT % 4]) * soft;
        g = g + slope;
        parts = parts + lengthOf(slope);
        // Past the picture's edge the distance is held: it changes over the share of the pixel's width that lies on the picture.
        const float4 wide = through(p.turn, turn);
        const float2 middle = 0.5f * float2(size - 2u), per = float2(inverse(lengthOf(wide.xz)), inverse(lengthOf(wide.yw)));
        h = h + slope * clamp(0.5f - (abs(at - middle) - middle) * per, float2(0.0f), min((2.0f * middle) * per, float2(1.0f)));
    }
    // How much of its parts' slope the mix keeps: the edge is that much steeper than the distances have it.
    const float few = asfloat(0x3A800000u);  // 2^-10
    const float2 held_ = asfloat(head[FIELD_LEAST / 4].xy);
    const float kept = clamp((lengthOf(g) + few) * inverse(parts + few), held_[FIELD_LEAST % 4], 1.0f);
    // Its change over the pixel: through the frame it lies in, and that one's pixels.
    const float4 turn = asfloat(head[FIELD_TURN / 4]);
    const float2 v = float2(turn.x * h.x + turn.y * h.y, turn.z * h.x + turn.w * h.y);
    const float slope = lengthOf(float2(p.turn.x * v.x + p.turn.y * v.y, p.turn.z * v.x + p.turn.w * v.y));
    const float per = inverse(max(max(s, 0.0f) * kept, max(slope * few, asfloat(0x35800000u))));  // 2^-20
    float grain = 0.0f;
    if (more[FIELD_GRAIN % 4] != 0u) {
        grain = asfloat(more[FIELD_STRENGTH % 4]) * (grainOn(places + more[FIELD_GRAIN % 4], place).x - 0.5f);
    }
    const EdgeEnds ends = { whole_[FIELD_PER % 4], whole_[FIELD_START % 4], held_[FIELD_PLAIN % 4] };
    const float4 c = edgeColour(List(table, row, true), ends, clamp(d * per, -1048576.0f, 1048576.0f), slope * per, grain);
    return shown(c, row.what(), asfloat(row.color));
}
