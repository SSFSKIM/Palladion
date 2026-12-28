// What arrives at a surface, for a package's shader that answers light with colours of its own (palladion.shader's
// IPaintedSurface): a pass of engine.materials.lit (gather_painted.slang) writes these numbers beside a point's others, and no package's
// code knows where they come from. All of it is light (palladion/light_colour.slang), which the package's side turns back (readArriving).
// A kernel without VIEW_ALL_ROUND takes the light from all round as open.
//
// Such a shader puts a step over the light. A soft shadow's share is found by few rays, and what is grain of a fiftieth in a
// shaded picture tears the edge of a colour by one or two pixels: so its lamps' shares are fitted once more, below.
#pragma once
import palladion.shader;
#include "palladion/light_colour.slang"
#include "lamps_of.slang"
#include "shadows/goes_by.slang"

// Where a surface's light is asked: at its own point; or at a place that its shader states for it, a brush mark's middle say, which
// is told the same light at all its pixels (gather_painted.slang; its rays are cpp/render/shadows/include/palladion/render/shadows/placed.h).
struct PlacedLight {
    uint* places;     // painted_asks.slang's PlacesHead, eight words of which the fifth is how many places there is room for; and eight of each
    uint* shares;     // two words a place, for as many as there is room; and so for each node of lamps
};
static const uint kOwnPlace = 0xffffffffu;
float3 toLampFrom(Lamp lamp, float3 at) { return lamp.kind == kLampRectangle || lamp.kind == kLampSphere ? normalize(lamp.at - at) : lamp.at; }
struct LitSpot {
    bool stated;       // else its own point
    uint place;
    uint* shares;      // PlacedLight's
    uint room;
    float3 position, normal;
    float clear;
    Lit* told;         // whose lamps say which of `shares` is whose, where that is not the surface's own
    SurfaceCamera* middle;  // of the shutter, for a mark only
    Lamp* lamps(Lit* lit) { return (Lamp*)((uint64_t(middle) != 0u ? middle : lit->camera) + 1); }
    // From where a lamp is seen: past what the place's own mark may be hidden by, on the lamp's side.
    float3 from(Lamp lamp) { return !stated ? position : position + normal * (dot(toLampFrom(lamp, position), normal) < 0.0 ? -clear : clear); }
    // How much arrives of what a surface scatters of it (x) and of what it mirrors (y), without a slope. `s`: the surface. Of a frame
    // with more lamps than places are asked for (nodes_hold) it is the surface's own.
    float2 arrives(Lit* lit, int2 p, Surface s, uint lamp) {
        if (!stated) return shareAt(lit, lamp, p, s);
        const uint at = sharesPlace(uint64_t(told) != 0u ? told : lit, lamp);
        if (at == 0u) return (lit->kinds & kManyLit) != 0u ? shareAt(lit, lamp, p, s) : 1.0;
        const uint j = (at - 1u) % 3u;
        return float(shares[2u * ((at - 1u) / 3u * room + place) + (j >> 1)] >> (16u * (j & 1u)) & 65535u) * (1.0 / 65535.0);
    }
};
LitSpot spotOf(float3 position, float3 normal) {
    LitSpot o = (LitSpot)0;
    o.position = position, o.normal = normal;
    return o;
}
LitSpot spotOf(PlacedLight light, uint place) {
    uint* w = light.places + 8u * (1u + place);
    const LitSpot o = { true, place, light.shares, light.places[4], asfloat(uint3(w[0], w[1], w[2])), fromOctahedral(w[3], 16), asfloat(w[4]), (Lit*)0, (SurfaceCamera*)0 };
    return o;
}

