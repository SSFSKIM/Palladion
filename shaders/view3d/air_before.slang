// What a picture of a shutter's quarters shows through the air, out to the distance that it has at each pixel. The background
// already has its air: replace only what the picture covers, and no air at all for a light that covers nothing.
import palladion.gpu.push;
#include "air.slang"
#include "air_quarter.slang"
#include "lines.h.slang"
struct Push {
    AirShutter* air;
    [MayBeNull] BodyAt* bodies;
    uint width, height, shown, pictures;
    DescriptorHandle<Texture2D<float4>> from0, from1, from2, from3, more, extra;
    DescriptorHandle<RWTexture2D<uint4>> to0, to1, to2, to3;
    DescriptorHandle<RWTexture2D<float4>> kept, passed;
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
    if (more.w <= 0.0) return;  // the quarters are defined only where the picture touches the pixel
    const float z = more.z / more.w;
    const int3 p = int3(pixel, 0);
    const float4 part[LINE_PARTS] = { g.from0.Load(p), g.from1.Load(p), g.from2.Load(p), g.from3.Load(p) };
    uint4 out[LINE_PARTS];
    [loop] for (uint q = 0; q < LINE_PARTS; ++q) {
        const float4 l = part[q];
        out[q] = uint4(0);
        if (!any(l > 0.0)) continue;
        AirHead* air = airMomentAt(g.air, (float(q) + 0.5) / float(LINE_PARTS));
        const AirSum a = airSum(air, float2(pixel) + 0.5, z);
        if (g.shown != 0u) {
            // As lines_over.slang's lineOn: keep the light beside the shown colour, even where the latter is black.
            const float3 shown = l.a * (1.0 - a.hides) + (l.rgb * a.left + l.a * a.plain) * a.hides;
            out[q] = airQuarter(float4(shown, l.a), l.a * (a.light + a.adds), a.weight, a.open);
        } else if (l.a > 0.0 && any(a.hides < 1.0) && airMixes(a)) {
            // A coloured screen over light: one share can't say how much of each colour it takes (resolve_pixel.slang).
            const AirMeets meets = airMeetsOver(air, a, l.rgb / l.a, true);
            const float3 shown = 1.0 - (1.0 - meets.over(a.plain)) * a.hides;
            out[q] = airQuarter(float4(0, 0, 0, l.a), l.a * shown, 0.0, 0.0);
        } else {
            const Air o = airOver(a);
            out[q] = airQuarter(float4(o.left * l.rgb + l.a * o.light, l.a), float3(0), 1.0, 1.0);
        }
    }
    g.to0[pixel] = out[0], g.to1[pixel] = out[1], g.to2[pixel] = out[2], g.to3[pixel] = out[3];
}
