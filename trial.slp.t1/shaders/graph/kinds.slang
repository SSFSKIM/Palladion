// N3's engine-style test kinds (cpp/graph/check/kinds.cpp): sources, the entity rule's keep blur and remap warp, the
// identity group's GPU member, the data field's consumer, the byte product that the split sweep cuts into parts, and the
// output encode into Readback bytes. Each kernel's integers have a CPU twin in kinds.cpp.
import palladion.graph.forms; import palladion.gpu.push;
import testops;

// g.source: a picture of hashed values in [0, 1), exact in RGBA32Float. Written in tiles (the dispatch split).
struct SourcePush {
    uint2 origin;
    uint2 extent;
    uint seed;
    uint pad;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<SourcePush> gSource;

public float4 sourceTexel(uint2 xy, uint seed) {
    return float4(gUnit(gMix(xy.x, xy.y, seed, 0u)), gUnit(gMix(xy.x, xy.y, seed, 1u)), gUnit(gMix(xy.x, xy.y, seed, 2u)),
                  gUnit(gMix(xy.x, xy.y, seed, 3u)));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csSource(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gSource.extent)) return;
    const uint2 xy = gSource.origin + t.xy;
    gSource.output[xy] = sourceTexel(xy, gSource.seed);
}

// g.shapes: cells of `cell` pixels, each a flat colour and an entity id (0 for an empty cell), its ids by address.
struct ShapesPush {
    [MayBeNull] uint* ids;  // hasIds
    uint2 extent;
    uint seed;
    uint cell;
    uint hasIds;
    uint pad;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<ShapesPush> gShapes;

[shader("compute")]
[numthreads(8, 8, 1)]
void csShapes(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gShapes.extent)) return;
    const uint2 c = t.xy / gShapes.cell;
    gShapes.output[t.xy] = sourceTexel(c, gShapes.seed);
    if (gShapes.hasIds != 0u) {
        const uint h = gMix(c.x, c.y, gShapes.seed, 7u);
        gShapes.ids[t.y * gShapes.extent.x + t.x] = (h & 7u) == 0u ? 0u : (h >> 8) % 1000u + 1u;
    }
}

// g.blur (keep): a box blur of `radius`, clamped at the edges; ids pass through, read where the geometry is.
struct BlurPush {
    [MayBeNull] uint* idsIn;  // hasIds
    [MayBeNull] uint* idsOut;  // hasIds
    uint2 extent;
    int radius;
    uint hasIds;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<BlurPush> gBlur;

[shader("compute")]
[numthreads(8, 8, 1)]
void csBlur(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gBlur.extent)) return;
    const int2 last = int2(gBlur.extent) - 1;
    float4 sum = float4(0.0);
    for (int dy = -gBlur.radius; dy <= gBlur.radius; ++dy)
        for (int dx = -gBlur.radius; dx <= gBlur.radius; ++dx)
            sum += gBlur.input.Load(int3(clamp(int2(t.xy) + int2(dx, dy), int2(0), last), 0));
    const float n = float((2 * gBlur.radius + 1) * (2 * gBlur.radius + 1));
    gBlur.output[t.xy] = sum / n;
    if (gBlur.hasIds != 0u) {
        const uint i = t.y * gBlur.extent.x + t.x;
        gBlur.idsOut[i] = gBlur.idsIn[i];
    }
}

// g.warp (remap): the inverse map q = p + (k.x * ((y >> 3) & 3) + k.z, k.y * ((x >> 3) & 3) + k.w) at the pixel centre
// p, exact in floats for dyadic k; main and ids are fetched at the nearest texel to q (0 outside the frame).
struct WarpPush {
    [MayBeNull] uint* idsIn;  // hasIds
    [MayBeNull] uint* idsOut;  // hasIds
    float4 k;
    uint2 extent;
    uint hasIds;
    uint pad;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<WarpPush> gWarp;

[shader("compute")]
[numthreads(8, 8, 1)]
void csWarp(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gWarp.extent)) return;
    const float2 p = float2(t.xy) + 0.5;
    const float2 q = p + float2(gWarp.k.x * float((t.y >> 3) & 3u) + gWarp.k.z, gWarp.k.y * float((t.x >> 3) & 3u) + gWarp.k.w);
    const int2 n = int2(floor(q));
    const bool inside = all(n >= int2(0)) && all(n < int2(gWarp.extent));
    gWarp.output[t.xy] = inside ? gWarp.input.Load(int3(n, 0)) : float4(0.0);
    if (gWarp.hasIds != 0u)
        gWarp.idsOut[t.y * gWarp.extent.x + t.x] = inside ? gWarp.idsIn[uint(n.y) * gWarp.extent.x + uint(n.x)] : 0u;
}

