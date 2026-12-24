// Round things and densities as layers: a record each, a list for each tile of 16 x 16 pixels, asked at any pixel and any
// moment (study 3 of the 3D picture). One kernel, compiled in the variants that probe.py names:
//
//   KIND     one kind for the whole list, or -1: each layer says its own
//   FOLD     0  mixed: every layer as if they shared one place (right where all are thin)
//            1  in the list's order, each before the next (right where a tile's layers don't overlap in depth)
//            2  flat things cut the ray; between two cuts each density asks what lies before a few places of what is seen
//               of it. No order is kept anywhere
//            3  marched: many small steps, the picture that the others are held against
//   PLACES   at how many places a layer asks, 1 or 2
//   MOST     the longest list it takes; at a pixel at most DENSE densities and SLOTS flat things
//   CH       1: what a layer lets through is a number; 3: a colour
//   LAMPS    lamps on a shell, 0 for a colour of its own
//   ONCE     a shell is lit at the first moment only
//   DETAIL   octaves of noise that eat into a soft ball's outline, 0 for none; the layer's b says how deep
//   SCATTER  places along a soft ball where its light is worked out, 0 for a glow; GROUP: dimmed by every ball in the list
//
// A layer's space is the unit ball, the tube r <= 1 or the cone r <= z between z = 0 and 1, or a box; one affine map puts
// it in the world. A pixel's ray enters that space as p + (s - at) d, s the depth along the view, so entry and exit come
// out as depths. The map is stated for the ray, one row a moment: that row is all that moves.
struct Row {           // 64 B
    float3 p; float at;       // where the ray through the picture's middle is at the depth `at`, the layer's own
    float3 px; float inv;     // what a unit of x adds to it there; 1 / at
    float3 py; float pad0;
    float3 d; float pad1;     // along the ray, a unit of depth
};
struct Layer {         // 96 B
    float3 colour; float thick;     // a density's: light where nothing shows through; optical depth for a unit of the world
                                    // a shell's: its colour; its opacity
    uint kind; uint flags; float a, b;
    float4 normal[3];               // from the unit space's normal to the world's; the fourths: what a tinted one dims, by colour
    float2 mask; float2 pad;
};
struct Push {
    Layer* layers; Row* rows; uint* tiles; uint* lists; uint2* solids; uint* outAt;
    uint2 size; uint moments; uint steps;
    float2 half_;                   // half the picture at depth 1
    float2 shift;                   // how far solids move in pixels from the first moment to the last
    float4 lampDir[4]; 
    float4 lampLight;
    float4 sky;
    float4 background;              // its fourth: how far the air reaches where nothing solid stands
    float4 right, up, ahead;        // the camera's axes, and its place in their fourths
};
[[vk::push_constant]] ConstantBuffer<Push> g;

#ifndef KIND
#define KIND -1
#endif
#ifndef FOLD
#define FOLD 2
#endif
#ifndef PLACES
#define PLACES 2
#endif
#ifndef MOST
#define MOST 16
#endif
#ifndef LAMPS
#define LAMPS 0
#endif
#ifndef ONCE
#define ONCE 0
#endif
#ifndef SCATTER
#define SCATTER 0
#endif
static const uint kBall = 0, kTube = 1, kCone = 2, kSoft = 3, kHalo = 4, kBeam = 5, kSpot = 6, kHaze = 7, kShaft = 8, kPane = 9;
#if KIND < 0
#define IS(k) (kind == (k))
#define FLATS 1
#define DENSITIES 1
#define BEND 1
#else
#define IS(k) (KIND == (k))
#define FLATS (KIND <= 2 || KIND == 9)
#define DENSITIES !FLATS
#define BEND (KIND == 7)
#endif
#ifndef DENSE
#define DENSE MOST
#endif
#ifndef SLOTS
#define SLOTS (2 * MOST)
#endif
#ifndef CH
#define CH 1
#endif
typedef vector<float, CH> Through;
Through tinted(Layer l) {
#if CH == 3
    return float3(l.normal[0].w, l.normal[1].w, l.normal[2].w);
#else
    return Through(1.0);
#endif
}

