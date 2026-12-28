// The outline of what stands before a lamp, as the shared rays about a place tell it, and the shadow it draws, exactly. Part
// of shared_rays.slang, whose filter alone smears a soft edge into the full shadow and shows how few rays it holds.
//
// Where a ray crosses what stands in its way hangs on two things: where on the surface it starts (x, in pixels) and where on
// the lamp it goes (L, in half sizes). q = L + M x is that place as the lamp's point behind it is seen from the knot, M by the
// edge's width. An outline is where a conic of q is 0: a straight edge, a round one, the two sides of a bar, a corner nearly;
// and as the place where rays cross may lean, its linear part is of x and L apart: eight numbers, fitted to the rays about each
// other corner of the tiles, or every fourth where edges are wide (csFit). A pixel's share by it is the part of the lamp on the lit side, with no ray's chance in it.
//
// What is drawn is that and the filtered difference between what the rays found and what the outline says of the same rays
// (csLess, csAcrossLess, csDownLess): where the outline is right the difference is none and the filter has nothing to
// smear, where it is wrong the rays correct it, and where it says little it isn't used (Outline::trust).

#ifdef MOVES
static const uint kTerms = 9u;
#else
static const uint kTerms = 8u;
#endif
struct Outline {
    float w[9];       // of x / 1 pixel, y, L.x, L.y, 1, q.x q.x, q.x q.y, q.y q.y; lit where the sum is more than 0. And, where
                      // things move, of the ray's moment from the shutter's middle, a whole shutter long
    float m[4];       // q = L + x (m[0], m[1]) + y (m[2], m[3])
    float trust;      // 0 to 1
    float counts;     // beside others: little where all its rays found one thing, for then it has no outline to go on
    uint claimed;     // claims() of shared_rays.slang
};
Outline* outlineAt(uint2 knot, uint lamp) { return (Outline*)g.own + (kNodeLamps * (knot.y * tilesOf().x + knot.x) + lamp); }

// A lamp's point as the outline has it.
float2 onLamp(CastLamp l, float3 from, float3 way, float far) {
    if (l.kind == kCastSun) return float2(dot(way, l.u) / l.halfU, dot(way, l.v) / l.halfV) / max(-dot(way, l.away), 1e-3);
    if (l.kind == kCastBall) {
        const float3 to = l.at - from;
        const float square = max(dot(to, to), l.halfU * l.halfU * 1.0001), s2 = max(l.halfU * l.halfU / square, 1e-10);
        const float3 mid = normalize(to), w = cross(l.away, l.u);
        const float x = dot(mid, l.u), y = dot(mid, w), z = -dot(mid, l.away), a = 1.0 / max(1.0 + z, 1e-6), b = -x * y * a;
        const float3 across = l.u * (1.0 - x * x * a) + w * b + l.away * x, down = l.u * b + w * (1.0 - y * y * a) + l.away * y;
        return float2(dot(way, across), dot(way, down)) * rsqrt(2.0 * s2 / (1.0 + sqrt(1.0 - s2)));
    }
    const float3 at = from + way * far - l.at;
    return float2(dot(at, l.u) / l.halfU, dot(at, l.v) / l.halfV);
}
// How far a step on the surface moves the lamp's point behind a thing, where that is as far as an edge `width` wide says.
float2 movesBy(CastLamp l, float3 at, float3 step, float width) {
    float3 d = step;
    float2 half = float2(l.halfU, l.halfV);
    float3 u = l.u, v = l.v;
    if (l.kind != kCastSun) {
        const float3 to = l.at - at;
        if (l.kind == kCastBall) {
            const float3 mid = normalize(to), w = cross(l.away, l.u);
            const float x = dot(mid, l.u), y = dot(mid, w), z = -dot(mid, l.away), a = 1.0 / max(1.0 + z, 1e-6), b = -x * y * a;
            u = l.u * (1.0 - x * x * a) + w * b + l.away * x, v = l.u * b + w * (1.0 - y * y * a) + l.away * y;
        } else {
            const float leaves = dot(to, l.away), least = 1e-3 * length(to);
            d -= to * (dot(step, l.away) / (abs(leaves) > least ? leaves : least));
        }
    }
    return float2(dot(d, u), dot(d, v)) / half * (2.0 * max(half.x, half.y) / width);
}
bool hasOutline(CastLamp l) { return l.halfU > 0.0 && l.halfV > 0.0; }

// The surface that a knot stands for: the first of the nearest pixel that has one.
bool knotAt(uint2 knot, out int2 p, out uint2 key) {
    const int2 at = min(int2(knot * 8u), int2(size()) - 1);
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        p = max(at - int2(k & 1u, k >> 1), 0);
        key = g.k.Load(int3(p, 0));
        if (key.y >> 28 != 0u) return true;
    }
    return false;
}
bool onPlane(Plane m, int2 p, uint2 key) {
    return key.y >> 28 != 0u && abs(along(m, float2(p) + .5, asfloat(key.x)) - m.at) * m.tolerance < 1.0 && dot(fromOctahedral(key.y, 14), m.flat) > .9;
}

// One ray of a pixel's first surface: whether it was asked, whether it arrived, where it starts and where on the lamp it goes.
struct Told {
    float2 at, on;
    float weight, moment;
    bool lit;
};
// `turn`: of its rays. Where only the first was asked, that.
static const uint kUntold = 0u, kTold = 1u, kVeiled = 2u;  // the last: what is translucent took a part of it
uint toldBy(uint2 p, uint lamp, uint turn, uint marks, float light, bool again, Spot spot, float2 place, out Told o) {
    ShadowFrame* f = g.frame;
    o = {};
    bool veiled;
    if (again) {
        const uint of = marks >> (8u * lamp);
        if (turn >= f->rays) return kUntold;
        veiled = (of >> turn & 1u) == 0u;
        o.lit = (of >> (4u + turn) & 1u) != 0u;
    } else {
        if (turn != 0u) return kUntold;
        veiled = light > 0.0 && light < .999;
        o.lit = light > 0.0;
    }
    const uint share = shareOf(p);
    const CastPoint a = pointFor(f, lamp, spot, pointOf(share, turn ^ firstOf(share, f->rays)));
    const CastLamp l = lampAt(f, lamp, a);
    const float2 within = spot.within.at(a.pixel);
    const Spot then = spotThen(f, spot, momentOf(a));
    const float3 from = then.start(a.pixel);
    float far;
    const float3 way = towards(l, from, a.lamp, then.normal * sideTo(l, then), far, o.weight);
    o.moment = (float(momentOf(a)) + .5) / float(kMoments) - .5;
    if (!(o.weight > 0.0)) return kUntold;
    if (veiled) return kVeiled;
    o.on = onLamp(l, from, way, far);
    o.at = float2(p) + place + within;
    return kTold;
}

