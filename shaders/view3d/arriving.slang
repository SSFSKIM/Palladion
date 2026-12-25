// What arrives at a surface, for a package's shader that answers light with colours of its own (palladion.shader's
// IPaintedSurface): engine.materials.lit's first pass writes these numbers beside a point's others, and no package's code knows where
// they come from. A kernel without VIEW_ALL_ROUND takes the light from all round as open.
//
// Such a shader puts a step over the light. A soft shadow's share is found by few rays, and what is grain of a fiftieth in a
// shaded picture tears the edge of a colour by one or two pixels: so its lamps' shares are fitted once more, below.
#pragma once
import palladion.shader;
#include "lamps_of.slang"

// Something that is kept for each surface of a pixel.
interface IKept {
    float at(int2 p, Surface s);
}

// A surface's plane, by the view's lines through the pixels' middles.
struct SeenPlane {
    float ahead, x, y;
    float at, pixel;  // the pixel's side there
    float3 flat;
    bool deep;        // the lines go apart with the depth
    float along(int2 p, float depth) {
        const float aside = x * (float(p.x) + 0.5) + y * (float(p.y) + 0.5);
        return deep ? depth * (ahead + aside) : depth * ahead + aside;
    }
}
SeenPlane planeOf(SurfaceCamera* c, int2 p, Surface s) {
    SeenPlane m;
    m.flat = s.flat;
    m.ahead = dot(c->ahead, s.flat), m.x = dot(c->across, s.flat), m.y = dot(c->down, s.flat);
    m.deep = c->perspective != 0.0;
    m.pixel = surfacePixel(c, s);
    const float x = float(p.x) + s.place.x, y = float(p.y) + s.place.y, aside = m.x * x + m.y * y;
    m.at = m.deep ? s.depth * (m.ahead + aside) : s.depth * m.ahead + aside;
    return m;
}
// Which surface of pixel `q` is a continuation of one: its point no more than `off` pixels from the plane, its normal within
// some 25 degrees of it.
bool continues(Surfaces v, SeenPlane m, int2 q, float off, out uint index) {
    index = kFirstSurface;
    const uint2 first = v.k.Load(int3(q, 0));
    const uint count = first.y >> 28;
    if (count == 0u) return false;
    if (abs(m.along(q, asfloat(first.x)) - m.at) < off * m.pixel && dot(fromOctahedral(first.y, 14), m.flat) > 0.9) return true;
    if (count == 1u) return false;
    const uint more = v.more.Load(int3(q, 0));
    for (uint k = 0; k + 1u < count; ++k) {
        const uint2 key = v.rest[more + k].xy;
        index = more + k;
        if (abs(m.along(q, asfloat(key.x)) - m.at) < off * m.pixel && dot(fromOctahedral(key.y, 14), m.flat) > 0.9) return true;
    }
    return false;
}

// Weighted sums for the plane value = a + slope . (x, y) that passes nearest to what it was given.
struct Fit {
    float w, v;
    float2 x, vx;
    float3 xx;  // x x, y y, x y
    [mutating] void add(float2 at, float value, float weight) {
        w += weight, v += weight * value;
        x += weight * at, vx += weight * value * at;
        xx += weight * float3(at * at, at.x * at.y);
    }
    // `rest`: how much is taken from a slope that few and near points tell.
    Amount found(float rest) {
        const float2 mean = x / w, to = vx / w - mean * (v / w);
        const float3 c = xx / w - float3(mean * mean, mean.x * mean.y) + float3(rest, rest, 0.0);
        const float2 slope = float2(to.x * c.y - to.y * c.z, to.y * c.x - to.x * c.z) / (c.x * c.y - c.z * c.z);
        return Amount(v / w - dot(slope, mean), slope);
    }
}

