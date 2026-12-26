// The light of the surfaces that are narrower than a pixel, shaded anew at their own places. The samples meet such a one at one height
// or pass it by, so along a bevel that lies far off they would show a dotted line; here each of its triangles counts by its area, and one
// over which the surface turns counts in parts.
//
// What a sample keeps from others stays: what arrives of the lamps and of the light from all round, what a package's shader says,
// and what lies over it. All of that is of the sample that edges_areas.slang has named, the pixel's own or the nearest that sees the surface.
//
// EDGES_LIT: of a view that engine.lit3d shades.
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#define VIEW_CARDS  // whose numbers a view has too
#include "shade.slang"
#include "edges.slang"
#include "edges_plane.slang"
#ifdef EDGES_LIT
#define VIEW_MATERIALS
#define VIEW_ANY_ROUND
#include "lit.slang"
#endif

// A triangle of the surface in the pixel, for its light at any place of it.
struct Piece {
    uint id;
    Chunk chunk;
    Placed place;
    Corners t;
    float3 n[3];
    float3 normalAt(float2 at) {
        const float3 w = t.shares(at, pictureSize()), v = n[0] * w.x + n[1] * w.y + n[2] * w.z;
        return v / max(length(v), 1e-30);
    }
};
Piece pieceOf(uint id) {
    Piece o;
    o.id = id, o.chunk = chunkOf(SHADED, id), o.place = placeOf(o.chunk), o.t = cornersOf(id, o.chunk, o.place);
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const float3 v = o.place.normal(words3(o.t.vertices + 6u * o.t.at[k] + 3u));
        o.n[k] = v / max(length(v), 1e-30);
    }
    return o;
}
// The sample whose light the surface has till now, and its surface.
struct Known {
    int2 q;
    uint sample;
#ifdef EDGES_LIT
    Surface at;
#endif
};
#ifdef EDGES_LIT
bool knownOf(inout Known k) {
    const Surfaces v = litOf(SHADED)->surfaces;
    const uint count = surfaceCount(v, k.q);
    for (uint i = 0; i < count; ++i) {
        k.at = surfaceAt(v, k.q, i);
        if ((k.at.samples >> k.sample & 1u) != 0u) return k.at.lit;
    }
    return false;
}
float3 lightThere(Known k) { return surfaceLight(litOf(SHADED), k.at, k.q).rgb; }
// Whether the lamp can light a surface that lies so, as shadows/trace.slang's faces().
bool facesLamp(Lamp l, float3 at, float3 normal) {
    if (l.kind == kLampRectangle) return dot(l.at - at, normal) + abs(dot(l.x, normal)) + abs(dot(l.y, normal)) > 0.0;
    return l.kind > kLampSun || dot(l.at, normal) > (l.kind == kLampSun ? -l.size : 0.0);
}
// A lamp that the sample's surface turns away from was not asked for there, and what arrives of it reads as all; the places of the pixel that
// face it take what arrives of it round about, at the same draw's surfaces that do.
struct Arrives : IArriving {
    ArrivesAt at;
    float beside[8];
    uint lacks;  // the lamps that `beside` is for
    float share(uint lamp) { return (lacks >> lamp & 1u) != 0u ? beside[lamp & 7u] : at.share(lamp); }
    Round around(Lit* lit, float up) { return at.around(lit, up); }
};
Arrives arrivesAt(Known k, uint draw) {
    Lit* lit = litOf(SHADED);
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    Arrives o;
    o.at.shares = lit->shares, o.at.at = k.at, o.at.p = k.q, o.at.leans = true;  // of the light from all round as much as one that faces this way would have
    o.lacks = 0u;
    const float3 at = surfacePoint(lit->camera, k.q, k.at);
    float2 sum[8];
    for (uint j = 0; j < 8; ++j) {
        o.beside[j] = 1.0, sum[j] = 0.0;
        if (j < lit->lamps && (lit->shares.where >> (4u * j) & 15u) != 0u && !facesLamp(lamps[j], at, k.at.normal)) o.lacks |= 1u << j;
    }
    if (o.lacks == 0u) return o;
    static const int2 kWays[8] = { int2(2, 0), int2(-2, 0), int2(0, 2), int2(0, -2), int2(1, 1), int2(-1, 1), int2(1, -1), int2(-1, -1) };
    static const int kFar[4] = { 1, 2, 4, 8 };
    for (uint i = 0; i < 32; ++i) {
        const int2 q = k.q + kWays[i & 7u] * kFar[i >> 3u];
        if (any(q < 0) || any(q >= int2(pictureSize()))) continue;
        const uint count = surfaceCount(lit->surfaces, q);
        for (uint n = 0; n < count; ++n) {
            const Surface s = surfaceAt(lit->surfaces, q, n);
            if (!s.lit || drawOf(SHADED, s.triangle) != draw) continue;
            const float3 there = surfacePoint(lit->camera, q, s);
            for (uint j = 0; j < 8; ++j) {
                if ((o.lacks >> j & 1u) == 0u || !facesLamp(lamps[j], there, s.normal)) continue;
                const float weight = 1.0 / float(kFar[i >> 3u]);
                sum[j] += float2(lampArrives(lit->shares, q, s, j), 1.0) * weight;
            }
        }
    }
    for (uint j = 0; j < 8; ++j) if (sum[j].y > 0.0) o.beside[j] = sum[j].x / sum[j].y;
    return o;
}
float3 lightAt(Piece t, float2 at, Known k, Arrives arriving, float apart) {
    Lit* lit = litOf(SHADED);
    const float3 world = t.place.point(t.t.point(t.t.shares(at, pictureSize())));
    Surface f = k.at;
    f.triangle = t.id, f.place = at - float2(k.q), f.normal = t.normalAt(at);
    if (t.t.front == t.place.mirrored) f.normal = -f.normal;
    f.depth = dot(SHADED->step[0].camPos.xyz - world, SHADED->step[0].camBack.xyz);
    Look d;
    bool leans, alone;
    float open;
    Scattering s = scatteringOf(lit, f, k.q, d, leans, open, alone);
    s.width = widthInPixel(s.width, apart, 0.0);
    if (g.frame->shades >> 8u == 6u) { const AllArrives all_ = {}; return litLight(lit, s, SHADED->step[0].env.rgb, open, all_); }
    if (alone) return lightThere(k);  // its shader has said its light, or its picture
    return litLight(lit, s, SHADED->step[0].env.rgb, open, arriving);
}
#else
bool knownOf(inout Known k) { return true; }
struct Arrives {};
Arrives arrivesAt(Known k, uint draw) { return {}; }
float3 lightAt(Piece t, float2 at, Known k, Arrives arriving, float apart) {
    Look d = lookOf(t.chunk);
    d.meta.y = t.place.mirrored ? 1u : 0u;
    const float3 w = max(t.t.shares(at, pictureSize()), 0.0), on = t.t.point(w / (w.x + w.y + w.z));
    d.base.rgb = surfaceColour(d, d.meta.w == 0u ? 0.0 : dot(d.base.rgb, on) + d.params.y);
    float3 normal = t.normalAt(at), leant;
    if (hasImages(t.chunk.looks) && wearImages(d, t.place, SHADED->draws, t.t, at, pictureSize(), leant)) normal = leant;
    holdMaterial(d);
    const float rough = d.emission.w * d.emission.w;
    d.emission.w = sqrt(sqrt(min(rough * rough + min(apart, 0.18), 1.0)));  // as widthInPixel's
    return sceneRadiance<kLightsDynamic>(d, t.place.point(on), normal, t.t.front);
}
float3 lightThere(Known k) { uint id[4]; seenAt(k.q, id); return triangleColour(id[k.sample], k.q).rgb; }
#endif

