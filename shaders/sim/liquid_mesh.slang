// What is drawn of a liquid: a closed mesh with faces of its own. A point in each cube of eight of the surface's places through which it goes,
// and four sides' worth of faces about each line between two places of which one lies in it. It reaches a hair into what it touches, so that no
// air shows between water and its glass, and where it ends at a wall its points lie on that edge. A drop that flies alone is a ball of its own.
//
// It reads `work`, the surface with a skin about what flies in crowds, and writes over the half that was.
#include "liquid_scene.slang"

float* shape() { return phi(1); }      // below 0: in the liquid
uint* masks() { return G.known1; }     // 16 words a brick: through which cubes the surface goes, each known by its lowest place
uint* counts() { return G.known0; }    // 4 a brick: points, faces by twos, lone drops; then what is before them all
uint* lone() { return G.key; }
float hair() { return .1 * G.h; }
static const uint kBall = 18, kBallFaces = 32;

/// The longest way of what lies about a middle, by its six sums of products: x x, y y, z z, x y, x z, y z. Returned is how much it is a line: 1 one, 0 a sheet or a ball.
float longest(float c[6], out float3 e) {
    const float3 X = float3(c[0], c[3], c[4]), Y = float3(c[3], c[1], c[5]), Z = float3(c[4], c[5], c[2]);
    e = c[0] >= c[1] && c[0] >= c[2] ? X : c[1] >= c[2] ? Y : Z;
    for (int k = 0; k < 12; k++) {
        const float l = length(e);
        if (!(l > 1e-12)) { e = float3(0, 0, 1); return 0; }
        e /= l;
        e = float3(dot(X, e), dot(Y, e), dot(Z, e));
    }
    const float l = length(e);
    if (!(l > 1e-12)) { e = float3(0, 0, 1); return 0; }
    e /= l;
    return saturate((1.7 - (c[0] + c[1] + c[2] - l) / l - 1) / .4);
}
/// Which particles fly alone: too small for the surface's places, and too few to have a skin together. And where those that fly together are
/// drawn, into the other half of the particles, with `free` over 0 for each that is drawn so: nearer to the middle of those about them, so that a sheet of them is one sheet and no rubble; and
/// where they are a line, each as a piece of it (`c`: from it to both of its ends, and how much it is one), half the way to the next, so that a thread is one thread and no beads.
/// P.a 1: for the surface that is kept, of what is thick alone: what is a thread, or may be one by how little is about it.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqLone(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint i = inRows(gid.xy) * 64 + li;
    if (i >= G.particles) return;
    Particle p = parts(0)[i];
    if (G.heap != 0) p.free = 1, p.c[0] = .5, p.c[1] = 0;  // the surface of what keeps its shape is that of its particles, wherever they are
    lone()[i] = 0, parts(1)[i].x = p.x, parts(1)[i].free = p.free;
    for (uint k = 0; k < 7; k++) parts(1)[i].c[k] = 0;
    const float3 x = of(p.x);
    // A thread that is liquid may still be thinner than the surface's places can show.
    const bool within = p.free < .01;
    if (within && (!ropes() || at(0, 3, x, nearOf(0, x), G.steps, 3 * G.h) < -.45 * G.h)) return;
    const float R = 1.5 * G.h, L = (ropes() ? 2.5 : 1.5) * G.h;  // a thread of honey holds together further
    const uint mask = nearOf(0, x), w = G.steps;
    const float wall_ = wallFar(mask, w, x);
    if (P.a != 0 && wall_ > 3.5 * G.h) {  // beside a wall those behind it aren't about it, and the count wouldn't know
        const int3 c0 = int3(floor(x / G.h));
        const uint q0 = min(slotAt(0, 0, c0 >> 2), G.flows - 1);
        uint beside = 0;
        for (int k = 0; k < 27; k++) {
            const int3 c = c0 + int3(k % 3, k / 3 % 3, k / 9) - 1 - place(bricks(0)[q0]) * 4;
            const uint q = beside4(q0, c);
            if (q < G.flows) beside += G.first[q * 64 + in4(c) + 1] - G.first[q * 64 + in4(c)];
        }
        if (float(beside) > 12 * G.ppc) return;
    }
    const int3 lo = int3(floor((x - L) / G.h)), wide = int3(floor((x + L) / G.h)) - lo + 1;
    const uint slot = min(slotAt(0, 0, int3(floor(x / (4 * G.h)))), G.flows - 1), cells = wide.x * wide.y * wide.z;
    const int3 base = place(bricks(0)[slot]) * 4;
    const bool wall = wall_ < L;
    int n = -1, many = -1, mass = 0, all = 0;
    int3 lean = 0, middle = 0, squares = 0, mixed_ = 0;
    [loop] for (uint k = 0; k < cells; k++) {
        const int3 c = lo + int3(k % wide.x, k / wide.x % wide.y, k / (wide.x * wide.y));
        const uint q = beside4(slot, c - base);
        if (q >= G.flows) continue;
        const uint e = q * 64 + in4(c);
        [loop] for (uint j = G.first[e]; j < min(G.first[e + 1], G.particles); j++) {
            const float3 y = of(parts(0)[j].x), d = (y - x) / R, o = (y - x) / L;
            const float g = dot(d, d), far = dot(o, o);
            if (far >= 1 || (wall && parted(mask, w, x, y))) continue;
            const float f = (1 - far) * 65536;
            all += int(f), middle += int3(round(o * f)), squares += int3(round(o * o * f)), mixed_ += int3(round(float3(o.x * o.y, o.x * o.z, o.y * o.z) * f));
            if (g >= 1) continue;
            const float m = (1 - g) * (1 - g) * 65536;
            if (g < .2844444) n++;
            many++, mass += int(m), lean += int3(round(d * m));
        }
    }
    // Seven others lie about one of a whole layer: where a heap runs out on the ground and has fewer it is no skin any more but strewn grains.
    if (p.free >= .99 && n < (G.heap != 0 && wall ? 5 : 3) && !ropes()) { lone()[i] = 1; return; }
    // Along the line that they lie in, how far the next is on either side.
    const float3 mid = float3(middle) / float(max(all, 1)), sq = float3(squares) / float(max(all, 1)) - mid * mid, mx = float3(mixed_) / float(max(all, 1)) - float3(mid.x * mid.y, mid.x * mid.z, mid.y * mid.z);
    const float c6[6] = { sq.x, sq.y, sq.z, mx.x, mx.y, mx.z };
    float3 way;
    const float line = longest(c6, way);
    float up = L, down = L;
    if (line > 0)
        [loop] for (uint k = 0; k < cells; k++) {
            const int3 c = lo + int3(k % wide.x, k / wide.x % wide.y, k / (wide.x * wide.y));
            const uint q = beside4(slot, c - base);
            if (q >= G.flows) continue;
            const uint e = q * 64 + in4(c);
            [loop] for (uint j = G.first[e]; j < min(G.first[e + 1], G.particles); j++) {
                const float3 y = of(parts(0)[j].x), d = y - x;
                const float t = dot(d, way);
                if (j == i || length(d - way * t) > .7 * abs(t) || (wall && parted(mask, w, x, y))) continue;
                if (t > 0) up = min(up, t); else down = min(down, -t);
            }
        }
    if (p.free >= .99 && n < 3 && up >= L && down >= L) { lone()[i] = 1; return; }
    if (within) {
        if (line <= 0) return;
        parts(1)[i].free = line;
        InterlockedAdd(G.tally[slot], 1);
    }
    parts(1)[i].c[6] = line;
    const float3 ends = way * line;
    const float a = -.5 * down * saturate(5 * (1 - down / L)), b = .5 * up * saturate(5 * (1 - up / L));
    float3 by = float3(lean) / float(max(mass, 1)) * R * (.9 * max(p.free, line) * (ropes() ? saturate(many / 6.) : saturate((many - 4) / 12.)));
    by *= min(1, .5 * G.h / max(length(by), 1e-9));
    float3 y = x + by;
    if (wall) {
        y = outside(mask, w, y);
        if (parted(mask, w, x, y)) y = x;
    }
    parts(1)[i].x = to(y);
    for (uint k = 0; k < 3; k++) parts(1)[i].c[k] = ends[k] * a, parts(1)[i].c[3 + k] = ends[k] * b;
}

