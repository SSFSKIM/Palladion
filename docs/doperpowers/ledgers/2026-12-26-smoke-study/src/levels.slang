// Smoke by moments on bricks that come and go, in levels: the finest lies about the stuff, each coarser one wraps it a brick wider with
// cells and steps twice as long. A level is whole also beneath the finer one, whose means are then written into it; what a fine brick
// lacks at its edge it makes of the coarser one, in space and time. Slots read from memory are held below the pool's size.
struct Brick { int3 at; uint level; uint up; uint nb[27]; };
struct Grid {
    float* m[2];                // ten a cell: density - 1, speed, second moments
    float* s[2];                // the stuff, two a cell: how much, how hot
    float* flow;                // three a cell: the way since the stuff was last carried, cells of the flow's finest level
    Brick* bricks; uint* list; uint* most;  // most: nine a brick, float bits: its highest stuff, and how rough it is in each eighth
    uint* count;                // 0 fastest, millionths of a cell a step; 1 numbers that are none
    uint pool, first, ground, zero;  // first: the finest level that has a flow (0, or 1 when the stuff's cells are half as long)
    float cell, lift, weight, noise;  // metres, of level 0; a step's lift for a kelvin and weight for a unit, on level `first`
    float3 wind; float time;    // cells a step
    float4 src, sv;             // metres; cells a step, and how much it is held
    float4 sw;                  // its stuff, its heat, whether a disc, half the disc's height in metres
    float4 body; float4 wall;   // a ball in the way, metres; its speed, cells a step
    float cool, thin, les, rate;  // rate: how the speeds of before are scaled when the step changes
    float nu, none0, none1, none2;    // viscosity in the units of level `first`
};
struct Push { Grid* g; uint start, flip, upOld, mix, b, c; };
[[vk::push_constant]] ConstantBuffer<Push> P;
#define G (*P.g)
static const uint NONE = 0xffffffff;
uint at(uint slot, int3 c) { return min(slot, G.pool - 1) * 512 + uint((c.x & 7) + 8 * (c.y & 7) + 64 * (c.z & 7)); }
int side(int c) { return c < 0 ? 0 : c > 7 ? 2 : 1; }
uint beside(uint slot, int3 c) { return G.bricks[min(slot, G.pool - 1)].nb[side(c.x) + 3 * side(c.y) + 9 * side(c.z)]; }

