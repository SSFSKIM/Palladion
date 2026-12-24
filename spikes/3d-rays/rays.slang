// The kernels of pld-rays (rays.cpp): the raster of triangles' numbers, the exact picture by many such rasters, edges with
// samples from rays, and the pixels of tiles that need both views with rays of their own moment and place. One shading
// function (shadeSpot), the engine's (tier1_geometry.slang's sceneRadiance), for all of them, so that what differs between
// two pictures is what they saw and not how it was lit.

struct Step { float4 camPos, camBack, env, lightDir[8], lightE[8], background; uint4 size, band; };
struct Camera { float3 origin; float perspective; float3 ahead; uint width; float3 across; uint height; float3 down; float pixel; };
struct Rec { float4 mvp[4], model[4], normal[3], base, emission, params; uint4 meta; };
struct Draw { uint rec, mesh, flags, first, chunk, pad0, pad1, pad2; };  // flags: 1 see-through, 2 both sides, 4 moves
struct Matrix { float4 r[3]; };
struct Clip { float4 r[4]; };
struct MeshAt { float* v; uint* i; };
struct Scene {
    Step* steps; Camera* cams; Clip* clips; Rec* recs; Draw* draws; Matrix* mats; MeshAt* meshes; uint* chunks; uint* members;
    float4* pattern;  // t, u, v of the blur's rays, kPattern in each of 16 pixels' runs
    uint nsteps, width, height, lamps;
    float near, far;
    uint moving, pad;  // whether the camera moves
};
struct Push {
    Scene* s;
    uint* list;    // a dispatch's three words, how many, then what
    uint* counts;  // for a study: what the rays met
    uint step, tiles, a, b;
};
[[vk::push_constant]] ConstantBuffer<Push> p;
#define S p.s

[[vk::binding(0)]] RaytracingAccelerationStructure tlas[32];
[[vk::binding(1)]] Texture2DMS<uint> ids[2];
[[vk::binding(2)]] Texture2D<uint> id1;
[[vk::binding(3)]] [[vk::image_format("rgba16f")]] RWTexture2D<float4> outO;
[[vk::binding(4)]] [[vk::image_format("rgba16f")]] RWTexture2D<float4> outL;
[[vk::binding(5)]] [[vk::image_format("rgba32f")]] RWTexture2D<float4> accO;
[[vk::binding(6)]] [[vk::image_format("rgba32f")]] RWTexture2D<float4> accL;
[[vk::binding(7)]] [[vk::image_format("r8ui")]] RWTexture2D<uint> mask;
[[vk::binding(8)]] [[vk::image_format("rgba16f")]] RWTexture2D<float4> each;  // a view's samples, 2 x 2 a pixel: colour; its depth, negative where it is display-linear

static const uint kNone = 0xffffffffu, kChunk = 6u;
static const float kPi = 3.14159265358979;
static const float2 k4[4] = { {.375, .125}, {.875, .375}, {.125, .625}, {.625, .875} };
static const float2 k8[8] = { {.5625, .3125}, {.4375, .6875}, {.8125, .5625}, {.3125, .1875}, {.1875, .8125}, {.0625, .4375}, {.6875, .9375}, {.9375, .0625} };

