// The flow: a step of a level (gasFlow), a finer level's means into the one above (gasMeans), and what new bricks start with, or
// a new length of the step makes of the old speeds (gasBorn).
#include "gas_scene.slang"

float weightOf(int3 c) {
    const int n = abs(c.x) + abs(c.y) + abs(c.z);
    return n == 0 ? 8. / 27 : n == 1 ? 2. / 27 : n == 2 ? 1. / 54 : 1. / 216;
}
/// How much gas goes along c from a cell, made anew from its ten moments (third ones by the speed and the second).
float goes(Mom m, float3 c, float w) {
    const float cu = dot(c, m.u), tr = m.d.x + m.d.y + m.d.z;
    const float3 Su = float3(m.d.x * m.u.x + m.o.x * m.u.y + m.o.y * m.u.z, m.o.x * m.u.x + m.d.y * m.u.y + m.o.z * m.u.z, m.o.y * m.u.x + m.o.z * m.u.y + m.d.z * m.u.z);
    const float cSc = dot(m.d, c * c) + 2 * (m.o.x * c.x * c.y + m.o.y * c.x * c.z + m.o.z * c.y * c.z);
    return w * (m.r + (1 + m.r) * (3 * cu + 4.5 * (cSc - tr / 3) + 4.5 * (3 * cu * cSc - 2 * cu * cu * cu - 2 * dot(c, Su) - cu * (tr - 2 * dot(m.u, m.u)))));
}
/// The wind there with its gusts, cells a step; lumps smaller than two cells are left out.
float3 blows(float3 x, uint when, float h) {
    Air* a = G.air + min(when, G.steps);
    float3 all = of(a->wind);
    for (uint i = 0; i < min(a->gusts, 4); i++) {
        const Gust g = a->gust[i];
        float far = g.far, L = g.size;
        for (uint k = 0; k < 4; k++) {
            if (L > 2 * h) all += far * G.toCells * airCurl((x - of(g.way)) / L, 4 * g.number + k);
            far *= .7, L *= .5;
        }
    }
    return all;
}

