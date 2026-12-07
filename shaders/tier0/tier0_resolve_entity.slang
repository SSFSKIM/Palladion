// Tier 0's GPU resolve that also writes FD5's entity buffer (tier0_resolve_common.slang), at the
// first step of a frame that requests it: group 0 as in tier0_resolve, and the entity buffer as group 1.
#include "tier0_resolve_common.slang"

struct EntityOut {
    RWStructuredBuffer<uint> entity;
};
ParameterBlock<EntityOut> gE;

struct EntityBuffer : IEntitySink {
    static void write(uint pixel, uint entity) { gE.entity[pixel] = entity; }
};

[shader("compute")]
[numthreads(256, 1, 1)]
void resolve_simple_entity(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    resolveTile<false, EntityBuffer>(gid, lid, gR.u.simple_base, gR.u.simple_n);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void resolve_complex_entity(uint3 gid : SV_GroupID, uint lid : SV_GroupIndex) {
    resolveTile<true, EntityBuffer>(gid, lid, gR.u.complex_base, gR.u.complex_n);
}
