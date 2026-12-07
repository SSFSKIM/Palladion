// Half precision in storage: a RWStructuredBuffer<half> (16-bit storage on SPIR-V).
struct HalfParams {
    RWStructuredBuffer<uint> out;
    RWStructuredBuffer<half> io;    // io[0..1] = 1.5h, 2.25h as packed halves (written by the host as one uint)
};
ParameterBlock<HalfParams> gH;

[shader("compute")]
[numthreads(64, 1, 1)]
void csHalfStorage(uint3 tid : SV_DispatchThreadID) {
    if (tid.x != 0) return;
    half s = gH.io[0] * gH.io[1];   // 3.375 (0x42c0)
    gH.io[2] = s;
    gH.out[0] = uint(bit_cast<uint16_t>(s));
}
