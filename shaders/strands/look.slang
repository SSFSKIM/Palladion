// What a look makes of light at every angle about a strand and along it, over a strand's width (body.slang's lookAt and rowAt).
import palladion.gpu.push;
#include "make.h.slang"
struct Push { Ask* ask; uint* look; };
[[vk::push_constant]] ConstantBuffer<Push> g;
LookCell* cellsOf() { return (LookCell*)g.look; }
Strand strandAsked() { return strandOf(g.ask->roughness, g.ask->tilt, g.ask->specular); }

[shader("compute")]
[numthreads(8, 1, 1)]
void csLook(uint3 t : SV_DispatchThreadID) {
    if (t.x >= kTurns || t.y >= kCos) return;
    const StrandCell c = strandCell(strandAsked(), max(float(t.y) / float(kCos - 1u), 1e-3), kStrandPi * float(t.x) / float(kTurns - 1u));
    const LookCell o = { c.about.x, c.about.y, c.about.z, c.inside.x, c.inside.y };
    cellsOf()[t.y * kTurns + t.x] = o;
}
// The same for light that is spread about a turn, by a normal; t.z: how wide, from 1 on.
[shader("compute")]
[numthreads(8, 1, 1)]
void csSmooth(uint3 t : SV_DispatchThreadID) {
    if (t.x >= kTurns || t.y >= kCos) return;
    float sum[5] = { 0, 0, 0, 0, 0 }, all = 0.0;
    const float s = kSpread * float(t.z + 1u) * float(kTurns - 1u) / kStrandPi;
    const int reach = min(int(ceil(3.5 * s)), 2 * int(kTurns));
    [loop] for (int k = -reach; k <= reach; ++k) {
        int x = abs(int(t.x) + k) % int(2u * (kTurns - 1u));
        if (x >= int(kTurns)) x = int(2u * (kTurns - 1u)) - x;
        const LookCell c = cellsOf()[t.y * kTurns + uint(x)];
        const float y = exp(-0.5 * float(k * k) / (s * s));
        sum[0] += y * c.w0, sum[1] += y * c.w1, sum[2] += y * c.w2, sum[3] += y * c.w1 * c.m1, sum[4] += y * c.w2 * c.m2, all += y;
    }
    const LookCell o = { sum[0] / all, sum[1] / all, sum[2] / all, sum[3] / max(sum[1], 1e-20), sum[4] / max(sum[2], 1e-20) };
    cellsOf()[((t.z + 1u) * kCos + t.y) * kTurns + t.x] = o;
}
// Over all turns.
[shader("compute")]
[numthreads(1, 1, 1)]
void csRows(uint3 t : SV_DispatchThreadID) {
    if (t.x >= kCos) return;
    float3 all = 0.0, once = 0.0, twice = 0.0, thrice = 0.0;
    float2 inside = 0.0;
    [loop] for (uint k = 0; k < kTurns; ++k) {
        const LookCell x = cellsOf()[t.x * kTurns + k];
        const float3 w = float3(x.w0, x.w1, x.w2) * ((k == 0u || k + 1u == kTurns ? 1.0 : 2.0) * kStrandPi / float(kTurns - 1u));
        const float a = kStrandPi * float(k) / float(kTurns - 1u);
        all += w, once += w * cos(a), twice += w * cos(2.0 * a), thrice += w * cos(3.0 * a), inside += w.yz * float2(x.m1, x.m2);
    }
    inside /= max(all.yz, 1e-20);
    const float3 rest = strandCell(strandAsked(), max(float(t.x) / float(kCos - 1u), 1e-3), 0.0).rest;
    const LookRow o = { { all.x, all.y, all.z, once.x, once.y, once.z, twice.x, twice.y, twice.z, thrice.x, thrice.y, thrice.z, inside.x, inside.y, rest.x, rest.y, rest.z } };
    LookRow* rows = (LookRow*)(g.look + kLookCells * 5u);
    rows[t.x] = o;
}
// Whereabouts over its width each of parts 0 to 2 comes from: strandCell's sum, by h.
[shader("compute")]
[numthreads(8, 1, 1)]
void csSides(uint3 t : SV_DispatchThreadID) {
    if (t.x >= kTurns || t.y >= kCos) return;
    const Strand s = strandAsked();
    const float cosine = max(float(t.y) / float(kCos - 1u), 1e-3), turned = kStrandPi * float(t.x) / float(kTurns - 1u);
    const uint n = min(uint(4.0 / s.about) + 48u, kStrandSteps);
    float3 all = 0.0, side = 0.0, rim = 0.0;
    [loop] for (uint k = 0; k < n; ++k) {
        const float x = (float(k) + 0.5) / float(n), angle = 0.5 * kStrandPi * x * (1.5 - 0.5 * x * x), h = sin(angle), w = (1.0 - x * x) * cos(angle);
        const StrandAcross a = strandAcross(s, cosine, h, cos(angle), angle);
        const float in = a.on * a.on;
        const float3 of = w * float3(a.back, in, in * a.back);
        float3 here, there;
        [ForceUnroll] for (uint p = 0; p < 3u; ++p) here[p] = strandAbout(s, turned - a.brightest[p]), there[p] = strandAbout(s, turned + a.brightest[p]);
        all += of * (here + there), side += of * (here - there) * h, rim += of * (here + there) * (1.5 * h * h - 0.5);
    }
    side /= max(all, 1e-30), rim /= max(all, 1e-30);
    LookSides* sides = (LookSides*)(g.look + kLookCells * 5u + kCos * 17u);
    const LookSides o = { packHalf2x16(side.xy), packHalf2x16(float2(side.z, rim.x)), packHalf2x16(rim.yz) };
    sides[t.y * kTurns + t.x] = o;
}
