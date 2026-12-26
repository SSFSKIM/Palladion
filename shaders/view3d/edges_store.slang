// What a cleaned pixel shows: the light of each of its surfaces, by its share of the 64 places. Nothing is lit or shaded
// again: a surface shows what the pixel's own samples that see it have stored, with the films, the cards and the air over
// them, or what the nearest sample does that sees it (edges_areas.slang).
//
// The samples keep what they see. What lies over the pixel and covers them unlike lets each through by its own share, and has to
// meet there what is there (root I4). Whoever shows the pixel as one takes the areas' mean, with what they show beside its picture
// (place_picture.slang, gapWords).
import palladion.gpu.bump;
#include "half16.slang"
#include "tier1_list.slang"
#include "edge_types.slang"
struct EdgesStore {
    EdgeFrame* frame;
    EdgeCounts* counts;
    EdgeList* pixels;
    EdgeParts* parts;
    BumpCounter* report;  // the records' (tier1_list.slang)
    uint* store;
    DescriptorHandle<RWTexture2D<float4>> ow;
    DescriptorHandle<RWTexture2D<float4>> s;
    DescriptorHandle<RWTexture2D<uint>> edge;
};
[[vk::push_constant]] ConstantBuffer<EdgesStore> g;
uint shownLook() { return g.frame->look; }
float exposureOfLook() { return g.frame->exposure; }
float peakOfLook() { return g.frame->peak; }
float ocioTableAt(uint i) { return ((float*)(g.frame + 1))[g.frame->tables + i]; }
#include "finished.slang"

// The four words of one of the pixel's samples.
uint4 ownWords(int2 p, uint edge, uint s) {
    if (edge != 0u) return *(uint4*)(g.store + 16u * (edge - 1u) + 4u * s);
    return wordsOfPixel(g.ow.Load(p), g.s.Load(p));
}
// After the samples, for who looks each surface up by itself: of more than four the least are left out.
void putSurfaces(int2 p, uint edge, EdgeShare* shares, uint count, float all, EdgeSurface* to) {
    uint done = 0u;
    [loop] for (uint n = 0; n < 4u; ++n) {
        uint next = count, most = 0u;
        for (uint k = 0; k < count; ++k) {
            const uint has = count2(shares[k].places);
            if ((done >> k & 1u) == 0u && has > most) next = k, most = has;
        }
        if (next == count) {
            to[n] = {};
            continue;
        }
        done |= 1u << next;
        const EdgeShare share = shares[next];
        const uint by = share.by();
        float3 light = 0.0;
        float4 ow = 0.0;
        [loop] for (uint s = 0; s < (by == 0u ? 1u : 4u); ++s) {
            if (by != 0u && (by >> s & 1u) == 0u) continue;
            const Parts its = partsOfWords(by == 0u ? ((uint4*)shares)[count + share.lent()] : ownWords(p, edge, s));
            const float w = by == 0u ? 1.0 : 1.0 / float(countbits(by));
            light += its.s.rgb * w, ow += its.ow * w;
        }
        const bool drawn = share.draw() != 0u && ow.w < 0.5;
        light = roundHalf3(drawn ? ow.rgb : light);
        to[n] = { packHalf2(light.r, light.g), packHalf2(light.b, float(most) / all), share.depth, share.draw() | (drawn ? kEdgeDrawn : 0u) };
    }
}
void clean(int2 p, uint first, uint count) {
    const uint edge = g.edge.Load(p);
    EdgeShare* shares = sharesOf(g.parts, g.frame->pixels) + first;
    uint all = 0u;
    for (uint k = 0; k < count; ++k) all += count2(shares[k].places);
    if (all == 0u) return;
    // Several lights have a mean, and whoever takes the picture for light, a lens or the glow round a lamp, has it whole. But its picture
    // is not the mean of theirs, which is what the pixel shows.
    Parts mean = { float4(0), float4(0) };
    float3 shown = 0.0;
    bool sent = false, as_it_is = true;
    [loop] for (uint k = 0; k < count; ++k) {
        const EdgeShare share = shares[k];
        if (count2(share.places) == 0u) continue;  // whose light nobody knew, and nobody wrote (edges_areas.slang)
        // Of a surface that several samples see each has as much.
        const float each = float(count2(share.places)) / (float(all) * float(max(countbits(share.by()), 1u)));
        as_it_is = as_it_is && share.by() != 0u && abs(each - 0.25) < 1e-5;
        uint left = share.by();
        do {
            const Parts v = partsOfWords(share.by() == 0u ? ((uint4*)shares)[count + share.lent()] : ownWords(p, edge, firstbitlow(left)));
            gather(mean, v, each), shown += each * placePicture(v, 1.0);
            sent = sent || abs(v.s.w - v.ow.w * lightLuminance(v.s.rgb)) > 0.0;
            left &= left - 1u;
        } while (left != 0u);
    }
    // One with a C of its own, light in the air that counts for more than it covers, has no room for the gap: it stays as its samples have it.
    const bool lens = g.frame->lens();
    if (as_it_is || (sent && !lens)) return;
    // One without a record gets one, for the samples no longer are the pixel. A lens's have its surfaces too.
    const uint base = lens ? bumpTakeGuarded(g.report, 32u) : edge != 0u ? 16u * (edge - 1u) : bumpTakeGuarded(g.report, 16u);
    if (bumpRefused(base)) return;  // the frame is drawn again
    // As resolve_pixel.slang's storeEnd has it.
    const float4 ow = roundHalf4(mean.ow), s = float4(roundHalf3(mean.s.rgb), ow.w);
    const uint4 gap = gapWords(shown - placePicture(partsOfPixel(ow, s), 1.0), true);
    [ForceUnroll] for (uint j = 0; j < 4; ++j) {
        uint4 words = ownWords(p, edge, j);
        if (!sent) words.w = (words.w & 0xffffu) | gap[j];
        *(uint4*)(g.store + base + 4u * j) = words;
    }
    if (lens) putSurfaces(p, edge, shares, count, float(all), (EdgeSurface*)(g.store + base + 16u));
    if (!sent) g.ow.Store(p, ow), g.s.Store(p, s);
    g.edge.Store(p, base / 16u + 1u | (lens ? kEdgeSurfaces : 0u));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csStore(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint n = 64u * (gid.y * kEdgeRow + gid.x) + lane;
    EdgeNamed* named = (EdgeNamed*)(g.pixels + 1);
    if (n == 0u)  // read back with the view's report
        g.counts->asked = {named->triangles, g.pixels->count, g.parts->shares}, g.counts->cut = named->cut;
    if (n >= min(g.pixels->count, g.frame->pixels)) return;
    const uint at = ((EdgePixel*)(named + 1))[n].at, part = partsOf(g.parts)[n];
    if (part != 0u) clean(int2(at & 0xffffu, at >> 16u), part & 0xfffffffu, part >> 28u);
}