// A density on a ray: from where to where it lies, and how thick the stretch in hand is. How much of it lies before a
// place t of its way is one curve for every chord of a soft ball, which doesn't know the chord's length; the others borrow
// it, for the order among densities alone: how thick a stretch is comes from the closed form itself.
struct Dense { float s0, inv, bend, tau; float y0, y1; uint place; float3 light; Through tint; };
// Something without depth: a shell of a ball, a pane.
struct Flat { float s; Through tau; float3 light; };
// Folds 0 and 1 keep nothing of a layer but its share of the sum. The others keep a few layers in registers: an array that
// is reached by a number known only while running goes to memory, which cost several times the arithmetic, so every loop
// over them is written out.
#if FOLD <= 1
struct Items { Through T; float3 light; };
#else
struct Items {
#if DENSITIES
    Dense dense[DENSE];
    uint denses;
#endif
#if FLATS
    Flat flat[SLOTS];
    uint flats;
#endif
};
#endif
void add(inout Items all, Dense i) {
#if FOLD == 0
    all.T += i.tau * i.tint; all.light += i.tau * i.tint * i.light;
#elif FOLD == 1
    const Through t = exp(-i.tau * i.tint);
    all.light += all.T * (1.0 - t) * i.light; all.T *= t;
#elif DENSITIES
    [ForceUnroll] for (uint j = 0; j < DENSE; ++j) if (j == all.denses) all.dense[j] = i;
    ++all.denses;
#endif
}
void add(inout Items all, Flat i) {
#if FOLD == 0
    all.T += i.tau; all.light += i.tau * i.light;
#elif FOLD == 1
    const Through t = exp(-i.tau);
    all.light += all.T * (1.0 - t) * i.light; all.T *= t;
#elif FLATS
    [ForceUnroll] for (uint j = 0; j < SLOTS; ++j) if (j == all.flats) all.flat[j] = i;
    ++all.flats;
#endif
}
float before(float t) { t = saturate(t); return t * t * t * (10.0 + t * (6.0 * t - 15.0)); }
float placeOf(float y) {  // its inverse, within 0.0026
    const float c = pow(max(min(y, 1.0 - y), 1e-9), 1.0 / 3.0);
    const float t = c * (0.48488733 + c * (c * 0.24898433 - 0.01885822));
    return y < 0.5 ? t : 1.0 - t;
}
float partBefore(Dense i, float s) {
    const float t = (s - i.s0) * i.inv;
#if BEND
    if (i.bend != 0.0) return (1.0 - exp(-i.bend * saturate(t))) / (1.0 - exp(-i.bend));
#endif
    return before(t);
}
float placeAt(Dense i, float y) {
#if BEND
    if (i.bend != 0.0) return i.s0 - log(max(1.0 - y * (1.0 - exp(-i.bend)), 1e-12)) / (i.bend * i.inv);
#endif
    return i.s0 + placeOf(y) / i.inv;
}

struct Ray { float3 p, d; float at; float3 px, py; float inv; float length; };
Ray rayOf(Row r, float2 q, float length) {
    Ray o;
    const float3 side = r.px * q.x + r.py * q.y;
    o.p = r.p + side, o.d = r.d + side * r.inv, o.at = r.at, o.px = r.px, o.py = r.py, o.inv = r.inv, o.length = length;
    return o;
}

