// Tier 0's GPU resolve on the GPU layer (spike B): production's resolve (t0_common.slang, generated from
// shaders/tier0/tier0_resolve_common.slang with only its binding replaced) storing Y5 as production does.
#include "t0_common.slang"

void pglStore<E : IEntitySink>(Site s, float4 c, Points p) { pglStoreY5<E>(s, c, p); }

[shader("compute")]
[numthreads(256, 1, 1)]
void resolve_simple(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    resolveTile<false, NoEntity>(gid, lid, gR.u.simple_base, gR.u.simple_n);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void resolve_complex(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    resolveTile<true, NoEntity>(gid, lid, gR.u.complex_base, gR.u.complex_n);
}
