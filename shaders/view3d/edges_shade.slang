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
    // Of one that is seen nearly edge on they mean nothing, and are its middle's.
    float3 sharesAt(float2 at) {
        const float3 w = t.shares(at, pictureSize());
        return all(abs(w) < 100.0) ? w : float3(1.0 / 3.0);
    }
    float3 normalAt(float2 at) {
        const float3 w = sharesAt(at), v = n[0] * w.x + n[1] * w.y + n[2] * w.z;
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
    if (l.kind == kLampSphere) return dot(l.at - at, normal) > -l.size;
    return l.kind > kLampSun || dot(l.at, normal) > (l.kind == kLampSun ? -l.size : 0.0);
}
// How much of a lamp arrives is another thing on the other side of a narrow surface: there it stands in its own shadow, or turns away from the lamp,
// which was then not asked for and reads as all. So a surface that faces elsewhere than the sample does takes what arrives round about, of the same
// draw's surfaces that face the lamp the more the nearer they are and the more they lie as it does.
float alike(float cosine) { const float c = max(cosine, 0.05), square = c * c; return square * square * square * square; }
struct Arrives : IArriving {
    ArrivesAt at;
    float2 beside[8];
    uint lacks;  // the lamps that `beside` is for
    bool several;  // whether these two are the mean of what arrives along the surface
    Round round;
    float4 mirror;
    uint2 lamps() { return at.lamps(); }
    float2 share(uint lamp) { return lamp < 8u && (lacks >> lamp & 1u) != 0u ? beside[lamp] : at.share(lamp); }
    Round around(Lit* lit, float up) {
        if (!several) return at.around(lit, up);
        Round o = round;
        o.part = leantSky(o.part, o.about.z, up);
        return o;
    }
    float4 mirrored(Lit* lit) { return several ? mirror : at.mirrored(lit); }
};
static const float kAlike = 0.97;  // a cosine
static const int kAlong = 8;       // px
// `k`: the sample that edges_areas.slang has named. A pixel asks a lamp by a few rays, so what one sample tells of a shadow is a coarse number: over a wide
// surface that is evened out, but one that is narrower than a pixel has few samples, and each would show along it as a dot or a step. It has the mean of
// all those that lie along it, across or down the picture, the more the nearer they are and the more they lie as it does.
Arrives arrivesAt(Known k, uint draw, float3 normal, bool narrow) {
    Lit* lit = litOf(SHADED);
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    const uint many = min(lit->lamps, 8u);
    const float3 at = surfacePoint(lit->camera, k.q, k.at);
    bool alone = !narrow && dot(k.at.normal, normal) > kAlike;
    uint casts = 0u;
    float3 sum[8];
    Arrives o;
    for (uint j = 0; j < 8; ++j) {
        o.beside[j] = 1.0, sum[j] = 0.0;
        if (j >= many || !castsShares(lit, j)) continue;
        casts |= 1u << j;
        alone = alone && facesLamp(lamps[j], at, k.at.normal);
    }
    o.at.at = k.at, o.at.p = k.q, o.several = false, o.round = (Round)0, o.mirror = 0.0;
    float all = 0.0, most = 0.0;
    if (!alone) for (int i = -1; i < 12 * kAlong; ++i) {
        const int far = i < 0 ? 0 : i / 12 + 1, way = i % 12, aside = way % 3 - 1, on = way % 6 < 3 ? far : -far;
        const int2 q = i < 0 ? k.q : k.q + (way < 6 ? int2(on, aside) : int2(aside, on));
        if (any(q < 0) || any(q >= int2(pictureSize()))) continue;
        const float near = 1.0 - float(far * far) / float((kAlong + 1) * (kAlong + 1));
        const uint count = i < 0 ? 1u : surfaceCount(lit->surfaces, q);
        for (uint n = 0; n < count; ++n) {
            Surface s = k.at;
            if (i >= 0) s = surfaceAt(lit->surfaces, q, n);
            const float weight = near * alike(dot(s.normal, normal));
            if (weight < 0.01 || !s.lit || drawOf(SHADED, s.triangle) != draw || abs(s.depth - k.at.depth) > 0.05 * k.at.depth) continue;
            if (weight > most) most = weight, o.at.at = s, o.at.p = q;
            const Round its = roundIn(lit->around, q, s, false, 0.0);
            all += weight;
            o.round.part += its.part * weight, o.round.opens.a += its.opens.a * weight, o.round.opens.b += its.opens.b * weight, o.round.about += its.about * weight;
            o.mirror += mirrorIn(lit->mirror, q, s) * weight;
            const float3 there = surfacePoint(lit->camera, q, s);
            for (uint j = 0; j < many; ++j) if ((casts >> j & 1u) != 0u && facesLamp(lamps[j], there, s.normal)) sum[j] += float3(shareAt(lit, j, q, s), 1.0) * weight;
        }
    }
    if (all > 0.0) {
        o.several = true;
        const float each = 1.0 / all;
        o.round.part *= each, o.round.opens.a *= each, o.round.opens.b *= each, o.round.about = normalize(o.round.about), o.mirror *= each;
        for (uint j = 0; j < many; ++j) if (sum[j].z > 0.0) o.beside[j] = sum[j].xy / sum[j].z;
    }
    o.lacks = alone ? 0u : casts;
    o.at.lit = lit, o.at.leans = true;  // of the light from all round as much as one that faces this way would have
    if ((lit->kinds & kManyLit) != 0u) o.at.known = manyAt(lit->many, *lit->camera, o.at.p, o.at.at, surfacePoint(lit->camera, o.at.p, o.at.at));
    return o;
}
// The nearest sample that lies as the surface does.
Known nearestOf(Arrives a, Known k) {
    k.q = a.at.p, k.at = a.at.at;
    return k;
}
float3 lightAt(Piece t, float2 at, Known k, Arrives arriving, float apart) {
    Lit* lit = litOf(SHADED);
    const float3 world = t.place.point(t.t.point(t.sharesAt(at)));
    Surface f = k.at;
    f.triangle = t.id, f.place = at - float2(k.q), f.normal = t.normalAt(at);
    if (t.t.front == t.place.mirrored) f.normal = -f.normal;
    f.depth = dot(SHADED->step[0].camPos.xyz - world, SHADED->step[0].camBack.xyz);
    Look d;
    bool leans, alone;
    float open;
    Scattering s = scatteringOf(lit->camera, lit, f, k.q, d, leans, open, alone);
    s.width = widthInPixel(s.width, apart, 0.0);
    if (alone) return lightThere(k);  // its shader has said its light, or its picture
    return litLight(lit, s, f.flat, SHADED->step[0].env.rgb, open, drawOf(SHADED, t.id), arriving);
}
#else
bool knownOf(inout Known k) { return true; }
struct Arrives {};
Arrives arrivesAt(Known k, uint draw, float3 normal, bool narrow) { return {}; }
Known nearestOf(Arrives a, Known k) { return k; }
float3 lightAt(Piece t, float2 at, Known k, Arrives arriving, float apart) {
    Look d = lookOf(t.chunk);
    d.meta.y = t.place.mirrored ? 1u : 0u;
    const float3 w = max(t.sharesAt(at), 0.0), on = t.t.point(w / (w.x + w.y + w.z));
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

float brightness(float3 c) { return lightLuminance(c); }
static const float kTurns = 0.03;     // a triangle whose normal turns by less over its places has one light, by less than the next two,
static const float kTurnsMore = 0.12; // and else four
static const uint kMost = 24u;         // looks at the lamps for one surface: of more triangles each second one counts, or each third
// Whether a triangle is of another one's surface: as edges_areas.slang's add() has it.
bool oneSurface(EdgePlane t, EdgePlane of, float3 here) {
    const float3 middle = here + float3(0.5, 0.5, 0.0);
    const float z = dot(t.z, middle);
    return t.draw == of.draw && dot(fromOctahedral(t.flat, 14), fromOctahedral(of.flat, 14)) > kKey && abs(dot(of.z, middle) - z) < kReach * sideOf(z);
}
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

    // Which of the pixel's triangles are this surface's.
    const float3 here = float3(float2(uint2(p) & 7u), 1.0);
    const uint many = countOf(t);
    EdgePlane most = {};
    for (uint k = 0; k < many; ++k) {
        const EdgePlane plane = planes()[g.triangles[t.first + k]];
        if (plane.id == it.id) most = plane;
    }
    uint members = 0u;
    for (uint k = 0; k < many; ++k) {
        const EdgePlane plane = planes()[g.triangles[t.first + k]];
        if (oneSurface(plane, most, here) && any((covered(plane, here) & places) != 0u)) ++members;
    }
    const uint every = max((members + kMost - 1u) / kMost, 1u);
    const Piece named = pieceOf(it.id);
    float3 normal = named.normalAt(float2(p) + middleOf(places));
    if (named.t.front == named.place.mirrored) normal = -normal;
    const Arrives arriving = arrivesAt(known, draw, normal, count2(places) < 40u);
    const Known from = nearestOf(arriving, known);
    float3 sum = 0.0;
    float weighs = 0.0;
    uint nth = 0u;
    for (uint k = 0; k < many; ++k) {
        const EdgePlane plane = planes()[g.triangles[t.first + k]];
        if (!oneSurface(plane, most, here)) continue;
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
            sum += float(has) * lightAt(one, float2(p) + middleOf(part[i]), from, arriving, each * each / 6.0), weighs += float(has);
        }
    }
    if (weighs <= 0.0) return;
    float3 light = sum / weighs;
    if (!all(light < 1e30)) return;  // no number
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