float brightness(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }
static const float kTurns = 0.03;     // a triangle whose normal turns by less over its places has one light, by less than the next two,
static const float kTurnsMore = 0.12; // and else four
static const uint kMost = 24u;         // looks at the lamps for one surface: of more triangles each second one counts, or each third
// Of these places the half that lies further on.
uint2 further(uint2 places, float2 way) { return places & halfPlane(way.x, way.y, -dot(way, middleOf(places))); }

[shader("compute")]
[numthreads(64, 1, 1)]
void csShade(uint3 gid : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint n = 64u * (gid.y * kEdgeRow + gid.x) + lane;
    if (n >= g.open->count) return;
    const EdgeAnew it = anewOf(g.open)[n];
    const EdgePixel t = openPixels()[it.pixel & (kEdgeAnewPixels - 1u)];
    const int2 p = int2(t.at & 0xffffu, t.at >> 16u);
    Known known;
    known.q = p + int2(it.pixel >> 24u & 7u, it.pixel >> 27u & 7u) - 2, known.sample = it.pixel >> 30u;
    EdgeShare* shares = sharesOf(g.parts, g.frame->pixels);
    uint4* words = (uint4*)shares + it.light;
    const uint2 places = shares[it.share].places;
    const uint draw = drawOf(SHADED, it.id);
    if ((chunkOf(SHADED, it.id).looks & kFlagDisplay) != 0u || !knownOf(known)) return;

    const Arrives arriving = arrivesAt(known, draw);

    // Which of the pixel's triangles are this surface's: as edges_areas.slang has it.
    const float3 here = float3(float2(uint2(p) & 7u), 1.0);
    const uint many = countOf(t);
    float3 way = 0.0;
    for (uint k = 0; k < many; ++k) {
        const EdgePlane plane = planes()[g.triangles[t.first + k]];
        if (plane.id == it.id) way = fromOctahedral(plane.flat, 14);
    }
    uint members = 0u;
    for (uint k = 0; k < many; ++k) {
        const EdgePlane plane = planes()[g.triangles[t.first + k]];
        if (plane.draw == draw && dot(fromOctahedral(plane.flat, 14), way) > kKey && any((covered(plane, here) & places) != 0u)) ++members;
    }
    const uint every = max((members + kMost - 1u) / kMost, 1u);
    float3 sum = 0.0;
    float weighs = 0.0;
    uint nth = 0u;
    for (uint k = 0; k < many; ++k) {
        const EdgePlane plane = planes()[g.triangles[t.first + k]];
        if (plane.draw != draw || dot(fromOctahedral(plane.flat, 14), way) <= kKey) continue;
        const uint2 its = covered(plane, here) & places;
        if (all(its == 0u) || nth++ % every != 0u) continue;
        const Piece one = pieceOf(plane.id);
        // Over which way its normal turns fastest, and by how much from the middle of the one half of its places to the other's.
        const float2 middle = float2(p) + middleOf(its);
        const float3 at = one.normalAt(middle), x = one.normalAt(middle + float2(0.25, 0)) - at, y = one.normalAt(middle + float2(0, 0.25)) - at;
        const float turn = 0.5 * atan2(2.0 * dot(x, y), dot(x, x) - dot(y, y));
        const float2 fast = float2(cos(turn), sin(turn));
        uint2 part[4] = { its, uint2(0u), uint2(0u), uint2(0u) };
        uint parts = 1u;
        float turns = 0.0;
        const uint2 high = further(its, fast), low = its & ~high;
        if (any(high != 0u) && any(low != 0u)) turns = distance(one.normalAt(float2(p) + middleOf(high)), one.normalAt(float2(p) + middleOf(low)));
        if (members <= kMost / 4u) {
            if (turns > kTurns) part[0] = low, part[1] = high, parts = 2u;
            if (turns > kTurnsMore) part[1] = further(low, fast), part[0] = low & ~part[1], part[3] = further(high, fast), part[2] = high & ~part[3], parts = 4u;
        }
        // A highlight narrower than a part's share of the turn would fall between two places or on one, and flicker along a bevel: it's as wide
        // as the part's normals lie apart.
        const float each = 2.0 * turns / float(parts);
        for (uint i = 0; i < parts; ++i) {
            const uint has = count2(part[i]);
            if (has == 0u) continue;
            sum += float(has) * lightAt(one, float2(p) + middleOf(part[i]), known, arriving, each * each / 6.0), weighs += float(has);
        }
    }
    if (weighs <= 0.0) return;
    float3 light = sum / weighs;
    const uint trial = g.frame->shades >> 8u;
    if (trial == 1u) light = float3(members, every, weighs) / 64.0;
    if (trial == 2u) light = float3(known.q - p + 2, known.sample) / 8.0;
#ifdef EDGES_LIT
    if (trial == 3u) { const LampShares l = litOf(SHADED)->shares; light = float3(arriving.share(3u), arriving.share(4u), arriving.share(5u)); }
    if (trial == 4u) light = known.at.flat * 0.5 + 0.5;
    if (trial == 5u) light = float3(known.at.samples, known.at.seen, known.at.index == kFirstSurface ? 1.0 : 0.0) / 16.0;
#endif
    if (trial == 7u) light = way * 0.5 + 0.5;
    if (trial != 0u && trial < 16u && trial != 6u) { *words = uint4(0u, packHalf2(0.0, 1.0), packHalf2(light.x, light.y), packHalf2(light.z, 0.0)); return; }
    const uint4 was = *words;
    // Before which something stands, or which is seen through the air: what is other in the surface's light is so by as much as is seen of it.
    if (was.x != 0u || was.y != packHalf2(0.0, 1.0) || unpackHalf2(was.w).y != 0.0) {
        const float2 last = unpackHalf2(was.w);
        const float3 before = float3(unpackHalf2(was.z), last.x);
        light = max(before + unpackHalf2(was.y).y * (light - lightThere(known)), 0.0);
        const float sent = last.y * brightness(light) / max(brightness(before), 1e-9);
        *words = uint4(was.x, was.y, packHalf2(roundHalf3(light).x, roundHalf3(light).y), packHalf2(roundHalf3(light).z, last.y > 0.0 ? sent : 0.0));
        return;
    }
    light = roundHalf3(light);
    *words = uint4(was.x, was.y, packHalf2(light.x, light.y), packHalf2(light.z, 0.0));
}