// ---- the scene at a moment, in steps ------------------------------------------------------------------------------------
Camera cameraAt(float at) {
    if (S->moving == 0u) return S->cams[0];
    const uint j = min(uint(at), S->nsteps - 2u);
    const float f = at - float(j);
    Camera a = S->cams[j];
    const Camera b = S->cams[j + 1u];
    a.origin = lerp(a.origin, b.origin, f), a.ahead = lerp(a.ahead, b.ahead, f), a.across = lerp(a.across, b.across, f), a.down = lerp(a.down, b.down, f);
    return a;
}
struct Line { float3 from, way; };  // the parameter is the depth along the camera's axis
Line lineOf(Camera c, float2 px) {
    const float3 aside = c.across * px.x + c.down * px.y;
    if (c.perspective != 0.0) return { c.origin, c.ahead + aside };
    return { c.origin + aside, c.ahead };
}
Matrix matrixAt(Draw d, float at) {
    Matrix* m = S->mats + d.first;
    if ((d.flags & 4u) == 0u) return *m;
    const uint j = min(uint(at), S->nsteps - 2u);
    const float f = at - float(j);
    Matrix o;
    for (uint k = 0; k < 3u; ++k) o.r[k] = lerp(m[j].r[k], m[j + 1u].r[k], f);
    return o;
}
float3 placed(Matrix m, float3 at) { return float3(dot(m.r[0].xyz, at) + m.r[0].w, dot(m.r[1].xyz, at) + m.r[1].w, dot(m.r[2].xyz, at) + m.r[2].w); }
// The inverse transpose, but for its length.
float3 turned(Matrix m, float3 n) {
    const float3 a = m.r[0].xyz, b = m.r[1].xyz, c = m.r[2].xyz, bc = cross(b, c);
    const float3 o = float3(dot(bc, n), dot(cross(c, a), n), dot(cross(a, b), n));
    return dot(a, bc) < 0.0 ? -o : o;
}
uint numberOf(uint draw, uint prim) { return (S->draws[draw].chunk << kChunk) + prim + 1u; }
uint drawOf(uint id) { return S->chunks[(id - 1u) >> kChunk]; }
uint primOf(uint id, Draw d) { return id - 1u - (d.chunk << kChunk); }

// ---- shading ------------------------------------------------------------------------------------------------------------
struct Spot { float3 world, normal, flat; float place; };
struct Light { float3 c; float lit; };  // radiance where `lit` is 1, display-linear where it is 0
struct Sum { float3 o, l; float a; [mutating] void add(Light x, float by) { if (x.lit > 0.0) { l += x.c * by; a += by; } else o += x.c * by; } };

struct Corners { float3 p[3], n[3]; };
Corners cornersOf(Draw d, uint prim) {
    const MeshAt m = S->meshes[d.mesh];
    Corners c;
    [ForceUnroll] for (uint k = 0; k < 3u; ++k) {
        float* v = m.v + 6u * m.i[3u * prim + k];
        c.p[k] = float3(v[0], v[1], v[2]), c.n[k] = float3(v[3], v[4], v[5]);
    }
    return c;
}
float3 towards(uint step, float3 world) { return S->steps[step].camPos.w > 0.5 ? S->steps[step].camPos.xyz - world : S->steps[step].camBack.xyz; }
Spot spotOf(Draw d, Corners c, Matrix m, float2 share, uint step) {
    const float3 w = float3(1.0 - share.x - share.y, share);
    const float3 at = c.p[0] * w.x + c.p[1] * w.y + c.p[2] * w.z, n = c.n[0] * w.x + c.n[1] * w.y + c.n[2] * w.z;
    Rec* r = S->recs + d.rec;
    Spot o;
    o.world = placed(m, at);
    o.place = r->meta.w != 0u ? dot(r->base.rgb, at) + r->params.y : 0.0;
    o.flat = normalize(turned(m, cross(c.p[1] - c.p[0], c.p[2] - c.p[0])));
    o.normal = normalize(turned(m, n));
    if (dot(o.flat, towards(step, o.world)) < 0.0) { o.flat = -o.flat; o.normal = -o.normal; }
    return o;
}
// Where a line meets a triangle's plane, as its corners' shares.
float2 sharesAt(Line l, float3 a, float3 b, float3 c) {
    const float3 ab = b - a, ac = c - a, q = cross(l.way, ac);
    const float det = dot(ab, q);
    const float3 t = l.from - a;
    return float2(dot(t, q), dot(l.way, cross(t, ab))) / (abs(det) < 1e-30 ? 1e-30 : det);
}
float ggxD(float nh, float a) { const float a2 = a * a, d = nh * nh * (a2 - 1.0) + 1.0; return a2 / (kPi * d * d); }
float smithV(float nv, float nl, float a) {
    const float a2 = a * a;
    return 0.5 / max(nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2), 1e-7);
}
float3 colourEntry(uint first, uint i) { return S->recs[first + (i >> 2)].mvp[i & 3u].rgb; }
Light shadeSpot(uint draw, Spot s, uint step) {
    Rec* r = S->recs + S->draws[draw].rec;
    float3 base = r->base.rgb;
    const uint4 meta = r->meta;
    if (meta.w != 0u) {
        const float at = saturate(s.place) * 255.0;
        const uint i = min(uint(at), 254u);
        base = lerp(colourEntry(meta.w, i), colourEntry(meta.w, i + 1u), at - float(i));
    }
    if ((meta.x & 2u) != 0u) return { base, 0.0 };
    Step* u = S->steps + step;
    const float3 n = s.normal, v = normalize(towards(step, s.world));
    const float metal = r->params.x, rough = r->emission.w, a = max(rough * rough, 0.002);
    const float3 matte = base * (1.0 - metal), f0 = lerp(float3(0.04), base, metal);
    const float nv = max(dot(n, v), 1e-4);
    const float3 open = max(u->env.rgb + n.x * float3(u->lightDir[0].w, u->lightDir[1].w, u->lightDir[2].w) + n.y * float3(u->lightDir[3].w, u->lightDir[4].w, u->lightDir[5].w)
                                       + n.z * float3(u->lightDir[6].w, u->lightDir[7].w, u->env.w), 0.0);
    float3 light = r->emission.rgb + open * (1.0 - r->params.z) * (matte * (1.0 - f0) + f0);
    for (uint k = 0; k < S->lamps; ++k) {
        const float3 l = u->lightDir[k].xyz;
        const float nl = dot(n, l);
        if (!(nl > 0.0)) continue;
        const float3 h = normalize(v + l);
        const float3 F = f0 + (1.0 - f0) * pow(1.0 - saturate(dot(v, h)), 5.0);
        light += ((1.0 - F) * matte / kPi + F * (ggxD(saturate(dot(n, h)), a) * smithV(nv, nl, a))) * u->lightE[k].rgb * nl;
    }
    return { light, 1.0 };
}
Light behind(uint step) { return { S->steps[step].background.rgb, 0.0 }; }
// What a sample of a view sees at a place of the picture, in full.
Spot seen(uint id, float2 px, uint step, Line l) {
    const uint draw = drawOf(id);
    const Draw d = S->draws[draw];
    const Matrix m = matrixAt(d, float(step));
    const Corners c = cornersOf(d, primOf(id, d));
    return spotOf(d, c, m, sharesAt(l, placed(m, c.p[0]), placed(m, c.p[1]), placed(m, c.p[2])), step);
}

