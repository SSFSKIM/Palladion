// Smoke by moments (HOME-LBM, Li et al. 2023): ten numbers a cell, density - 1, speed, second moments less the pressure; what flows
// between two cells is made anew from both sides' numbers to third order, so nothing else is stored. In the lattice's units.
struct Grid {
    float* m0; float* m1;       // ten a cell
    float* s0; float* s1;       // the stuff, two a cell: how much, how hot
    uint* solid;                // 0 air, 1 stands, 2 moves with `wall`
    float* flow;                // three a cell: the mean way in the steps since the stuff was last carried, cells a step
    uint* count;                // 0 fastest, millionths; 1, 2 how much there is, two halves; 3 numbers that are none
    uint nx, ny, nz, sponge;
    float omega, lift, weight, noise;  // relaxation; what a kelvin lifts and a unit of stuff weighs, cells a step a step
    float3 wind; float time;
    float4 src, sv;             // a source: middle and radius in cells; its speed and how much of it is held, 0..1
    float4 sw;                  // its stuff, its heat, whether a disc (1) or a ball (0), height of the disc
    float4 body; float4 wall;   // a ball in the way; its speed
    float cool, thin, les, ground;
};
struct Push { Grid* g; uint flip, a, b, c; float x, y; };
[[vk::push_constant]] ConstantBuffer<Push> P;
#define G (*P.g)
uint at(int3 c) { return c.x + G.nx * (c.y + G.ny * c.z); }
bool in(int3 c) { return all(c >= 0) && c.x < G.nx && c.y < G.ny && c.z < G.nz; }

static const uint3 T = uint3(10, 10, 6);
groupshared float M[10][600];
groupshared uint W[600];
struct Mom { float r; float3 u; float3 d, o; };  // density - 1; speed; xx yy zz; xy xz yz
Mom fromAll(uint i) { Mom m; m.r = M[0][i]; m.u = float3(M[1][i], M[2][i], M[3][i]); m.d = float3(M[4][i], M[5][i], M[6][i]); m.o = float3(M[7][i], M[8][i], M[9][i]); return m; }
float weight(int3 c) { const int n = abs(c.x) + abs(c.y) + abs(c.z); return n == 0 ? 8. / 27 : n == 1 ? 2. / 27 : n == 2 ? 1. / 54 : 1. / 216; }
float goes(Mom m, float3 c, float w) {
    const float cu = dot(c, m.u), tr = m.d.x + m.d.y + m.d.z;
    const float3 Su = float3(m.d.x * m.u.x + m.o.x * m.u.y + m.o.y * m.u.z, m.o.x * m.u.x + m.d.y * m.u.y + m.o.z * m.u.z, m.o.y * m.u.x + m.o.z * m.u.y + m.d.z * m.u.z);
    const float cSc = dot(m.d, c * c) + 2 * (m.o.x * c.x * c.y + m.o.y * c.x * c.z + m.o.z * c.y * c.z);
    return w * (m.r + (1 + m.r) * (3 * cu + 4.5 * (cSc - tr / 3) + 4.5 * (3 * cu * cSc - 2 * cu * cu * cu - 2 * dot(c, Su) - cu * (tr - 2 * dot(m.u, m.u)))));
}
uint hash(uint x) { x ^= x >> 16, x *= 0x7feb352du, x ^= x >> 15, x *= 0x846ca68bu; return x ^ x >> 16; }
float value(int3 c, uint k) { return hash(uint(c.x) * 73856093u ^ uint(c.y) * 19349663u ^ uint(c.z) * 83492791u ^ k * 2654435761u) / 2147483648. - 1; }
float smooth3(float3 x, uint k) {
    const int3 c = int3(floor(x)); float3 f = x - floor(x); f = f * f * (3 - 2 * f); float s = 0;
    for (int i = 0; i < 8; i++) { const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1); s += value(c + o, k) * (o.x ? f.x : 1 - f.x) * (o.y ? f.y : 1 - f.y) * (o.z ? f.z : 1 - f.z); }
    return s;
}
float inSource(float3 x) {
    const float3 d = x - G.src.xyz; const float R = G.src.w;
    if (G.sw.z > .5) return abs(d.z) <= G.sw.w ? saturate(R + .5 - length(d.xy)) : 0;
    return saturate(R + .5 - length(d));
}

