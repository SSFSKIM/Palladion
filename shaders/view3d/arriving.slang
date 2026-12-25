// What arrives at a surface, for a package's shader that answers light with colours of its own (palladion.shader's
// IPaintedSurface): engine.materials.lit's first pass writes these numbers beside a point's others, and no package's code knows where
// they come from. All of it is light (palladion/light_colour.slang), which the package's side turns back (readArriving). A kernel without VIEW_ALL_ROUND takes the light from all round as open.
//
// Such a shader puts a step over the light. A soft shadow's share is found by few rays, and what is grain of a fiftieth in a
// shaded picture tears the edge of a colour by one or two pixels: so its lamps' shares are fitted once more, below.
#pragma once
import palladion.shader;
#include "palladion/light_colour.slang"
#include "lamps_of.slang"

// Something that is kept for each surface of a pixel.
interface IKept {
    float at(int2 p, Surface s);
    // Whether what is kept for the first surface of pixel `q` is `here` too, to what it is kept to.
    bool same(int2 q, float here);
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

// Rings of neighbours, the other half of each across the middle. No two are the same place of the rays' pattern, which
// repeats every eight pixels.
static const uint kRings = 4u;
// In words, x and y a byte each, since a kernel would keep a table in its slowest memory:
//   (1, 0), (0, 1), (1, 1), (1, -1)
//   (3, 1), (1, 3), (-1, 3), (-3, 1)
//   (6, 3), (2, 7), (-3, 6), (-7, 2)
//   (13, 3), (7, 11), (-3, 13), (-11, 7)
uint2 ringOf(uint r) {
    return r < 2u ? (r == 0u ? uint2(0x01000001u, 0xff010101u) : uint2(0x03010103u, 0x01fd03ffu)) : r == 2u ? uint2(0x07020306u, 0x02f906fdu) : uint2(0x0b07030du, 0x07f50dfdu);
}
int2 ringAt(uint2 ring, uint k) {
    const uint two = (k & 4u) != 0u ? ring.y : ring.x, one = (k & 2u) != 0u ? two >> 16 : two;
    const int2 d = int2(int(one << 24), int(one << 16)) >> 24;
    return (k & 1u) != 0u ? -d : d;
}

// The neighbours in the first two rings that are on the same surface: found once for all that is fitted there, and where
// nothing is not at all.
struct Near {
    bool found;
    SeenPlane plane;
    int2 last;
    uint first;   // a bit each: it is the pixel's first
    uint others;  // it may be another of the pixel's, which is looked for when it is asked for
    bool find(Surfaces v, int2 p, int2 d, uint r, uint k, out uint index) {
        index = kFirstSurface;
        const uint bit = 1u << (8u * r + k);
        if (r < 2u && ((first | others) & bit) == 0u) return false;
        if (r < 2u && (first & bit) != 0u) return true;
        const int2 q = p + d;
        return !(any(q < 0) || any(q > last)) && continues(v, plane, q, 1.5 + 0.1 * length(float2(d)), index);
    }
}
void findNear(inout Near n, Lit* lit, int2 p, Surface s) {
    n.found = true;
    n.plane = planeOf(lit->camera, p, s);
    n.first = n.others = 0u;
    for (uint k = 0u; k < 16u; ++k) {
        const int2 d = ringAt(ringOf(k >> 3), k & 7u), q = p + d;
        if (any(q < 0) || any(q > n.last)) continue;
        const uint2 first = lit->surfaces.k.Load(int3(q, 0));
        if ((first.y >> 28) == 0u) continue;
        const bool on = abs(n.plane.along(q, asfloat(first.x)) - n.plane.at) < (1.5 + 0.1 * length(float2(d))) * n.plane.pixel && dot(fromOctahedral(first.y, 14), n.plane.flat) > 0.9;
        if (on) n.first |= 1u << k;
        else if ((first.y >> 28) > 1u) n.others |= 1u << k;
    }
}
Near nearOf(Lit* lit) {
    Near n = (Near)0;
    n.last = int2(lit->camera->width, lit->camera->height) - 1;
    return n;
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

// What is kept for a surface, and how it changes to the next pixel, from it and its neighbours on the same surface, ring after
// ring: each counts by how near it comes to the plane through those before it, so where the light goes over slowly many tell of it.
// Where it turns from a pixel to the next it lies in no plane, which would take a fifth from the lit side of a sharp edge and draw a
// line of another colour along it: there the pixel's own counts most, with a little of the nearest so that few rays do not fray the
// edge, and what is on either side of it says how it changes. `grain`: how far apart two of the same light may be.
Amount fitted<K : IKept>(Lit* lit, int2 p, Surface s, inout Near near, K kept, uint rings, float grain) {
    const float here = kept.at(p, s);
    bool same = true;  // all or nothing, as nearly everywhere: one load each, whatever surface it is
    for (uint k = 0u; same && k < 16u; ++k) same = kept.same(clamp(p + ringAt(ringOf(k >> 3), k & 7u), 0, near.last), here);
    if (same) return Amount(here);
    if (!near.found) findNear(near, lit, p, s);
    Fit fit = (Fit)0;
    fit.add(0.0, here, 1.0);
    Amount so = Amount(here);
    float2 across = 0.0, there = 0.0, close = float2(4.0 * here, 4.0);  // the change to both sides and how many tell of it; the nearest's sum
    float turns = 0.0, before = here;
    bool had = false;
    for (uint r = 0u; r < rings; ++r) {
        const uint2 ring = ringOf(r);
        const float held = 1.0 / (grain + 0.5 * so.change);
        for (uint k = 0u; k < 8u; ++k) {
            const int2 d = ringAt(ring, k);
            Surface other = s;
            const bool found = near.find(lit->surfaces, p, d, r, k, other.index), second = (k & 1u) != 0u;
            const bool pair = second && had;
            had = found && !second;
            if (!found) continue;
            const float v = kept.at(p + d, other), off = (v - so.value - dot(so.slope, float2(d))) * held;
            if (r == 0u) {
                if (pair) turns = max(turns, abs(v + before - 2.0 * here));
                across += (v - here) * float2(d), there += abs(float2(d));
                close += (k < 4u ? 2.0 : 1.0) * float2(v, 1.0);
                before = v;
            }
            fit.add(float2(d), v, r == 0u ? 1.0 : exp(-off * off));  // nothing before the first: they say what the next are held against
        }
        so = fit.found(0.05);
    }
    turns /= 2.4 * grain;
    const float plane = exp(-turns * turns);
    return Amount(lerp(0.5 * (here + close.x / close.y), so.value, plane), lerp(across / max(there, 1.0), so.slope, plane));
}

struct KeptShare : IKept {
    Lit* lit;
    uint lamp;
    bool shines;  // of what the surface mirrors, and not of what it scatters
    float at(int2 p, Surface s) {
        const float2 v = shareAt(lit, lamp, p, s);
        return shines ? v.y : v.x;
    }
    bool same(int2 q, float here) {
        if ((lit->kinds & kManyLit) != 0u) return here == 1.0 && hasLamp(lit->many.tiles[uint(q.y >> 3) * lit->many.across + uint(q.x >> 3)].open, lamp);
        Surface first = (Surface)0;
        first.lit = true, first.index = kFirstSurface;
        return abs(shareAt(lit, lamp, q, first).x - here) < 1.5 / 1023.0;
    }
}
// How much of a lamp arrives: its shadow alone, 0 to 1. `lamp`: its place in the frame's list. 1 of one that does not cast.
Amount lampShare(Lit* lit, int2 p, Surface s, inout Near near, uint lamp, bool shines = false) {
    if (!castsShares(lit, lamp) || !s.lit) return Amount(1.0);
    const KeptShare kept = { lit, lamp, shines };
    return fitted(lit, p, s, near, kept, kRings, 0.05).held(0.0, 1.0);
}

AroundLight* aroundOf(Lit* lit) { return (AroundLight*)((Lamp*)(lit->camera + 1) + lit->lamps); }
#ifdef VIEW_ALL_ROUND
bool hasRound(Lit* lit) { return (lit->kinds & 1u << kLampSky) != 0u; }
float3 roundLight(AroundLight* c, Round r, float3 normal) {
    const float3 even = c->overhead.rgb * r.part.x + c->horizon.rgb * r.part.y + c->ground.rgb * r.part.z;
    return even + c->fill.rgb * (max(1.0 + dot(c->lean.xyz, normal), 0.0) * r.part.w);
}
struct KeptRound : IKept {
    Lit* lit;
    float3 normal;
    float whole;
    float at(int2 p, Surface s) { return lightLuminance(roundLight(aroundOf(lit), roundIn(lit->around, p, s, false, normal.z), normal)) / whole; }
    bool same(int2 q, float here) {
        Surface first = (Surface)0;
        first.normal = first.flat = normal, first.lit = true, first.index = kFirstSurface;
        return abs(at(q, first) - here) < 1e-3;
    }
}
#endif
// How much of the light from all round, sky and fill together, is not hidden from the surface: 0 to 1.
Amount openness(Lit* lit, int2 p, Surface s, inout Near near) {
#ifdef VIEW_ALL_ROUND
    if (!hasRound(lit) || uint64_t(lit->around.rest) == 0u) return Amount(1.0);
    const float whole = lightLuminance(roundLight(aroundOf(lit), allArrives(s.normal.z), s.normal));
    if (!(whole > 0.0) || !s.lit) return Amount(1.0);
    const KeptRound kept = { lit, s.normal, whole };
    return fitted(lit, p, s, near, kept, 2u, 0.05).held(0.0, 1.0);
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
float3 restLight(Lit* lit, int2 p, Surface f, uint2 named, Scattering s) {
    s.diffuse = 1.0;
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    Lobe white = lobeOf(s);
    white.matte = 1.0;
    const uint2 mine = lampsFor(lit, drawOf(SHADED, f.triangle));
    const PixelOn pixel = pixelOn(lit, s.position, f.flat);
    float3 light = 0.0;
    for (uint k = 0u; k < lit->lamps; ++k) {
        if (hasLamp(named, k) || !hasLamp(mine, k)) continue;
        const LampLight one = lampLight<kLitLamps>(s, white, lamps[k], pixel);
        if (one.cosine > 0.0) light += one.diffusePart() * shareAt(lit, k, p, f).x;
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
    const uint2 mine = lampsFor(lit, drawOf(SHADED, f.triangle));
    const PixelOn pixel = pixelOn(lit, s.position, f.flat);
    float3 light = 0.0;
    for (uint k = 0u; k < lit->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k], pixel);
        if (one.cosine > 0.0) light += one.mirroredPart() * shareAt(lit, k, p, f).y;
    }
    return light;
}
// Its luminance and how that changes to the next pixel, `x` and `y` being the surface there; the shares fitted, as every
// other number that a step is put over.
float mirrored(Scattering s, Lobe lobe, Lamp lamp, PixelOn pixel) {
    const LampLight one = lampLight<kLitLamps>(s, lobe, lamp, pixel);
    return one.cosine > 0.0 ? lightLuminance(one.mirroredPart()) : 0.0;
}
Amount shine(Lit* lit, int2 p, Surface f, inout Near near, Scattering s, Scattering x, Scattering y) {
    Lamp* lamps = (Lamp*)(lit->camera + 1);
    const Lobe lobe = mirrorOf(lit, s), toX = mirrorOf(lit, x), toY = mirrorOf(lit, y);
    const uint2 mine = lampsFor(lit, drawOf(SHADED, f.triangle));
    const PixelOn pixel = pixelOn(lit, s.position, f.flat);
    Amount light = Amount(0.0);
    for (uint k = 0u; k < lit->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        const float here = mirrored(s, lobe, lamps[k], pixel);
        const Amount one = Amount(here, float2(mirrored(x, toX, lamps[k], pixel), mirrored(y, toY, lamps[k], pixel)) - here);
        if (here > 0.0) light = light + one * lampShare(lit, p, f, near, k, true);
    }
    return light;
}