// ---- densities: the integral between two depths, both measured from the layer's own ----
// DETAIL: a ball whose outline is eaten into by noise, read once, where the ray is nearest its middle, and taken as the
// same along the whole ray, so that the integral stays the ball's.
#ifndef DETAIL
#define DETAIL 0
#endif
static float3 pixelWay;  // from the camera, a unit of depth long
float hash(int3 p) {
    uint3 q = uint3(p) * uint3(1597334673u, 3812015801u, 2798796415u);
    uint n = (q.x ^ q.y ^ q.z) * 1597334673u;
    return float(n >> 8) / 16777216.0;
}
float noise(float3 p) {
    const float3 f = floor(p), t = p - f, u = t * t * (3.0 - 2.0 * t);
    const int3 i = int3(f);
    return lerp(lerp(lerp(hash(i), hash(i + int3(1, 0, 0)), u.x), lerp(hash(i + int3(0, 1, 0)), hash(i + int3(1, 1, 0)), u.x), u.y),
                lerp(lerp(hash(i + int3(0, 0, 1)), hash(i + int3(1, 0, 1)), u.x), lerp(hash(i + int3(0, 1, 1)), hash(i + int3(1, 1, 1)), u.x), u.y), u.z);
}
float eaten(float s) {
    const float3 x = float3(g.right.w, g.up.w, g.ahead.w) + s * pixelWay;
    float sum = 0.0, a = 0.5;
    float3 p = x * 1.6;
#if DETAIL > 0
    [ForceUnroll] for (int i = 0; i < DETAIL; ++i) { sum += a * noise(p); p = p * 2.13 + 17.7; a *= 0.55; }
#endif
    return sum;
}
struct Chord { float mid, h2, k; };
Chord chordOf(float3 p, float3 d) {
    Chord c;
    const float a = dot(d, d);
    c.mid = -dot(p, d) / a;
    const float3 near = p + c.mid * d;
    c.h2 = 1.0 - dot(near, near), c.k = sqrt(a);
    return c;
}
float softSum(float h2, float u0, float u1) {
    float2 u = float2(u0, u1), v = u * u;
    float2 f = u * (h2 * h2 + v * (v * 0.2 - h2 * (2.0 / 3.0)));
    return f.y - f.x;
}
float haloSum(float p, float w, float u0, float u1) {
    float2 f = atan(float2(u0, u1) / p) / p - float2(u0, u1) * w;
    return f.y - f.x;
}
// The stretch inside the tube or the cone, and its ends.
bool cutTube(float3 p, float3 d, bool cone, float zNear, inout float s0, inout float s1) {
    const float m = d.z, z = p.z;
    const float a = d.x * d.x + d.y * d.y - (cone ? m * m : 0.0);
    const float b = p.x * d.x + p.y * d.y - (cone ? z * m : 0.0);
    const float c = p.x * p.x + p.y * p.y - (cone ? z * z : 1.0);
    const float D = b * b - a * c;
    const float q = -(b + (b < 0.0 ? -1.0 : 1.0) * sqrt(max(D, 0.0)));
    const float t0 = q / (abs(a) < 1e-9 ? 1e-9 : a), t1 = c / (abs(q) < 1e-9 ? 1e-9 : q);
    float lo = min(t0, t1), hi = max(t0, t1);
    if (cone && a < 0.0) { if (m > 0.0) lo = hi, hi = 1e9; else hi = lo, lo = -1e9; }
    else if (D <= 0.0) return false;
    const float n = 1.0 / (abs(m) < 1e-9 ? 1e-9 : m);
    const float z0 = (zNear - z) * n, z1 = (1.0 - z) * n;
    s0 = max(s0, max(lo, min(z0, z1))), s1 = min(s1, min(hi, max(z0, z1)));
    return s1 > s0;
}
static const float3 kPlaces = float3(0.1127016654, 0.5, 0.8872983346), kShares = float3(5.0, 8.0, 5.0) / 18.0;
float beamSum(float3 p, float3 d, float s0, float s1) {
    const float3 s = s0 + (s1 - s0) * kPlaces;
    const float3 x = p.x + s * d.x, y = p.y + s * d.y, z = p.z + s * d.z;
    const float3 v = max(1.0 - x * x - y * y, 0.0);
    return dot(kShares, v * v * (1.0 - z)) * (s1 - s0);
}
// Three places set in perspective: 1/z^2 is then exact, and the soft end within half a hundredth.
float spotSum(float3 p, float3 d, float s0, float s1) {
    const float z0 = p.z + s0 * d.z, z1 = p.z + s1 * d.z;
    const float3 near = (1.0 - kPlaces) * z1, far = kPlaces * z0;
    const float3 s = (near * s0 + far * s1) / (near + far);
    const float3 x = p.x + s * d.x, y = p.y + s * d.y, z = p.z + s * d.z;
    const float3 v = max(1.0 - (x * x + y * y) / (z * z), 0.0), e = 1.0 - z * z;
    return dot(kShares, v * v * e * e) * (s1 - s0) / (z0 * z1);
}
// A window's light: along a ray its soft box is a hill of straight lines, up, level and down. The level part is exact; up
// and down get three places each. Where there is no level part they meet at the hill's top.
float3 shaftAt(float3 p, float3 d, float2 soft, float3 s) {
    const float3 x = abs(p.x + s * d.x), y = abs(p.y + s * d.y);
    return saturate(min((1.0 + 0.5 * soft.x - x) / soft.x, (1.0 + 0.5 * soft.y - y) / soft.y)) * (1.0 - (p.z + s * d.z));
}
bool shaftSpan(float3 p, float3 d, float2 soft, inout float s0, inout float s1) {
    d = select(abs(d) < 1e-7, 1e-7, d);
    const float3 i = 1.0 / d;
    const float za = -p.z * i.z, zb = (1.0 - p.z) * i.z;
    const float2 at = -p.xy * i.xy, r = (1.0 + 0.5 * soft) * abs(i.xy);
    s0 = max(max(at.x - r.x, at.y - r.y), max(min(za, zb), s0));
    s1 = min(min(at.x + r.x, at.y + r.y), min(max(za, zb), s1));
    return s1 > s0;
}
float shaftSum(float3 p, float3 d, float2 soft, float s0, float s1) {
    d = select(abs(d) < 1e-7, 1e-7, d);
    const float3 i = 1.0 / d;
    const float2 at = -p.xy * i.xy, k = abs(i.xy), inner = (1.0 - 0.5 * soft) * k;
    float i0 = max(max(at.x - inner.x, at.y - inner.y), s0), i1 = min(min(at.x + inner.x, at.y + inner.y), s1);
    if (i1 <= i0) {
        const float2 lean = 1.0 / (k * soft);
        const float top = (dot(lean, at) + sign(at.y - at.x) * (1.0 / soft.y - 1.0 / soft.x)) / (lean.x + lean.y);
        i0 = clamp(clamp(top, min(at.x, at.y), max(at.x, at.y)), s0, s1);
        i1 = i0;
    }
    return (i1 - i0) * (1.0 - (p.z + d.z * 0.5 * (i0 + i1)))
         + (i0 - s0) * dot(kShares, shaftAt(p, d, soft, s0 + (i0 - s0) * kPlaces))
         + (s1 - i1) * dot(kShares, shaftAt(p, d, soft, i1 + (s1 - i1) * kPlaces));
}