// ---- Of a part of a sea: what is thin ------------------------------------------------------------------------------------
// Water that has been thrown up is clear, and a sea is as dark as it is deep. So it is drawn as two bodies: `work` with what is thin sunk away, crowns, jets,
// drops, which is as opaque as the sea's sheet; and the surface itself where that has sunk, which is seen through. Where both are one the first is drawn alone, so
// that a jet rises clear out of dark water and nothing shows where the one ends. Thin is what has little water about it: `push` holds, 64 a brick and twice,
// what share of all about each cell is water, 1 all of it: by a bell that reaches sixteen cells to each side, so that a sheet five cells thick, a hand's breadth beside a crate,
// is as clear as its rim.

/// P.a 0: of each cell by itself. 1, 2, 3: with those along z, x, y, out of one half into the other, up and down first: there is no room for what a bell brings
/// into bricks that are not there, and over a level sheet these are at all places the same.
static const int kAbout = 16;  // cells from its middle to where the bell ends
[shader("compute")]
[numthreads(64, 1, 1)]
void lqThin(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    const int3 c = un4(li);
    float v = 0;
    if (P.a == 0)
        for (int i = 0; i < 8; i++) {
            const uint k = slot * 512 + in8(2 * c + corner(i));
            v += .125 * (G.solid[k] < 0 ? 1 : saturate(.5 - 2 * G.work[k] / G.h));
        }
    else {
        const uint a = P.a == 1 ? 2 : P.a == 2 ? 0 : 1, half_ = 64 * ((P.a - 1) & 1);
        const int3 at_ = place(bricks(0)[slot]) * 4 + c;
        float all = 0;
        [loop] for (int d = 1 - kAbout; d < kAbout; d++) {
            int3 o = at_;
            o[a] += d;
            if (a < 2) o[a] = clamp(o[a], G.box0[a], max(G.box1[a] - 1, G.box0[a]));  // beside its box the sea goes on as it is at its sides
            const float r = 1 - float(d * d) / float(kAbout * kAbout), w = r * r * r;
            const uint s = slotAt(0, 0, o >> 2);
            v += w * (o.z < G.box0[2] ? 1 : s < G.flows ? float(G.push[s * 192 + half_ + in4(o & 3)]) / 65536 : 0), all += w;
        }
        v /= all;
    }
    G.push[slot * 192 + 64 * (P.a & 1) + li] = int(round(v * 65536));
}
/// How far a place of the surface sinks, metres: over a cell and more where it is thin, and else not at all, or the two bodies would show by turns where they
/// are all but one.
float sunkAt(uint slot, int3 c) {
    const float3 q = .5 * float3(c) - .25, f = q - floor(q);
    const int3 n = int3(floor(q));
    float v = 0;
    for (int i = 0; i < 8; i++) {
        const uint s = beside4(slot, n + corner(i));
        v += share(corner(i), f) * (s < G.flows ? float(G.push[s * 192 + 64 + in4(n + corner(i))]) / 65536 : 0);
    }
    return v < .41 ? 6 * G.h * smoothstep(.47, .3, v) : 0;
}
[shader("compute")]
[numthreads(4, 4, 4)]
void lqSink(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    uint slot;
    int3 c;
    if (anEighth(gid.xy, l, slot, c)) G.work[slot * 512 + in8(c)] += sunkAt(slot, c);
}