// What each ray of the tiles near edges tells, found once for all that read it: a word a ray, after the outlines. From the low bits up two for
// one of the four, one whether it arrived, three for its moment, eleven each for where on the lamp it goes, and four for its weight
// as a part of the greatest of the pixel's.
static const uint kAway = 3u;  // the lamp can't light the surface, or isn't for it
uint toldAt(uint2 p, uint lamp, uint turn) {
    const uint2 tile = p / 8u, in = p & 7u;
    return kOutlineWords * kNodeLamps * tilesOf().x * tilesOf().y + (((tile.y * tilesOf().x + tile.x) * 64u + in.y * 8u + in.x) * g.frame->lamps + lamp) * g.frame->rays + turn;
}
static const float kLampStep = 1.0 / 1000.0;
uint packTold(uint told, Told o, float most) {
    const uint2 on = uint2(clamp(o.on / kLampStep, -1023.0, 1023.0) + 1024.5);
    return told | (o.lit ? 4u : 0u) | uint((o.moment + .5) * float(kMoments)) << 3 | on.x << 6 | on.y << 17 | max(uint(o.weight / max(most, 1e-30) * 15.0 + .5), 1u) << 28;
}
// `at`: from the pixel's own corner on, to its whole pixel's points.
uint unpackTold(uint v, uint2 p, uint lamp, uint turn, out Told o) {
    ShadowFrame* f = g.frame;
    const uint share = shareOf(p);
    o.at = float2(p) + .5 + f->point[pointsFor(f->lamp[lamp])][pointOf(share, turn ^ firstOf(share, f->rays))].pixel;
    o.on = (float2(v >> 6 & 2047u, v >> 17 & 2047u) - 1024.0) * kLampStep;
    o.weight = float(v >> 28), o.moment = (float(v >> 3 & 7u) + .5) / float(kMoments) - .5, o.lit = (v & 4u) != 0u;
    return v & 3u;
}
// A first look at each knot, by 64 rays about it. A lamp stays among its claims where enough of them are on its surface, and glass has not
// taken a part of too many: an outline tells what is opaque alone. And where few find one of the two, light or none, it says so.
static const uint kFewOn = 6u, kRare = 8u;  // the latter by a lamp's own bit, as claims() has it
groupshared uint knotOn, knotLit[kNodeLamps], knotVeiled[kNodeLamps];
[shader("compute")]
[numthreads(8, 8, 1)]
void csKnots(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    if (!inList(group.x, kKnots, g.between)) return;
    if (at == 0u) {
        knotOn = 0u;
        [ForceUnroll] for (uint j = 0; j < kNodeLamps; ++j) knotLit[j] = knotVeiled[j] = 0u;
    }
    const uint2 knot = tileAt(kKnots, group.x);
    GroupMemoryBarrierWithGroupSync();
    ShadowFrame* f = g.frame;
    int2 p;
    uint2 key;
    if (knotAt(knot, p, key)) {
        float2 side;
        float3 part[2];
        const Plane m = planeOf(uint2(p), key, side, part);
        const int2 q = p + int2(lane.xy) * 4 - 14;
        if (all(q >= 0) && all(q < int2(size())) && onPlane(m, q, g.k.Load(int3(q, 0)))) {
            InterlockedAdd(knotOn, 1u);
            const bool again = (read(width, q) & kWeighs) != 0u;
            const uint marks = again ? g.spare[marksAt(uint2(q))] : 0u;
            const float3 light = lightOf(read(light, q));
            for (uint j = 0; j < f->lamps; ++j) {
                if (again ? (marks >> (8u * j) & 17u) == 17u : light[j] >= .999) InterlockedAdd(knotLit[j], 1u);
                if (again ? (marks >> (8u * j) & 1u) == 0u && light[j] > 0.0 : light[j] > 0.0 && light[j] < .999) InterlockedAdd(knotVeiled[j], 1u);
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (at != 0u) return;
    uint claimed = g.own[claimAt(knot)];
    for (uint j = 0; j < kNodeLamps; ++j) {
        if (j >= f->lamps || knotOn < kFewOn || knotVeiled[j] * 6u > knotOn) claimed &= ~((1u | kRare) << j);
        else if (10u * min(knotLit[j], knotOn - knotLit[j]) < knotOn) claimed |= kRare << j;
        Outline o = {};
        *outlineAt(knot, j) = o;
    }
    g.own[claimAt(knot)] = claimed;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csTold(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
#ifdef MOVES
    sCopies = g.rest;
#endif
    if (!inList(group.x, kNear, g.seen)) return;
    uint apart, claimed = 0u;
    const uint2 tile = tileAt(kNear, group.x, apart), id = tile * 8u + lane.xy;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) claimed |= g.own[claimAt(knotOf(tile, apart, k))];
    if ((claimed & 7u) == 0u) return;
    if (all(lane.xy == 0u)) g.own[toldOf(tile)] = claimed & 7u;
    if (any(id >= size())) return;
    const int2 p = int2(id);
    ShadowFrame* f = g.frame;
    const uint2 key = g.k.Load(int3(p, 0));
    const bool some = key.y >> 28 != 0u;
    Surface s = {};
    if (some) s = unpackSurface(key, g.s.Load(int3(p, 0)), kFirstSurface);
    const uint lamps = some && s.lit ? lightsOf(f, s.triangle) : 0u;
    Spot spot = {};
    if (lamps != 0u) spot = spotOf(f, id, s);
    const bool again = (read(width, p) & kWeighs) != 0u;
    const uint marks = again ? g.spare[marksAt(id)] : 0u;
    const float3 light = lightOf(read(light, p));
    for (uint j = 0; j < f->lamps; ++j) {
        const bool here = (lamps >> j & 1u) != 0u && everFaces(f, j, spot);
        Told rays[kEach];
        uint is[kEach];
        float most = 0.0;
        for (uint t = 0; t < f->rays; ++t) {
            is[t] = here ? kUntold : kAway;
            if (!here || (claimed >> j & 1u) == 0u) continue;
            // Of a pixel that was asked no more than its first, that is each of them.
            if (again || t == 0u) is[t] = toldBy(id, j, t, marks, light[j], again, spot, s.place, rays[t]);
            else is[t] = is[0], rays[t] = rays[0];
            if (is[t] == kTold) most = max(most, rays[t].weight);
        }
        for (uint t = 0; t < f->rays; ++t) g.own[toldAt(id, j, t)] = is[t] == kTold ? packTold(kTold, rays[t], most) : is[t];
    }
}

// ---- The fit --------------------------------------------------------------------------------------------------------

// A lane's own samples, which it alone reads and writes: x and y by the window's half size, then L, each as a sixteenth of a
// word's bits; and eight bits each, whether there is one, whether it is lit, and its moment.
static const uint kSlots = 24u, kGiven = 1u, kIsLit = 2u;
static const uint kMatrix = kTerms * (kTerms + 1u) / 2u, kNearSums = kMatrix + kTerms, kMissed = kNearSums + 6u, kSums = kMissed + 1u;  // a matrix, a slope, and how fast the outline's sum changes
groupshared uint2 sampleOf[64][kSlots];
groupshared uint sampleBits[64][kSlots / 4u];
struct Ray {
    float4 at;  // x, y, L
    float moment;
    bool given, lit;
};
Ray rayIn(uint lane, uint slot) {
    const uint2 v = sampleOf[lane][slot];
    const uint bits = sampleBits[lane][slot / 4u] >> (8u * (slot & 3u));
    Ray o;
    o.at = float4(int4(int2(v) << 16, int2(v)) >> 16).xzyw * (1.0 / 8192.0);
    o.given = (bits & kGiven) != 0u, o.lit = (bits & kIsLit) != 0u;
    o.moment = (float(bits >> 2 & 63u) + .5) / float(kMoments) - .5;
    return o;
}
void keepRay(uint lane, uint slot, Ray v) {
    const int4 u = int4(round(clamp(v.at, -3.99, 3.99) * 8192.0));
    sampleOf[lane][slot] = uint2(u.xz & 65535) | uint2(u.yw) << 16;
    const uint bits = v.given ? kGiven | (v.lit ? kIsLit : 0u) | uint((v.moment + .5) * float(kMoments)) << 2 : 0u, by = 8u * (slot & 3u);
    sampleBits[lane][slot / 4u] = sampleBits[lane][slot / 4u] & ~(255u << by) | bits << by;
}
// Of each subgroup, by its least lane: 8 lanes are the fewest that a machine here has. All of the group's lanes one by one took 16 KB, and
// what threads share is what a core runs out of first.
static const uint kWaves = 8u;
groupshared float sums[kWaves][kSums];
groupshared uint waves[kWaves];
groupshared float fitted[kTerms], fittedSum[kSums];
groupshared uint groupCount, groupLit, groupWrong, groupVeiled;

void terms(float4 s, float moment, float4 by, out float t[kTerms]) {
    const float2 q = s.zw + s.x * by.xy + s.y * by.zw;
    t[0] = s.x, t[1] = s.y, t[2] = s.z, t[3] = s.w, t[4] = 1.0, t[5] = q.x * q.x, t[6] = q.x * q.y, t[7] = q.y * q.y;
#ifdef MOVES
    t[8] = moment;
#endif
}
uint cell(uint r, uint c) { return r * (r + 1u) / 2u + c; }  // c <= r
// Solves `a` x = b by Cholesky; a is lost.
void solve(inout float a[kMatrix], inout float b[kTerms]) {
    [ForceUnroll] for (uint r = 0; r < kTerms; ++r) {
        [ForceUnroll] for (uint c = 0; c < r; ++c) {
            float v = a[cell(r, c)];
            [ForceUnroll] for (uint k = 0; k < c; ++k) v -= a[cell(r, k)] * a[cell(c, k)];
            a[cell(r, c)] = v * a[cell(c, c)];
        }
        float v = a[cell(r, r)];
        [ForceUnroll] for (uint k = 0; k < r; ++k) v -= a[cell(r, k)] * a[cell(r, k)];
        a[cell(r, r)] = rsqrt(max(v, 1e-9));  // the diagonal is kept as what divides by it
    }
    [ForceUnroll] for (uint r = 0; r < kTerms; ++r) {
        [ForceUnroll] for (uint k = 0; k < r; ++k) b[r] -= a[cell(r, k)] * b[k];
        b[r] *= a[cell(r, r)];
    }
    [ForceUnroll] for (uint n = 0; n < kTerms; ++n) {
        const uint r = kTerms - 1u - n;
        [ForceUnroll] for (uint k = r + 1u; k < kTerms; ++k) b[r] -= a[cell(k, r)] * b[k];
        b[r] *= a[cell(r, r)];
    }
}
// Each step is Newton's towards the logistic fit, whose outline is sharper from step to step: by how much its sum changes over a
// half size of the lamp where the edge is.
static const uint kSteps = 7u, kBlunt = 5u;
static const float kLast = 20.0, kSharp[kSteps] = { 1.5, 2.5, 4.0, 7.0, 12.0, kLast, kLast };
static const float kHopeless = .8;  // none is trusted that misses half as much
static const float kBend = .05;  // against a curve that a line would do for

static const uint kSetsRare = 2u;
static const float kSays = 4.0;  // how near the outline's sum is to 0 for a ray that says where it runs

// Where a knot's rays are looked for: `row` x `row` places of a window about its pixel, `reach` pixels to each side.
struct Window {
    int2 p;
    float2 reach;
    uint row;
    bool both, same;  // both rays of each pixel; the pixels of a grid common to all knots
    uint all() { return both ? 800u : 784u; }
};
// The `n`th ray of a set; all sets of a window are of different rays. Returns what toldBy says.
uint rayAt(Window v, Plane m, uint lamp, uint set, uint n, out Ray o) {
    ShadowFrame* f = g.frame;
    o = {};
    const uint i = n % v.row, k = n / v.row % v.row;
    const uint turn = v.both ? n / 400u : i + k + set & 1u;
    int2 q = v.p + int2(floor((float2(i, k) + .5) / float(v.row) * 2.0 * v.reach - v.reach));
    if (v.same) {
        const int2 apart = int2(v.reach * (2.0 / float(v.row)) + .5);
        q = (v.p / apart + int2(i, k) - int(v.row) / 2) * apart + apart / 2 * int2(set == 1u || set == 2u ? 1 : 0, set == 1u || set == 3u ? 1 : 0);
    }
    if (any(q < 0) || any(q >= int2(size()))) return kUntold;
    const uint2 of = g.k.Load(int3(q, 0));
    if (!onPlane(m, q, of)) return kUntold;
    Told t;
    if ((g.own[toldOf(uint2(q) / 8u)] >> lamp & 1u) != 0u) {
        const uint told = unpackTold(g.own[toldAt(uint2(q), lamp, turn)], uint2(q), lamp, turn, t);
        if (told != kTold) return told == kVeiled ? kVeiled : kUntold;
        o.at = float4((t.at - (float2(v.p) + .5)) / v.reach, t.on), o.moment = t.moment, o.given = true, o.lit = t.lit;
        return kTold;
    }
    const Surface s = unpackSurface(of, g.s.Load(int3(q, 0)), kFirstSurface);
    if (!s.lit || (lightsOf(f, s.triangle) >> lamp & 1u) == 0u) return kUntold;
    const Spot spot = spotOf(f, uint2(q), s);
    if (!everFaces(f, lamp, spot)) return kUntold;
    const bool again = (read(width, q) & kWeighs) != 0u;
    const uint marks = again ? g.spare[marksAt(uint2(q))] : 0u;
    const uint told = toldBy(uint2(q), lamp, again ? turn : 0u, marks, lightOf(read(light, q))[lamp], again, spot, s.place, t);
    if (told != kTold) return told;
    o.at = float4((t.at - (float2(v.p) + .5)) / v.reach, t.on), o.moment = t.moment, o.given = true, o.lit = t.lit;
    return kTold;
}
float sumOf(float w[kTerms], Ray r, float4 by) {
    float t[kTerms], sum = 0.0;
    terms(r.at, r.moment, by, t);
    [ForceUnroll] for (uint c = 0; c < kTerms; ++c) sum += w[c] * t[c];
    return sum;
}
bool says(float w[kTerms], Ray r, float4 by) {
    const float sum = sumOf(w, r, by);
    return abs(sum) < kSays || (sum > 0.0) != r.lit;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csFit(uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
#ifdef MOVES
    sCopies = g.rest;
#endif
    if (!inList(group.x, kKnots, g.seen)) return;
    const uint2 knot = tileAt(kKnots, group.x);
    const uint lamps = g.own[claimAt(knot)], told = g.own[toldOf(knot)];
    if ((lamps & 7u) == 0u) return;
    ShadowFrame* f = g.frame;
    int2 p;
    uint2 key;
    const bool some = knotAt(knot, p, key);
    float2 side = 1.0;
    float3 part[2] = { 1.0, 1.0 };
    Plane m = {};
    if (some) m = planeOf(uint2(p), key, side, part);
    // The edges' mean width about it: by the tiles that meet there, and where those have none by the ones around them.
    float3 widths = 0.0, met = 0.0, off = 0.0, offMet = 0.0;
    for (uint k = 0; k < 16; ++k) {
        const int2 tile = int2(knot) + int2(k & 3u, k >> 2) - 2;
        if (any(tile < 0) || any(tile >= int2(tilesOf()))) continue;
        const float3 v = widthOf(g.tiles[nearAt(uint2(tile))] & ~kIsNear), is = select(v > 0.0, float3(1.0), float3(0.0));
        if (all(uint2(tile - int2(knot) + 1) < 2u)) widths += v, met += is;
        else off += v, offMet += is;
    }
    widths = select(met > 0.0, widths / max(met, 1.0), off / max(offMet, 1.0));
    Spot middle = {};
    if (some) middle = spotOf(f, uint2(p), unpackSurface(key, g.s.Load(int3(p, 0)), kFirstSurface));
    const uint wave = WaveActiveMin(at);
    if (at < kWaves) waves[at] = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (at == wave) waves[wave / 8u] = 1u;
    for (uint j = 0; j < f->lamps; ++j) {
        const CastLamp l = castLamp(f, kMoments / 2u, j);
        Outline o = {};
        o.claimed = j == 0u ? lamps : j == 1u ? told : 0u;  // these words of the record others may still read
        if ((lamps >> j & 1u) == 0u || !some || !(widths[j] > 0.0) || !hasOutline(l) || !everFaces(f, j, middle)) continue;
        const float2 wide = widths[j] * float2(part[0][j], part[1][j]) / side;
        const bool both = min(wide.x, wide.y) < 10.0;  // a narrow edge by both rays of the pixels near it
        const float2 mx = movesBy(l, middle.at, middle.across, widths[j]), my = movesBy(l, middle.at, middle.down, widths[j]);
        // Where one kind of rays is rare, at an edge's two ends and past where first rays differ, few say where the edge is: there the window
        // is as wide a part of the edge as elsewhere, whatever pixels that is.
        const float2 full = clamp(wide * .3, 14.0, 72.0);
        float2 reach = both ? float2(10.0) : (lamps >> j & kRare) != 0u ? full : min(full, 24.0);
        Window at0 = { p, reach, 20u, true, false };
        if (!both) {
            // Of a wide window the pixels are the same for the knots about it, or what one missed and the next met would show as clouds.
            at0.row = 28u, at0.both = false;
            const int2 apart = 2 * int2(reach / float(at0.row)) + 1;
            at0.same = apart.x >= 3 || apart.y >= 3;
            at0.reach = reach = at0.same ? float2(apart) * (.5 * float(at0.row)) : reach;
        }
        if (at == 0u) groupCount = 0u, groupLit = 0u, groupWrong = 0u, groupVeiled = 0u;
        GroupMemoryBarrierWithGroupSync();
        uint count = 0u, lit = 0u, veiled = 0u, have = 0u;
        for (uint n = at; n < at0.all(); n += 64u, ++have) {
            Ray r;
            veiled += rayAt(at0, m, j, 0u, n, r) == kVeiled ? 1u : 0u;
            keepRay(at, have, r);
            if (r.given) ++count, lit += r.lit ? 1u : 0u;
        }
        InterlockedAdd(groupCount, count), InterlockedAdd(groupLit, lit), InterlockedAdd(groupVeiled, veiled);
        GroupMemoryBarrierWithGroupSync();
        uint all = groupCount, shone = groupLit;
        const uint veiledRays = groupVeiled;
        GroupMemoryBarrierWithGroupSync();  // the next lamp clears them
        // An outline tells what is opaque alone.
        const float clear = saturate(1.0 - 8.0 * float(veiledRays) / float(max(all, 1u)));
        const float4 by = float4(mx * reach.x, my * reach.y);
        o.m[0] = mx.x, o.m[1] = mx.y, o.m[2] = my.x, o.m[3] = my.y;
        if (all < 64u || shone == 0u || shone == all) {
            if (at == 0u) {
                o.w[4] = shone == 0u ? -kLast : kLast, o.trust = all < 64u ? 0.0 : clear, o.counts = .005;
                *outlineAt(knot, j) = o;
            }
            continue;
        }
        const uint sets = at0.same && 5u * min(shone, all - shone) < all ? kSetsRare : 1u;
        float less = max(float(min(shone, all - shone)) / float(all), .1);  // of few, what an outline misses is little light, which csLess mends
        bool hopeless = false;
        for (uint step = 0; step <= kSteps && !hopeless; ++step) {  // the first is a plain fit to -1 and 1
            float a[kSums];
            [ForceUnroll] for (uint c = 0; c < kSums; ++c) a[c] = 0.0;
            float w[kTerms];
            [ForceUnroll] for (uint c = 0; c < kTerms; ++c) w[c] = fitted[c];
            if (step == kBlunt && sets > 1u) {
                // Of the rays not looked at yet those near the outline alone say more of where it runs. The first ones all stay: without them the
                // outline could grow another side where nothing holds against it.
                uint kept = have;
                count = lit = 0u;
                for (uint set = 1u; set < sets; ++set)
                    for (uint n = at; n < at0.all(); n += 64u) {
                        Ray r;
                        rayAt(at0, m, j, set, n, r);
                        if (!r.given) continue;
                        ++count, lit += r.lit ? 1u : 0u;
                        if (kept < kSlots && says(w, r, by)) keepRay(at, kept++, r);
                    }
                have = kept;
                InterlockedAdd(groupCount, count), InterlockedAdd(groupLit, lit);
                GroupMemoryBarrierWithGroupSync();
                all = groupCount, shone = groupLit;
                less = max(float(min(shone, all - shone)) / float(all), .1);
            }
            // The first few, whose outline is blunt, by a third of the rays.
            for (uint slot = step < kBlunt ? (at + step) % 3u : 0u; slot < have; slot += step < kBlunt ? 3u : 1u) {
                const Ray r = rayIn(at, slot);
                if (!r.given) continue;
                const float4 s = r.at;
                float t[kTerms];
                terms(s, r.moment, by, t);
                const float weight = clamp(1.5 - length(s.xy), .2, 1.0), v = r.lit ? 1.0 : 0.0;
                float slope, bend;
                if (step == 0u) slope = -(2.0 * v - 1.0) * weight, bend = weight;
                else {
                    float sum = 0.0;
                    [ForceUnroll] for (uint c = 0; c < kTerms; ++c) sum += w[c] * t[c];
                    const float is = 1.0 / (1.0 + exp(-clamp(sum, -30.0, 30.0)));
                    slope = (is - v) * weight, bend = is * (1.0 - is) * weight;
                    a[kMissed] += (sum > 0.0) != (v > 0.0) ? 1.0 : 0.0;
                }
                [ForceUnroll] for (uint r = 0; r < kTerms; ++r) {
                    [ForceUnroll] for (uint c = 0; c <= r; ++c) a[cell(r, c)] += bend * t[r] * t[c];
                    a[kMatrix + r] += slope * t[r];
                }
                const float2 q = s.zw + s.x * by.xy + s.y * by.zw;
                const float near = step == 0u ? 1.0 : bend + 1e-6;
                a[kNearSums] += near, a[kNearSums + 1u] += near * q.x, a[kNearSums + 2u] += near * q.y;
                a[kNearSums + 3u] += near * q.x * q.x, a[kNearSums + 4u] += near * q.x * q.y, a[kNearSums + 5u] += near * q.y * q.y;
            }
            [ForceUnroll] for (uint c = 0; c < kSums; c += 4u) {
                const float4 sum = WaveActiveSum(float4(a[c], c + 1u < kSums ? a[c + 1u] : 0.0, c + 2u < kSums ? a[c + 2u] : 0.0, c + 3u < kSums ? a[c + 3u] : 0.0));
                if (at == wave) [ForceUnroll] for (uint k = 0; k < 4u; ++k) if (c + k < kSums) sums[wave / 8u][c + k] = sum[k];
            }
            GroupMemoryBarrierWithGroupSync();
            if (at < kSums) {
                float sum = 0.0;
                [ForceUnroll] for (uint k = 0; k < kWaves; ++k) if (waves[k] != 0u) sum += sums[k][at];
                fittedSum[at] = sum;
            }
            GroupMemoryBarrierWithGroupSync();
            // Many small things, whose edges no outline is: the first full look at it says so, and the sharper ones would not change that.
            hopeless = step == kBlunt && fittedSum[kMissed] > kHopeless * less * float(all);
            if (at == 0u && !hopeless) {
                float h[kMatrix], b[kTerms];
                [ForceUnroll] for (uint c = 0; c < kMatrix; ++c) h[c] = fittedSum[c];
                [ForceUnroll] for (uint c = 0; c < kTerms; ++c) {
                    const bool bent = c > 4u && c < 8u;
                    b[c] = -fittedSum[kMatrix + c] - (step > 0u && bent ? kBend * w[c] : 0.0);
                    h[cell(c, c)] += step == 0u ? (bent ? 3.0 : .1) : (bent ? kBend : 0.0) + .01;
                }
                solve(h, b);
                if (step > 0u) {
                    float have = 0.0, more = 0.0;
                    [ForceUnroll] for (uint c = 0; c < kTerms; ++c) have += w[c] * w[c], more += b[c] * b[c];
                    const float part = min(1.0, .5 * sqrt(have / max(more, 1e-18)));
                    [ForceUnroll] for (uint c = 0; c < kTerms; ++c) b[c] = w[c] + b[c] * part;
                }
                if (step < kSteps) {
                    // The mean square of how fast the sum changes over L where the edge is.
                    const float n0 = fittedSum[kNearSums], n1 = fittedSum[kNearSums + 1u], n2 = fittedSum[kNearSums + 2u];
                    const float xx = fittedSum[kNearSums + 3u], xy = fittedSum[kNearSums + 4u], yy = fittedSum[kNearSums + 5u];
                    const float x0 = b[2], x1 = 2.0 * b[5], x2 = b[6], y0 = b[3], y1 = b[6], y2 = 2.0 * b[7];
                    const float square = x0 * x0 * n0 + x1 * x1 * xx + x2 * x2 * yy + 2.0 * (x0 * x1 * n1 + x0 * x2 * n2 + x1 * x2 * xy) +
                                         y0 * y0 * n0 + y1 * y1 * xx + y2 * y2 * yy + 2.0 * (y0 * y1 * n1 + y0 * y2 * n2 + y1 * y2 * xy);
                    float most = 1e-9;
                    [ForceUnroll] for (uint c = 0; c < kTerms; ++c) most = max(most, abs(b[c]));
                    const float scale = min(kSharp[step] / max(sqrt(max(square / max(n0, 1e-9), 0.0)), 1e-4), 60.0 / most);
                    [ForceUnroll] for (uint c = 0; c < kTerms; ++c) b[c] *= scale;
                }
                [ForceUnroll] for (uint c = 0; c < kTerms; ++c) fitted[c] = b[c];
            }
            GroupMemoryBarrierWithGroupSync();
        }
        float w[kTerms];
        [ForceUnroll] for (uint c = 0; c < kTerms; ++c) w[c] = fitted[c];
        uint wrong = 0u;
        for (uint slot = 0u; slot < have; ++slot) {
            const Ray r = rayIn(at, slot);
            if (r.given) wrong += (sumOf(w, r, by) > 0.0) != r.lit ? 1u : 0u;
        }
        InterlockedAdd(groupWrong, wrong);
        GroupMemoryBarrierWithGroupSync();
        if (at == 0u) {
            [ForceUnroll] for (uint c = 0; c < kTerms; ++c) o.w[c] = w[c];
            o.w[0] /= reach.x, o.w[1] /= reach.y;
#ifndef MOVES
            o.w[8] = 0.0;
#endif
            o.counts = 1.0;
            o.trust = hopeless ? 0.0 : saturate(2.0 - 5.0 * float(groupWrong) / float(all) / less);
            // An edge far sharper on the surface than one of its width, or that no lamp's point moves, is a chance of few rays.
            const float2 middle = float2(fittedSum[kNearSums + 1u], fittedSum[kNearSums + 2u]) / max(fittedSum[kNearSums], 1e-9);
            const float2 bends = float2(2.0 * w[5] * middle.x + w[6] * middle.y, w[6] * middle.x + 2.0 * w[7] * middle.y), over = float2(w[2], w[3]) + bends;
            const float wants = length(float2(dot(over, mx), dot(over, my))), has = length(float2(o.w[0] + dot(bends, mx), o.w[1] + dot(bends, my)));
            o.trust *= clear * saturate(2.0 - .4 * has / max(wants, 1e-9));
            *outlineAt(knot, j) = o;
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
// ---- What the rays say otherwise, and the shadow --------------------------------------------------------------------

// The four knots about a pixel, those on its surface's plane, by how near they are.
struct About {
    uint2 knot[4];
    float2 from[4];
    float near[4];
};
About aboutPixel(int2 p, Plane m, uint apart) {
    About o;
    const float2 at = (float2(p) + .5) / float(8u << apart), t = at - floor(at);
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        o.knot[k] = knotOf(uint2(p) / 8u, apart, k);
        o.near[k] = ((k & 1u) != 0u ? t.x : 1.0 - t.x) * ((k >> 1) != 0u ? t.y : 1.0 - t.y);
        int2 q;
        uint2 key;
        if (!knotAt(o.knot[k], q, key) || !onPlane(m, q, key)) o.near[k] = 0.0;
        o.from[k] = float2(q) + .5;
    }
    return o;
}
// The outlines about a place of one as one: the sum's value there for the lamp's middle, how it changes with the place and over
// the lamp, and its square terms; none where trust is 0.
struct Seen {
    float is, trust, passes;  // the last: over the shutter
    float2 by, on;
    float3 bent;
    float4 m;
    float at(float2 to) { return is + dot(on, to) + bent.x * to.x * to.x + bent.y * to.x * to.y + bent.z * to.y * to.y; }
    float2 slope(float2 to) { return on + float2(2.0 * bent.x * to.x + bent.y * to.y, bent.y * to.x + 2.0 * bent.z * to.y); }
    float at(float2 aside, float2 to) {  // of a place a little aside
        const float2 q = aside.x * m.xy + aside.y * m.zw;
        return at(to) + dot(by, aside) + 2.0 * bent.x * q.x * to.x + bent.y * (q.x * to.y + q.y * to.x) + 2.0 * bent.z * q.y * to.y;
    }
};
Seen seenFrom(About about, uint lamp, float2 at) {
    Seen o = {};
    float all = 0.0;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        if (about.near[k] <= 0.0) continue;
        const Outline v = *outlineAt(about.knot[k], lamp);
        const float4 m = float4(v.m[0], v.m[1], v.m[2], v.m[3]);
        const float trust = about.near[k] * v.trust, part = trust * v.counts;
        const float2 d = at - about.from[k], q = d.x * m.xy + d.y * m.zw;
        const float2 bends = float2(2.0 * v.w[5] * q.x + v.w[6] * q.y, v.w[6] * q.x + 2.0 * v.w[7] * q.y);
        o.trust += trust, all += part;
        o.is += part * (v.w[0] * d.x + v.w[1] * d.y + v.w[4] + .5 * dot(bends, q));
        o.by += part * (float2(v.w[0], v.w[1]) + float2(dot(bends, m.xy), dot(bends, m.zw)));
        o.on += part * (float2(v.w[2], v.w[3]) + bends);
        o.passes += part * v.w[8];
        o.bent += part * float3(v.w[5], v.w[6], v.w[7]), o.m += part * m;
    }
    if (all < 1e-4) return {};
    const float each = 1.0 / all;
    o.passes *= each, o.is *= each, o.by *= each, o.on *= each, o.bent *= each, o.m *= each;
    return o;
}
// Three differences, from -1 to 1, ten bits each; 0: not known.
uint packLess(float3 v, bool3 known) {
    const uint3 u = select(known, uint3(clamp(v, -1.0, 1.0) * 511.0 + 512.5), uint3(0u));
    return u.x | u.y << 10 | u.z << 20;
}
float3 lessOf(uint w, out float3 known) {
    const uint3 u = uint3(w & 1023u, w >> 10 & 1023u, w >> 20 & 1023u);
    known = select(u > 0u, float3(1.0), float3(0.0));
    return (float3(u) - 512.0) * (1.0 / 511.0) * known;
}

// Whether an outline runs about a tile: a knot whose rays all found one thing, or that none is trusted of, says no more than the rays.
bool drawnIn(uint2 tile, uint apart) {
    [ForceUnroll] for (uint k = 0; k < 4; ++k)
        for (uint j = 0; j < g.frame->lamps; ++j) {
            Outline* o = outlineAt(knotOf(tile, apart, k), j);
            if (o->trust > 0.0 && o->counts > .5) return true;
        }
    return false;
}

// Past the last tile of the edges a surface keeps what the rays say, where an outline may still be a little off: so towards such a tile
// it gives way to them, or its light would end in a step at the tile's border.
static const float kGivesWay = 4.0;  // pixels
float drawnOn(uint2 id) {
    const int2 tile = int2(id / 8u), last = int2(tilesOf()) - 1;
    const float2 at = float2(id & 7u) + .5;
    float least = 1e9;
    [ForceUnroll] for (int y = -1; y <= 1; ++y)
        [ForceUnroll] for (int x = -1; x <= 1; ++x) {
            if (x == 0 && y == 0) continue;
            const int2 q = tile + int2(x, y);
            if (any(q < 0) || any(q > last) || (g.tiles[nearAt(uint2(q))] & kIsEdge) != 0u) continue;
            const float2 to = float2(x < 0 ? at.x : x > 0 ? 8.0 - at.x : 0.0, y < 0 ? at.y : y > 0 ? 8.0 - at.y : 0.0);
            least = min(least, dot(to, to));
        }
    return saturate(sqrt(least) / kGivesWay);
}

// An outline foretells every ray where it is right. Where it is wrong of more than this part of the rays about a place, it runs where
// nothing stands, and there it gives way to them too.
static const float kWrong = .08;

[shader("compute")]
[numthreads(8, 8, 1)]
void csLess(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    if (!inList(group.x, kNear, g.seen)) return;
    uint of;
    const uint2 id = tileAt(kNear, group.x, of) * 8u + lane.xy;
    if (any(id >= size())) return;
    const int2 p = int2(id);
    ShadowFrame* f = g.frame;
    const uint2 key = g.k.Load(int3(p, 0));
    float3 less = 0.0;
    bool3 known = false;
    uint kept = 0u;
    if (key.y >> 28 != 0u && drawnIn(id / 8u, of)) {
        const Surface s = unpackSurface(key, g.s.Load(int3(p, 0)), kFirstSurface);
        if (s.lit) {
            float2 side;
            float3 part[2];
            const About about = aboutPixel(p, planeOf(id, key, side, part), of);
            const Within inside = within(s);
            const float2 at = float2(p) + s.place;
            kept = drawnOn(id) < 1.0 ? 0u : kDrawnBy;
            for (uint j = 0; j < f->lamps; ++j) {
                const uint first = g.own[toldAt(id, j, 0u)];
                if ((first & 3u) == kAway) continue;
                const Seen o = seenFrom(about, j, at);
                if (o.trust < .999) kept = 0u;
                if (!(o.trust > 0.0)) continue;
                float sent = 0.0, off = 0.0;
                for (uint t = 0; t < f->rays; ++t) {
                    Told told;
                    if (unpackTold(t == 0u ? first : g.own[toldAt(id, j, t)], id, j, t, told) != kTold) continue;
                    off += told.weight * ((told.lit ? 1.0 : 0.0) - (o.at(inside.at(told.at - float2(p) - .5), told.on) + o.passes * told.moment > 0.0 ? 1.0 : 0.0)), sent += told.weight;
                }
                if (sent > 0.0) less[j] = off / sent, known[j] = true;
            }
        }
    }
    g.spare[marksAt(id)] = kept;
    write(between, p, packLess(less, known));
}

// A mean of the differences over half an edge's width to each side, which have no edge of their own to keep, and over so many
// pixels at most.
static const float kWider = .5, kFarLess = 9.0;
float3 lessWidth(int2 p) {
    const float3 v = widthNear(p);
    return select(v > 0.0, v, widthOf(g.tiles[nearAt(uint2(p) / 8u)] & ~kIsNear));
}
float3 gatherLess<let down : bool>(int2 p, Plane m, float3 reach, bool mine, out float3 known) {
    const int2 way = down ? int2(0, 1) : int2(1, 0);
    float3 all = 0.0, sum = 0.0;
    // An edge without end on a plane seen from its side is no number: a loop to it would never end.
    const float3 wide = select(reach * kWider > 1.0, min(reach * kWider, kFarLess), float3(1.0));
    const int far = clamp(int(ceil(max(wide.x, max(wide.y, wide.z)) - .5)), 1, int(kFarLess));
    for (int t = -far; t <= far; ++t) {
        const int2 q = p + way * t;
        if (any(q < 0) || any(q >= int2(size())) || g.tiles[nearAt(uint2(q) / 8u)] < kIsNear) continue;  // csLess wrote the near tiles
        if (t != 0 || !mine) {
            const uint2 key = g.k.Load(int3(q, 0));
            if (!onPlane(m, q, key)) continue;
        }
        float3 is;
        const float3 v = lessOf(down ? read(between, q) : read(light, q), is);
        const float3 f = is * saturate(wide + .5 - float(abs(t)));
        sum += v * f, all += f;
    }
    known = select(all > 0.0, float3(1.0), float3(0.0));
    return sum / max(all, 1e-6);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAcrossLess(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {  // `light` is what csLess wrote
    if (!inList(group.x, kNear, g.seen)) return;
    uint apart;
    const uint2 id = tileAt(kNear, group.x, apart) * 8u + lane.xy;
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const uint2 key = g.k.Load(int3(p, 0));
    uint result = 0u;
    if (key.y >> 28 != 0u && drawnIn(id / 8u, apart)) {
        float2 side;
        float3 along[2], known;
        const Plane m = planeOf(id, key, side, along);
        const float3 v = gatherLess<false>(p, m, lessWidth(p) * along[0] / side.x, true, known);
        result = packLess(v, known > 0.0);
    }
    write(between, p, result);
}

// The part of a square cell of the lamp where a sum that is `at` in its middle and changes by `slope` from there to its sides is
// more than 0.
float2 square(float2 v) { return v * v; }
float litPart(float at, float2 slope) {
    const float2 s = max(abs(slope), 1e-7);
    const float t = clamp(at, -s.x - s.y, s.x + s.y);
    const float4 v = max(float4(t + s.x + s.y, t + s.x - s.y, t - s.x + s.y, t - s.x - s.y), 0.0);
    const float4 v2 = v * v;
    return saturate((v2.x - v2.y - v2.z + v2.w) / (8.0 * s.x * s.y));
}
// The square onto the disc of radius 1, area for area, as onto_disc of cpp/render/shadows/src/frame.cpp had it; and how the place there
// changes with each of the square's two.
float2 ontoDisc(float2 on, out float2 by[2]) {
    const float quarter = .785398163;
    const bool wide = abs(on.x) > abs(on.y);
    const float r = wide ? on.x : on.y, other = wide ? on.y : on.x, inside = abs(r) < 1e-6 ? 1e-6 : r;
    const float turn = quarter * other / inside, c = cos(turn), s = sin(turn);
    // Along the longer coordinate and along the other, of (r cos, r sin); of an upper or lower quarter the two change places.
    const float2 out1 = float2(c + s * turn, s - c * turn), out2 = float2(-s, c) * quarter;
    if (wide) {
        by[0] = out1, by[1] = out2;
        return float2(c, s) * r;
    }
    by[0] = out2.yx, by[1] = out1.yx;
    return float2(s, c) * r;
}
// By how much a curved outline's sum is more on average over a cell than in its middle.
float bow(float3 bent, float2 by[2], float each) {
    float sum = 0.0;
    [ForceUnroll] for (uint k = 0; k < 2; ++k) sum += bent.x * by[k].x * by[k].x + bent.y * by[k].x * by[k].y + bent.z * by[k].y * by[k].y;
    return sum * each * each / 3.0;
}
// The part of a lamp's light that an outline lets by to a surface, a mean over the pixel.
float partBy(Seen o, CastLamp l, Spot spot) {
    const bool round = pointsFor(l) == 0u;
    const float most = length(o.on) * 1.415 + abs(o.bent.x) + abs(o.bent.y) + abs(o.bent.z) + .5 * (abs(o.by.x) + abs(o.by.y) + abs(o.passes));
    if (abs(o.is) >= most) return o.is > 0.0 ? 1.0 : 0.0;
    const float3 normal = spot.normal * sideTo(l, spot);
    const float2 over = square(.5 * o.by) + float2(.25 * o.passes * o.passes, 0.0);
    // Of a round lamp the cells are a little off, .006 at most, which shows in the dark. By a straight edge the part is known: so
    // how far off they are for the straight edge that the outline nearly is is taken from them.
    float2 edge = 0.0;  // its slope, and its sum at the middle
    float middle = 0.0, straight = 0.0;
    bool whole = round;
    if (round) {
        float2 to = 0.0;
        [ForceUnroll] for (uint turn = 0; turn < 3; ++turn) {
            const float v = o.at(to);
            edge = o.slope(to), middle = v - dot(edge, to);
            to -= edge * (v / max(dot(edge, edge), 1e-12));
            to /= max(length(to), 1.0);
        }
        const float t = clamp(middle / max(length(edge), 1e-9), -1.0, 1.0);
        straight = .5 + (t * sqrt(1.0 - t * t) + asin(t)) * .318309886;
    }
    // Cells of the lamp, a side: a cell whose edge is straight is exact, so few do where the outline is.
    const uint cells = abs(o.bent.x) + abs(o.bent.y) + abs(o.bent.z) < .05 * length(o.on) ? 3u : 5u;
    const float each = 1.0 / float(cells);
    float sent = 0.0, lit = 0.0;
    // What `towards` says of a lamp that lies above the horizon whole, and no nearer than its size: its points are where they are asked
    // for, and their weights a short sum.
    const float3 to = l.at - spot.at;
    const float2 half = float2(l.halfU, l.halfV), rise = half * float2(dot(l.u, normal), dot(l.v, normal));
    const float high = l.kind == kCastSun ? -dot(l.away, normal) : dot(to, normal), square2 = dot(to, to);
    const float2 aside = 2.0 * half * float2(dot(to, l.u), dot(to, l.v));
    if (l.kind != kCastBall && high > abs(rise.x) + abs(rise.y) && (l.kind == kCastSun || square2 > 16.0 * dot(half, half) && (l.kind == kCastTwoSided || dot(to, l.away) < 0.0))) {
        for (uint c = 0; c < cells * cells; ++c) {
            const float2 cellAt = (float2(c % cells, c / cells) + .5) * (2.0 * each) - 1.0;
            float2 on = cellAt, by[2] = { float2(1.0, 0.0), float2(0.0, 1.0) };
            if (round) on = ontoDisc(cellAt, by);
            const float2 s = o.slope(on);
            const float far2 = dot(half * half, on * on) + (l.kind == kCastSun ? 1.0 : square2 + dot(aside, on));
            const float weight = (high + dot(rise, on)) * (l.kind == kCastSun ? rsqrt(far2) : 1.0 / (far2 * far2));
            lit += weight * litPart(o.at(on) + bow(o.bent, by, each), sqrt(square(float2(dot(s, by[0]), dot(s, by[1])) * each) + over)), sent += weight;
            if (round) straight -= litPart(middle + dot(edge, on), float2(dot(edge, by[0]), dot(edge, by[1])) * each) * (each * each);
        }
        return lit / sent + (round ? straight : 0.0);
    }
    for (uint c = 0; c < cells * cells; ++c) {
        const float2 cellAt = (float2(c % cells, c / cells) + .5) * (2.0 * each) - 1.0;
        float2 on = cellAt, by[2] = { float2(1.0, 0.0), float2(0.0, 1.0) };
        if (round) on = ontoDisc(cellAt, by);
        float far, weight;
        const float3 way = towards(l, spot.at, on, normal, far, weight);
        if (!(weight > 0.0)) continue;
        const float2 at = onLamp(l, spot.at, way, far), s = o.slope(at);
        whole = whole && length(at - on) < .05;  // the horizon cuts none of it
        lit += weight * litPart(o.at(at) + bow(o.bent, by, each), sqrt(square(float2(dot(s, by[0]), dot(s, by[1])) * each) + over)), sent += weight;
        if (round) straight -= litPart(middle + dot(edge, on), float2(dot(edge, by[0]), dot(edge, by[1])) * each) * (each * each);
    }
    return sent > 0.0 ? lit / sent + (whole ? straight : 0.0) : 1.0;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csDownLess(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
#ifdef MOVES
    sCopies = g.spare;
#endif
    if (!inList(group.x, kEdge, g.seen)) return;
    uint of;
    const uint2 id = tileAt(kEdge, group.x, of) * 8u + lane.xy;
    if (any(id >= size()) || !drawnIn(id / 8u, of)) return;
    const int2 p = int2(id);
    ShadowFrame* f = g.frame;
    const Pixel x = pixelAt(p);
    const float3 width = lessWidth(p);
    const float on = drawnOn(id);
    for (uint n = 0; n < x.count; ++n) {
        const Surface s = surfaceIn(x, p, n);
        if (!s.lit) continue;
        float2 side;
        float3 along[2];
        const Plane m = planeOf(id, keyIn(x, n), side, along);
        const About about = aboutPixel(p, m, of);
        const Spot spot = spotOf(f, id, s);
        const uint kept = ownLight(p, s.index);
        const bool3 none = notAsked(kept);  // of a lamp that gives it nothing
        float3 result = lightOf(kept), less = 0.0, known = 0.0;
        bool gathered = false;
        for (uint j = 0; j < f->lamps; ++j) {
            const Seen o = seenFrom(about, j, float2(p) + s.place);
            if (none[j] || !(o.trust > 0.0) || !everFaces(f, j, spot)) continue;
            if (!gathered) less = gatherLess<true>(p, m, width * along[1] / side.y, false, known), gathered = true;
            result[j] = shareSaid(lerp(result[j], saturate(partBy(o, castLamp(f, kMoments / 2u, j), spot) + less[j]), saturate(o.trust) * on * saturate(2.0 - abs(less[j]) / kWrong)));
        }
        keepLight(p, s.index, packLight(result, kept >> 30));
    }
}