// ---- light on a shell: the engine's (tier1_geometry.slang) ----
float3 litShell(Layer l, float3 n, float3 v) {
#if LAMPS == 0
    return l.colour;
#else
    if (dot(n, v) < 0.0) n = -n;
    const float a = max(l.a * l.a, 0.002), nv = max(dot(n, v), 1e-4), a2 = a * a;
    const float3 f0 = 0.04;
    float3 L = g.sky.rgb * (l.colour * 0.96 + 0.04);
    [ForceUnroll] for (int k = 0; k < LAMPS; ++k) {
        const float3 to = g.lampDir[k].xyz;
        const float nl = dot(n, to);
        if (nl > 0.0) {
            const float3 h = normalize(v + to);
            const float nh = saturate(dot(n, h)), vh = saturate(dot(v, h));
            const float w = 1.0 - vh, w2 = w * w;
            const float3 F = f0 + (1.0 - f0) * (w2 * w2 * w);
            const float e = nh * nh * (a2 - 1.0) + 1.0;
            const float D = a2 / (3.14159265 * e * e);
            const float V = 0.5 / max(nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2), 1e-7);
            L += ((1.0 - F) * l.colour / 3.14159265 + F * (D * V)) * g.lampLight.rgb * nl;
        }
    }
    return L;
#endif
}
float3 worldNormal(Layer l, float3 n) { return normalize(l.normal[0].xyz * n.x + l.normal[1].xyz * n.y + l.normal[2].xyz * n.z); }

// The part of a pixel inside the outline: how far it is from it, in pixels, by what D and its slope say.
float coverage(float D, float2 slope, float bend) {
    const float g1 = dot(slope, slope);
    const float d = 2.0 * D / (sqrt(g1) + sqrt(max(g1 + bend * D, 0.0)) + 1e-20);
    return saturate(0.5 + d);
}

static float bite = 0.0;  // what DETAIL takes from the ball in hand
// ---- a density between two depths: from s0 to s1 of the layer's own, on the ray p + s d ----
// Where it begins and ends on the ray, whatever stands in it.
bool stretchOf(Layer l, uint kind, float3 p, float3 d, float near, float end, out float e0, out float e1) {
    e0 = near; e1 = end;
#if DENSITIES
    if (IS(kSoft) || IS(kHalo)) {
        Chord c = chordOf(p, d);
        c.h2 -= bite;
        if (c.h2 <= 0.0) return false;
        const float h = sqrt(c.h2) / c.k;
        e0 = c.mid - h; e1 = c.mid + h;
        return e1 > near && e0 < end;
    }
    if (IS(kBeam) || IS(kSpot) || IS(kShaft)) {
        e0 = -1e6; e1 = 1e6;
        return (IS(kShaft) ? shaftSpan(p, d, l.mask, e0, e1) : cutTube(p, d, IS(kSpot), IS(kSpot) ? l.a : 0.0, e0, e1)) && e1 > near && e0 < end;
    }
#endif
    return true;
}
float amount(Layer l, uint kind, float3 p, float3 d, float s0, float s1) {
#if DENSITIES
    if (IS(kSoft) || IS(kHalo)) {
        Chord c = chordOf(p, d);
        c.h2 -= bite;
        const float h = sqrt(max(c.h2, 0.0));
        const float u0 = clamp(c.k * (s0 - c.mid), -h, h), u1 = clamp(c.k * (s1 - c.mid), -h, h);
        const float rim = 1.0 + l.a * l.a;
        return max(IS(kSoft) ? softSum(c.h2, u0, u1) : haloSum(sqrt(rim - c.h2), 1.0 / rim, u0, u1), 0.0) / c.k;
    }
    if (IS(kBeam)) return beamSum(p, d, s0, s1);
    if (IS(kSpot)) return spotSum(p, d, s0, s1);
    if (IS(kHaze)) {
        const float fall = clamp(d.z * (s1 - s0), -60.0, 60.0);
        return exp(-(p.z + s0 * d.z)) * (abs(fall) < 1e-3 ? 1.0 - 0.5 * fall : (1.0 - exp(-fall)) / fall) * (s1 - s0);
    }
    if (IS(kShaft)) return shaftSum(p, d, l.mask, s0, s1);
#endif
    return 0.0;
}