[shader("compute")] [numthreads(8, 8, 4)]
void flow(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID, uint li : SV_GroupIndex) {
    const int3 o = int3(gid * uint3(8, 8, 4));
    float* A = P.flip ? G.m1 : G.m0; float* B = P.flip ? G.m0 : G.m1;
    for (uint i = li; i < 600; i += 256) {
        const int3 c = o - 1 + int3(i % 10, i / 10 % 10, i / 100);
        if (in(c)) {
            const uint k = 10 * at(c); W[i] = G.solid[at(c)];
            for (uint j = 0; j < 10; j++) M[j][i] = A[k + j];
        } else {  // the air outside goes with the wind; below, the ground
            W[i] = c.z < 0 && G.ground > 0 ? 1 : 0; const float3 w = G.wind;
            const float all[10] = { 0, w.x, w.y, w.z, w.x * w.x, w.y * w.y, w.z * w.z, w.x * w.y, w.x * w.z, w.y * w.z };
            for (uint j = 0; j < 10; j++) M[j][i] = all[j];
        }
    }
    GroupMemoryBarrierWithGroupSync();
    const int3 x = o + int3(l);
    if (!in(x)) return;
    const uint me = (l.x + 1) + 10 * (l.y + 1) + 100 * (l.z + 1), cell = at(x);
    if (W[me] != 0) { for (uint j = 0; j < 10; j++) B[10 * cell + j] = j >= 1 && j < 4 && W[me] == 2 ? G.wall[j - 1] : 0; return; }
    const Mom own = fromAll(me);
    float r = 0; float3 q = 0, d = 0, e = 0;
    for (int i = 0; i < 27; i++) {
        const int3 c = int3(i % 3, i / 3 % 3, i / 9) - 1; const uint n = uint(int(me) - c.x - 10 * c.y - 100 * c.z); const float3 cf = float3(c); const float w = weight(c); float f;
        if (W[n] != 0) f = goes(own, -cf, w) + (W[n] == 2 ? 6 * w * dot(cf, G.wall.xyz) : 0);
        else f = goes(fromAll(n), cf, w);
        r += f, q += f * cf, d += f * cf * cf, e += f * float3(cf.x * cf.y, cf.x * cf.z, cf.y * cf.z);
    }
    const float rho = 1 + r;
    float3 u = q / rho, S = (d - r / 3) / rho, O = e / rho;
    float* D = P.b ? G.s1 : G.s0;
    const float3 a = float3(0, 0, G.lift * D[2 * cell + 1] - G.weight * D[2 * cell]);
    float3 mid = u + .5 * a, post = u + a;
    float om = G.omega;
    if (G.les > 0) {  // what is too fine for the cells rubs as an eddy does
        const float3 nd = S - mid * mid, no = O - float3(mid.x * mid.y, mid.x * mid.z, mid.y * mid.z);
        const float Q = sqrt(dot(nd, nd) + 2 * dot(no, no)), tau = 1 / om; om = 1 / (.5 * (tau + sqrt(tau * tau + 18 * 1.41421356 * G.les * G.les * Q)));
    }
    S = lerp(S, mid * mid, om) + (1 - .5 * om) * 2 * a * mid;
    O = lerp(O, float3(mid.x * mid.y, mid.x * mid.z, mid.y * mid.z), om) + (1 - .5 * om) * float3(a.x * mid.y + a.y * mid.x, a.x * mid.z + a.z * mid.x, a.y * mid.z + a.z * mid.y);
    float dens = r;
    const float held = inSource(float3(x)) * G.sv.w;
    if (held > 0) {
        const float3 p = float3(x) / max(G.src.w, 1) * 2.5 + float3(0, 0, -G.time * 1.7);
        const float3 v = G.sv.xyz + length(G.sv.xyz) * G.noise * float3(smooth3(p, 1), smooth3(p, 2), smooth3(p, 3));
        post = lerp(post, v, held), S = lerp(S, v * v, held), O = lerp(O, float3(v.x * v.y, v.x * v.z, v.y * v.z), held);
    }
    // Near the edges everything goes over into the wind, so that no wave comes back.
    int3 far = min(x, int3(G.nx, G.ny, G.nz) - 1 - x); if (G.ground > 0) far.z = int(G.nz) - 1 - x.z;
    const float near = 1 - saturate(float(min(far.x, min(far.y, far.z))) / G.sponge);
    if (near > 0) { const float k = .2 * near * near; const float3 w = G.wind; dens *= 1 - k, post = lerp(post, w, k), S = lerp(S, w * w, k), O = lerp(O, float3(w.x * w.y, w.x * w.z, w.y * w.z), k); }
    const float fast = length(post); if (!(fast < 10) || !(abs(dens) < 1)) { uint x0; InterlockedAdd(G.count[3], 1, x0); }
    uint x1; InterlockedMax(G.count[0], uint(min(fast, 1000) * 1e6), x1);
    if (fast > .4) post *= .4 / fast;
    B[10 * cell] = dens;
    for (uint j = 0; j < 3; j++) B[10 * cell + 1 + j] = post[j], B[10 * cell + 4 + j] = S[j], B[10 * cell + 7 + j] = O[j], G.flow[3 * cell + j] += u[j];
}

