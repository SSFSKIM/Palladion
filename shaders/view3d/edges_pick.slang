// Which pixels of a view may have to be cleaned: those whose samples show colours that a viewer tells apart, and those round
// them, where the same edge may pass by all samples. It's the samples that are compared and not the pixels, so that an edge
// that moves on is the same edge wherever in a pixel it stands.
import palladion.gpu.bump;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
uint shownLook() { return g.frame->look; }
float exposureOfLook() { return g.frame->exposure; }
float peakOfLook() { return g.frame->peak; }
float ocioTableAt(uint i) { return ((float*)(g.frame + 1))[g.frame->tables + i]; }
#include "finished.slang"
#include "edges.slang"
#include "left_over.slang"

// Whether the samples' values from the least to the greatest differ by more than a share.
bool differ(float4 ow[2], float4 light[2], float share) { return !(all(ow[1] - ow[0] <= share * ow[1]) && all(light[1] - light[0] <= share * light[1])); }
// Beside a pixel's samples what it shows besides the picture of its mean light, so that nobody after this looks at them one by one again
// (regions/place_picture.slang). Where one of them has a C of its own there is no room.
void keepGap(uint edge, float3 gap) {
    uint* w = g.store + 16u * (edge - 1u) + 3u;
    const uint4 last = uint4(w[0], w[4], w[8], w[12]);
    if (any(last >> 16u != 0u)) return;
    const uint4 with = last | gapWords(gap);
    w[0] = with.x, w[4] = with.y, w[8] = with.z, w[12] = with.w;
}

// What one of a pixel's samples shows may be thinner than about two pixels: then no four pixels in a square beside it show it as a whole. Alike are
// two lights that differ by less of the pixel's own range than one more sample of another thing makes. And it may be finer than the samples lie
// apart: then one sample of the pixel sees it, and it is hardly half of any pixel beside.
static const float kWhole = 0.2, kFine = 0.6;
void thin(int2 p, uint edge, out bool thin, out bool fine) {
    float3 its[4], low = 1e9, high = -1e9, sum = 0.0;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        const Parts a = partsOfWords(recordWords(edge, s));
        its[s] = a.ow.rgb + a.s.rgb, low = min(low, its[s]), high = max(high, its[s]), sum += its[s];
    }
    const float3 range = high - low;
    const float most = kWhole * max(max(range.x, range.y), range.z);
    float3 rest[4], way[4];
    uint single = 0u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        rest[s] = (sum - its[s]) / 3.0, way[s] = its[s] - rest[s], way[s] /= max(dot(way[s], way[s]), 1e-20);
        bool one = true;
        [ForceUnroll] for (uint o = 0; o < 4; ++o) one = one && (o == s || any(abs(its[s] - its[o]) > most));
        if (one) single |= 1u << s;
    }
    uint4 alike = 0u;  // to each sample, of the pixels up to two on, row after row
    [loop] for (int k = 0; k < 25; ++k) {
        if (k == 12) continue;
        const int2 d = int2(k % 5, k / 5) - 2;
        const bool beside = all(abs(d) <= 1);
        if (!beside && g.frame->thin == 0u) continue;
        const int3 q = int3(inView(p + d), 0);
        const float3 round = g.ow.Load(q).rgb + g.s.Load(q).rgb;
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            if (all(abs(its[s] - round) <= most)) alike[s] |= 1u << k;
            if (beside && dot(round - rest[s], way[s]) > kFine) single &= ~(1u << s);
        }
    }
    thin = g.frame->square == 0u ? any((alike & 0x739c0u) == 0u) : any((alike & alike >> 1u & alike >> 5u & alike >> 6u & 0x7bdefu) == 0u);
    fine = single != 0u;
}