#ifndef GROUP
#define GROUP 0
#endif
static uint listFirst, listCount, listMoment;  // for GROUP: the pixel's list again
static float2 listAt;
#if DENSITIES
void askDense(Layer l, uint kind, uint place, Ray r, float near, float end, inout Items all) {
    Dense i;
    float e0, e1;
#if DETAIL > 0
    const Chord whole = chordOf(r.p, r.d);
    if (whole.h2 <= 0.0) return;
    bite = l.b * max(eaten(r.at + whole.mid - 0.6 * sqrt(whole.h2) / whole.k) - 0.3, 0.0);
#endif
    if (!stretchOf(l, kind, r.p, r.d, near, end, e0, e1)) return;
    const float a = max(e0, near), b = min(e1, end);
    i.tau = min(l.thick * r.length * amount(l, kind, r.p, r.d, a, b), 80.0);
    if (!(i.tau > 0.0)) return;
    i.s0 = e0 + r.at; i.inv = 1.0 / max(e1 - e0, 1e-9);
    i.bend = 0.0;
#if BEND
    if (IS(kHaze)) { i.bend = clamp(r.d.z * (e1 - e0), -60.0, 60.0); if (abs(i.bend) < 1e-3) i.bend = 1e-3; }
#endif
    i.y0 = a > e0 ? partBefore(i, a + r.at) : 0.0; i.y1 = b < e1 ? partBefore(i, b + r.at) : 1.0;
    i.place = place; i.light = l.colour; i.tint = tinted(l);
#if SCATTER > 0
    // Places at even shares of what is seen; at each the way to the lamp in closed form.
    const float3 to = g.lampDir[0].xyz;
    const float3 toUnit = float3(dot(l.normal[0].xyz, to), dot(l.normal[1].xyz, to), dot(l.normal[2].xyz, to));
    const float seen = 1.0 - exp(-i.tau);
    float lit = 0.0;
    [ForceUnroll] for (int k = 0; k < SCATTER; ++k) {
        const float y = i.y0 - log(max(1.0 - (float(k) + 0.5) / float(SCATTER) * seen, 1e-9)) / max(i.tau, 1e-6) * (i.y1 - i.y0);
        const float3 at = r.p + (placeAt(i, y) - r.at) * r.d;
#if GROUP
        // the way through every ball of the cloud, all of which are in the tile's list
        float way = 0.0;
        const float s = placeAt(i, y);
        for (uint j = 0; j < listCount; ++j) {
            const uint id = g.lists[listFirst + j];
            const Layer o = g.layers[id];
            const Ray there = rayOf(g.rows[id * g.moments + listMoment], listAt, r.length);
            const Chord cl = chordOf(there.p + (s - there.at) * there.d, float3(dot(o.normal[0].xyz, to), dot(o.normal[1].xyz, to), dot(o.normal[2].xyz, to)));
            const float hl = sqrt(max(cl.h2, 0.0));
            way += o.thick * softSum(cl.h2, clamp(-cl.k * cl.mid, -hl, hl), hl) / cl.k;
        }
        lit += exp(-way);
#else
        const Chord cl = chordOf(at, toUnit);
        const float hl = sqrt(max(cl.h2, 0.0));
        lit += exp(-l.thick * softSum(cl.h2, clamp(-cl.k * cl.mid, -hl, hl), hl) / cl.k);
#endif
    }
    i.light = l.colour * (g.sky.rgb + g.lampLight.rgb * (lit / float(SCATTER)));
#endif
    add(all, i);
}
#endif

#if FLATS
void putFlat(inout Items all, float s, float cover, float opacity, Layer l, float3 light, float share) {
    Flat f;
    // tinted: what it dims, of its opacity, by colour
    const Through T = 1.0 - opacity * tinted(l);
    f.s = s; f.light = light;
    f.tau = -share * log(max(1.0 - cover * (1.0 - T), 1e-6));
    add(all, f);
}
// A flat thing or the two shells of a round one: where the ray passes them, how much of the pixel lies within the outline.
void askFlat(Layer l, uint kind, Ray r, float near, float end, float2 q, float2 pixel, inout Items all, inout float3 kept[2], bool first) {
    const float3 p = r.p, d = r.d, dx = r.px * r.inv, dy = r.py * r.inv;
    const float3 v = -normalize(g.right.xyz * (q.x * g.half_.x) + g.up.xyz * (q.y * g.half_.y) + g.ahead.xyz);
    if (IS(kPane)) {
        const float n = 1.0 / (abs(d.z) < 1e-9 ? 1e-9 : d.z), t = -p.z * n;
        if (t <= near || t >= end) return;
        const float2 at = p.xy + t * d.xy;
        // how the point goes from pixel to pixel
        const float3 mx = r.px + t * dx, my = r.py + t * dy;
        const float2 gx = (mx.xy - d.xy * (mx.z * n)) * pixel.x, gy = (my.xy - d.xy * (my.z * n)) * pixel.y;
        float cover;
        if (l.b != 0.0) {
            const float radius = max(length(at), 1e-6);
            cover = saturate(0.5 + (1.0 - radius) * radius / max(length(float2(dot(at, gx), dot(at, gy))), 1e-12));
        } else {
            const float2 c = saturate(0.5 + (1.0 - abs(at)) / max(sqrt(gx * gx + gy * gy), 1e-12));
            cover = c.x * c.y;
        }
        if (cover <= 0.0) return;
        if (ONCE == 0 || first) kept[0] = litShell(l, worldNormal(l, float3(0.0, 0.0, 1.0)), v);
        putFlat(all, t + r.at, cover, l.thick, l, kept[0], 1.0);
        return;
    }
    if (!(IS(kBall) || IS(kTube) || IS(kCone))) return;
    const bool ball = IS(kBall), cone = IS(kCone);
    const float3 w = ball ? float3(1.0) : float3(1.0, 1.0, cone ? -1.0 : 0.0);
    const float one = cone ? 0.0 : 1.0;
    const float a = dot(d * w, d), b = dot(p * w, d), c = dot(p * w, p) - one;
    const float D = b * b - a * c;
    // the outline's distance, from D's slope in x and y
    const float2 as = 2.0 * float2(dot(dx, d * w), dot(dy, d * w));
    const float2 bs = float2(dot(r.px * w, d) + dot(p * w, dx), dot(r.py * w, d) + dot(p * w, dy));
    const float2 cs = 2.0 * float2(dot(r.px * w, p), dot(r.py * w, p));
    const float2 slope = (2.0 * b * bs - as * c - a * cs) * pixel;
    float cover = coverage(D, slope, ball ? 4.0 * dot(r.px, r.px) * a * pixel.x * pixel.x : 0.0);
    if (cover <= 0.0) return;
    const float root = sqrt(max(D, 0.0));
    const float ia = 1.0 / (abs(a) < 1e-9 ? 1e-9 : a);
    float t0 = (-b - root) * ia, t1 = (-b + root) * ia;
    if (t0 > t1) { const float x = t0; t0 = t1; t1 = x; }
    float3 n0 = (p + t0 * d) * w, n1 = (p + t1 * d) * w;
    if (!ball) {
        if (cone && a < 0.0) {  // the ray runs within both halves at its ends; the half with z > 0 is meant
            if (d.z > 0.0) { t0 = t1; n0 = n1; t1 = 1e9; } else { t1 = t0; n1 = n0; t0 = -1e9; }
        }
        // its flat ends
        const float m = 1.0 / (abs(d.z) < 1e-9 ? 1e-9 : d.z);
        const float za = -p.z * m, zb = (1.0 - p.z) * m;
        const float z0 = min(za, zb), z1 = max(za, zb);
        const float3 flatEnd = float3(0.0, 0.0, 1.0);
        const bool capped = z0 > t0 || z1 < t1;
        if (z0 > t0) { t0 = z0; n0 = flatEnd; }
        if (z1 < t1) { t1 = z1; n1 = flatEnd; }
        // how the entry and the exit go from pixel to pixel: along the plane that each one touches
        const float2 e0 = -float2(dot(n0, r.px + t0 * dx), dot(n0, r.py + t0 * dy)) / dot(n0, d);
        const float2 e1 = -float2(dot(n1, r.px + t1 * dx), dot(n1, r.py + t1 * dy)) / dot(n1, d);
        const float2 e = (e1 - e0) * pixel;
        if (capped) cover = min(cover, saturate(0.5 + (t1 - t0) / max(length(e), 1e-12)));
        if (cover <= 0.0) return;
    }
    if (ONCE == 0 || first) {
        kept[0] = litShell(l, worldNormal(l, n0), v);
        kept[1] = litShell(l, worldNormal(l, n1), v);
    }
    // Both shells share the pixel's part, so that together they cover what the outline covers.
    const float both = 1.0 - (1.0 - l.thick) * (1.0 - l.thick);
    if (t0 > near && t0 < end) putFlat(all, t0 + r.at, cover, both, l, kept[0], 0.5);
    if (t1 > near && t1 < end) putFlat(all, t1 + r.at, cover, both, l, kept[1], 0.5);
}
#endif

