//! targets spirv
// Study 16, a trial: the points that a view shows in some of its blocks of 8 x 8 pixels (csPoints), and how much light
// arrives at given points, by many rays each, whichever frame they were seen in (csLight).
#include "../shadows/trace.slang"
#include "../light/lamps.slang"
#include "parts.slang"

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

uint two(float2 v) { return packHalf2x16(v); }
static const float3 kLuma = float3(0.2126, 0.7152, 0.0722);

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
        o.seen = dot(toEye, p.flat) > 0.0 && ((g.scenes & 2u) == 0u || !stopped<false>(g.skyScene, start, toEye, far - 4.0 * p.off, f->mask, hit)) ? 1u : 0u;
    }
    g.light[at] = o;
}
