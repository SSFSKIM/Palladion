// How bodies move. Once a period: where each stands and how far it may get (stiffBegin), and whether the period holds
// (stiffEnd). In every small step: what pushes came to, and the way that each goes by them (stiffMove).
#include "stiff_scene.slang"

float4 turnOf(Motion m) { return float4(m.Q[0], m.Q[1], m.Q[2], m.Q[3]); }
float4 whole(float3 d) { return float4(sqrt(max(1 - dot(d, d), 0)), d); }
Motion settled(Motion m) {  // the period's start is where it is now, and what a rounding leaves of that stays in u
    const float3 X = of(m.X), u = of(m.u), at = X + u;
    m.u = to((X - at) + u), m.X = to(at);
    if (any(of(m.d) != 0)) {
        const float4 q = times(turnOf(m), whole(of(m.d)));
        const float l = sqrt(dot(q, q));
        for (int k = 0; k < 4; k++) m.Q[k] = q[k] / l;
        m.d = to(0);
    }
    return m;
}
// Where the scene has a body that it leads, at a part of the step from 0 to 1.
void led(Led l, float t, out float3 x, out float4 q) {
    const float t2 = t * t, t3 = t2 * t, h = P.a[0];
    x = of(l.x0) + (of(l.x1) - of(l.x0)) * (3 * t2 - 2 * t3) + (of(l.v0) * (t3 - 2 * t2 + t) + of(l.v1) * (t3 - t2)) * h;
    for (int k = 0; k < 4; k++) q[k] = l.q0[k] + (l.q1[k] - l.q0[k]) * (3 * t2 - 2 * t3) + (l.r0[k] * (t3 - 2 * t2 + t) + l.r1[k] * (t3 - t2)) * h;
    q /= sqrt(max(dot(q, q), 1e-20));
}
static const float kFar = 1e30;

[shader("compute")]
[numthreads(64, 1, 1)]
void stiffBegin(uint i : SV_DispatchThreadID) {
    if (i >= G.bodyN || halted()) return;
    Motion m = settled(G.bodies[i]);
    const Body b = G.body[i];
    const Shape s = shapeOf(b);
    const uint role = G.roles[i];
    const bool away = howOf(i) == 2;
    if (role != 0 && howOf(i) == 1) {
        float3 x0, x1;
        float4 q0, q1;
        led(G.led[role - 1], P.a[1], x0, q0), led(G.led[role - 1], P.a[2], x1, q1);
        const float4 d = times(float4(q0.x, -q0.yzw), q1);
        const float l = length(d.yzw);
        m.X = to(x0), m.u = to(0), m.v = to((x1 - x0) / G.T), m.d = to(0);
        for (int k = 0; k < 4; k++) m.Q[k] = q0[k];
        m.w = to(l > 1e-9 ? d.yzw / l * (2 * atan2(l, abs(d.x)) * (d.x < 0 ? -1 : 1) / G.T) : float3(0));
        m.S = 0, m.quiet = 0, m.gain = to(0), m.twirl = to(0);
    } else if (role != 0 && howOf(i) == 3 && P.last != 0) {  // thrown as the step begins
        const Led l = G.led[role - 1];
        for (int k = 0; k < 4; k++) m.Q[k] = l.q0[k];
        m.X = l.x0, m.u = to(0), m.d = to(0), m.v = l.v0, m.S = 0, m.quiet = 0, m.step = 0, m.gain = to(0), m.twirl = to(0);
        m.w = to(2 * times(float4(l.q0[0], -l.q0[1], -l.q0[2], -l.q0[3]), float4(l.r0[0], l.r0[1], l.r0[2], l.r0[3])).yzw);
    } else if (b.im == 0) m.v = to(0), m.w = to(0);
    else if ((G.wake != 0 && P.last != 0) || (role != 0 && (any(of(G.led[role - 1].push) != 0) || any(of(G.led[role - 1].twist) != 0)))) m.quiet = min(m.quiet, .5 * kRest);  // `last`: the step's first period
    G.bodies[i] = m, G.before[i] = m;
    Pose p;
    const float4 q = turnOf(m);
    const float w = q.x, x = q.y, y = q.z, z = q.w;
    p.r[0] = 1 - 2 * (y * y + z * z), p.r[1] = 2 * (x * y - w * z), p.r[2] = 2 * (x * z + w * y);
    p.r[3] = 2 * (x * y + w * z), p.r[4] = 1 - 2 * (x * x + z * z), p.r[5] = 2 * (y * z - w * x);
    p.r[6] = 2 * (x * z - w * y), p.r[7] = 2 * (y * z + w * x), p.r[8] = 1 - 2 * (x * x + y * y);
    const float g = max(length(of(G.gravity)), 10);
    p.fast = length(of(m.v)) + length(of(m.w)) * s.reach;
    p.go = max((p.fast + g * G.T) * G.T * 1.2 + s.reach * 1e-3, G.strayed[i]);
    const float3 mid = .5 * (of(s.from) + of(s.till)), half = .5 * (of(s.till) - of(s.from)), c = of(m.X) + rows(p.r, mid);
    const float3 e = float3(dot(abs(float3(p.r[0], p.r[1], p.r[2])), half), dot(abs(float3(p.r[3], p.r[4], p.r[5])), half), dot(abs(float3(p.r[6], p.r[7], p.r[8])), half)) + p.go + .05 * s.soft;
    p.low = to(c - e), p.high = to(c + e);
    if (away || !all(abs(c) < 1e6)) p.low = to(kFar), p.high = to(-kFar);  // not there, or no number: near nothing
    G.poses[i] = p;
    for (uint k = 0; k < kSums; k++) G.sums[kSums * i + k] = 0;
    G.stirred[i] = 0, G.among[i] = 0, G.near[i] = 0;
}

