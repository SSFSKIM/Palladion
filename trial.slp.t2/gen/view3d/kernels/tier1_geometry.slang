// The vertex shader every geometry pass of Tier 1 uses, and the shading of a fragment: included by
// the opaque and build modules, so a draw's clip positions, and with them its per-sample depths, come
// from the same code in both.
#pragma once
#include "tier1_scene.slang"
#include "images.slang"
#include "palladion/mirrored.slang"

float4 mulCols(float4 c[4], float3 p, float w) { return c[0] * p.x + c[1] * p.y + c[2] * p.z + c[3] * w; }

struct VSIn {
    float3 pos : POSITION;
    float3 nrm : NORMAL;
};
static const uint kFacesMirrored = 4u;
struct VSOut {
    float4 pos : SV_Position;
    float4 clip : CLIPPOS;  // the clip position as an ordinary varying: the depth plane's source (msaa.slang)
    float3 world : WORLDPOS;
    float3 nrm : NORMAL;
    float value : VALUEAT;  // of a surface coloured by value, its place from 0 to 1 between the ends of its colours
    nointerpolation uint draw : DRAWIDX;
    nointerpolation uint triangle : TRIANGLE;
    nointerpolation uint faces : FACES;  // culledFaces, and:
};

// One instance per draw, firstInstance = the draw's index (raw instance index, rhi.h).
[shader("vertex")]
VSOut vsMesh(uint vid : SV_VertexID) {
    const RasterCorner corner = rasterCorner(vid);
    VSOut o = {};
    o.pos = o.clip = kNowhere;
    o.draw = corner.chunk.draw;
    o.triangle = corner.triangle;
    if (corner.at == nullptr) return o;
    const float3 pos = float3(corner.at[0], corner.at[1], corner.at[2]);
    const Placed place = corner.placed();
    o.world = place.point(pos);
    o.pos = o.clip = clipAt(gScene.step, o.world);
    o.nrm = place.normal(float3(corner.at[3], corner.at[4], corner.at[5]));
    o.faces = culledFaces(corner.chunk, place) | (place.mirrored ? kFacesMirrored : 0u);
    if ((corner.chunk.looks & kFlagColoured) != 0u) {
        const Look d = lookOf(gScene.runs, corner.chunk.looks, lookIn(corner.chunk), gScene.step);
        o.value = dot(d.base.rgb, pos) + d.params.y;  // before the model, which may flatten it
    }
    return o;
}

// ---- shading (palladion/render/tier1/tier1.h states the model) ---------------------------------

// [ForceInline] on what a tile fragment computes: Slang inlines it, so no call of it is left for the
// Metal compiler to keep, and the tile variant shades at pixel rate (tier1_tile.slang, "Inlining").
[ForceInline]
float ggxD(float nh, float a) {
    float a2 = a * a;
    float d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (kPi * d * d);
}
// Height-correlated Smith visibility, 1 / (4 nl nv) folded in.
[ForceInline]
float smithV(float nv, float nl, float a) {
    float a2 = a * a;
    float gv = nl * sqrt(nv * nv * (1.0 - a2) + a2);
    float gl = nv * sqrt(nl * nl * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-7);
}

// The light from all round at a surface of this normal, with nothing in its way.
[ForceInline]
float3 openLight(float3 n) {
    return max(gScene.step[0].env.rgb + n.x * float3(gScene.step[0].lightDir[0].w, gScene.step[0].lightDir[1].w, gScene.step[0].lightDir[2].w)
                                   + n.y * float3(gScene.step[0].lightDir[3].w, gScene.step[0].lightDir[4].w, gScene.step[0].lightDir[5].w)
                                   + n.z * float3(gScene.step[0].lightDir[6].w, gScene.step[0].lightDir[7].w, gScene.step[0].env.w), 0.0);
}