struct Mom { float r; float3 u; float3 d, o; };  // xx yy zz; xy xz yz
float3 off(float3 u) { return float3(u.x * u.y, u.x * u.z, u.y * u.z); }
Mom still() { Mom m; m.r = 0; m.u = G.wind; m.d = m.u * m.u; m.o = off(m.u); return m; }
Mom read(uint buffer, uint i) { float* p = G.m[buffer & 1] + 10 * i; Mom m; m.r = p[0]; m.u = float3(p[1], p[2], p[3]); m.d = float3(p[4], p[5], p[6]); m.o = float3(p[7], p[8], p[9]); return m; }
void write(uint buffer, uint i, Mom m) { float* p = G.m[buffer & 1] + 10 * i; p[0] = m.r; for (uint j = 0; j < 3; j++) p[1 + j] = m.u[j], p[4 + j] = m.d[j], p[7 + j] = m.o[j]; }
/// What the coarser level holds at cell c (-1 to 8) of a brick: mixed of eight cells; the part of the second moments that isn't the speed's own is half as large in steps half as long.
Mom coarser(Brick b, int3 c, uint old, uint mix) {
    const float3 p = (float3((b.at & 1) * 8 + c) + .5) * .5 - .5; const int3 q = int3(floor(p)); const float3 f = p - floor(p);
    const uint up = min(b.up, G.pool - 1); const int z0 = G.ground != 0 && (b.at.z >> 1) == 0 ? 0 : -100;
    Mom s; s.r = 0; s.u = s.d = s.o = 0;
    for (int i = 0; i < 8; i++) {
        const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1); int3 e = q + o; e.z = max(e.z, z0);
        const float w = (o.x != 0 ? f.x : 1 - f.x) * (o.y != 0 ? f.y : 1 - f.y) * (o.z != 0 ? f.z : 1 - f.z);
        const uint n = beside(up, e); Mom m = still();
        if (n != NONE) {
            m = read(old, at(n, e));
            if (mix != 0) { const Mom l = read(old ^ 1, at(n, e)); m.r = .5 * (m.r + l.r), m.u = .5 * (m.u + l.u), m.d = .5 * (m.d + l.d), m.o = .5 * (m.o + l.o); }
        }
        s.r += w * m.r, s.u += w * m.u, s.d += w * (m.d - m.u * m.u), s.o += w * (m.o - off(m.u));
    }
    s.d = s.u * s.u + .5 * s.d, s.o = off(s.u) + .5 * s.o; return s;
}
float2 coarserStuff(Brick b, int3 c, uint buffer) {
    const float3 p = (float3((b.at & 1) * 8 + c) + .5) * .5 - .5; const int3 q = int3(floor(p)); const float3 f = p - floor(p); const uint up = min(b.up, G.pool - 1); const int z0 = G.ground != 0 && (b.at.z >> 1) == 0 ? 0 : -100; float2 s = 0;
    for (int i = 0; i < 8; i++) {
        const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1); int3 e = q + o; e.z = max(e.z, z0); const uint n = beside(up, e); if (n == NONE) continue; const uint k = 2 * at(n, e);
        s += (o.x != 0 ? f.x : 1 - f.x) * (o.y != 0 ? f.y : 1 - f.y) * (o.z != 0 ? f.z : 1 - f.z) * float2(G.s[buffer & 1][k], G.s[buffer & 1][k + 1]);
    }
    return s;
}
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
    for (int i = 0; i < 8; i++) { const int3 o = int3(i & 1, i >> 1 & 1, i >> 2 & 1); s += value(c + o, k) * (o.x != 0 ? f.x : 1 - f.x) * (o.y != 0 ? f.y : 1 - f.y) * (o.z != 0 ? f.z : 1 - f.z); }
    return s;
}
float inSource(float3 x, float h) {
    const float3 d = x - G.src.xyz; const float R = G.src.w;
    if (G.sw.z > .5) return saturate((G.sw.w - abs(d.z)) / h + .5) * saturate((R - length(d.xy)) / h + .5);
    return saturate((R - length(d)) / h + .5);
}
float3 metres(Brick b, int3 c) { return (float3(b.at * 8 + c) + .5) * G.cell * float(1u << b.level); }
bool inBody(float3 x) { return G.body.w > 0 && length(x - G.body.xyz) < G.body.w; }