struct Over { float3 light; Through T; };
#if DENSITIES && FOLD >= 2
// The densities of one stretch, laid on what is behind it. Each asks how much of the others lies before one or two places
// of what is seen of it; together they take what the whole stretch takes, which is exact.
void foldDense(inout Items all, inout Over o) {
#if DENSE > 1
    if (all.denses == 1) {
#endif
        const Through t = exp(-all.dense[0].tau * all.dense[0].tint);
        o.light += o.T * (1.0 - t) * all.dense[0].light;
        o.T *= t;
#if DENSE > 1
        return;
    }
    Through tau = 0.0, sum = 0.0;
    float3 light = 0.0;
    [ForceUnroll] for (uint i = 0; i < DENSE; ++i) {
        if (i >= all.denses) break;
        const Dense a = all.dense[i];
        if (a.tau <= 0.0) continue;
        const float gone = 1.0 - exp(-a.tau), per = (a.y1 - a.y0) / a.tau;
        vector<float, PLACES> s;
#if PLACES == 2
        s[0] = placeAt(a, a.y0 - log(max(1.0 - 0.2113249 * gone, 1e-9)) * per);
        s[1] = placeAt(a, a.y0 - log(max(1.0 - 0.7886751 * gone, 1e-9)) * per);
#else
        s[0] = placeAt(a, a.y0 - log(max(1.0 - 0.5 * gone, 1e-9)) * per);
#endif
        Through front[PLACES];
        [ForceUnroll] for (int k = 0; k < PLACES; ++k) front[k] = 0.0;
        [ForceUnroll] for (uint j = 0; j < DENSE; ++j) {
            if (j == i || j >= all.denses) continue;
            const Dense c = all.dense[j];
            const Through each = c.tint * (c.tau / max(c.y1 - c.y0, 1e-9));
            [ForceUnroll] for (int k = 0; k < PLACES; ++k) front[k] += each * clamp(partBefore(c, s[k]) - c.y0, 0.0, max(c.y1 - c.y0, 1e-9));
        }
        Through w = 0.0;
        [ForceUnroll] for (int k = 0; k < PLACES; ++k) w += exp(-front[k]);
        w *= (1.0 - exp(-a.tau * a.tint)) / float(PLACES);
        light += w * a.light;
        sum += w;
        tau += a.tau * a.tint;
    }
    const Through T = exp(-tau);
    o.light += o.T * light * ((1.0 - T) / max(sum, 1e-9));
    o.T *= T;
#endif
}
#endif

