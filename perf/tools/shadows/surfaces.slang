// The surfaces of a pixel from the triangles its four samples see: samples of one thing whose normals and planes agree are one surface, so a pixel holds up to four.
#pragma once
#include "common.slang"
Texture2DMS<uint> ids;
// Slang writes a signed place for Metal's read of a many-sampled picture, which Metal refuses.
uint idAt(Texture2DMS<uint> t, uint2 p, uint s) { __target_switch { case metal: __intrinsic_asm "$0.read($1, $2).x"; default: return t.Load(int2(p), s); } }
static const float2 kSample[4] = { float2(.375, .125), float2(.875, .375), float2(.125, .625), float2(.625, .875) };
void surfaces(uint2 i, out uint n, out float4 pos[4], out float3 geo[4], out float3 shn[4], out float cov[4], out uint tri[4], out uint mask[4]) {
    uint mat[4] = {}, ids_[4] = {}; float3 at[4] = {}, flat_[4] = {}; n = 0; for (uint k = 0; k < 4; ++k) { pos[k] = 0; geo[k] = shn[k] = 0; cov[k] = 0; tri[k] = mask[k] = 0; }
    for (uint s = 0; s < 4; ++s) {
        uint id = idAt(ids, i, s); if (id == 0) continue; id--;
        uint a = F[id * 3], b = F[id * 3 + 1], c = F[id * 3 + 2]; float3 A = place(a, P.moment), B = place(b, P.moment), C = place(c, P.moment);
        float3 g = cross(B - A, C - A); if (dot(g, g) < 1e-20) continue; g = normalize(g); float3 d = viewRay(float2(i) + kSample[s]); float back = dot(g, d) > 0 ? -1 : 1;
        float3 p = P.eye.xyz + d * (dot(A - P.eye.xyz, g) / dot(d, g));
        float3 e = cross(B - A, C - A); float q = dot(e, e); float u = saturate(dot(cross(C - B, p - B), e) / q), v = saturate(dot(cross(A - C, p - C), e) / q);
        float3 m = normalize(placeN(a, P.moment) * u + placeN(b, P.moment) * v + placeN(c, P.moment) * max(1 - u - v, 0) + g * 1e-4); if (dot(m, g) < 0) m = -m;
        g *= back; m *= back; uint k = 0; float px = 2 * P.ry.w / P.size.y * length(p - P.eye.xyz);
        for (; k < n; ++k) if (mat[k] == M[id] && dot(shn[k], m) > .9 && abs(dot(p - pos[k].xyz / cov[k], geo[k] / cov[k])) < px * 1.5) break;  // one surface: same thing, normals and places agree
        if (k == n) { n++; pos[k] = 0; geo[k] = 0; shn[k] = m; mat[k] = M[id]; tri[k] = id; cov[k] = 0; mask[k] = 0; }
        pos[k] += float4(p, 0); geo[k] += g; shn[k] = normalize(shn[k] * cov[k] + m); cov[k] += 1; mask[k] |= 1u << s; at[s] = p; flat_[s] = g; ids_[s] = id;
    }
    // Rays leave from the middle of what the samples see. Where they see parts that pass through one another the middle may lie inside: there, from the seen place nearest the middle, on its own triangle.
    for (uint k = 0; k < n; ++k) {
        if (cov[k] < 1.5) continue; float3 mid = pos[k].xyz / cov[k], up = normalize(geo[k]); float apart = 0; float2 c = 0; for (uint s = 0; s < 4; ++s) if (mask[k] >> s & 1) { apart = max(apart, abs(dot(at[s] - mid, up))); c += kSample[s]; }
        if (apart < .1 * 2 * P.ry.w / P.size.y * length(mid - P.eye.xyz)) continue; c /= cov[k]; float best = 9; uint pick = 0; for (uint s = 0; s < 4; ++s) if ((mask[k] >> s & 1) && distance(kSample[s], c) < best - 1e-4) { best = distance(kSample[s], c); pick = s; }
        pos[k].xyz = at[pick] * cov[k]; geo[k] = flat_[pick]; tri[k] = ids_[pick]; mask[k] = 1u << pick;
    }
}
