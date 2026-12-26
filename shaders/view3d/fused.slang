// Trial only: the light of a surface whose material the author's code has just said, in the same kernel: what lit.slang's
// surfaceLight makes of the record, without writing the record and reading it back.
#include "half16.slang"
#include "lamps_of.slang"
struct FusedArrives : IArriving {
    Lit* lit;
    Surface at;
    int2 p;
    bool leans;
    float share(uint lamp) { return shareAt(lit, lamp, p, at); }
#ifdef VIEW_ALL_ROUND
    Round around(Lit* lit, float up) { return roundIn(lit->around, p, at, leans, up); }
#endif
};
// The picture of `record` at the point, as a record of light alone.
public uint4 fusedLight(uint* shaded, MaterialView* view, FoundPoint found, uint4 record) {
    const Surface f = found.on;
    if (view->through != 0u || !f.lit) return record;
    const MaterialRecord r = unpackMaterial(record, f.normal);
    // Bit 28 is free in a record of light alone: the trial's resolve passes such a tile by.
    const uint whole = found.whole ? 1u << 28 : 0u;
    if (r.alone) return uint4(record.x | whole, record.yzw);
    Shaded* v = (Shaded*)shaded;
    Lit* lit = litOf(v);
    const float3 at = surfacePoint(lit->camera, found.p, f);
    const float3 toEye = v->step[0].camPos.w > 0.5 ? normalize(v->step[0].camPos.xyz - at) : v->step[0].camBack.xyz;
    float3 normal = f.normal;
    bool leans = false;
    if (r.bent) normal = towardsViewer(r.normal, toEye), leans = true;
    Scattering s = metalRough(r.base, r.metal, r.roughness, r.emitted, at, normal, toEye);
    s.width = widthInPixel(s.width, 0.0, r.spread);
    const FusedArrives arriving = { lit, f, found.p, leans };
    const float3 light = roundHalf3(litLight(lit, s, f.flat, v->step[0].env.rgb, r.open, drawOf(v, f.triangle), arriving));
    return uint4(1u << 31 | whole, asuint(light.x), asuint(light.y), asuint(light.z));
}
