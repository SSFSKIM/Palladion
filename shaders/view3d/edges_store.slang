// What a cleaned pixel shows: the light of each of its surfaces, by its share of the 64 places. Nothing is lit or shaded
// again: a surface shows what the pixel's own samples that see it have stored, or what the nearest sample does that sees
// it (edges_areas.slang). How that stands in the view, area_record.slang says.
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
#include "area_record.slang"

// The four words of one of the pixel's samples.
uint4 ownWords(int2 p, uint edge, uint s) {
    if (edge != 0u) return *(uint4*)(g.store + 16u * (edge - 1u) + 4u * s);
    return wordsOfPixel(g.ow.Load(p), g.s.Load(p));
}
void clean(int2 p, uint first, uint count) {
    const uint edge = g.edge.Load(p);
    EdgeShare* shares = sharesOf(g.parts, g.frame->pixels) + first;
    uint known = 0u;
    for (uint k = 0; k < count; ++k) known += count2(shares[k].places);
    if (known == 0u) return;
    AreaShares areas = { float4(0), 0.0, 0u };
    Parts mean = { float4(0), float4(0) }, fifth = { float4(0), float4(0) };
    float3 shown = 0.0;
    bool sent = false;  // some light has a C of its own (place_picture.slang)
    uint most = 0u;
    [loop] for (uint k = 0; k < count; ++k) {
        const EdgeShare share = shares[k];
        const uint its = count2(share.places);
        if (its == 0u) continue;  // whose light nobody knew, and nobody wrote (edges_areas.slang)
        // Of a surface that several samples see each has as much.
        const float each = float(its) / (float(known) * float(max(countbits(share.by), 1u)));
        uint left = share.by;
        do {
            const uint s = firstbitlow(left);
            const Parts v = partsOfWords(share.by == 0u ? ((uint4*)shares)[count + share.lent] : ownWords(p, edge, s));
            gather(mean, v, each), shown += each * placePicture(v, 1.0);
            sent = sent || abs(v.s.w - v.ow.w * lightLuminance(v.s.rgb)) > 0.0;
            if (share.by == 0u) {
                gather(fifth, v, each), areas.fifth += each;
                if (its > most) most = its, areas.nearest = nearestTo(share.places);
            } else areas.own += select(uint4(0u, 1u, 2u, 3u) == s, float4(each), float4(0));
            left &= left - 1u;
        } while (left != 0u);
    }
    if (areas.fifth == 0.0 && all(abs(areas.own - 0.25) < 1e-5)) return;  // as it is
    const uint base = bumpTakeGuarded(g.report, kAreaWords);
    if (bumpRefused(base)) return;  // the frame is drawn again
    uint4* record = (uint4*)(g.store + base);
    [ForceUnroll] for (uint j = 0; j < 4; ++j) {
        uint4 words = ownWords(p, edge, j);
        if (words.w >> 31u != 0u) words.w &= 0xffffu;  // the samples' gap (place_picture.slang)
        record[j] = words;
    }
    fifth.ow /= max(areas.fifth, 1e-6), fifth.s /= max(areas.fifth, 1e-6);
    record[kAreaFifth] = uint4(packHalf2(fifth.ow.r, fifth.ow.g), packHalf2(fifth.ow.b, fifth.ow.w), packHalf2(fifth.s.r, fifth.s.g), packHalf2(fifth.s.b, sent ? fifth.s.w : 0.0));
    record[kAreaShares] = packShares(areas, true);
    // As resolve_pixel.slang's storeEnd has it.
    const float4 ow = roundHalf4(mean.ow), s = float4(roundHalf3(mean.s.rgb), sent ? -roundHalf(mean.s.w) : ow.w);
    record[kAreaGap] = uint4(asuint(shown - placePicture(partsOfPixel(ow, s), 1.0)), 0u);
    g.ow.Store(p, ow), g.s.Store(p, s), g.edge.Store(p, (base / 16u + 1u) | kByArea);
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
