// Which bodies touch, and what that does. Once a period: whose boxes meet (stiffPairs), and which places of one come near the
// other's skin (stiffFind). In every small step: how deep each is in it, and how that pushes, rubs and rolls (stiffTouch).
#include "stiff_scene.slang"

// ---- Who comes near --------------------------------------------------------------------------------------------------

[shader("compute")]
[numthreads(64, 1, 1)]
void stiffPairs(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) {  // `which` 1: only how fast those are that may meet
    const uint i = gid.x;
    if (i >= G.bodyN || halted()) return;
    const float3 low = of(G.poses[i].low), high = of(G.poses[i].high);
    const bool loose = free(i);
    const uint n = min(G.bodyN, 1u << 20);
    for (uint j = i + 1 + l; j < n; j += 64) {
        const float3 lo = of(G.poses[j].low), hi = of(G.poses[j].high);
        if (any(lo > high) || any(low > hi) || (!loose && !free(j)) || holdTogether(i, j)) continue;
        if (P.which == 1) {
            InterlockedMax(G.near[i], asuint(G.poses[j].fast)), InterlockedMax(G.near[j], asuint(G.poses[i].fast));
            continue;
        }
        uint at;
        InterlockedAdd(G.count[0], 1u, at);
        if (at < G.maxPairs) G.pairs[2 * at] = i, G.pairs[2 * at + 1] = j;
    }
}
[shader("compute")]
[numthreads(1, 1, 1)]
void stiffArgs() {
    if (P.which == 2) {  // a period begins
        if (!halted()) G.count[LAST] = G.count[7];
        return;
    }
    const uint o = 4 * P.which, all = P.which == 0 ? G.count[0] : G.count[7], most = P.which == 0 ? G.maxPairs : G.maxHits;
    const bool stop = halted(), over = !stop && all > most;
    if (over) G.count[OVER] = P.at - 1;
    const uint groups = stop || over ? 0 : P.which == 0 ? 2 * all : (all + 63) / 64;
    G.turns[o] = min(groups, kAcross), G.turns[o + 1] = max((groups + kAcross - 1) / kAcross, 1), G.turns[o + 2] = 1;
    if (!stop) G.count[1 + P.which] = max(G.count[1 + P.which], all);
    if (P.which == 0 && !stop) G.count[7] = 0;
    else if (P.which == 1 && !stop) G.count[0] = 0;
}

/// Two sides a pair: the parts of the one against the skin of the other.
[shader("compute")]
[numthreads(64, 1, 1)]
void stiffFind(uint3 gid : SV_GroupID, uint l : SV_GroupIndex) {
    const uint n = gid.x + kAcross * gid.y;
    if (n >= 2 * min(G.count[0], G.maxPairs) || halted()) return;
    const uint ia = G.pairs[n / 2 * 2 + (n & 1)], ib = G.pairs[n / 2 * 2 + (n & 1 ^ 1)];
    const Shape a = shapeOf(G.body[ia]), b = shapeOf(G.body[ib]);
    if ((n & 1) != 0 && a.kind == 0 && b.kind == 0) return;  // two balls: once
    const Pose pa = G.poses[ia], pb = G.poses[ib];
    const float3 o = of(G.bodies[ia].X) - of(G.bodies[ib].X);
    const float go = pa.go + pb.go + .05 * a.soft;
    float3 way;
    for (uint k = l; k < min(a.partN, 65536); k += 64) {
        const Part p = partOf(a, k);
        const bool line = drawn(p);
        const float half = !line ? 0 : .5 * (p.bend > 0 ? p.bend : 1) * length(of(p.u)), m = go + p.r + (b.kind == 3 ? 2 * b.cell : 0);
        float s = .5;
        const float3 x = back(pb.r, o + rows(pa.r, placeOn(p, s)));
        if (any(x < of(b.from) - m - half) || any(x > of(b.till) + m + half)) continue;
        float best = farFrom(b, x, way);
        if (best > m + half) continue;
        if (line) {
            for (int j = 0; j < 5; j++) {
                const float t = j / 4.0, d = farFrom(b, back(pb.r, o + rows(pa.r, placeOn(p, t))), way);
                if (d < best) best = d, s = t;
            }
            if (best > m + half / 4) continue;
        }
        uint at;
        InterlockedAdd(G.count[7], 1u, at);
        if (at >= G.maxHits) continue;
        Touch t;
        t.a = ia, t.b = ib, t.part = k, t.s = s, t.held = -1, t.back = 0, t.was = 0, t.rub = to(0);
        t.over = 0, t.base = 0;
        list()[at] = t;
    }
}

