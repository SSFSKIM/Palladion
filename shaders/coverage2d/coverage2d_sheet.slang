// A sharp picture carried by a net. The sheared box integral of sheet_at in paint.cpp, in the same order.
#pragma once

uint4 sheetAt(uint4* places, Row row, RestPlace p) {
    uint4* level = places + row.at();
    const uint n = level[SHEET_LEVELS / 4][SHEET_LEVELS % 4];
    const bool colour = (row.what() & PICTURE_COLOUR) != 0u;
    float4 sum = float4(0.0f);
    float left = 1.0f;
    [loop] for (uint j = 0u; j < n && left > 0.0f; ++j) {
        uint4* record = level + j * (PICTURE_WORDS / 4u);
        const float4 t = asfloat(record[PICTURE_TURN / 4]);
        const float2 dx = t.xy * p.turn.x + t.zw * p.turn.y;
        const float2 dy = t.xy * p.turn.z + t.zw * p.turn.w;
        const float2 sides = dx * dx + dy * dy;
        const bool swap = sides.y > sides.x;
        const float square = max(sides.x, sides.y) + asfloat(0x21800000u), per = inverseRoot(square), len = square * per;
        const float breadth = max(abs(dx.x * dy.y - dx.y * dy.x) * per, len * (1.0f / SHEET_RATIO));
        const float share = j + 1u == n ? left : left * clamp(2.0f * breadth - 2.0f, 0.0f, 1.0f);
        left -= share;
        if (!(share > 0.0f)) continue;
        const uint4 head = record[0];
        const uint size = record[PICTURE_SIZE / 4][PICTURE_SIZE % 4];
        const uint2 extent = uint2(size & 0xffffu, size >> 16);
        const float2 at = (t.xy * p.at.x + t.zw * p.at.y) + asfloat(head.zw);
        if (!(all(at >= float2(-32.0f)) && all(at <= float2(extent) + float2(32.0f)))) continue;
        const float2 middle = swap ? at.yx : at;
        const float slope = (dx.x * dx.y + dy.x * dy.y) * inverse(square);
        if (!isfinite(slope)) continue;
        const float w = clamp(len, 1.0f, 3.0f * SHEET_RATIO), h = clamp(breadth, 1.0f, 3.0f);
        const float low = middle.x - 0.5f * w, high = middle.x + 0.5f * w;
        const float factor = share * inverse(w * h);
        const Cells cells = Cells(head.xy, extent.x, colour);
        [loop] for (int x = int(floor(low)); float(x) < high; ++x) {
            const float l = max(low, float(x)), r = min(high, float(x + 1));
            const float y0 = middle.y + slope * (0.5f * (l + r) - middle.x), lo = y0 - 0.5f * h, hi = y0 + 0.5f * h;
            [loop] for (int y = int(floor(lo)); float(y) < hi; ++y) {
                const uint2 q = uint2(swap ? int2(y, x) : int2(x, y));
                if (any(q >= extent)) continue;
                const float weight = (factor * (r - l)) * (min(hi, float(y + 1)) - max(lo, float(y)));
                if (colour) sum += weight * cells.colourAt(q);
                else sum.w += weight * cells.alphaAt(q);
            }
        }
    }
    sum = clamp(sum * kWhole, float4(0.0f), float4(1.0f));
    if (!colour) sum = float4((row.what() & PICTURE_INVERSE) != 0u ? 1.0f - sum.w : sum.w);
    return fixed4Of(sum * asfloat(row.color));
}
