// A look at the stuff: light of a sun and a sky through the grid, marched. For the study alone; the film's is the engine's.
struct View {
    float* s; float* sun; float* sky; uint* rgb; uint nx, ny, nz, stride;
    float3 eye; float cell; float3 X; float w; float3 Y; float h; float3 Z; float dense;  // metres; the density's factor a metre
    float3 S; float albedo; float3 low; float glow; float3 body; float bodyR; float ground, gain, none0, none1;
};
struct Push { View* g; uint what, a, b, c; };
[[vk::push_constant]] ConstantBuffer<Push> P;
#define V (*P.g)
float one(int3 c, uint k) { if (any(c < 0) || c.x >= V.nx || c.y >= V.ny || c.z >= V.nz) return 0; return V.s[2 * (c.x + V.nx * (c.y + V.ny * c.z)) + k]; }
float mixed(float3 x, uint k) {
    const int3 c = int3(floor(x)); const float3 f = x - floor(x);
    return lerp(lerp(lerp(one(c, k), one(c + int3(1, 0, 0), k), f.x), lerp(one(c + int3(0, 1, 0), k), one(c + int3(1, 1, 0), k), f.x), f.y),
                lerp(lerp(one(c + int3(0, 0, 1), k), one(c + int3(1, 0, 1), k), f.x), lerp(one(c + int3(0, 1, 1), k), one(c + int3(1, 1, 1), k), f.x), f.y), f.z);
}
uint3 half() { return (uint3(V.nx, V.ny, V.nz) + 1) / 2; }
float lit(float* L, float3 x) {
    const uint3 n = half(); const float3 p = clamp((x - .5) / 2, 0, float3(n) - 1.001); const int3 c = int3(p); const float3 f = p - c; float s = 0;
    for (int i = 0; i < 8; i++) { const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1); const int3 q = min(c + o, int3(n) - 1); s += L[q.x + n.x * (q.y + n.y * q.z)] * (o.x ? f.x : 1 - f.x) * (o.y ? f.y : 1 - f.y) * (o.z ? f.z : 1 - f.z); }
    return s;
}
[shader("compute")] [numthreads(4, 4, 4)]
void light(uint3 id : SV_DispatchThreadID) {  // how thick the stuff lies toward the sun, and upward, from every second cell
    const uint3 n = half(); if (any(id >= n)) return; const float3 x = float3(id) * 2 + .5; float a = 0, b = 0;
    for (int i = 1; i < 160; i++) { const float t = 2. * i * (1 + i / 80.), dt = 2 * (1 + i / 40.); const float3 p = x + V.S * t; if (any(p < 0) || p.x > V.nx || p.y > V.ny || p.z > V.nz) break; a += one(int3(p), 0) * dt; }
    for (int i = 1; i < 40; i++) { const float t = 3. * i * (1 + i / 20.), dt = 3 * (1 + i / 10.); b += (one(int3(x + float3(0, 0, t)), 0) + one(int3(x + normalize(float3(.8, .3, .5)) * t), 0) + one(int3(x + normalize(float3(-.6, .6, .5)) * t), 0) + one(int3(x + normalize(float3(-.2, -.9, .5)) * t), 0)) * .25 * dt; }
    const uint k = id.x + n.x * (id.y + n.y * id.z); V.sun[k] = a * V.cell * V.dense, V.sky[k] = b * V.cell * V.dense;
}
float hg(float c, float g) { return (1 - g * g) / pow(1 + g * g - 2 * g * c, 1.5) / 12.566; }
float3 sky(float3 d) { const float t = saturate(d.z * 1.6 + .1); return lerp(float3(.62, .72, .84), float3(.16, .30, .60), sqrt(t)); }
float3 ember(float k) { const float t = saturate((k - 500) / 1300); return t * t * float3(9, 9 * t * .5, 9 * t * t * .16); }
[shader("compute")] [numthreads(8, 8, 1)]
void draw(uint3 id : SV_DispatchThreadID) {
    if (id.x >= uint(V.w) || id.y >= uint(V.h)) return;
    const float2 q = (float2(id.xy) + .5) / float2(V.w, V.h) * 2 - 1; const float3 d = normalize(V.Z + q.x * V.X - q.y * V.Y), e = (V.eye - V.low) / V.cell;
    float3 back = sky(d); float end = 1e9;
    if (V.ground > 0 && d.z < 0) { const float t = -V.eye.z / d.z; if (t < end) { end = t; const float3 x = e + d * t / V.cell; const bool on = all(x.xy > 0) && x.x < V.nx && x.y < V.ny; const float g = on ? exp(-lit(V.sun, float3(x.xy, 1))) : 1, o = on ? exp(-.5 * lit(V.sky, float3(x.xy, 1))) : 1; back = float3(.34, .32, .28) * (g * V.S.z * float3(2.6, 2.4, 2.1) + o * float3(.5, .6, .8)); back = lerp(back, sky(float3(d.xy, 0)), saturate(t / 220)); } }
    if (V.bodyR > 0) { const float3 b = V.eye - V.body; const float B = dot(b, d), C = dot(b, b) - V.bodyR * V.bodyR, D = B * B - C; if (D > 0 && -B - sqrt(D) > 0 && -B - sqrt(D) < end) { end = -B - sqrt(D); const float3 p = V.eye + d * end, n = (p - V.body) / V.bodyR; back = float3(.55, .5, .45) * (max(dot(n, V.S), 0) * exp(-lit(V.sun, (p - V.low) / V.cell)) * 2.4 + (.6 + .4 * n.z) * float3(.5, .6, .8)); } }
    const float3 i = 1 / d, a = (0 - e) * i, b = (float3(V.nx, V.ny, V.nz) - e) * i, lo = min(a, b), hi = max(a, b); float t = max(max(lo.x, lo.y), max(lo.z, 0)); const float last = min(min(hi.x, min(hi.y, hi.z)), end / V.cell);
    float3 c = 0; float T = 1; const float cs = dot(d, V.S); const float jitter = frac(52.9829189 * frac(.06711056 * id.x + .00583715 * id.y)); t += jitter;
    for (int k = 0; k < 1600 && t < last && T > .004; k++) {
        const float3 x = e + d * t; const float r = mixed(x, 0); if (r < 1e-4) { t += 1; continue; }
        const float ext = r * V.dense * V.cell * .75, own = 1 - exp(-ext), su = lit(V.sun, x), sk = lit(V.sky, x); float s = 0, A = 1, Bn = 1, Cn = 1;
        for (int n = 0; n < 5; n++) { s += A * exp(-Bn * su) * (.7 * hg(cs, .7 * Cn) + .3 * hg(cs, -.3 * Cn)); A *= .72 * V.albedo, Bn *= .42, Cn *= .55; }
        const float3 l = V.albedo * (s * float3(11, 10, 8.8) + (.2 + .8 * exp(-.45 * sk)) * float3(.34, .44, .62) + exp(-.3 * lit(V.sky, x)) * .12) + V.glow * ember(mixed(x, 1));
        c += T * own * l, T *= 1 - own; t += .75;
    }
    float3 o = (c + T * back) * V.gain; o = o * (2.51 * o + .03) / (o * (2.43 * o + .59) + .14); o = pow(saturate(o), 1 / 2.2); const uint3 u = uint3(o * 255 + .5); V.rgb[id.x + uint(V.w) * id.y] = u.x | u.y << 8 | u.z << 16;
}