groupshared float M[10][600];
groupshared uint W[600];  // 0 gas, 1 the ground, k + 2 body k
groupshared uint gFast, gNone;
Mom shared(uint i) {
    Mom m;
    m.r = M[0][i], m.u = float3(M[1][i], M[2][i], M[3][i]), m.d = float3(M[4][i], M[5][i], M[6][i]), m.o = float3(M[7][i], M[8][i], M[9][i]);
    return m;
}
/// Half a brick: x its cells, and a cell round them.
[shader("compute")]
[numthreads(8, 8, 4)]
void gasFlow(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID, uint li : SV_GroupIndex) {
    const uint slot = min(G.list[P.start + gid.x / 2], G.flows - 1);
    const int half = int(gid.x & 1) * 4;
    const Brick b = G.bricks[slot];
    const float h = cellOf(b.level);
    if (li == 0) gFast = 0, gNone = 0;
    for (uint i = li; i < 600; i += 256) {
        const int3 c = int3(i % 10, i / 10 % 10, i / 100 + half) - 1;
        const uint n = beside(slot, c);
        Mom m = going(windAt(P.when));
        if (n != NONE) m = read(P.flip, flowing(n, c));
        else if (b.up != NONE) m = coarser(b, c, P.upOld, P.mix, P.when);
        uint w = G.ground != 0 && b.at[2] == 0 && c.z < 0 ? 1 : 0;
        if (w == 0) {
            const uint k = bodyAt(b.near, P.when, metres(b, c), .45 * h, .6 * h);
            w = k == 0 ? 0 : k + 1;
        }
        W[i] = w, M[0][i] = m.r;
        for (uint j = 0; j < 3; j++) M[1 + j][i] = m.u[j], M[4 + j][i] = m.d[j], M[7 + j][i] = m.o[j];
    }
    GroupMemoryBarrierWithGroupSync();
    const int3 x = int3(l) + int3(0, 0, half);
    const uint me = (l.x + 1) + 10 * (l.y + 1) + 100 * (l.z + 1), cell = flowing(slot, x);
    const float3 p = metres(b, x);
    if (W[me] != 0) write(P.flip ^ 1, cell, going(W[me] > 1 ? clamp(speedOf(W[me] - 2, P.when, p), -.4, .4) : 0));
    else {
        const Mom own = shared(me);
        const uint fine = b.level - G.first;
        const float longer = float(1u << min(fine, 20));
        float r = 0;
        float3 q = 0, d = 0, e = 0;
        for (int i = 0; i < 27; i++) {
            const int3 c = int3(i % 3, i / 3 % 3, i / 9) - 1;
            const uint n = uint(int(me) - c.x - 10 * c.y - 100 * c.z);
            const float3 cf = float3(c);
            const float w = weightOf(c);
            float f;
            if (W[n] == 0) f = goes(shared(n), cf, w);
            else {  // it comes back from a wall, with what the wall's own way gives it
                f = goes(own, -cf, w);
                if (W[n] > 1) f += 6 * w * dot(cf, clamp(speedOf(W[n] - 2, P.when, p - cf * h), -.4, .4));
            }
            r += f, q += f * cf, d += f * cf * cf, e += f * float3(cf.x * cf.y, cf.x * cf.z, cf.y * cf.z);
        }
        const float rho = 1 + r;
        const float3 u = q / rho;
        float3 S = (d - r / 3) / rho, O = e / rho;
        // What pushes it: heat, the stuff's weight, and the wind as it freshens.
        const uint end = P.when + (1u << min(fine, 20)), k2 = 2 * at(slot, x);
        float3 a = windAt(end) - windAt(P.when);
        // Air of one density has the push of air that is a little lighter: what is far lighter still has to push the air round it away,
        // so a ball of it climbs with (1 - r) / (r + 1/2) of the weight for the density r of its own, and not with 1 / r - 1.
        const float hot = stuff(P.b)[k2 + 1];
        a += longer * (G.lift * hot / max(1 + G.soft * hot, .5) - G.weight * stuff(P.b)[k2]) * float3(G.up[0], G.up[1], G.up[2]);
        const float3 mid = u + .5 * a;
        float3 post = u + a;
        const float tau = .5 + 3 * G.nu / longer;
        const float3 nd = S - mid * mid, no = O - off(mid);
        const float Q = sqrt(dot(nd, nd) + 2 * dot(no, no)), om = 1 / (.5 * (tau + sqrt(tau * tau + 18 * 1.41421356 * G.les * G.les * Q)));
        S = lerp(S, mid * mid, om) + (1 - .5 * om) * 2 * a * mid;
        O = lerp(O, off(mid), om) + (1 - .5 * om) * float3(a.x * mid.y + a.y * mid.x, a.x * mid.z + a.z * mid.x, a.y * mid.z + a.z * mid.y);
        if (fine == 0 && b.near != 0)
            for (uint k = 0; k < min(G.sourceN, 32); k++) {
                const Source s = G.sources[k];
                const Flow o = G.pours[min(P.when, G.steps) * G.sourceN + k];
                if ((b.near >> s.shape & 1) == 0 || !(o.amount > 0) || (all(of(o.v) == 0) && o.out_ == 0)) continue;
                const float held = fills(k, P.when, p, h);
                if (held <= 0) continue;
                const float3 y = ownPlace(s.shape, P.when, p) / s.size * 2.5 + float3(0, 0, -3.7 * o.way / s.size);
                float3 v = of(o.v);
                if (o.out_ != 0) {
                    const float e2 = .5 * h;
                    const float3 g = float3(farFrom(s.shape, P.when, p + float3(e2, 0, 0)) - farFrom(s.shape, P.when, p - float3(e2, 0, 0)),
                                            farFrom(s.shape, P.when, p + float3(0, e2, 0)) - farFrom(s.shape, P.when, p - float3(0, e2, 0)),
                                            farFrom(s.shape, P.when, p + float3(0, 0, e2)) - farFrom(s.shape, P.when, p - float3(0, 0, e2)));
                    v += o.out_ * g / max(length(g), 1e-6);
                    r *= 1 - held;  // gas that is new, and not drawn in from its other side
                }
                v += (length(of(o.v)) + abs(o.out_)) * s.unrest * float3(airValue(y, 1), airValue(y, 2), airValue(y, 3));
                v += speedOf(s.shape, P.when, p);
                post = lerp(post, v, held), S = lerp(S, v * v, held), O = lerp(O, off(v), held);
            }
        if (b.up == NONE) {  // on the coarsest level all goes over into the wind toward where no brick is, so that no wave comes back
            float near = 0;
            const uint n0[6] = { b.nb[12], b.nb[14], b.nb[10], b.nb[16], b.nb[4], b.nb[22] };
            for (uint j = 0; j < 6; j++)
                if (n0[j] == NONE && !(j == 4 && G.ground != 0 && b.at[2] == 0)) {
                    const int k = x[j / 2];
                    near = max(near, 1 - float((j & 1) != 0 ? 7 - k : k) / 8);
                }
            if (near > 0) {
                const float k = .25 * near * near;
                const float3 w = blows(p, P.when, h);
                r *= 1 - k, post = lerp(post, w, k), S = lerp(S, w * w, k), O = lerp(O, off(w), k);
            }
        }
        const float fast = length(post);
        if (!(fast < 10) || !(abs(r) < 1)) InterlockedAdd(gNone, 1);
        InterlockedMax(gFast, uint(min(fast, 1000) * 1e6));
        if (fast > .4) post *= .4 / fast;
        Mom m;
        m.r = r, m.u = post, m.d = S, m.o = O;
        write(P.flip ^ 1, cell, m);
        if (fine == 0)
            for (uint j = 0; j < 3; j++) G.flow[3 * cell + j] += u[j];
    }
    GroupMemoryBarrierWithGroupSync();
    if (li == 0) {
        InterlockedMax(G.count[0], gFast);
        if (gNone != 0) InterlockedAdd(G.count[1], gNone);
    }
}