// ---- the raster ---------------------------------------------------------------------------------------------------------
struct IdOut { float4 pos : SV_Position; nointerpolation uint id : ID; };
[shader("vertex")]
IdOut vsId(uint vid : SV_VertexID, uint draw : SV_VulkanInstanceID) {
    const Draw d = S->draws[draw];
    const MeshAt m = S->meshes[d.mesh];
    float* v = m.v + 6u * m.i[vid];
    const float4 w = float4(placed(S->mats[d.first + ((d.flags & 4u) != 0u ? p.step : 0u)], float3(v[0], v[1], v[2])), 1.0);
    const Clip c = S->clips[p.step];
    IdOut o;
    o.pos = float4(dot(c.r[0], w), -dot(c.r[1], w), dot(c.r[2], w), dot(c.r[3], w));
    o.id = numberOf(draw, vid / 3u);
    return o;
}
[shader("fragment")]
uint fsId(IdOut i) : SV_Target0 { return i.id; }

// ---- the exact picture: one place and one moment a raster -----------------------------------------------------------------
[shader("compute")]
[numthreads(8, 8, 1)]
void csTruth(uint3 t : SV_DispatchThreadID) {
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint id = id1.Load(int3(t.xy, 0));
    const float2 px = float2(t.xy) + float2(asfloat(p.a), asfloat(p.b));
    Sum sum = {};
    if (id == 0u) sum.add(behind(p.step), 1.0);
    else sum.add(shadeSpot(drawOf(id), seen(id, px, p.step, lineOf(S->cams[S->moving != 0u ? p.step : 0u], px)), p.step), 1.0);
    accO[t.xy] += float4(sum.o, 1.0);
    accL[t.xy] += float4(sum.l, sum.a);
}

