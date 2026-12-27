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
bool bareLight() { return g.frame->bare != 0u; }
float ocioTableAt(uint i) { return ((float*)(g.frame + 1))[g.frame->tables + i]; }
#include "finished.slang"
#include "edges.slang"
#include "left_over.slang"

// Whether the samples' values from the least to the greatest differ by more than a share.
bool differ(float4 ow[2], float4 light[2], float share) { return !(all(ow[1] - ow[0] <= share * ow[1]) && all(light[1] - light[0] <= share * light[1])); }
// Beside a pixel's samples what it shows besides the picture of its mean light, so that nobody after this looks at them one by one again
// (regions/place_picture.slang). Where one of them has a C of its own there is no room, nor in a
// view without its air, which is looked up and whose pixels nobody shows as they stand.
void keepGap(uint edge, float3 gap) {
    if (bareLight()) return;
    uint* w = g.store + 16u * (edge - 1u) + 3u;
    const uint4 last = uint4(w[0], w[4], w[8], w[12]);
    if (any(last >> 16u != 0u)) return;
    const uint4 with = last | gapWords(gap);
    w[0] = with.x, w[4] = with.y, w[8] = with.z, w[12] = with.w;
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
        const uint bit = 8u * (uint(p.y) & 7u) + (uint(p.x) & 7u);
        uint* tile = (uint*)(g.tiles + (uint(p.y) >> 3u) * tilesOf().x + (uint(p.x) >> 3u));
        InterlockedOr(tile[bit >> 5u], 1u << (bit & 31u));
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
// Of a view that a lens looks through, a thing further out of focus than this is the mean of many of its pixels, and so are its edges: but for a
// line so much brighter than what is about it that each pixel of it still tells in that mean, the more the wider the disc is.
static const float kEdgeSoft = 3.0;  // px of disc
static const float kTells = 0.06;
bool tells(float4 light[2], float disc) {
    return disc <= kEdgeSoft || (disc < 24.0 && lightLuminance(light[1].rgb - light[0].rgb) > kTells * disc * sqrt(disc) * (lightLuminance(light[0].rgb) + 0.03));
}
static const float kGapSoft = 1.0;   // and one whose places aren't seen apart any more
float softAt(int2 p) {
    float disc = 1e9;
    __target_switch {
        case metal: return 0.0;  // no lens there yet
        default: [ForceUnroll] for (int s = 0; s < 4; ++s) disc = min(disc, abs(g.frame->disc.x * loadMS(DescriptorHandle<Texture2DMS<float>>(g.films), p, s) + g.frame->disc.y));
    }
    return disc;
}
// Two lights that both show white look alike, but not where a lens has spread them.
bool dazzles(float4 light[2]) { return lightLuminance(light[1].rgb) > 1.5 * max(lightLuminance(light[0].rgb), 1.0); }
Parts pixelAt(int2 p) { return partsOfPixel(g.ow.Load(int3(p, 0)), g.s.Load(int3(p, 0))); }
static const uint kPlacesAsk = 15u, kPixelAsk = 16u, kBesideAsk = 32u;  // what a pixel asks for: its four places, itself as one light, and the pixels to the right and below
// As csApart; and it looks between a pixel's samples and the next one's too, where neither pixel's own tell of what is narrower than the way from the ones to
// the others: a bevel that is nearly level, over a run of pixels. It parts two surfaces mostly, whose lights the two pixels show.
[shader("compute")]
[numthreads(8, 8, 1)]
void csApartLens(uint3 t : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane == 0u) groupAsked = 0u;
    const int2 p = int2(t.xy);
    const float share = g.frame->apart / 200.0;
    const uint edge = has(p) ? g.edge.Load(int3(p, 0)) : 0u;
    groupPixels[lane] = uint(p.x) | uint(p.y) << 16u, groupEdges[lane] = edge;
    GroupMemoryBarrierWithGroupSync();
    uint asks = 0u, mine = 0u;
    bool open = false, lit = false;
    const float disc = has(p) ? softAt(p) : 0.0;
    if (edge != 0u) {
        float4 ow[2] = {float4(1e9), float4(0.0)}, light[2] = {float4(1e9), float4(0.0)};
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const Parts p4 = partsOfWords(recordWords(edge, s));
            ow[0] = min(ow[0], p4.ow), ow[1] = max(ow[1], p4.ow), light[0] = min(light[0], p4.s), light[1] = max(light[1], p4.s);
        }
        lit = any(light[1] > 0.0) && disc < kGapSoft, open = disc <= kEdgeSoft ? dazzles(light) : tells(light, disc);
        asks = disc > kEdgeSoft ? 0u : lit && differ(ow, light, 1.0 / 256.0) ? kPlacesAsk | kPixelAsk : differ(ow, light, share) ? kPlacesAsk : 0u;
    }
    if (has(p)) {
        const Parts own = pixelAt(p);
        [ForceUnroll] for (int k = 0; k < 2; ++k) {
            const int2 q = p + int2(1 - k, k);
            if (!has(q)) continue;
            const Parts next = pixelAt(q);
            const float4 ow[2] = {min(own.ow, next.ow), max(own.ow, next.ow)}, light[2] = {min(own.s, next.s), max(own.s, next.s)};
            if (!differ(ow, light, share)) continue;
            const float least = disc > kEdgeSoft ? min(disc, softAt(q)) : 0.0;
            if (least > kEdgeSoft) open = open || tells(light, least); else asks |= kPixelAsk | kBesideAsk << k, open = open || dazzles(light);
        }
        if (open && !lit) asks = 0u;
        if (asks != 0u) InterlockedAdd(groupAsked, countbits(asks), mine);
    }
    GroupMemoryBarrierWithGroupSync();
    const uint asked = groupAsked;
    float3 lo = 1e9, hi = -1e9, gap = 0.0, own = 0.0;
    [loop] for (uint round = 0u; round < asked; round += kRound) {
        uint n = mine - round;  // which of the pixel's are in this round
        for (uint left = asks; left != 0u; left &= left - 1u, ++n) if (n < kRound) groupAsks[n] = firstbitlow(left) << 8u | lane;
        GroupMemoryBarrierWithGroupSync();
        if (round + lane < asked) {
            const uint ask = groupAsks[lane], which = ask >> 8u, whose = ask & 255u, at = groupPixels[whose];
            const int2 q = int2(int(at & 0xffffu), int(at >> 16u)) + int2(which == 5u ? 1 : 0, which == 6u ? 1 : 0);
            Parts parts;
            if (which < 4u) parts = partsOfWords(recordWords(groupEdges[whose], which)); else parts = pixelAt(q);
            const float3 picture = placePicture(parts, 1.0);
            groupShown[lane] = { picture, shownLab(picture) };
        }
        GroupMemoryBarrierWithGroupSync();
        n = mine - round;
        for (uint left = asks; left != 0u; left &= left - 1u, ++n) if (n < kRound) {
            const Shown its = groupShown[n];
            const uint which = firstbitlow(left);
            if (which < 4u) gap += 0.25 * its.picture, lo = min(lo, its.lab), hi = max(hi, its.lab);
            else if (which == 4u) gap -= its.picture, own = its.lab;
            else open = open || distance(own, its.lab) > g.frame->apart;
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (open || ((asks & kPlacesAsk) != 0u && distance(lo, hi) > g.frame->apart)) {  // and the pixels round it with it (csOpen)
        const uint bit = 8u * (uint(p.y) & 7u) + (uint(p.x) & 7u);
        uint* tile = (uint*)(g.tiles + (uint(p.y) >> 3u) * tilesOf().x + (uint(p.x) >> 3u));
        InterlockedOr(tile[bit >> 5u], 1u << (bit & 31u));
    }
    if (lit) keepGap(edge, (asks & kPlacesAsk) != 0u ? gap : float3(0.0));
}
// The tiles with such pixels in them or beside them: a thread each.
uint2 up(uint2 m) { return uint2(m.x >> 8u | m.y << 24u, m.y >> 8u); }
uint2 down(uint2 m) { return uint2(m.x << 8u, m.y << 8u | m.x >> 24u); }
[shader("compute")]
[numthreads(64, 1, 1)]
void csOpen(uint3 t : SV_DispatchThreadID) {
    const int2 tiles = int2(tilesOf());
    if (t.x >= uint(tiles.x * tiles.y)) return;
    const int2 tile = int2(t.x % uint(tiles.x), t.x / uint(tiles.x));
    // Three columns of tiles by three rows: first each row of tiles joined with the pixels above and below, then across.
    uint2 column[3];
    [ForceUnroll] for (int x = 0; x < 3; ++x) {
        uint2 m[3];
        [ForceUnroll] for (int y = 0; y < 3; ++y) {
            const int2 q = tile + int2(x, y) - 1;
            m[y] = all(q >= 0) && all(q < tiles) ? g.tiles[q.x + q.y * tiles.x] : 0u;
        }
        column[x] = m[1] | up(m[1]) | down(m[1]) | uint2(m[0].y >> 24u, 0u) | uint2(0u, m[2].x << 24u);
    }
    const uint2 most = ~0x80808080u, least = ~0x01010101u;  // all but the last pixel of each row, and all but the first
    const uint2 open = column[1] | (column[1] & most) << 1u | (column[1] & least) >> 1u | (column[0] & ~most) >> 7u | (column[2] & ~least) << 7u;
    if (any(open != 0u)) ((EdgeTile*)(g.write + 1))[listed(g.write, 1u, 1u)] = {t.x, 0u, open};
}
// Of those pixels the ones whose samples and the nearest round them see more than one triangle: a tile's lie together in the list.
groupshared uint groupMore[2], groupFrom;
static const uint kEach = 32u;  // csEach's threads
[shader("compute")]
[numthreads(64, 1, 1)]
void csPick(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint entry = gid.y * kEdgeRow + gid.x;
    EdgeTile tile = {};
    if (entry < g.read->count) tile = ((EdgeTile*)(g.read + 1))[entry];
    const int2 p = cornerOf(tile.tile) + int2(lane & 7u, lane >> 3u);
    if (lane < 2u) groupMore[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (has2(tile.open, lane) && has(p)) {
        uint id[16];
        [ForceUnroll] for (uint k = 0; k < 16; ++k) id[k] = has(p + kNear[k].xy) ? loadMS(g.ids, p + kNear[k].xy, kNear[k].z) : ~0u;
        bool more = false;
        [ForceUnroll] for (uint k = 1; k < 16; ++k) more = more || (id[k] != id[0] && id[k] != ~0u);
        if (more) InterlockedOr(groupMore[lane >> 5u], 1u << (lane & 31u));
    }
    GroupMemoryBarrierWithGroupSync();
    const uint2 more = uint2(groupMore[0], groupMore[1]);
    if (all(more == 0u)) return;
    if (lane == 0u) groupFrom = listed(g.write, count2(more), kEach);
    GroupMemoryBarrierWithGroupSync();
    const uint to = groupFrom + rank2(more, lane);
    if (has2(more, lane) && to < g.frame->pixels) pixelsOf(g.write)[to] = uint(p.x) | uint(p.y) << 16u;
}