/// The liquid's shape at the surface's places: in its surface, and no further into a wall than a hair. At the rim of all bricks there is none, so
/// that what is drawn is closed.
[shader("compute")]
[numthreads(4, 4, 4)]
void lqShape(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    uint slot;
    int3 c;
    if (!anEighth(gid.xy, l, slot, c)) return;
    const uint k = slot * 512 + in8(c);
    float v = max(G.work[k], -(G.solid[k] + hair()));
    if (v < 0 && (any(c == 0) || any(c == 7))) {
        const int3 n = place(bricks(0)[slot]) * 8 + c;
        for (int i = 0; i < 8; i++) if (slotAt(0, 0, (n + 2 * corner(i) - 1) >> 3) >= G.flows) v = G.h;
    }
    shape()[k] = v;
}

uint beside8(uint slot, int3 c) {
    const int3 o = int3(c.x < 0 ? -1 : c.x > 7 ? 1 : 0, c.y < 0 ? -1 : c.y > 7 ? 1 : 0, c.z < 0 ? -1 : c.z > 7 ? 1 : 0) + 1;
    return bricks(0)[min(slot, G.pool - 1)].nb[o.x + 3 * o.y + 9 * o.z];
}
float shapeAt(uint slot, int3 c) { const uint s = beside8(slot, c); return s < G.flows ? shape()[s * 512 + in8(c)] : G.h; }

