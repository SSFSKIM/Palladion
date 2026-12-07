// Half precision: binary16 arithmetic (not promoted), the float16_t spelling, vector math, packing.
// Bits are read with bit_cast<uint16_t>: Slang 2026.17 has no asuint16 on the metal target (E36107).
// io[0] = 2048, io[1] = 3, io[2] = bits of 131008.0f (twice the largest half), io[3] = 1, io[4] = 2^24, io[5] = 1e-5f, io[6] = 2^-14 (smallest normal half).
#include "common.slang"

[shader("compute")]
[numthreads(64, 1, 1)]
void csHalf(uint3 tid : SV_DispatchThreadID) {
    if (tid.x != 0) return;
    half a = half(gP.io[0]);
    half b = a + half(1);            // binary16: 2049 rounds to 2048 (ties to even); binary32 would keep 2049
    b = b + half(1);                 // binary16: 2048 (0x6800); computed in binary32: 2050 (0x6801)
    float16_t k = float16_t(gP.io[1]);
    half4 v = half4(1.0h, 2.0h, 3.0h, 4.0h) * k;
    half d = dot(v, v);              // 270 (0x5c38)
    half o = half(asfloat(gP.io[2]));   // +inf (0x7c00)
    half3 n = normalize(half3(k, half(4), half(0)));   // (0.6, 0.8, 0)
    gP.out[0] = uint(bit_cast<uint16_t>(b));
    gP.out[1] = uint(bit_cast<uint16_t>(d));
    gP.out[2] = uint(bit_cast<uint16_t>(o));
    gP.out[3] = f32tof16(float(d)) | (f32tof16(0.5) << 16);   // 0x38005c38
    gP.out[4] = uint(bit_cast<uint16_t>(n.x)) | (uint(bit_cast<uint16_t>(n.y)) << 16);
    // The same chain with the intermediate stored, and with the addend read from memory (not a literal a compiler
    // can fold into a + 2): tells reassociation of constants apart from evaluation in binary32.
    half b1 = a + half(1);
    gP.out[5] = uint(bit_cast<uint16_t>(b1));
    gP.out[6] = uint(bit_cast<uint16_t>(b1 + half(1)));
    half one = half(gP.io[3]);
    half c = a + one;
    c = c + one;
    gP.out[7] = uint(bit_cast<uint16_t>(c));
    // binary32: 2^24 + 1 + 1 with literal addends; each add rounded gives 2^24 (0x4b800000), folded to + 2 gives 0x4b800001.
    float f = float(gP.io[4]);
    gP.out[8] = asuint(f + 1.0 + 1.0);
    // binary16 subnormals: 1e-5 converted (0x00a8 if kept, 0 if flushed), and the smallest normal halved by arithmetic
    // (0x0200 if kept).
    gP.out[9] = uint(bit_cast<uint16_t>(half(asfloat(gP.io[5]))));
    half mn = half(asfloat(gP.io[6]));
    gP.out[10] = uint(bit_cast<uint16_t>(mn * half(0.5)));
}
