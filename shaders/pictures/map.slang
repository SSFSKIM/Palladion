// engine.map (cpp/render/pictures/include/palladion/render/pictures/map.h): a finished picture as a texture with every
// smaller copy of it. csLay writes the texture itself; csHalve makes one copy from the one before, into bytes, which a copy
// pass puts into the texture. csCover writes the texture of engine.map.cover: a drawing by itself, with what it covers.
import palladion.gpu.push;
#include "../regions/overlay_record.slang"
#include "../tier1/half16.slang"

struct MapPush {
    uint width;    // of what is written
    uint height;
    uint row0;     // the chunk: rows [row0, row0 + rows)
    uint rows;
    uint level;    // of what is read
    uint encoded;  // 1: its texels are the numbers that sRGB encodes the light to; 2: they have a cover
    uint fromWidth;
    uint fromHeight;
    uint2* texels;  // of csHalve: the copy, row after row, four halves each; of csCover: motion.overlay's pixels
    [MayBeNull] uint4* tiles;  // and its tiles, null where it has none
    DescriptorHandle<Texture2D<float4>> from;
    DescriptorHandle<RWTexture2D<float4>> to;
};
[[vk::push_constant]] ConstantBuffer<MapPush> gMap;

float encodedOf(float v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * pow(v, 1.0 / 2.4) - 0.055; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csLay(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gMap.width || t.y >= gMap.rows) return;
    const uint2 at = uint2(t.x, gMap.row0 + t.y);
    // A view ends at white, as it does where a drawing on the screen shows it.
    float3 c = saturate(gMap.from.Load(int3(int2(at), 0)).rgb);
    if ((gMap.encoded & 1u) != 0u) c = float3(encodedOf(c.x), encodedOf(c.y), encodedOf(c.z));
    gMap.to[at] = float4(c, 1.0);
}

float decodedOf(float v) { return v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csCover(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gMap.width || t.y >= gMap.rows) return;
    const uint2 at = uint2(t.x, gMap.row0 + t.y);
    const uint4 raw = overlayRecord((uint4*)gMap.texels, gMap.tiles, at, gMap.width);
    const float4 o = float4(unpackHalf2(raw.x), unpackHalf2(raw.y));  // premultiplied, as sRGB encodes it
    const float a = saturate(o.a);
    const float3 c = saturate(a > 0.0 ? o.rgb / a : o.rgb);
    gMap.to[at] = float4(float3(decodedOf(c.x), decodedOf(c.y), decodedOf(c.z)) * (a > 0.0 ? a : 1.0), a);
}

// Which texels one of a copy covers on one side, and how much of each: at most four, as a side at least halves. In parts of
// 1 / to of a texel, so the shares are exact (pictures.cpp, covers).
struct Cover { uint from, count, low, high, to; };
Cover coverOf(uint k, uint of, uint to) {
    Cover c;
    c.low = k * of, c.high = c.low + of, c.to = to, c.from = c.low / to;
    c.count = (c.high + to - 1u) / to - c.from;
    return c;
}
float shareOf(Cover c, uint j) {
    const uint t = c.from + j;
    return float(min((t + 1u) * c.to, c.high) - max(t * c.to, c.low)) / float(c.high - c.low);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csHalve(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gMap.width || t.y >= gMap.rows) return;
    const uint2 at = uint2(t.x, gMap.row0 + t.y);
    const Cover across = coverOf(at.x, gMap.fromWidth, gMap.width), down = coverOf(at.y, gMap.fromHeight, gMap.height);
    float4 sum = 0.0;
    for (uint j = 0u; j < down.count; ++j)
        for (uint i = 0u; i < across.count; ++i)
            sum += gMap.from.Load(int3(int(across.from + i), int(down.from + j), int(gMap.level))) * (shareOf(across, i) * shareOf(down, j));
    const uint3 h = uint3(f2h(sum.x), f2h(sum.y), f2h(sum.z));
    gMap.texels[uint64_t(at.y) * gMap.width + at.x] = uint2(h.x | h.y << 16, h.z | ((gMap.encoded & 2u) != 0u ? f2h(sum.a) : 0x3c00u) << 16);
}