groupshared float M[10][600];
groupshared uint W[600];
groupshared uint Fast, None;
Mom shared(uint i) { Mom m; m.r = M[0][i]; m.u = float3(M[1][i], M[2][i], M[3][i]); m.d = float3(M[4][i], M[5][i], M[6][i]); m.o = float3(M[7][i], M[8][i], M[9][i]); return m; }
[shader("compute")] [numthreads(8, 8, 4)]
void flow(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID, uint li : SV_GroupIndex) {
    const uint slot = min(G.list[P.start + gid.x / 2], G.pool - 1); const int half = int(gid.x & 1) * 4; const Brick b = G.bricks[slot];
    if (li == 0) Fast = 0, None = 0;
    for (uint i = li; i < 600; i += 256) {
        const int3 c = int3(i % 10, i / 10 % 10, i / 100 + half) - 1; const uint n = beside(slot, c); Mom m = still();
        if (n != NONE) m = read(P.flip, at(n, c)); else if (b.up != NONE) m = coarser(b, c, P.upOld, P.mix);
        W[i] = G.ground != 0 && b.at.z == 0 && c.z < 0 ? 1 : inBody(metres(b, c)) ? 2 : 0;
        M[0][i] = m.r; for (uint j = 0; j < 3; j++) M[1 + j][i] = m.u[j], M[4 + j][i] = m.d[j], M[7 + j][i] = m.o[j];
    }
    GroupMemoryBarrierWithGroupSync();
    const int3 x = int3(l) + int3(0, 0, half); const uint me = (l.x + 1) + 10 * (l.y + 1) + 100 * (l.z + 1), cell = at(slot, x);
    if (W[me] != 0) { Mom m; m.r = 0; m.u = W[me] == 2 ? G.wall.xyz : 0; m.d = m.u * m.u; m.o = off(m.u); write(P.flip ^ 1, cell, m); }
    else {
        const Mom own = shared(me); const uint fine = b.level - G.first; const float longer = float(1u << fine);
        float r = 0; float3 q = 0, d = 0, e = 0;
        for (int i = 0; i < 27; i++) {
            const int3 c = int3(i % 3, i / 3 % 3, i / 9) - 1; const uint n = uint(int(me) - c.x - 10 * c.y - 100 * c.z); const float3 cf = float3(c); const float w = weight(c); float f;
            if (W[n] != 0) f = goes(own, -cf, w) + (W[n] == 2 ? 6 * w * dot(cf, G.wall.xyz) : 0); else f = goes(shared(n), cf, w);
            r += f, q += f * cf, d += f * cf * cf, e += f * float3(cf.x * cf.y, cf.x * cf.z, cf.y * cf.z);
        }
        const float rho = 1 + r; float3 u = q / rho, S = (d - r / 3) / rho, O = e / rho, a = 0;
        { float* D = G.s[P.b & 1]; a.z = longer * (G.lift * D[2 * cell + 1] - G.weight * D[2 * cell]); }
        const float3 mid = u + .5 * a; float3 post = u + a; const float tau = .5 + 3 * G.nu / longer; float om = 1 / tau;
        if (G.les > 0) { const float3 nd = S - mid * mid, no = O - off(mid); const float Q = sqrt(dot(nd, nd) + 2 * dot(no, no)); om = 1 / (.5 * (tau + sqrt(tau * tau + 18 * 1.41421356 * G.les * G.les * Q))); }
        S = lerp(S, mid * mid, om) + (1 - .5 * om) * 2 * a * mid;
        O = lerp(O, off(mid), om) + (1 - .5 * om) * float3(a.x * mid.y + a.y * mid.x, a.x * mid.z + a.z * mid.x, a.y * mid.z + a.z * mid.y);
        if (fine == 0) {
            const float3 p = metres(b, x); const float held = inSource(p, G.cell * float(1u << b.level)) * G.sv.w;
            if (held > 0) {
                const float3 k = p / G.src.w * 2.5 + float3(0, 0, -G.time * 1.7); const float3 v = G.sv.xyz + length(G.sv.xyz) * G.noise * float3(smooth3(k, 1), smooth3(k, 2), smooth3(k, 3));
                post = lerp(post, v, held), S = lerp(S, v * v, held), O = lerp(O, off(v), held);
            }
        }
        if (b.up == NONE) {  // on the coarsest level everything goes over into the wind toward where no brick is, so that no wave comes back
            float near = 0; const uint n0[6] = { b.nb[12], b.nb[14], b.nb[10], b.nb[16], b.nb[4], b.nb[22] };
            for (uint j = 0; j < 6; j++) if (n0[j] == NONE && !(j == 4 && G.ground != 0 && b.at.z == 0)) { const int k = x[j / 2]; near = max(near, 1 - float((j & 1) != 0 ? 7 - k : k) / 8); }
            const float k = .25 * near * near; const float3 w = G.wind; r *= 1 - k, post = lerp(post, w, k), S = lerp(S, w * w, k), O = lerp(O, off(w), k);
        }
        const float fast = length(post); uint w; if (!(fast < 10) || !(abs(r) < 1)) InterlockedAdd(None, 1, w); InterlockedMax(Fast, uint(min(fast, 1000) * 1e6), w);
        if (fast > .4) post *= .4 / fast;
        Mom m; m.r = r; m.u = post; m.d = S; m.o = O; write(P.flip ^ 1, cell, m);
        if (fine == 0) for (uint j = 0; j < 3; j++) G.flow[3 * cell + j] += u[j];
    }
    GroupMemoryBarrierWithGroupSync();
    if (li == 0) { uint w; InterlockedMax(G.count[0], Fast, w); if (None != 0) InterlockedAdd(G.count[1], None, w); }
}
[shader("compute")] [numthreads(4, 4, 4)]
void means(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {  // a finer brick's means into the brick above it; c: 0 its flow, 1 its stuff
    const uint slot = min(G.list[P.start + gid.x], G.pool - 1); const Brick b = G.bricks[slot]; if (b.up == NONE) return;
    const uint to = at(b.up, (b.at & 1) * 4 + int3(l));
    if (P.c != 0) { float2 s = 0; for (int i = 0; i < 8; i++) { const uint k = 2 * at(slot, int3(l) * 2 + int3(i & 1, i >> 1 & 1, i >> 2 & 1)); s += .125 * float2(G.s[P.b & 1][k], G.s[P.b & 1][k + 1]); } G.s[P.b & 1][2 * to] = s.x, G.s[P.b & 1][2 * to + 1] = s.y; return; }
    Mom s; s.r = 0; s.u = s.d = s.o = 0;
    for (int i = 0; i < 8; i++) { const Mom m = read(P.flip, at(slot, int3(l) * 2 + int3(i & 1, i >> 1 & 1, i >> 2 & 1))); s.r += .125 * m.r, s.u += .125 * m.u, s.d += .125 * (m.d - m.u * m.u), s.o += .125 * (m.o - off(m.u)); }
    s.d = s.u * s.u + 2 * s.d, s.o = off(s.u) + 2 * s.o; write(P.upOld, to, s);
}
[shader("compute")] [numthreads(8, 8, 8)]
void born(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {  // c, bits: 1 a new brick's flow from the level above; 2 its stuff from there too; 4 the step has changed
    const uint slot = min(G.list[P.start + gid.x], G.pool - 1), cell = at(slot, int3(l)); const Brick b = G.bricks[slot];
    if ((P.c & 1) != 0) { Mom m = still(); if (b.up != NONE) m = coarser(b, int3(l), P.upOld, 0); write(P.flip, cell, m); G.flow[3 * cell] = G.flow[3 * cell + 1] = G.flow[3 * cell + 2] = 0; }
    if ((P.c & 2) != 0) { const float2 s = b.up == NONE ? float2(0) : coarserStuff(b, int3(l), P.b); for (uint i = 0; i < 2; i++) G.s[i][2 * cell] = s.x, G.s[i][2 * cell + 1] = s.y; }
    if ((P.c & 4) != 0) { Mom m = read(P.flip, cell); const float k = G.rate; const float3 d = m.d - m.u * m.u, o = m.o - off(m.u); m.r *= k * k, m.u *= k, m.d = m.u * m.u + k * d, m.o = off(m.u) + k * o; write(P.flip, cell, m); }
    if ((P.c & 8) != 0) G.flow[3 * cell] = G.flow[3 * cell + 1] = G.flow[3 * cell + 2] = 0;
}

float3 flowAt(uint slot, int3 c) {  // P.c 0: what was added up; else that level's own speed, times the steps of the finest that went by
    uint n = beside(slot, c); if (n == NONE) n = slot, c = clamp(c, 0, 7);
    if (P.c == 0) { const uint k = 3 * at(n, c); return float3(G.flow[k], G.flow[k + 1], G.flow[k + 2]); }
    float* p = G.m[P.flip & 1] + 10 * at(n, c); return float3(p[1], p[2], p[3]) * asfloat(P.mix);
}
float3 flowMix(uint slot, float3 x) {
    const int3 c = int3(floor(x)); const float3 f = x - floor(x);
    return lerp(lerp(lerp(flowAt(slot, c), flowAt(slot, c + int3(1, 0, 0)), f.x), lerp(flowAt(slot, c + int3(0, 1, 0)), flowAt(slot, c + int3(1, 1, 0)), f.x), f.y),
                lerp(lerp(flowAt(slot, c + int3(0, 0, 1)), flowAt(slot, c + int3(1, 0, 1)), f.x), lerp(flowAt(slot, c + int3(0, 1, 1)), flowAt(slot, c + int3(1, 1, 1)), f.x), f.y), f.z);
}
float3 way(Brick b, uint slot, float3 x) { return b.level >= G.first ? flowMix(slot, x) : 2 * flowMix(min(b.up, G.pool - 1), (float3((b.at & 1) * 8) + x + .5) * .5 - .5); }
float4 cubic(float t) { const float t2 = t * t, t3 = t2 * t; return float4(-.5 * t + t2 - .5 * t3, 1 - 2.5 * t2 + 1.5 * t3, .5 * t + 2 * t2 - 1.5 * t3, .5 * t3 - .5 * t2); }
groupshared float2 D[1960];
groupshared uint Most, Rough[8];
[shader("compute")] [numthreads(8, 8, 4)]
void carry(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID, uint li : SV_GroupIndex) {  // the stuff along the way since, by where it was: cubic, held between its eight neighbours
    const uint slot = min(G.list[P.start + gid.x / 2], G.pool - 1); const int half = int(gid.x & 1) * 4; const Brick b = G.bricks[slot];
    if (li == 0) { Most = 0; for (uint i = 0; i < 8; i++) Rough[i] = 0; }
    for (uint i = li; i < 1960; i += 256) { const int3 c = int3(i % 14, i / 14 % 14, i / 196 + half) - 3; const uint n = beside(slot, c), k = 2 * at(n, c); D[i] = n == NONE ? (b.up == NONE ? float2(0) : coarserStuff(b, c, P.b)) : float2(G.s[P.b & 1][k], G.s[P.b & 1][k + 1]); }
    GroupMemoryBarrierWithGroupSync();
    const int3 x = int3(l) + int3(0, 0, half); const float3 v = clamp(way(b, slot, float3(x) - .5 * way(b, slot, float3(x))), -1.99, 1.99), from = float3(x) - v;
    const int3 c = int3(floor(from)); const float3 f = from - floor(from); const float4 wx = cubic(f.x), wy = cubic(f.y), wz = cubic(f.z);
    float2 s = 0, lo = 1e9, hi = -1e9;
    for (int i = 0; i < 64; i++) {
        const int3 o = int3(i & 3, i >> 2 & 3, i >> 4), e = c + o + 2; const float2 a = D[uint(clamp(e.x, 0, 13) + 14 * (clamp(e.y, 0, 13) + 14 * clamp(e.z - half, 0, 9)))]; s += wx[o.x] * wy[o.y] * wz[o.z] * a;
        if (all(o > 0) && all(o < 3)) lo = min(lo, a), hi = max(hi, a);
    }
    s = clamp(s, lo, hi) * float2(G.thin, G.cool);
    const uint own = (l.x + 3) + 14 * ((l.y + 3) + 14 * (l.z + 3)); const float two = 2 * D[own].x; float rough = 0;
    rough = max(rough, abs(D[own - 1].x + D[own + 1].x - two)), rough = max(rough, abs(D[own - 14].x + D[own + 14].x - two)), rough = max(rough, abs(D[own - 196].x + D[own + 196].x - two));
    const float3 p = metres(b, x); const float held = inSource(p, G.cell * float(1u << b.level)) * G.sv.w;
    if (held > 0) s = max(s, held * G.sw.xy * (1 + .35 * smooth3(p / G.src.w * 4 + float3(0, 0, -G.time * 2), 7)));
    if (inBody(p)) s = 0;
    const uint cell = at(slot, x); float* B = G.s[(P.b ^ 1) & 1]; B[2 * cell] = s.x, B[2 * cell + 1] = s.y;
    uint w; InterlockedMax(Most, asuint(max(s.x, 0)), w); InterlockedMax(Rough[uint((x.x >> 2) + 2 * (x.y >> 2) + 4 * (x.z >> 2))], asuint(rough), w); GroupMemoryBarrierWithGroupSync();
    if (li == 0) { InterlockedMax(G.most[9 * slot], Most, w); for (uint i = 0; i < 8; i++) InterlockedMax(G.most[9 * slot + 1 + i], Rough[i], w); }
}
struct Spread { Grid* g; float* to; int3 low; uint start; uint nx, ny, nz, b; uint level; };
[[vk::push_constant]] ConstantBuffer<Spread> Q;
[shader("compute")] [numthreads(8, 8, 8)]
void spread(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {  // for the look: the bricks into a box, the coarsest first; gid.x a brick, gid.y one of the pieces of 8 cells that it fills there
    const Brick b = Q.g.bricks[min(Q.g.list[Q.start + gid.x], Q.g.pool - 1)]; const uint slot = min(Q.g.list[Q.start + gid.x], Q.g.pool - 1), wide = 1u << Q.level;
    const int3 o = int3(gid.y % wide, gid.y / wide % wide, gid.y / wide / wide) * 8 + int3(l), c = (b.at * 8 << Q.level) + o - Q.low; if (any(c < 0) || c.x >= Q.nx || c.y >= Q.ny || c.z >= Q.nz) return;
    const float3 p = (float3(o) + .5) / wide - .5; const int3 q = int3(floor(p)); const float3 f = p - floor(p); float2 s = 0;
    for (int i = 0; i < 8; i++) {
        const int3 k = int3(i & 1, i >> 1 & 1, i >> 2 & 1), e = q + k; const uint n = b.nb[side(e.x) + 3 * side(e.y) + 9 * side(e.z)]; if (n == NONE) continue; const uint a = 2 * (min(n, Q.g.pool - 1) * 512 + uint((e.x & 7) + 8 * (e.y & 7) + 64 * (e.z & 7)));
        s += (k.x != 0 ? f.x : 1 - f.x) * (k.y != 0 ? f.y : 1 - f.y) * (k.z != 0 ? f.z : 1 - f.z) * float2(Q.g.s[Q.b & 1][a], Q.g.s[Q.b & 1][a + 1]);
    }
    const uint i = 2 * (c.x + Q.nx * (c.y + Q.ny * c.z)); Q.to[i] = s.x, Q.to[i + 1] = s.y;
}
