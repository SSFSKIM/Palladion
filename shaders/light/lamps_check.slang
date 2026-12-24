// Runs lamps.slang on cases a test states (csLamps), on a picture (csPicture) and for its time (csCost).
#include "today.slang"
#include "lamps.slang"

struct Case {
    float3 position;
    float metal;
    float3 normal;
    float roughness;
    float3 eye;
    uint pad;
    float3 base;
    uint pad1;
    Lamp lamp;
};
struct Result {
    float4 diffuse;   // w: the share of the half-sphere round the normal that a rectangle fills
    float4 mirrored;  // w: the share of the lobe it fills
    float4 total;     // of csLamps: widthInPixel, the width it was given, the same with an image's and an author's share, and towardsViewer's cosine. Of csTotal: emission, a constant environment and the lamp; and csToday, the same by today's
    float4 bounces;   // of the lobe, in red: bounces, reflected; what bounces would be for f0 = 1; the mean
};
struct CasePush {
    Case* cases;
    Result* results;
    uint4* lobes;
    uint count;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<CasePush> gCases;

[shader("compute")]
[numthreads(64, 1, 1)]
void csLamps(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCases.count) return;
    const Case c = gCases.cases[t.x];
    const LobeTableAt table = { gCases.lobes };
    const float3 emitted = float3(0.0625, 0.03, 0.2);
    Result r;

    // Today's shading normalizes the normal it interpolated and the way to the camera; so does this.
    const float3 n = normalize(c.normal);
    const float3 v = normalize(c.eye - c.position);
    const Scattering s = metalRough(c.base, c.metal, c.roughness, emitted, c.position, n, v);
    const Lobe lobe = lobeOf(s, table);
    const LampLight light = lampLight<kLampAll>(s, lobe, c.lamp);
    r.diffuse = float4(light.diffusePart(), 0.0);
    r.mirrored = float4(light.mirroredPart(), 0.0);
    r.bounces = float4(lobe.bounces.x, lobe.reflected.x, manyBounces(mirrorShares(s.nv, s.width), 1.0).x, lobe.mean);

    const float3 at = c.lamp.at - s.position, x = c.lamp.x, y = c.lamp.y;
    if (c.lamp.kind == kLampRectangle) {
        r.diffuse.w = dot(fluxAbove(at, x, y, float3(dot(n, at), dot(n, x), dot(n, y)), n), n);
        const float3 a = float3(dot(lobe.row0, at), dot(lobe.row1, at), dot(lobe.row2, at));
        const float3 b = float3(dot(lobe.row0, x), dot(lobe.row1, x), dot(lobe.row2, x));
        const float3 d = float3(dot(lobe.row0, y), dot(lobe.row1, y), dot(lobe.row2, y));
        r.mirrored.w = fluxAbove(a, b, d, float3(a.z, b.z, d.z), float3(0.0, 0.0, 1.0)).z;
    }

    // The lamp's two axes stand for a change of the normal here, its place for what an image and an author add; a test of
    // it states an even lamp.
    const Footprint f = { float3(0.0), float3(0.0), c.lamp.x, c.lamp.y };
    r.total = float4(widthInPixel(s.width, f), s.width, widthInPixel(s.width, normalsApart(f) + c.lamp.at.x, c.lamp.at.y), dot(towardsViewer(c.lamp.at, v), v));
    gCases.results[t.x] = r;
}

// A pixel under one directional lamp, as a kernel shades it and as today's fragment shader does. Each stands alone, as it
// will: a compiler that may contract does so by what else a kernel computes.
static const float3 kEmitted = float3(0.0625, 0.03, 0.2);
static const float3 kAround = float3(0.3, 0.4, 0.55);

[shader("compute")]
[numthreads(64, 1, 1)]
void csTotal(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCases.count) return;
    const Case c = gCases.cases[t.x];
    const Scattering s = metalRough(c.base, c.metal, c.roughness, kEmitted, c.position, normalize(c.normal), normalize(c.eye - c.position));
    const Lobe lobe = lobeOf(s);
    float3 sum = s.emitted;
    sum += evenLight(s, lobe, kAround).total();
    sum += lampLight<1u << kLampDirectional>(s, lobe, c.lamp).total();
    gCases.results[t.x].total = float4(sum, 0.0);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csToday(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCases.count) return;
    const Case c = gCases.cases[t.x];
    DrawRec d;
    d.base = float4(c.base, 1.0);
    d.emission = float4(kEmitted, c.roughness);
    d.params = float4(c.metal, 0.0, 0.0, 0.0);
    d.meta = uint4(0u);
    gScene.step.camPos = float4(c.eye, 1.0);
    gScene.step.env = float4(kAround, 0.0);
    gScene.step.lightDir[0] = float4(c.lamp.at, 0.0);
    [ForceUnroll] for (int k = 1; k < 8; ++k) gScene.step.lightDir[k] = float4(0.0);  // even light: no slope by the normal (openLight)
    gScene.step.lightE[0] = float4(c.lamp.light, 0.0);
    gCases.results[t.x].total = float4(sceneRadiance<1>(d, c.position, c.normal, true), 0.0);
}

