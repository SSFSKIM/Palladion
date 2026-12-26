// Runs strand.slang on cases a test states (cpp/render/light/tests/strand_gpu_test.cpp).
#include "strand.slang"

struct Case {
    float sine, h, to, turned;  // the eye's along the strand, the place across it, the light's sine and its turn from the eye
    float3 colour;
    float roughness;
    float tilt, specular;
    uint part, seed;            // of the ways taken
};
struct Push {
    Case* cases;
    float4* results;
    uint count, each;  // threads that share a case
};
[[vk::push_constant]] ConstantBuffer<Push> gCases;

// At one place across the strand: what its outside throws back, and what went into it.
[shader("compute")]
[numthreads(64, 1, 1)]
void csSends(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCases.count) return;
    const Case c = gCases.cases[t.x];
    const Strand s = strandOf(c.roughness, c.tilt, c.specular);
    const StrandSeen e = strandSeen(s, c.sine);
    const StrandAcross a = strandAcross(s, e.cosine, c.h);
    const StrandSends o = strandSends(s, e, a, strandParts(a, strandLoss(s, c.colour)), c.to, c.turned);
    gCases.results[2u * t.x] = float4(o.outside, 0.0), gCases.results[2u * t.x + 1u] = float4(o.inside, 0.0);
}

// The mean over its width, by parts, without what each has along the strand.
[shader("compute")]
[numthreads(64, 1, 1)]
void csCell(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCases.count) return;
    const Case c = gCases.cases[t.x];
    const Strand s = strandOf(c.roughness, c.tilt, c.specular);
    const StrandParts parts = strandCellParts(strandCell(s, strandSeen(s, c.sine).cosine, c.turned), strandLoss(s, c.colour));
    [ForceUnroll] for (uint p = 0; p < 4; ++p) gCases.results[4u * t.x + p] = float4(parts.of[p], 0.0);
}

uint3 mixed(uint3 v) {  // pcg3d (Jarzynski and Olano, 2020)
    v = v * 1664525u + 1013904223u;
    v.x += v.y * v.z, v.y += v.z * v.x, v.z += v.x * v.y;
    v ^= v >> 16u;
    v.x += v.y * v.z, v.y += v.z * v.x, v.z += v.x * v.y;
    return v;
}
// The means of four smooth functions of a way over ways taken: of 1024 whose numbers fill the cube evenly, moved by chance
// for each thread, so that the threads of a case are independent.
static const uint kTaken = 1024u;
[shader("compute")]
[numthreads(64, 1, 1)]
void csTaken(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCases.count * gCases.each) return;
    const Case c = gCases.cases[t.x / gCases.each];
    const Strand s = strandOf(c.roughness, c.tilt, c.specular);
    const StrandSeen e = strandSeen(s, c.sine);
    const StrandAcross a = strandAcross(s, e.cosine, c.h);
    const uint3 by = mixed(uint3(t.x, c.seed, 1u));
    float4 sum = 0.0;
    [loop] for (uint i = 0; i < kTaken; ++i) {
        const uint3 n = by + i * uint3(3518319155u, 2882110345u, 2360945575u);  // the cubic's root, its square and cube, times 2^32
        float to, turned;
        strandTaken(s, e, a, c.part, (float3(n >> 8u) + 0.5) * exp2(-24.0), to, turned);
        const float cosine = sqrt(max(1.0 - to * to, 0.0)), y = cosine * cos(turned), z = cosine * sin(turned);
        sum += float4(to, exp(0.7 * to + 1.1 * y - 0.6 * z), y * y, cos(3.0 * turned + 1.0));
    }
    gCases.results[t.x] = sum / float(kTaken);
}

// The angle along the strand at `x` of 0 to 1, and what of the sine lies between it and the next of `n`: closer towards the
// strand's ends, about which a lobe seen from there is round.
float2 angled(float x, float n) {
    const float angle = kStrandPi * (x * x * (3.0 - 2.0 * x) - 0.5);
    return float2(angle, cos(angle) * 6.0 * kStrandPi * x * (1.0 - x) / n);
}
// Of an even light of 1, what is sent back at one place: a thread sums the turns at one of `each` angles along the strand.
static const uint kTurns = 512u, kAngles = 512u;
[shader("compute")]
[numthreads(64, 1, 1)]
void csWhole(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCases.count * gCases.each) return;
    const Case c = gCases.cases[t.x / gCases.each];
    const Strand s = strandOf(c.roughness, c.tilt, c.specular);
    const StrandSeen e = strandSeen(s, c.sine);
    const StrandAcross a = strandAcross(s, e.cosine, c.h);
    const StrandParts parts = strandParts(a, strandLoss(s, c.colour));
    const float2 angle = angled((float(t.x % gCases.each) + 0.5) / float(gCases.each), float(gCases.each));
    float3 outside = 0.0, inside = 0.0;
    [loop] for (uint i = 0; i < kTurns; ++i) {
        const StrandSends o = strandSends(s, e, a, parts, sin(angle.x), 2.0 * kStrandPi * (float(i) + 0.5) / float(kTurns));
        outside += o.outside, inside += o.inside;
    }
    gCases.results[t.x] = float4(outside + inside, 0.0) * (angle.y * 2.0 * kStrandPi / float(kTurns));
}
// And by the mean over the width: a thread sums the angles along the strand at one of `each` turns.
[shader("compute")]
[numthreads(64, 1, 1)]
void csWholeCell(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gCases.count * gCases.each) return;
    const Case c = gCases.cases[t.x / gCases.each];
    const Strand s = strandOf(c.roughness, c.tilt, c.specular);
    const StrandSeen e = strandSeen(s, c.sine);
    const StrandParts parts = strandCellParts(strandCell(s, e.cosine, 2.0 * kStrandPi * (float(t.x % gCases.each) + 0.5) / float(gCases.each)), strandLoss(s, c.colour));
    float4 m = 0.0;
    [loop] for (uint i = 0; i < kAngles; ++i) {
        const float2 angle = angled((float(i) + 0.5) / float(kAngles), float(kAngles));
        m += strandAlong(e, sin(angle.x)) * angle.y;
    }
    gCases.results[t.x] = float4(parts.of[0] * m[0] + parts.of[1] * m[1] + parts.of[2] * m[2] + parts.of[3] * m[3], 0.0) * (2.0 * kStrandPi / float(gCases.each));
}
