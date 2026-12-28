// Many copies of flat pictures (cpp's crowd.h, which has the same records): what their passes hand each other.
//
// The product of engine.crowd.list begins with a CrowdHead, a CrowdFound and a CrowdWear for each draw.
//
// Places are in the camera's space: right, down and ahead of it, in the scene's units, at so many poses of the shutter,
// evenly from its opening to its close. A slice of the shutter lies between two of them.
#pragma once
#include "surface_image.slang"
#include "../common/palladion/light_colour.slang"
#include "../tier1/half16.slang"
static const uint kCrowdPoses = 5;     // the most: four slices
static const uint kCrowdBatches = 4;   // behind what is nearest and has weight
static const uint kCrowdLevels = 16;   // depths of the coarse layer
static const uint kCrowdBins = 256;    // of the copies' areas, in their order
static const uint kCrowdLook = 12;     // words of a copy after its poses: what its colour is times, as it is stated (light, where it wears no picture), and
                                       // how much of it shows; its draw with kCrowdLeaps and kCrowdShown, which of the copies seen it is, which piece, how much of a
                                       // metal; what it gives off, or what the picture of that is times, and how rough it is
static const uint kCrowdGrids = 5;     // each twice as wide as the one before (crowdCell)
static const uint kCrowdShown = 0x80000000u;  // it is shown light
static const uint kCrowdLeaps = 29u;          // from this bit on two: the slice in which it leaps to another place (row_stands.h.slang), 0: none
uint crowdDrawOf(uint word) { return word & (1u << kCrowdLeaps) - 1u; }
uint crowdLeapOf(uint word) { return word >> kCrowdLeaps & 3u; }

static const float2 kCrowdPlaces[4] = { float2(.375, .125), float2(.875, .375), float2(.125, .625), float2(.625, .875) };  // of a pixel, the raster's four

