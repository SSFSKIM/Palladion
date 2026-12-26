// What stands near each point of a strand, found once by rays in the body's own space, and kept with the strand: it moves with it.
#include "truth.slang"
#include "body.slang"
RWStructuredBuffer<float4> gNearOut;
// How much more or less of a point's ways end near by than the cells have it, and how far the mean of those ways is from the cells':
// strands at the outside of a coat, or beside a gap, see strands on one side alone, and the cells spread them over the gap.
RWStructuredBuffer<float4> gFitOut;
static const uint kRays = 48u;
[shader("compute")]
[numthreads(64, 1, 1)]
void csNear(uint3 t : SV_DispatchThreadID) {
    const uint i = t.x + g.row;
    if (i >= g.strands * g.points) return;
    const uint s = i / g.points, k = i % g.points, piece = s * (g.points - 1u) + min(k, g.points - 2u);
    const float3 p = lerp(gP[i].xyz, gP[k + 1u < g.points ? i + 1u : i - 1u].xyz, .02);
    Random r = randomOf(i, 3u, 1u);
    const float turn = r.one(), lift = r.one();
    float3 ways[kRays];
    float lets[kRays];
    float4 here = 1e-3, held = 1e-3;
    [loop] for (uint j = 0; j < kRays; ++j) {
        const float z = 1.0 - 2.0 * (float(j) + lift) / float(kRays), a = 2.0 * PI * frac(turn + .61803399 * float(j)), c = sqrt(max(1.0 - z * z, 0.0));
        ways[j] = float3(c * cos(a), c * sin(a), z);
        lets[j] = reaches(p, ways[j], 0.0, g.spare0, int(piece)) ? 1.0 : 0.0;
        const float cells = open(p, ways[j], g.spare0) ? through(p, ways[j], 0.0, g.spare0) : 0.0;
        here += (1.0 - lets[j]) * float4(ways[j], 1.0), held += (1.0 - cells) * float4(ways[j], 1.0);
    }
    gFitOut[i] = float4(here.xyz / here.w - held.xyz / held.w, clamp(here.w / held.w, 0.0, 2.0));
    // The likeliest (x, way) for these answers, held near an open place by a little: Newton's steps on a sum that bends one way.
    float4 b = float4(0, 0, 0, -.5);
    [loop] for (uint n = 0; n < 8u; ++n) {
        float4 up = -.35 * (b - float4(0, 0, 0, -.5));
        float4x4 h = float4x4(.35, 0, 0, 0, 0, .35, 0, 0, 0, 0, .35, 0, 0, 0, 0, .35);
        [loop] for (uint j = 0; j < kRays; ++j) {
            const float4 x = float4(-ways[j], 1.0);
            const float m = exp(clamp(dot(b, x), -8.0, 5.0)), q = 1.0 - exp(-m);  // q: how likely something is in the way
            // open: log likelihood -m; shut: log(1 - e^-m)
            const float first = lets[j] > .5 ? -m : m * exp(-m) / max(q, 1e-6);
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
    gNearOut[i] = clamp(b, -8.0, 8.0);
}
