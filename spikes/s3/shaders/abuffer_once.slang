// Experiment (workstream apple-tile): the per-pixel A-buffer build with its side effects guarded to run once per
// fragment on Apple GPUs.
//
// app/tile_probe.mm (`rate`, `hoist`) shows what the first round could not explain: with multisampling an Apple GPU
// runs the sample-independent part of a fragment function once per pixel, but repeats every device-memory write
// once per covered sample, whatever the function asks for. fsABuildPixel therefore inserts four identical nodes
// for a fully covered pixel. Here the insertion runs only for the first covered sample of the fragment; everything
// before it is unchanged and still sample-independent. Metal only: on an immediate-mode GPU the sample-index
// input would turn the whole function into a per-sample one. Selected by S3_EXP_ABUF_ONCE=1 with --technique abufpix.
#include "abuffer.slang"

[shader("fragment")]
void fsABuildPixelOnce(VSOut i, bool front : SV_IsFrontFace, uint coverage : SV_Coverage, uint sid : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float zc = depthAt(dp, float2(p) + 0.5);
    float2 dz = dp.slope;
    uint m = 0;
    for (int s = 0; s < 4; ++s) {
        float zs = planeSample(zc, dz, s);
        if (((coverage >> uint(s)) & 1u) != 0 && zs >= loadMS(gABuf.opaqueDepth, p, s)) m |= 1u << uint(s);
    }
    if (m == 0) return;
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    bool display = (gScene.draws[i.drawIdx].meta.y & kFlagDisplayReferred) != 0;
    float4 c = display ? sh.display : sh.scene;
    if (sid != firstbitlow(coverage)) return;   // the writes below: once per fragment
    uint idx = gABuf.counter[0].add(1) + 1;
    if (idx >= gScene.step.limits.x) return;
    uint cell = uint(p.y) * gScene.step.size.x + uint(p.x);
    uint prev = gABuf.heads[cell].exchange(idx);
    uint b = idx * 8;
    gABuf.nodes[b + 0] = prev;
    gABuf.nodes[b + 1] = asuint(zc);
    gABuf.nodes[b + 2] = asuint(dz.x);
    gABuf.nodes[b + 3] = asuint(dz.y);
    gABuf.nodes[b + 4] = (i.drawIdx << 16) | subIdOf(i.aux);
    gABuf.nodes[b + 5] = packHalf2(c.r, c.g);
    gABuf.nodes[b + 6] = packHalf2(c.b, c.a);
    gABuf.nodes[b + 7] = m;
}