// ---- surfaces of a pixel, as shaders/view3d/find_surfaces.slang tells them apart ---------------------------------------------
#ifndef SAMPLES
#define SAMPLES 4
#endif
#ifndef RAYS
#define RAYS 0
#endif
uint sampleAt(int2 xy, uint s) { return ids[SAMPLES == 8 ? 1 : 0].Load(xy, int(s)); }
float2 placeOf(uint s) { return SAMPLES == 8 ? k8[s] : k4[s]; }
static const uint kMost = 6u;
struct Surface { float3 at, normal, flat; float place; uint n, draw; };
struct Pixel {
    Surface all[kMost];
    uint count;
    uint of[kMost];     // triangles that were met, and whose surface each is
    uint tri[kMost];
    uint known;
    uint knows(uint id) {
        for (uint k = 0; k < known; ++k) if (tri[k] == id) return of[k];
        return kNone;
    }
    [mutating] uint add(uint draw, Spot s, uint id, float pixel) {
        uint k = 0;
        for (; k < count; ++k)
            if (all[k].draw == draw && (draw == kNone || (dot(normalize(all[k].normal), s.normal) > 0.9 && abs(dot(s.world - all[k].at / float(all[k].n), normalize(all[k].flat))) < 1.5 * pixel))) break;
        if (k == kMost) return kMost - 1u;
        if (k == count) {
            all[k].at = 0.0, all[k].normal = 0.0, all[k].flat = 0.0, all[k].place = 0.0, all[k].n = 0u, all[k].draw = draw;
            ++count;
        }
        put(k, s);
        if (known < kMost) { of[known] = k; tri[known++] = id; }
        return k;
    }
    [mutating] void put(uint k, Spot s) { all[k].at += s.world; all[k].normal += s.normal; all[k].flat += s.flat; all[k].place += s.place; ++all[k].n; }
    Sum shaded(uint step) {
        uint n = 0;
        for (uint k = 0; k < count; ++k) n += all[k].n;
        Sum sum = {};
        for (uint k = 0; k < count; ++k) {
            const float by = 1.0 / float(all[k].n);
            const Spot s = { all[k].at * by, normalize(all[k].normal), all[k].flat, all[k].place * by };
            sum.add(all[k].draw == kNone ? behind(step) : shadeSpot(all[k].draw, s, step), float(all[k].n) / float(n));
        }
        return sum;
    }
};
float pixelAt(Camera c, float3 world) { return c.pixel * (c.perspective != 0.0 ? abs(dot(world - c.origin, normalize(c.ahead + c.across * float(S->width) * 0.5 + c.down * float(S->height) * 0.5))) : 1.0); }
void samplesInto(inout Pixel q, int2 xy, Camera c) {
    for (uint s = 0; s < SAMPLES; ++s) {
        const uint id = sampleAt(xy, s);
        if (id == 0u) { q.add(kNone, {}, 0u, 1.0); continue; }
        const float2 px = float2(xy) + placeOf(s);
        const Spot t = seen(id, px, p.step, lineOf(c, px));
        const uint k = q.knows(id);
        if (k != kNone) q.put(k, t);
        else q.add(drawOf(id), t, id, pixelAt(c, t.world));
    }
}
void store(uint2 xy, Sum s) {
    outO[xy] = float4(s.o, 1.0);
    outL[xy] = float4(s.l, s.a);
}

