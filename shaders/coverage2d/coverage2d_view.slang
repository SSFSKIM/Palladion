// A view as a draw's paint: a finished picture of the frame's own graph, at its pixels where one is one of its, else the mean
// of the four about the place. Its values are display-linear; what is painted is encoded, as every paint is.
#pragma once

float viewEncoded(float v) { return v <= 0.0031308f ? 12.92f * v : 1.055f * pow(v, 1.0f / 2.4f) - 0.055f; }

// `products`: before the first of them, the pictures' handles, the first one last. To one of them the way is back by a constant and
// on by a number: back by a number itself, Metal's compiler read other memory in this kernel and every view was black.
static const uint kBeforeViews = 1u << 20;
uint4 viewAt(uint* table, uint64_t* products, Row row, float2 pixel) {
    uint4* place = (uint4*)(table + row.at());
    const uint4 turn = place[0], more = place[1], rest = place[2];
    uint64_t* handles = (uint64_t*)(uint64_t(products) - 8ul * uint64_t(kBeforeViews));
    const Texture2D<float4> picture = *(DescriptorHandle<Texture2D<float4>>*)(handles + (kBeforeViews - 1u - rest[VIEW_INDEX - 8]));
    const float4 t = asfloat(turn);
    const float2 at = (t.xy * pixel.x + t.zw * pixel.y) + asfloat(more.xy);
    const int2 last = int2(more.zw) - 1;
    float4 c;
    if (rest[VIEW_EXACT - 8] != 0u) c = picture.Load(int3(clamp(int2(at), int2(0), last), 0));
    else {
        const float2 whole = floor(at), part = at - whole;
        c = float4(0.0f);
        [ForceUnroll] for (int k = 0; k < 4; ++k) {
            const int2 by = int2(k & 1, k >> 1);
            const float2 w = float2(by.x != 0 ? part.x : 1.0f - part.x, by.y != 0 ? part.y : 1.0f - part.y);
            c += w.x * w.y * picture.Load(int3(clamp(int2(whole) + by, int2(0), last), 0));
        }
    }
    c = clamp(c, float4(0.0f), float4(1.0f));
    return fixed4Of(float4(viewEncoded(c.x), viewEncoded(c.y), viewEncoded(c.z), c.w) * asfloat(row.color));
}
