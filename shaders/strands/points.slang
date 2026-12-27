// engine.strands, last: where the points of the strands that are drawn are in the picture while the shutter is open, how wide the strands are there, and what they
// send to the eye.
import palladion.gpu.push;
#include "lit.h.slang"
#include "../tier1/half16.slang"
#include "palladion/light_colour.slang"
struct Push {
    StrandsHead* head;
    StrandsBody* bodies;
    StrandsWork* work;
    StrandsDrawn* drawn;
    PointOf* points;
    StrandPoint* to;
    uint rows, columns;           // of the light's picture
    DescriptorHandle<SamplerState> smooth;
    DescriptorHandle<Texture2D<float4>> light;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float3 decoded(float3 c) { return select(c <= 0.04045, c / 12.92, pow((max(c, 0.04045) + 0.055) / 1.055, 2.4)); }
float3 placeOfRow(StrandsBody* b, uint row) {
    float* p = b->places + b->placeAt + 3u * row;
    return float3(p[0], p[1], p[2]);
}
bool isPlace(float3 p) { return all((asuint(p) & 0x7F800000u) != 0x7F800000u); }

static const float kSidesFrom = 0.4;  // px: what is narrower shows the mean of its width alone
// Which way in the picture a way goes, from a place at `at` there.
float3 turnedOn(StrandsBody* b, float3 d, float3 at) {
    const float3 q = turned3(b->picture[1], d);
    return g.head->perspective != 0.0 ? float3(q.xy * at.z - at.xy * q.z, 0.0) : q;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csPoints(uint3 t : SV_DispatchThreadID) {
    if (t.x >= min(g.drawn->points, g.drawn->room)) return;
    const PointOf of = g.points[t.x];
    StrandsBody* b = g.bodies + (of.body >> 16);
    StrandsWork* w = g.work + (of.body >> 16);
    const uint row = of.row & ~POINT_LAST, k = row % b->each;
    const bool last = (of.row & POINT_LAST) != 0u;
    StrandPoint* to = g.to + t.x;
    StrandPoint o = (StrandPoint)0;
    const bool deep = g.head->perspective != 0.0;
    const float3 p = placeOfRow(b, row), q0 = mapped(b->picture[0], p), q1 = mapped(b->picture[1], p), q2 = mapped(b->picture[2], p);
    const BodyOf c = bodyOf(b->head, b->look, b->cells, g.smooth);
    if (!isPlace(p) || (deep && min(min(q0.z, q1.z), q2.z) < 1e-3 * b->scale * c.cell)) {
        *to = o;
        return;
    }
    const float3 over = deep ? 1.0 / float3(q0.z, q1.z, q2.z) : 1.0, at = (p - c.from) / c.cell;
    o.opens = q0.xy * over.x, o.middle = q1.xy * over.y, o.shuts = q2.xy * over.z;
    o.near = 1.0 / max(q1.z, 1e-6), o.goes = packHalf2(q1.z / q0.z - 1.0, q1.z / q2.z - 1.0);
    o.on = last ? 0u : 1u;
    const uint bit = bitOf(uint3(clamp(at, 0.0, float(kGrid) - 1.0)));
    if ((w->seen[bit >> 5] >> (bit & 31u) & 1u) == 0u) {  // the piece before it still ends here
        *to = o;
        return;
    }
    const float stands = unpackHalf2(of.body).x;  // for so many
    // What it covers is spread over so many px at least.
    const float width = b->width * (b->widthAt != ~0u ? b->looks[b->widthAt + row] : 1.0) * b->scale * b->pixel * over.y * stands, wide = max(width, b->spread);
    const bool sided = width > kSidesFrom * stands;
    o.wide = packHalf2(min(wide, 65024.0), width / max(wide, 1e-9) * b->opacity);
    float3 colour = b->color;
    if (b->colorAt != ~0u) {
        float* r = b->looks + b->colorAt + 3u * row;
        const float3 its = float3(r[0], r[1], r[2]);
        colour *= b->encoded != 0u ? decoded(saturate(its)) : its;
    }
    float3 way = (k + 1u < b->each ? placeOfRow(b, row + 1u) : p) - (k == 0u ? p : placeOfRow(b, row - 1u));
    const float size = length(way);
    way = size > 1e-20 ? way / size : float3(0, 0, 1);
    const StrandPlace s = strandPlace(c, strandOf(b->roughness, b->tilt, b->specular), way, deep ? normalize(b->eye - p) : b->eye, toLight(colour), b->near[row]);
    const LightAt in = lightAt(at);
    const float2 texel = 1.0 / float2(float(g.columns) * float(kVolume.x), float(g.rows));
    const float3 scene = mapped(b->scene, p);
    float3 sum = 0.0, uneven = 0.0;
    uint volume = b->volumes;
    [loop] for (uint left = b->lamps; left != 0u; left &= left - 1u) {
        const StrandLamp l = g.head->lamp[firstbitlow(left)];
        const float4 light = lightIn(g.light, g.smooth, texel, in, volume), its = lightIn(g.light, g.smooth, texel, in, volume + 1u);
        sum += lampLit(c, s, lampSeen(l, scene), b->own, (l.flags & STRAND_CASTS) != 0u, light.w, sided, uneven) + roundLit(s, light, its);
        volume += 2u;
    }
    sum += skyLit(s, lightIn(g.light, g.smooth, texel, in, volume).rgb, lightIn(g.light, g.smooth, texel, in, volume + 1u).xyz,
                  lightIn(g.light, g.smooth, texel, in, volume + 2u).rgb, lightIn(g.light, g.smooth, texel, in, volume + 3u).xyz);
    if (!isPlace(sum)) sum = 0.0;
    sum = clamp(sum, 0.0, 65024.0);
    // Over its width from the left of its way in the picture to the right.
    uint sides = 0u;
    if (sided) {
        const float3 along = turnedOn(b, s.t, q1), aside = turnedOn(b, s.b, q1);
        const float2 even = clamp(uneven.yz / max(skyLuma(sum), 1e-9), -1.0, 1.0) * float2(along.x * aside.y < along.y * aside.x ? -1.0 : 1.0, 1.0);
        const int2 v = int2(round(even * 127.0));
        sides = uint(v.x & 255) | uint(v.y & 255) << 8;
    }
    o.light = uint2(packHalf2(sum.x, sum.y), packHalf2(sum.z, 0.0) & 0xffffu | sides << 16);
    *to = o;
}