float3 flowAt(int3 c) { c = clamp(c, 0, int3(G.nx, G.ny, G.nz) - 1); const uint k = 3 * at(c); return float3(G.flow[k], G.flow[k + 1], G.flow[k + 2]); }
float3 flowMix(float3 x) {
    const int3 c = int3(floor(x)); const float3 f = x - floor(x);
    return lerp(lerp(lerp(flowAt(c), flowAt(c + int3(1, 0, 0)), f.x), lerp(flowAt(c + int3(0, 1, 0)), flowAt(c + int3(1, 1, 0)), f.x), f.y),
                lerp(lerp(flowAt(c + int3(0, 0, 1)), flowAt(c + int3(1, 0, 1)), f.x), lerp(flowAt(c + int3(0, 1, 1)), flowAt(c + int3(1, 1, 1)), f.x), f.y), f.z);
}
float2 stuff(float* D, int3 c) { if (!in(c)) return 0; const uint k = 2 * at(c); return float2(D[k], D[k + 1]); }
float4 cubic(float t) { const float t2 = t * t, t3 = t2 * t; return float4(-.5 * t + t2 - .5 * t3, 1 - 2.5 * t2 + 1.5 * t3, .5 * t + 2 * t2 - 1.5 * t3, .5 * t3 - .5 * t2); }
[shader("compute")] [numthreads(8, 8, 4)]
void carry(uint3 id : SV_DispatchThreadID) {  // the stuff goes along with the mean flow of the steps since, by where it was: cubic, held between its eight neighbours
    const int3 x = int3(id); if (!in(x)) return;
    float* A = P.b ? G.s1 : G.s0; float* B = P.b ? G.s0 : G.s1; const uint cell = at(x);
    if (G.solid[cell] != 0) { B[2 * cell] = B[2 * cell + 1] = 0; return; }
    const float3 v0 = flowAt(x), v1 = flowMix(float3(x) - .5 * v0), from = float3(x) - v1;
    const int3 c = int3(floor(from)); const float3 f = from - floor(from); const float4 wx = cubic(f.x), wy = cubic(f.y), wz = cubic(f.z);
    float2 s = 0, lo = 1e9, hi = -1e9;
    for (int k = 0; k < 4; k++) for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) {
        const float2 a = stuff(A, c + int3(i, j, k) - 1); s += wx[i] * wy[j] * wz[k] * a;
        if (all(int3(i, j, k) > 0) && all(int3(i, j, k) < 3)) lo = min(lo, a), hi = max(hi, a);
    }
    s = clamp(s, lo, hi) * float2(G.thin, G.cool);
    const float held = inSource(float3(x)) * G.sv.w;
    if (held > 0) s = max(s, held * G.sw.xy * (1 + .35 * smooth3(float3(x) / max(G.src.w, 1) * 4 + float3(0, 0, -G.time * 2), 7)));
    B[2 * cell] = s.x, B[2 * cell + 1] = s.y;
    uint w; const uint q = uint(s.x * 256); InterlockedAdd(G.count[1], q & 0xffff, w); InterlockedAdd(G.count[2], q >> 16, w);
}
[shader("compute")] [numthreads(8, 8, 4)]
void place(uint3 id : SV_DispatchThreadID) {  // where the ball is; what it leaves becomes still air; a: everything begins with the wind
    const int3 x = int3(id); if (!in(x)) return; const uint cell = at(x);
    G.solid[cell] = G.body.w > 0 && length(float3(x) - G.body.xyz) < G.body.w ? 2 : 0;
    if (P.a) { const float3 w = G.wind; const float all[10] = { 0, w.x, w.y, w.z, w.x * w.x, w.y * w.y, w.z * w.z, w.x * w.y, w.x * w.z, w.y * w.z }; for (uint j = 0; j < 10; j++) G.m0[10 * cell + j] = G.m1[10 * cell + j] = all[j]; }
}
[shader("compute")] [numthreads(64, 1, 1)]
void rest(uint i : SV_DispatchThreadID) { if (i < 3 * G.nx * G.ny * G.nz) G.flow[i] = 0; }
