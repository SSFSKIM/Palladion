// package.field (cpp/render/package/src/held.h): a texture that an author's shader makes for a grid, each number held from
// its least to its greatest, and beside it smaller copies for who reads the mean over many places (cpp/eval's tables.h
// GridCopies has where they lie). In level l a place stands for 2^l x 2^l of the grid's, or for those of them that are there,
// and holds their mean: a Light's colour weighed by its alpha, and of whole numbers, which have no mean, the one in the middle.
//
// csHeld takes 32 x 32 places in a group, writes them and levels 1 to kCoarse of them, each summed from the one before, and
// leaves the last sums to csCopies, which makes the levels beyond and writes 0 where nothing lies.
struct HeldPush {
    float4 least;
    float4 greatest;
    uint2 count;   // the grid's places
    uint kind;     // ColumnKind
    uint levels;   // of its copies, 0 for none
    uint2 from;    // csCopies: the first texel it writes
    uint2 none;
    DescriptorHandle<Texture2D<float4>> texels;
    DescriptorHandle<Texture2D<float4>> sums;      // csHeld's of level kCoarse, where there are levels beyond it
    DescriptorHandle<RWTexture2D<float4>> sumsOut;
    DescriptorHandle<RWTexture2D<float4>> held;
};
[[vk::push_constant]] ConstantBuffer<HeldPush> gHeld;

static const uint kCoarse = 5, kSide = 16;
static const uint kLight = 4, kWhole = 5;

float4 heldAt(uint2 at) {
    const float4 v = gHeld.texels.Load(int3(int2(at), 0));
    return select(v >= gHeld.least, min(v, gHeld.greatest), gHeld.least);  // no number is the least
}
uint2 places(uint l) { return ((gHeld.count - 1u) >> l) + 1u; }
bool wide() { return gHeld.count.x >= gHeld.count.y; }  // the copies lie below, one after another to the right; else the other way
uint whole() { return 2u << firstbithigh(max(max(gHeld.count.x, gHeld.count.y), 2u) - 1u); }

// Place `at` of level `l`, whose places sum to `sum`, a Light's colour times its alpha.
float4 value(uint2 at, uint l, float4 sum) {
    const uint2 from = at << l;
    if (gHeld.kind == kWhole) return heldAt(min(from + (1u << l) / 2u, gHeld.count - 1u));
    const uint2 there = min(from + (1u << l), gHeld.count) - from;
    float4 v = sum / float(there.x * there.y);
    if (gHeld.kind == kLight) v.rgb /= v.a > 0.0 ? v.a : 1.0;
    return v;
}

groupshared float4 gSums[kSide * kSide];

[shader("compute")]
[numthreads(kSide, kSide, 1)]
void csHeld(uint3 t : SV_DispatchThreadID, uint3 own : SV_GroupThreadID) {
    float4 sum = 0.0;
    [ForceUnroll] for (uint k = 0u; k < 4u; ++k) {
        const uint2 at = 2u * t.xy + uint2(k & 1u, k >> 1u);
        if (any(at >= gHeld.count)) continue;
        float4 v = heldAt(at);
        gHeld.held[at] = v;
        if (gHeld.kind == kLight) v.rgb *= v.a;
        sum += v;
    }
    if (gHeld.levels == 0u) return;
    const uint i = own.y * kSide + own.x;
    [ForceUnroll] for (uint l = 1u; l <= kCoarse; ++l) {
        if (l > 1u) {
            GroupMemoryBarrierWithGroupSync();
            const uint half_ = 1u << (l - 2u);
            if (all((own.xy & (2u * half_ - 1u)) == 0u)) sum = gSums[i] + gSums[i + half_] + gSums[i + half_ * kSide] + gSums[i + half_ * kSide + half_];
        }
        if (all((own.xy & ((1u << (l - 1u)) - 1u)) == 0u)) {
            gSums[i] = sum;
            const uint2 at = t.xy >> (l - 1u);
            if (l <= gHeld.levels && all(at < places(l))) {
                const uint along = whole() - (2u * whole() >> l);
                gHeld.held[at + (wide() ? uint2(along, gHeld.count.y) : uint2(gHeld.count.x, along))] = value(at, l, sum);
                if (l == kCoarse && gHeld.levels > kCoarse) gHeld.sumsOut[at] = sum;
            }
        }
    }
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csCopies(uint3 t : SV_DispatchThreadID) {
    const uint2 to = gHeld.from + t.xy;
    if (all(to < gHeld.count)) return;
    const uint along = wide() ? to.x : to.y, aside = wide() ? to.y - gHeld.count.y : to.x - gHeld.count.x;
    float4 v = 0.0;
    for (uint l = 1; l <= 14u; ++l) {
        if (along >= whole() - (whole() >> l)) {
            if (whole() >> l == 1u) break;
            continue;
        }
        const uint2 n = places(l);
        const uint first = along - (whole() - (2u * whole() >> l));
        if (first < (wide() ? n.x : n.y) && aside < (wide() ? n.y : n.x)) {
            if (l <= kCoarse) return;  // csHeld's
            const uint2 at = wide() ? uint2(first, aside) : uint2(aside, first), from = at << (l - kCoarse), end = min(from + (1u << (l - kCoarse)), places(kCoarse));
            float4 sum = 0.0;
            for (uint y = from.y; y < end.y; ++y)
                for (uint x = from.x; x < end.x; ++x) sum += gHeld.sums.Load(int3(int2(uint2(x, y)), 0));
            v = value(at, l, sum);
        }
        break;
    }
    gHeld.held[to] = v;
}
