// Which copies of flat pictures a frame shows, how each is drawn, in what order, and where it is within the shutter (cpp's
// crowd.h). Its passes: crowdKeys, 64 rows of one draw a group; crowdRoom, crowdCuts, crowdBegins and crowdPieces, which cut the large ones; the sort
// (crowd_sort.slang); crowdWrite, 64 copies a group; crowdArguments.
#include "scene_types.slang"
#include "crowd.h.slang"
#include "row_stands.h.slang"
static const uint kFold = 32768;  // workgroups along x
static const uint kNoOwn = 0xFFFFFFFFu;

struct Push {
    CrowdHead* head;
    CrowdPose* poses;   // of the draws, draw after draw
    CrowdDraw* draws;
    CrowdPair* pairs;   // the rows', and then of the pieces
    float* copies;      // crowdStride words each, in the order of the pairs
    uint2* pieces;      // each one's row and its square (cellWord)
    uint* ranks;        // of each row that is seen, which of them it is,
    uint* seen;         // and of each of those a place in `copies` that has it
    uint* taken;        // of each unit a bit for each row: it is opaque and in the list, and the view leaves it out
    uint2* cuts;        // of each unit, in x, how many pieces its rows are cut into, and then where they begin; of each row, in y, how many it is
    uint base, end;
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
CrowdDraw* draws() { return gPush.draws; }
CrowdFound* found() { return crowdFound(gPush.head); }

uint drawOfUnit(uint unit) {
    uint d = 0;
    for (uint n = gPush.head->draws; n > 1;) {
        const uint half = n / 2;
        if (draws()[d + half].firstUnit <= unit) { d += half; n -= half; }
        else n = half;
    }
    return d;
}

Stands stands(CrowdDraw d, uint row, uint step) { return standsAt(d.matrices + step * d.matrixStride, row); }
// The slice in which it leaps to another place, which begins with the step before that; 0: none.
uint leapOf(CrowdDraw d, uint row) {
    if (d.fourths == 0) return 0;
    const Stands s = stands(d, row, 1);
    const CrowdPose p = gPush.poses[d.firstPose];
    const float size = max(max(length(s.x), length(s.y)), length(s.z)) * max(length(p.across.xyz), length(p.up.xyz));
    return leapsAfter(stands(d, row, 0).at, s.at, stands(d, row, 2).at, size);
}
// The rows are known at steps that each stand in the middle of their share of the shutter. `leap`: leapOf's.
Leaf leafOf(CrowdDraw d, uint row, uint pose, uint leap) {
    CrowdHead* head = gPush.head;
    Stands s = stands(d, row, 0);
    if (d.rowSteps > 1) {
        const float when = float(pose) / float(max(head->poses - 1, 1u));
        const float at = d.fourths != 0 ? 4.0 * when - 1.0 : when * float(d.rowSteps) - 0.5;
        const uint k = uint(clamp(floor(at), 0.0, float(d.rowSteps - 2)));
        // Before the first step and after the last it goes on as between the two that no leap parts.
        const uint from = leap == 1 && at < 0.0 ? 1 : leap == 2 && at > 2.0 ? 0 : k;
        s = between(stands(d, row, from), stands(d, row, from + 1), at - float(from));
        if (from != k) s.at += stands(d, row, 0).at + stands(d, row, 2).at - 2.0 * stands(d, row, 1).at;
    }
    const CrowdPose p = gPush.poses[d.firstPose + pose];
    float3 v[3];
    const float3 from[3] = {p.corner.xyz, p.across.xyz, p.up.xyz};
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const float3 q = s.x * from[k].x + s.y * from[k].y + s.z * from[k].z + (k == 0 ? s.at : 0.0);
        v[k] = float3(dot(p.over[0].xyz, q), dot(p.over[1].xyz, q), dot(p.over[2].xyz, q)) + (k == 0 ? float3(p.over[0].w, p.over[1].w, p.over[2].w) : 0.0);
    }
    Leaf l;
    l.corner = v[0], l.across = v[1], l.up = v[2];
    return l;
}
bool thereAlways(CrowdDraw d, uint row) {
    for (uint s = 0; s < d.rowSteps; ++s)
        if (d.which[s * d.whichStride + row] != d.child) return false;
    return true;
}
// copies.slang's `looked`, and what it finds: colours are light, but where an image is worn, whose colours are turned with them.
bool lookOf(CrowdDraw d, uint flags, uint row, out Look look) {
    look = {};
    look.base = d.base, look.emission = d.emission, look.params = d.params;
    bool all = true;
    float shows = 1;
    for (uint k = 0; k < 5; ++k)
        for (uint j = 0; d.own[k] != kNoOwn && j < (k % 3 == 0 ? 3 : 1); ++j) {
            const float v = d.values[d.own[k] + (k % 3 == 0 ? 3 * row + j : row)];
            all = all && (asuint(v) & 0x7F800000u) != 0x7F800000u;
            if (k == 0) look.base[j] = v;
            else if (k == 1) look.params.x = v;
            else if (k == 2) look.emission.w = v;
            else if (k == 3) look.emission[j] = v;
            else shows = saturate(v);
        }
    look.base.w *= shows;
    if ((flags & kFlagDisplay) == 0) {
        if (d.own[0] != kNoOwn && !lookTurnsAtPixel(flags)) look.base.rgb = toLight(look.base.rgb);
        if (d.own[3] != kNoOwn && !emissionTurnsAtPixel(flags)) look.emission.rgb = toLight(look.emission.rgb);
    }
    return all;
}
float2 onto(float3 p) { return crowdOnto(gPush.head, p); }
static const uint kPiece = 0x80000000u;  // of a pair's row: before the pieces are known, that it is to be cut; and then the number of one
static const uint kCoarseKey = 1u << 30, kOpaqueKey = 2u << 30;
uint keyOf(float distance, bool coarse) { return (coarse ? kCoarseKey : 0) | asuint(distance) >> 1 & 0x3FFFFFFFu; }