struct CrowdHead {
    uint draws, rows, slices, poses;   // rows: the room for copies, 64 a unit; poses: slices + 1, or 1 where nothing moves
    uint2 size, beside;                // of the picture; how many slices lie beside one another in the targets, and below
    float focal, near;                 // px: x / z times it, from `middle`
    float2 middle;
    float2 depth;                      // x + y / z is the depth at a distance in the raster of the opaque ones
    uint2 tiles;                       // of the picture, as engine.solids has them (crowd_behind.slang)
    uint coarse, units;                // px a side of a texel of the coarse layer; 0: no copy goes there
    uint2 low, lowBeside;              // that layer's size, and its levels beside one another
    float dense;                       // so many screens they cover before they are drawn in parts
    uint holds;                        // kHolds...
    float own, ownShown;               // the opacity of those of light, about, and of those that are shown as they are
    uint room;                         // for pieces, past the rows' own places
    float exposure;                    // of what they give off
    float4 scene[3];                   // the camera's space in the middle of the shutter to the scene's (StepUniforms)
    float largest;                     // px: the longest side of an opaque one that lamps light and the crowd takes; the view has the larger ones
    uint cardLight;                    // over how many parts of a slice an opaque card's light goes evenly, at most
    DescriptorHandle<SamplerState> between;
};
static const uint kHoldsLight = 1u, kHoldsShown = 2u, kHoldsSecond = 4u;  // copies of either kind of light; a second slab
struct CrowdDraw {
    uint* which;                       // which child each row shows (rows.h), at the first step
    float* matrices;                   // where each stands
    float* values;                     // what each has of its look
    uint whichStride, matrixStride;    // words from a step to the next
    uint rows, child, rowSteps;
    uint firstUnit, units, firstPose;
    uint own[5];                       // copies.slang's
    uint fourths;                      // 1: of three steps, which are at the shutter's fourths
    float4 base, emission, params;     // the look's
};
struct CrowdWear {                     // what the copies of a draw show
    float4 u, v;                       // the picture's place of a place on the copy: x, y times its shares of the two sides, and z; w: its size in texels
    float4 u2, v2;                     // of the picture that it gives off
    float most, soft;                  // of the picture that says how much shows: the largest, and the texels under which it has nothing finer
    uint flags;                        // the look's, and kCrowd...
    uint draw;                         // its number in the scene
    float specular;                    // Look's: how much of a sheen it has, 1 at most and as a rule
    uint pad[3];
    DescriptorHandle<Texture2D<float4>> picture, glow;
    DescriptorHandle<SamplerState> read, readGlow;
};
static const uint kCrowdMirrored = 1u << 25;  // what leads from its rows' places to the scene turns left into right
static const uint kCrowdPainted = 1u << 26;  // its author's shader says what it shows, by texels (crowd_marks.slang), and the words of what it gives off hold its row
static const uint kCrowdOpaque = 1u << 27;  // nothing shows through it: it is seen where it is the nearest (crowd_cards.slang), if it is small
static const uint kCrowdPicture = 1u << 28, kCrowdGlow = 1u << 29, kCrowdSame = 1u << 30, kCrowdOneSided = 1u << 31;  // it has one, another for what it gives off, the same
struct CrowdPose {                     // of a draw at a pose
    float4 over[3];                    // from the space that rows' matrices lead to, to the camera's
    float4 corner, across, up;         // the copy's in the space before them
};
struct CrowdFound {                    // after the head
    uint4 all;                         // indirect draws: of every sharp copy,
    uint4 behind[kCrowdBatches];       // of a batch of them,
    uint4 shut[kCrowdBatches];         // of what closes full pixels before it,
    uint4 low;                         // and of every one of the coarse layer
    uint fine, coarse, heavy;          // how many there are, and of the first those with weight
    uint seen;                         // and how many copies, each counted once however many pieces it is
    uint first[kCrowdBatches];         // where a batch begins
    float2 levels[kCrowdLevels];       // the nearest and the farthest distance of a level's copies; of an empty one the last's
    uint area[kCrowdBins];
    uint cells[kCrowdGrids];           // how many pieces there would be on each of the grids, at most
    uint pieces, cards, nothing;       // and how many there are; and how many opaque copies, which come after the others in `copies`
    uint4 drawn;                       // indirect draws of those, one for each picture of crowd_cards.slang's
    uint4 lit;                         // a dispatch over the copies seen, 64 a group and 1024 groups a row,
    uint4 asks;                        // and over all that `copies` has
};
// What engine.crowd.light leaves: the most that any copy shows, a float, and three words of nothing; then for each copy that is
// seen and each of its poses three words of halves: what its colour is times to be the light that it sends, and what it sends besides
// wherever it shows.
static const uint kCrowdLightHead = 4u, kCrowdLightEach = 3u;
uint* crowdLightAt(uint* light, uint poses, uint copy, uint pose) { return light + kCrowdLightHead + kCrowdLightEach * (poses * copy + pose); }
// An opaque card is seen at moments of its own, so it has its light as it is then, and not a slice's mean: after all of those, a word that says
// how many parts of a slice its light goes evenly over, and then that at each part's end.
uint crowdCardWords(CrowdHead* head) { return 1u + kCrowdLightEach * (head->slices * head->cardLight + 1u); }
uint* crowdCardLight(CrowdHead* head, uint* light, uint copy) { return light + kCrowdLightHead + kCrowdLightEach * head->poses * head->rows + crowdCardWords(head) * copy; }
struct CrowdSent { float3 by, beside; };
CrowdSent crowdSent(uint* light, uint poses, uint copy, uint pose) { return crowdSentAt(crowdLightAt(light, poses, copy, pose)); }
CrowdSent crowdSentAt(uint* at) {
    CrowdSent o;
    const float2 a = unpackHalf2(at[0]), b = unpackHalf2(at[1]), c = unpackHalf2(at[2]);
    o.by = float3(a, b.x), o.beside = float3(b.y, c);
    return o;
}
struct CrowdPair { uint key, row; };   // a key: 0 for a copy drawn sharp, 1 in the coarse layer, 2 for an opaque one, 3 for none, over the distance's bits
static const uint kCrowdNone = 0xFFFFFFFFu;
CrowdFound* crowdFound(CrowdHead* head) { return (CrowdFound*)(head + 1); }
CrowdWear* crowdWears(CrowdHead* head) { return (CrowdWear*)(crowdFound(head) + 1); }
float distanceOf(uint key) { return asfloat((key & 0x3FFFFFFFu) << 1); }
// How near the opaque cards are, of each 8 x 8 pixels of the frame the least and the most, for a slice after another.
uint2 crowdSquares(CrowdHead* head) { return (head->size + 7u) / 8u; }
uint crowdSquare(CrowdHead* head, uint2 square, uint slice) { const uint2 n = crowdSquares(head); return (slice * n.y + square.y) * n.x + square.x; }
// Which of a pixel's places the opaque cards stand on at some moment of the shutter: behind the squares of engine.crowd.cards' `about`, a word
// for each row of eight pixels, four bits each.
uint* crowdTouched(CrowdHead* head, float2* about) { const uint2 n = crowdSquares(head); return (uint*)(about + head->slices * n.x * n.y); }
uint crowdTouchedWord(CrowdHead* head, uint2 px) { return crowdSquare(head, px / 8, 0) * 8 + (px.y & 7u); }
uint crowdStride(uint poses) { return 9 * poses + kCrowdLook; }

