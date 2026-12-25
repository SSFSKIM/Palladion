// What a cleaned pixel shows: the light of each of its surfaces, by its share of the 64 places. Nothing is lit or shaded
// again: a surface shows what the pixel's own samples that see it have stored, with the films, the cards and the air over
// them, or what the nearest sample does that sees it (edges_areas.slang). The pixel is stored as a resolve stores it, in four
// parts, each first of what its sample sees: so what is laid over the samples meets there what it met before.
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
float ocioTableAt(uint i) { return ((float*)(g.frame + 1))[g.frame->tables + i]; }
#include "finished.slang"

// Several lights in one part of a pixel. Their mean is the part's light, and whoever takes the picture for light, a lens or
// the glow round a lamp, has it whole. But it does not show the mean of their pictures, which is what the pixel shows: what is
// missing or too much, most where a lamp has half of it, lies beside the light as light that is shown already.
struct Mix {
    Parts mean;
    float3 shown;  // the pictures' mean
    uint sent;     // whether one of them keeps a C of its own
    [mutating] void add(Parts v, float share) {
        gather(mean, v, share), shown += share * placePicture(v, 1.0);
        if (abs(v.s.w - v.ow.w * lightLuminance(v.s.rgb)) > 0.0) sent = 1u;
    }
    uint4 words() {
        Parts p = mean;
        p.s.rgb = roundHalf3(p.s.rgb);
        if (sent == 0u) p.s.w = p.ow.w * lightLuminance(p.s.rgb);
        p.ow.rgb += shown - placePicture(p, 1.0);
        const float4 ow = roundHalf4(p.ow);
        return uint4(packHalf2(ow.r, ow.g), packHalf2(ow.b, ow.w), packHalf2(p.s.r, p.s.g), packHalf2(p.s.b, sent != 0u ? p.s.w : 0.0));
    }
};

// How much of the pixel each sample that sees a surface keeps of it, which has `a`: no more than the sample's quarter.
float eachOf(float a, uint by) { return min(a / float(max(countbits(by), 1u)), 0.25); }
void clean(int2 p, uint first, uint count) {
    uint4 own[4];
    const uint edge = g.edge.Load(p);
    if (edge != 0u) {
        uint4* w = (uint4*)(g.store + 16u * (edge - 1u));
        [ForceUnroll] for (uint s = 0; s < 4; ++s) own[s] = w[s];
    } else {
        own[0] = wordsOfPixel(g.ow.Load(p), g.s.Load(p));
        [ForceUnroll] for (uint s = 1; s < 4; ++s) own[s] = own[0];
    }
    // How many of its places each part of the pixel gets of a surface. A part is first of what its sample sees, as far as
    // that reaches, and whatever is left of all surfaces goes where there is room, mixed. So the four add up to the places.
    EdgeShare* shares = sharesOf(g.parts, g.frame->pixels) + first;
    uint all = 0u;
    for (uint k = 0; k < count; ++k) all += count2(shares[k].places);
    if (all == 0u) return;
    float mine[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) mine[s] = 0.0;
    for (uint k = 0; k < count; ++k) {
        const uint by = shares[k].by;
        const float each = eachOf(float(count2(shares[k].places)) / float(all), by);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if ((by >> s & 1u) != 0u) mine[s] = each;
    }
    const float open = 1.0 - mine[0] - mine[1] - mine[2] - mine[3];
    if (!(open > 1e-5)) return;
    Mix rest = {};
    for (uint k = 0; k < count; ++k) {
        const EdgeShare share = shares[k];
        const float a = float(count2(share.places)) / float(all), left = a - eachOf(a, share.by) * float(countbits(share.by));
        if (!(left > 1e-6)) continue;
        uint4 w = (share.by & 1u) != 0u ? own[0] : (share.by & 2u) != 0u ? own[1] : (share.by & 4u) != 0u ? own[2] : own[3];
        if (share.by == 0u) w = ((uint4*)shares)[count + share.lent];
        rest.add(partsOfWords(w), left / open);
    }
    uint4 words[4];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        words[s] = own[s];
        const float of = (0.25 - mine[s]) / 0.25;
        if (!(of > 4e-5)) continue;
        Mix part = rest;
        part.mean.ow *= of, part.mean.s *= of, part.shown *= of;
        if (mine[s] > 0.0) part.add(partsOfWords(own[s]), mine[s] / 0.25);
        words[s] = part.words();
    }

    float4 ow;
    float3 l;
    bool differ;
    combineSamples(words[0], words[1], words[2], words[3], ow, l, differ);
    uint its = 0u;
    if (differ) {
        const uint base = edge != 0u ? 16u * (edge - 1u) : bumpTakeGuarded(g.report, 16u);
        if (!bumpRefused(base)) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s) [ForceUnroll] for (uint k = 0; k < 4; ++k) g.store[base + 4u * s + k] = words[s][k];
            its = base / 16u + 1u;
        }
    }
    // As resolve_pixel.slang's storeEnd has it.
    const float sent = 0.25 * (unpackHalf2(words[0].w).y + unpackHalf2(words[1].w).y + unpackHalf2(words[2].w).y + unpackHalf2(words[3].w).y);
    g.ow.Store(p, ow), g.s.Store(p, float4(l, sent > 0.0 ? -sent : ow.w)), g.edge.Store(p, its);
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
