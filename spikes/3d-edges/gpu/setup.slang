#include "clip_common.slang"
Plane setUp(uint id, int2 corner) {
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
    g.planes[at.x] = setUp(i.id, cornerOf(i.tile));
}
