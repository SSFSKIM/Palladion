#include "clip_common.slang"
Plane setUp(uint id, int2 corner, out uint box) {
    box = 0;
    Scene* s = g.scene;
    const Chunk c = s->chunks[(id - 1) >> kChunkBits];
    uint* i = c.indices + 3 * ((id - 1) & ((1u << kChunkBits) - 1));
    Record* r = s->records + c.draw;
    const float3 p[3] = { at3(c.mesh, i[0] * 6), at3(c.mesh, i[1] * 6), at3(c.mesh, i[2] * 6) };
    float3 v[3];
    float z[3];
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const float4 q = clipOf(r, p[k]);
        v[k] = aboutPixel(s, q, corner), z[k] = q.z;
    }
    Plane t;
    t.id = 0, t.draw = c.draw, t.flat = 0, t.pad = 0;
    t.e0 = cross(v[1], v[2]), t.e1 = cross(v[2], v[0]), t.e2 = cross(v[0], v[1]);
    // y runs down here, so what winds as a front face does has its sign turned.
    const float det = dot(v[0], t.e0);
    const bool front = det < 0;
    if (det == 0 || (c.both == 0 && front == (r->meta.y != 0))) return t;
    const float by = 1 / det;
    t.e0 *= by, t.e1 *= by, t.e2 *= by;
    if (max(t.e0.x, 0) * 8 + max(t.e0.y, 0) * 8 + t.e0.z < 0 || max(t.e1.x, 0) * 8 + max(t.e1.y, 0) * 8 + t.e1.z < 0 || max(t.e2.x, 0) * 8 + max(t.e2.y, 0) * 8 + t.e2.z < 0) return t;
    // The tile's pixels that it may reach: first and last in x, then in y, in three bits each.
    box = 7u << 3 | 7u << 9 | 1u << 12;
    if (min(v[0].z, min(v[1].z, v[2].z)) > 0) {
        const float2 a = v[0].xy / v[0].z, b = v[1].xy / v[1].z, d = v[2].xy / v[2].z, low = min(a, min(b, d)) - 1e-3, high = max(a, max(b, d)) + 1e-3;
        if (any(high < 0) || any(low >= 8)) { box = 0; return t; }
        const uint2 from = uint2(clamp(low, 0, 7)), to = uint2(clamp(high, 0, 7));
        box = from.x | to.x << 3 | from.y << 6 | to.y << 9 | 1u << 12;
    }
    t.z = t.e0 * z[0] + t.e1 * z[1] + t.e2 * z[2];
    const float3 flat = normalize(turned(r, cross(p[1] - p[0], p[2] - p[0])));
    const float3 to = s->step.camPos.w > .5 ? s->step.camPos.xyz - worldOf(r, p[0]) : s->step.camBack.xyz;
    t.id = id, t.flat = octahedral(dot(flat, to) < 0 ? -flat : flat, 14);
    return t;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csSetup(uint3 at : SV_DispatchThreadID) {
    if (at.x >= g.counts.items) return;
    const Item i = g.items[at.x];
    uint box;
#ifdef SWIFT
    const Plane t = setUp(i.id, cornerOf(i.tile), box);
    uint2 touch = 0;
    if (t.id != 0) {
        // Where the pixel's corner that lies furthest in is inside each side.
        const float a = t.e0.z + max(t.e0.x, 0) + max(t.e0.y, 0), b = t.e1.z + max(t.e1.x, 0) + max(t.e1.y, 0), c = t.e2.z + max(t.e2.x, 0) + max(t.e2.y, 0);
        [ForceUnroll] for (uint k = 0; k < 64; ++k) {
            const float x = float(k & 7), y = float(k >> 3);
            const float in = min(a + t.e0.x * x + t.e0.y * y, min(b + t.e1.x * x + t.e1.y * y, c + t.e2.x * x + t.e2.y * y));
            touch[k >> 5] |= (in >= 0 ? 1u : 0u) << (k & 31);
        }
        const uint2 to = uint2(box >> 3 & 7, box >> 9 & 7), from = uint2(box & 7, box >> 6 & 7);  // a thin one's sides meet far out
        const uint columns = ((2u << to.x) - (1u << from.x)) * 0x01010101u;
        const uint low = to.y >= 3 ? ~0u : (1u << (8 * to.y + 8)) - 1, high = to.y >= 7 ? ~0u : to.y >= 4 ? (1u << (8 * to.y - 24)) - 1 : 0;
        const uint low0 = from.y >= 4 ? 0u : ~0u << (8 * from.y), high0 = from.y >= 4 ? ~0u << (8 * from.y - 32) : ~0u;
        touch &= uint2(columns & low & low0, columns & high & high0) & g.open[i.tile];
    }
    g.touch[at.x] = touch;
    if (any(touch)) g.planes[at.x] = t;
#else
    g.planes[at.x] = setUp(i.id, cornerOf(i.tile), box);
    g.items[at.x].tile = box;
#endif
}
