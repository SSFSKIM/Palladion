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
    float2 g = float2(0.0f);  // the slope along the paint's own axes
    // Past a picture's edge its distance is held. So where a pixel lies across one, it is in two parts along that axis: the one on the
    // pictures, as much of it as `on`, and the one past the edge. The distance changes by `over` in each, about a middle `off` farther.
    float2 over[2] = { float2(0.0f), float2(0.0f) }, off[2] = { float2(0.0f), float2(0.0f) }, on = float2(1.0f);  // by the part; and by the axis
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
        const float4 wide = through(p.turn, turn);
        const float2 most = float2(size - 2u), width = float2(lengthOf(wide.xz), lengthOf(wide.yw)), half_ = 0.5f * width;
        const float2 begins = clamp(at - half_, float2(0.0f), most), until = clamp(at + half_, float2(0.0f), most);
        const bool2 inside = at - half_ >= float2(0.0f) && at + half_ <= most, across = !inside && until > begins;
        const float2 met = select(inside, float2(1.0f), (until - begins) * float2(inverse(width.x), inverse(width.y)));
        const float2 to = select(across, 0.5f * (begins + until) - held, float2(0.0f)), edge = select(across, select(at + at < most, float2(0.0f), most) - held, float2(0.0f));
        over[0] = over[0] + slope * met, over[1] = over[1] + slope * select(across, float2(0.0f), met);
        off[0] = off[0] + asfloat(by[FIELD_DISTANCE % 4]) * (float2(du, dv) * to), off[1] = off[1] + asfloat(by[FIELD_DISTANCE % 4]) * (float2(du, dv) * edge);
        on = min(on, select(across, met, float2(1.0f)));
    }
    // How much of its parts' slope the mix keeps: the edge is that much steeper than the distances have it.
    const float few = asfloat(0x3A800000u);  // 2^-10
    const float2 held_ = asfloat(head[FIELD_LEAST / 4].xy);
    const float kept = clamp((lengthOf(g) + few) * inverse(parts + few), held_[FIELD_LEAST % 4], 1.0f);
    float grain = 0.0f;
    if (more[FIELD_GRAIN % 4] != 0u) {
        grain = asfloat(more[FIELD_STRENGTH % 4]) * (grainOn(places + more[FIELD_GRAIN % 4], place).x - 0.5f);
    }
    const EdgeEnds ends = { whole_[FIELD_PER % 4], whole_[FIELD_START % 4], held_[FIELD_PLAIN % 4] };
    const float4 turn = asfloat(head[FIELD_TURN / 4]);
    float4 c = float4(0.0f);
    [loop] for (uint k = 0u; k < 4u; ++k) {
        const uint i = k & 1u, j = k >> 1u;
        const float much = (i != 0u ? 1.0f - on.x : on.x) * (j != 0u ? 1.0f - on.y : on.y);
        if (!(much > 0.0f)) continue;
        // Its change over the part: through the frame it lies in, and that one's pixels.
        const float2 u = float2(over[i].x, over[j].y), v = float2(turn.x * u.x + turn.y * u.y, turn.z * u.x + turn.w * u.y);
        const float slope = lengthOf(float2(p.turn.x * v.x + p.turn.y * v.y, p.turn.z * v.x + p.turn.w * v.y));
        const float per = inverse(max(max(s, 0.0f) * kept, max(slope * few, asfloat(0x35800000u))));  // 2^-20
        const float4 its = edgeColour(List(table, row, true), ends, clamp(((d + off[i].x) + off[j].y) * per, -1048576.0f, 1048576.0f), slope * per, grain);
        c = c + much * its;
    }
    return shown(c, row.what(), asfloat(row.color));
}