// A view in full: pixels of one surface are shaded, those of several are listed (NEAR: those beside one, too).
[shader("compute")]
[numthreads(8, 8, 1)]
void csView(uint3 t : SV_DispatchThreadID) {
    const int2 xy = int2(t.xy);
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const uint first = sampleAt(xy, 0);
    bool one = true;
    for (uint s = 1; s < SAMPLES; ++s) one = one && sampleAt(xy, s) == first;
    const Camera c = S->cams[S->moving != 0u ? p.step : 0u];
    if (one) {
        Sum sum = {};
        const float2 px = float2(xy) + 0.5;
        if (first == 0u) sum.add(behind(p.step), 1.0);
        else sum.add(shadeSpot(drawOf(first), seen(first, px, p.step, lineOf(c, px)), p.step), 1.0);
        store(t.xy, sum);
#ifdef NEAR
        mask[t.xy] = 0u;
#endif
        return;
    }
    Pixel q;
    q.count = 0u, q.known = 0u;
    samplesInto(q, xy, c);
#ifdef NEAR
    mask[t.xy] = q.count > 1u ? 1u : 0u;
#else
    if (q.count > 1u) {
        uint n;
        InterlockedAdd(p.list[3], 1u, n);
        if (n % 64u == 0u) InterlockedAdd(p.list[0], 1u);
        p.list[4u + n] = t.x | t.y << 16u;
        return;
    }
#endif
    store(t.xy, q.shaded(p.step));
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csNear(uint3 t : SV_DispatchThreadID) {
    const int2 xy = int2(t.xy), size = int2(S->width, S->height);
    if (any(xy >= size)) return;
    uint any_ = 0;
    for (int y = max(xy.y - 1, 0); y <= min(xy.y + 1, size.y - 1); ++y)
        for (int x = max(xy.x - 1, 0); x <= min(xy.x + 1, size.x - 1); ++x) any_ |= mask[uint2(x, y)];
    if (any_ == 0u) return;
    uint n;
    InterlockedAdd(p.list[3], 1u, n);
    if (n % 64u == 0u) InterlockedAdd(p.list[0], 1u);
    p.list[4u + n] = t.x | t.y << 16u;
}

// ---- rays ---------------------------------------------------------------------------------------------------------------
struct Met { bool any; uint draw, prim; float2 share; float depth; };
#ifndef MOMENTS
#define MOMENTS 8   // of a structure's masks
#endif
#ifndef TLASES
#define TLASES 1    // structures, each with its own MOMENTS
#endif
RayDesc rayOf(Line l) {
    RayDesc r;
    r.Origin = l.from, r.TMin = S->near, r.Direction = l.way, r.TMax = S->far;
    return r;
}
uint memberOf(uint instance, uint geometry) { return S->members[instance + geometry]; }
#ifdef MOTION
struct Payload { uint draw, prim; float2 share; float depth; };
[shader("miss")]
void miss(inout Payload o) { o.draw = kNone; }
[shader("closesthit")]
void closest(inout Payload o, BuiltInTriangleIntersectionAttributes at) {
    o.draw = memberOf(InstanceID(), GeometryIndex());
    o.prim = PrimitiveIndex();
    o.share = at.barycentrics;
    o.depth = RayTCurrent();
}
Met trace(Line l, float time) {
    Payload o;
    TraceMotionRay(tlas[0], RAY_FLAG_CULL_BACK_FACING_TRIANGLES, 0xffu, 0u, 0u, 0u, rayOf(l), time, o);
    return { o.draw != kNone, o.draw, o.prim, o.share, o.depth };
}
#else
Met trace(Line l, float time) {
    const uint all = MOMENTS * TLASES, m = min(uint(time * float(all)), all - 1u);
    // Moment m of all: in structure m % TLASES, so that those of one structure are spread over the whole shutter.
    const uint which = m % TLASES, bit = m / TLASES;
    RayQuery<RAY_FLAG_CULL_BACK_FACING_TRIANGLES | RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(tlas[NonUniformResourceIndex(which)], RAY_FLAG_CULL_BACK_FACING_TRIANGLES | RAY_FLAG_FORCE_OPAQUE, 1u << bit, rayOf(l));
    while (q.Proceed()) {}
    Met o = {};
    if (q.CommittedStatus() != COMMITTED_TRIANGLE_HIT) return o;
    o.any = true;
    o.draw = memberOf(q.CommittedInstanceID(), q.CommittedGeometryIndex());
    o.prim = q.CommittedPrimitiveIndex();
    o.share = q.CommittedTriangleBarycentrics();
    o.depth = q.CommittedRayT();
    return o;
}
#endif

// ---- edges ----------------------------------------------------------------------------------------------------------------
#ifdef PLACES
static const float2 kRays[RAYS] = { PLACES };
#endif
[shader("compute")]
[numthreads(64, 1, 1)]
void csEdge(uint3 t : SV_DispatchThreadID) {
    if (t.x >= p.list[3]) return;
    const uint at = p.list[4u + t.x];
    const int2 xy = int2(at & 0xffffu, at >> 16u);
    const Camera c = S->cams[S->moving != 0u ? p.step : 0u];
    Pixel q;
    q.count = 0u, q.known = 0u;
    samplesInto(q, xy, c);
#ifdef PLACES
    uint fresh = 0;
    for (uint r = 0; r < RAYS; ++r) {
        const Line l = lineOf(c, float2(xy) + kRays[r]);
        const Met m = trace(l, 0.0);
        if (!m.any) { q.add(kNone, {}, 0u, 1.0); continue; }
        const uint id = numberOf(m.draw, m.prim);
        const Draw d = S->draws[m.draw];
        const Spot s = spotOf(d, cornersOf(d, m.prim), matrixAt(d, float(p.step)), m.share, p.step);
        const uint k = q.knows(id), before = q.count;
        if (k != kNone) q.put(k, s);
        else q.add(m.draw, s, id, pixelAt(c, s.world));
        if (q.count != before) ++fresh;
    }
#ifdef COUNT
    InterlockedAdd(p.counts[0], 1u);
    InterlockedAdd(p.counts[1], fresh);
    InterlockedAdd(p.counts[2], q.count);
#endif
#endif
    store(uint2(xy), q.shaded(p.step));
}

// Whether rays see what the raster sees, at its own places.
[shader("compute")]
[numthreads(8, 8, 1)]
void csAgree(uint3 t : SV_DispatchThreadID) {
#ifndef MOTION
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const Camera c = S->cams[S->moving != 0u ? p.step : 0u];
    for (uint s = 0; s < 4u; ++s) {
        const uint id = ids[0].Load(int2(t.xy), int(s));
        const Met m = trace(lineOf(c, float2(t.xy) + k4[s]), (float(p.step) + 0.5) / float(S->nsteps));
        const uint now = m.any ? numberOf(m.draw, m.prim) : 0u;
        InterlockedAdd(p.counts[0], 1u);
        if (now != id) InterlockedAdd(p.counts[1], 1u);
        if ((now != 0u ? drawOf(now) : kNone) != (id != 0u ? drawOf(id) : kNone)) InterlockedAdd(p.counts[2], 1u);
    }
#endif
}

// ---- the tiles that need both views -----------------------------------------------------------------------------------------
// A view's samples, each with its triangle's colour at the pixel's middle, for hits to take theirs from.
[shader("compute")]
[numthreads(8, 8, 1)]
void csEach(uint3 t : SV_DispatchThreadID) {
    const int2 xy = int2(t.xy);
    if (any(t.xy >= uint2(S->width, S->height))) return;
    const Camera c = S->cams[S->moving != 0u ? p.step : 0u];
    const float2 px = float2(xy) + 0.5;
    const Line l = lineOf(c, px);
    uint had = kNone;
    float4 v = 0.0;
    for (uint s = 0; s < 4u; ++s) {
        const uint id = ids[0].Load(xy, int(s));
        if (id != had) {
            had = id;
            if (id == 0u) v = float4(behind(p.step).c, -0.0);
            else {
                const Spot q = seen(id, px, p.step, l);
                const Light x = shadeSpot(drawOf(id), q, p.step);
                const float depth = dot(q.world - l.from, normalize(cross(c.across, c.down))) / dot(l.way, normalize(cross(c.across, c.down)));
                v = float4(x.c, x.lit > 0.0 ? depth : -depth);
            }
        }
        each[2u * t.xy + uint2(s & 1u, s >> 1u)] = v;
    }
}

#ifndef FIRST
#define FIRST 0  // 1: a hit takes its colour from the first view where that shows the point
#endif
#ifndef STAY
#define STAY 0   // 1: the camera too stands at the moment that the ray's movers stand at
#endif
// The first view's colour of a point that is seen at another moment.
bool fromFirst(uint draw, Draw d, float3 object, out Light o) {
    o = {};
    const uint step = p.step;
    const float4 w = float4(placed(S->mats[d.first + ((d.flags & 4u) != 0u ? step : 0u)], object), 1.0);
    const Clip c = S->clips[S->moving != 0u ? step : 0u];
    const float z = dot(c.r[3], w);
    if (z <= 0.0) return false;
    const float2 px = (float2(dot(c.r[0], w), -dot(c.r[1], w)) / z * 0.5 + 0.5) * float2(S->width, S->height);
    if (any(px < 0.0) || any(px >= float2(S->width, S->height))) return false;
    const int2 xy = int2(px);
    const float2 in_ = px - float2(xy);
    uint best = kNone;
    float off = 9.0;
    for (uint s = 0; s < 4u; ++s) {
        const uint id = ids[0].Load(xy, int(s));
        if (id == 0u || drawOf(id) != draw) continue;
        const float e = dot(k4[s] - in_, k4[s] - in_);
        if (e < off) { off = e; best = s; }
    }
    if (best == kNone) return false;
    const float4 v = each[2u * uint2(xy) + uint2(best & 1u, best >> 1u)];
    const float depth = S->cams[0].perspective != 0.0 ? z : abs(v.w);
    if (abs(abs(v.w) - depth) > 0.01 * depth) return false;
    o = { v.xyz, v.w > 0.0 ? 1.0 : 0.0 };
    return true;
}
void blurred(uint2 xy) {
    Sum sum = {};
    const uint cell = (xy.x & 3u) | (xy.y & 3u) << 2u;
    float4* pattern = S->pattern + cell * RAYS;
    uint first = 0;
    for (uint r = 0; r < RAYS; ++r) {
        const float4 q = pattern[r];
        float time = q.x;
#if STAY
        time = (floor(time * float(MOMENTS * TLASES)) + 0.5) / float(MOMENTS * TLASES);
#endif
        const float at = time * float(S->nsteps);
        const uint step = min(uint(at), S->nsteps - 1u);
        const Line l = lineOf(cameraAt(at), float2(xy) + q.yz);
        const Met m = trace(l, q.x);
        if (!m.any) { sum.add(behind(step), 1.0); continue; }
        const Draw d = S->draws[m.draw];
        const Corners c = cornersOf(d, m.prim);
#if FIRST
        Light had;
        if (fromFirst(m.draw, d, c.p[0] * (1.0 - m.share.x - m.share.y) + c.p[1] * m.share.x + c.p[2] * m.share.y, had)) { sum.add(had, 1.0); ++first; continue; }
#endif
#ifndef MOTION
        const float stood = (floor(q.x * float(MOMENTS * TLASES)) + 0.5) / float(MOMENTS * TLASES) * float(S->nsteps);
#else
        const float stood = at;
#endif
        sum.add(shadeSpot(m.draw, spotOf(d, c, matrixAt(d, stood), m.share, step), step), 1.0);
    }
    const float by = 1.0 / float(RAYS);
    outO[xy] = float4(sum.o * by, 1.0);
    outL[xy] = float4(sum.l * by, sum.a * by);
#ifdef COUNT
    InterlockedAdd(p.counts[0], RAYS);
    InterlockedAdd(p.counts[1], first);
#endif
}
// The list: tiles of 16, x | y << 16.
uint2 inTile(uint tile, uint i) { return uint2(tile & 0xffffu, tile >> 16u) * 16u + uint2(i & 15u, i >> 4u); }
#ifndef MOTION
[shader("compute")]
[numthreads(8, 8, 1)]
void csBlur(uint3 g : SV_GroupID, uint3 l : SV_GroupThreadID) {
    const uint tile = p.list[4u + g.x];
    const uint2 xy = uint2(tile & 0xffffu, tile >> 16u) * 16u + uint2(g.y & 1u, g.y >> 1u) * 8u + l.xy;
    if (all(xy < uint2(S->width, S->height))) blurred(xy);
}
#else
[shader("raygeneration")]
void rgBlur() {
    const uint2 at = DispatchRaysIndex().xy;  // 16 across, 16 a tile down
    const uint2 xy = inTile(p.list[4u + at.y / 16u], at.x + 16u * (at.y % 16u));
    if (all(xy < uint2(S->width, S->height))) blurred(xy);
}
#endif
