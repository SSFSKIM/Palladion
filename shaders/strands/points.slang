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

// A place of a strand: from a row on to the next, on the curve through them and their neighbours (Catmull and Rom's).
struct Curve { float3 at, way; uint row, next; float on; bool there; };
Curve curveAt(StrandsBody* b, uint which) {
    Curve c;
    const uint row = which & (1u << POINT_ON) - 1u, k = row % b->each, next = k + 1u < b->each ? row + 1u : row;
    const float on = float(which >> POINT_ON & 511u) / 512.0;
    const float3 p1 = placeOfRow(b, row), p2 = placeOfRow(b, next), pa = k == 0u ? p1 : placeOfRow(b, row - 1u), p0 = isPlace(pa) ? pa : p1;
    float3 p3 = k + 2u < b->each ? placeOfRow(b, row + 2u) : p2;
    if (!isPlace(p3)) p3 = p2;
    const float3 ta = 0.5 * (p2 - p0), tb = 0.5 * (p3 - p1), bend = 3.0 * (p2 - p1) - 2.0 * ta - tb, turn = 2.0 * (p1 - p2) + ta + tb;
    c.at = on > 0.0 ? p1 + on * (ta + on * (bend + on * turn)) : p1, c.way = ta + on * (2.0 * bend + 3.0 * on * turn);
    c.row = row, c.next = next, c.on = on, c.there = isPlace(p1);
    return c;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csPoints(uint3 t : SV_DispatchThreadID) {
    if (t.x >= min(g.drawn->points, g.drawn->room)) return;
    const PointOf of = g.points[t.x];
    StrandsBody* b = g.bodies + (of.body >> 16);
    StrandsWork* w = g.work + (of.body >> 16);
    const Curve curve = curveAt(b, of.row);
    const uint row = curve.row, next = curve.next;
    const float on = curve.on;  // from the one to the other
    bool last = (of.row & POINT_LAST) != 0u;
    StrandPoint* to = g.to + t.x;
    StrandPoint o = (StrandPoint)0;
    const bool deep = g.head->perspective != 0.0;
    float3 p = curve.at, q0 = mapped(b->picture[0], p), q1 = mapped(b->picture[1], p), q2 = mapped(b->picture[2], p);
    const BodyOf c = bodyOf(b->head, b->look, b->cells, g.smooth);
    const float near = max(g.head->near, 1e-6);
    if (!curve.there || !isPlace(p)) {
        *to = o;
        return;
    }
    if (min(min(q0.z, q1.z), q2.z) < near) {
        // Before the camera's near plane: its strand begins or ends there on the way to the point beside it that is behind, or shows nothing.
        const bool before = t.x > 0u && (g.points[t.x - 1u].row & POINT_LAST) == 0u;
        bool cut = false;
        [loop] for (uint side = last ? 1u : 0u; side < (before ? 2u : 1u) && !cut; ++side) {
            const Curve beside = curveAt(b, g.points[side == 0u ? t.x + 1u : t.x - 1u].row);
            const float3 z = float3(q0.z, q1.z, q2.z), to_ = float3(mapped(b->picture[0], beside.at).z, mapped(b->picture[1], beside.at).z, mapped(b->picture[2], beside.at).z);
            if (!beside.there || !isPlace(beside.at) || min(min(to_.x, to_.y), to_.z) <= near * 1.001) continue;
            const float3 share = select(z < near, (near - z) / max(to_ - z, 1e-12), 0.0);
            p = lerp(p, beside.at, saturate(max(share.x, max(share.y, share.z)) + 1e-5)), cut = true, last = last || side == 1u;
        }
        if (!cut) {
            *to = o;
            return;
        }
        q0 = mapped(b->picture[0], p), q1 = mapped(b->picture[1], p), q2 = mapped(b->picture[2], p);
    }
    const float3 over = deep ? 1.0 / float3(q0.z, q1.z, q2.z) : 1.0, at = inCells(c, p);
    o.opens = q0.xy * over.x, o.middle = q1.xy * over.y, o.shuts = q2.xy * over.z;
    o.near = 1.0 / max(q1.z, 1e-6), o.goes = packHalf2(q1.z / q0.z - 1.0, q1.z / q2.z - 1.0);
    o.on = last ? 0u : 1u;
    if (!seenAt(w, at)) {  // the piece before it still ends here
        *to = o;
        return;
    }
    const float3 toEye = deep ? normalize(b->eye - p) : b->eye;
    const float4 lets = lerp(unpackNear(b->near[row].lets), unpackNear(b->near[next].lets), on);
    const float stands = unpackHalf2(of.body).x;  // for so many
    // What it covers is spread over so many px at least.
    const float width = b->width * (b->widthAt != ~0u ? lerp(b->looks[b->widthAt + row], b->looks[b->widthAt + next], on) : 1.0) * b->scale * b->pixel * over.y * stands, wide = max(width, b->spread);
    const bool sided = width > kSidesFrom * stands;
    o.wide = packHalf2(min(wide, 65024.0), width / max(wide, 1e-9) * b->opacity);
    float3 colour = b->color;
    if (b->colorAt != ~0u) {
        float* r = b->looks + b->colorAt + 3u * row; float* s = b->looks + b->colorAt + 3u * next;
        const float3 its = lerp(float3(r[0], r[1], r[2]), float3(s[0], s[1], s[2]), on);
        colour *= b->encoded != 0u ? decoded(saturate(its)) : its;
    }
    float3 way = curve.way;
    const float size = length(way);
    way = size > 1e-20 ? way / size : float3(0, 0, 1);
    const StrandPlace s = strandPlace(c, strandOf(b->roughness, b->tilt, b->specular), way, toEye, toLight(colour), lets, lerp(unpackNear(b->near[row].cells), unpackNear(b->near[next].cells), on));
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
        float2 even = clamp(uneven.yz / max(skyLuma(sum), 1e-9), -1.0, 1.0) * float2(along.x * aside.y < along.y * aside.x ? -1.0 : 1.0, 1.0);
        // 1 + 3 x h + 2.5 y (3 h h - 1) over the width, h from -1 to 1 (lay.slang), is to be nowhere less than a tenth.
        const float at = even.y > 0.0 ? clamp(-even.x / (5.0 * even.y), -1.0, 1.0) : -sign(even.x), least = min(3.0 * even.x * at + 2.5 * even.y * (3.0 * at * at - 1.0), 5.0 * even.y - 3.0 * abs(even.x));
        even *= min(0.9 / max(-least, 1e-6), 1.0);
        const int2 v = int2(round(even * 127.0));
        sides = uint(v.x & 255) | uint(v.y & 255) << 8;
    }
    o.light = uint2(packHalf2(sum.x, sum.y), packHalf2(sum.z, 0.0) & 0xffffu | sides << 16);
    *to = o;
}