// Glass is shaded in a fragment shader: the same functions there. Compiled, not run.
struct Glass {
    float4 clip : SV_Position;
    float3 position : WORLDPOS;
    float3 normal : NORMAL;
};
[shader("fragment")]
float4 fsLamps(Glass i) : SV_Target0 {
    const Case c = gCases.cases[0];
    const LobeTableAt table = { gCases.lobes };
    const float3 n = normalize(i.normal);
    Footprint f = { ddx(i.position), ddy(i.position), ddx(n), ddy(n) };
    Scattering s = metalRough(c.base, c.metal, c.roughness, float3(0.0), i.position, n, normalize(c.eye - i.position));
    s.width = widthInPixel(s.width, f);
    return float4(lampLight<kLampAll>(s, lobeOf(s, table), c.lamp).total(), 1.0);
}

// ---- a picture: matte and metal balls and a rounded box on a floor under rectangle lamps ----------------------------

struct Ball {
    float3 middle;
    float radius;
    float3 base;
    float roughness;
    float metal;
    float corner;  // above 0: a box with this rounding, `radius` its half side
    float2 pad;
};
struct PicturePush {
    float4* pixels;
    Ball* balls;
    Lamp* lamps;
    uint4* lobes;
    uint2 extent;
    uint2 rows;      // of the picture, from and to
    uint ballCount;
    uint lampCount;
    uint samples;    // 0: lamps.slang. Else rays a pixel and lamp, summed by brute force
    uint floor;      // 0 matte, 1 metal, 2 dark and glossy
};
[[vk::push_constant]] ConstantBuffer<PicturePush> gPicture;

uint scramble(inout uint state) {
    state = state * 747796405u + 2891336453u;
    uint w = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (w >> 22u) ^ w;
}
float draw(inout uint state) { return float(scramble(state) >> 8u) * 5.9604645e-8; }

float boxAt(float3 p, float side, float corner) {
    float3 q = abs(p) - (side - corner);
    return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0) - corner;
}

bool seen(float3 eye, float3 way, out Scattering s) {
    s = {};
    float near = 1e9;
    float3 n = 0.0, base = 0.5;
    float metal = 0.0, rough = 0.5;
    for (uint i = 0; i < gPicture.ballCount; ++i) {
        const Ball b = gPicture.balls[i];
        float3 o = eye - b.middle;
        float h = dot(o, way), reach = b.corner > 0.0 ? b.radius * 1.75 : b.radius;
        float under = h * h - dot(o, o) + reach * reach;
        if (under < 0.0) continue;
        float t = -h - sqrt(under);
        float3 normal;
        if (b.corner > 0.0) {
            // The box is turned a little about the vertical.
            const float2 turn = float2(0.8775826, 0.4794255);
            float3 p = o + way * t;
            p = float3(turn.x * p.x + turn.y * p.y, turn.x * p.y - turn.y * p.x, p.z);
            const float3 w = float3(turn.x * way.x + turn.y * way.y, turn.x * way.y - turn.y * way.x, way.z);
            float gone = 0.0, away = 1.0;
            for (uint k = 0; k < 200u && away > 2e-6 && gone < 4.0 * b.radius; ++k) {
                away = boxAt(p + w * gone, b.radius, b.corner);
                gone += away;
            }
            if (away > 1e-4) continue;
            t += gone;
            p += w * gone;
            const float3 q = max(abs(p) - (b.radius - b.corner), 0.0);
            normal = normalize(q * sign(p));
            normal = float3(turn.x * normal.x - turn.y * normal.y, turn.x * normal.y + turn.y * normal.x, normal.z);
        } else {
            normal = normalize(o + way * t);
        }
        if (t > 0.0 && t < near) { near = t; n = normal; base = b.base; metal = b.metal; rough = b.roughness; }
    }
    if (way.z < 0.0 && -eye.z / way.z < near) {
        near = -eye.z / way.z;
        n = float3(0.0, 0.0, 1.0);
        const float2 p = eye.xy + way.xy * near;
        base = gPicture.floor == 1u ? float3(0.9) : gPicture.floor == 2u ? float3(0.05) : float3(0.32);
        metal = gPicture.floor == 1u ? 1.0 : 0.0;
        rough = gPicture.floor == 2u ? (p.x < 0.0 ? 0.1 : 0.2) : p.x < 0.0 ? 0.12 : 0.35;
    }
    if (near > 400.0) return false;
    s = metalRough(base, metal, rough, float3(0.0), eye + way * near, n, -way);
    return true;
}

