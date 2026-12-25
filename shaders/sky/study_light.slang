//! targets spirv
// Study 16, a trial: the points that a view shows in some of its blocks of 8 x 8 pixels (csPoints), and how much light
// arrives at given points, by many rays each, whichever frame they were seen in (csLight).
#include "../shadows/trace.slang"
#include "../light/lamps.slang"
#include "parts.slang"

uint two(float2 v) { return packHalf2x16(v); }
struct AroundLight { float4 overhead, horizon, ground, fill, lean; };
struct Seen {
    float3 at;      // relative to the frame's origin
    uint triangle;  // 0: nothing
    float3 flat;
    float depth;
    float3 normal;
    uint word;      // the pixel's surfaces, the first one's samples << 4, lit << 8
    float2 px;
    float side, off;
    uint2 colour, gloss;  // halves: the pixel's, and what of it is mirrored; alpha: all of one surface
};
struct Point {
    float3 at;
    float off;
    float3 flat;
    float side;
    float3 normal;
    uint used;
    float3 base;    // the draw's colour
    float metal;
    float rough;
    uint faceless;
    float pad0, pad1;
};
struct Light {
    uint2 lamps;    // halves: rgb of all lamps as they arrive, what a white matte surface sends; the highlight's luminance
    uint2 round;    // the sky's and the fill's; how much of an even light the surface mirrors, luminance
    float2 px;      // where the frame sees the point
    uint seen;      // 1: it does
    uint open;      // halves: luminance of the lamps with nothing in the way; of sky and fill
    // What the frame's own picture has there, of the pixels about it that are one surface and that one: halves, alpha the weight they have.
    uint2 colour, gloss;
    uint2 sharp;    // the colour by Catmull and Rom's sixteen, where all are; else as `colour`
    uint2 pad;
};
struct Study {
    SurfaceCamera camera;
    float4 x, y, ahead;   // a point's pixel: dot(at - origin, x) / dot(at - origin, ahead)
    AroundLight round;
    uint lamps, rays, roundRays, points;
    uint2 block, blocks;  // px between the blocks, and where the first is
    uint across, hasRound;
    float reach;
    uint mask;
    CastLamp cast[8];
    Lamp lamp[8];
    float4 casts[2];      // by lamp: 1 where it casts
    CastPoint point[2][kPoints];
    float4 way[kPoints];  // about a normal along z, by the cosine
};
struct Push {
    Study* study;
    Seen* seen;
    Point* points;
    Light* light;
    CastScene lampScene;
    CastScene skyScene;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    uint4* others;
    DescriptorHandle<Texture2D<float4>> ow;
    DescriptorHandle<Texture2D<float4>> radiance;
    uint from, scenes;    // of the points; 1: lamps' scene is there, 2: the sky's
};
[[vk::push_constant]] ConstantBuffer<Push> g;

[shader("compute")]
[numthreads(8, 8, 1)]
void csPoints(uint3 id : SV_DispatchThreadID) {
    Study* f = g.study;
    const uint2 b = id.xy / 8u;
    if (any(b >= f->blocks)) return;
    const uint2 p = f->block + b * f->across + id.xy % 8u;
    Seen o = (Seen)0;
    const Surfaces v = { g.others, g.k, g.s, g.more };
    const uint count = all(p < uint2(f->camera.width, f->camera.height)) ? surfaceCount(v, int2(p)) : 0u;
    o.px = float2(p) + .5;
    const float4 gloss = g.ow.Load(int3(int2(p), 0)), sum = g.radiance.Load(int3(int2(p), 0));
    const bool whole = count == 1u && (surfaceAt(v, int2(p), 0u).samples == 15u);
    // Where the light is display-linear the first picture has it, and nothing is mirrored.
    const bool own = all(sum.rgb == 0.0);
    o.colour = uint2(two((own ? gloss : sum).rg), two(float2((own ? gloss : sum).b, whole ? 1.0 : 0.0)));
    o.gloss = own ? 0u : uint2(two(gloss.rg), two(float2(gloss.b, 0.0)));
    if (count != 0u) {
        const Surface s = surfaceAt(v, int2(p), 0u);
        const SurfaceCamera c = f->camera;
        const float2 px = float2(p) + s.place;
        const float3 way = sight(c, px);
        o.at = c.origin + way * s.depth;
        if (c.perspective == 0.0) o.at += c.across * px.x + c.down * px.y;
        o.triangle = s.triangle, o.flat = s.flat, o.normal = s.normal, o.depth = s.depth;
        o.word = count | s.samples << 4 | (s.lit ? 256u : 0u);
        o.px = px;
        o.side = surfacePixel(&f->camera, s);
        const float3 large = max(abs(o.at), abs(c.origin));
        o.off = max(kBits * max(max(large.x, large.y), max(large.z, s.depth)), kAside * o.side);
    }
    g.seen[(b.y * f->blocks.x + b.x) * 64u + (id.y % 8u) * 8u + id.x % 8u] = o;
}