groupshared uint gTaken[2];
[numthreads(64, 1, 1)]
void crowdKeys(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    if (thread.x < 2) gTaken[thread.x] = 0;
    GroupMemoryBarrierWithGroupSync();
    keyOfRow(group, thread);
    GroupMemoryBarrierWithGroupSync();
    const uint unit = gPush.base + group.y * kFold + group.x;
    if (thread.x < 2 && unit < gPush.end) gPush.taken[2 * unit + thread.x] = gTaken[thread.x];
}
void keyOfRow(uint3 group, uint3 thread) {
    const uint unit = gPush.base + group.y * kFold + group.x;
    if (unit >= gPush.end) return;
    CrowdPair* to = gPush.pairs + 64 * unit + thread.x;
    to->key = kCrowdNone, to->row = 64 * unit + thread.x;
    const uint index = drawOfUnit(unit);
    const CrowdDraw d = draws()[index];
    const CrowdWear wear = crowdWears(gPush.head)[index];
    const uint row = (unit - d.firstUnit) * 64 + thread.x;
    if (row >= d.rows || !thereAlways(d, row)) return;
    Look look;
    if (!lookOf(d, wear.flags, row, look)) return;
    const CrowdHead head = *gPush.head;
    const uint leap = leapOf(d, row);
    // Where it is over the whole shutter, and how far what is on it goes.
    float2 lo = 1e30, hi = -1e30, first[4], shift = 0;
    float nearest = 1e30, farthest = -1e30, size = 0, area = 0, longest = 0, deep = 0;
    bool finite = true;
    for (uint k = 0; k < head.poses; ++k) {
        const Leaf l = leafOf(d, row, k, leap);
        float2 at[4];
        for (uint c = 0; c < 4; ++c) {
            const float3 p = l.corner + ((c & 1) != 0 ? l.across : 0.0) + ((c & 2) != 0 ? l.up : 0.0);
            nearest = min(nearest, p.z), farthest = max(farthest, p.z);
            finite = finite && (asuint(p.x + p.y + p.z) & 0x7F800000u) != 0x7F800000u;
            at[c] = onto(p);
            if (k == 0) first[c] = at[c];
            shift = max(shift, abs(at[c] - first[c]));
            lo = min(lo, at[c]), hi = max(hi, at[c]);
        }
        const float2 a = at[1] - at[0], b = at[2] - at[0];
        area = max(area, abs(a.x * b.y - a.y * b.x));  // one may come up from nothing, or be seen from its edge for a moment
        if (k != head.poses / 2) continue;
        size = min(length(a) / max(wear.u.w, 1.0), length(b) / max(wear.v.w, 1.0));
        longest = max(length(a), length(b)), deep = abs(l.across.z) + abs(l.up.z);
    }
    if (!finite) return;
    const bool opaque = (wear.flags & kCrowdOpaque) != 0;
    const bool crosses = nearest <= head.near;  // it reaches behind the camera
    if (crosses) lo = 0.0, hi = float2(head.size), area = float(head.size.x) * float(head.size.y);
    if (!(farthest > head.near) || any(hi < -1.0) || any(lo > float2(head.size) + 1.0)) {
        // It is not in the picture as long as the shutter is open. An opaque one the view leaves out then as well: it has more round the picture, for what
        // comes from there, and one that goes far would be looked for in all of it.
        if (opaque) InterlockedOr(gTaken[thread.x / 32], 1u << thread.x % 32);
        return;
    }
    const Leaf middle = leafOf(d, row, head.poses / 2, leap);
    if ((wear.flags & kCrowdOneSided) != 0) {  // corners that run on as the author's do from its front
        const Stands s = stands(d, row, d.rowSteps / 2);
        const bool turned = ((wear.flags & kCrowdMirrored) != 0) != (dot(cross(s.x, s.y), s.z) < 0.0);
        const float front = -dot(cross(middle.across, middle.up), middle.corner);
        if (!((turned ? -front : front) > 0.0)) return;
    }
    const float most = saturate(look.base.w) * wear.most;
    if (!(most * area > 1e-6)) return;
    const float distance = max(middle.corner.z + 0.5 * (middle.across.z + middle.up.z), head.near);
    if (opaque) {
        // One that lamps light has one light, of its middle; the view has the larger ones, whose places it asks one by one.
        if (crosses || (wear.flags & kFlagDisplay) == 0 && longest > head.largest) return;
        InterlockedOr(gTaken[thread.x / 32], 1u << thread.x % 32);
    }
    // To the coarse layer goes what has nothing finer than its texels, whose edges are none, and what stays about where it is.
    const float finest = wear.soft * size;
    const bool coarse = head.coarse != 0 && !crosses && finest >= float(head.coarse) && max(shift.x, shift.y) <= 2 * finest;
    to->key = opaque ? kOpaqueKey | keyOf(distance, false) : keyOf(distance, coarse);
    uint rank;
    InterlockedAdd(found()->seen, 1u, rank);
    gPush.ranks[to->row] = rank;
    if (opaque) {
        InterlockedAdd(found()->cards, 1u);
        return;
    }
    if (!coarse && most >= 0.5) InterlockedAdd(found()->heavy, 1u);
    if (crosses || longest >= kCrowdCut && deep > kCrowdDeep * distance) {
        to->row |= kPiece;
        const float2 from = max(lo - 1.0, 0.0), until = min(hi + 1.0, float2(head.size));
        for (uint k = 0; k < kCrowdGrids; ++k) {
            const float side = float(crowdCell(k, coarse));
            const float2 n = max(ceil(until / side) - floor(from / side), 0.0);
            if (found()->cells[k] <= head.room) InterlockedAdd(found()->cells[k], uint(min(n.x * n.y, float(head.room + 1))));  // no more is asked than whether there is room
        }
    } else count(coarse);
}
void count(bool coarse) {
    if (coarse) InterlockedAdd(found()->coarse, 1u);
    else InterlockedAdd(found()->fine, 1u);
}

