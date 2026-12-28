// engine.strands.shade (shade.h.slang): what each lamp's light becomes as it goes through the bodies of strands, slice by slice.
//
//   csAim    how each body is seen from each of its lamps
//   csShade  so many slices on from one that is there: what of the light still comes, times what the strands between let through. A place on a slice is reached
//            from all over the lamp: it takes the mean of four places of the slice begun at, which lie the farther apart the farther on it is
//
// Twice: what is solid in the cells is left out for the surfaces about, for it is in the scene and throws its own shadow; the strands themselves have it in.
import palladion.gpu.push;
#include "shade.h.slang"
struct Push {
    StrandsHead* head;
    StrandsBody* bodies;
    StrandShade* shades;          // kStrandLamps for each body
    uint body, lamp;
    uint which, first;            // the picture's part; the slice to go on from, kNone to begin with one
    DescriptorHandle<SamplerState> smooth;
    DescriptorHandle<RWTexture2D<float2>> to;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kNone = 0xffffffffu, kShadeRun = 8u;

BodyOf bodyIn(StrandsBody* b) { return bodyOf(b->head, b->look, b->cells, g.smooth); }

[shader("compute")]
[numthreads(8, 1, 1)]
void csAim(uint3 t : SV_DispatchThreadID) {
    const uint body = t.x / kStrandLamps, lamp = t.x % kStrandLamps;
    if (body >= g.head->bodies || lamp >= g.head->lamps) return;
    StrandsBody* b = g.bodies + body;
    g.shades[t.x] = shadeOf(b, bodyIn(b), g.head->lamp[lamp]);
}

float2 before(int2 p, uint slice) { return any(p < 0) || any(p >= int(kShadeSide)) ? 1.0 : g.to[shadeTexel(uint2(p), slice, g.which)]; }
float2 mixedBefore(float2 at, uint slice) {
    const float2 low = floor(at - 0.5), f = at - 0.5 - low;
    const int2 p = int2(low);
    return lerp(lerp(before(p, slice), before(p + int2(1, 0), slice), f.x), lerp(before(p + int2(0, 1), slice), before(p + int2(1, 1), slice), f.x), f.y);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csShade(uint3 t : SV_DispatchThreadID) {
    const StrandShade s = g.shades[g.body * kStrandLamps + g.lamp];
    if (any(t.xy >= kShadeSide) || s.on == 0u) return;
    if (g.first == kNone) {
        g.to[shadeTexel(t.xy, 0u, g.which)] = 1.0;
        return;
    }
    StrandsBody* b = g.bodies + g.body;
    const BodyOf c = bodyIn(b);
    const float2 mine = float2(t.xy) + 0.5;
    const float2 at = mine * (2.0 / float(kShadeSide)) - 1.0;
    // The line of light that comes to this place of every slice: a point and what a step in depth adds.
    const float3 ex = s.x.xyz / dot(s.x.xyz, s.x.xyz), ey = s.y.xyz / dot(s.y.xyz, s.y.xyz), none = -(ex * s.x.w + ey * s.y.w + s.z.xyz * s.z.w);
    const float3 aside = ex * at.x + ey * at.y;
    const float3 start = none + (s.deep != 0.0 ? 0.0 : aside), on = s.z.xyz + (s.deep != 0.0 ? aside : 0.0);
    const float3 way = -normalize(on);
    const float stretch = length(on), many = goingOf(c.per, way).many;
    const float begun = shadeDepth(s, float(g.first));
    float2 sum = 0.0;
    float was = begun;
    [loop] for (uint k = 1; k <= kShadeRun; ++k) {
        const uint slice = g.first + k;
        if (slice >= kShadeDeep) return;
        const float depth = shadeDepth(s, float(slice)), step = (depth - was) * stretch;
        if (slice < kShadeIn) {
            const uint looks = clamp(uint(step * many + 0.999), 1u, 12u);  // each a cell on, or nearly
            const float by = step / float(looks);
            [loop] for (uint q = 0; q < looks; ++q) {
                // In the finest: coarser ones lay a thin coat out over what is open above it, and light that comes along it is lost there.
                const Cell its = cellAt(c, (start + on * lerp(was, depth, (float(q) + 0.5) / float(looks))) * c.per, 0u);
                sum += by * float2(covers(its, way), its.solid * many);
            }
        }
        const float apart = asideBetween(s, begun, depth) * (0.5 * float(kShadeSide)) * (s.deep != 0.0 ? 0.57735 : 0.5);  // of the mean square of a side, or of a disc
        const float2 u = s.wide[0] * apart, v = s.wide[1] * apart;
        const float2 light = 0.25 * (mixedBefore(mine + u + v, g.first) + mixedBefore(mine + u - v, g.first) + mixedBefore(mine - u + v, g.first) + mixedBefore(mine - u - v, g.first));
        g.to[shadeTexel(t.xy, slice, g.which)] = light * exp(-min(float2(sum.x, sum.x + sum.y), 20.0));
        was = depth;
    }
}
