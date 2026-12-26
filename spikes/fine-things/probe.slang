// What arrives at places on strands that the camera sees, exactly: to know what a short form of the light in a body has to hold.
#include "truth.slang"
struct Place { float3 at; uint piece; float3 way; float along; float3 v; uint strand; };
RWStructuredBuffer<Place> gPlaces;
StructuredBuffer<Place> gAt;
static const uint kSums = 40u;
RWStructuredBuffer<float4> gOut;  // of each place: 0..15 the light's harmonics, 16 what the strand makes of it, 17 of the lamps; then by lamp: unshadowed, and the share that arrives

[shader("compute")]
[numthreads(64, 1, 1)]
void csPlaces(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.rows) return;
    Random r = randomOf(t.x, 77u, g.seed);
    for (uint tries = 0; tries < 200u; ++tries) {
        const float2 at = r.two() * 2.0 - 1.0;
        const float3 d = normalize(g.ahead + g.right * (at.x * g.tan_ * float(g.width) / float(g.height)) - g.up * (at.y * g.tan_));
        const Met m = follow(g.eye, d, 0.0, 1e6, -1);
        if (m.strand >= 0) {
            Place p = { m.place, m.piece, m.way, m.along, -d, uint(m.strand) };
            gPlaces[t.x] = p;
            return;
        }
    }
    Place none = (Place)0;
    none.piece = ~0u;
    gPlaces[t.x] = none;
}
void harmonics(float3 d, out float y[16]) {
    const float x = d.x, yy = d.y, z = d.z;
    y[0] = .28209479;
    y[1] = .48860251 * yy, y[2] = .48860251 * z, y[3] = .48860251 * x;
    y[4] = 1.0925484 * x * yy, y[5] = 1.0925484 * yy * z, y[6] = .31539157 * (3.0 * z * z - 1.0), y[7] = 1.0925484 * x * z, y[8] = .54627422 * (x * x - yy * yy);
    y[9] = .59004359 * yy * (3.0 * x * x - yy * yy), y[10] = 2.8906114 * x * yy * z, y[11] = .45702205 * yy * (5.0 * z * z - 1.0), y[12] = .37317633 * z * (5.0 * z * z - 3.0);
    y[13] = .45702205 * x * (5.0 * z * z - 1.0), y[14] = 1.4453057 * z * (x * x - yy * yy), y[15] = .59004359 * x * (x * x - 3.0 * yy * yy);
}
// What a strand sends towards v of a light of 1 from `to`, at a random place across it.
float3 sendsOf(Strand look, Place p, float3 to, float h) {
    float3 e, b;
    across(p.way, p.v, e, b);
    const StrandSeen seen = strandSeen(look, dot(p.v, p.way));
    const StrandAcross a = strandAcross(look, seen.cosine, h);
    const StrandSends s = strandSends(look, seen, a, strandParts(a, strandLoss(look, colourAt(p.strand, p.along))), dot(to, p.way), atan2(dot(to, b), dot(to, e)));
    return s.outside + s.inside;
}
float3 everyWay(float2 of) { const float z = 1.0 - 2.0 * of.x, s = sqrt(max(1.0 - z * z, 0.0)), a = 2.0 * PI * of.y; return float3(s * cos(a), s * sin(a), z); }

[shader("compute")]
[numthreads(64, 1, 1)]
void csProbe(uint3 t : SV_DispatchThreadID) {
    if (t.x >= g.rows) return;
    const Place p = gAt[t.x];
    if (p.piece == ~0u) return;
    const Strand look = strandOf(g.roughness, g.tilt, g.specular);
    Random r = randomOf(t.x, 991u, g.seed);
    float4 sums[kSums];
    [ForceUnroll] for (uint k = 0; k < kSums; ++k) sums[k] = 0.0;
    for (uint n = 0; n < g.samples; ++n) {
        const float3 d = everyWay(r.two());
        // Out of the thread: what stands within its own width is itself.
        bool met;
        const float3 c = light1(p.at, d, r, 0.0, int(p.piece), met) * 4.0 * PI;
        float y[16];
        harmonics(d, y);
        [ForceUnroll] for (uint k = 0; k < 16; ++k) sums[k].rgb += c * y[k];
        sums[0].w += met ? 0.0 : 1.0;
        sums[16].rgb += c * sendsOf(look, p, d, 2.0 * r.one() - 1.0);
        for (uint k = 0; k < g.lamps; ++k) {
            const Lamp l = gLamps[k];
            const float2 of = r.two();
            float3 to, brought = 0.0;
            float far = 1e6;
            if (l.kind == 2u) {
                const float3 at = l.at + l.x * (2.0 * of.x - 1.0) + l.y * (2.0 * of.y - 1.0) - p.at, nn = cross(l.x, l.y);
                far = length(at), to = at / far;
                const float cc = -dot(to, nn);
                if (cc > 0.0) brought = l.light * (4.0 * cc / (far * far));
                far *= .9999;
            } else to = l.at, brought = l.light;
            const float3 s = sendsOf(look, p, to, 2.0 * r.one() - 1.0) * brought;
            const float arrives = l.casts == 0u || reaches(p.at, to, 0.0, far, int(p.piece)) ? 1.0 : 0.0;
            sums[17].rgb += s * arrives;
            sums[18 + 2 * k].rgb += s, sums[18 + 2 * k].w += arrives, sums[19 + 2 * k].rgb += s * arrives;
        }
    }
    [ForceUnroll] for (uint k = 0; k < kSums; ++k) gOut[t.x * kSums + k] += sums[k];
}