// Who is hit goes as fast as what hits it, and its edges faster: it is looked for as far as that, or most periods would be done twice.
[shader("compute")]
[numthreads(64, 1, 1)]
void stiffWiden(uint i : SV_DispatchThreadID) {
    if (i >= G.bodyN || halted() || !free(i)) return;
    const float go = 2.5 * asfloat(G.near[i]) * G.T, more = go - G.poses[i].go;
    if (!(more > 0)) return;
    G.poses[i].go = go, G.poses[i].low = to(of(G.poses[i].low) - more), G.poses[i].high = to(of(G.poses[i].high) + more);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void stiffMove(uint i : SV_DispatchThreadID) {
    if (i >= G.bodyN || halted()) return;
    int* sum = G.sums + kSums * i;
    float got[6];
    for (uint k = 0; k < 6; k++) got[k] = (float(sum[k]) + 65536.0 * float(sum[6 + k])) * kUnit;
    const float S = float(sum[12]) * kRate, into = float(sum[13]) * kRate;
    const bool stirred = G.stirred[i] != 0;
    for (uint k = 0; k < kSums; k++) if (sum[k] != 0) sum[k] = 0;
    if (stirred) G.stirred[i] = 0;
    Motion m = G.bodies[i];
    const Body b = G.body[i];
    const uint role = G.roles[i], how = howOf(i);
    const float h = G.dt;
    if (how == 2 || (b.im == 0 && how == 0)) return;
    // Its speed is that between two steps, and so what pushes it does so from the middle of the last one to that of this one.
    const float push = .5 * (min(m.step, 2 * h) + h);
    m.step = h;
    if (how == 1) {
        if (all(of(m.v) == 0) && all(of(m.w) == 0)) return;
        m.u = to(of(m.u) + of(m.v) * h);
    } else {
        const float reach = reachOf(i);
        const bool woken = m.quiet >= kRest;  // it takes what hit it; its weight, and what it lies on, it feels from the next one on
        if (woken) {
            if (!stirred) return;
            m.quiet = 0;
        }
        InterlockedMax(G.count[SWING], asuint(S * h * h));
        if (G.most == 0 && !(S * h * h <= G.allow)) {  // nothing comes of this one
            InterlockedMin(G.count[HARD], P.at);
            return;
        }
        m.S = S, m.into = into;
        float3 a = float3(got[0], got[1], got[2]) + (woken ? float3(0) : of(G.gravity)), t = float3(got[3], got[4], got[5]) / reach;
        if (role != 0) {
            a += of(G.led[role - 1].push) * b.im;
            float3 l = back(G.poses[i].r, of(G.led[role - 1].twist));
            t += (l + turned(-of(m.d), l)) * of(b.ii);
        }
        const float3 v = of(m.v) + a * push, w0 = of(m.w), I = of(b.i), II = of(b.ii);
        // What a free top does, by its middle in the step.
        const float3 w1 = w0 - cross(w0, I * w0) * II * (push / 2), W = t - cross(w1, I * w1) * II, w = w0 + W * push;
        m.v = to(v), m.w = to(w), m.gain = to(a), m.twirl = to(W), m.u = to(of(m.u) + v * h);
        const float fast = max(length(v), length(w) * reach);
        m.quiet = fast < kSlow && !(stirred && G.straight > 0) ? m.quiet + h : 0;  // what a cloth touches has no rest
        if (m.quiet >= kRest) m.v = to(0), m.w = to(0), m.S = 0, m.gain = to(0), m.twirl = to(0);
        if (!(fast < 1e5)) InterlockedAdd(G.count[WRONG], 1u);
    }
    const float3 r = of(m.w) * (h / 2);
    const float a2 = dot(r, r);
    float even = 1 - a2 / 2 + a2 * a2 / 24, odd = 1 - a2 / 6 + a2 * a2 / 120;
    if (a2 > .04) even = cos(sqrt(a2)), odd = sin(sqrt(a2)) / sqrt(a2);
    const float3 e = r * odd, d = of(m.d), both = d * even + e * sqrt(max(1 - dot(d, d), 0)) + cross(d, e);
    m.d = to(sqrt(max(1 - dot(d, d), 0)) * even - dot(d, e) < 0 ? -both : both);  // past half a turn it is the same as the rest of a whole one the other way
    G.bodies[i] = m;
    if (G.straight > 0) {  // of its furthest place, against the way that the cloth was told
        const Motion o = G.before[i];
        const float t = float(P.which + 1) * h, turn = length(of(o.w)) * t;
        if (length(of(m.u) - of(o.u) - of(o.v) * t) + (2 * length(of(m.d) - of(o.w) * (.5 * t)) + .5 * turn * turn) * reachOf(i) > G.straight) G.count[BENT] = 1;
    }
    // Whoever gets further than others were looked for round it: the period is done anew, with room for where it was going.
    const float far = length(of(m.u)) + 2 * length(of(m.d)) * reachOf(i);
    if (far > G.poses[i].go) {
        InterlockedMin(G.count[STRAY], P.at);
        G.strayed[i] = 1.5 * far * max(1, G.T / (float(P.which + 1) * h));  // `which`: the small step in its period
    }
}

bool inPlace(uint i, Motion m) {  // whether it is still where it was put, as far as anybody sees
    const Motion p = G.placed[i];
    const Shape s = shapeOf(G.body[i]);
    const float4 d = times(float4(p.Q[0], -p.Q[1], -p.Q[2], -p.Q[3]), times(turnOf(m), whole(of(m.d))));
    return all(of(p.v) == 0) && all(of(p.w) == 0) && length((of(m.X) - of(p.X)) + (of(m.u) - of(p.u))) + 2 * length(d.yzw) * s.reach < .75 * s.soft;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void stiffEnd(uint i : SV_DispatchThreadID) {
    if (halted()) return;
    if (i == 0) G.count[DONE]++;
    if (i >= G.bodyN) return;
    if (G.straight == 0) G.strayed[i] = 0;  // beside a cloth a step is begun anew from where it began
    if (P.last == 0) return;  // nothing more is asked but as a step ends
    Motion m = G.bodies[i];
    if (howOf(i) == 2) return;
    if (howOf(i) == 1) {  // it is where, and as fast as, the scene has it: so it is seen, and so it goes on when it is let go
        const Led l = G.led[G.roles[i] - 1];
        float3 x;
        float4 q;
        led(l, 1, x, q);
        m.X = to(x), m.u = to(0), m.d = to(0), m.v = l.v1;
        for (int k = 0; k < 4; k++) m.Q[k] = q[k];
        m.w = to(2 * times(float4(l.q1[0], -l.q1[1], -l.q1[2], -l.q1[3]), float4(l.r1[0], l.r1[1], l.r1[2], l.r1[3])).yzw);
        G.bodies[i] = m;
    }
    if (free(i) && (G.trying != 0 ? inPlace(i, m) : m.quiet < kRest)) InterlockedAdd(G.count[AWAKE], 1u);
    InterlockedMax(G.count[FAST], asuint(length(of(m.v)) + length(of(m.w)) * reachOf(i)));
}

// To the state that the period which was left off began with.
[shader("compute")]
[numthreads(64, 1, 1)]
void stiffBack(uint i : SV_DispatchThreadID) {
    if (i == 0) G.count[7] = G.count[LAST], G.count[0] = 0;
    if (i < G.bodyN) G.bodies[i] = G.before[i];
}

// What was tried has shown what stays where it was put: it rests there, and all else begins from where it was put too.
[shader("compute")]
[numthreads(64, 1, 1)]
void stiffStay(uint i : SV_DispatchThreadID) {
    if (i >= G.bodyN) return;
    const Motion m = settled(G.bodies[i]);
    Motion p = G.placed[i];
    if (free(i) && G.stirred[i] == 0 && inPlace(i, m) && length(of(m.v)) + length(of(m.w)) * reachOf(i) < 60 * kSlow) p.quiet = 2 * kRest;
    G.bodies[i] = p;
}
