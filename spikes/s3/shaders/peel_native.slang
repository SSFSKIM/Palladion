// s3-samples: 4 (the follow-up variants assume four samples: 4-bit masks, 4 lanes per pixel; not built for other counts)
// Follow-up round (gen-transp): plain depth peeling under the raster occlusion rule ("peel+rz"), the like-for-like
// reference of the A-buffer variants whose early depth test is the occlusion test. Vulkan only: under sample-rate
// shading Vulkan's SV_Position.z is the rasteriser's depth at the sample (the value its depth test compares); Metal
// gives the pixel centre's. Ordering among translucent fragments is plain peeling's (plane depth, draw id, sub-id).
#include "peel.slang"

[shader("fragment")]
LayerOut fsPeelFullRZ(VSOut i, bool front : SV_IsFrontFace, uint s : SV_SampleIndex) {
    float2 ems = fwidth(i.uv);
    DepthPlane dp = depthPlane(i.clip);
    int2 p = int2(i.pos.xy);
    float z = sampleDepth(dp, p, int(s));
    bool eligible = i.pos.z >= loadMS(gPeel.opaqueDepth, p, int(s));
    if (eligible) {
        float pz = loadMS(gPeel.prevDepth, p, int(s));
        uint2 pk = loadMS(gPeel.key, p, int(s));
        uint id = i.drawIdx, sub = subIdOf(i.aux);
        eligible = z < pz || (z == pz && (id < pk.x || (id == pk.x && sub < pk.y)));
    }
    if (!eligible) discard;
    Shaded sh = shadeFragment(surfaceOf(i), front, ems);
    LayerOut o;
    o.scene = sh.scene;
    o.display = sh.display;
    o.key = uint2(i.drawIdx, subIdOf(i.aux));
    o.depth = z;
    return o;
}
