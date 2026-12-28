// The rounding of what an author's shader gives to the numbers its texture holds: forms.slang's roundHalf, of four at once.
// A module by itself, and of plain operators but for min and select, because each of the language's own functions here is
// time that every compile of an author's shader takes: roundHalf4 with its clamps was 10 ms of 26 (C12 N6, M6).
module rounding;

public float4 roundHalves(float4 x) {
    const uint4 bits = asuint(x);
    const uint4 b = min(bits & 0x7FFFFFFFu, uint4(0x477FE000u));  // at most 65504
    const uint4 e = b >> 23;
    const uint4 s = select(e >= 113u, uint4(13u), min(126u - e, uint4(25u)));
    const uint4 m = (b & 0x7FFFFFu) | 0x800000u;
    const uint4 q = m >> s;
    const uint4 r = m & ((1u << s) - 1u);
    const uint4 h = 1u << (s - 1u);
    const uint4 mag = (q + uint4(r > h || (r == h && (q & 1u) != 0u))) << s;
    return asfloat((bits & 0x80000000u) | select(mag == 0u, uint4(0u), (e << 23) + (mag - 0x800000u)));
}
// And three numbers that a shader gives which are kept as they are: here, since what is no number is found where it is rounded.
public uint3 givenWords(float3 x) { return asuint(x); }
