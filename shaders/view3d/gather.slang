//! targets spirv
// The light that comes to a view's places other than from their lamps (arrived.slang), by a few rays each that go out to the nearest
// thing on their way: what that sends, lit as the view has it where the view shows it and by rays of its own elsewhere, all that comes
// to it from further things as the build has measured it (sentOn); and past all things the sky. Two passes:
//
//   csGather  a place in each cell of n x n pixels sends its rays: some by the cosine, some along its own lobe. Each counts for both by
//             how likely the two together were to take it, so that the matte part has the lobe's too and a bright spot in one is no dot.
//   csJoin    and takes what those about it have found, as far as they stand for it
//
// Of a view whose light is known at most places from elsewhere (engine.arrived_kept) the first asks the others alone, by a list, and the
// second leaves the known ones as they are: these too lend theirs.
//
// nearBy is all of the first for one place, whoever asks: it knows a place, how many rays, and the numbers that they begin at.
#define SENDS_ONLY
#include "mirror.slang"
#include "arrived.slang"
#include "../kept/asked_arrived.slang"

struct Asker {
    Scattering s;
    Lobe lobe;
    Mirrors m;
    float3x3 axes;
    Start from;
    uint moment;    // of the shutter; 0: each ray has its own
    float lobed;    // how likely a ray goes along the lobe
};
// The place of a view's surface `f`, about its smooth normal.
Asker askerOf(uint2 p, Surface f) {
    Asker o;
    Look d;
    bool leans, alone;
    float open;
    o.s = scatteringOf(camera(), nullptr, f, int2(p), d, leans, open, alone);
    o.s.normal = f.normal, o.s.nv = viewCosine(o.s.normal, o.s.toEye);
    o.lobe = lobeOf(o.s);
    o.m = mirrorsOf(o.s, f.flat), o.axes = o.m.axes;
    const uint thing = drawOf(SHADED, f.triangle);
    o.from = startOf(*camera(), float2(p) + f.place, f, f.normal, g.frame->begins == 0u ? 0.0 : asfloat(words()[g.frame->begins + thing]));
    o.moment = g.frame->moves != 0u && (words()[g.frame->moves + (thing >> 5)] >> (thing & 31u) & 1u) != 0u ? g.frame->alone : 0u;
    // A lobe that is narrower has rays of its own in the frame.
    const float mirrors = dot(o.lobe.reflected * o.lobe.bounces, float3(1)), share = mirrors / max(mirrors + dot(o.lobe.matte, float3(1)), 1e-6);
    o.lobed = o.s.width >= .8 * kArrivedGlossy ? clamp(share, .2, .8) : 0.0;
    return o;
}