static const float3 kLuma = float3(0.2126, 0.7152, 0.0722);

// Whether pixel `q` is one surface, and that one: `at` and `flat` of its plane there, `side` a pixel's.
bool sameThere(Surfaces v, SurfaceCamera c, int2 q, float3 at, float3 flat, float side) {
    if (any(q < 0) || any(q >= int2(c.width, c.height)) || surfaceCount(v, q) != 1u) return false;
    const Surface s = surfaceAt(v, q, 0u);
    if (s.samples != 15u || dot(s.flat, flat) < .9) return false;
    return abs(dot(surfacePoint(&g.study->camera, q, s) - at, flat)) < 1.5 * side;
}
void readThere(Study* f, float2 px, float3 at, float3 flat, inout Light o) {
    const Surfaces v = { g.others, g.k, g.s, g.more };
    const SurfaceCamera c = f->camera;
    const float side = c.perspective != 0.0 ? c.pixel * dot(at - c.origin, f->ahead.xyz) : c.pixel;
    const float2 t = px - .5, base = floor(t), w = t - base;
    float3 sum = 0.0, gloss = 0.0;
    float all4 = 0.0;
    for (uint k = 0; k < 4; ++k) {
        const int2 d = int2(k & 1u, k >> 1), q = int2(base) + d;
        const float2 one = select(d == 1, w, 1.0 - w);
        const float weight = one.x * one.y;
        if (weight < 1e-3 || !sameThere(v, c, q, at, flat, side)) continue;
        const float4 beside = g.ow.Load(int3(q, 0)), whole = g.radiance.Load(int3(q, 0));
        const bool own = all(whole.rgb == 0.0);
        sum += weight * (own ? beside : whole).rgb, gloss += own ? 0.0 : weight * beside.rgb, all4 += weight;
    }
    if (all4 > 0.0) sum /= all4, gloss /= all4;
    o.colour = uint2(two(sum.rg), two(float2(sum.b, all4))), o.gloss = uint2(two(gloss.rg), two(float2(gloss.b, 0.0)));
    o.sharp = o.colour;
    if (all4 < .998) return;
    float4 a[2];
    const float4 cube[2] = { float4(1.0, w.x, w.x * w.x, w.x * w.x * w.x), float4(1.0, w.y, w.y * w.y, w.y * w.y * w.y) };
    [ForceUnroll] for (uint i = 0; i < 2; ++i)
        a[i] = float4(dot(cube[i], float4(0, -.5, 1, -.5)), dot(cube[i], float4(1, 0, -2.5, 1.5)), dot(cube[i], float4(0, .5, 2, -1.5)), dot(cube[i], float4(0, 0, -.5, .5)));
    float3 more = 0.0;
    for (uint y = 0; y < 4; ++y)
        for (uint x = 0; x < 4; ++x) {
            const int2 q = int2(base) + int2(x, y) - 1;
            if (!sameThere(v, c, q, at, flat, side)) return;
            const float4 beside = g.ow.Load(int3(q, 0)), whole = g.radiance.Load(int3(q, 0));
            more += a[0][x] * a[1][y] * (all(whole.rgb == 0.0) ? beside : whole).rgb;
        }
    o.sharp = uint2(two(more.rg), two(float2(more.b, 1.0)));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csLight(uint3 id : SV_DispatchThreadID) {
    Study* f = g.study;
    const uint at = g.from + id.x;
    if (at >= f->points) return;
    const Point p = g.points[at];
    Light o = (Light)0;
    if (p.used == 0u) {
        g.light[at] = o;
        return;
    }
    const float3 eye = f->camera.perspective != 0.0 ? f->camera.origin : p.at - f->camera.ahead * 1e3;
    const float3 toEye = normalize(eye - p.at);
    // The faces are told towards the camera that saw them; one seen from behind now is still lit on that side.
    const float3 from = p.at + p.flat * p.off * 2.0;
    const Scattering s = metalRough(p.base, p.metal, p.rough, 0.0, p.at, p.normal, dot(toEye, p.normal) > 0.0 ? toEye : p.normal);
    Scattering plain = s;
    plain.diffuse = 1.0;
    Lobe white = lobeOf(plain), lobe = lobeOf(s);
    white.matte = 1.0;
    float3 lamps = 0.0, whole = 0.0;
    float shine = 0.0;
    for (uint l = 0; l < f->lamps; ++l) {
        const LampLight matte = lampLight<1u << kLampDirectional | 1u << kLampSun | 1u << kLampRectangle>(plain, white, f->lamp[l]);
        const LampLight gloss = lampLight<1u << kLampDirectional | 1u << kLampSun>(s, lobe, f->lamp[l]);
        if (!(matte.cosine > 0.0)) continue;
        float share = 1.0;
        if (f->casts[l >> 2][l & 3u] != 0.0 && (g.scenes & 1u) != 0u) {
            const CastLamp c = f->cast[l];
            float sent = 0.0, arrived = 0.0;
            for (uint r = 0; r < f->rays; ++r) {
                float far, weight, hit;
                const float3 way = towards(c, p.at, f->point[c.kind == kCastSun ? 0 : 1][r].lamp, p.normal, far, weight);
                if (weight <= 0.0) continue;
                sent += weight;
                if (!stopped<false>(g.lampScene, from, above(way, p.flat), far - 2.0 * p.off, f->mask, hit)) arrived += weight;
            }
            share = sent > 0.0 ? arrived / sent : 1.0;
        }
        const float3 one = matte.diffusePart();
        lamps += one * share, whole += one;
        if (gloss.cosine > 0.0) shine += dot(gloss.mirroredPart(), kLuma) * share;
    }
    float3 round = 0.0, open = 0.0;
    if (f->hasRound != 0u) {
        const float3 about = facing(p.normal, p.flat);
        const float3 side = normalize(cross(abs(about.z) < .9 ? float3(0, 0, 1) : float3(1, 0, 0), about)), up = cross(about, side);
        const float fillHere = max(1.0 + dot(f->round.lean.xyz, p.normal), 0.0);
        for (uint r = 0; r < f->roundRays; ++r) {
            const float3 w = side * f->way[r].x + up * f->way[r].y + about * f->way[r].z;
            const float3 sky = w.z > 0.0 ? lerp(f->round.horizon.rgb, f->round.overhead.rgb, w.z) : f->round.ground.rgb;
            float hit = 1e9;
            const bool ends = (g.scenes & 2u) != 0u && stopped<true>(g.skyScene, from, above(w, p.flat), 1e6, f->mask, hit);
            const float3 fill = f->round.fill.rgb * fillHere;
            open += sky + fill;
            if (!ends) round += sky;
            round += fill * (ends && hit < f->reach ? .5 * hit / f->reach : 1.0);
        }
        round /= float(f->roundRays), open /= float(f->roundRays);
    }
    o.lamps = uint2(two(lamps.rg), two(float2(lamps.b, shine)));
    o.round = uint2(two(round.rg), two(float2(round.b, dot(lobe.reflected * lobe.bounces, kLuma))));
    o.open = two(float2(dot(whole, kLuma), dot(open, kLuma)));
    const float3 way = p.at - f->camera.origin;
    const float deep = f->camera.perspective != 0.0 ? dot(way, f->ahead.xyz) : 1.0;
    o.px = float2(dot(way, f->x.xyz), dot(way, f->y.xyz)) / deep;
    if (deep > 0.0 && all(o.px >= 0.0) && all(o.px < float2(f->camera.width, f->camera.height))) {
        float hit;
        const float far = length(eye - p.at);
        const float3 start = p.at + (dot(toEye, p.flat) > 0.0 ? p.flat : -p.flat) * p.off * 2.0;
        readThere(f, o.px, p.at, p.flat, o);
        o.seen = dot(toEye, p.flat) > 0.0 && ((g.scenes & 2u) == 0u || !stopped<false>(g.skyScene, start, toEye, far - 4.0 * p.off, f->mask, hit)) ? 1u : 0u;
    }
    g.light[at] = o;
}