groupshared uint gIn[27], gThin[27];  // of the 9 x 9 x 9 places which are in it, a bit each; and which are where a sea's water is thin
groupshared uint gMask[16], gQuads, gOf[512];  // two places a thread, so that a group is no more than 256
bool isIn(int3 c) { const int i = c.x + 9 * (c.y + 9 * c.z); return (gIn[i >> 5] >> (i & 31) & 1) != 0; }
void readIn(uint slot, uint li) {
    if (li < 27) gIn[li] = 0, gThin[li] = 0;
    GroupMemoryBarrierWithGroupSync();
    for (uint i = li; i < 729; i += 256) {
        const int3 c = int3(i % 9, i / 9 % 9, i / 81);
        if (shapeAt(slot, c) < 0) InterlockedOr(gIn[i >> 5], 1u << (i & 31));
        if (P.a == 1 && sunkAt(slot, c) > 0) InterlockedOr(gThin[i >> 5], 1u << (i & 31));
    }
    GroupMemoryBarrierWithGroupSync();
}
bool drawnAt(uint slot, int3 c) {  // a part of a sea ends where the sea's own sheet goes on
    if (G.seas == 0) return true;
    const int3 n = (place(bricks(0)[slot]) * 8 + c) >> 1;
    return all(n.xy >= int2(G.seen0[0], G.seen0[1])) && all(n.xy < int2(G.seen1[0], G.seen1[1])) && n.z >= G.box0[2];
}
/// Whether faces are drawn about the lines from a place: P.a 1, of what is thin alone.
bool facesAt(uint slot, int3 c) {
    const int i = c.x + 9 * (c.y + 9 * c.z);
    return drawnAt(slot, c) && (P.a != 1 || (gThin[i >> 5] >> (i & 31) & 1) != 0);
}
int quadsAt(uint slot, int3 c) {
    if (!facesAt(slot, c)) return 0;
    const bool me = isIn(c);
    int n = 0;
    for (int a = 0; a < 3; a++) { int3 e = c; e[a]++; n += isIn(e) != me ? 1 : 0; }
    return n;
}
/// Whether a face has its corner in a cube.
bool usedAt(uint slot, int3 c) {
    for (int a = 0; a < 3; a++)
        for (int i = 0; i < 4; i++) {
            int3 p = c;
            p[(a + 1) % 3] += i & 1, p[(a + 2) % 3] += i >> 1;
            int3 e = p;
            e[a]++;
            if (isIn(p) != isIn(e) && facesAt(slot, p)) return true;
        }
    return false;
}
/// How many points and faces each brick has, and lone drops. P.a, of a part of a sea: 0 what is sunk, 1 what is thin, with the drops.
[shader("compute")]
[numthreads(8, 8, 4)]
void lqCount(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    if (li < 16) gMask[li] = 0;
    if (li == 0) gQuads = 0;
    readIn(slot, li);
    for (int half = 0; half < 2; half++) {
        const int3 c = int3(l) + int3(0, 0, 4 * half);
        int in_ = 0;
        for (int i = 0; i < 8; i++) in_ += isIn(c + corner(i)) ? 1 : 0;
        if (in_ != 0 && in_ != 8 && (G.seas == 0 || usedAt(slot, c))) InterlockedOr(gMask[in8(c) >> 5], 1u << (in8(c) & 31));
        const int q = quadsAt(slot, c);
        if (q != 0) InterlockedAdd(gQuads, uint(q));
    }
    GroupMemoryBarrierWithGroupSync();
    if (li < 16) masks()[slot * 16 + li] = gMask[li];
    if (li != 0) return;
    uint n = 0, m = 0;
    for (uint i = 0; i < 16; i++) n += countbits(gMask[i]);
    for (uint i = G.first[slot * 64]; i < min(G.first[slot * 64 + 64], G.particles); i++) m += G.seas == 0 || P.a == 1 ? lone()[i] : 0;
    counts()[slot * 4] = n, counts()[slot * 4 + 1] = gQuads, counts()[slot * 4 + 2] = m, counts()[slot * 4 + 3] = 0;
}
uint pointOf(uint slot, uint cube) {
    uint n = counts()[slot * 4];
    for (uint i = 0; i < cube >> 5; i++) n += countbits(masks()[slot * 16 + i]);
    return n + countbits(masks()[slot * 16 + (cube >> 5)] & ((1u << (cube & 31)) - 1));
}
Eight moved(Eight e, float3 f) { e.f = f; for (int i = 0; i < 8; i++) e.w[i] = share(corner(i), f); return e; }