// What `count` rays of a place find. `first`: the number of its first one in a row in which 2^k of them from a multiple of that on lie evenly;
// `seed`: which row.
Arrived nearBy(Asker v, uint count, uint first, uint seed) {
    const GlintLight c = *(GlintLight*)sky(), seen = glinting();
    float3 matte = 0.0, gloss = 0.0, way[kArrivedWays];
    float ways = 0.0, mirrors = 0.0, close = 0.0, all[kArrivedWays];
    for (uint k = 0u; k < kArrivedWays; ++k) way[k] = 0.0, all[k] = 0.0;
    for (uint i = 0u; i < count; ++i) {
        Numbers u = { first + i, seed, 0u };
        const uint moment = v.moment != 0u ? v.moment : momentOf((first + i) * 5u);
        float2 a = u.next();
        const float2 place = u.next() - .5;
        float3 to, share;
        float density = 0.0;
        const bool lobed = a.x < v.lobed;
        a.x = lobed ? a.x / v.lobed : (a.x - v.lobed) / (1.0 - v.lobed);
        if (lobed) {
            if (!wayOf(v.m, v.s, a, to, share, density)) continue;
        } else {
            const float r = sqrt(a.x), turn = 6.28318531 * a.y;
            to = above(normalize(mul(float3(r * cos(turn), r * sin(turn), sqrt(max(1.0 - a.x, 1e-6))), v.axes)), v.from.flat);
            share = v.lobed > 0.0 ? shareOf(v.m, v.s, to, density) : 0.0;
        }
        const float cosine = max(dot(to, v.s.normal), 0.0) / 3.14159265, by = 1.0 / max((1.0 - v.lobed) * max(cosine, .01) + v.lobed * density, 1e-6);
        const float3 from = v.from.start(place);
        const float wide = lobed ? v.s.width : .5;
        const Hit h = hitOf(from, to, moment, wide);
        float3 sent = c.fill.rgb * h.fill, tint;
        if (h.far < 1e6) sent += sentBy(h, from, to, wide, 1.0, moment, u, tint);
        // What a way that got out stands for: the more of them there are the less of the sky each.
        const float part = sqrt(by / (3.14159265 * float(count)));
        const float3 light = sent + skyBy(seen.picture, c.overhead.rgb, c.horizon.rgb, c.ground.rgb, to, part) * h.through;
        matte += light * (cosine * by), ways += cosine * by, close += cosine * by / clamp(h.far, 1e-4, 1e9);
        const uint k = arrivedCell(mul(v.axes, to));
        way[k] += light * by, all[k] += by;
        if (v.lobed <= 0.0) continue;
        const float mirrored = dot(share, float3(1.0 / 3.0)) * density * by;
        gloss += (sent + skyAlong(seen, to, part, 1.0) * h.through) * mirrored, mirrors += mirrored;
    }
    Arrived o;
    o.matte = matte / max(ways, 1e-9), o.close = close / max(ways, 1e-9);
    const Along lobe = alongLobe(float3(0, 0, 1), mul(v.axes, v.s.toEye), v.s.width);
    o.gloss = mirrors > 0.0 ? gloss / mirrors : o.matte, o.lobe = mirrors > 0.0 ? float4(lobe.way, lobe.sharp) : float4(0, 0, 1, -1);
    for (uint k = 0u; k < kArrivedWays; ++k) o.way[k] = all[k] > 0.0 ? way[k] / all[k] : o.matte;
    return o;
}

// ---- the passes ---------------------------------------------------------------------------------------------------------------------
Surfaces surfaces() {
    const Surfaces o = { table()->others, table()->k, table()->s, table()->more };
    return o;
}
uint placeIn(uint2 cell) { return arrivedPlace(table()->k, table()->s, size(), g.frame->grid, cell); }
uint* wordsOf(uint* all, uint2 cell) { return all + kArrivedWords * (cell.y * places().x + cell.x); }
Arrived kept(uint* all, uint2 cell, out uint pixel) {
    uint w[kArrivedWords];
    uint* from = wordsOf(all, cell);
    for (uint k = 0u; k < kArrivedWords; ++k) w[k] = from[k];
    pixel = arrivedPixel(w[3]);
    return unpackArrived(w);
}
void keepAt(uint* all, uint2 cell, Arrived a, uint pixel) {
    uint w[kArrivedWords];
    packArrived(a, pixel, w);
    uint* to = wordsOf(all, cell);
    for (uint k = 0u; k < kArrivedWords; ++k) to[k] = w[k];
}
int2 pixelIn(uint2 cell, uint pixel) { return int2(cell * g.frame->grid + uint2((pixel - 1u) % g.frame->grid, (pixel - 1u) / g.frame->grid)); }
// A frame's cells in so many dispatches one after another, by rows, `pass` which: no one of them holds the card for long.
static const uint kBands = 4u;

