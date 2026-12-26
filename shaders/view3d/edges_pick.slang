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
float ocioTableAt(uint i) { return ((float*)(g.frame + 1))[g.frame->tables + i]; }
#include "finished.slang"
#include "edges.slang"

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

// Of a view that a lens looks through, a thing further out of focus than this is the mean of many of its pixels, and so are its edges.
static const float kEdgeSoft = 3.0;  // px of disc
bool sharpAt(int2 p) {
    float disc = 1e9;
    [ForceUnroll] for (int s = 0; s < 4; ++s) disc = min(disc, abs(g.frame->disc.x * loadMS(g.depth, p, s) + g.frame->disc.y));
    return disc < kEdgeSoft;
}
// Two lights that both show white look alike, but not where a lens has spread them.
bool dazzles(float3 least, float3 most) { return g.frame->lens() && luminanceOf(most) > 1.5 * max(luminanceOf(least), 1.0); }
Parts pixelAt(int2 p) { return partsOfPixel(g.ow.Load(int3(p, 0)), g.s.Load(int3(p, 0))); }

// A pixel whose samples differ at all has a record of them.
groupshared uint groupApart[2];
[shader("compute")]
[numthreads(8, 8, 1)]
void csApart(uint3 t : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane < 2u) groupApart[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    const int2 p = int2(t.xy);
    const float share = g.frame->apart / 200.0;
    const uint edge = has(p) ? g.edge.Load(int3(p, 0)) : 0u;
    bool open = false;
    if (edge != 0u) {
        float4 ow[2] = {float4(1e9), float4(0.0)}, light[2] = {float4(1e9), float4(0.0)};
        [ForceUnroll] for (uint s = 0; s < 4; ++s) {
            const Parts p4 = partsOfWords(recordWords(edge, s));
            ow[0] = min(ow[0], p4.ow), ow[1] = max(ow[1], p4.ow), light[0] = min(light[0], p4.s), light[1] = max(light[1], p4.s);
        }
        // Two triangles of one surface mostly show nearly the same light, and that shows without the look: a colour that
        // changes by a share of itself changes by about half of that here.
        const bool lens = g.frame->lens(), apart = differ(ow, light, share) && (!lens || sharpAt(p)), sent = !lens && any(light[1] > 0.0) && differ(ow, light, 1.0 / 256.0);
        float3 lo = 1e9, hi = -1e9, gap = 0.0;
        // The four places, and the pixel as one light, by one copy of the look.
        [loop] for (uint s = 0; s < (sent ? 5u : apart ? 4u : 0u); ++s) {
            const float3 picture = placePicture(s < 4u ? partsOfWords(recordWords(edge, s)) : pixelAt(p), 1.0);
            if (s == 4u) {
                gap -= picture;
                break;
            }
            gap += 0.25 * picture;
            const float3 lab = shownLab(picture);
            lo = min(lo, lab), hi = max(hi, lab);
        }
        open = apart && (distance(lo, hi) > g.frame->apart || dazzles(light[0].rgb, light[1].rgb));
        if (!lens && any(light[1] > 0.0)) keepGap(edge, gap);
    }
    // What is narrower than the way from one pixel's samples to the next one's may lie between them, where neither pixel's own tell of it: a bevel
    // that is nearly level, over a run of pixels. It parts two surfaces mostly, whose lights the two pixels show.
    if (!open && has(p)) {
        const Parts own = pixelAt(p);
        float3 lab = 0.0;
        bool looked = false;
        [loop] for (int k = 0; k < 2 && !open; ++k) {
            const int2 q = p + int2(1 - k, k);
            if (!has(q)) continue;
            const Parts next = pixelAt(q);
            const float4 ow[2] = {min(own.ow, next.ow), max(own.ow, next.ow)}, light[2] = {min(own.s, next.s), max(own.s, next.s)};
            if (!differ(ow, light, share) || (g.frame->lens() && !sharpAt(p))) continue;
            if (!looked) lab = shownLab(placePicture(own, 1.0)), looked = true;
            open = distance(lab, shownLab(placePicture(next, 1.0))) > g.frame->apart || dazzles(light[0].rgb, light[1].rgb);
        }
    }
    if (open) InterlockedOr(groupApart[lane >> 5u], 1u << (lane & 31u));  // and the pixels round it with it (csOpen)
    GroupMemoryBarrierWithGroupSync();
    const uint2 tiles = tilesOf();
    if (lane == 0u && all(gid.xy < tiles)) g.tiles[gid.y * tiles.x + gid.x] = uint2(groupApart[0], groupApart[1]);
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
    if (any(open != 0u)) openTiles()[listed(g.open, 1u, 1u)] = {t.x, 0u, open};
}