// Rings of neighbours, the other half of each across the middle. No two are the same place of the rays' pattern, which
// repeats every eight pixels.
static const uint kRings = 4u;
static const int2 kRing[kRings][4] = {
    { int2(1, 0), int2(0, 1), int2(1, 1), int2(1, -1) },
    { int2(3, 1), int2(1, 3), int2(-1, 3), int2(-3, 1) },
    { int2(6, 3), int2(2, 7), int2(-3, 6), int2(-7, 2) },
    { int2(13, 3), int2(7, 11), int2(-3, 13), int2(-11, 7) },
};

// What is kept for a surface, and how it changes to the next pixel, from it and its neighbours on the same surface, ring after
// ring: each counts by how near it comes to the plane through those before it. So an edge of light keeps its width, however
// narrow, and where the light goes over slowly many tell of it. `grain`: how far apart two of the same light may be.
Amount fitted<K : IKept>(Lit* lit, int2 p, Surface s, K kept, uint rings, float grain) {
    const float here = kept.at(p, s);
    const int2 last = int2(lit->camera->width, lit->camera->height) - 1;
    const SeenPlane plane = planeOf(lit->camera, p, s);
    Fit fit = (Fit)0;
    fit.add(0.0, here, 1.0);
    Amount so = Amount(here);
    for (uint r = 0u; r < rings; ++r) {
        float2 at[8];
        float value[8];
        uint many = 0u;
        bool even = true;
        for (uint k = 0u; k < 8u; ++k) {
            const int2 d = kRing[r][k >> 1] * ((k & 1u) != 0u ? -1 : 1), q = p + d;
            Surface other = s;
            if (any(q < 0) || any(q > last) || !continues(lit->surfaces, plane, q, 1.5 + 0.1 * length(float2(d)), other.index)) continue;
            const float v = kept.at(q, other);
            even = even && abs(v - here) < 1e-3;
            at[many] = float2(d), value[many] = v, ++many;
        }
        if (r == 0u) {  // nothing before it: the nearest say what the next are held against
            for (uint k = 0u; k < many; ++k) fit.add(at[k], value[k], 1.0);
        } else {
            if (even && r == 1u && abs(so.value - here) < 1e-3) return Amount(here);  // all or nothing, as nearly everywhere
            const float held = grain + 0.5 * so.change;
            for (uint k = 0u; k < many; ++k) {
                const float off = (value[k] - so.value - dot(so.slope, at[k])) / held;
                fit.add(at[k], value[k], exp(-off * off));
            }
        }
        so = fit.found(0.05);
    }
    return so;
}

struct KeptShare : IKept {
    LampShares shares;
    uint lamp;
    float at(int2 p, Surface s) { return lampArrives(shares, p, s, lamp); }
}
// How much of a lamp arrives: its shadow alone, 0 to 1. `lamp`: its place in the frame's list. 1 of one that does not cast.
Amount lampShare(Lit* lit, int2 p, Surface s, uint lamp) {
    if ((lit->shares.where >> (4u * lamp) & 15u) == 0u || !s.lit) return Amount(1.0);
    const KeptShare kept = { lit->shares, lamp };
    return fitted(lit, p, s, kept, kRings, 0.05).held(0.0, 1.0);
}

