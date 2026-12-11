// Today's binding model (cpp/rhi's ParameterBlocks) on the layer: legacy.h's Binder.
struct LegacyU { uint n; uint add; uint pad0; uint pad1; };
struct LegacyParams {
    ConstantBuffer<LegacyU> u;
    StructuredBuffer<uint> src;
    RWStructuredBuffer<uint> dst;
};
ParameterBlock<LegacyParams> gL;

[shader("compute")]
[numthreads(64, 1, 1)]
void csLegacyAdd(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gL.u.n) return;
    gL.dst[t.x] = gL.src[t.x] + gL.u.add;
}