// g.tag: the picture with its last component replaced by a Data field's integer (exact below 2^24), when present.
struct TagPush {
    uint2 extent;
    uint hasField;
    uint pad;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<Texture2D<uint>> field;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<TagPush> gTag;

[shader("compute")]
[numthreads(8, 8, 1)]
void csTag(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gTag.extent)) return;
    const float4 c = gTag.input.Load(int3(int2(t.xy), 0));
    const float w = gTag.hasField != 0u ? float(gTag.field.Load(int3(int2(t.xy), 0))) : c.w;
    gTag.output[t.xy] = float4(c.xyz, w);
}

// g.tagf: the picture replaced by a float Data field, when present (the data texel into a binary16 product's reader:
// its texels, loaded exactly, are the picture's).
struct TagFPush {
    uint2 extent;
    uint hasField;
    uint pad;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<Texture2D<float4>> field;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<TagFPush> gTagF;

[shader("compute")]
[numthreads(8, 8, 1)]
void csTagF(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gTagF.extent)) return;
    const int3 at = int3(int2(t.xy), 0);
    gTagF.output[t.xy] = gTagF.hasField != 0u ? gTagF.field.Load(at) : gTagF.input.Load(at);
}

// g.field's GPU member (identity group g.field; its CPU member computes fieldValue on the CPU).
struct FieldPush {
    uint2 extent;
    uint seed;
    uint pad;
    DescriptorHandle<RWTexture2D<uint>> output;
};
[[vk::push_constant]] ConstantBuffer<FieldPush> gField;

[shader("compute")]
[numthreads(8, 8, 1)]
void csField(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= gField.extent)) return;
    gField.output[t.xy] = gMix(t.x, t.y, 0xF1E1Du, gField.seed) & 0xFFFFFFu;
}

// Records of a picture as bytes (16 per texel, row-major): `count` records from record `first`, each thread one.
struct RecordsPush {
    uint* bytes;
    uint width;
    uint first;
    uint count;
    uint pad;
    DescriptorHandle<Texture2D<float4>> input;
    DescriptorHandle<RWTexture2D<float4>> output;
};
[[vk::push_constant]] ConstantBuffer<RecordsPush> gRecords;

uint2 recordTexel(uint r) { return uint2(r % gRecords.width, r / gRecords.width); }

// g.encode (into Readback memory) and g.tobytes: a picture's records into bytes.
// 128 a group, the most Vulkan guarantees, here and in the encodes: a 4K picture is then 64,800 groups, inside the
// 65,535 it guarantees a dispatch.
[shader("compute")]
[numthreads(128, 1, 1)]
void csToBytes(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gRecords.count) return;
    const uint4 v = asuint(gRecords.input.Load(int3(int2(recordTexel(gRecords.first + t.x)), 0)));
    const uint o = t.x * 4u;
    gRecords.bytes[o] = v.x;
    gRecords.bytes[o + 1u] = v.y;
    gRecords.bytes[o + 2u] = v.z;
    gRecords.bytes[o + 3u] = v.w;
}

// g.frombytes: records back into a picture.
[shader("compute")]
[numthreads(128, 1, 1)]
void csFromBytes(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gRecords.count) return;
    const uint o = t.x * 4u;
    const uint4 v = uint4(gRecords.bytes[o], gRecords.bytes[o + 1u], gRecords.bytes[o + 2u], gRecords.bytes[o + 3u]);
    gRecords.output[recordTexel(gRecords.first + t.x)] = asfloat(v);
}
