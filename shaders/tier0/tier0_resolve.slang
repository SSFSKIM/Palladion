// Tier 0's GPU resolve without FD5's entity buffer (tier0_resolve_common.slang): group 0 only, so no
// entry point here declares the entity buffer, which a pass that does not write it must not do.
#include "tier0_resolve_common.slang"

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
