//! targets spirv
// The light that comes to a view's places other than from their lamps (arrived.slang), by some rays each that go out to the nearest
// thing on their way: what leaves that towards the place (leaving.slang); and past all things the sky. Two passes:
//
//   csGather  a place in each cell of n x n pixels sends its rays: some by the cosine, some along its own lobe. Each counts for both by
//             how likely the two together were to take it, so that the matte part has the lobe's too and a bright spot in one is no dot.
//   csJoin    and takes what those about it have found, as far as they stand for it, in three passes that ask further and further off
//
// Of a view whose light is known at most places from elsewhere (engine.arrived_kept) the first asks the others alone, by a list, and the
// second leaves the known ones as they are: these too lend theirs.
//
// nearBy is all of the first for one place, whoever asks: it knows a place, how many rays, and the numbers that they begin at. One who
// asks for a place's rays in parts calls `bring` for each of them and arrivedOf at the end.
#define SENDS_ONLY
#include "mirror.slang"
#include "arrived_join.slang"

struct Asker {
    Scattering s;
    Lobe lobe;
    Mirrors m;
    float3x3 axes;
    Start from;
    uint moment;    // of the shutter; 0: each ray has its own
    float lobed;    // how likely a ray goes along the lobe
    float least;    // nothing counts as nearer: arrived.slang's cellWidth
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
    o.from = startOf(*camera(), float2(p) + f.place, f, f.normal, leastOf(g.frame->begins == 0u ? 0.0 : asfloat(words()[g.frame->begins + thing]), thing));
    o.moment = g.frame->moves != 0u && (words()[g.frame->moves + (thing >> 5)] >> (thing & 31u) & 1u) != 0u ? g.frame->alone : 0u;
    // A lobe that is narrower has rays of its own in the frame.
    const float mirrors = dot(o.lobe.reflected * o.lobe.bounces, float3(1)), share = mirrors / max(mirrors + dot(o.lobe.matte, float3(1)), 1e-6);
    o.least = cellWidth(camera(), g.frame->grid, f.depth);
    o.lobed = o.s.width >= .8 * kArrivedGlossy ? clamp(share, .2, .8) : 0.0;
    return o;
}

// What a place's rays have brought, in sums, so that they may be asked in several goes.
struct Brought {
    float3 matte, gloss, way[kArrivedWays];
    float ways, mirrors, close, all[kArrivedWays];  // what each of these is to be divided by; and `close` over `ways`: one over how far off things stand
};
Brought noneBrought() { return (Brought)0; }
// `count` more rays of the `total` that a place will have. `first`: the number of the first of these in a row in which 2^k of them from
// a multiple of that on lie evenly; `seed`: which row. The same place, numbers and total are the same rays, whichever view or frame asks.
void bring(inout Brought o, Asker v, uint count, uint first, uint seed, uint total) {
    const GlintLight c = *(GlintLight*)sky(), seen = glinting();
    const float least = leastFor(total);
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
        float3 from = v.from.start(place);
        const Hit h = hitPast(from, to, moment, lobed ? v.s.width : .5, v.from.own, v.from.flat);
        float3 sent = seen.fill.w > 0.0 ? seen.fill.rgb * h.through : c.fill.rgb * h.fill;
        if (h.far < 1e6) sent += leaving(h, from, to, lobed ? v.s.width : 1.0, least, moment, u);
        // What a way that got out stands for: the more of them there are the less of the sky each.
        const float part = sqrt(by / (3.14159265 * float(total)));
        const float3 light = sent + skyBy(seen.picture, c.overhead.rgb, c.horizon.rgb, c.ground.rgb, to, part) * skyThrough(h);
        o.matte += light * (cosine * by), o.ways += cosine * by;
        // How near things stand, a see-through layer by what it takes: the ground under the edge of a pond isn't out in the open.
        o.close += cosine * by * (h.before / clamp(h.far, v.least, 1e9) + (1.0 - h.before) / clamp(h.layer, v.least, 1e9));
        const uint k = arrivedCell(mul(v.axes, to));
        o.way[k] += light * by, o.all[k] += by;
        if (v.lobed <= 0.0) continue;
        const float mirrored = dot(share, float3(1.0 / 3.0)) * density * by;
        o.gloss += (sent + skyAlong(seen, to, part, 1.0) * h.through) * mirrored, o.mirrors += mirrored;
    }
}
Arrived arrivedOf(Brought b, Asker v) {
    Arrived o;
    o.matte = b.matte / max(b.ways, 1e-9), o.close = b.close / max(b.ways, 1e-9);
    const Along lobe = alongLobe(float3(0, 0, 1), mul(v.axes, v.s.toEye), v.s.width);
    o.gloss = b.mirrors > 0.0 ? b.gloss / b.mirrors : o.matte, o.lobe = b.mirrors > 0.0 ? float4(lobe.way, lobe.sharp) : float4(0, 0, 1, -1);
    for (uint k = 0u; k < kArrivedWays; ++k) o.way[k] = b.all[k] > 0.0 ? b.way[k] / b.all[k] : o.matte;
    return o;
}
Arrived nearBy(Asker v, uint count, uint first, uint seed) {
    Brought b = noneBrought();
    bring(b, v, count, first, seed, count);
    return arrivedOf(b, v);
}

