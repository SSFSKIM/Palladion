// A view as a draw's paint: a finished picture of the frame's own graph, at its pixels where one is one of its, else by
// the cubic through the sixteen about the place (Catmull and Rom's), which keeps a thin line of a turned one sharp, held to the
// range of the nearest four, so that nothing swings past an edge. Its values are display-linear; what is painted is encoded, as
// every paint is, and mixed so, as drawings and their edges are.
#pragma once

float viewEncoded(float v) { return v <= 0.0031308f ? 12.92f * v : 1.055f * pow(v, 1.0f / 2.4f) - 0.055f; }

int viewWrapped(int at, int side, uint wrap) {
    if (wrap == SPREAD_PAD) return clamp(at, 0, side - 1);
    const int again = wrap == SPREAD_REFLECT ? 2 * side : side;
    int in_ = at % again;
    in_ += in_ < 0 ? again : 0;
    return in_ < side ? in_ : again - 1 - in_;
}

float4 viewPixel(Texture2D<float4> picture, int2 at, int2 size, uint2 wrap) {
    const float4 c = clamp(picture.Load(int3(viewWrapped(at.x, size.x, wrap.x), viewWrapped(at.y, size.y, wrap.y), 0)), float4(0.0f), float4(1.0f));
    return float4(viewEncoded(c.x), viewEncoded(c.y), viewEncoded(c.z), c.w);
}
float4 viewCubic(float f) {
    return float4(((-.5f * f + 1.0f) * f - .5f) * f, (1.5f * f - 2.5f) * f * f + 1.0f, ((-1.5f * f + 2.0f) * f + .5f) * f, (.5f * f - .5f) * f * f);
}

// `products`: before the first of them, the pictures' handles, the first one last.
uint4 viewAt(uint* table, uint64_t* products, Row row, float2 pixel) {
    uint4* place = (uint4*)(table + row.at());
    const uint4 turn = place[0], more = place[1], rest = place[2];
    const Texture2D<float4> picture = *(DescriptorHandle<Texture2D<float4>>*)(uint64_t(products) - 8ul * uint64_t(rest[VIEW_INDEX - 8] + 1u));
    const float4 t = asfloat(turn);
    const float2 at = (t.xy * pixel.x + t.zw * pixel.y) + asfloat(more.xy);
    const int2 size = int2(more.zw);
    const uint2 wrap = uint2(IMAGE_WRAP_U(rest[VIEW_WRAP - 8]), IMAGE_WRAP_V(rest[VIEW_WRAP - 8]));
    float4 c;
    if (rest[VIEW_EXACT - 8] != 0u) c = viewPixel(picture, int2(at), size, wrap);
    else {
        const float2 whole = floor(at), part = at - whole;
        const float4 across = viewCubic(part.x), down = viewCubic(part.y);
        float4 least = float4(1.0f), most = float4(0.0f);
        c = float4(0.0f);
        [loop] for (int k = 0; k < 16; ++k) {
            const int2 by = int2(k & 3, k >> 2);
            const float4 one = viewPixel(picture, int2(whole) + by - 1, size, wrap);
            c += across[by.x] * down[by.y] * one;
            if (by.x == 1 || by.x == 2) if (by.y == 1 || by.y == 2) least = min(least, one), most = max(most, one);
        }
        c = clamp(c, least, most);
    }
    return fixed4Of(c * asfloat(row.color));
}
