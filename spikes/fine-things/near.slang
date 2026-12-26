// What stands near each point of a strand, found once by rays in the body's own space, and kept with the strand: it moves with it.
// Two fits of the same form: what lets light through of the strands themselves, and of the cells' picture of them. Where they
// differ (a strand at the outside of a coat or beside a gap; the cells spread the coat over it), the cells' light is put right by it.
#include "truth.slang"
#include "body.slang"
RWStructuredBuffer<float4> gNearOut, gFitOut;
RWStructuredBuffer<uint4> gMaskOut;
static const uint kRays = 64u;
// The likeliest (way, x) of exp(-exp(x - way . d)) for these answers from 0 to 1, held near an open place by a little: Newton's
// steps on a sum that bends one way.
float4 fitted(float3 ways[kRays], float lets[kRays]) {
    float4 b = float4(0, 0, 0, -.5);
    [loop] for (uint n = 0; n < 8u; ++n) {
        float4 up = -.35 * (b - float4(0, 0, 0, -.5));
        float4x4 h = float4x4(.35, 0, 0, 0, 0, .35, 0, 0, 0, 0, .35, 0, 0, 0, 0, .35);
        [loop] for (uint j = 0; j < kRays; ++j) {
            const float4 x = float4(-ways[j], 1.0);
            const float m = exp(clamp(dot(b, x), -8.0, 5.0)), q = 1.0 - exp(-m);  // q: how likely something is in the way
            const float first = lets[j] * -m + (1.0 - lets[j]) * m * exp(-m) / max(q, 1e-6);
            const float w = m * m * exp(-m) / max(q, 1e-6);  // Fisher's
            up += x * first;
            h[0] += x * (x.x * w), h[1] += x * (x.y * w), h[2] += x * (x.z * w), h[3] += x * (x.w * w);
        }
        // Gauss, four by four
        float4 y = up;
        [unroll] for (uint c = 0; c < 4u; ++c)
            [unroll] for (uint d = c + 1u; d < 4u; ++d) {
                const float f = h[d][c] / h[c][c];
                h[d] -= h[c] * f, y[d] -= y[c] * f;
            }
        float4 step;
        step.w = y.w / h[3][3];
        step.z = (y.z - h[2][3] * step.w) / h[2][2];
        step.y = (y.y - h[1][2] * step.z - h[1][3] * step.w) / h[1][1];
        step.x = (y.x - h[0][1] * step.y - h[0][2] * step.z - h[0][3] * step.w) / h[0][0];
        const float big = length(step);
        b += step * min(1.0, 2.0 / max(big, 1e-6));
        if (big < .01) break;
    }
    return clamp(b, -8.0, 8.0);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csNear(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + g.row;
    if (i >= g.strands * g.points) return;
    const uint s = i / g.points, k = i % g.points, piece = s * (g.points - 1u) + min(k, g.points - 2u);
    const float3 p = lerp(gP[i].xyz, gP[k + 1u < g.points ? i + 1u : i - 1u].xyz, .02);
    float3 ways[kRays];
    float lets[kRays], cells[kRays];
    uint2 mask = 0u;
    float nearest = 0.0, hits = 0.0;
    [loop] for (uint j = 0; j < kRays; ++j) {
        ways[j] = gWays[j].xyz;
        const Met m = follow(p, ways[j], 0.0, g.spare0, int(piece));
        lets[j] = m.strand == -2 ? 1.0 : 0.0;
        if (m.strand == -2) mask[j >> 5] |= 1u << (j & 31u);
        else if (m.strand >= 0) nearest += 2.0 * gP[uint(m.strand) * g.points].w / max(m.t, 1e-9), hits += 1.0;
        cells[j] = open(p, ways[j], g.spare0) ? through(p, ways[j], 0.0, g.spare0) : 0.0;
    }
    // How wide a strand near by is, as seen from here, against what one of these ways stands for: a shadow narrower than that is no shadow
    // here but a shade.
    gMaskOut[i] = uint4(mask, asuint(saturate(nearest / max(hits, 1.0) / kApart)), 0u);
    gNearOut[i] = fitted(ways, lets);
    gFitOut[i] = fitted(ways, cells);
}