// What GGX and the matte part send to the eye of light of one from l, its cosine included.
float3 scattered(Scattering s, float3 l) {
    const LampLight one = directionLight(s, lobeOf(s), l, float3(1.0));
    return one.cosine > 0.0 ? one.total() : float3(0.0);
}

// A lamp by brute force: half of the rays to points of the lamp, half along mirrored slopes drawn from the highlight,
// each weighed by both chances (the balance heuristic).
float3 rectangleByRays(Scattering s, Lamp lamp, inout uint state) {
    const float3 cr = cross(lamp.x, lamp.y);
    const float area = 4.0 * length(cr);
    const float3 facing = cr / length(cr);
    const float3 c = lamp.at - s.position;
    const float plane = dot(c, facing);
    if (plane <= 0.0 && (lamp.flags & kLampTwoSided) == 0u) return 0.0;
    const float a2 = s.width * s.width;
    const float3 t = normalize(abs(s.normal.x) < 0.7 ? cross(s.normal, float3(1, 0, 0)) : cross(s.normal, float3(0, 1, 0)));
    const float3 b = cross(s.normal, t);
    float3 sum = 0.0;
    const uint half = gPicture.samples / 2u;
    for (uint i = 0; i < 2u * half; ++i) {
        const float u = draw(state), w = draw(state);
        float3 l;
        if (i < half) {
            l = normalize(c + lamp.x * (2.0 * u - 1.0) + lamp.y * (2.0 * w - 1.0));
        } else {
            const float t2 = a2 * u / (1.0 - u), cosine = 1.0 / sqrt(1.0 + t2), sine = sqrt(t2) * cosine;
            const float3 h = t * (sine * cos(2.0 * kLampPi * w)) + b * (sine * sin(2.0 * kLampPi * w)) + s.normal * cosine;
            l = 2.0 * dot(s.toEye, h) * h - s.toEye;
        }
        if (dot(s.normal, l) <= 0.0) continue;
        const float along = dot(l, facing);
        const float far = plane / along;
        if (!(far > 0.0)) continue;
        const float3 p = l * far - c;
        if (abs(dot(p, lamp.x)) > dot(lamp.x, lamp.x) * 1.0001 || abs(dot(p, lamp.y)) > dot(lamp.y, lamp.y) * 1.0001) continue;
        const float3 h = normalize(s.toEye + l);
        const float nh = saturate(dot(s.normal, h));
        const float byLamp = far * far / (abs(along) * area);
        const float byHighlight = ggxHeight(nh, s.width) * nh / (4.0 * max(dot(s.toEye, h), 1e-6));
        sum += scattered(s, l) / (byLamp + byHighlight);
    }
    return sum / float(half) * lamp.light;
}

