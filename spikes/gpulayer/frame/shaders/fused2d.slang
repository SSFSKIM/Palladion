// A frame with no 3D, resolved straight to its output (spike B; the design's 4.7, lever 1): production's resolve
// (t0_common.slang) whose per-pixel store, instead of writing the 16-byte Y5 record for a composite to read back, runs
// that composite on the record in registers. The record's colour words are made exactly as production's store makes
// them (half.slang's f2h), decoded exactly as the composite decodes them (half16.slang's unpackHalf2: exact), and the
// composite's arithmetic is its own text (c2d_funcs.slang, extracted from composite_common.slang): so the output bits
// equal the unfused path's wherever the device evaluates the same expressions the same way. b_s, which only a 3D
// backdrop reads, is not computed.
#include "t0_common.slang"
#define PGL_TARGET gR.target
#define PGL_WIDTH gR.u.width
#include "c2d_funcs.slang"

void pglStore<E : IEntitySink>(Site s, float4 c, Points p) {
    Uniforms U = gR.u;
    if (s.px >= U.width || s.py >= U.height) return;
    // pglStoreY5's colour words.
    uint4 raw = uint4(f2h(c.x) | (f2h(c.y) << 16), f2h(c.z) | (f2h(c.w) << 16), 0u, 0u);
    // composite_common.slang's overlayAt on that record.
    OverlayRec ov;
    ov.raw = raw;
    float2 rg = unpackHalf2(raw.x), ba = unpackHalf2(raw.y);
    ov.o = float3(rg, ba.x);
    ov.a = ba.y;
    ov.b = float4(0.0);
    // composite_2d.slang's step with COMPOSITE_ONE: accumulate(p, pix, float4(background.rgb, 0), float3(0), ov).
    writeFinal(int2(int(s.px), int(s.py)), closeRun(float4(gR.background.rgb, 0.0), float4(float3(0), 1.0), ov));
}

[shader("compute")]
[numthreads(256, 1, 1)]
void fused_simple(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    resolveTile<false, NoEntity>(gid, lid, gR.u.simple_base, gR.u.simple_n);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void fused_complex(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    resolveTile<true, NoEntity>(gid, lid, gR.u.complex_base, gR.u.complex_n);
}
