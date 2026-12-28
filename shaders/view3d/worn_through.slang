// The raster of the see-through surfaces that wear a package's material, before a view is lit: it writes down where each of
// their fragments is (through.slang), but for those that lie behind what is opaque at all of their samples.
#include "tier1_geometry.slang"
#include "tier1_depth.slang"
#include "lamps_of.slang"

[shader("vertex")]
VSOut vsSee(uint vid : SV_VertexID) { return vsMesh(vid); }

// What is opaque is told by the view's surfaces, whose triangles lie up to a pixel and a half from their planes: so only what is
// behind a plane four pixels further back is left out. The lists ask each sample again.
bool hidden(int2 p, DepthPlane dp, uint coverage) {
    const Surfaces opaque = litOf(gScene.shaded)->surfaces;
    SurfaceCamera* c = litOf(gScene.shaded)->camera;
    const float z = depthAt(dp, float2(p) + 0.5);
    const uint count = surfaceCount(opaque, p);
    for (uint k = 0u; k < count && coverage != 0u; ++k) {
        const Surface f = surfaceAt(opaque, p, k);
        if ((f.samples & coverage) == 0u) continue;
        const float3 on = surfacePoint(c, p, f) - f.flat * (4.0 * surfacePixel(c, f));
        [ForceUnroll] for (uint s = 0u; s < 4u; ++s) {
            if ((f.samples & coverage & 1u << s) == 0u) continue;
            const float2 at = float2(p) + kSurfaceSamples[s];
            const float3 aside = c->across * at.x + c->down * at.y;
            const bool deep = c->perspective != 0.0;
            const float3 from = deep ? c->origin : c->origin + aside, way = deep ? c->ahead + aside : c->ahead;
            const float falls = dot(way, f.flat);
            if (!(falls < 0.0)) continue;
            const float4 there = clipAt(gScene.step, from + way * (dot(on - from, f.flat) / falls));
            if (there.w > 0.0 && sampleDepthAt(z, dp.slope, s) < there.z / there.w) coverage &= ~(1u << s);
        }
    }
    return coverage == 0u;
}

void worn(VSOut i, bool front, uint coverage) {
    const DepthPlane dp = depthPlane(i.clip, float2(gScene.step->size.xy));
    if (culled(i.faces, front) || !wearsShader(lookAt(i))) return;
    const uint2 p = uint2(i.pos.xy);
    if (hidden(int2(p), dp, coverage)) return;
    const uint at = bumpTakeGuarded(gScene.counter, 1u);
    if (bumpRefused(at)) return;
    ThroughEntry e = { p.x | p.y << 16, i.triangle + 1u, coverage, 0u };
    e.next = gScene.heads[p.y * gScene.step->size.x + p.x].exchange(at + 1u);
    ((ThroughEntry*)gScene.nodes)[at] = e;
}
// Metal: once for each covered sample from its first atomic on (see_through.slang).
#ifdef VIEW_GATED
[shader("fragment")]
void fsWornGated(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sid : SV_SampleIndex) {
    if (sid == firstCoveredSample(coverage)) worn(i, front, coverage);
}
#else
[shader("fragment")]
void fsWorn(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage) { worn(i, front, coverage); }
#endif