[numthreads(64, 1, 1)]
void crowdRoom(uint3 id : SV_DispatchThreadID) {
    if (id.x < gPush.head->room) gPush.pairs[gPush.head->rows + id.x] = { kCrowdNone, 0u };
}
// Cuts those that are to be cut into their pieces, and says how many those are. Their places go by the rows, and not by which thread comes
// first: of two that are as far away the sort leaves them in the order that they have. So all are counted before any is written. `write`:
// from `at` on.
uint cut<let write : bool>(uint unit, CrowdPair own, uint at) {
    const CrowdHead head = *gPush.head;
    const bool coarse = (own.key & kCoarseKey) != 0;
    const uint grid = crowdGrid(gPush.head);
    const CrowdDraw d = draws()[drawOfUnit(unit)];
    const uint row = own.row - 64 * d.firstUnit, slices = coarse ? 1 : head.slices, last = head.poses - 1, leap = leapOf(d, row);
    const float reach = 0.7 * (coarse ? float(head.coarse) : 1.0), side = float(crowdCell(grid, coarse));
    Swept way[kCrowdPoses - 1];
    float2 lo = 1e30, hi = -1e30;
    for (uint k = 0; k < slices; ++k) {
        way[k] = sweptOver(gPush.head, leafOf(d, row, coarse ? 0 : min(k, last), leap), leafOf(d, row, coarse ? last : min(leap != 0 && k == leap ? k : k + 1, last), leap), reach);
        if (!way[k].any) continue;
        for (uint c = 0; c < 4; ++c) {
            const float2 at = sweptAt(way[k], bool2((c & 1) != 0, (c & 2) != 0));
            lo = min(lo, at), hi = max(hi, at);
        }
    }
    const uint2 from = uint2(max(lo, 0.0) / side), until = uint2(ceil(clamp(hi, 0.0, float2(head.size)) / side));
    // One over the distance goes straight over the picture: at the middle of a square it is known where the copy itself isn't, and
    // below 0 its plane lies beyond all that is far.
    const Leaf middle = leafOf(d, row, head.poses / 2, leap);
    const float3 n = cross(middle.across, middle.up);
    const float by = dot(n, middle.corner);
    uint made = 0;
    for (uint y = from.y; y < until.y; ++y)
        for (uint x = from.x; x < until.x; ++x) {
            const float2 corner = side * float2(x, y);
            bool any = false;
            for (uint k = 0; k < slices; ++k) any = any || reaches(way[k], corner, side);
            if (!any) continue;
            const uint to = at + made++;
            if (!write) continue;
            if (to >= head.room) return made;  // the count before was of no fewer
            float key = max(middle.corner.z + 0.5 * (middle.across.z + middle.up.z), head.near);
            if (by != 0) {
                static const float kLeast = 1e-7;
                const float w = dot(n, float3((corner + 0.5 * side - head.middle) / head.focal, 1)) / by;
                key = w >= kLeast ? 1 / w : (2 - w / kLeast) / kLeast;
            }
            gPush.pieces[to] = uint2(own.row, cellWord(uint2(x, y)));
            gPush.pairs[head.rows + to] = { keyOf(key, coarse), kPiece | to };
            count(coarse);
        }
    return made;
}
bool toCut(uint unit, uint thread, out CrowdPair own) {
    own = { kCrowdNone, 0u };
    if (unit >= gPush.end) return false;
    own = gPush.pairs[64 * unit + thread];
    if (own.key == kCrowdNone || (own.row & kPiece) == 0) return false;
    own.row &= ~kPiece;
    return crowdGrid(gPush.head) != kCrowdGrids;
}
groupshared uint gCuts;
[numthreads(64, 1, 1)]
void crowdCuts(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    if (thread.x == 0) gCuts = 0;
    GroupMemoryBarrierWithGroupSync();
    const uint unit = gPush.base + group.y * kFold + group.x;
    CrowdPair own;
    uint n = 0;
    if (toCut(unit, thread.x, own)) n = cut<false>(unit, own, 0);
    InterlockedAdd(gCuts, n);
    GroupMemoryBarrierWithGroupSync();
    if (unit >= gPush.end) return;
    gPush.cuts[64 * unit + thread.x].y = n;
    if (thread.x == 0) gPush.cuts[unit].x = gCuts;
}
// Where the pieces of each unit begin: after all of those before it.
groupshared uint gUnits[256];
[numthreads(256, 1, 1)]
void crowdBegins(uint3 thread : SV_GroupThreadID) {
    const uint n = gPush.head->units, each = (n + 255) / 256, from = min(thread.x * each, n), until = min(from + each, n);
    uint sum = 0;
    for (uint k = from; k < until; ++k) sum += gPush.cuts[k].x;
    gUnits[thread.x] = sum;
    GroupMemoryBarrierWithGroupSync();
    uint before = 0;
    for (uint t = 0; t < thread.x; ++t) before += gUnits[t];
    if (thread.x == 255) found()->pieces = before + sum;
    for (uint k = from; k < until; ++k) {
        const uint its = gPush.cuts[k].x;
        gPush.cuts[k].x = before, before += its;
    }
}
[numthreads(64, 1, 1)]
void crowdPieces(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint unit = gPush.base + group.y * kFold + group.x;
    if (unit >= gPush.end) return;
    CrowdPair* pair = gPush.pairs + 64 * unit + thread.x;
    if (pair->key == kCrowdNone || (pair->row & kPiece) == 0) return;
    CrowdPair own;
    const bool cuts = toCut(unit, thread.x, own);
    pair->row = own.row;
    if (!cuts) return count((own.key & kCoarseKey) != 0);  // there is room on no grid: it stays whole
    pair->key = kCrowdNone;  // its pieces are in its place
    uint at = gPush.cuts[unit].x;
    for (uint t = 0; t < thread.x; ++t) at += gPush.cuts[64 * unit + t].y;
    cut<true>(unit, own, at);
}

