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

// The mean of several lights that shows about what the mean of their pictures is: weighted by this.
float shownWeight(float3 light) { return 1.0 / (1.0 + max(light.r, max(light.g, light.b))); }

// Several lights in one part of a pixel. A mean of lights does not show the mean of the pictures, and least where a colour is
// strong, whose other channels the look takes away: what is missing, or too much, lies beside it as light that is shown
// already.
struct Mix {
    Parts mean;
    float3 shown, one;  // the pictures' mean, and the lights' by shownWeight, over
    float weights;      // these
    uint sent;          // whether one of them keeps a C of its own
    [mutating] void add(Parts v, float share) {
        gather(mean, v, share), shown += share * placePicture(v, 1.0);
        if (v.ow.w > 0.0) {
            const float3 l = v.s.rgb / v.ow.w;
            const float w = share * v.ow.w * shownWeight(l);
            one += w * l, weights += w;
        }
        if (abs(v.s.w - v.ow.w * luminanceOf(v.s.rgb)) > 0.0) sent = 1u;
    }
    uint4 words() {
        Parts p = mean;
        if (sent == 0u && weights > 0.0) p.s.rgb = roundHalf3(p.s.rgb), p.s.w = p.ow.w * luminanceOf(p.s.rgb);
        if (sent != 0u || weights > 0.0) p.ow.rgb += shown - placePicture(p, 1.0);
        const float4 ow = roundHalf4(p.ow);
        const float3 l = roundHalf3(p.s.rgb);
        return uint4(packHalf2(ow.r, ow.g), packHalf2(ow.b, ow.w), packHalf2(l.r, l.g), packHalf2(l.b, sent != 0u ? p.s.w : 0.0));
    }
};

static const uint kPieces = 8u, kLights = 4u + kPieces;
void clean(int2 p, uint first, uint count) {
    // The lights: its own samples', and those that are lent.
    uint4 light[kLights];
    const uint edge = g.edge.Load(p);
    if (edge != 0u) {
        uint* w = g.store + 16u * (edge - 1u);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) light[s] = uint4(w[4u * s], w[4u * s + 1u], w[4u * s + 2u], w[4u * s + 3u]);
    } else {
        light[0] = wordsOfPixel(g.ow.Load(p), g.s.Load(p));
        [ForceUnroll] for (uint s = 1; s < 4; ++s) light[s] = light[0];
    }
    EdgeShare* shares = sharesOf(g.parts, g.frame->pixels) + first;
    float all = 0.0, has[kPieces];
    uint by[kPieces], lent[kPieces];
    for (uint k = 0; k < count; ++k) {
        const EdgeShare share = shares[k];
        by[k] = share.by(), lent[k] = 4u + share.lent(), has[k] = float(count2(share.places)), all += has[k];
        if (by[k] == 0u) light[lent[k]] = ((uint4*)shares)[count + share.lent()];
    }
    // How many of its places each part of the pixel gets of a surface. A part is first of what its sample sees, as far as
    // that reaches, and whatever is left of all surfaces goes where there is room, mixed. So the four add up to the places.
    float mine[4], room[4], left[kPieces];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) mine[s] = 0.0, room[s] = 0.25;
    for (uint k = 0; k < count; ++k) {
        const float a = has[k] / all, each = a / float(max(countbits(by[k]), 1u));
        float given = 0.0;
        [ForceUnroll] for (uint s = 0; s < 4; ++s)
            if ((by[k] >> s & 1u) != 0u) mine[s] = min(each, 0.25), room[s] = 0.25 - mine[s], given += mine[s];
        left[k] = a - given;
    }
    const float open = room[0] + room[1] + room[2] + room[3];
    Mix rest = {};
    if (open > 1e-5)
        for (uint k = 0; k < count; ++k)
            if (left[k] > 1e-6) rest.add(partsOfWords(light[by[k] != 0u ? firstbitlow(by[k]) : lent[k]]), left[k] / open);
    uint4 words[4];
    for (uint s = 0; s < 4; ++s) {
        words[s] = light[s];
        if (!(room[s] > 1e-5)) continue;
        Mix part = rest;
        const float of = room[s] / 0.25;
        part.mean.ow *= of, part.mean.s *= of, part.shown *= of, part.one *= of, part.weights *= of;
        if (mine[s] > 0.0) part.add(partsOfWords(light[s]), mine[s] / 0.25);
        words[s] = part.words();
    }

    float4 ow;
    float3 l;
    bool differ;
    combineSamples(words[0], words[1], words[2], words[3], ow, l, differ);
    uint its = 0u;
    if (g.frame->tune[1] != 0u) {
        const uint base = bumpTakeGuarded(g.report, 32u);
        if (!bumpRefused(base)) {
            [ForceUnroll] for (uint s = 0; s < 4; ++s) [ForceUnroll] for (uint k = 0; k < 4; ++k) g.store[base + 4u * s + k] = words[s][k];
            EdgeSurface* to = (EdgeSurface*)(g.store + base + 16u);
            uint done = 0u;
            for (uint n = 0; n < 4u; ++n) {  // of more than four the least are left out
                uint next = count;
                for (uint k = 0; k < count; ++k) if ((done >> k & 1u) == 0u && (next == count || has[k] > has[next])) next = k;
                if (next == count) { to[n] = {}; continue; }
                done |= 1u << next;
                Parts v = {};
                const uint its_ = by[next];
                if (its_ == 0u) v = partsOfWords(light[lent[next]]);
                else [ForceUnroll] for (uint s = 0; s < 4; ++s) if ((its_ >> s & 1u) != 0u) gather(v, partsOfWords(light[s]), 1.0 / float(countbits(its_)));
                const float3 l = roundHalf3(v.s.rgb);
                to[n] = { packHalf2(l.r, l.g), packHalf2(l.b, has[next] / all), shares[next].depth, shares[next].draw() };
            }
            its = (base / 16u + 1u) | kEdgeSurfaces;
        }
    } else if (differ) {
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
    if (part != 0u) clean(int2(at & 0xffffu, at >> 16u), part & 0xfffffffu, min(part >> 28u, kPieces));
}
