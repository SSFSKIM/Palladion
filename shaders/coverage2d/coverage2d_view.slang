// A view as a draw's paint: a finished picture of the frame's own graph, at its pixels where one is one of its, else the mean
// of the four about the place. Its values are display-linear; what is painted is encoded, as every paint is.
#pragma once

float viewEncoded(float v) { return v <= 0.0031308f ? 12.92f * v : 1.055f * pow(v, 1.0f / 2.4f) - 0.055f; }

int viewWrapped(int at, int side, uint wrap) {
    if (wrap == SPREAD_PAD) return clamp(at, 0, side - 1);
    const int again = wrap == SPREAD_REFLECT ? 2 * side : side;
    int in_ = at % again;
    in_ += in_ < 0 ? again : 0;
    return in_ < side ? in_ : again - 1 - in_;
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
    if (rest[VIEW_EXACT - 8] != 0u) c = picture.Load(int3(viewWrapped(int(at.x), size.x, wrap.x), viewWrapped(int(at.y), size.y, wrap.y), 0));
    else {
        const float2 whole = floor(at), part = at - whole;
        c = float4(0.0f);
        [ForceUnroll] for (int k = 0; k < 4; ++k) {
            const int2 by = int2(k & 1, k >> 1);
            const float2 w = float2(by.x != 0 ? part.x : 1.0f - part.x, by.y != 0 ? part.y : 1.0f - part.y);
            const int2 of = int2(whole) + by;
            c += w.x * w.y * picture.Load(int3(viewWrapped(of.x, size.x, wrap.x), viewWrapped(of.y, size.y, wrap.y), 0));
        }
    }
    c = clamp(c, float4(0.0f), float4(1.0f));
    return fixed4Of(float4(viewEncoded(c.x), viewEncoded(c.y), viewEncoded(c.z), c.w) * asfloat(row.color));
}