[numthreads(64, 1, 1)]
void crowdWrite(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint i = (gPush.base + group.y * kFold + group.x) * 64 + thread.x, fine = found()->fine;
    if (i >= fine + found()->coarse + found()->cards) return;
    const CrowdHead head = *gPush.head;
    CrowdPair p = gPush.pairs[i];
    uint cell = 0;
    if ((p.row & kPiece) != 0) {
        const uint2 piece = gPush.pieces[p.row & ~kPiece];
        p.row = piece.x, cell = piece.y;
    }
    const uint index = drawOfUnit(p.row / 64);
    const CrowdDraw d = draws()[index];
    const uint flags = crowdWears(gPush.head)[index].flags, row = p.row - 64 * d.firstUnit;
    float* to = gPush.copies + i * crowdStride(head.poses);
    float2 lo = 1e30, hi = -1e30;
    const uint leap = leapOf(d, row);
    Leaf middle = {};
    for (uint k = 0; k < head.poses; ++k) {
        const Leaf l = leafOf(d, row, k, leap);
        if (k == head.poses / 2) middle = l;
        [ForceUnroll] for (uint j = 0; j < 3; ++j) to[9 * k + j] = l.corner[j], to[9 * k + 3 + j] = l.across[j], to[9 * k + 6 + j] = l.up[j];
    }
    Look look;
    lookOf(d, flags, row, look);
    const bool shown = (flags & kFlagDisplay) != 0;
    const float3 tint = shown ? saturate(look.base.rgb) : look.base.rgb, glow = shown ? 0.0 : max(look.emission.rgb, 0.0) * head.exposure;
    const uint rank = gPush.ranks[p.row];
    gPush.seen[rank] = i;  // of its pieces any one: they have all of it but their square
    to = to + 9 * head.poses;
    [ForceUnroll] for (uint j = 0; j < 3; ++j) to[j] = tint[j], to[8 + j] = glow[j];
    to[3] = saturate(look.base.w), to[7] = saturate(look.params.x), to[11] = saturate(look.emission.w);
    ((uint*)to)[4] = index | leap << kCrowdLeaps | (shown ? kCrowdShown : 0), ((uint*)to)[5] = rank, ((uint*)to)[6] = cell;
    if ((flags & kCrowdPainted) != 0) ((uint*)to)[8] = row;
    if (i >= fine) return;
    // How much of the picture its box takes, for the batches.
    for (uint c = 0; c < 4; ++c) {
        const float3 q = middle.corner + ((c & 1) != 0 ? middle.across : 0.0) + ((c & 2) != 0 ? middle.up : 0.0);
        if (q.z <= head.near) { lo = 0.0, hi = float2(head.size); break; }
        lo = min(lo, onto(q)), hi = max(hi, onto(q));
    }
    lo = max(lo, 0.0), hi = min(hi, float2(head.size));
    if (cell != 0) {
        const float wide = float(crowdCell(crowdGrid(gPush.head), false));
        const float2 corner = wide * float2(cellOf(cell));
        lo = max(lo, corner), hi = min(hi, corner + wide);
    }
    const float2 side = max(hi - lo, 0.0);
    InterlockedAdd(found()->area[i * kCrowdBins / fine], min(uint(side.x * side.y / 16), 0xFFFFFFFFu / fine));
}