// The light count a shading entry point is compiled for: NL lights straight-line, or kLightsDynamic
// for the loop over the step's count (band.y). Tier1Pass picks the entry point of the snapshot's
// count, 0 to kLightsSpecialised, and the dynamic one above that (K6.f: the loop cost the build about
// 9 ms of 81 at 8 steps on W-3d, one light). The two forms do the same operations in the same order,
// a skipped light included (!(nl <= 0) is the loop's `continue` test, NaN and all), and a GPU test
// holds them bit-identical for every specialised count.
static const int kLightsDynamic = -1;
static const int kLightsSpecialised = 2;

// One directional light's term added to L. `matte` and `bounces`: matteShare and manyBounces, of the surface.
[ForceInline]
void addLight(inout float3 L, uint k, float3 n, float3 v, float nv, float a, float3 f0, float f90, float3 matte, float3 bounces) {
    float3 l = gScene.step[0].lightDir[k].xyz;
    float nl = dot(n, l);
    if (!(nl <= 0.0)) {
        float3 h = normalize(v + l);
        float nh = saturate(dot(n, h));
        float vh = saturate(dot(v, h));
        float3 F = f0 + (f90 - f0) * pow(1.0 - vh, 5.0);
        float3 brdf = bothParts(matteOfLamp(matte), withBounces(F * (ggxD(nh, a) * smithV(nv, nl, a)), bounces));
        L += brdf * gScene.step[0].lightE[k].rgb * nl;
    }
}

// A SceneReferred surface's radiance, pre-exposed, straight (not times alpha), under NL lights.
[ForceInline]
float3 sceneRadiance<let NL : int>(Look d, float3 world, float3 nIn, bool front) {
    float3 n = normalize(nIn);
    if (front == mirrors(d)) n = -n;  // seen from behind (a mirroring model winds its front faces clockwise)
    float3 v = gScene.step[0].camPos.w > 0.5 ? normalize(gScene.step[0].camPos.xyz - world) : gScene.step[0].camBack.xyz;
    float metal = d.params.x;
    float r = d.emission.w;
    float a = max(r * r, 0.002);
    float3 cDiff = d.base.rgb * (1.0 - metal);
    float3 f0 = mirroredStraight(d.base.rgb, metal, specularOf(d));
    float f90 = mirroredEdge(metal, specularOf(d));
    float nv = viewCosine(n, v);
    MirrorShares shares = mirrorShares(nv, a);
    float3 once = mirroredOnce(shares, f0, f90), bounces = manyBounces(shares, f0);
    float3 matte = matteShare(cDiff, once);
    float3 L = d.emission.rgb + openLight(n) * (1.0 - d.params.z) * bothParts(matte, withBounces(once, bounces));
    if (NL == kLightsDynamic) {
        for (uint k = 0; k < gScene.step[0].band.y; ++k) addLight(L, k, n, v, nv, a, f0, f90, matte, bounces);
    } else {
        [ForceUnroll] for (int k = 0; k < NL; ++k) addLight(L, uint(k), n, v, nv, a, f0, f90, matte, bounces);
    }
    return L;
}

#ifdef VIEW_LIT_THROUGH
#include "lit_through.slang"
#elif defined(VIEW_WHOLE_LAMPS)
#include "whole_lamps.slang"
#endif

// A surface's own colour at a point: base.rgb, or the colour its value has (scene::ValueColor). The value's `place` is
// linear in the position, so what the vertices give is exact at every fragment between them; the colours are kColours
// even places of a list, four to a record from meta.w on, in linear light.
static const uint kColours = 256u;
[ForceInline]
float3 colourEntry(uint first, uint i) { return gScene.draws[first + (i >> 2)].mvp[i & 3u].rgb; }
[ForceInline]
float3 surfaceColour(Look d, float place) {
    if (d.meta.w == 0u) return d.base.rgb;
    float at = saturate(place) * float(kColours - 1u);
    uint i = min(uint(at), kColours - 2u);
    return lerp(colourEntry(d.meta.w, i), colourEntry(d.meta.w, i + 1u), at - float(i));
}

