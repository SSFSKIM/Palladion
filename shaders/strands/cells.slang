// How much of a body of strands there is where, and which way it lies: the volumes of strands.h.slang's `cells`, and the list of the cells that have some of it.
//
// What is added up in a cell is whole numbers, so that it is the same in whatever order it comes.
import palladion.gpu.push;
#include "make.h.slang"
#include "palladion/light_colour.slang"
struct Push {
    Ask* ask;
    Rows rows;
    BodyHead* head;
    [MayBeNull] uint* sums;       // [cell * kKept]
    [MayBeNull] uint* roots;      // [cell], how many strands grow from there
    uint first, level;
    DescriptorHandle<RWTexture2D<float4>> cells;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
struct ListPush {
    [MayBeNull] BodyHead* head;
    uint* marks;                  // [block of 256 cells], how many active cells come before it; csCounts': how many each level has
    [MayBeNull] uint* list;
    [MayBeNull] Counts* counts;
    [MayBeNull] Ask* ask;
    uint level, room;
    DescriptorHandle<Texture2D<float4>> cells;
};
[[vk::push_constant]] ConstantBuffer<ListPush> gList;

// ---- its box ------------------------------------------------------------------------------------------------------------
// The least and the most of 4096 rows, and the sum of their widths, in their order.
struct Part { float3 least; float width; float3 most; uint count; };
static const uint kEach = 64u;
groupshared Part parts[64];
Part joined(Part a, Part b) {
    if (a.count == 0u) return b;
    if (b.count == 0u) return a;
    const Part o = { min(a.least, b.least), a.width + b.width, max(a.most, b.most), a.count + b.count };
    return o;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csParts(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint all = g.ask->strands * g.ask->each, from = (gid.x * 64u + lane) * kEach;
    Part p = (Part)0;
    [loop] for (uint k = 0; k < kEach && from + k < all; ++k) {
        float3 at;
        if (!placed(g.rows, from + k, at)) continue;
        const Part one = { at, widthOf(g.rows, g.ask, from + k), at, 1u };
        p = joined(p, one);
    }
    parts[lane] = p;
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u) return;
    Part sum = parts[0];
    [loop] for (uint k = 1; k < 64u; ++k) sum = joined(sum, parts[k]);
    ((Part*)g.sums)[gid.x] = sum;
}
// The cube: its cells as large as the longest side asks.
[shader("compute")]
[numthreads(1, 1, 1)]
void csHead() {
    const uint all = g.ask->strands * g.ask->each, groups = min((all + 64u * kEach - 1u) / (64u * kEach), 65536u);
    Part p = (Part)0;
    [loop] for (uint k = 0; k < groups; ++k) p = joined(p, ((Part*)g.sums)[k]);
    const float3 size = p.most - p.least;
    BodyHead h = (BodyHead)0;
    const float longest = max(size.x, max(size.y, size.z));
    h.cell = longest > 0.0 ? longest / float(kGrid - 6u) : 1.0;
    // A side of less than half the longest has cells as much lower, so that it is half as many of them high; to an eighth.
    h.per = clamp(0.5 * longest / max(size, 1e-6 * longest), 1.0, 8.0);
    h.from = 0.5 * (p.least + p.most) - 0.5 * float(kGrid) * h.cell / h.per;
    // What strands have reaches a cell and a half past them, and what is solid as deep as that is counted.
    const float past = g.rows.ground != nullptr ? 5.0 : 1.5;
    h.least = max((p.least - h.from) / h.cell * h.per - past, 0.0), h.most = min((p.most - h.from) / h.cell * h.per + past, float(kGrid));
    h.room = g.ask->room, h.strands = g.ask->strands, h.each = g.ask->each, h.width = p.width / float(max(p.count, 1u));
    h.groups = uint3(0u, 1u, 1u);
    *g.head = h;
}

// ---- what is in them ------------------------------------------------------------------------------------------------------
// Of strands: how much by its ways (6), that times their colour (3) and times the way to their tips (3); of what is solid: how much (1), that times
// the way out of it (3) and times its colour (3).
static const uint kKept = 19u, kSolidAt = 12u;
static const float kUnit = 65536.0;
uint indexOf(uint3 cell) { return cell.x + kGrid * (cell.y + kGrid * cell.z); }
void add(uint at, float x) { const int n = int(round(x * kUnit)); if (n != 0) InterlockedAdd(g.sums[at], uint(n)); }

float3 decoded(float3 c) { return select(c <= 0.04045, c / 12.92, pow((max(c, 0.04045) + 0.055) / 1.055, 2.4)); }
// A strand's colour between two rows, as light has it.
float3 colourAt(uint a, uint b, float share) {
    float3 c = g.ask->base;
    if (g.rows.colors != nullptr) {
        float3 x = lerp(threeOf(g.rows.colors, a), threeOf(g.rows.colors, b), share);
        if (!numbers(x)) x = 0.0;
        c *= max(g.ask->colored != 0u ? decoded(saturate(x)) : x, 0.0);
    }
    return saturate(toLight(c));
}
// Each straight piece in parts of half a cell, by how near a part's middle is to the eight cells about it.
[shader("compute")]
[numthreads(64, 1, 1)]
void csStrands(uint3 t : SV_DispatchThreadID) {
    const uint pieces = g.ask->each - 1u, i = t.x + g.first;
    if (i >= g.ask->strands * pieces) return;
    const uint a = i / pieces * g.ask->each + i % pieces, b = a + 1u;
    float3 from, to;
    if (!placed(g.rows, a, from) || !placed(g.rows, b, to)) return;
    const BodyHead h = *g.head;
    const float3 whole = (to - from) / h.cell;
    const float long_ = length(whole);
    if (!(long_ > 0.0)) return;
    const float3 way = whole / long_;
    from = (from - h.from) / h.cell * h.per, to = (to - h.from) / h.cell * h.per;
    const float3 u = to - from;
    const float size = length(u), each = long_ * h.per.x * h.per.y * h.per.z;
    const float2 wide = float2(widthOf(g.rows, g.ask, a), widthOf(g.rows, g.ask, b)) / h.cell;
    const uint parts = clamp(uint(ceil(2.0 * size)), 1u, 4u * kGrid);
    [loop] for (uint j = 0; j < parts; ++j) {
        const float f = (float(j) + 0.5) / float(parts);
        const float much = lerp(wide.x, wide.y, f) * each / float(parts);  // to a cell's space
        const float3 colour = colourAt(a, b, f), at = from + u * f - 0.5, low = floor(at), in = at - low;
        const float v[kSolidAt] = { way.x * way.x, way.y * way.y, way.z * way.z, way.x * way.y, way.x * way.z, way.y * way.z, colour.x, colour.y, colour.z, way.x, way.y, way.z };
        [loop] for (uint c = 0; c < 8u; ++c) {
            const uint3 up = uint3(c, c >> 1, c >> 2) & 1u, cell = uint3(int3(low)) + up;
            if (any(cell >= kGrid)) continue;
            const float3 w = select(up != 0u, in, 1.0 - in);
            const float share = much * w.x * w.y * w.z;
            const uint into = indexOf(cell) * kKept;
            [loop] for (uint n = 0; n < kSolidAt; ++n) add(into + n, v[n] * share);
        }
    }
}

// What strands grow from: a column under each root, so wide that all of a cell's fill its face.
bool rootOf(uint strand, out float3 at, out float3 out_, out float deep) {
    const uint row = strand * g.ask->each;
    float3 p;
    at = 0.0, out_ = 0.0, deep = 0.0;
    if (!placed(g.rows, row, p)) return false;
    const float3 n = threeOf(g.rows.ground, row);
    if (!numbers(n)) return false;
    const float size = length(n);
    if (!(size > 0.0)) return false;
    const Going up = goingOf(g.head->per, n / size);
    at = (p - g.head->from) / g.head->cell * g.head->per, out_ = n / size, deep = size / g.head->cell * up.many;
    return true;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csRoots(uint3 t : SV_DispatchThreadID) {
    const uint s = t.x + g.first;
    float3 at, n;
    float deep;
    if (s >= g.ask->strands || !rootOf(s, at, n, deep)) return;
    const uint3 cell = uint3(clamp(at, 0.0, float(kGrid) - 0.5));
    InterlockedAdd(g.roots[indexOf(cell)], 1u);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csGround(uint3 t : SV_DispatchThreadID) {
    const uint s = t.x + g.first;
    float3 at, n;
    float deep;
    if (s >= g.ask->strands || !rootOf(s, at, n, deep)) return;
    // A face that leans passes through more cells for its size. What is thin still lets nothing through: it is a cell and a half thick about its middle; what isn't
    // begins half a cell under its face, so that light passes along that. A fifth more than fills it, for roots don't stand evenly.
    const float reach = min(deep, 4.0), thick = max(reach - 1.0, 1.5), from = 0.5 * (reach - thick);
    const Going up = goingOf(g.head->per, n);
    const float share = 1.2 / (float(g.roots[indexOf(uint3(clamp(at, 0.0, float(kGrid) - 0.5)))]) * dot(abs(n) / g.head->per, 1.0) * up.many);
    const uint row = s * g.ask->each, steps = 6u;
    const float3 colour = colourAt(row, row, 0.0);
    const float much = share * thick / float(steps);
    const float v[7] = { 1.0, n.x, n.y, n.z, colour.x, colour.y, colour.z };
    [loop] for (uint k = 0; k < steps; ++k) {
        const float3 p = at - up.on * (from + thick * (float(k) + 0.5) / float(steps)) - 0.5, low = floor(p), in = p - low;
        [loop] for (uint c = 0; c < 8u; ++c) {
            const uint3 up = uint3(c, c >> 1, c >> 2) & 1u, cell = uint3(int3(low)) + up;
            if (any(cell >= kGrid)) continue;
            const float3 w = select(up != 0u, in, 1.0 - in);
            const uint into = indexOf(cell) * kKept + kSolidAt;
            [loop] for (uint m = 0; m < 7u; ++m) add(into + m, v[m] * much * w.x * w.y * w.z);
        }
    }
}

// The volumes, at g.level: of strands the mean over the cells in one, and of what is solid as much as hides what that hides of a cell.
[shader("compute")]
[numthreads(4, 4, 4)]
void csVolumes(uint3 t : SV_DispatchThreadID) {
    const uint side = sideOf(g.level), each = 1u << g.level;
    if (any(t >= side)) return;
    float v[kKept];
    [ForceUnroll] for (uint n = 0; n < kKept; ++n) v[n] = 0.0;
    float full = 0.0;
    [loop] for (uint c = 0; c < each * each * each; ++c) {
        const uint3 cell = t * each + uint3(c % each, c / each % each, c / (each * each));
        const uint from = indexOf(cell) * kKept;
        [loop] for (uint n = 0; n < kKept; ++n) v[n] += float(int(g.sums[from + n])) / kUnit;
        full += saturate(float(int(g.sums[from + kSolidAt])) / kUnit);
    }
    const float over = 1.0 / float(each * each * each), length_ = float(each);
    [ForceUnroll] for (uint n = 0; n < kSolidAt; ++n) v[n] *= over;
    const float solid = min(-log(max(1.0 - full * over, exp(-kSolid * length_))) / length_, kSolid), by = 1.0 / max(v[kSolidAt], 1e-6);
    const float3 n = float3(v[13], v[14], v[15]) * by, colour = float3(v[16], v[17], v[18]) * by * solid;
    g.cells[texelOf(t, CELLS_ALONG, g.level, true)] = float4(v[0], v[1], v[2], solid);
    g.cells[texelOf(t, CELLS_ACROSS, g.level, true)] = float4(v[3], v[4], v[5], 0.0);
    g.cells[texelOf(t, CELLS_COLOR, g.level, true)] = float4(v[6], v[7], v[8], 0.0);
    g.cells[texelOf(t, CELLS_TIPS, g.level, true)] = float4(v[9], v[10], v[11], 0.0);
    g.cells[texelOf(t, CELLS_FACES, g.level, true)] = float4(n, 0.0);
    g.cells[texelOf(t, CELLS_SKIN, g.level, true)] = float4(colour, 0.0);
}

// ---- which of them are asked ------------------------------------------------------------------------------------------------
// Those with strands in them or beside them, by blocks of 8 by 8 by 4 cells.
uint blocksOf(uint level) { const uint side = sideOf(level); return (side + 7u) / 8u; }
bool activeAt(uint3 cell, uint level) {
    const int side = int(sideOf(level));
    if (any(cell >= uint(side))) return false;
    [loop] for (int c = 0; c < 27; ++c) {
        const int3 at = int3(cell) + int3(c % 3, c / 3 % 3, c / 9) - 1;
        if (any(at < 0) || any(at >= side)) continue;
        const float3 a = gList.cells.Load(int3(texelOf(uint3(at), CELLS_ALONG, level, true), 0)).xyz;
        if (a.x + a.y + a.z > 1e-4) return true;
    }
    return false;
}
groupshared uint flags[256];
uint before(uint lane) {  // of them, how many come before this one's
    uint sum = 0u;
    [loop] for (uint k = 0; k < lane; ++k) sum += flags[k];
    return sum;
}
[shader("compute")]
[numthreads(8, 8, 4)]
void csMark(uint3 t : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    flags[lane] = activeAt(t, gList.level) ? 1u : 0u;
    GroupMemoryBarrierWithGroupSync();
    if (lane != 255u) return;
    const uint n = blocksOf(gList.level);
    gList.marks[gid.x + n * (gid.y + n * gid.z)] = before(255u) + flags[255];
}
[shader("compute")]
[numthreads(8, 8, 4)]
void csList(uint3 t : SV_DispatchThreadID, uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    flags[lane] = activeAt(t, gList.level) ? 1u : 0u;
    GroupMemoryBarrierWithGroupSync();
    if (flags[lane] == 0u) return;
    const uint n = blocksOf(gList.level), at = gList.marks[gid.x + n * (gid.y + n * gid.z)] + before(lane);
    if (at < gList.room) gList.list[at] = t.x | t.y << 8 | t.z << 16;
}
// How many there are.
[shader("compute")]
[numthreads(1, 1, 1)]
void csCounts() {
    const uint active = gList.marks[0], entries = gList.counts->entries, room = gList.ask->room;
    const bool fits = active <= room && entries <= gList.ask->entries && gList.counts->wide <= kMostWide;
    gList.counts->active = active, gList.counts->room = room, gList.counts->entriesRoom = gList.ask->entries;
    [ForceUnroll] for (uint k = 0; k < kLevels; ++k) gList.counts->cells[k] = fits ? gList.marks[k] : 0u;
    gList.head->active = fits ? active : 0u;
    gList.head->groups = uint3(fits ? (active + 63u) / 64u : 0u, 1u, 1u);
}
