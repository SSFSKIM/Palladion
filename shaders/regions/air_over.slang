// The air in front of what a frame shows while its shutter is open: engine.air.tiles and engine.air.over (cpp's view3d/air_over.cpp). A part of shutter.slang (SOLIDS
// and AIR_OVER), whose views say how near what a pixel shows is. The one place besides a sharp frame's resolve that asks airSum.
//
//   csAirTiles   what each tile of 16 px asks for (air_knots.slang): how often within the shutter, at how many distances, and whether its parts are told apart.
//                Its word has no place yet: there it has how often, as a power of two
//   csAirPlace   a place for the records of each that has something in its air, and the list of those
//   csAirOver    the knots of their pixels
#include "../view3d/air.slang"
#include "../view3d/air_knots.slang"
BodyAt* viewBodies() { return g.bodies; }
static const uint kAirQueue = 8u;  // words before the tiles: a dispatch's three, for how many records there is room, how many were asked for (each by 256)

// Where a line of sight comes nearest to a layer's middle, in its own radii.
float3 airNearest(AirHead* air, uint k, float2 q) {
    const AirRow r = ((AirRow*)((AirLayer*)(air + 1) + air->layers))[k];
    const float3 side = r.px * q.x + r.py * q.y, p = r.p + side, d = r.d + side * r.inv;
    return p - dot(p, d) / max(dot(d, d), 1e-20) * d;
}
float airToWay(float3 a, float3 b) { const float3 d = b - a; return length(a + saturate(-dot(a, d) / max(dot(d, d), 1e-20)) * d); }
// Within how many px a halo's light changes in a tile, whose middle is `at`: no fewer than the way to where its middle goes by.
float haloSoft(uint k, float2 at, float radius) {
    const uint n = g.air->moments;
    float3 p[3];
    [ForceUnroll] for (uint i = 0; i < 3u; ++i) {
        AirHead* air = airMoment(g.air, i == 0u ? 0u : i == 1u ? n / 2u : n - 1u);
        p[i] = airNearest(air, k, at * air->scale + air->first);
    }
    return min(airToWay(p[0], p[1]), airToWay(p[1], p[2])) * radius - 0.7072 * float(kSolidTile);
}
// The k-th of `often` instants over the shutter, as a power of two as many as there are moments or fewer: their middles lie between two moments, of which every other
// takes the first, so that all of them are neither early nor late.
uint momentOf(uint k, uint often) {
    const uint step = g.air->moments / often;
    return step <= 1u ? k : k * step + step / 2u - (1u - (k & 1u));
}
float airFar(AirHead* air, float near) { return near > 0.0 ? 1.0 / near : airDistance(air, 0.0); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csAirTiles(uint3 id : SV_DispatchThreadID) {
    const uint2 across = (g.p->size - 2u * g.p->margin + kSolidTile - 1u) / kSolidTile;
    if (any(id.xy >= across)) return;
    const uint tile = id.y * across.x + id.x;
    g.words[tile] = 0u, g.other[tile] = 0u;
    AirHead* middle = airMoment(g.air, momentOf(0u, 1u));
    AirLayer* layer = (AirLayer*)(middle + 1);
    AirNeed* needs = airNeeds(g.air);
    const uint words = airWords(middle);
    uint* bits = airBits(middle) + words * tile;
    const float2 at = (float2(id.xy) + 0.5) * float(kSolidTile);
    float most = 1.0;
    bool there = false, hides = false, shines = false, wide = false;
    [loop] for (uint w = 0; w < words; ++w)
        [loop] for (uint left = bits[w]; left != 0u; left &= left - 1u) {
            const uint k = 32u * w + firstbitlow(left), kind = layer[k].kind;
            const AirNeed its = needs[k];
            float soft = its.soft;
            if ((kind & AIR_KIND) == AIR_HALO && its.way > soft) soft = max(soft, haloSoft(k, at, soft / max(layer[k].a, 1e-6)));
            there = true, wide = wide || (kind & AIR_SHOWN) != 0u;
            most = max(most, its.way / soft);
            if ((kind & AIR_KIND) == AIR_HAZE || its.way <= 1.0) continue;
            if ((kind & AIR_COVERS) != 0u) hides = true;
            else shines = true;
        }
    if (!there) return;
    const SolidTile stands = g.tiles[tile];
    const uint2 own = id.xy + g.p->margin / kTile;
    const uint word = g.kinds[own.y * g.p->tiles.x + own.x];
    const bool still = (word & 0xffffu) == 0u;
    // Whether distances jump there, and whether the air between the ends can be seen. Where they don't, a pixel has one that is seen all along.
    bool apart = stands.most > 0.0 && stands.jump > 0.02;
    if (apart) {
        apart = false;
        float4 first = float4(0);
        // At the middle and towards each corner, up to the nearest, the farthest, and the farthest there is something at; and where the air goes, at eight more
        // instants towards two corners that lie across from one another: its edges may come in at any.
        [loop] for (uint i = 0; i < (most <= 1.0 ? 15u : 63u) && !apart; ++i) {
            const uint far = i % 3u, m = i < 15u ? 0u : (i - 15u) / 6u, c = i < 15u ? i / 3u : 1u + (((i - 15u) / 3u & 1u) != 0u ? 3u - (m & 1u) : m & 1u);
            if (far == 2u && stands.least > 0.0) continue;
            const float2 place = at + (c == 0u ? float2(0) : 0.4 * float(kSolidTile) * float2((c & 1u) != 0u ? 1.0 : -1.0, c > 2u ? 1.0 : -1.0));
            AirHead* air = i < 15u ? middle : airMoment(g.air, momentOf(m, 8u));
            const AirSum a = airSum(air, place, airFar(air, far == 0u ? stands.most : far == 1u ? stands.least : stands.farthest));
            const float4 seen = float4(sqrt(max(a.light + a.adds + a.plain, 0.0)), a.left * dot(a.hides, float3(1.0 / 3.0)));
            if (far == 0u) first = seen;
            else apart = any(abs(seen - first) > 0.004);
        }
    }
    // Where the air changes within a few px of what goes by it with whatever stands before it, a quarter of the shutter has several states of both.
    // And under an overlay that changes, each of its eighths is seen by itself: what goes by while something is before it doesn't show later.
    const uint parts = g.air->overlays > 1u && most > 1.0 ? 3u : !still && (hides || (apart && shines)) ? (apart && most > 8.0 ? 3u : 2u) : 0u, fars = apart ? 2u : 0u;
    const bool each = parts != 0u || fars != 0u || (word & kSees) != 0u;
    uint often = most <= 1.0 ? 0u : firstbithigh(uint(ceil(min(most, 4096.0))) - 1u) + 1u;  // as a power of two
    often = clamp(often, parts, firstbithigh(g.air->moments));
    g.words[tile] = AIR_THERE | (each ? AIR_EACH : 0u) | parts << AIR_PARTS_AT | fars << AIR_FARS_AT | (wide ? AIR_WIDE : 0u) | often << AIR_PLACE_AT;
    if (fars != 0u && !still) g.other[tile] = ASKS_SOLID;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csAirPlace(uint3 id : SV_DispatchThreadID) {
    if (id.x == 0u) g.queue[1] = 1u, g.queue[2] = 1u, g.queue[3] = g.room;
    const uint2 across = (g.p->size - 2u * g.p->margin + kSolidTile - 1u) / kSolidTile;
    if (id.x >= across.x * across.y) return;
    const uint word = g.other[id.x];
    g.words[id.x] = 0u;
    if (word == 0u) return;
    uint place, n;
    const uint takes = airParts(word) * airFars(word) * airRecords(word);
    InterlockedAdd(g.queue[4], takes, place);
    if (place + takes > g.room) return;  // the frame is drawn again
    InterlockedAdd(g.queue[0], 1u, n);
    g.queue[kAirQueue + n] = id.x | word >> AIR_PLACE_AT << 24u;
    g.words[id.x] = (word & ((1u << AIR_PLACE_AT) - 1u)) | place << AIR_PLACE_AT;
}

// How near a pixel's four samples in the first view are, the nearest first.
float4 samplesNear(ViewRef r, int3 p) {
    float4 n = float4(r.s.Load(p).w);
    const uint edge = r.edge.Load(p);
    if (edge - 1u < r.records)
        [ForceUnroll] for (uint j = 0; j < 4u; ++j) n[j] = unpackHalf2(r.samples[(edge - 1u) * 4u + j].w).y;
    n = float4(max(n.xy, n.zw), min(n.xy, n.zw));
    n = float4(max(n.x, n.y), min(n.x, n.y), max(n.z, n.w), min(n.z, n.w));
    return float4(n.x, max(n.y, n.z), min(n.y, n.z), n.w);
}
[shader("compute")]
[numthreads(16, 16, 1)]
void csAirOver(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID) {
    const uint2 size = g.p->size - 2u * g.p->margin;
    const uint entry = g.queue[kAirQueue + gid.x], tile = entry & 0xffffffu, often = 1u << (entry >> 24u), across = (size.x + kSolidTile - 1u) / kSolidTile;
    const uint word = g.words[tile];
    const uint2 out = uint2(tile % across, tile / across) * kSolidTile + lid.xy;
    if (any(out >= size)) return;
    const uint2 xy = out + g.p->margin;
    const uint kind = g.kinds[xy.y / kTile * g.p->tiles.x + xy.x / kTile];
    const bool still = (kind & 0xffffu) == 0u;
    const uint parts = airParts(word), fars = airFars(word), records = airRecords(word), each = often / parts;
    const ViewRef r = g.views[0];
    const SolidTile stands = g.tiles[tile];
    // How near: with one distance the pixel's in the middle of the shutter; of what stands still its samples'; else those of its eight moments, between the nearest and the
    // farthest of the tile, past which nothing lies that a read can meet.
    float4 near = float4(0);
    float moments[8];
    const SolidAsked asked = g.asked[tile];
    const bool several = fars != 1u && !still && hasSolids(asked.word);
    if (several) {
        const SolidMoments of = momentsOf(g.solid[solidPlace(asked.word, lid.xy)], asked);
        [ForceUnroll] for (uint m = 0; m < 8u; ++m) moments[m] = of.near[m / 4u][m % 4u];
    } else if (fars != 1u && still) near = samplesNear(r, int3(xy, 0));
    else {
        const float2 at = float2(xy) + 0.5;
#ifdef POSED
        const uint2 v = r.near0.Load(clamped(at));  // that is the view's own instant
        const float2 depth = g.p->depth.xy;
        const float z = shownDepth(v) - depth.x;
        near = float4(v.y == 0u ? 0.0 : airMoment(g.air, 0u)->perspective != 0u ? z / depth.y : depth.y / z);
#else
        const float f = past(r, 0.5);
        float2 on = at;
        if (!still) on = at - f * motionAt<0>(r, at), on = at - f * motionAt<0>(r, on);
        const uint2 v = r.near0.Load(clamped(on));
        near = float4(v.y != 0u ? asfloat(v.x) : 0.0);
#endif
        if (fars != 1u) near.x = stands.most, near.w = stands.least;
    }
    AirKnot last = AirKnot();
    [loop] for (uint k = 0; k < parts * fars; ++k) {
        const uint part = k / fars, far = k % fars;
        if (several && far == 0u) {
            float2 its = float2(0.0, 1e30);
            const uint lasts = 8u / parts;
            [loop] for (uint m = max(part * lasts, 1u) - 1u; m < min((part + 1u) * lasts + 1u, 8u); ++m) its = float2(max(its.x, moments[m]), min(its.y, moments[m]));
            near = float4(stands.most, clamp(its, stands.least, stands.most), stands.least);
        }
        const float n = near[far];
        AirKnot to = last;
        if (far == 0u || abs(n - last.near) > 0.01 * last.near) {
            to = AirKnot();
            to.left = 0.0, to.hides = float3(0), to.look = airMoment(g.air, 0u)->look;
            const float share = 1.0 / float(each);
            [loop] for (uint i = 0; i < each; ++i) {
                AirHead* air = airMoment(g.air, momentOf(part * each + i, often));
                const AirSum a = airSum(air, float2(out) + 0.5, airFar(air, n));
                const float3 sent = a.light + a.adds;
                to.sent += share * sent, to.left += share * a.left, to.weight += share * a.weight, to.open += share * a.open * lightLuminance(sent);
                to.plain += share * a.plain, to.hides += share * a.hides, to.mixed += airMixes(a) ? share : 0.0;
            }
        }
        to.near = n, last = to;
        const uint at = airPlace(word, lid.xy, part) + far * records;
        g.knots[at] = to.first();
        if (records == 2u) g.knots[at + 1u] = to.second();
    }
}