// ---- the passes ---------------------------------------------------------------------------------------------------------------------
Surfaces surfaces() {
    const Surfaces o = { table()->others, table()->k, table()->s, table()->more };
    return o;
}
uint placeIn(uint2 cell) { return arrivedPlace(table()->k, table()->s, size(), g.frame->grid, cell); }
uint* wordsOf(uint* all, uint2 cell) { return all + kArrivedWords * (cell.y * places().x + cell.x); }
void keepAt(uint* all, uint2 cell, Arrived a, uint pixel) {
    uint w[kArrivedWords];
    packArrived(a, pixel, w);
    uint* to = wordsOf(all, cell);
    for (uint k = 0u; k < kArrivedWords; ++k) to[k] = w[k];
}
// What the first pass has found, and with it what is known from elsewhere.
ArrivedCells found(bool goes) {
    const ArrivedCells o = { camera(), table()->k, table()->s, (uint*)g.rays, goes ? (uint*)g.kept : (uint*)nullptr, goes ? g.tiles : (uint*)nullptr, g.frame->grid };
    return o;
}
int2 pixelIn(uint2 cell, uint pixel) { return found(false).pixelIn(cell, pixel); }
// A frame's cells in so many dispatches one after another, by rows, `pass` which: no one of them holds the card for long.
static const uint kBands = 4u;

void gatherAt(uint2 cell) {
    const uint pixel = placeIn(cell);
    if (pixel == 0u) {
        wordsOf((uint*)g.rays, cell)[3] = 0u;
        return;
    }
    const uint2 p = uint2(pixelIn(cell, pixel));
    // The same numbers in every frame, though mirrors take others where a camera goes: what a mirror's rays leave is a pixel's grain, and
    // new grain in each frame is less seen; what is left here is as wide as places share, and would flicker as a whole.
    const uint count = g.frame->first, turn = spreadBits(cell.x) | spreadBits(cell.y) << 1;
    keepAt((uint*)g.rays, cell, nearBy(askerOf(p, surfaceAt(surfaces(), int2(p), 0u)), count, turn * count, seedOf(1u, 0x6a09u)), pixel);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csGather(uint3 id : SV_DispatchThreadID) {
    const uint2 cell = id.xy + uint2(0u, g.pass * (((places().y + 7u) / 8u + kBands - 1u) / kBands * 8u));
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

[shader("compute")]
[numthreads(8, 8, 1)]
void csJoin(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= places())) return;
    uint pixel;
    ArrivedCells of = found(false);
    if ((g.pass & 1u) != 0u) of.found = (uint*)g.more;  // each pass reads what the one before it wrote
    uint* to = (g.pass & 1u) != 0u ? (uint*)g.rays : (uint*)g.more;
    const Arrived a = joinedAt(of, id.xy, pixel, uint(g.pass));
    if (pixel != 0u) keepAt(to, id.xy, a, pixel);
    else wordsOf(to, id.xy)[3] = 0u;
}
// `pass`: 1: what was asked is left as it was found.
[shader("compute")]
[numthreads(8, 8, 1)]
void csJoinAsked(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= places())) return;
    const ArrivedCells of = found(true);
    uint pixel;
    if (g.pass == 0u && !of.known(id.xy)) {
        const Arrived a = joinedAt(of, id.xy, pixel);
        if (pixel != 0u) return keepAt((uint*)g.more, id.xy, a, pixel);
    }
    uint* from = of.wordsOf(id.xy);
    uint* to = wordsOf((uint*)g.more, id.xy);
    for (uint k = 0u; k < kArrivedWords; ++k) to[k] = from[k];
}

// ---- for a view's pixels ------------------------------------------------------------------------------------------------------------
// What each surface of a pixel has of the places about it, by its own normal and eye: two words, `matte` and `gloss` (packRadiance), of
// the pixels' first surfaces by rows and then of the others by Surface::index. One that no place stands for, an edge's or a thin thing's,
// takes those that nearly do; and where none does, kNotCome: it has the light that the build measured, which is a little wrong and smooth.
// Rays of its own would be right in the mean, and a speck.
static const float kNearly = .9;  // kArrivedApart of those: a wall never lends to one that stands square to it
groupshared uint groupRest;
[shader("compute")]
[numthreads(8, 8, 1)]
void csSeen(uint3 id : SV_DispatchThreadID, uint at : SV_GroupIndex) {
    if (at == 0u) groupRest = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy < size())) {
        const uint2 p = id.xy;
        uint2* to = (uint2*)g.more;
        const ArrivedCells of = found(false);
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
            // Of the four cells about it; where none of these stands for it, of the ring about them; and then of all those that nearly do.
            for (int i = 0; i < 32; ++i) {
                static const int kTurn[16] = { 5, 6, 9, 10, 1, 2, 4, 7, 8, 11, 13, 14, 0, 3, 12, 15 };
                if ((i == 4 && sum > 1e-3) || (i == 16 && sum > 1e-7)) break;
                const int2 q = low - 1 + int2(kTurn[i % 16] % 4, kTurn[i % 16] / 4);
                if (any(q < 0) || any(q >= int2(places()))) continue;
                uint pixel;
                Arrived a = of.one(uint2(q), pixel);
                if (pixel == 0u) continue;
                const int2 there = pixelIn(uint2(q), pixel);
                const Surface other = surfaceAt(surfaces(), there, 0u);
                const float2 part = saturate(1.0 - abs(middle - float2(q)));
                float3 apart = surfacePoint(camera(), there, other) - here;
                if (i >= 16) a.close *= kAlong, apart += f.normal * (dot(apart, f.normal) * kStepsOut);  // as far as the join shares
                const float by = max(part.x * part.y, 1e-3) * standsFor(a, apart, f.normal, other.normal, i < 16 ? kArrivedApart : kNearly);
                if (by <= 0.0) continue;
                sum += by, matte += by * matteAt(a, other.normal, s.normal), gloss += by * glossAt(a, other.normal, float4(lobe.way, lobe.sharp));
            }
            if (sum <= 1e-7) {
                to[into] = kNotCome;
                continue;
            }
            to[into] = uint2(packRadiance(matte / sum), packRadiance(gloss / sum));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u && groupRest != 0u) InterlockedMax(g.own[0], groupRest);
}