/// How fast the liquid is about a place: its particles' mean.
float3 goes(float3 x) {
    const int3 c0 = int3(floor(x / G.h - .5));
    float3 v = 0;
    float w = 0;
    int3 sum = 0;
    int all = 0;
    for (int i = 0; i < 64; i++) {
        const int3 c = c0 + int3(i & 3, i >> 2 & 3, i >> 4) - 1;
        const uint q = slotAt(0, 0, c >> 2);
        if (q >= G.flows) continue;
        const uint e = q * 64 + in4(c);
        for (uint j = G.first[e]; j < min(G.first[e + 1], G.particles); j++) {
            const float3 d = of(parts(0)[j].x) - x;
            const float g = 1 - dot(d, d) / (2.25 * G.h * G.h);
            if (g <= 0) continue;
            const float s = g * g * g;
            sum += int3(round(clamp(of(parts(0)[j].v) * G.toInt, -1048576, 1048576) * s * .125)), all += int(round(s * 131072));
        }
    }
    return all > 0 ? float3(sum) / float(all) * G.toSpeed : 0;
}
/// Where the pattern of the grains about a place lies there: they are asked for how far they came, and the mean of that is told from one of them on, which is
/// always the same one, so that whole numbers have room for the rest.
int fromSooner(uint i, uint j) {  // below 0: i's; 0: they lie alike
    [ForceUnroll] for (int k = 0; k < 3; k++) {
        const uint a = asuint(grains(0)[i].from[k]), b = asuint(grains(0)[j].from[k]);
        if (a != b) return a < b ? -1 : 1;
    }
    return 0;
}
bool sooner(uint i, uint j) {
    const uint a = asuint(grains(0)[i].name), b = asuint(grains(0)[j].name);
    if (a != b) return a < b;
    const float3 x = of(parts(0)[i].x), y = of(parts(0)[j].x);
    if (any(x != y)) return x.x != y.x ? x.x < y.x : x.y != y.y ? x.y < y.y : x.z < y.z;
    return fromSooner(i, j) < 0;
}
float3 cameBy(uint i) { const Grain g = grains(0)[i]; return float3(g.from[0], g.from[1], g.from[2]) - of(parts(0)[i].x); }
float3 cameFrom(float3 x) {
    const int3 c0 = int3(floor(x / G.h - .5));
    uint one = NONE;
    int3 sum = 0;
    int all = 0;
    float3 base = 0;
    float most = 0;  // how far any of them lies from that one
    [ForceUnroll] for (uint turn = 0; turn < 3; turn++) {
        for (int i = 0; i < 64; i++) {
            const int3 c = c0 + int3(i & 3, i >> 2 & 3, i >> 4) - 1;
            const uint q = slotAt(0, 0, c >> 2);
            if (q >= G.flows) continue;
            const uint e = q * 64 + in4(c);
            for (uint j = G.first[e]; j < min(G.first[e + 1], G.particles); j++) {
                const float3 d = of(parts(0)[j].x) - x;
                const float g = 1 - dot(d, d) / (2.25 * G.h * G.h);
                if (g <= 0) continue;
                if (turn == 0) { if (one == NONE || sooner(j, one)) one = j; continue; }
                const float3 off = cameBy(j) - base;
                if (turn == 1) { most = max(most, max(abs(off.x), max(abs(off.y), abs(off.z)))); continue; }
                const float s = g * g * g * 131072;
                sum += int3(round(off / most * s)), all += int(round(s));
            }
        }
        if (one == NONE) return x;
        if (turn == 0) base = cameBy(one);
        if (turn == 1 && !(most > 0)) return x + base;
    }
    return x + base + (all > 0 ? float3(sum) / float(all) * most : 0);
}
/// The points.
[shader("compute")]
[numthreads(4, 4, 4)]
void lqPoints(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID) {
    uint slot;
    int3 c;
    if (!anEighth(gid.xy, l, slot, c)) return;
    const uint cube = in8(c);
    if ((masks()[slot * 16 + (cube >> 5)] >> (cube & 31) & 1) == 0) return;
    const Brick b = bricks(0)[slot];
    const int3 n0 = place(b) * 8 + c;
    const float e = .5 * G.h;
    float v[8];
    float3 inner = 0, x = 0;
    int in_ = 0, cuts = 0;
    bool open = false, wall = false;
    for (int i = 0; i < 8; i++) {
        v[i] = shapeAt(slot, c + corner(i));
        if (v[i] < 0) { inner += float3(corner(i)), in_++; continue; }
        const uint s = beside8(slot, c + corner(i));
        const uint k = s * 512 + in8(c + corner(i));
        if (s < G.flows && -(G.solid[k] + hair()) > G.work[k]) wall = true; else open = true;
    }
    for (int i = 0; i < 8; i++)
        for (int a = 0; a < 3; a++) {
            const int j = i | 1 << a;
            if (j == i || (v[i] < 0) == (v[j] < 0)) continue;
            x += lerp(float3(corner(i)), float3(corner(j)), saturate(v[i] / (v[i] - v[j]))), cuts++;
        }
    x /= max(cuts, 1), inner = lerp(inner / max(in_, 1), .5, .01);
    // Where it is seen from: a place in the liquid. What a wall parts from that isn't asked.
    const float3 low = placeOf(3, n0);
    const uint mask = b.near;
    Eight about_ = about(0, 5, low + inner * e, mask, G.steps);
    float3 y = low + x * e;
    if (mask != 0) {
        // Places without liquid that it doesn't see are no air of its own: a wall is on the way to them, thinner maybe than from place to place.
        bool behind = false;
        open = about_.seen == 0;
        for (int i = 0; i < 8; i++)
            if (v[i] >= 0) {
                if ((about_.seen >> i & 1) == 0) behind = true;
                else if (about_.v[i] >= 0) open = true;
            }
        const float3 from = outside(mask, G.steps, low + inner * e);
        float3 way = y - from;
        float len = length(way);
        if (behind && len > 1e-6) way *= 2 * e / len, len = 2 * e;
        float g = 0;
        [loop] for (int i = 0; i < 24 && g < len; i++) {
            const float d = wallFar(mask, G.steps, from + way * (g / len));
            if (d < 1e-3 * G.h) { wall = true, y = from + way * (g / len); break; }
            g += d;
        }
    }
    if (!open && !wall) open = true;
    [loop] for (int turn = 0; turn < 4; turn++) {
        if (wall) y += wayOut(mask, G.steps, y) * (-hair() - wallFar(mask, G.steps, y));
        if (open) {
            float3 s;
            const float d = mixed(moved(about_, saturate((y - low) / e)), 5, s, 0), far = dot(s, s);
            if (far > 1e-4) { const float3 by = s * (d / far); y -= by * min(1, .5 * e / max(length(by), 1e-9)); }
        }
        y = clamp(y, low - .05 * e, low + 1.05 * e);
    }
    float3 n;
    if (open) {
        const float k = .9 * e;
        const float3 z = low + clamp((y - low) / e, .01, .99) * e;
        n = 0;
        [loop] for (int i = 0; i < 6; i++) n += apart(i) * at(0, 5, z + k * apart(i), mask, G.steps, 3 * G.h);
    } else n = -wayOut(mask, G.steps, y);
    const float len = length(n);
    n = len > 1e-9 ? n / len : float3(0, 0, 1);
    Point p;
    p.x = to(y), p.n = to(n), p.v = to(goes(y)), p.from = to(G.heap != 0 ? cameFrom(y) : y);
    G.point[pointOf(slot, cube)] = p;
}
/// The faces.
[shader("compute")]
[numthreads(8, 8, 4)]
void lqSides(uint3 gid : SV_GroupID, uint3 l : SV_GroupThreadID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    readIn(slot, li);
    for (int half = 0; half < 2; half++) gOf[li + 256 * half] = quadsAt(slot, int3(l) + int3(0, 0, 4 * half));
    GroupMemoryBarrierWithGroupSync();
    for (uint w = 1; w < 512; w *= 2) {  // of each its own and all before it
        uint got[2];
        for (uint j = 0; j < 2; j++) got[j] = li + 256 * j >= w ? gOf[li + 256 * j - w] : 0;
        GroupMemoryBarrierWithGroupSync();
        for (uint j = 0; j < 2; j++) gOf[li + 256 * j] += got[j];
        GroupMemoryBarrierWithGroupSync();
    }
    for (int j = 0; j < 6; j++) {
        const int a = j % 3;
        const int3 c = int3(l) + int3(0, 0, 4 * (j / 3));
        const bool me = isIn(c);
        if (!facesAt(slot, c)) continue;
        int3 e = c;
        e[a]++;
        if (isIn(e) == me) continue;
        uint at_ = counts()[slot * 4 + 1] + gOf[in8(c)] - quadsAt(slot, c);
        for (int i = 0; i < a; i++) { int3 o = c; o[i]++; at_ += isIn(o) != me ? 1 : 0; }
        uint q[4];
        for (int i = 0; i < 4; i++) {
            int3 o = c;
            if (i == 0 || i == 3) o[(a + 1) % 3]--;
            if (i < 2) o[(a + 2) % 3]--;
            const uint s = beside8(slot, o);
            q[i] = s < G.flows ? pointOf(s, in8(o)) : 0;
        }
        const float3 d0 = of(G.point[q[0]].x) - of(G.point[q[2]].x), d1 = of(G.point[q[1]].x) - of(G.point[q[3]].x);
        const uint by = dot(d1, d1) < dot(d0, d0) ? 1 : 0;  // along the shorter way through
        uint* f = G.face + 6 * at_;
        const uint p0 = q[by], p1 = q[by + 1], p2 = q[by + 2], p3 = q[(by + 3) & 3];
        f[0] = p0, f[1] = me ? p1 : p2, f[2] = me ? p2 : p1;
        f[3] = p0, f[4] = me ? p2 : p3, f[5] = me ? p3 : p2;
    }
}
bool before(uint i, uint j) {
    const Particle a = parts(0)[i], b = parts(0)[j];
    if (a.x.x != b.x.x) return a.x.x < b.x.x;
    if (a.x.y != b.x.y) return a.x.y < b.x.y;
    if (a.x.z != b.x.z) return a.x.z < b.x.z;
    // Two at one place, as where a tap's layers meet: by all else that is drawn of them, since their numbers hang on which came first on the card.
    const uint p[6] = { asuint(a.v.x), asuint(a.v.y), asuint(a.v.z), asuint(a.free), asuint(a.c[0]), asuint(a.c[1]) };
    const uint q[6] = { asuint(b.v.x), asuint(b.v.y), asuint(b.v.z), asuint(b.free), asuint(b.c[0]), asuint(b.c[1]) };
    [ForceUnroll] for (int k = 0; k < 6; k++) if (p[k] != q[k]) return p[k] < q[k];
    if (G.heap != 0) {
        const uint s = asuint(grains(0)[i].name), t = asuint(grains(0)[j].name);
        const int k = s != t ? (s < t ? -1 : 1) : fromSooner(i, j);
        if (k != 0) return k < 0;
    }
    return i < j;
}
/// A crumb of radius r near the heap or a wall lies on it: the cells hold what is by itself up to one of theirs above. slow: 1, it lies there, and half in the heap.
float3 settled(float3 x, float r, uint mask, float slow) {
    const float near = lerp(1.2, 2.8, slow) * G.h, over = lerp(.6, 0, slow) * r;
    float3 up;
    const float d = mixed(about(0, 5, x, mask, G.steps), 5, up, 3 * G.h), s = length(up), wall = mask != 0 ? wallFar(mask, G.steps, x) : 1e6;
    if (wall < min(d, near)) return x - wayOut(mask, G.steps, x) * (wall - .7 * r);
    return d < near && s > .3 ? x - up / s * (d / s - over) : x;
}
/// A crumb is no ball: how far its corner `k` is out.
float lumpy(uint name, uint k) {
    uint q = (name ^ k * 0x9e3779b9u) * 0x7feb352du;
    q = (q ^ q >> 15) * 0x846ca68bu;
    return .65 + .6 * float((q ^ q >> 16) & 1023) / 1023;
}
/// Where a drop of radius r is that parted from one at `from` and would be at x: neither through a wall nor in one.
float3 beside(uint mask, float3 from, float3 x, float r) {
    if (parted(mask, G.steps, from, x)) x = from;
    const float d = wallFar(mask, G.steps, x);
    return d < .7 * r ? x + wayOut(mask, G.steps, x) * (.7 * r - d) : x;
}
/// Lone drops, each a ball, in an order that hangs on where they are alone. What is larger than a drop of water can be, since the cells are, flies as so many: the
/// largest one a ball, the rest smaller and plainer, that part from it as it flies. P.a, P.b: behind which points and faces; P.c: how many each is.
[shader("compute")]
[numthreads(64, 1, 1)]
void lqDrops(uint3 gid : SV_GroupID, uint li : SV_GroupIndex) {
    const uint slot = inRows(gid.xy);
    if (slot >= G.flows) return;
    const uint lo = G.first[slot * 64], hi = min(G.first[slot * 64 + 64], G.particles), parts_ = clamp(P.c, 1, 16);
    const float mean = 1.06 * G.h * pow(.2387324 / G.ppc, 1. / 3);
    const float whole = (1 - pow(.62, float(parts_))) / (1 - .62);  // of their shares, each .62 of the one before
    for (uint i = lo + li; i < hi; i += 64) {
        if (lone()[i] == 0) continue;
        uint n = counts()[slot * 4 + 2];
        for (uint j = lo; j < hi; j++) if (j != i && lone()[j] != 0 && before(j, i)) n++;
        const Particle p = parts(0)[i];
        // As much in all as if each had its own share. What is of grains is seen as so many of them alike, that lie about its place as they always have.
        const bool grains_ = G.heap != 0;
        const uint name = grains_ ? asuint(grains(0)[i].name) : asuint(p.c[0]) >> 3;
        const float r = grains_ ? mean * (parts_ < 8 ? .85 : pow(float(parts_), -1. / 3)) : mean * (p.free >= 1 ? .55 * pow(2.6, p.c[0]) : 1) * pow(whole, -1. / 3);
        const uint mask = nearOf(0, of(p.x));
        const float age = p.free >= 1 ? max(p.c[1], 0) : 0, fast = length(of(p.v)), slow = smoothstep(.6, .15, fast);
        const float3 middle = grains_ ? settled(of(p.x), r, mask, slow) : of(p.x);
        const float3 came = grains_ ? cameBy(i) : 0;
        const uint first = P.a + (kBall + 6 * (parts_ - 1)) * n;
        for (uint k = 0; k < kBall; k++) {
            float3 d = 0;
            if (k < 6) d[k / 2] = (k & 1) != 0 ? -1 : 1;
            else {
                const uint pair = (k - 6) / 4, m = (k - 6) & 3;
                const float s = (m & 1) != 0 ? -.70710678 : .70710678, t = (m & 2) != 0 ? -.70710678 : .70710678;
                if (pair == 0) d.x = s, d.y = t; else if (pair == 1) d.x = s, d.z = t; else d.y = s, d.z = t;
            }
            Point o;
            const float3 y = middle + r * (grains_ ? lumpy(name, k) : 1) * d;
            o.x = to(y), o.n = to(d), o.v = p.v, o.from = to(y + came);
            G.point[first + k] = o;
        }
        // Each place is worked out from its number: a pointer that goes along with two loops, one in the other, was compiled to one that stood still.
        const uint side = 3 * (P.b + (kBallFaces + 8 * (parts_ - 1)) * n);
        for (uint o = 0; o < 8; o++) {
            const uint a = o & 1, b = o >> 1 & 1, c = o >> 2 & 1;
            const uint X = a, Y = 2 + b, Z = 4 + c, XY = 6 + a + 2 * b, XZ = 10 + a + 2 * c, YZ = 14 + b + 2 * c;
            const uint t[12] = { X, XY, XZ, XY, Y, YZ, XZ, YZ, Z, XY, YZ, XZ };
            const bool turned = ((a + b + c) & 1) != 0;
            for (uint k = 0; k < 12; k += 3) {
                const uint s0 = side + 12 * o + k;
                G.face[s0] = first + t[k], G.face[s0 + 1] = first + t[k + (turned ? 2 : 1)], G.face[s0 + 2] = first + t[k + (turned ? 1 : 2)];
            }
        }
        for (uint m = 1; m < parts_; m++) {
            uint3 q = (uint3(name, m, m * 7919u)) * 1664525u + 1013904223u;
            q.x += q.y * q.z, q.y += q.z * q.x, q.z += q.x * q.y, q ^= q >> 16, q.x += q.y * q.z, q.y += q.z * q.x, q.z += q.x * q.y;
            float3 way = float3(q >> 12) / 524288 - 1;
            way /= max(length(way), .3);
            // It parts at a tenth of the speed of the whole and more, and is stayed by the air within two cells.
            const float u = (.2 + .12 * fast) * (.4 + .6 * float(m) / float(parts_)), far = 2 * G.h, slower = exp(-age * u / far);
            float3 x = of(p.x) + way * (grains_ ? (parts_ < 8 ? .75 : 1) * G.h : far * (1 - slower));
            const float3 v = of(p.v) + (grains_ ? 0 : way * (u * slower));
            const float s = r * (grains_ ? (parts_ < 8 ? .3 + .5 * float(q.x >> 12) / 1048576 : .6 + .5 * float(q.x >> 12) / 1048576) : pow(.62, float(m) / 3));
            if (grains_) x = settled(x, s, mask, slow); else if (mask != 0) x = beside(mask, of(p.x), x, s);
            const uint p0 = first + kBall + 6 * (m - 1);
            for (uint k = 0; k < 6; k++) {
                float3 d = 0;
                d[k / 2] = (k & 1) != 0 ? -1 : 1;
                Point o;
                const float3 y = x + s * (grains_ ? lumpy(name + m, k) : 1) * d;
                o.x = to(y), o.n = to(d), o.v = to(v), o.from = to(y + came);
                G.point[p0 + k] = o;
            }
            for (uint o = 0; o < 8; o++) {
                const uint a = o & 1, b = o >> 1 & 1, c = o >> 2 & 1;
                const bool turned = ((a + b + c) & 1) != 0;
                const uint s0 = side + 3 * (kBallFaces + 8 * (m - 1) + o);
                G.face[s0] = p0 + a, G.face[s0 + 1] = p0 + (turned ? 4 + c : 2 + b), G.face[s0 + 2] = p0 + (turned ? 2 + b : 4 + c);
            }
        }
    }
}