// What each lamp's share goes through within the shutter (engine.lamp_changes), of a frame that has such; and room for the further
// records of what arrives, for those points at which it matters (palladion/graph/material_points.slang).
struct ShareChange { uint2* rest; DescriptorHandle<Texture2D<uint2>> first; };
struct ShareChanges {
    uint room, nodes;          // words of every `rest`, by two; how many of `part`
    uint further, furtherRoom; // where the records begin, in words from the first point; how many there may be
    uint* taken;               // and how many there would be
    ShareChange part[8];       // LampShares' order
    uint2 of(uint node, int2 p, Surface s) { return s.index == kFirstSurface ? part[node].first.Load(int3(p, 0)) : s.index < room ? part[node].rest[s.index] : uint2(0u); }
};
static const uint kFurtherStride = 28u;  // words: the weight, and arrivingWords(kMostLamps)
bool changes(ShareChanges* c, int2 p, Surface s) {
    if (uint64_t(c) == 0u) return false;
    uint any = 0u;
    for (uint k = 0u; k < c->nodes; ++k) {
        const uint2 w = c->of(k, p, s);
        any |= w.x | w.y;
    }
    return any != 0u;
}
// The lamp whose share is varied, and all that arrives by it more while it gives the most than while it gives the least.
struct Varied {
    uint lamp;        // its place in the frame's list, or kNoLamp
    GoesBy by;
    float low, high;  // its share, once the mean is known (goesFrom)
    float weight;     // of the greatest in its mean
    Amount together, shine, share;
    float3 rest, highlight;
    float more() { return high - low; }
    // `mean`: the share as it is kept, which stays the mean of what is between the two.
    [mutating] void goesFrom(float mean) {
        low = by.none ? 0.0 : max(mean - by.down, 0.0), high = by.all ? 1.0 : min(mean + by.up, 1.0);
        weight = high > low ? saturate((mean - low) / (high - low)) : 0.0;
    }
};
static const uint kNoLamp = 255u;
Varied variesNot() {
    Varied o;
    o.by = (GoesBy)0;
    o.lamp = kNoLamp, o.low = o.high = o.weight = 0.0, o.together = o.shine = o.share = Amount(0.0), o.rest = o.highlight = 0.0;
    return o;
}

// Something that is kept for each surface of a pixel.
interface IKept {
    float at(int2 p, Surface s);
    float least();  // what it is kept to: two closer than that are the same
    bool alike(int2 p, int2 last, float here);  // whether the two nearest rings' first surfaces all have what it has `here`
    void eight(int2 p, uint2 ring, int2 last, uint on, out float share[8]);  // of a ring's first surfaces, at least of those `on`, a bit each
}
interface IQuick : IKept { float first(int2 q); }  // that of a pixel's first surface is one texture's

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

bool allAlike<K : IQuick>(K kept, int2 p, int2 last, float here) {
    float near16[16];
    [ForceUnroll] for (uint k = 0u; k < 16u; ++k) near16[k] = kept.first(clamp(p + ringAt(ringOf(k >> 3), k & 7u), 0, last));
    bool same = true;
    [ForceUnroll] for (uint k = 0u; k < 16u; ++k) same = same && abs(near16[k] - here) < kept.least();
    return same;
}
void eightOf<K : IQuick>(K kept, int2 p, uint2 ring, int2 last, out float share[8]) {
    [ForceUnroll] for (uint k = 0u; k < 8u; ++k) share[k] = kept.first(clamp(p + ringAt(ring, k), 0, last));
}

