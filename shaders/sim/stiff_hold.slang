// What holds bodies together: joints, of a few ties each. A tie leads one place of a body to one of another as a stiff spring: one lets them turn any
// way, two are a hinge, several spread over a break are glue, and one that is slack is a rope. A joint breaks as a whole.
#include "stiff_scene.slang"

static const float kEases = .03;    // seconds in which a pull eases, where it does
static const float kPressed = .15;  // how much less a joint is hurt by being pressed together than by being pulled apart

struct End {  // of a joint, where it is
    float3 X, u, v, w;  // w along the run's axes
    float3 d;
    Pose p;
    Body b;
    bool is, loose, rests, idle;
};
End endOf(uint i) {
    End e;
    e.X = 0, e.u = 0, e.v = 0, e.w = 0, e.d = 0, e.is = i != 0xFFFFFFFFu, e.loose = false, e.rests = false, e.idle = true;
    e.p = G.poses[0], e.b = G.body[0];
    if (e.is) {
        const Motion m = G.bodies[i];
        e.p = G.poses[i], e.b = G.body[i], e.loose = free(i), e.rests = e.loose && m.quiet >= kRest;
        e.idle = e.rests || (!e.loose && all(of(m.v) == 0) && all(of(m.w) == 0));
        e.X = of(m.X), e.u = of(m.u), e.d = of(m.d), e.v = of(m.v), e.w = rows(e.p.r, of(m.w) + turned(e.d, of(m.w)));
    }
    if (!e.loose) e.b.im = 0, e.b.ii = to(0);
    return e;
}
/// How far b's place of a tie is from a's, against the way that a would have to go; `arm`: from the middles.
float3 between(End a, End b, Tie t, out float3 armA, out float3 armB) {
    float3 xa = of(t.a), ya = 0, xb = of(t.b), yb = 0;
    if (a.is) ya = rows(a.p.r, turned(a.d, xa)), xa = rows(a.p.r, xa);
    if (b.is) yb = rows(b.p.r, turned(b.d, xb)), xb = rows(b.p.r, xb);
    armA = xa + ya, armB = xb + yb;
    return (a.X - b.X) + (xa - xb) + ((a.u - b.u) + (ya - yb));
}
void turnBy(uint i, End e, float3 push, float3 twist, float part) {
    float3 l = back(e.p.r, twist);
    l += turned(-e.d, l);
    give(i, push * (e.b.im * part), l * of(e.b.ii) * (reachOf(i) * part));
}
uint easedAt(uint tie) { return G.jointN + G.tieN + 3 * tie; }
float3 easedBy(uint tie) { const uint o = easedAt(tie); return float3(asfloat(G.holds[o]), asfloat(G.holds[o + 1]), asfloat(G.holds[o + 2])); }
/// What a joint bears now, newtons, of what its ties pull with once they have eased; 0 of one that nothing breaks. Sa and Sb: how fast all its ties make either swing, squared.
float borne(Joint q, End a, End b, out float Sa, out float Sb) {
    const float3 way = of(q.way), apart = any(way != 0) ? rows(a.p.r, way + turned(a.d, way)) : float3(0);
    float all = 0;
    Sa = 0, Sb = 0;
    for (uint k = q.from; k < q.from + q.n; k++) {
        const Tie t = G.ties[k];
        Sa += t.Sa, Sb += t.Sb;
        if (!(q.most > 0)) continue;
        float3 armA, armB, pull = between(a, b, t, armA, armB);
        if (q.slack > 0) {
            const float l = length(pull);
            pull *= l > q.slack ? (l - q.slack) / l : 0;
        }
        if (q.eases > 0) {
            const float3 left = pull - q.eases * easedBy(k);
            pull = q.slack > 0 && dot(left, pull) <= 0 ? float3(0) : left;
        }
        float l = length(pull);
        const float s = dot(pull, apart);
        if (s < 0) l = sqrt(max(dot(pull, pull) - (1 - kPressed * kPressed) * s * s, 0));
        all += t.K * l;
    }
    return all;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void stiffHold(uint2 id2 : SV_DispatchThreadID) {
    const uint i = inRows(id2);
    if (i >= G.jointN || halted() || G.holds[i] != 0) return;
    const Joint q = G.joints[i];
    if (howOf(q.a) == 2 || (q.b != 0xFFFFFFFFu && howOf(q.b) == 2)) return;
    const End a = endOf(q.a), b = endOf(q.b);
    if (a.idle && b.idle) return;
    float Sa, Sb;
    float3 armA, armB;
    if (borne(q, a, b, Sa, Sb) > q.most && G.trying == 0 && !dbg(16)) {
        G.holds[i] = 1;
        if (a.loose) InterlockedMax(G.stirred[q.a], 1u);
        if (b.loose) InterlockedMax(G.stirred[q.b], 1u);
        return;
    }
    if (a.loose) InterlockedAdd(G.sums[13 * q.a + 12], int(min(Sa / kRate, 2.1e9 / max(G.among[q.a], 1))));
    if (b.loose) InterlockedAdd(G.sums[13 * q.b + 12], int(min(Sb / kRate, 2.1e9 / max(G.among[q.b], 1))));
    const float h = G.dt, w = sqrt(max(a.loose ? G.bodies[q.a].S : 0, Sa) + max(b.loose ? G.bodies[q.b].S : 0, Sb)), tau = dbg(8) ? 0 : 2 * kLoss / (w * (1 + 2 * kLoss * w * h));
    const bool rests = a.rests || b.rests;
    bool stirs = false;
    for (uint k = 0; k < q.n; k++) {
        const Tie t = G.ties[q.from + k];
        float3 off = between(a, b, t, armA, armB), v = a.v + cross(a.w, armA) - b.v - cross(b.w, armB);
        if (rests && dot(v, v) > kStir * kStir && (q.slack == 0 || length(off) > .9 * q.slack)) stirs = true;
        if (q.slack > 0) {
            const float l = length(off), more = l - q.slack;
            off = more > 0 ? off * (max(more + tau * dot(v, off) / l, 0) / l) : float3(0), v = 0;
        }
        if (q.eases > 0) {  // it stretches at once and gives way more as it is pulled on: what goes up and down on it comes to rest, as on a rope that rubs in itself
            float3 slow = easedBy(q.from + k);
            if (!rests) {
                const uint o = easedAt(q.from + k);
                slow += (off - slow) * min(h / kEases, 1);
                G.holds[o] = asuint(slow.x), G.holds[o + 1] = asuint(slow.y), G.holds[o + 2] = asuint(slow.z);
            }
            const float3 pulls = off - q.eases * slow;
            off = q.slack > 0 && dot(pulls, off) <= 0 ? float3(0) : pulls;  // a slack one never pushes
        }
        const float3 push = -t.K * (off + tau * v);
        const float all = length(push), was = asfloat(G.holds[G.jointN + q.from + k]);
        if (rests) {
            if (abs(all - was) * (a.rests ? a.b.im : b.b.im) > kLoad) stirs = true;
        } else G.holds[G.jointN + q.from + k] = asuint(all);
        const float more = all > was ? (all - was) / all : 0, ta = a.rests ? more : 1, tb = b.rests ? more : 1;  // as of a touch
        if (a.loose && ta > 0) turnBy(q.a, a, push, cross(armA, push), ta);
        if (b.loose && tb > 0) turnBy(q.b, b, -push, -cross(armB, push), tb);
    }
    if (stirs) InterlockedMax(G.stirred[a.rests ? q.a : q.b], 1u);
    if (q.slows > 0 && !rests) {
        const float3 rel = a.w - b.w;
        const float l = length(rel);
        if (l > 0) {
            const float3 along = rel / l, la = back(a.p.r, along), lb = back(b.p.r, along);
            const float light = dot(la * la, of(a.b.ii)) + dot(lb * lb, of(b.b.ii));
            const float3 twist = along * -(l / (light * h) * min(.2, q.slows * h));
            if (a.loose) turnBy(q.a, a, 0, twist, 1);
            if (b.loose) turnBy(q.b, b, 0, -twist, 1);
        }
    }
}
// As a period begins: how many pushes each body gets, and what to go back to.
[shader("compute")]
[numthreads(64, 1, 1)]
void stiffHoldBegin(uint2 id2 : SV_DispatchThreadID) {
    const uint i = inRows(id2);
    if (i >= G.holdN || halted()) return;
    G.held[i] = G.holds[i];
    if (i >= G.jointN || G.holds[i] != 0) return;
    const Joint q = G.joints[i];
    InterlockedAdd(G.among[q.a], q.n + 1);
    if (q.b != 0xFFFFFFFFu) InterlockedAdd(G.among[q.b], q.n + 1);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void stiffHoldBack(uint2 id2 : SV_DispatchThreadID) {
    const uint i = inRows(id2);
    if (i < G.holdN) G.holds[i] = G.held[i];
}
// What was tried broke nothing, as all of a thing's weight comes on it at once there. By now that is over: who hangs from a joint that bears less than it
// has to is taken for stirred, and so doesn't rest (stiffStay).
[shader("compute")]
[numthreads(64, 1, 1)]
void stiffHoldStay(uint2 id2 : SV_DispatchThreadID) {
    const uint i = inRows(id2);
    if (i >= G.jointN || !(G.joints[i].most > 0)) return;
    const Joint q = G.joints[i];
    if (howOf(q.a) == 2 || (q.b != 0xFFFFFFFFu && howOf(q.b) == 2)) return;
    float Sa, Sb;
    if (!(borne(q, endOf(q.a), endOf(q.b), Sa, Sb) > q.most)) return;
    InterlockedMax(G.stirred[q.a], 1u);
    if (q.b != 0xFFFFFFFFu) InterlockedMax(G.stirred[q.b], 1u);
}
