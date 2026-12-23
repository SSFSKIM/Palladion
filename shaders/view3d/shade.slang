// The colour of an opaque surface at a pixel, from the number of a triangle that ids.slang has drawn there: what the
// raster's fragment would have made of it, once for each different triangle of the pixel, and at its centre as there.
//
// A triangle's number is one more than its place among the frame's opaque ones, which are counted in chunks of
// 1 << bits: a draw begins a chunk, so a chunk is of one draw (triangle_ids.h has the numbering).
//
// The includer has tier1_scene.slang's records and defines SHADED, a Shaded*.
#pragma once
#define PQ_PROBE 0
#define PQ_LIGHT 0
#define PQ_IDF 0
#define PQ_LOAD_ONE false
#define PQ_BLOCKS 0
struct Chunk {
    uint draw;
    uint mesh;      // whose address: Shaded's list
    uint vertices;  // words from there to the draw's: a position and a normal each
    uint indices;   // words from there to those of the chunk's first triangle
};
// What a view's kernels shade from. The addresses are known only while a frame is recorded: addresses.slang writes this,
// and after it one address for each mesh and for each surface given as a formula.
struct Shaded {
    StepUniforms* step;
    DrawRec* draws;
    Chunk* chunks;
    uint bits;
    uint pad;
};
struct MeshWords { uint* words; };

Chunk chunkOf(Shaded* v, uint id) { return v->chunks[(id - 1u) >> v->bits]; }
uint drawOf(Shaded* v, uint id) { return v->chunks[(id - 1u) >> v->bits].draw; }

#ifdef SHADED
#if PQ_LIGHT
#include "lamps.slang"
#endif
#include "shading.slang"
float3 words3(uint* from) { return float3(asfloat(from[0]), asfloat(from[1]), asfloat(from[2])); }
float3 clipOf(DrawRec d, float3 p) { return (d.mvp[0] * p.x + d.mvp[1] * p.y + d.mvp[2] * p.z + d.mvp[3]).xyw; }

// Radiance with alpha 1, or display-linear light with alpha 0, rounded to halves as a target would keep them.
float4 surfaceColour(uint id, int2 p) {
#if PQ_PROBE == 5
    return float4(roundHalf3(float3(float2(p) * 0.0001, 0.2)), 1.0);
#endif
#if PQ_PROBE == 1
    return float4(roundHalf3(float3(id & 255u, id >> 8 & 255u, id >> 16) * (0.3 / 255.0)), 1.0);
#endif
    const Chunk chunk = chunkOf(SHADED, id);
    const DrawRec d = SHADED->draws[chunk.draw];
    if ((d.meta.x & kFlagDisplay) != 0u) return float4(roundHalf3(d.base.rgb), 0.0);
#if PQ_PROBE == 2
    return float4(roundHalf3(sceneRadiance<kLightsDynamic>(d, float3(p, 1.0) * 0.001, float3(0.1, float2(p) * 0.001), true)), 1.0);
#endif
    uint* mesh = ((MeshWords*)(SHADED + 1))[chunk.mesh].words;
    uint* at = mesh + chunk.indices + 3u * ((id - 1u) & ((1u << SHADED->bits) - 1u));
    uint* vertices = mesh + chunk.vertices;
    uint* a = vertices + 6u * at[0];
    uint* b = vertices + 6u * at[1];
    uint* c = vertices + 6u * at[2];
    const float3 pa = words3(a), pb = words3(b), pc = words3(c);
    // Where the pixel's centre is on the triangle's plane: homogeneous, so that no corner is divided by its own w, which
    // may be behind the camera.
    const float3 ca = clipOf(d, pa), cb = clipOf(d, pb), cc = clipOf(d, pc);
    const float2 size = float2(SHADED->step[0].size.xy);
    const float3 to = float3((float2(p) + 0.5) / size * float2(2.0, -2.0) + float2(-1.0, 1.0), 1.0);
    const float3 bc = cross(cb, cc);
    float3 w = float3(dot(bc, to), dot(cross(cc, ca), to), dot(cross(ca, cb), to));
    w /= w.x + w.y + w.z;
    const float3 at3 = pa * w.x + pb * w.y + pc * w.z;
    const float3 world = (d.model[0] * at3.x + d.model[1] * at3.y + d.model[2] * at3.z + d.model[3]).xyz;
    const float3 n = words3(a + 3) * w.x + words3(b + 3) * w.y + words3(c + 3) * w.z;
    const float3 normal = (d.normal[0] * n.x + d.normal[1] * n.y + d.normal[2] * n.z).xyz;
#if PQ_PROBE == 3
    return float4(roundHalf3(world + normal), dot(ca, bc) > 0.0 ? 1.0 : 0.9);
#endif
#if PQ_LIGHT
    Footprint f;
    {
        const float3 along[2] = { float3(2.0 / size.x, 0, 0), float3(0, -2.0 / size.y, 0) };
        float3 pd[2], nd[2];
        [ForceUnroll] for (uint i = 0; i < 2; ++i) {
            const float3 t = to + along[i];
            float3 q = float3(dot(bc, t), dot(cross(cc, ca), t), dot(cross(ca, cb), t));
            q /= q.x + q.y + q.z;
            const float3 o = pa * q.x + pb * q.y + pc * q.z, m = words3(a + 3) * q.x + words3(b + 3) * q.y + words3(c + 3) * q.z;
            pd[i] = (d.model[0] * o.x + d.model[1] * o.y + d.model[2] * o.z + d.model[3]).xyz - world;
            nd[i] = normalize((d.normal[0] * m.x + d.normal[1] * m.y + d.normal[2] * m.z).xyz) - normalize(normal);
        }
        f.positionX = pd[0]; f.positionY = pd[1]; f.normalX = nd[0]; f.normalY = nd[1];
    }
    return float4(roundHalf3(litRadiance(d, world, normal, dot(ca, bc) > 0.0, f)), 1.0);
#endif
    return float4(roundHalf3(sceneRadiance<kLightsDynamic>(d, world, normal, dot(ca, bc) > 0.0)), 1.0);
}

// The colours of a pixel's four samples; `background`, which is display-linear, where nothing opaque is drawn.
void sampleColours(uint id[4], int2 p, float3 background, out float4 colour[4]) {
    uint todo = 15u;
    [ForceUnroll] for (uint s = 0; s < 4; ++s) {
        colour[s] = float4(background, 0.0);
        if (id[s] == 0u) todo &= ~(1u << s);
    }
#if PQ_PROBE == 4
    if (todo != 0u) {
        const float4 one = surfaceColour(id[firstbitlow(todo)], p);
        [ForceUnroll] for (uint s = 0; s < 4; ++s) if (id[s] != 0u) colour[s] = one;
        return;
    }
#endif
    while (todo != 0u) {
        const uint first = firstbitlow(todo), which = id[first];
        const float4 c = surfaceColour(which, p);
        [ForceUnroll] for (uint s = 0; s < 4; ++s)
            if (id[s] == which) {
                colour[s] = c;
                todo &= ~(1u << s);
            }
    }
}
#endif