// ---- What a touch remembers ------------------------------------------------------------------------------------------
// It goes from period to period by its names. Which slot it takes hangs on the order, what is found there doesn't.

uint slot(Touch t) {
    const uint k[3] = { t.a, t.b, t.part };
    uint h = 0x9E3779B9u;
    for (int j = 0; j < 3; j++) h ^= k[j], h ^= h >> 16, h *= 0x7FEB352Du, h ^= h >> 15, h *= 0x846CA68Bu, h ^= h >> 16;
    return h & (G.tableN - 1);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void stiffRemember(uint2 id2 : SV_DispatchThreadID) {
    const uint i = inRows(id2);
    if (i >= min(G.count[7], G.maxHits) || halted()) return;
    const Touch t = last()[i];
    if (t.held < 0) return;
    uint h = slot(t), old;
    for (int n = 0; n < 128; n++) {
        InterlockedCompareExchange(G.table[h], 0u, i + 1, old);
        if (old == 0) return;
        h = (h + 1) & (G.tableN - 1);
    }
    G.count[11] = 1;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void stiffRecall(uint2 id2 : SV_DispatchThreadID) {
    const uint i = inRows(id2);
    if (i >= min(G.count[7], G.maxHits) || halted()) return;
    const Touch t = list()[i];
    InterlockedAdd(G.among[t.a], 1), InterlockedAdd(G.among[t.b], 1);
    uint h = slot(t);
    for (int n = 0; n < 128; n++) {
        const uint j = G.table[h];
        if (j == 0) return;
        const Touch o = last()[j - 1];
        if (o.a == t.a && o.b == t.b && o.part == t.part) {
            list()[i] = o;
            return;
        }
        h = (h + 1) & (G.tableN - 1);
    }
}

// ---- What a touch does in a small step -------------------------------------------------------------------------------

static const float kGive = .1;           // of `soft`: the way in which the push grows e times as stiff
static const float kTurns = 4;          // how much more one may give way by turning than as a whole before that is so
static const float kGrip = .7;           // how stiffly it holds along the skin, of how it does across
static const float kPart = .1;            // metres a second at which two that were put into each other are parted
static const float kJust = .001;          // of `soft`: so much deeper than they came is no more than rounding
static const float kLift = 40;            // metres a second squared: what a touch may bear of itself while they part, so that what can't part stores next to nothing
static const float kShort = 1.5e-5;      // seconds: small steps down to here where what was put into another gives way
static const float kSettle = .01;        // seconds in which a knock, which gives back what the stuff does, becomes a lying on, which loses all it can

/// What is in the spring of a touch that is so deep, in kGive.
float within(float x) { return x < .02 ? .5 * x * x : exp(min(x, 20)) - 1 - x; }
/// How deep it is with a share of that.
float depthOf(float share, float x) {
    const float to = share * within(x);
    for (int k = 0; k < 8 && x > 1e-6; k++) x = max(x - (within(x) - to) / max(exp(min(x, 20)) - 1, 1e-6), 0);
    return x;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void stiffTouch(uint2 id2 : SV_DispatchThreadID) {
    const uint i = inRows(id2);
    if (i >= min(G.count[7], G.maxHits) || halted()) return;
    Touch t = list()[i];
    Motion a = G.bodies[t.a], b = G.bodies[t.b];
    const bool fa = free(t.a), fb = free(t.b), ra = fa && a.quiet >= kRest, rb = fb && b.quiet >= kRest;
    const bool idleA = ra || (!fa && all(of(a.v) == 0) && all(of(a.w) == 0)), idleB = rb || (!fb && all(of(b.v) == 0) && all(of(b.w) == 0));
    if (idleA && idleB) return;
    const float before = max(max(a.step, b.step), G.dt), lastA = caughtUp(a), lastB = caughtUp(b);
    Body ba = G.body[t.a], bb = G.body[t.b];
    if (!fa) ba.im = 0, ba.ii = to(0);
    if (!fb) bb.im = 0, bb.ii = to(0);
    const Shape sa = shapeOf(ba), sb = shapeOf(bb);
    const Pose pa = G.poses[t.a], pb = G.poses[t.b];
    const Part p = partOf(sa, t.part);
    const float3 X = of(a.X) - of(b.X), u = of(a.u) - of(b.u), da = of(a.d), db = of(b.d);
    // Where the part's middle is, from a's middle and in b's space.
    float3 own, arm, q, g;
#define LOOK(S)                                                                                       \
    own = placeOn(p, S), arm = rows(pa.r, own) + rows(pa.r, turned(da, own));                         \
    q = back(pb.r, X + rows(pa.r, own)) + back(pb.r, u + rows(pa.r, turned(da, own))), q += turned(-db, q);
    LOOK(t.s)
    float far = farFrom(sb, q, g);
    if (drawn(p)) {  // it goes to where on it is nearest
        float s = t.s;
        if (p.bend > 0) {
            // As if the skin were flat there, and as if it were a point: whichever is nearer.
            const float3 y = back(pb.r, X + rows(pa.r, of(p.c))) + back(pb.r, u + rows(pa.r, turned(da, of(p.c)))), c = y + turned(-db, y);
            float3 U = back(pb.r, rows(pa.r, of(p.u) + turned(da, of(p.u)))), W = back(pb.r, rows(pa.r, of(p.v) + turned(da, of(p.v))));
            U += turned(-db, U), W += turned(-db, W);
            const float3 near = q - g * far - c, g0 = g;
            for (int k = 0; k < 2; k++) {
                const float3 to0 = k == 0 ? -g0 : near;
                const float x = dot(to0, U), z = dot(to0, W);
                if (x * x + z * z < 1e-12 * dot(to0, to0) * dot(U, U)) continue;
                float turn = atan2(z, x) - .5 * p.bend;
                turn -= 6.283185307 * round(turn / 6.283185307);
                const float s1 = saturate(turn / p.bend + .5);
                LOOK(s1)
                float3 g1;
                const float far1 = farFrom(sb, q, g1);
                if (far1 < far - 1e-6 * p.r) far = far1, g = g1, s = s1;
            }
            LOOK(s)
        } else {
            float3 e = back(pb.r, rows(pa.r, of(p.u) + turned(da, of(p.u))));
            e += turned(-db, e);
            const float s1 = saturate(t.s - abs(far) * dot(g, e) / dot(e, e));
            if (abs(s1 - t.s) * length(e) > 1e-3 * sa.soft) {
                s = s1;
                LOOK(s)
                far = farFrom(sb, q, g);
            }
        }
        t.s = s;
    }
#undef LOOK
    const float r = sa.soft;
    const float deep = p.r - far;
    const float3 own1 = g + turned(db, g), n = rows(pb.r, own1), ca = arm - n * (far + .5 * clamp(deep, 0, r)), cb = ca + X + u;
    const float3 wa = of(a.w) + turned(da, of(a.w)), wb = of(b.w) + turned(db, of(b.w));
    const float3 v = of(a.v) + cross(rows(pa.r, wa), ca) - of(b.v) - cross(rows(pb.r, wb), cb);
    const float vn = dot(v, n), h = G.dt;
    // What gives way by turning, a splinter by its end, is pushed the less stiffly: it would swing many times as fast as what gives way as a whole.
    const float ya = yields(ba, pa.r, da, ca, n), yb = yields(bb, pb.r, db, cb, n), full = p.much / max(ba.im + bb.im, (ya + yb) / kTurns) * kBase, low = .25 / (h * h);
    // They push from as deep on as they were when they began to touch, for the way to there cost them nothing: one that comes fast is some way in
    // after a single step, and what joined two may break where they reach into each other at hundreds of places, which would all throw at once.
    // That depth is let be less and less while they bear next to nothing by it, and so they part slowly. Those that were put there show by being
    // deeper than they came in their last small step, which was a longer one where this is tried again in shorter ones.
    const bool fresh = t.held < 0;
    const float came = -vn * before;
    if (fresh) t.over = deep > kJust * r + 1.5 * max(came, 0) + .1 * length(v) * before ? deep : -max(deep, 0);
    const bool put = t.over > 0;
    float from = min(abs(t.over), max(deep, 0));
    if (!fresh) {
        const float bears = kLift / ((put ? full * min(low / max(max(a.into, b.into), low), 1) : full) * (ya + yb));
        from = max(from - min(kPart * h, max(bears - (deep - from), 0)), 0);
        from = max(from, min(from + max(came - kGive * r, 0), deep));  // nor does it cost them what is more than that in one step
    }
    t.over = put ? from : -from;
    const bool into = t.over > 0, meets = into || (fresh && deep > 0 && vn < 0);  // at first they are no deeper than that
    float d = deep - from;
    // One that would be through a wall in a step: shorter ones.
    if (G.most == 0 && -vn * h > .35 * r && d - vn * h > 0) InterlockedMin(G.count[HARD], P.at);
    if (d < -.05 * r) {
        if (t.held >= 0 || t.was != 0 || drawn(p)) {
            if ((ra || rb) && t.was * (ra ? ba.im : bb.im) > kLoad) InterlockedMax(G.stirred[ra ? t.a : t.b], 1u);
            t.held = -1, t.was = 0, t.rub = to(0), list()[i] = t;
        }
        return;
    }
    // The push grows with its own size, so that a load of any weight stands; it hangs on where things are and on nothing else.
    float depth = d / r, soft = exp(min(max(depth, 0) / kGive, 20));
    // Those that were put into each other may be hundreds at once. They push the softer the more they are, so that no steps get shorter by
    // them unless they give way under a load, and then not beyond kShort: pieces that lie in each other at many places can't be parted by pushing harder; how many is known a step later, and in their first one they do nothing.
    const float own_a = full * soft * ya * (1 + kGrip), own_b = full * soft * yb * (1 + kGrip), Ta = max(a.into, own_a), Tb = max(b.into, own_b);
    const float base = full * (into ? min(low / max(fa ? Ta : 0, fb ? Tb : 0), 1) : 1);
    if (into) {  // as others part they get stiffer, and what is in their spring gets no more by that
        if (depth > 0 && t.base > 0 && base > t.base) depth = depthOf(t.base / base, depth / kGive) * kGive, d = depth * r, t.over = max(deep - d, 1e-30), soft = exp(min(depth / kGive, 20));
        t.base = base;
        if (depth > .4 && base < full && h > kShort) InterlockedMin(G.count[HARD], P.at);
    }
    const float K = base * soft, Sa = K * ya * (1 + kGrip), Sb = K * yb * (1 + kGrip);
    if ((ra || rb) && dot(v, v) > kStir * kStir) InterlockedMax(G.stirred[ra ? t.a : t.b], 1u);
    if (d <= 0 && !meets) {
        if (t.held >= 0 || t.was != 0 || drawn(p)) t.held = -1, t.was = 0, t.rub = to(0), list()[i] = t;
        return;
    }
    if (fa && !(into && fresh)) InterlockedAdd(G.sums[kSums * t.a + 12], int(min(Sa / kRate, 2.1e9 / max(G.among[t.a], 1))));
    if (fb && !(into && fresh)) InterlockedAdd(G.sums[kSums * t.b + 12], int(min(Sb / kRate, 2.1e9 / max(G.among[t.b], 1))));
    if (into && fa) InterlockedAdd(G.sums[kSums * t.a + 13], int(min(own_a / kRate, 2.1e9 / max(G.among[t.a], 1))));
    if (into && fb) InterlockedAdd(G.sums[kSums * t.b + 13], int(min(own_b / kRate, 2.1e9 / max(G.among[t.b], 1))));
    if (P.last != 0 && depth > .2) InterlockedMax(G.count[DEEP], asuint(depth));
    if (P.last != 0) InterlockedAdd(G.count[NEAR], 1u);
    // A knock: as they turn round their spring keeps the share of what is in it which leaves the stuff's share of the speed, however many
    // places meet at once and wherever they lie: they push from deeper on from then. What lies on something loses all it can, as does what is put down.
    if (fresh) {
        const float knocks = saturate((-vn - .05) / .2), e = max(ba.bounce, bb.bounce) * knocks;
        t.held = knocks > 0 && !into ? 0 : 1, t.back = 2 + max(e * e, .004), t.rub = to(0);
    }
    t.held = min(t.held + h / kSettle, 1);
    const float lies = t.held * t.held, S = max(a.S, into ? min(Ta, low) : Sa) + max(b.S, into ? min(Tb, low) : Sb), w = sqrt(S), tau = fresh ? 0 : 2 * kLoss / (w * (1 + 2 * kLoss * w * h));  // only what is lost knows of the step's length; and how much is right hangs on how stiffly all that touch push, which is known a step later
    float f = base * r * kGive * (soft - 1), loses = lies;
    if (t.back < 2 && vn < -.05) t.back += 2;  // pushed in anew
    if (t.back >= 2) {  // they turn round once it has taken their speed, which may be within the step
        // By itself, or by all that pushes the two, which is known of the last step.
        const float3 gain = (of(a.gain) + cross(rows(pa.r, of(a.twirl)), ca)) * lastA - (of(b.gain) + cross(rows(pb.r, of(b.twirl)), cb)) * lastB;
        const float turns = vn < 0 ? -vn / max(f * (ya * lastA + yb * lastB), dot(gain, n)) : 0;
        if (turns < 1) {
            t.back -= 2;
            const float keeps = lerp(t.back, 1, lies), away = keeps < 1 ? (depth - depthOf(keeps, depth / kGive) * kGive) * r : 0;
            f *= lerp(keeps, 1, turns), t.over += into ? away : -away;
        }
    } else {
        loses = max(lies, t.held * (1 - sqrt(t.back)));
    }
    f = max(0, f - K * tau * loses * vn);
    if (into && fresh) f = 0;
    // It rubs: a spring from where it took hold, and past the friction's limit that goes along.
    const float3 vt = v - n * vn;
    float3 rub = back(pb.r, vt);
    rub = of(t.rub) + (rub + turned(-db, rub)) * h, rub -= g * dot(rub, g);
    const float3 off = rows(pb.r, rub + turned(db, rub)), drag0 = off * (K * kGrip) + vt * (K * kGrip * tau);
    const float most = sqrt(ba.mu * bb.mu) * f, much = length(drag0);
    float3 drag = drag0;
    if (much > most) drag *= most / much, rub *= most / much;
    t.rub = to(rub);
    // It rolls and turns on the spot less and less.
    float3 twist = 0;
    const float roll = ba.roll + bb.roll;
    if (roll > 0) {
        const float3 rel = rows(pa.r, wa) - rows(pb.r, wb);
        const float l = length(rel);
        if (l > 0) {
            const float3 way = rel / l;
            float3 la = back(pa.r, way), lb = back(pb.r, way);
            const float light = dot(la * la, of(ba.ii)) + dot(lb * lb, of(bb.ii));
            twist = way * -min(l / (light * h) * min(.5, K * (ya + yb) / S), roll * f);
        }
    }
    const float3 push = n * f - drag;
    const float all = length(push);
    if (ra || rb) {
        if (abs(all - t.was) * (ra ? ba.im : bb.im) > kLoad) InterlockedMax(G.stirred[ra ? t.a : t.b], 1u);
    } else t.was = all;
    list()[i] = t;
    // One that rests takes what is more than it bore, and has it if that wakes it.
    const float more = all > t.was ? (all - t.was) / all : 0, ta = ra ? more : 1, tb = rb ? more : 1;
    if (fa && ta > 0) {
        float3 l = back(pa.r, cross(ca, push) + twist);
        l += turned(-da, l);
        give(t.a, push * (ba.im * ta), l * of(ba.ii) * (sa.reach * ta));
    }
    if (fb && tb > 0) {
        float3 l = back(pb.r, cross(cb, push) + twist);
        l += turned(-db, l);
        give(t.b, -push * (bb.im * tb), -l * of(bb.ii) * (sb.reach * tb));
    }
}