/// P.c: 0 the flow's, 1 the stuff's.
[shader("compute")]
[numthreads(4, 4, 4)]
void gasMeans(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    const uint slot = min(G.list[P.start + gid.x], G.pool - 1);
    const Brick b = G.bricks[slot];
    if (b.up == NONE) return;
    const int3 to = (place(b) & 1) * 4 + int3(l);
    if (P.c != 0) {
        float* B = stuff(P.b);
        float2 s = 0;
        for (int i = 0; i < 8; i++) {
            const uint k = 2 * at(slot, int3(l) * 2 + corner(i));
            s += .125 * float2(B[k], B[k + 1]);
        }
        const uint k = 2 * at(b.up, to);
        B[k] = s.x, B[k + 1] = s.y;
        return;
    }
    Mom s;
    s.r = 0, s.u = 0, s.d = 0, s.o = 0;
    for (int i = 0; i < 8; i++) {
        const Mom m = read(P.flip, flowing(slot, int3(l) * 2 + corner(i)));
        s.r += .125 * m.r, s.u += .125 * m.u, s.d += .125 * (m.d - m.u * m.u), s.o += .125 * (m.o - off(m.u));
    }
    s.d = s.u * s.u + 2 * s.d, s.o = off(s.u) + 2 * s.o;
    write(P.upOld, flowing(b.up, to), s);
}

void born(uint slot, Brick b, int3 x) {
    if ((P.c & 2) != 0) {
        const float2 s = b.up == NONE ? float2(0) : coarserStuff(b, x, P.b);
        const uint k = 2 * at(slot, x);
        G.s0[k] = s.x, G.s0[k + 1] = s.y, G.s1[k] = s.x, G.s1[k + 1] = s.y;
    }
    if (slot >= G.flows) return;
    const uint cell = flowing(slot, x);
    if ((P.c & 1) != 0) write(P.flip, cell, b.up != NONE ? coarser(b, x, P.upOld, 0, P.when) : going(windAt(P.when)));
    if ((P.c & 4) != 0) {
        Mom m = read(P.flip, cell);
        const float k = G.rate;
        const float3 d = m.d - m.u * m.u, o = m.o - off(m.u);
        m.r *= k * k, m.u *= k, m.d = m.u * m.u + k * d, m.o = off(m.u) + k * o;
        write(P.flip, cell, m);
    }
    if ((P.c & 9) != 0) G.flow[3 * cell] = 0, G.flow[3 * cell + 1] = 0, G.flow[3 * cell + 2] = 0;
}
/// P.c, bits: 1 a new brick's flow from the level above; 2 its stuff from there too; 4 the step has another length; 8 the way
/// since the stuff was carried begins anew. Two cells a thread: a Mac's cards take no 512 threads in a group.
[shader("compute")]
[numthreads(8, 8, 4)]
void gasBorn(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    const uint slot = min(G.list[P.start + gid.x], G.pool - 1);
    const Brick b = G.bricks[slot];
    for (int half = 0; half < 8; half += 4) born(slot, b, int3(l) + int3(0, 0, half));
}