// A pixel whose samples differ at all has a record of them. Those that ask for the look, at each of their places and as one light, are few
// in a tile, and near each other: the group's threads share out what they ask, so many at a time.
static const uint kRound = 64u;
groupshared uint groupAsked;
groupshared uint groupAsks[kRound], groupEdges[64];  // the pixel's thread, and which of its places: 4 for the pixel as one
groupshared uint groupPixels[64];
struct Shown { float3 picture, lab; };
groupshared Shown groupShown[kRound];
void apart(uint lane, int2 p, uint edge) {
    if (lane == 0u) groupAsked = 0u;
    groupPixels[lane] = uint(p.x) | uint(p.y) << 16u, groupEdges[lane] = edge;
    GroupMemoryBarrierWithGroupSync();
    uint asks = 0u, mine = 0u;
    bool apart = false, lit = false;
    if (edge != 0u) {
        float4 ow[2] = {float4(1e9), float4(0.0)}, light[2] = {float4(1e9), float4(0.0)};
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const Parts p4 = partsOfWords(recordWords(edge, s));
            ow[0] = min(ow[0], p4.ow), ow[1] = max(ow[1], p4.ow), light[0] = min(light[0], p4.s), light[1] = max(light[1], p4.s);
        }
        // Two triangles of one surface mostly show nearly the same light, and that shows without the look: a colour that
        // changes by a share of itself changes by about half of that here.
        lit = any(light[1] > 0.0), apart = differ(ow, light, g.frame->apart / 200.0);
        asks = lit && differ(ow, light, 1.0 / 256.0) ? 5u : apart ? 4u : 0u;
        if (asks != 0u) InterlockedAdd(groupAsked, asks, mine);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint asked = groupAsked;
    float3 lo = 1e9, hi = -1e9, gap = 0.0;
    [loop] for (uint round = 0u; round < asked; round += kRound) {
        // Which of the pixel's are in this round.
        const uint from = round > mine ? round - mine : 0u, to = min(asks, round + kRound > mine ? round + kRound - mine : 0u);
        for (uint k = from; k < to; ++k) groupAsks[mine + k - round] = k << 8u | lane;
        GroupMemoryBarrierWithGroupSync();
        if (round + lane < asked) {
            const uint ask = groupAsks[lane], place = ask >> 8u, whose = ask & 255u, at = groupPixels[whose];
            const int3 q = int3(int(at & 0xffffu), int(at >> 16u), 0);
            const float3 picture = placePicture(place < 4u ? partsOfWords(recordWords(groupEdges[whose], place)) : partsOfPixel(g.ow.Load(q), g.s.Load(q)), 1.0);
            groupShown[lane] = { picture, shownLab(picture) };
        }
        GroupMemoryBarrierWithGroupSync();
        for (uint k = from; k < to; ++k) {
            const Shown its = groupShown[mine + k - round];
            if (k == 4u) {
                gap -= its.picture;
                break;
            }
            gap += 0.25 * its.picture, lo = min(lo, its.lab), hi = max(hi, its.lab);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (apart && distance(lo, hi) > g.frame->apart) {
        bool narrow, fine;
        thin(p, edge, narrow, fine);
        const uint bit = 8u * (uint(p.y) & 7u) + (uint(p.x) & 7u);
        uint* tile = (uint*)(g.tiles + (uint(p.y) >> 3u) * tilesOf().x + (uint(p.x) >> 3u));
        if (narrow || g.frame->thin == 0u) InterlockedOr(tile[bit >> 5u], 1u << (bit & 31u));
        if (fine) InterlockedOr(tile[2u + (bit >> 5u)], 1u << (bit & 31u));
    }
    if (lit) keepGap(edge, gap);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csApart(uint3 t : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    const int2 p = int2(t.xy);
    apart(lane, p, has(p) ? g.edge.Load(int3(p, 0)) : 0u);
}
// Of a view whose resolve has left the pixels that show more than one surface to a second kernel: none but those has a record.
[shader("compute")]
[numthreads(64, 1, 1)]
void csApartLeft(uint3 t : SV_DispatchThreadID, uint lane : SV_GroupIndex) {
    int2 p;
    const bool some = leftPixel((uint*)g.read, t.xy, 0u, 0u, p);
    apart(lane, p, some && has(p) ? g.edge.Load(int3(p, 0)) : 0u);
}
// The tiles with such pixels in them or beside them: a thread each. Of a thin thing the pixels beside count where it is finer than the samples lie
// apart, up to two on: it passes by several in a row. Of any other, where it is asked for too, the nearest do.
[shader("compute")]
[numthreads(64, 1, 1)]
void csOpen(uint3 t : SV_DispatchThreadID) {
    const int2 tiles = int2(tilesOf());
    if (t.x >= uint(tiles.x * tiles.y)) return;
    const int2 tile = int2(t.x % uint(tiles.x), t.x / uint(tiles.x));
    uint seen[24], fine[24];  // of three tiles by three the rows
    [ForceUnroll] for (uint k = 0; k < 24; ++k) seen[k] = 0u, fine[k] = 0u;
    [ForceUnroll] for (uint k = 0; k < 9; ++k) {
        const int2 q = tile + int2(k % 3u, k / 3u) - 1;
        const uint4 m = all(q >= 0) && all(q < tiles) ? g.tiles[q.x + q.y * tiles.x] : 0u;
        [ForceUnroll] for (uint r = 0; r < 8; ++r) {
            const uint by = 8u * (r & 3u), to = 8u * (k % 3u);
            seen[8u * (k / 3u) + r] |= (m[r >> 2u] >> by & 255u) << to;
            fine[8u * (k / 3u) + r] |= (m[2u + (r >> 2u)] >> by & 255u) << to;
        }
    }
    const bool nearest = g.frame->thin == 0u || g.frame->thicket != 0u;
    uint2 open = 0u;
    [ForceUnroll] for (uint r = 0; r < 8; ++r) {
        const uint five = fine[6u + r] | fine[7u + r] | fine[8u + r] | fine[9u + r] | fine[10u + r], three = seen[7u + r] | seen[8u + r] | seen[9u + r];
        const uint its = five | five << 1u | five << 2u | five >> 1u | five >> 2u | (nearest ? three | three << 1u | three >> 1u : seen[8u + r]);
        open[r >> 2u] |= (its >> 8u & 255u) << 8u * (r & 3u);
    }
    if (any(open != 0u)) ((EdgeTile*)(g.write + 1))[listed(g.write, 1u, 1u)] = {t.x, 0u, open};
}
