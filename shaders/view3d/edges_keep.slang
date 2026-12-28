// The last of the passes over a picture's edges: a pixel's five lights are put together, and what it shows, and the view's textures say where they
// are (regions/area_record.slang). csEach and csCrowded have written the places, csLend what other pixels lend.
#include "scene_types.slang"
#include "half16.slang"
#include "edge_types.slang"
struct EdgesKeep {
    EdgeFrame* frame;
    EdgeList* kept;
    uint* store;
    DescriptorHandle<RWTexture2D<float4>> ow;
    DescriptorHandle<RWTexture2D<float4>> s;
    DescriptorHandle<RWTexture2D<uint>> edge;
};
[[vk::push_constant]] ConstantBuffer<EdgesKeep> g;
uint shownLook() { return g.frame->look; }
float exposureOfLook() { return g.frame->exposure; }
float peakOfLook() { return g.frame->peak; }
bool bareLight() { return g.frame->bare != 0u; }
float ocioTableAt(uint i) { return ((float*)(g.frame + 1))[g.frame->tables + i]; }
#include "finished.slang"
#include "area_record.slang"
#include "palladion/tile_light.slang"

void put(inout uint4 places[2], uint s, uint2 its) {
    [ForceUnroll] for (uint k = 0; k < 4; ++k)
        if (k == s) {
            if ((k & 1u) == 0u) places[k >> 1u].xy |= its;
            else places[k >> 1u].zw |= its;
        }
}
[shader("compute")]
[numthreads(32, 1, 1)]
void csKeep(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = 32u * (gid.y * kEdgeRow + gid.x) + lane;
    if (entry >= min(g.kept->count, g.frame->pixels)) return;
    const EdgeKept its = keptOf(g.kept)[entry];
    if (its.base == ~0u) return;  // the pool refused its record
    const int2 p = int2(its.at & 0xffffu, its.at >> 16u);
    uint4* record = (uint4*)(g.store + its.base);
    const uint edge = g.edge.Load(p);
    const float4 ow0 = g.ow.Load(p), s0 = g.s.Load(p);
    const uint4 told = record[kAreaGap];
    const uint known = record[kAreaLent].x;
    uint4 places[2] = { record[kAreaPlaces], record[kAreaPlaces + 1u] };
    uint4 lights[5], words[5];
    [ForceUnroll] for (uint k = 0; k < 5; ++k) lights[k] = record[k];
    uint4* was = (uint4*)(g.store + 16u * (max(edge, 1u) - 1u));
    [ForceUnroll] for (uint s = 0; s < 4; ++s) words[s] = was[s];

    // What was lent, as one light.
    const uint n[5] = { told.x & 255u, told.x >> 16u & 255u, told.x >> 24u, told.y, told.x >> 8u & 255u };
    Parts mean = { float4(0), float4(0) }, fifth = { float4(0), float4(0) }, two[2] = { { float4(0), float4(0) }, { float4(0), float4(0) } };
    uint has[2] = { 0u, 0u };
    bool sent = false;
    uint given = 0u;
    float near = 0.0;  // of a view that leaves the air out: its lights keep how near their things are in C's place, and so does the fifth
    [ForceUnroll] for (uint k = 0; k < 5; ++k) {
        if ((known >> k & 1u) == 0u || (told.z >> (4u * k) & 15u) != 0u) continue;
        const Parts v = partsOfWords(lights[k]);
        sent = sent || abs(v.s.w - v.ow.w * lightLuminance(v.s.rgb)) > 0.0;
        [ForceUnroll] for (uint j = 0; j < 2; ++j) if ((told.w >> (kAreaSecond + k) & 1u) == j) gather(two[j], v, float(n[k])), has[j] += n[k];
        gather(fifth, v, float(n[k])), given += n[k], near += float(n[k]) * unpackHalf2(lights[k].w).y;
    }
    fifth.ow /= float(max(given, 1u)), fifth.s /= float(max(given, 1u)), near /= float(max(given, 1u));
    // Where nobody knows a surface's light the others that no sample sees have its places, or else the largest.
    if (given == 0u) put(places, told.w >> kAreaLargest & 3u, ~(places[0].xy | places[0].zw | places[1].xy | places[1].zw));
    const AreaShares areas = sharesOf(places[0], places[1], told.w);

    if (edge != 0u) {
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if (words[s].w >> 31u != 0u) words[s].w &= 0xffffu;  // the samples' gap (place_picture.slang)
    } else {
        uint4 whole = wordsOfPixel(ow0, s0);
        if (bareLight()) whole.w |= packHalf2(0.0, s0.w);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) words[s] = whole;
    }
    // Of those that see one that was shaded anew.
    [ForceUnroll] for (uint k = 0; k < 5; ++k)
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if ((known >> k & told.z >> (4u * k + s) & 1u) != 0u) words[s] = lights[k];
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const Parts v = partsOfWords(words[s]);
        sent = sent || (areas.own[s] > 0.0 && abs(v.s.w - v.ow.w * lightLuminance(v.s.rgb)) > 0.0);
        gather(mean, v, areas.own[s]);
    }
    words[4] = uint4(packHalf2(fifth.ow.r, fifth.ow.g), packHalf2(fifth.ow.b, fifth.ow.w), packHalf2(fifth.s.r, fifth.s.g), packHalf2(fifth.s.b, bareLight() ? near : sent ? fifth.s.w : 0.0));
    gather(mean, partsOfWords(words[4]), areas.fifth);
    // As resolve_pixel.slang's storeEnd has it.
    const float4 ow = roundHalf4(mean.ow);
    float4 s4 = float4(roundHalf3(mean.s.rgb), sent ? -roundHalf(mean.s.w) : roundHalf(mean.ow.w));
    if (bareLight()) {
        s4.w = areas.fifth * unpackHalf2(words[4].w).y;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) s4.w += areas.own[s] * unpackHalf2(words[s].w).y;
    }

    // What it shows beside the picture of its mean light: a look for each different light, and one for the mean. And the most that any of them
    // can show.
    float3 gap = 0.0;
    float bright = 0.0;
    [loop] for (uint k = 0; k < 6u; ++k) {
        uint4 one = wordsOfPixel(ow, s4);
        float share = k == 5u ? -1.0 : areas.fifth;
        [ForceUnroll] for (uint j = 0; j < 5; ++j) if (j == k) one = words[j];
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if (s == k) {
            share = 0.0;
            [ForceUnroll] for (uint t = s; t < 4; ++t) share += all(words[t] == words[s]) ? areas.own[t] : 0.0;
            [ForceUnroll] for (uint t = 0; t < s; ++t) if (all(words[t] == words[s])) share = 0.0;  // that one has it
        }
        if (share != 0.0) gap += share * placePicture(partsOfWords(one), 1.0);
    }
    [ForceUnroll] for (uint k = 0; k < 5; ++k) {
        const Parts v = partsOfWords(words[k]);
        if (k == 4u ? areas.fifth > 0.0 : areas.own[min(k, 3u)] > 0.0) bright = max(bright, brightOf(v.ow.rgb, v.s.rgb));
        record[k] = words[k];
    }
    raiseLight(g.store, uint2(p), g.frame->width, bright);
    record[kAreaPlaces] = places[0], record[kAreaPlaces + 1u] = places[1];
    // The two of the fifth light that lie apart: the darker one's stands by itself, for of the sum the little that is its own couldn't be told.
    uint alone = 0u;
    uint4 dark = 0u;
    if (has[0] != 0u && has[1] != 0u) {
        [ForceUnroll] for (uint j = 0; j < 2; ++j) two[j].ow /= float(has[j]), two[j].s /= float(has[j]);
        const bool first = lightLuminance(two[0].s.rgb) + lightLuminance(two[0].ow.rgb) < lightLuminance(two[1].s.rgb) + lightLuminance(two[1].ow.rgb);
        Parts it = two[1];
        if (first) it = two[0];
        dark = uint4(packHalf2(it.ow.r, it.ow.g), packHalf2(it.ow.b, it.ow.w), packHalf2(it.s.r, it.s.g), packHalf2(it.s.b, 0.0));
        alone = clamp(uint(64.0 * areas.fifth * float(first ? has[0] : has[1]) / float(given) + 0.5), 1u, 63u);
        if (first) record[kAreaFifthOf] = record[kAreaFifthOf].zwxy;
    }
    record[kAreaGap] = uint4(asuint(gap), (told.w & 1023u) | (bareLight() ? 0u : kHasGap) | alone << kAreaAloneHas), record[kAreaAlone] = dark;
    g.ow.Store(p, ow), g.s.Store(p, s4), g.edge.Store(p, (its.base / 16u + 1u) | kByArea);
}
