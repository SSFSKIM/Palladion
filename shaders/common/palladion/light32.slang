// A pixel's radiance and how much of it a surface covers, in 32 bits: eight of mantissa a channel over one exponent (at
// most 0.2% of the largest channel away) and the coverage in eighths. For what is read many times and added up.
#pragma once
uint packLight(float3 light, float coverage) {
    const float3 c = clamp(light, 0.0, 65504.0);
    const float most = max(max(c.x, c.y), max(c.z, 3.0517578125e-5));
    int e = int((asuint(most) >> 23u) & 0xffu) - 126;  // most < 2^e
    if (most * exp2(float(8 - e)) >= 255.5) ++e;
    const uint3 q = uint3(c * exp2(float(8 - e)) + 0.5);
    return q.x | q.y << 8u | q.z << 16u | uint(e + 14) << 24u | uint(coverage * 4.0 + 0.5) << 29u;
}
float4 unpackLight(uint v) {
    const float scale = asfloat(((v >> 24u & 31u) + 105u) << 23u);  // 2^(e - 8)
    return float4(float3(uint3(v, v >> 8u, v >> 16u) & 0xffu) * scale, float(v >> 29u) * 0.25);
}