// The light that comes from the layers, and what they let through.
Over fold(inout Items all, float near, float end, uint firstOf, uint m, float2 at, float length_) {
    Over o;
    o.light = 0.0; o.T = 1.0;
#if FOLD == 0
    o.T = exp(-all.T);
    o.light = all.light * ((1.0 - o.T) / max(all.T, 1e-7));
#elif FOLD == 1
    o.T = all.T; o.light = all.light;
#elif FLATS
    float from = near;
    uint done = 0xffffffffu;  // of two at one depth the earlier in the list is in front
    for (uint n = 0; n <= all.flats; ++n) {
        Flat next;
        next.s = end; next.tau = 0.0; next.light = 0.0;
        uint which = 0xffffffffu;
        [ForceUnroll] for (uint j = 0; j < SLOTS; ++j) {
            const float s = all.flat[j].s;
            const bool left = j < all.flats && (n == 0 || s > from || (s == from && j > done));
            if (left && s < next.s) { next = all.flat[j]; which = j; }
        }
#if DENSITIES
        if (all.denses != 0) {
            bool any = false;
            [ForceUnroll] for (uint i = 0; i < DENSE; ++i) {
                if (i >= all.denses) break;
                const Dense a = all.dense[i];
                const float e1 = a.s0 + 1.0 / a.inv, s0 = max(max(from, a.s0), near), s1 = min(next.s, e1);
                all.dense[i].tau = 0.0;
                if (s1 <= s0) continue;
                const uint id = g.lists[firstOf + a.place];
                const Layer l = g.layers[id];
                const Ray r = rayOf(g.rows[id * g.moments + m], at, length_);
                all.dense[i].tau = min(l.thick * r.length * amount(l, l.kind, r.p, r.d, s0 - r.at, s1 - r.at), 80.0);
                all.dense[i].y0 = partBefore(a, s0); all.dense[i].y1 = partBefore(a, s1);
                any = any || all.dense[i].tau > 0.0;
            }
            if (any) foldDense(all, o);
        }
#endif
        if (which == 0xffffffffu) break;
        const Through t = exp(-next.tau);
        o.light += o.T * (1.0 - t) * next.light;
        o.T *= t;
        from = next.s; done = which;
    }
#else
    if (all.denses != 0) foldDense(all, o);
#endif
    return o;
}

#if FOLD == 3
float density(Layer l, uint kind, float3 x) {
    const float r2 = x.x * x.x + x.y * x.y, q = r2 + x.z * x.z;
    if (IS(kSoft)) return pow(max(1.0 - q, 0.0), 2.0);
    if (IS(kHalo)) return q < 1.0 ? 1.0 / (q + l.a * l.a) - 1.0 / (1.0 + l.a * l.a) : 0.0;
    if (IS(kBeam)) return x.z > 0.0 && x.z < 1.0 ? pow(max(1.0 - r2, 0.0), 2.0) * (1.0 - x.z) : 0.0;
    if (IS(kSpot)) return x.z > l.a && x.z < 1.0 ? pow(max(1.0 - r2 / (x.z * x.z), 0.0), 2.0) * pow(1.0 - x.z * x.z, 2.0) / (x.z * x.z) : 0.0;
    if (IS(kHaze)) return exp(-clamp(x.z, -60.0, 60.0));
    if (IS(kShaft)) {
        const float2 ramp = saturate((1.0 + 0.5 * l.mask - abs(x.xy)) / l.mask);
        return x.z > 0.0 && x.z < 1.0 ? min(ramp.x, ramp.y) * (1.0 - x.z) : 0.0;
    }
    return 0.0;
}
#endif

