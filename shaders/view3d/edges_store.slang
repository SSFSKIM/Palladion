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
float exposureOfLook() { return g.frame->exposure; }
float peakOfLook() { return g.frame->peak; }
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
// The four words of one of the pixel's samples, read again where they're wanted: a thread that held them all would leave room
// for few others.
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
    // How many of its places each part of the pixel gets of a surface. A part is first of what its sample sees, as far as
    // that reaches, and whatever is left of all surfaces goes where there is room, mixed. So the four add up to the places.
    EdgeShare* shares = sharesOf(g.parts, g.frame->pixels) + first;
    uint all = 0u;
    for (uint k = 0; k < count; ++k) all += count2(shares[k].places);
    if (all == 0u) return;
    float4 mine = 0.0;
    for (uint k = 0; k < count; ++k) {
        const uint by = shares[k].by();
        const float each = eachOf(float(count2(shares[k].places)) / float(all), by);
        mine = select((by >> uint4(0u, 1u, 2u, 3u) & 1u) != 0u, float4(each), mine);
    }
    const float open = 1.0 - (mine.x + mine.y + mine.z + mine.w);
    if (!(open > 1e-5)) return;
    // One without a record gets one: its parts differ now, or it'd be as it was.
    const bool lens = g.frame->lens();
    const uint base = lens ? bumpTakeGuarded(g.report, 32u) : edge != 0u ? 16u * (edge - 1u) : bumpTakeGuarded(g.report, 16u);
    if (bumpRefused(base)) return;  // the frame is drawn again
    if (lens) putSurfaces(p, edge, shares, count, float(all), (EdgeSurface*)(g.store + base + 16u));
    Mix rest = {};
    [loop] for (uint k = 0; k < count; ++k) {
        const EdgeShare share = shares[k];
        const float a = float(count2(share.places)) / float(all), left = a - eachOf(a, share.by()) * float(countbits(share.by()));
        if (!(left > 1e-6)) continue;
        const uint4 w = share.by() == 0u ? ((uint4*)shares)[count + share.lent()] : ownWords(p, edge, firstbitlow(share.by()));
        rest.add(partsOfWords(w), left / open);
    }
    float4 ow = 0.0, s = 0.0;
    float3 shown = 0.0;
    [loop] for (uint j = 0; j < 4; ++j) {
        uint4 words = ownWords(p, edge, j);
        words.w &= int(words.w) < 0 ? 0xffffu : ~0u;  // without edges_pick.slang's gap
        const float its = j == 0u ? mine.x : j == 1u ? mine.y : j == 2u ? mine.z : mine.w, of = (0.25 - its) / 0.25;
        Mix part = rest;
        part.mean.ow *= of, part.mean.s *= of, part.shown *= of;
        if (its > 0.0) part.add(partsOfWords(words), its / 0.25);
        ow += 0.25 * part.mean.ow, shown += 0.25 * part.shown;
        if (of > 4e-5) words = part.words();
        *(uint4*)(g.store + base + 4u * j) = words;
        s += 0.25 * float4(unpackHalf2(words.z), unpackHalf2(words.w));
    }
    // As resolve_pixel.slang's storeEnd has it, and the pixel's gap as edges_pick.slang has it: the light is the light, for whoever takes it
    // further, and the parts' own differences are for what lies over some of them.
    ow = roundHalf4(ow), s.rgb = roundHalf3(s.rgb), s.a = s.a > 0.0 ? -s.a : ow.w;
    g.ow.Store(p, ow), g.s.Store(p, s), g.edge.Store(p, base / 16u + 1u | (lens ? kEdgeSurfaces : 0u));
    if (lens || s.a < 0.0) return;
    const uint4 gap = gapWords(shown - placePicture(partsOfPixel(ow, s), 1.0));
    [ForceUnroll] for (uint j = 0; j < 4; ++j) g.store[base + 4u * j + 3u] |= gap[j];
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