float3 float3At(float* at) { return float3(at[0], at[1], at[2]); }
struct Leaf { float3 corner, across, up; };
Leaf leafAt(float* copies, uint poses, uint i, uint pose) {
    float* at = copies + i * crowdStride(poses) + 9 * pose;
    Leaf l;
    l.corner = float3At(at), l.across = float3At(at + 3), l.up = float3At(at + 6);
    return l;
}
// Where it is as a slice closes: one that leaps in it stays till then where it was as it opened.
Leaf leafAfter(float* copies, uint poses, uint i, uint slice) {
    const uint leap = crowdLeapOf(((uint*)copies)[i * crowdStride(poses) + 9 * poses + 4]);
    return leafAt(copies, poses, i, leap != 0u && leap == slice ? slice : slice + 1);
}

// ---- pieces
// Which of two copies is before the other at a place is what their planes say there, and their middles say nothing of it: marks on
// a floor lie millimetres apart and metres deep. So a copy that is no point and whose depth is not one all over is cut along the
// squares of one grid over the picture, and in each square all pieces are held against one another at its middle. The grid is the
// finest one with room for them all; where there is room on none they stay whole.
static const float kCrowdCut = 16.0;  // px: shorter ones stay whole
static const float kCrowdDeep = 1.0 / 256.0;  // and those whose depths differ by less, of their distance
uint crowdGrid(CrowdHead* head) {
    CrowdFound* f = crowdFound(head);
    uint k = 0;
    while (k < kCrowdGrids && f->cells[k] > head->room) ++k;
    return k;
}
uint crowdCellBits(uint grid, bool coarse) { return (coarse ? 4u : 3u) + grid; }  // 2 to it px are a square's side
uint crowdCell(uint grid, bool coarse) { return 1u << crowdCellBits(grid, coarse); }
uint cellWord(uint2 cell) { return 1u + cell.x + (cell.y << 15); }  // of a record; 0: it is whole
uint2 cellOf(uint word) { return uint2((word - 1u) & 0x7FFFu, (word - 1u) >> 15); }
float2 crowdOnto(CrowdHead* head, float3 p) { return p.xy / p.z * head->focal + head->middle; }
// A rectangle round all of a copy's way from one pose to another, `reach` px past it: along its way where that is the longer, else along
// its longer side. From lo to hi along `u` and across it.
struct Swept {
    float2 u, lo, hi;
    bool behind;  // it reaches behind the camera
    bool any;
};
Swept sweptOver(CrowdHead* head, Leaf from, Leaf to, float reach) {
    Swept o = {};
    float2 p[8];
    float nearest = 1e30, farthest = -1e30;
    [ForceUnroll] for (uint q = 0; q < 8; ++q) {
        const Leaf l = q < 4 ? from : to;
        const float3 x = l.corner + ((q & 1) != 0 ? l.across : 0.0) + ((q & 2) != 0 ? l.up : 0.0);
        nearest = min(nearest, x.z), farthest = max(farthest, x.z);
        p[q] = crowdOnto(head, x);
    }
    if (!(farthest > head->near)) return o;
    const float2 size = float2(head->size);
    const float2 a = p[1] - p[0], b = p[2] - p[0], way = 0.5 * (p[4] + p[7] - p[0] - p[3]);
    const float aa = dot(a, a), bb = dot(b, b), ww = dot(way, way);
    const float2 d = ww > max(aa, bb) ? way : aa > bb ? a : b;
    const float length = sqrt(dot(d, d));
    float2 u = length < 1e-3 ? float2(1, 0) : d / length, lo = 1e30, hi = -1e30, least = 1e30, most = -1e30;
    [ForceUnroll] for (uint q = 0; q < 8; ++q) {
        const float2 x = float2(dot(p[q], u), dot(p[q], float2(-u.y, u.x)));
        lo = min(lo, x), hi = max(hi, x), least = min(least, p[q]), most = max(most, p[q]);
    }
    // One that leaves the picture, which others lie beside, is cut to it; one that reaches behind the camera may be anywhere.
    o.behind = nearest <= head->near;
    if (o.behind || any(least - 1.5 * reach < 0.0) || any(most + 1.5 * reach > size)) {
        u = float2(1, 0);
        lo = o.behind ? 0.0 : clamp(least, reach, size + reach), hi = o.behind ? size : clamp(most, -reach, size - reach);
        if (o.behind) lo += reach, hi -= reach;
    }
    o.u = u, o.lo = lo - reach, o.hi = hi + reach;
    o.any = all(o.hi > o.lo);
    return o;
}
float2 sweptAt(Swept s, bool2 far) {
    const float2 x = select(far, s.hi, s.lo);
    return s.u * x.x + float2(-s.u.y, s.u.x) * x.y;
}
// Whether some of it can lie in a square.
bool reaches(Swept s, float2 from, float side) {
    if (!s.any) return false;
    float2 lo = 1e30, hi = -1e30;
    [ForceUnroll] for (uint q = 0; q < 4; ++q) lo = min(lo, sweptAt(s, bool2((q & 1) != 0, (q & 2) != 0))), hi = max(hi, sweptAt(s, bool2((q & 1) != 0, (q & 2) != 0)));
    if (any(lo >= from + side) || any(hi <= from)) return false;
    const float2 m = from + 0.5 * side, at = float2(dot(m, s.u), dot(m, float2(-s.u.y, s.u.x)));
    const float half = 0.5 * side * (abs(s.u.x) + abs(s.u.y));
    return all(at + half > s.lo) && all(at - half < s.hi);
}
// The part of it that spans a square: past that at its corners, where it lies aslant.
Swept within(Swept s, float2 from, float side) {
    const float2 m = from + 0.5 * side, at = float2(dot(m, s.u), dot(m, float2(-s.u.y, s.u.x)));
    const float half = 0.5 * side * (abs(s.u.x) + abs(s.u.y));
    s.lo = max(s.lo, at - half), s.hi = min(s.hi, at + half);
    s.any = s.any && all(s.hi > s.lo);
    return s;
}
CrowdSent mixOf(CrowdSent a, CrowdSent b, float share) {
    CrowdSent o = { lerp(a.by, b.by, share), lerp(a.beside, b.beside, share) };
    return o;
}
// Which side of it is seen, as a sign, times about the area that it has in the picture.
float areaOf(Leaf l) { return dot(cross(l.across, l.up), l.corner) / max(l.corner.z * l.corner.z * l.corner.z, 1e-9); }
// The share that the light at the end `b` of a slice has in what a copy sends over it: that of a moment counts by the area which it has
// then, and light and area go evenly from one end to the other; but where it shows its other side in between, each side has its own light.
float lateShare(Leaf a, Leaf b) {
    const float x = areaOf(a), y = areaOf(b), one = x * y >= 0.0 ? abs(2.0 * x + y) : x * x, two = x * y >= 0.0 ? abs(x + 2.0 * y) : y * y;
    return one + two > 0.0 ? two / (one + two) : 0.5;
}
