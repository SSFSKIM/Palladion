// A plain picture for looking at motion while the study runs: nearest triangle by two passes, a sun with its shadow, sky, a weave's lines.
struct Vert { float3 x; float3 n; float2 uv; };
struct Look { float4 eye, rx, ry, rz, sun; float4 sx, sy, so; uint2 size; uint tris, cloth; float3 color; float line; float3 other; uint shadow; };
struct Push { Look* g; Vert* v; uint* f; uint* depth; uint* id; uint* sdepth; uint* rgb; uint pass; };
[[vk::push_constant]] ConstantBuffer<Push> P;
#define L (*P.g)
float3 seen(float3 x) { if (P.pass >= 2) { const float3 d = x - L.so.xyz; return float3((dot(d, L.sx.xyz) * .5 + .5) * L.shadow, (dot(d, L.sy.xyz) * .5 + .5) * L.shadow, .5 - dot(d, L.sun.xyz) * L.so.w); }
    const float3 d = x - L.eye.xyz; const float z = dot(d, L.rz.xyz); return float3((dot(d, L.rx.xyz) / (z * L.rx.w) * .5 + .5) * L.size.x, (.5 - dot(d, L.ry.xyz) / (z * L.ry.w) * .5) * L.size.y, z); }
[shader("compute")] [numthreads(64, 1, 1)]
void raster(uint t : SV_DispatchThreadID) {
    if (t >= L.tris) return;
    const float3 a = seen(P.v[P.f[3 * t]].x), b = seen(P.v[P.f[3 * t + 1]].x), c = seen(P.v[P.f[3 * t + 2]].x); const bool s = P.pass >= 2; const uint2 size = s ? uint2(L.shadow) : L.size; if (!s && min(a.z, min(b.z, c.z)) < .05) return;
    const float A = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); if (abs(A) < 1e-9) return;
    const int2 lo = max(int2(ceil(min(a.xy, min(b.xy, c.xy)) - .5)), 0), hi = min(int2(floor(max(a.xy, max(b.xy, c.xy)) - .5)), int2(size) - 1);
    if (float(hi.x - lo.x) * float(hi.y - lo.y) > 65536) { if (t < L.cloth) return; }      // no piece of cloth is that large: it has blown up, and thousands of such would hold the card for seconds
    for (int y = lo.y; y <= hi.y; y++) for (int x = lo.x; x <= hi.x; x++) {
        const float2 p = float2(x, y) + .5; const float u = ((b.x - p.x) * (c.y - p.y) - (b.y - p.y) * (c.x - p.x)) / A, v = ((c.x - p.x) * (a.y - p.y) - (c.y - p.y) * (a.x - p.x)) / A, w = 1 - u - v; if (u < 0 || v < 0 || w < 0) continue;
        const uint i = y * size.x + x; const float z = s ? u * a.z + v * b.z + w * c.z : 1 / (u / a.z + v / b.z + w / c.z); const uint d = s ? uint(saturate(z) * 4e9) : asuint(z);
        if (P.pass == 0) InterlockedMin(P.depth[i], d); else if (P.pass == 1) { if (P.depth[i] == d) InterlockedMin(P.id[i], t); } else InterlockedMin(P.sdepth[i], d);
    }
}
float lit(float3 x, float3 n) {
    const float3 p = seen2(x + n * .006); if (any(p.xy < 1) || any(p.xy > L.shadow - 2)) return 1;
    float s = 0; for (int j = -2; j <= 2; j++) for (int i = -2; i <= 2; i++) { const int2 q = clamp(int2(p.xy + float2(i, j) * 1.2), 0, int(L.shadow) - 1); s += P.sdepth[q.y * L.shadow + q.x] >= uint(saturate(p.z) * 4e9) ? 1 : 0; } return s / 25;
}
float3 seen2(float3 x) { const float3 d = x - L.so.xyz; return float3((dot(d, L.sx.xyz) * .5 + .5) * L.shadow, (dot(d, L.sy.xyz) * .5 + .5) * L.shadow, .5 - dot(d, L.sun.xyz) * L.so.w); }
[shader("compute")] [numthreads(8, 8, 1)]
void shade(uint3 q : SV_DispatchThreadID) {
    if (any(q.xy >= L.size)) return;
    const uint i = q.y * L.size.x + q.x, t = P.id[i]; const float2 p = (float2(q.xy) + .5) / L.size * 2 - 1; const float3 r = normalize(L.rz.xyz + L.rx.xyz * p.x * L.rx.w - L.ry.xyz * p.y * L.ry.w); float3 c = lerp(float3(.62, .70, .80), float3(.30, .42, .60), saturate(r.z * 1.5 + .2));
    if (t != ~0u) {
        const Vert a = P.v[P.f[3 * t]], b = P.v[P.f[3 * t + 1]], d = P.v[P.f[3 * t + 2]]; const float3 e1 = b.x - a.x, e2 = d.x - a.x, g = cross(e1, e2), s = L.eye.xyz - a.x; const float det = dot(-r, g); const float u = dot(cross(s, -r), e2) / -det * -1; const float3 h = cross(r, e2); const float D = dot(e1, h), U = dot(s, h) / D, V = dot(r, cross(s, e1)) / D;
        const float3 x = a.x * (1 - U - V) + b.x * U + d.x * V; float3 n = normalize(a.n * (1 - U - V) + b.n * U + d.n * V); const float2 uv = a.uv * (1 - U - V) + b.uv * U + d.uv * V; const bool back = dot(n, r) > 0; if (back) n = -n;
        const bool cloth = t < L.cloth; float3 k = cloth ? (back ? L.color * .82 : L.color) : L.other; if (cloth && L.line > 0) { const float2 w = abs(frac(uv / L.line + .5) - .5) * L.line; if (min(w.x, w.y) < .035 * L.line) k *= .72; }
        const float nl = dot(n, L.sun.xyz), S = nl > 0 ? lit(x, n) * nl : 0, through = cloth && nl < 0 ? -nl * .22 * lit(x, -n) : 0; const float3 hv = normalize(L.sun.xyz - r); const float gl = cloth ? .10 * pow(saturate(dot(n, hv)), 24) * S : 0;
        c = k * (S * 1.05 * float3(1, .96, .88) + through * float3(1, .9, .75) + lerp(float3(.20, .18, .17), float3(.34, .40, .50), n.z * .5 + .5)) + gl;
    }
    c = pow(saturate(c), 1 / 2.2); P.rgb[i] = uint(c.x * 255 + .5) | uint(c.y * 255 + .5) << 8 | uint(c.z * 255 + .5) << 16 | 0xff000000u;
}
