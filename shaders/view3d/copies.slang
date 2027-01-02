// The copies of a frame's things (package.fbs Copies) that its picture can show, one compacted list for all steps of the
// shutter: cpp's copies.h. Every row of every copied draw is asked at each step whether it is there and whether any sample
// of the picture lies in its box; those that pass get their place at each step and their chunks (shade.slang, Chunk).
//
// A unit is 64 rows of one draw. Its passes: copiesTest, one unit a group; the counts of all units before each one, in
// blocks of 256 (copiesBlocks, copiesStarts, copiesBefore); copiesWrite, one unit a group; copiesArguments.
#include "../common/palladion/light_colour.slang"
#include "surface_image.slang"
static const uint kFold = 32768;  // workgroups along x
static const uint kNone = 0xFFFFFFFFu, kBlock = 256;
static const uint kRunFrom = 13;  // of Chunk::looks and places

struct Chunk { uint draw, place, looks, places, mesh, indices, triangles, points; };  // shade.slang's
struct Place {
    float turn[9];  // where the axes of its space go, one after the other
    float high[3], low[3];  // its origin, as a sum
    uint word;      // bit 0: it mirrors; bit 1: it is not at the same place at every step; bit 2: it changes its shape between them (copied.slang); then the row
};
struct Look { float base[4], emission[4], params[4]; uint meta[4]; };  // of the draws' records, with the roughness in emission[3], the metalness in params[0]
#include "copy_finish.slang"
#include "thins.slang"
struct Draw {
    uint* which;      // which child each row shows (rows.h), at the first step
    float* matrices;  // where each stands: three rows of four
    float* values;    // what each row has of its look
    uint* forms;      // which form of its mesh each row's copy has, where that has several: the frame's table (cpp/render/shapes form.h)
    float* boxes;     // of what is posed for the frame, the box of each form over the shutter, the least x, y and z, the greatest, and a stretch; null: it is the Step's
    uint whichStride, matrixStride;  // words from a step to the next
    uint rows, child;
    uint firstUnit, units, kind;
    uint firstStep;   // its first Step
    Chunk chunk;      // the first one's, with all its triangles
    uint chunks;      // each copy's, at most
    uint own[5];      // of the first row, words in `values`: its colour, metalness, roughness, emission, opacity; kNone: it is the look's
    uint params, paramCount;  // what its shader is called with by the row, among the Params
    uint formWords;   // from a form's points to the next one's; 0: there is one form
    uint bends;       // bit 2 of its places' words
    uint2 rungs[3];   // of its mesh's coarser lists, which `forms` says in a row's upper four bits: where among its indices, and how many triangles
    Look look;
    uint thins, pad;  // far copies may be fewer and larger
};
struct Step {
    float4 clip[4];    // from the space its rows' matrices lead to, to clip space, by columns
    float4 box[3];     // a mesh's box in the copied thing's space: its half axes as columns, and its middle
    Place place;       // of that space
    float4 below[3];   // from the mesh's own space to the copied thing's, by rows
    float3 whole;      // the middle of the box about all that is copied together, in the copied thing's space
    float focal;       // how many pixels a unit has one unit away
    float3 half;       // and half that box's size
    float pad;
};
struct Head {
    uint draws, steps, units, bits;
    uint places, looksAt;     // the room for places a step; from which word on the looks of copies with their own are, by place
    uint2 size;
    uint firstUnit[5];        // of each kind: opaque, with holes, fading, glass; and the end
    uint firstChunk[5];
    float2 reach;             // how far past the frame's edge something is still asked for, times half its size; infinite: wherever it is
    uint chunksAt, placesAt;  // words from the start of the product
    uint ownAt, ownStride;    // likewise, for each place where ownStride is not 0: its draw, then its values of that one's Params
    uint paramsAt;            // words from here
    uint pad[3];
};
struct Param { uint at, width; };  // a number of the first row, a word in the draw's `values`; and the words to the next row's, with kBare
static const uint kBare = 1u << 31;  // it may be infinite or no number: a formula of the shader's goes by it
uint numberOf(Draw d, Param p, uint row) { return asuint(d.values[p.at + (p.width & ~kBare) * row]); }
static const uint kShown = 16;     // the word of the product that says how many places there are
static const uint kTurned = 17;    // and the one with a bit for each kind of which some copy mirrors
static const uint kFacing = 20, kAsking = 36;  // where the arguments of copiesArguments' second and third four are
struct Push {
    Draw* draws;
    Head* head;     // then the steps, at 16 bytes' places
    uint* scratch;  // of each unit two words of rows, two counts; then of each block two counts; then before each unit two
    uint* out;
    uint base, end;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
Step* steps() { return (Step*)(gPush.head + 1); }
Param* params() { return (Param*)((uint*)gPush.head + gPush.head->paramsAt); }
uint* sums() { return gPush.scratch + 2 * gPush.head->units; }
uint* blocks() { return gPush.scratch + 4 * gPush.head->units; }
uint* before() { return blocks() + 2 * kBlock; }

Draw drawOfUnit(uint unit) {
    uint d = 0;
    for (uint n = gPush.head->draws; n > 1;) {
        const uint half = n / 2;
        if (gPush.draws[d + half].firstUnit <= unit) { d += half; n -= half; }
        else n = half;
    }
    return gPush.draws[d];
}
void rowOf(Draw d, uint step, uint row, out float4 r[3]) {
    float4* at = (float4*)(d.matrices + step * d.matrixStride + 12 * row);
    r[0] = at[0], r[1] = at[1], r[2] = at[2];
}

static const uint kFormMask = 0x0FFFFFFFu;  // form.h's
uint formOf(Draw d, uint row) { return d.formWords == 0 ? 0 : d.forms[row] & kFormMask; }
// The box of a copy of what is posed, in the copied thing's space.
void boxOf(Draw d, uint row, inout Step s) {
    float* at = d.boxes + 7 * formOf(d, row);
    const float3 lo = float3(at[0], at[1], at[2]), hi = float3(at[3], at[4], at[5]), mid = lo + (hi - lo) * .5, half = (hi - lo) * .5;
    for (uint r = 0; r < 3; ++r) s.box[r] = float4(s.below[r].xyz * half, dot(s.below[r].xyz, mid) + s.below[r].w);
}

// Whether the row has all of its own look, which is worked out as the shutter opens: one that comes later has none until the
// next frame, and is not drawn before.
bool looked(Draw d, uint row) {
    bool all = true;
    for (uint k = 0; k < 5; ++k)
        for (uint j = 0; d.own[k] != kNone && j < (k % 3 == 0 ? 3 : 1); ++j)
            all = all && (asuint(d.values[d.own[k] + (k % 3 == 0 ? 3 * row + j : row)]) & 0x7F800000u) != 0x7F800000u;
    for (uint k = 0; k < d.paramCount; ++k) {
        const Param p = params()[d.params + k];
        // One that isn't there as the shutter opens has no numbers at all.
        all = all && ((numberOf(d, p, row) & 0x7F800000u) != 0x7F800000u || (p.width & kBare) != 0 && d.which[row] == d.child);
    }
    return all;
}

// Whether any sample of the picture may lie in the copy's box. What is rounded on the way is covered by a 64th of a pixel.
bool seen(Step s, float4 r[3], float2 size, float2 reach) {
    float4 k[4];
    for (uint j = 0; j < 4; ++j) k[j] = s.clip[0] * r[0][j] + s.clip[1] * r[1][j] + s.clip[2] * r[2][j];
    k[3] += s.clip[3];
    float4 axis[4];
    for (uint j = 0; j < 4; ++j) axis[j] = k[0] * s.box[0][j] + k[1] * s.box[1][j] + k[2] * s.box[2][j];
    axis[3] += k[3];
    bool4 out4 = true;
    float2 lo = 1e30, hi = -1e30;
    float nearest = 1e30, farthest = -1e30;
    for (uint c = 0; c < 8; ++c) {
        const float4 p = axis[3] + axis[0] * ((c & 1) != 0 ? 1.0 : -1.0) + axis[1] * ((c & 2) != 0 ? 1.0 : -1.0) + axis[2] * ((c & 4) != 0 ? 1.0 : -1.0);
        const float2 edge = reach * p.w;
        out4 = out4 && bool4(p.x < -edge.x, p.x > edge.x, p.y < -edge.y, p.y > edge.y);
        nearest = min(nearest, p.w), farthest = max(farthest, p.w);
        const float2 at = p.xy / p.w;
        lo = min(lo, at), hi = max(hi, at);
    }
    if (any(out4) || !(farthest > 0)) return false;
    if (!(nearest > 1e-4 * farthest)) return true;  // it reaches behind the camera
    const float2 a = (float2(lo.x, -hi.y) * .5 + .5) * size - 1.0 / 64, b = (float2(hi.x, -lo.y) * .5 + .5) * size + 1.0 / 64;
    static const float2 kSamples[4] = {float2(0.375, 0.125), float2(0.875, 0.375), float2(0.125, 0.625), float2(0.625, 0.875)};
    for (uint n = 0; n < 4; ++n)
        if (all(ceil(a - kSamples[n]) <= floor(b - kSamples[n]))) return true;
    return false;
}

// Many small copies from afar (package.fbs Copies.thins; after Cook and others, "Stochastic Simplification of Aggregate
// Detail"): none is drawn narrower than kLeast. Where one would be, the rows whose number by chance is below a share are
// drawn and no others, and each is the larger for it, so that together they cover as much: wider first, up to as wide as
// long, then in both. The last of the share shrink away, so that none leaves at once as the camera goes. Which rows go is
// the same for all that is copied by the table.
float chanceOf(uint row) {  // of 24 bits
    uint v = row * 747796405u + 2891336453u;
    v = ((v >> ((v >> 28) + 4)) ^ v) * 277803737u;
    return float(((v >> 22) ^ v) >> 8) / 16777216.0;
}
// How much larger the row's copy is drawn along each axis of the copied thing's space; false: it is left out.
bool drawnFor(Draw d, uint row, uint many, out float3 larger) {
    larger = 1.0;
    if (d.thins == 0) return true;
    uint s = 0;
    while (s < many && d.which[s * d.whichStride + row] != d.child) ++s;
    if (s == many) return true;
    const Step t = steps()[d.firstStep + s];
    float4 r[3];
    rowOf(d, s, row, r);
    const float3 m = float3(dot(r[0], float4(t.whole, 1)), dot(r[1], float4(t.whole, 1)), dot(r[2], float4(t.whole, 1)));
    const float away = t.clip[0].w * m.x + t.clip[1].w * m.y + t.clip[2].w * m.z + t.clip[3].w;
    if (!(away > 0)) return true;
    float3 side;  // in pixels
    for (uint j = 0; j < 3; ++j) {
        const float3 q = float3(r[0][j], r[1][j], r[2][j]);
        const float3 w = float3(t.place.turn[0], t.place.turn[1], t.place.turn[2]) * q.x + float3(t.place.turn[3], t.place.turn[4], t.place.turn[5]) * q.y +
                         float3(t.place.turn[6], t.place.turn[7], t.place.turn[8]) * q.z;
        side[j] = 2.0 * t.half[j] * length(w) * t.focal / away;
    }
    const uint longest = side.x >= side.y && side.x >= side.z ? 0 : side.y >= side.z ? 1 : 2;
    const float high = side[longest], wide = longest == 0 ? max(side.y, side.z) : longest == 1 ? max(side.x, side.z) : max(side.x, side.y);
    if (!(wide > 0) || wide >= kLeast) return true;
    const float slim = high / wide, share = shareOf(wide, high, d.rows);
    if (share >= 1.0) return true;
    const float last = lastOf(share), chance = chanceOf(row);
    if (chance >= share) return false;
    const float grown = grownOf(share);
    const float across = min(grown, slim), both = sqrt(grown / across) * saturate((share - chance) / last);
    larger = across * both;
    larger[longest] = both;
    return true;
}
void enlarge(Step t, float3 larger, inout float4 r[3]) {  // about the middle of the box
    for (uint k = 0; k < 3; ++k) r[k] = float4(r[k].xyz * larger, r[k].w + dot(r[k].xyz, t.whole * (1.0 - larger)));
}

// How many triangles a row's copy is drawn with, and where among the mesh's indices they begin.
uint2 listOf(Draw d, uint row) {
    const uint rung = d.forms != nullptr ? d.forms[row] >> 28 : 0u;
    return rung != 0u ? d.rungs[rung - 1u] : uint2(d.chunk.indices, d.chunk.triangles);
}
uint chunksOf(uint2 list, uint bits) { return (list.y + (1u << bits) - 1u) >> bits; }

groupshared uint gRows[2], gChunks;
[numthreads(64, 1, 1)]
void copiesTest(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint unit = gPush.base + group.y * kFold + group.x;
    if (thread.x < 2) gRows[thread.x] = 0;
    if (thread.x == 0) gChunks = 0;
    GroupMemoryBarrierWithGroupSync();
    if (unit < gPush.end) {
        const Head head = *gPush.head;
        const Draw d = drawOfUnit(unit);
        const uint row = (unit - d.firstUnit) * 64 + thread.x;
        bool shown = false;
        float3 larger = 1.0;
        const bool there = row < d.rows && drawnFor(d, row, head.steps, larger);
        for (uint s = 0; there && s < head.steps && !shown; ++s) {
            if (d.which[s * d.whichStride + row] != d.child) continue;
            if (asuint(head.reach.x) == 0x7F800000u) {
                shown = true;
                break;
            }
            float4 r[3];
            rowOf(d, s, row, r);
            Step at = steps()[d.firstStep + s];
            enlarge(at, larger, r);
            if (d.boxes != nullptr) boxOf(d, row, at);
            shown = seen(at, r, float2(head.size), head.reach);
        }
        if (shown && looked(d, row)) {
            InterlockedOr(gRows[thread.x / 32], 1u << (thread.x % 32));
            InterlockedAdd(gChunks, chunksOf(listOf(d, row), head.bits));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (thread.x != 0 || unit >= gPush.end) return;
    const uint copies = countbits(gRows[0]) + countbits(gRows[1]);
    gPush.scratch[2 * unit] = gRows[0], gPush.scratch[2 * unit + 1] = gRows[1];
    sums()[2 * unit] = copies, sums()[2 * unit + 1] = gChunks;
}

groupshared uint2 gCounts[kBlock];
uint2 pairAt(uint* from, uint i, uint end) { return i < end ? uint2(from[2 * i], from[2 * i + 1]) : uint2(0); }

[numthreads(kBlock, 1, 1)]
void copiesBlocks(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint block = gPush.base + group.x;
    gCounts[thread.x] = block < gPush.end ? pairAt(sums(), block * kBlock + thread.x, gPush.head->units) : uint2(0);
    GroupMemoryBarrierWithGroupSync();
    if (thread.x != 0 || block >= gPush.end) return;
    uint2 all = 0;
    for (uint i = 0; i < kBlock; ++i) all += gCounts[i];
    blocks()[2 * block] = all.x, blocks()[2 * block + 1] = all.y;
}
[numthreads(kBlock, 1, 1)]
void copiesStarts(uint3 thread : SV_GroupThreadID) {
    const uint units = gPush.head->units, n = (units + kBlock - 1) / kBlock;
    gCounts[thread.x] = pairAt(blocks(), thread.x, n);
    GroupMemoryBarrierWithGroupSync();
    uint2 all = 0;
    for (uint i = 0; i < thread.x; ++i) all += gCounts[i];
    if (thread.x < n) blocks()[2 * thread.x] = all.x, blocks()[2 * thread.x + 1] = all.y;
    if (thread.x == kBlock - 1) {
        all += gCounts[kBlock - 1];
        before()[2 * units] = all.x, before()[2 * units + 1] = all.y;
        gPush.out[kTurned] = 0;
    }
}
[numthreads(kBlock, 1, 1)]
void copiesBefore(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint block = gPush.base + group.x, unit = block * kBlock + thread.x, units = gPush.head->units;
    gCounts[thread.x] = block < gPush.end ? pairAt(sums(), unit, units) : uint2(0);
    GroupMemoryBarrierWithGroupSync();
    if (block >= gPush.end || unit >= units) return;
    uint2 all = uint2(blocks()[2 * block], blocks()[2 * block + 1]);
    for (uint i = 0; i < thread.x; ++i) all += gCounts[i];
    before()[2 * unit] = all.x, before()[2 * unit + 1] = all.y;
}

groupshared uint gChunksOf[64];
[numthreads(64, 1, 1)]
void copiesWrite(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint unit = gPush.base + group.y * kFold + group.x;
    const uint bit = thread.x % 32, word = thread.x / 32;
    uint2 rows = 0;
    if (unit < gPush.end) rows = uint2(gPush.scratch[2 * unit], gPush.scratch[2 * unit + 1]);
    const bool shows = (rows[word] >> bit & 1u) != 0;
    uint2 list = 0;
    if (shows) {
        const Draw of = drawOfUnit(unit);
        list = listOf(of, (unit - of.firstUnit) * 64 + thread.x);
    }
    const uint its = chunksOf(list, gPush.head->bits);
    gChunksOf[thread.x] = its;
    GroupMemoryBarrierWithGroupSync();
    if (!shows) return;
    uint others = 0;  // the chunks of the unit's copies before it
    for (uint i = 0; i < thread.x; ++i) others += gChunksOf[i];
    const uint rank = countbits(rows[word] & ((1u << bit) - 1u)) + (word != 0 ? countbits(rows.x) : 0);
    const Head head = *gPush.head;
    const Draw d = drawOfUnit(unit);
    const uint row = (unit - d.firstUnit) * 64 + thread.x, place = before()[2 * unit] + rank;
    Place* places = (Place*)(gPush.out + head.placesAt);
    Place start = {};
    bool moves = false, mirrors = false;
    float3 larger;
    drawnFor(d, row, head.steps, larger);
    for (uint s = 0; s < head.steps; ++s) {
        Place p = {};
        p.word = row << 3 | d.bends;
        if (d.which[s * d.whichStride + row] == d.child) {
            const Step t = steps()[d.firstStep + s];
            float4 r[3];
            rowOf(d, s, row, r);
            enlarge(t, larger, r);
            // The mesh's axes and origin, taken through `below`, the row's matrix and the draw's own place.
            float3 at[4];
            for (uint j = 0; j < 4; ++j) {
                const float3 b = float3(t.below[0][j], t.below[1][j], t.below[2][j]);
                const float3 q = float3(dot(r[0].xyz, b), dot(r[1].xyz, b), dot(r[2].xyz, b)) + (j == 3 ? float3(r[0].w, r[1].w, r[2].w) : 0);
                for (uint k = 0; k < 3; ++k) at[j][k] = t.place.turn[k] * q.x + t.place.turn[3 + k] * q.y + t.place.turn[6 + k] * q.z;
            }
            for (uint k = 0; k < 3; ++k) {
                p.turn[k] = at[0][k], p.turn[3 + k] = at[1][k], p.turn[6 + k] = at[2][k];
                p.high[k] = t.place.high[k], p.low[k] = t.place.low[k] + at[3][k];
            }
            if (dot(cross(at[0], at[1]), at[2]) < 0) p.word |= 1, mirrors = true;
        }
        places[s * head.places + place] = p;
        if (s == 0) start = p;
        for (uint k = 0; k < 9; ++k) moves = moves || p.turn[k] != start.turn[k];
        for (uint k = 0; k < 3; ++k) moves = moves || p.high[k] != start.high[k] || p.low[k] != start.low[k];
    }
    if (mirrors) InterlockedOr(gPush.out[kTurned], 1u << d.kind);
    for (uint s = 0; moves && s < head.steps; ++s) places[s * head.places + place].word |= 2;
    if (((d.chunk.looks ^ d.chunk.places) >> kRunFrom) == 0) {  // it has a look of its own, by its place
        const Look look = finishOf(d.look, d.own, d.values, row);
        ((Look*)(gPush.out + head.looksAt))[place] = look;
    }
    if (head.ownStride != 0) {
        uint* own = gPush.out + head.ownAt + place * head.ownStride;
        own[0] = d.chunk.draw;
        for (uint k = 0; k < d.paramCount; ++k) {
            const Param p = params()[d.params + k];
            own[1 + k] = numberOf(d, p, row);
        }
    }
    Chunk* chunks = (Chunk*)(gPush.out + head.chunksAt);
    const uint first = head.firstChunk[d.kind] + before()[2 * unit + 1] - before()[2 * head.firstUnit[d.kind] + 1] + others;
    for (uint c = 0; c < its; ++c) {
        Chunk k = d.chunk;
        k.place = place;
        k.points = formOf(d, row) * d.formWords;
        k.indices = list.x + c * (3u << head.bits);
        k.triangles = min(list.y - (c << head.bits), 1u << head.bits);
        chunks[first + c] = k;
    }
}

void drawOf(uint at, uint corners) { gPush.out[at] = corners, gPush.out[at + 1] = 1, gPush.out[at + 2] = 0, gPush.out[at + 3] = 0; }
// An indirect draw's four words for each kind. Then the same twice more, of which one draws nothing: of a kind of which no copy
// mirrors, so that a raster can leave out the faces turned away, and of one of which some do.
[numthreads(1, 1, 1)]
void copiesArguments() {
    const Head head = *gPush.head;
    for (uint k = 0; k < 4; ++k) {
        const uint chunks = before()[2 * head.firstUnit[k + 1] + 1] - before()[2 * head.firstUnit[k] + 1];
        const uint corners = 3 * (chunks << head.bits);
        const bool turned = (gPush.out[kTurned] >> k & 1u) != 0u;
        drawOf(4 * k, corners), drawOf(kFacing + 4 * k, turned ? 0 : corners), drawOf(kAsking + 4 * k, turned ? corners : 0);
    }
    gPush.out[kShown] = before()[2 * head.units];
}