// A sun the same way: half of the rays to points of its disc.
float3 sunByRays(Scattering s, Lamp lamp, inout uint state) {
    const float chord2 = lamp.size * lamp.size, a2 = s.width * s.width;
    const float byDisc = 1.0 / (kLampPi * chord2);  // the cap's solid angle
    const float3 n = s.normal, l0 = lamp.at;
    const float3 t = normalize(abs(n.x) < 0.7 ? cross(n, float3(1, 0, 0)) : cross(n, float3(0, 1, 0))), b = cross(n, t);
    const float3 p = normalize(abs(l0.x) < 0.7 ? cross(l0, float3(1, 0, 0)) : cross(l0, float3(0, 1, 0))), q = cross(l0, p);
    float3 sum = 0.0;
    const uint half = gPicture.samples / 2u;
    for (uint i = 0; i < 2u * half; ++i) {
        const float u = draw(state), turn = 2.0 * kLampPi * draw(state);
        float3 l;
        if (i < half) {
            const float down = 0.5 * chord2 * u, sine = sqrt(down * (2.0 - down));
            l = l0 * (1.0 - down) + p * (sine * cos(turn)) + q * (sine * sin(turn));
        } else {
            const float t2 = a2 * u / (1.0 - u), cosine = 1.0 / sqrt(1.0 + t2), sine = sqrt(t2) * cosine;
            const float3 h = t * (sine * cos(turn)) + b * (sine * sin(turn)) + n * cosine;
            l = 2.0 * dot(s.toEye, h) * h - s.toEye;
            const float3 off = l - l0;
            if (dot(off, off) > chord2) continue;
        }
        if (dot(n, l) <= 0.0) continue;
        const float3 h = normalize(s.toEye + l);
        const float nh = saturate(dot(n, h));
        sum += scattered(s, l) / (byDisc + ggxHeight(nh, s.width) * nh / (4.0 * max(dot(s.toEye, h), 1e-6)));
    }
    return sum / float(half) * byDisc * lamp.light;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csPicture(uint3 id : SV_DispatchThreadID) {
    const uint2 pixel = uint2(id.x, id.y + gPicture.rows.x);
    if (pixel.x >= gPicture.extent.x || pixel.y >= gPicture.rows.y) return;
    const float3 eye = float3(0.0, -9.0, 2.6);
    const float3 forward = normalize(float3(0.0, 9.0, -1.75));
    const float3 right = float3(1.0, 0.0, 0.0), up = cross(right, forward);
    const LobeTableAt table = { gPicture.lobes };
    uint state = (pixel.y * gPicture.extent.x + pixel.x) * 9781u + 1u;
    float3 sum = 0.0;
    for (uint k = 0; k < 4u; ++k) {
        const float2 at = float2(pixel) + float2(k & 1u, k >> 1u) * 0.5 + 0.25;
        const float2 xy = (2.0 * at - float2(gPicture.extent)) / float(gPicture.extent.y) * 0.36;
        const float3 way = normalize(forward + right * xy.x - up * xy.y);
        Scattering s;
        if (!seen(eye, way, s)) continue;
        const Lobe lobe = lobeOf(s, table);
        for (uint j = 0; j < gPicture.lampCount; ++j) {
            const Lamp lamp = gPicture.lamps[j];
            sum += gPicture.samples == 0u ? lampLight<1u << kLampRectangle | 1u << kLampSun>(s, lobe, lamp).total()
                   : lamp.kind == kLampSun  ? sunByRays(s, lamp, state)
                                            : rectangleByRays(s, lamp, state);
        }
    }
    gPicture.pixels[pixel.y * gPicture.extent.x + pixel.x] = float4(sum * 0.25, 1.0);
}

// ---- time ----------------------------------------------------------------------------------------------------------

// A pixel's shading alone: its surface is made up from its place, near enough to a scene's in how it varies, and every
// lamp is lit. The lamps' kinds are known to the kernel, as they are to one built for a frame.
struct CostPush {
    uint2* pixels;  // halves: today's stored form of a view, which a shading pass writes
    Lamp* lamps;
    uint4* lobes;
    uint2 extent;
    uint lampCount;
    uint metal;  // 0 none, 1 all, 2 in stripes
};
[[vk::push_constant]] ConstantBuffer<CostPush> gCost;

void cost<let KINDS : uint, let SHAPE : bool>(uint2 pixel) {
    if (any(pixel >= gCost.extent)) return;
    const float2 at = (float2(pixel) + 0.5) / float2(gCost.extent) * 2.0 - 1.0;
    const float2 bent = 0.6 * sin(at * 19.0);
    const float3 n = normalize(float3(bent, 1.0));
    const float3 p = float3(at * 3.0, 0.3 * bent.x), v = normalize(float3(0.3, -4.0, 3.0) - p);
    const bool metal = gCost.metal == 1u || (gCost.metal == 2u && (pixel.x / 64u & 1u) != 0u);
    const Scattering s = metalRough(float3(0.7, 0.5, 0.3), metal ? 1.0 : 0.0, 0.1 + 0.8 * abs(at.y), float3(0.0), p, n, v);
    Lobe lobe = lobeOf(s);
    if (SHAPE) {
        const LobeTableAt table = { gCost.lobes };
        shapeLobe(lobe, s, table);
    }
    float3 sum = 0.0;
    for (uint j = 0; j < gCost.lampCount; ++j) sum += lampLight<KINDS>(s, lobe, gCost.lamps[j]).total();
    gCost.pixels[pixel.y * gCost.extent.x + pixel.x] = uint2(f2h(sum.x) | f2h(sum.y) << 16, f2h(sum.z) | 0x3C000000u);
}
[shader("compute")] [numthreads(8, 8, 1)]
void csCostDirectional(uint3 id : SV_DispatchThreadID) { cost<1u << kLampDirectional, false>(id.xy); }
[shader("compute")] [numthreads(8, 8, 1)]
void csCostSun(uint3 id : SV_DispatchThreadID) { cost<1u << kLampSun, false>(id.xy); }
[shader("compute")] [numthreads(8, 8, 1)]
void csCostRectangle(uint3 id : SV_DispatchThreadID) { cost<1u << kLampRectangle, true>(id.xy); }
[shader("compute")] [numthreads(8, 8, 1)]
void csCostSky(uint3 id : SV_DispatchThreadID) { cost<1u << kLampSky, true>(id.xy); }
[shader("compute")] [numthreads(8, 8, 1)]
void csCostAll(uint3 id : SV_DispatchThreadID) { cost<kLampAll, true>(id.xy); }