// What all that is fitted at a surface shares.
struct Near {
    bool found;
    bool raw;  // affine answer, no slope and no shadow moving through the shutter
    SeenPlane plane;
    int2 last;
}
Near nearOf(Lit* lit) {
    Near n = (Near)0;
    n.last = int2(lit->camera->width, lit->camera->height) - 1;
    return n;
}
// Which of a ring's eight are on the same surface, a bit each; and which of their pixel's surfaces that is. All eight are read at
// once and not each after the one before it: a kernel waits for what it reads far longer than it works on it.
uint ringOn(Surfaces v, Near n, int2 p, uint2 ring, out uint index[8]) {
    uint2 key[8];
    [ForceUnroll] for (uint k = 0u; k < 8u; ++k) key[k] = v.k.Load(int3(clamp(p + ringAt(ring, k), 0, n.last), 0));
    uint on = 0u, others = 0u;
    [ForceUnroll] for (uint k = 0u; k < 8u; ++k) {
        const int2 d = ringAt(ring, k), q = p + d;
        index[k] = kFirstSurface;
        const uint count = any(q < 0) || any(q > n.last) ? 0u : key[k].y >> 28;
        const bool lies = abs(n.plane.along(q, asfloat(key[k].x)) - n.plane.at) < (1.5 + 0.1 * length(float2(d))) * n.plane.pixel && dot(fromOctahedral(key[k].y, 14), n.plane.flat) > 0.9;
        on |= count != 0u && lies ? 1u << k : 0u;
        others |= count > 1u && !lies ? 1u << k : 0u;
    }
    while (others != 0u) {
        const uint k = firstbitlow(others);
        others &= others - 1u;
        const int2 d = ringAt(ring, k);
        uint found;
        if (!continues(v, n.plane, p + d, 1.5 + 0.1 * length(float2(d)), found)) continue;
        on |= 1u << k;
        [ForceUnroll] for (uint j = 0u; j < 8u; ++j)
            if (j == k) index[j] = found;
    }
    return on;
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
//
// Without `Longer`: what is kept alone, and whether it has to be fitted, in `fits`.
Amount fitted<K : IKept, let Longer : bool>(Lit* lit, int2 p, Surface s, inout Near near, K kept, uint rings, float grain, inout bool fits) {
    const float here = kept.at(p, s);
    if (near.raw) return Amount(here);
    if (kept.alike(p, near.last, here)) return Amount(here);  // all or nothing, as nearly everywhere, whatever surface it is
    fits = true;
    if (!Longer) return Amount(here);
    if (!near.found) near.found = true, near.plane = planeOf(lit->camera, p, s);
    const Surfaces seen = lit->surfaces;
    Fit fit = (Fit)0;
    fit.add(0.0, here, 1.0);
    Amount so = Amount(here);
    float2 across = 0.0, there = 0.0, close = float2(4.0 * here, 4.0);  // the change to both sides and how many tell of it; the nearest's sum
    float turns = 0.0, before = here;
    bool even = true;  // of its own surface: beside an outline the first sixteen are of others, too
    for (uint r = 0u; r < rings; ++r) {
        const uint2 ring = ringOf(r);
        const float held = 1.0 / (grain + 0.5 * so.change);
        uint index[8];
        const uint on = ringOn(seen, near, p, ring, index);
        float share[8];
        uint others = 0u;
        [ForceUnroll] for (uint k = 0u; k < 8u; ++k) others |= index[k] != kFirstSurface ? 1u << k : 0u;
        kept.eight(p, ring, near.last, on & ~others, share);
        while (others != 0u) {
            const uint k = firstbitlow(others);
            others &= others - 1u;
            Surface other = s;
            [ForceUnroll] for (uint j = 0u; j < 8u; ++j)
                if (j == k) other.index = index[j];
            const float v = kept.at(p + ringAt(ring, k), other);
            [ForceUnroll] for (uint j = 0u; j < 8u; ++j)
                if (j == k) share[j] = v;
        }
        [ForceUnroll] for (uint k = 0u; k < 8u; ++k) {
            if ((on >> k & 1u) == 0u) continue;
            const int2 d = ringAt(ring, k);
            const bool pair = (k & 1u) != 0u && (on >> (k - 1u) & 1u) != 0u;
            const float v = share[k], off = (v - so.value - dot(so.slope, float2(d))) * held;
            even = even && abs(v - here) < kept.least();
            if (r == 0u) {
                if (pair) turns = max(turns, abs(v + before - 2.0 * here));
                across += (v - here) * float2(d), there += abs(float2(d));
                close += (k < 4u ? 2.0 : 1.0) * float2(v, 1.0);
                before = v;
            }
            fit.add(float2(d), v, r == 0u ? 1.0 : exp(-off * off));  // nothing before the first: they say what the next are held against
        }
        if (r == 1u && even) return Amount(here);
        so = fit.found(0.05);
    }
    turns /= 2.4 * grain;
    const float plane = exp(-turns * turns);
    return Amount(lerp(0.5 * (here + close.x / close.y), so.value, plane), lerp(across / max(there, 1.0), so.slope, plane));
}

struct KeptShare : IQuick {
    LampShareAt share;
    float at(int2 p, Surface s) { return share.at(p, s); }
    float first(int2 q) { return share.first(q); }
    float least() { return 1.5 / 1023.0; }
    bool alike(int2 p, int2 last, float here) { return allAlike(this, p, last, here); }
    void eight(int2 p, uint2 ring, int2 last, uint on, out float share[8]) { eightOf(this, p, ring, last, share); }
}
// The same of a frame of many lamps, of which each neighbour costs more to ask: only those that count, one after the other.
struct KeptMany : IKept {
    Lit* lit;
    Surface own;
    uint lamp;
    bool shines;  // of what the surface mirrors, and not of what it scatters
    float at(int2 p, Surface s) {
        const float2 v = shareAt(lit, lamp, p, s);
        return shines ? v.y : v.x;
    }
    float least() { return 1.5 / 1023.0; }
    // Where the tiles about it say all or nothing of the lamp.
    bool alike(int2 p, int2 last, float here) {
        if (here != 0.0 && here != 1.0) return false;
        for (uint k = 0u; k < 16u; ++k) {
            const int2 q = clamp(p + ringAt(ringOf(k >> 3), k & 7u), 0, last);
            const ManyTile t = lit->many.tiles[uint(q.y >> 3) * lit->many.across + uint(q.x >> 3)];
            const bool open = hasLamp(t.open, lamp);
            bool named = hasLamp(t.part | t.rest, lamp);
            [ForceUnroll] for (uint j = 0u; j < kSlots; ++j) named = named || slotLamp(t.slots, j) == lamp + 1u;
            if (here == 1.0 ? !open : open || named) return false;
        }
        return true;
    }
    void eight(int2 p, uint2 ring, int2 last, uint on, out float share[8]) {
        Surface first = own;
        first.index = kFirstSurface;
        [ForceUnroll] for (uint k = 0u; k < 8u; ++k) share[k] = 0.0;
        while (on != 0u) {
            const uint k = firstbitlow(on);
            on &= on - 1u;
            const float v = at(clamp(p + ringAt(ring, k), 0, last), first);
            [ForceUnroll] for (uint j = 0u; j < 8u; ++j)
                if (j == k) share[j] = v;
        }
    }
}
// How much of a lamp arrives: its shadow alone, 0 to 1. `lamp`: its place in the frame's list. 1 of one that does not cast. `shines`: of
// what the surface mirrors of it, and not of what it scatters.
Amount lampShare<let Longer : bool>(Lit* lit, int2 p, Surface s, LitSpot spot, inout Near near, uint lamp, inout bool fits, bool shines = false) {
    if (spot.stated) {
        const float2 v = spot.arrives(lit, p, s, lamp);
        return Amount(shines ? v.y : v.x);
    }
    if (!s.lit) return Amount(1.0);
    if ((lit->kinds & kManyLit) != 0u) {
        const KeptMany kept = { lit, s, lamp, shines };
        return fitted<KeptMany, Longer>(lit, p, s, near, kept, kRings, 0.05, fits).held(0.0, 1.0);
    }
    const uint place = sharesPlace(lit, lamp);
    if (place == 0u) return Amount(1.0);
    const KeptShare kept = { sharesOf(lit, place) };
    return fitted<KeptShare, Longer>(lit, p, s, near, kept, kRings, 0.05, fits).held(0.0, 1.0);
}

AroundLight* aroundOf(Lit* lit) { return (AroundLight*)((Lamp*)(lit->camera + 1) + lit->lamps); }
#ifdef VIEW_ALL_ROUND
bool hasRound(Lit* lit) { return (lit->kinds & 1u << kLampSky) != 0u; }
// `at`: where. It is taken to be a middling grey, as what it wears is not asked here: that says how much a hollow's sides send it.
float3 roundLight(AroundLight* c, Round r, float3 at, float3 normal) {
    const float3 even = max(c->overhead.rgb * r.part.x + c->horizon.rgb * r.part.y + c->ground.rgb * r.part.z, 0.0);
    return even + filled(c, r, at, normal, .5);
}
struct KeptRound : IQuick {
    LitRound round;
    float4 weight;  // of each part's light, of all of it
    float at(int2 p, Surface s) {
        if (s.index == kFirstSurface) return first(p);
        return s.index < round.room ? dot(aroundOf(round.rest[s.index].xy), weight) : 0.0;
    }
    Knots knots() {
        const Knots o = { round.knots, uint2(round.size & 0xffffu, round.size >> 16) };
        return o;
    }
    bool between(int2 q) { return uint64_t(round.knots) != 0u && !knots().apart(q); }
    float first(int2 q) { return between(q) ? knots().between(q, weight).x : dot(round.part.Load(int3(q, 0)), weight); }
    float least() { return 1e-3; }
    bool alike(int2 p, int2 last, float here) { return allAlike(this, p, last, here); }
    void eight(int2 p, uint2 ring, int2 last, uint on, out float share[8]) { eightOf(this, p, ring, last, share); }
}
#endif
// How much of the light from all round, sky and fill together, is not hidden from the surface: 0 to 1.
Amount openness<let Longer : bool>(Lit* lit, int2 p, Surface s, inout Near near, inout bool fits) {
#ifdef VIEW_ALL_ROUND
    if (!hasRound(lit) || uint64_t(lit->around.rest) == 0u) return Amount(1.0);
    const float3 place = surfacePoint(lit->camera, p, s);
    const float whole = lightLuminance(roundLight(aroundOf(lit), allArrives(s.normal.z), place, s.normal));
    if (!(whole > 0.0) || !s.lit) return Amount(1.0);
    AroundLight* c = aroundOf(lit);
    const float fill = lightLuminance(filled(c, allArrives(s.normal.z), place, s.normal, .5));  // and of what surfaces send on, by as much as is open
    const KeptRound kept = { lit->around, float4(max(lightLuminance(c->overhead.rgb), 0.0), lightLuminance(c->horizon.rgb), lightLuminance(c->ground.rgb), fill) / whole };
    if (s.index == kFirstSurface && kept.between(p)) {  // which has no grain, and says itself how it changes
        const float3 v = kept.knots().between(p, kept.weight);
        return Amount(v.x, v.yz).held(0.0, 1.0);
    }
    return fitted<KeptRound, Longer>(lit, p, s, near, kept, 2u, 0.05, fits).held(0.0, 1.0);
#else
    return Amount(1.0);
#endif
}
// What a white matte surface sends of it.
float3 aroundLight(Lit* lit, int2 p, Surface s, float3 normal) {
#ifdef VIEW_ALL_ROUND
    if (hasRound(lit)) {
        Round r = allArrives(normal.z);
        if (s.lit) r = roundIn(lit->around, p, s, any(normal != s.normal), normal.z);
        return roundLight(aroundOf(lit), r, surfacePoint(lit->camera, p, s), normal);
    }
#endif
    return SHADED->step[0].env.rgb;
}
// And of all lamps but the `named`, a bit each by its place in the frame's list, as much of them as arrives. `s`: metalRough
// of the surface's point, whose own numbers are not asked.
float3 restLight(Lit* lit, int2 p, Surface f, LitSpot spot, uint2 named, Scattering s, inout Varied varied) {
    s.diffuse = 1.0;
    Lamp* lamps = spot.lamps(lit);
    Lobe white = lobeOf(s);
    white.matte = 1.0;
    const uint2 mine = lampsFor(lit, drawOf(SHADED, f.triangle));
    const PixelOn pixel = spot.stated ? pointOn() : pixelOn(lit, s.position, f.flat);
    float3 light = 0.0;
    for (uint k = 0u; k < lit->lamps; ++k) {
        if (hasLamp(named, k) || !hasLamp(mine, k)) continue;
        s.position = spot.from(lamps[k]);
        const LampLight one = lampLight<kLitLamps>(s, white, lamps[k], pixel);
        if (one.cosine <= 0.0) continue;
        if (k == varied.lamp) varied.rest = one.diffusePart() * varied.more();
        light += one.diffusePart() * (k == varied.lamp ? varied.low : spot.arrives(lit, p, f, k).x);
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
float3 highlight(Lit* lit, int2 p, Surface f, LitSpot spot, Scattering s, inout Varied varied) {
    Lamp* lamps = spot.lamps(lit);
    const Lobe lobe = mirrorOf(lit, s);
    const uint2 mine = lampsFor(lit, drawOf(SHADED, f.triangle));
    const PixelOn pixel = spot.stated ? pointOn() : pixelOn(lit, s.position, f.flat);
    float3 light = 0.0;
    for (uint k = 0u; k < lit->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        s.position = spot.from(lamps[k]);
        const LampLight one = lampLight<kLitLamps>(s, lobe, lamps[k], pixel);
        if (one.cosine <= 0.0) continue;
        if (k == varied.lamp) varied.highlight = one.mirroredPart() * varied.more();
        light += one.mirroredPart() * (k == varied.lamp ? varied.low : spot.arrives(lit, p, f, k).y);
    }
    return light;
}
// Its luminance and how that changes to the next pixel, `x` and `y` being the surface there; the shares fitted, as every
// other number that a step is put over.
float mirrored(Scattering s, Lobe lobe, Lamp lamp, PixelOn pixel) {
    const LampLight one = lampLight<kLitLamps>(s, lobe, lamp, pixel);
    return one.cosine > 0.0 ? lightLuminance(one.mirroredPart()) : 0.0;
}
Amount shine<let Longer : bool>(Lit* lit, int2 p, Surface f, LitSpot spot, inout Near near, Scattering s, Scattering x, Scattering y, inout Varied varied, inout bool fits) {
    Lamp* lamps = spot.lamps(lit);
    const Lobe lobe = mirrorOf(lit, s), toX = mirrorOf(lit, x), toY = mirrorOf(lit, y);
    const uint2 mine = lampsFor(lit, drawOf(SHADED, f.triangle));
    const PixelOn pixel = spot.stated ? pointOn() : pixelOn(lit, s.position, f.flat);
    Amount light = Amount(0.0);
    for (uint k = 0u; k < lit->lamps; ++k) {
        if (!hasLamp(mine, k)) continue;
        if (spot.stated) s.position = x.position = y.position = spot.from(lamps[k]);
        const float here = mirrored(s, lobe, lamps[k], pixel);
        const Amount one = Amount(here, float2(mirrored(x, toX, lamps[k], pixel), mirrored(y, toY, lamps[k], pixel)) - here);
        if (here <= 0.0) continue;
        if (k == varied.lamp) varied.shine = one * varied.more();
        light = light + one * (k == varied.lamp ? varied.share : lampShare<Longer>(lit, p, f, spot, near, k, fits, true));
    }
    return light;
}