float3 unpackLight(uint w) { return float3(w & 511u, w >> 9 & 511u, w >> 18 & 511u) * exp2(float(int(w >> 27) - 24)); }
float3 encode(float3 x) { return select(x <= 0.0031308, 12.92 * x, 1.055 * pow(max(x, 0.0031308), 1.0 / 2.4) - 0.055); }
// AgX, by Wrensch's polynomial: only the pictures' look, the same work in every variant.
float3 look(float3 c) {
    const float3x3 to = { 0.8424790622, 0.0784335999, 0.0792237451, 0.0423282422, 0.8784686364, 0.0791661274, 0.0423756549, 0.0784336000, 0.8791429737 };
    const float3x3 from = { 1.1968790051, -0.0980208811, -0.0990297440, -0.0528968517, 1.1519031299, -0.0989611768, -0.0529716355, -0.0980434501, 1.1510736726 };
    c = saturate((log2(max(mul(to, c), 1e-10)) + 12.47393) / 16.5);
    const float3 x2 = c * c, x4 = x2 * x2;
    c = 15.5 * x4 * x2 - 40.14 * x4 * c + 31.96 * x4 - 6.868 * x2 * c + 0.4298 * x2 + 0.1191 * c - 0.00232;
    c = pow(max(c, 0.0), 1.35);
    return pow(saturate(mul(from, c)), 2.2);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID) {
    const uint2 px = id.xy;
    if (any(px >= g.size)) return;
    const uint tilesAcross = (g.size.x + 15) / 16;
    const uint head = g.tiles[(group.y >> 1) * tilesAcross + (group.x >> 1)];
    const uint firstOf = head & 0xffffffu, count = min(head >> 24, uint(MOST));
    const float2 q = (float2(px) + 0.5) / float2(g.size) * 2.0 - 1.0;  // -1 to 1 over the picture
    const float2 at = q * float2(1.0, -1.0);
    const float2 pixel = 2.0 / float2(g.size);
    pixelWay = g.right.xyz * (at.x * g.half_.x) + g.up.xyz * (at.y * g.half_.y) + g.ahead.xyz;
    const float length_ = sqrt(1.0 + dot(at * g.half_, at * g.half_));
    float3 S = 0.0, O = 0.0;
    float W = 0.0;
#if ONCE && FLATS
    float3 lit[2 * MOST];
#endif
    for (uint m = 0; m < g.moments; ++m) {
        const int2 from = clamp(int2(float2(px) + g.shift * (float(m) / float(max(g.moments, 2u) - 1u))), int2(0), int2(g.size) - 1);
        const uint2 solid = g.solids[uint(from.y) * g.size.x + uint(from.x)];
        const float depth = asfloat(solid.x);
        const float near = 0.02;
        Over over;
        over.light = 0.0; over.T = 1.0;
#if FOLD == 3
        // what every density has along the ray, in many small steps up to the solid or the farthest layer
        const float end = min(depth, g.background.w);
        for (uint i = 0; i < g.steps; ++i) {
            const float s = near + (end - near) * (float(i) + 0.5) / float(g.steps);
            float rho = 0.0;
            float3 light = 0.0;
            for (uint k = 0; k < count; ++k) {
                const uint which = g.lists[firstOf + k];
                const Layer l = g.layers[which];
                const Ray r = rayOf(g.rows[which * g.moments + m], at, length_);
                const float v = l.thick * density(l, l.kind, r.p + (s - r.at) * r.d);
                rho += v; light += v * l.colour;
            }
            const float dt = rho * length_ * (end - near) / float(g.steps);
            if (dt > 0.0) { over.light += over.T * (1.0 - exp(-dt)) * light / rho; over.T *= exp(-dt); }
        }
#else
        if (count != 0) {
            listFirst = firstOf; listCount = count; listMoment = m; listAt = at;
            Items all;
#if FOLD == 0
            all.T = 0.0; all.light = 0.0;
#elif FOLD == 1
            all.T = 1.0; all.light = 0.0;
#else
#if DENSITIES
            all.denses = 0;
#endif
#if FLATS
            all.flats = 0;
#endif
#endif
            for (uint k = 0; k < count; ++k) {
                const uint which = g.lists[firstOf + k];
                const Layer l = g.layers[which];
                const uint kind = l.kind;
                const Ray r = rayOf(g.rows[which * g.moments + m], at, length_);
#if DENSITIES
                if (KIND >= 0 || (kind >= kSoft && kind <= kShaft)) {
                    askDense(l, kind, k, r, near - r.at, min(depth, g.background.w) - r.at, all);
                    continue;
                }
#endif
#if FLATS
#if ONCE
                float3 kept[2] = { float3(0.0), float3(0.0) };
                [ForceUnroll] for (uint j = 0; j < MOST; ++j) if (j == k) { kept[0] = lit[2 * j]; kept[1] = lit[2 * j + 1]; }
                askFlat(l, kind, r, near - r.at, depth - r.at, at, pixel, all, kept, m == 0);
                if (m == 0) [ForceUnroll] for (uint j = 0; j < MOST; ++j) if (j == k) { lit[2 * j] = kept[0]; lit[2 * j + 1] = kept[1]; }
#else
                float3 kept[2];
                askFlat(l, kind, r, near - r.at, depth - r.at, at, pixel, all, kept, true);
#endif
#endif
            }
            over = fold(all, near, min(depth, g.background.w), firstOf, m, at, length_);
        }
#endif
        S += over.light;
        const float T = dot(over.T, 1.0 / float(CH));
        W += 1.0 - T;
        const float3 c = unpackLight(solid.y);
        if (depth < 1e8) { S += over.T * c; W += T; }
        else O += over.T * g.background.rgb;
    }
    const float n = 1.0 / float(g.moments);
    S *= n, W *= n, O *= n;
#ifdef RAW  // what the layers cover, for the outlines' test
    g.outAt[px.y * g.size.x + px.x] = uint(saturate(1.0 - O.x) * 1048575.0 + 0.5);
    return;
#endif
    const float3 shown = O + (W > 1e-6 ? W * look(S / W) : float3(0.0));
    const uint3 code = uint3(saturate(encode(shown)) * 1023.0 + 0.5);
    g.outAt[px.y * g.size.x + px.x] = code.r | code.g << 10 | code.b << 20;
}
