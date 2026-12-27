// package.field (cpp/render/package/src/held.h): a texture that an author's shader makes for a grid, each number held from
// its least to its greatest, and beside it smaller copies for who reads the mean over many places (cpp/eval's tables.h
// GridCopies has where they lie). In level l a place stands for 2^l x 2^l of the grid's, or for those of them that are there,
// and holds their mean: a Light's colour weighed by its alpha, and of whole numbers, which have no mean, the one in the middle.
struct HeldPush {
    float4 least;
    float4 greatest;
    uint2 count;   // the grid's places
    uint kind;     // ColumnKind
    uint coarse;   // 1: what the first pass does, level kCoarse in floats, for the levels beyond it
    uint2 none;
    DescriptorHandle<Texture2D<float4>> texels;
    DescriptorHandle<Texture2D<float4>> means;     // the first pass' in the second
    DescriptorHandle<RWTexture2D<float4>> held;
};
[[vk::push_constant]] ConstantBuffer<HeldPush> gHeld;

static const uint kCoarse = 5;
static const uint kLight = 4, kWhole = 5;

float4 held(uint2 at) {
    const float4 v = gHeld.texels.Load(int3(int2(at), 0));
    return select(v >= gHeld.least, min(v, gHeld.greatest), gHeld.least);  // no number is the least
}
uint2 places(uint l) { return ((gHeld.count - 1u) >> l) + 1u; }

// The mean of a Light is times its alpha here.
float4 mean(uint2 at, uint l) {
    const uint2 from = at << l, to = min(from + (1u << l), gHeld.count);
    if (gHeld.kind == kWhole) return held(min(from + (1u << l) / 2u, gHeld.count - 1u));
    float4 all = 0.0;
    if (l <= kCoarse) {
        for (uint y = from.y; y < to.y; ++y)
            for (uint x = from.x; x < to.x; ++x) {
                float4 v = held(uint2(x, y));
                if (gHeld.kind == kLight) v.rgb *= v.a;
                all += v;
            }
        return all / float((to.x - from.x) * (to.y - from.y));
    }
    const uint2 first = at << (l - kCoarse), end = min(first + (1u << (l - kCoarse)), places(kCoarse));
    for (uint y = first.y; y < end.y; ++y)
        for (uint x = first.x; x < end.x; ++x) {
            const uint2 stands = min((uint2(x, y) + 1u) << kCoarse, gHeld.count) - (uint2(x, y) << kCoarse);
            all += gHeld.means.Load(int3(int2(uint2(x, y)), 0)) * float(stands.x * stands.y);
        }
    return all / float((to.x - from.x) * (to.y - from.y));
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csHeld(uint3 t : SV_DispatchThreadID) {
    if (gHeld.coarse != 0u) {
        if (all(t.xy < places(kCoarse))) gHeld.held[t.xy] = mean(t.xy, kCoarse);
        return;
    }
    if (all(t.xy < gHeld.count)) {
        gHeld.held[t.xy] = held(t.xy);
        return;
    }
    const bool wide = gHeld.count.x >= gHeld.count.y;  // the copies lie below, one after another to the right
    const uint along = wide ? t.x : t.y, aside = wide ? t.y - gHeld.count.y : t.x - gHeld.count.x;
    const uint whole = 2u << firstbithigh(max(max(gHeld.count.x, gHeld.count.y), 2u) - 1u);
    float4 v = 0.0;
    for (uint l = 1; l <= 14u; ++l) {
        const uint2 n = places(l);
        const uint at = along - (whole - (2u * whole >> l));
        if (along >= whole - (whole >> l)) {
            if (whole >> l == 1u) break;
            continue;
        }
        if (at < (wide ? n.x : n.y) && aside < (wide ? n.y : n.x)) {
            v = mean(wide ? uint2(at, aside) : uint2(aside, at), l);
            if (gHeld.kind == kLight) v.rgb /= v.a > 0.0 ? v.a : 1.0;
        }
        break;
    }
    gHeld.held[t.xy] = v;
}