AroundLight* aroundOf(Lit* lit) { return (AroundLight*)((Lamp*)(lit->camera + 1) + lit->lamps); }
#ifdef VIEW_ALL_ROUND
bool hasRound(Lit* lit) { return (lit->kinds & 1u << kLampSky) != 0u; }
static const float3 kBright = float3(0.2126, 0.7152, 0.0722);
float3 roundLight(AroundLight* c, Round r, float3 normal) {
    const float3 even = c->overhead.rgb * r.part.x + c->horizon.rgb * r.part.y + c->ground.rgb * r.part.z;
    return even + c->fill.rgb * (max(1.0 + dot(c->lean.xyz, normal), 0.0) * r.part.w);
}
struct KeptRound : IKept {
    Lit* lit;
    float3 normal;
    float whole;
    float at(int2 p, Surface s) { return dot(roundLight(aroundOf(lit), roundIn(lit->around, p, s, false, normal.z), normal), kBright) / whole; }
}
#endif
// How much of the light from all round, sky and fill together, is not hidden from the surface: 0 to 1.
Amount openness(Lit* lit, int2 p, Surface s) {
#ifdef VIEW_ALL_ROUND
    if (!hasRound(lit) || uint64_t(lit->around.rest) == 0u) return Amount(1.0);
    const float whole = dot(roundLight(aroundOf(lit), allArrives(s.normal.z), s.normal), kBright);
    if (!(whole > 0.0) || !s.lit) return Amount(1.0);
    const KeptRound kept = { lit, s.normal, whole };
    return fitted(lit, p, s, kept, 2u, 0.05).held(0.0, 1.0);
#else
    return Amount(1.0);
#endif
}
// What a white matte surface sends of it.
float3 aroundLight(Lit* lit, int2 p, Surface s, float3 normal) {
#ifdef VIEW_ALL_ROUND
    if (hasRound(lit)) return roundLight(aroundOf(lit), roundIn(lit->around, p, s, any(normal != s.normal), normal.z), normal);
#endif
    return SHADED->step[0].env.rgb;
}
// And of all lamps but the `named`, a bit each by its place in the frame's list, as much of them as arrives. `s`: metalRough
// of the surface's point, whose own numbers are not asked.
float3 restLight(Lit* lit, int2 p, Surface f, uint named, Scattering s) {
    s.diffuse = 1.0;
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    Lobe white = lobeOf(s);
    white.matte = 1.0;
    float3 light = 0.0;
    for (uint k = 0u; k < lit->lamps; ++k) {
        if ((named >> k & 1u) != 0u) continue;
        const LampLight one = lampLight<kLitLamps>(s, white, lamps[k]);
        if (one.cosine > 0.0) light += one.diffusePart() * lampArrives(lit->shares, p, f, k);
    }
    return light;
}
Lobe mirrorOf(Lit* lit, Scattering s) {
    Lobe lobe = lobeOf(s);
    if (lampsNeedShape(lit->kinds)) {
        const LobeTableAt table = { (uint4*)(aroundOf(lit) + ((lit->kinds & 1u << kLampSky) != 0u ? 1 : 0)) };
        shapeLobe(lobe, s, table);
    }
    return lobe;
}
// What the surface mirrors of all lamps.
float3 highlight(Lit* lit, int2 p, Surface f, Scattering s) {
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    const Lobe lobe = mirrorOf(lit, s);
    float3 light = 0.0;
    for (uint k = 0u; k < lit->lamps; ++k) {
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k]);
        if (one.cosine > 0.0) light += one.mirroredPart() * lampArrives(lit->shares, p, f, k);
    }
    return light;
}
// Its luminance and how that changes to the next pixel, `x` and `y` being the surface there; the shares fitted, as every
// other number that a step is put over.
float mirrored(Scattering s, Lobe lobe, Lamp lamp) {
    const LampLight one = lampLight<kLitLamps>(s, lobe, lamp);
    return one.cosine > 0.0 ? dot(one.mirroredPart(), float3(0.2126, 0.7152, 0.0722)) : 0.0;
}
Amount shine(Lit* lit, int2 p, Surface f, Scattering s, Scattering x, Scattering y) {
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    const Lobe lobe = mirrorOf(lit, s), toX = mirrorOf(lit, x), toY = mirrorOf(lit, y);
    Amount light = Amount(0.0);
    for (uint k = 0u; k < lit->lamps; ++k) {
        const float here = mirrored(s, lobe, lamps[k]);
        const Amount one = Amount(here, float2(mirrored(x, toX, lamps[k]), mirrored(y, toY, lamps[k])) - here);
        if (here > 0.0) light = light + one * lampShare(lit, p, f, k);
    }
    return light;
}
