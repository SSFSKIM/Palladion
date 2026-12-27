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
#include "palladion/tile_light.slang"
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
bool bareLight() { return g.frame->bare != 0u; }
float ocioTableAt(uint i) { return ((float*)(g.frame + 1))[g.frame->tables + i]; }
#include "finished.slang"

// The four words of one of the pixel's samples.
uint4 ownWords(int2 p, uint edge, uint s) {
    if (edge != 0u) return *(uint4*)(g.store + 16u * (edge - 1u) + 4u * s);
    const float4 light = g.s.Load(p);
    uint4 w = wordsOfPixel(g.ow.Load(p), light);
    if (bareLight()) w.w |= packHalf2(0.0, light.w);  // its things are as near
    return w;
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
    float bright = 0.0;
    bool sent = false, as_it_is = true;
    [loop] for (uint k = 0; k < count; ++k) {
        const EdgeShare share = shares[k];
        if (count2(share.places) == 0u) continue;  // whose light nobody knew, and nobody wrote (edges_areas.slang)
        // Of a surface that several samples see each has as much.
        const float each = float(count2(share.places)) / (float(all) * float(max(countbits(share.by), 1u)));
        as_it_is = as_it_is && share.by != 0u && abs(each - 0.25) < 1e-5;
        uint left = share.by;
        do {
            const Parts v = partsOfWords(share.by == 0u ? ((uint4*)shares)[count + share.lent] : ownWords(p, edge, firstbitlow(left)));
            gather(mean, v, each), shown += each * placePicture(v, 1.0), bright += each * brightOf(v.ow.rgb, v.s.rgb);
            sent = sent || abs(v.s.w - v.ow.w * lightLuminance(v.s.rgb)) > 0.0;
            left &= left - 1u;
        } while (left != 0u);
    }
    // One with a C of its own, light in the air that counts for more than it covers, has no room for the gap: it stays as its samples have it.
    if (as_it_is || sent) return;
    // One without a record gets one, for the samples no longer are the pixel.
    const uint base = edge != 0u ? 16u * (edge - 1u) : bumpTakeGuarded(g.report, 16u);
    if (bumpRefused(base)) return;  // the frame is drawn again
    // As resolve_pixel.slang's storeEnd has it.
    const float4 ow = roundHalf4(mean.ow), s = float4(roundHalf3(mean.s.rgb), bareLight() ? g.s.Load(p).w : ow.w);
    uint4 gap = 0u;
    if (!bareLight()) gap = gapWords(shown - placePicture(partsOfPixel(ow, s), 1.0), true);
    [ForceUnroll] for (uint j = 0; j < 4; ++j) {
        uint4 words = ownWords(p, edge, j);
        if (!bareLight()) words.w = (words.w & 0xffffu) | gap[j];
        *(uint4*)(g.store + base + 4u * j) = words;
    }
    // As much as the mean of what its surfaces can show, some of them perhaps a neighbour's.
    raiseLight(g.store, uint2(p), g.frame->width, bright);
    g.ow.Store(p, ow), g.s.Store(p, s), g.edge.Store(p, base / 16u + 1u);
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