void gatherAt(uint2 cell) {
    const uint pixel = placeIn(cell);
    if (pixel == 0u) {
        wordsOf((uint*)g.rays, cell)[3] = 0u;
        return;
    }
    const uint2 p = uint2(pixelIn(cell, pixel));
    const uint count = g.frame->first, turn = spreadBits(cell.x) | spreadBits(cell.y) << 1;
    keepAt((uint*)g.rays, cell, nearBy(askerOf(p, surfaceAt(surfaces(), int2(p), 0u)), count, turn * count, seedOf(g.frame->set, 0x6a09u)), pixel);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csGather(uint3 id : SV_DispatchThreadID) {
    const uint2 cell = id.xy + uint2(0u, g.pass * ((places().y + 7u) / 8u + kBands - 1u) / kBands * 8u);
    if (all(cell < places())) gatherAt(cell);
}
ArrivedAsked asked() {
    const ArrivedAsked o = { g.tiles, (places() + 7u) / 8u };
    return o;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csGatherAsked(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    const ArrivedAsked of = asked();
    const uint2 cell = of.tile(group.x) * 8u + lane.xy;
    if (all(cell < places()) && of.here(cell)) gatherAt(cell);
}

// At what sum of how far apart they are, against what is near, and how differently they face one says nothing of another; and how many
// cells to each side are asked.
static const float kSaysNothing = .4;
static const int kAsks = 2;
// What a cell has found, or `goes`: what is known of it from elsewhere.
uint* foundAt(uint2 cell, bool goes) { return goes && !asked().here(cell) ? (uint*)g.kept : (uint*)g.rays; }
void joinAt(uint2 cell, bool goes) {
    uint* from = foundAt(cell, goes);
    uint* to = (uint*)g.more;
    uint pixel;
    const Arrived mine = kept(from, cell, pixel);
    if (pixel == 0u) {
        wordsOf(to, cell)[3] = 0u;
        return;
    }
    const int2 p = pixelIn(cell, pixel);
    const Surface f = surfaceAt(surfaces(), p, 0u);
    const float3 at = surfacePoint(camera(), p, f);
    const float3x3 axes = openFrame(f.normal);
    const float4 lobe = float4(mul(mine.lobe.xyz, axes), mine.lobe.w);
    Arrived o = mine;
    float close = 0.0, some = 0.0, sum = 1.0, shines = mine.lobe.w >= 0.0 ? 1.0 : 0.0;
    // How close things are is what these few rays know least: one that has met none near would take what it is told for its own.
    for (int y = -kAsks; y <= kAsks; ++y)
        for (int x = -kAsks; x <= kAsks; ++x) {
            const int2 q = int2(cell) + int2(x, y);
            if (any(q < 0) || any(q >= int2(places())) || arrivedPixel(wordsOf(foundAt(uint2(q), goes), uint2(q))[3]) == 0u) continue;
            close += f16tof32(wordsOf(foundAt(uint2(q), goes), uint2(q))[2] & 65535u), some += 1.0;
        }
    o.close = close / some;
    for (int y = -kAsks; y <= kAsks; ++y)
        for (int x = -kAsks; x <= kAsks; ++x) {
            const int2 q = int2(cell) + int2(x, y);
            if (all(int2(x, y) == 0) || any(q < 0) || any(q >= int2(places()))) continue;
            uint which;
            const Arrived a = kept(foundAt(uint2(q), goes), uint2(q), which);
            if (which == 0u) continue;
            const int2 there = pixelIn(uint2(q), which);
            const Surface other = surfaceAt(surfaces(), there, 0u);
            Arrived near = a;
            near.close = max(a.close, o.close);
            const float by = standsFor(near, surfacePoint(camera(), there, other) - at, f.normal, other.normal, kSaysNothing);
            if (by <= 0.0) continue;
            sum += by, o.matte += by * matteAt(a, other.normal, f.normal);
            if (mine.lobe.w >= 0.0 && a.lobe.w >= 0.0) shines += by, o.gloss += by * glossAt(a, other.normal, lobe);
            const float3x3 back = mul(openFrame(other.normal), transpose(axes));
            for (uint k = 0u; k < kArrivedWays; ++k) {
                const float3 along = mul(back, cellWay(k));
                o.way[k] += by * a.way[arrivedCell(normalize(float3(along.xy, max(along.z, 1e-3))))];
            }
        }
    o.matte /= sum, o.gloss = mine.lobe.w >= 0.0 ? o.gloss / shines : o.matte;
    for (uint k = 0u; k < kArrivedWays; ++k) o.way[k] /= sum;
    keepAt(to, cell, o, pixel);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoin(uint3 id : SV_DispatchThreadID) {
    if (all(id.xy < places())) joinAt(id.xy, false);
}
// `pass`: 1: what was asked is left as it was found.
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoinAsked(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= places())) return;
    const bool here = asked().here(id.xy);
    if (here && g.pass == 0u) return joinAt(id.xy, true);
    uint* from = wordsOf(foundAt(id.xy, true), id.xy);
    uint* to = wordsOf((uint*)g.more, id.xy);
    for (uint k = 0u; k < kArrivedWords; ++k) to[k] = from[k];
}

// ---- for a view's pixels ------------------------------------------------------------------------------------------------------------
// What each surface of a pixel has of the places about it, by its own normal and eye: two words, `matte` and `gloss` (packRadiance), of
// the pixels' first surfaces by rows and then of the others by Surface::index. One that no place stands for, an edge's or a thin thing's,
// sends rays of its own.
static const uint kOwnRays = 16u;
groupshared uint groupRest;
[shader("compute")]
[numthreads(8, 8, 1)]
void csSeen(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy < size())) {
        const uint2 p = id.xy;
        uint2* to = (uint2*)g.more;
        const uint count = surfaceCount(surfaces(), int2(p)), pixels = size().x * size().y, n = g.frame->grid;
        const float2 middle = (float2(p) - .5 * float(n - 1u)) / float(n);
        const int2 low = int2(floor(middle));
        for (uint k = 0u; k < count; ++k) {
            const Surface f = surfaceAt(surfaces(), int2(p), k);
            if (k != 0u) InterlockedMax(groupRest, f.index + 1u);
            if (k != 0u && f.index >= g.frame->room) break;
            const uint into = k == 0u ? p.y * size().x + p.x : pixels + f.index;
            if (!f.lit) {
                to[into] = 0u;
                continue;
            }
            Look d;
            bool leans, alone;
            float open;
            const Scattering s = scatteringOf(camera(), nullptr, f, int2(p), d, leans, open, alone);
            const Along lobe = alongLobe(s.normal, s.toEye, s.width);
            const float3 here = surfacePoint(camera(), int2(p), f);
            float3 matte = 0.0, gloss = 0.0;
            float sum = 0.0;
            // Of the four cells about it, and where none of these stands for it of the ring about them.
            for (int i = 0; i < 16; ++i) {
                static const int kTurn[16] = { 5, 6, 9, 10, 1, 2, 4, 7, 8, 11, 13, 14, 0, 3, 12, 15 };
                if (i == 4 && sum > 1e-3) break;
                const int2 q = low - 1 + int2(kTurn[i] % 4, kTurn[i] / 4);
                if (any(q < 0) || any(q >= int2(places()))) continue;
                uint pixel;
                const Arrived a = kept((uint*)g.rays, uint2(q), pixel);
                if (pixel == 0u) continue;
                const int2 there = pixelIn(uint2(q), pixel);
                const Surface other = surfaceAt(surfaces(), there, 0u);
                const float2 part = saturate(1.0 - abs(middle - float2(q)));
                const float by = max(part.x * part.y, 1e-3) * standsFor(a, surfacePoint(camera(), there, other) - here, f.normal, other.normal, kSaysNothing);
                if (by <= 0.0) continue;
                sum += by, matte += by * matteAt(a, other.normal, s.normal), gloss += by * glossAt(a, other.normal, float4(lobe.way, lobe.sharp));
            }
            if (sum <= 1e-4) {
                const uint turn = spreadBits(p.x) | spreadBits(p.y) << 1;
                const Arrived a = nearBy(askerOf(p, f), kOwnRays, turn * kOwnRays, seedOf(g.frame->set, 0xbb67u));
                matte = matteAt(a, f.normal, s.normal), gloss = glossAt(a, f.normal, float4(lobe.way, lobe.sharp)), sum = 1.0;
            }
            to[into] = uint2(packRadiance(matte / sum), packRadiance(gloss / sum));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.own[0], groupRest);
}