[numthreads(1, 1, 1)]
void crowdArguments() {
    const CrowdHead head = *gPush.head;
    CrowdFound* f = found();
    const uint fine = f->fine, coarse = f->coarse;
    f->all = uint4(6 * fine, head.slices, 0, 0);
    f->low = uint4(6 * coarse, 1, 0, 0);
    f->drawn = uint4(3 * f->cards, 8, 0, 0);  // vsCards
    f->lit = uint4(min((f->seen + 63) / 64, 1024u), (f->seen + 65535) / 65536, 1, 0);
    const uint all = fine + coarse + f->cards;
    f->asks = uint4(min((all + 63) / 64, 1024u), (all + 65535) / 65536, 1, 0);
    // The nearest that have weight are drawn before all others where there are any. Where all of them together cover the picture
    // several times, those behind are drawn a part at a time, so that what is full by then costs nothing more.
    uint sum = 0;
    for (uint b = 0; b < kCrowdBins; ++b) sum += f->area[b];
    const bool parted = f->heavy != 0, several = float(sum) * 16 > head.dense * float(head.size.x) * float(head.size.y);
    uint begin = 0, bin = 0, so = 0;
    for (uint b = 0; b < kCrowdBatches; ++b) {
        uint end = fine;
        if (several && b + 1 < kCrowdBatches) {
            const uint until = sum >> (kCrowdBatches - 1 - b);  // an eighth, a fourth, a half of the area
            for (; bin < kCrowdBins && so < until; ++bin) so += f->area[bin];
            end = max(begin, (bin * fine + kCrowdBins - 1) / kCrowdBins);
        }
        const bool used = several || b == 0;
        f->first[b] = begin;
        f->behind[b] = uint4(used && parted ? 6 * (end - begin) : 0, head.slices, 0, 0);
        f->shut[b] = uint4(used && parted && several ? 3 : 0, 1, 0, 0);
        begin = used ? end : begin;
    }
    float last = 0.0;
    for (uint k = 0; k < kCrowdLevels; ++k) {
        const uint a = k * coarse / kCrowdLevels, z = (k + 1) * coarse / kCrowdLevels;
        const float from = a < z ? distanceOf(gPush.pairs[fine + a].key) : last;
        last = a < z ? distanceOf(gPush.pairs[fine + z - 1].key) : last;
        f->levels[k] = float2(from, last);
    }
}