// A material's finished numbers at a point, once every image is multiplied in: what a tween or a formula carries past its
// range is held there. Every path that shades a surface asks this before it reads them. But the colour of a lit surface
// may be stated past its range: an author who works out a room's light draws it as colours of 60 under a faint sun, and one
// who wants a teal richer than the screen's own gives it less red than none. Its matte part is as stated, and only the part
// that it mirrors is held (mirroredStraight).
[ForceInline]
void holdMaterial(inout Look d) {
    if ((d.meta.x & (kFlagDisplay | kFlagGlass)) == kFlagDisplay) d.base.rgb = saturate(d.base.rgb);
    d.base.a = saturate(d.base.a);
    d.params.x = saturate(d.params.x), d.params.w = max(d.params.w, -1.0);
    d.emission = float4(max(d.emission.rgb, 0.0), saturate(d.emission.w));
}

// Where a triangle's corners are, and a number that it keeps however many are drawn before it.
PER_PIXEL Corners cornersIn(uint triangle, Chunk chunk, Placed place, out uint own) {
    const Mesh mesh = gScene.meshes[chunk.mesh];
    const uint first = chunk.indices + 3u * (triangle & ((1u << gScene.bits) - 1u));
    own = first / 3u;
    return cornersAt(mesh.vertices, uint3(mesh.indices[first], mesh.indices[first + 1], mesh.indices[first + 2]), place, gScene.step);
}
PER_PIXEL Chunk chunkAt(uint triangle) { return gScene.chunks[triangle >> gScene.bits]; }
PER_PIXEL Look lookAt(VSOut i) {
    const Chunk chunk = chunkAt(i.triangle);
    Look d = lookOf(gScene.runs, chunk.looks, lookIn(chunk), gScene.step);
    d.meta.y |= (i.faces & kFacesMirrored) != 0u ? 1u : 0u;
#ifdef VIEW_WHOLE_LAMPS
    shadingThing(i.draw);
#endif
    return d;
}
// Whether a face is one of those that are left out (raster.slang's culledFaces).
PER_PIXEL bool culled(uint faces, bool front) { return (faces & (front ? 1u : 2u)) != 0u; }
// What the images on the draw make of its look and of the normal at a fragment.
PER_PIXEL void wearAt(inout Look d, inout VSOut i) {
    if (!hasImages(d.meta.x)) return;
    const Chunk chunk = chunkAt(i.triangle);
    const Placed place = placeOf(gScene.runs, chunk.places, chunk.place, gScene.step);
    uint own;
    const Corners t = cornersIn(i.triangle, chunk, place, own);
    float3 n;
    if (wearImages(d, place, gScene.draws, t, floor(i.pos.xy) + 0.5, float2(gScene.step[0].size.xy), n)) i.nrm = n;
}

// Which of a pixel's samples see this triangle, of a draw that an image or a cutter cuts holes into.
PER_PIXEL uint coverAt(uint triangle, float4 pos) {
    const Chunk chunk = chunkAt(triangle);
    const Placed place = placeOf(gScene.runs, chunk.places, chunk.place, gScene.step);
    uint own;
    const Corners t = cornersIn(triangle, chunk, place, own);
    const Look d = lookOf(gScene.runs, chunk.looks, lookIn(chunk), gScene.step);
    const uint2 pixel = uint2(pos.xy);
    const float2 size = float2(gScene.step[0].size.xy);
    uint cover = isOpened(chunk.looks) ? openCover(d, gScene.draws, t, pixel, size) : 15u;
    if (cover != 0u && isHoled(chunk.looks)) cover &= cutCover(d, gScene.draws, t, pixel, size, chunk.place, own);
    return cover;
}

// A fragment's premultiplied colour: display-linear for DisplayReferred, else pre-exposed radiance.
[ForceInline]
float4 shade<let NL : int>(VSOut i, bool front) {
    Look d = lookAt(i);
    d.base.rgb = surfaceColour(d, i.value);
    wearAt(d, i);
    holdMaterial(d);
    float alpha = d.base.a;
    if ((d.meta.x & kFlagDisplay) != 0) return float4(d.base.rgb * alpha, alpha);
    return float4(sceneRadiance<NL>(d, i.world, i.nrm, front) * alpha, alpha);
}

