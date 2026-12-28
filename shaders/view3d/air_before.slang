// What a picture of a shutter's quarters shows through the air, out to the distance that it has at each pixel. The background
// already has its air: replace only what the picture covers, and no air at all for a light that covers nothing.
import palladion.gpu.push;
#include "air.slang"
#include "lines.h.slang"
struct Push {
    AirShutter* air;
    [MayBeNull] BodyAt* bodies;
    uint width, height, shown, pictures;
    DescriptorHandle<Texture2D<float4>> from0, from1, from2, from3, more, extra;
    DescriptorHandle<RWTexture2D<float4>> to0, to1, to2, to3, kept, passed;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
BodyAt* viewBodies() { return g.bodies; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csBefore(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.width || id.y >= g.height) return;
    const int2 pixel = int2(id.xy);
    float4 more = g.more.Load(int3(pixel, 0));
    // Spare pictures (light round what is drawn) have no distance of their own.
    if (g.pictures > LINE_PARTS + 1) g.passed[pixel] = g.extra.Load(int3(pixel, 0));
    g.kept[pixel] = more;
    if (more.w <= 0.0) {
        g.to0[pixel] = g.to1[pixel] = g.to2[pixel] = g.to3[pixel] = float4(0);
        return;
    }
    const float z = more.z / more.w;
    const int3 p = int3(pixel, 0);
    float4 part[LINE_PARTS] = { g.from0.Load(p), g.from1.Load(p), g.from2.Load(p), g.from3.Load(p) };
    [loop] for (uint q = 0; q < LINE_PARTS; ++q) {
        float4 l = part[q];
        if (!any(l > 0.0)) continue;
        AirHead* air = airMomentAt(g.air, (float(q) + 0.5) / float(LINE_PARTS));
        const AirSum a = airSum(air, float2(pixel) + 0.5, z);
        if (g.shown != 0u) l.rgb = airOnShown(air, a).over(l.rgb, l.a);
        else {
            const Air o = airOver(a);
            l.rgb = o.left * l.rgb + l.a * o.light;
        }
        part[q] = l;
    }
    g.to0[pixel] = part[0], g.to1[pixel] = part[1], g.to2[pixel] = part[2], g.to3[pixel] = part[3];
}
