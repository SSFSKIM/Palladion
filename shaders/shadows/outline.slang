// The outline of what stands before a lamp, as the shared rays about a place tell it, and the shadow it draws, exactly. Part
// of shared_rays.slang, whose filter alone smears a soft edge into the full shadow and shows how few rays it holds.
//
// Where a ray crosses what stands in its way hangs on two things: where on the surface it starts (x, in pixels) and where on
// the lamp it goes (L, in half sizes). q = L + M x is that place as the lamp's point behind it is seen from the knot, M by the
// edge's width. An outline is where a conic of q is 0: a straight edge, a round one, the two sides of a bar, a corner nearly;
// and as the place where rays cross may lean, its linear part is of x and L apart: eight numbers, fitted to the rays about each
// corner of the tiles (csFit). A pixel's share by it is the part of the lamp on the lit side, with no ray's chance in it.
//
// What is drawn is that and the filtered difference between what the rays found and what the outline says of the same rays
// (csLess, csAcrossLess, csDownLess): where the outline is right the difference is none and the filter has nothing to
// smear, where it is wrong the rays correct it, and where it says little it isn't used (Outline::trust).

static const uint kKnots = 5u;  // of the lists: the corners of tiles, knot (x, y) at the pixel (8 x, 8 y)
static const uint kTerms = 8u;
struct Outline {
    float w[kTerms];  // of x / 1 pixel, y, L.x, L.y, 1, q.x q.x, q.x q.y, q.y q.y; lit where the sum is more than 0
    float4 m;         // q = L + x m.xy + y m.zw
    float trust;      // 0 to 1
    float counts;     // beside others: little where all its rays found one thing, for then it has no outline to go on
    float pad1, pad2;
};
Outline* outlineAt(uint2 knot, uint lamp) { return (Outline*)g.own + (kNodeLamps * (knot.y * tilesOf().x + knot.x) + lamp); }

// What each ray of a pixel's first surface found, where csRest asked: of each lamp four bits whether a ray was asked and four
// whether it arrived, by their turn; behind glass none.
uint marksAt(uint2 p) { return 2u * g.frame->room + p.y * size().x + p.x; }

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
    float weight;
    bool lit;
};
// `turn`: of its rays. Where only the first was asked, that; none where glass is in it.
bool toldBy(uint2 p, uint lamp, uint turn, uint marks, float light, bool again, Spot spot, float2 place, out Told o) {
    ShadowFrame* f = g.frame;
    o = {};
    if (again) {
        const uint of = marks >> (8u * lamp);
        if ((of >> turn & 1u) == 0u) return false;
        o.lit = (of >> (4u + turn) & 1u) != 0u;
    } else {
        if (turn != 0u || (light > 0.0 && light < .999)) return false;
        o.lit = light > 0.0;
    }
    const uint share = shareOf(p);
    const CastPoint a = pointFor(f, lamp, spot, pointOf(share, turn ^ firstOf(share, f->rays)));
    const CastLamp l = lampAt(f, lamp, a);
    const float2 within = spot.within.at(a.pixel);
    const float3 from = spot.start(a.pixel);
    float far;
    const float3 way = towards(l, from, a.lamp, spot.normal * sideTo(l, spot), far, o.weight);
    if (!(o.weight > 0.0)) return false;
    o.on = onLamp(l, from, way, far);
    o.at = float2(p) + place + within;
    return true;
}

// ---- The fit --------------------------------------------------------------------------------------------------------

static const uint kSamples = 800u, kSums = 50u;  // 36 of the matrix, 8 of the slope, 6 of how fast the outline's sum changes
groupshared float4 sampleOf[kSamples];  // x and y by the window's half size, L
groupshared uint sampleBits[kSamples / 16u];  // two each: whether there is one, whether it is lit
groupshared float sums[64][kSums];
groupshared float fitted[kTerms], fittedSum[kSums];
groupshared uint groupCount, groupLit, groupWrong;

void terms(float4 s, float4 by, out float t[kTerms]) {
    const float2 q = s.zw + s.x * by.xy + s.y * by.zw;
    t[0] = s.x, t[1] = s.y, t[2] = s.z, t[3] = s.w, t[4] = 1.0, t[5] = q.x * q.x, t[6] = q.x * q.y, t[7] = q.y * q.y;
}
uint cell(uint r, uint c) { return r * (r + 1u) / 2u + c; }  // c <= r
// Solves `a` x = b by Cholesky; a is lost.
void solve(inout float a[36], inout float b[kTerms]) {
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
static const uint kSteps = 12u;
static const float kSharp[kSteps] = { 1.5, 1.5, 2.5, 2.5, 4.0, 4.0, 7.0, 7.0, 12.0, 12.0, 20.0, 20.0 };
static const float kBend = .05;  // against a curve that a line would do for

[shader("compute")]
[numthreads(64, 1, 1)]
void csFit(uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    if (!inList(group.x, kKnots, g.seen)) return;
    uint lamps;
    const uint2 knot = tileAt(kKnots, group.x, lamps);
    ShadowFrame* f = g.frame;
    int2 p;
    uint2 key;
    const bool some = knotAt(knot, p, key);
    float2 side = 1.0;
    float3 part[2] = { 1.0, 1.0 };
    Plane m = {};
    if (some) m = planeOf(uint2(p), key, side, part);
    float3 widths = 0.0, met = 0.0;
    {   // the edges' mean width about it, over the blocks that listed it
        const int2 b = int2(knot) * 2, last = int2(blocks()) - 1;
        for (int y = -5; y <= 4; ++y)
            for (int x = -3; x <= 2; ++x) {
                const float3 v = edgeAt(clamp(b + int2(x, y), 0, last));
                widths += v, met += select(v > 0.0, float3(1.0), float3(0.0));
            }
        widths /= max(met, 1.0);
    }
    Spot middle = {};
    if (some) middle = spotOf(f, uint2(p), unpackSurface(key, g.s.Load(int3(p, 0)), kFirstSurface));
    for (uint j = 0; j < f->lamps; ++j) {
        if ((lamps >> j & 1u) == 0u) continue;
        const CastLamp l = castLamp(f, 0u, j);
        Outline o = {};
        if (!some || !(widths[j] > 0.0) || !hasOutline(l) || !everFaces(f, j, middle)) {
            if (at == 0u) *outlineAt(knot, j) = o;
            continue;
        }
        const float2 wide = widths[j] * float2(part[0][j], part[1][j]) / side;
        const bool both = min(wide.x, wide.y) < 10.0;  // a narrow edge by both rays of the pixels near it
        const float2 reach = both ? float2(10.0) : clamp(wide * .3, 14.0, 24.0);
        const float2 mx = movesBy(l, middle.at, middle.across, widths[j]), my = movesBy(l, middle.at, middle.down, widths[j]);
        const float4 by = float4(mx * reach.x, my * reach.y);
        if (at == 0u) groupCount = 0u, groupLit = 0u, groupWrong = 0u;
        if (at < kSamples / 16u) sampleBits[at] = 0u;
        GroupMemoryBarrierWithGroupSync();
        uint count = 0u, lit = 0u;
        for (uint n = at; n < (both ? 800u : 784u); n += 64u) {
            const uint row = both ? 20u : 28u, i = n % row, k = n / row % row;
            const uint turn = both ? n / 400u : i + k & 1u;
            const int2 q = p + int2(floor((float2(i, k) + .5) / float(row) * 2.0 * reach - reach));
            if (any(q < 0) || any(q >= int2(size()))) continue;
            const uint2 of = g.k.Load(int3(q, 0));
            if (!onPlane(m, q, of)) continue;
            const Surface s = unpackSurface(of, g.s.Load(int3(q, 0)), kFirstSurface);
            if (!s.lit || (lightsOf(f, s.triangle) >> j & 1u) == 0u) continue;
            const Spot spot = spotOf(f, uint2(q), s);
            if (!everFaces(f, j, spot)) continue;
            const bool again = (read(width, q) & kWeighs) != 0u;
            const uint marks = again ? g.spare[marksAt(uint2(q))] : 0u;
            Told t;
            if (!toldBy(uint2(q), j, again ? turn : 0u, marks, lightOf(read(light, q))[j], again, spot, s.place, t)) continue;
            sampleOf[n] = float4((t.at - (float2(p) + .5)) / reach, t.on);
            InterlockedOr(sampleBits[n / 16u], (t.lit ? 3u : 1u) << (2u * (n & 15u)));
            ++count, lit += t.lit ? 1u : 0u;
        }
        InterlockedAdd(groupCount, count), InterlockedAdd(groupLit, lit);
        GroupMemoryBarrierWithGroupSync();
        const uint all = groupCount, shone = groupLit;
        o.m = float4(mx, my);
        if (all < 64u || shone == 0u || shone == all) {
            if (at == 0u) {
                o.w[4] = shone == 0u ? -1000.0 : 1000.0, o.trust = all < 64u ? 0.0 : 1.0, o.counts = .05;
                *outlineAt(knot, j) = o;
            }
            continue;
        }
        for (uint step = 0; step <= kSteps; ++step) {  // the first is a plain fit to -1 and 1
            float a[kSums];
            [ForceUnroll] for (uint c = 0; c < kSums; ++c) a[c] = 0.0;
            float w[kTerms];
            [ForceUnroll] for (uint c = 0; c < kTerms; ++c) w[c] = fitted[c];
            for (uint n = at; n < kSamples; n += 64u) {
                const uint bits = sampleBits[n / 16u] >> (2u * (n & 15u)) & 3u;
                if (bits == 0u) continue;
                const float4 s = sampleOf[n];
                float t[kTerms];
                terms(s, by, t);
                const float weight = clamp(1.5 - length(s.xy), .2, 1.0), v = (bits & 2u) != 0u ? 1.0 : 0.0;
                float slope, bend;
                if (step == 0u) slope = -(2.0 * v - 1.0) * weight, bend = weight;
                else {
                    float sum = 0.0;
                    [ForceUnroll] for (uint c = 0; c < kTerms; ++c) sum += w[c] * t[c];
                    const float is = 1.0 / (1.0 + exp(-clamp(sum, -30.0, 30.0)));
                    slope = (is - v) * weight, bend = is * (1.0 - is) * weight;
                }
                [ForceUnroll] for (uint r = 0; r < kTerms; ++r) {
                    [ForceUnroll] for (uint c = 0; c <= r; ++c) a[cell(r, c)] += bend * t[r] * t[c];
                    a[36u + r] += slope * t[r];
                }
                const float2 q = s.zw + s.x * by.xy + s.y * by.zw;
                const float near = step == 0u ? 1.0 : bend + 1e-6;
                a[44] += near, a[45] += near * q.x, a[46] += near * q.y, a[47] += near * q.x * q.x, a[48] += near * q.x * q.y, a[49] += near * q.y * q.y;
            }
            [ForceUnroll] for (uint c = 0; c < kSums; ++c) sums[at][c] = a[c];
            GroupMemoryBarrierWithGroupSync();
            if (at < kSums) {
                float sum = 0.0;
                for (uint k = 0; k < 64u; ++k) sum += sums[k][at];
                fittedSum[at] = sum;
            }
            GroupMemoryBarrierWithGroupSync();
            if (at == 0u) {
                float h[36], b[kTerms];
                [ForceUnroll] for (uint c = 0; c < 36u; ++c) h[c] = fittedSum[c];
                [ForceUnroll] for (uint c = 0; c < kTerms; ++c) {
                    const bool bent = c > 4u;
                    b[c] = -fittedSum[36u + c] - (step > 0u && bent ? kBend * w[c] : 0.0);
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
                    const float n0 = fittedSum[44], n1 = fittedSum[45], n2 = fittedSum[46], xx = fittedSum[47], xy = fittedSum[48], yy = fittedSum[49];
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
        for (uint n = at; n < kSamples; n += 64u) {
            const uint bits = sampleBits[n / 16u] >> (2u * (n & 15u)) & 3u;
            if (bits == 0u) continue;
            float t[kTerms], sum = 0.0;
            terms(sampleOf[n], by, t);
            [ForceUnroll] for (uint c = 0; c < kTerms; ++c) sum += w[c] * t[c];
            wrong += (sum > 0.0) != ((bits & 2u) != 0u) ? 1u : 0u;
        }
        InterlockedAdd(groupWrong, wrong);
        GroupMemoryBarrierWithGroupSync();
        if (at == 0u) {
            [ForceUnroll] for (uint c = 0; c < kTerms; ++c) o.w[c] = w[c];
            o.w[0] /= reach.x, o.w[1] /= reach.y;
            const float less = max(float(min(shone, all - shone)) / float(all), .02);
            o.counts = 1.0;
            o.trust = saturate(2.0 - 8.0 * float(groupWrong) / float(all) / less);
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
    float part(uint k, uint lamp) {
        Outline* o = outlineAt(knot[k], lamp);
        return near[k] * o->trust * o->counts;
    }
};
About aboutPixel(int2 p, uint2 key) {
    About o;
    const float2 at = (float2(p) + .5) / 8.0;
    const uint2 first = uint2(at), last = tilesOf() - 1u;
    const float2 t = at - float2(first);
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        const uint2 step = uint2(k & 1u, k >> 1);
        o.knot[k] = min(first + step, last);
        o.near[k] = (step.x != 0u ? t.x : 1.0 - t.x) * (step.y != 0u ? t.y : 1.0 - t.y);
        int2 q;
        uint2 of;
        o.from[k] = 0.0;
        if (!knotAt(o.knot[k], q, of)) o.near[k] = 0.0;
        else {
            float2 side;
            float3 part[2];
            if (!onPlane(planeOf(uint2(q), of, side, part), p, key)) o.near[k] = 0.0;
            o.from[k] = float2(q) + .5;
        }
    }
    return o;
}
float sumOf(Outline* o, float2 x, float2 on) {
    const float2 q = on + x.x * o->m.xy + x.y * o->m.zw;
    return o->w[0] * x.x + o->w[1] * x.y + o->w[2] * on.x + o->w[3] * on.y + o->w[4] + o->w[5] * q.x * q.x + o->w[6] * q.x * q.y + o->w[7] * q.y * q.y;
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

[shader("compute")]
[numthreads(8, 8, 1)]
void csLess(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    if (!inList(group.x, kNear, g.seen)) return;
    const uint2 id = tileAt(kNear, group.x) * 8u + lane.xy;
    if (any(id >= size())) return;
    const int2 p = int2(id);
    ShadowFrame* f = g.frame;
    const uint2 key = g.k.Load(int3(p, 0));
    float3 less = 0.0;
    bool3 known = false;
    if (key.y >> 28 != 0u) {
        const Surface s = unpackSurface(key, g.s.Load(int3(p, 0)), kFirstSurface);
        if (s.lit) {
            const Spot spot = spotOf(f, id, s);
            const About about = aboutPixel(p, key);
            const bool again = (read(width, p) & kWeighs) != 0u;
            const uint marks = again ? g.spare[marksAt(id)] : 0u;
            const float3 light = lightOf(read(light, p));
            for (uint j = 0; j < f->lamps; ++j) {
                if (!everFaces(f, j, spot)) continue;
                float all = 0.0;
                [ForceUnroll] for (uint k = 0; k < 4; ++k) all += about.part(k, j);
                if (all < 1e-3) continue;
                float sent = 0.0, off = 0.0;
                for (uint t = 0; t < f->rays; ++t) {
                    Told told;
                    if (!toldBy(id, j, t, marks, light[j], again, spot, s.place, told)) continue;
                    float says = 0.0;
                    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
                        Outline* o = outlineAt(about.knot[k], j);
                        if (sumOf(o, told.at - about.from[k], told.on) > 0.0) says += about.part(k, j);
                    }
                    off += told.weight * ((told.lit ? 1.0 : 0.0) - says / all), sent += told.weight;
                }
                if (sent > 0.0) less[j] = off / sent, known[j] = true;
            }
        }
    }
    write(between, p, packLess(less, known));
}

// A mean of the differences over half an edge's width to each side, which have no edge of their own to keep, and over so many
// pixels at most.
static const float kWider = .5, kFarLess = 9.0;
float3 gatherLess<let down : bool>(int2 p, Plane m, float3 reach, bool mine, out float3 known) {
    const int2 way = down ? int2(0, 1) : int2(1, 0);
    float3 all = 0.0, sum = 0.0;
    const float3 wide = clamp(reach * kWider, 1.0, kFarLess);
    const int far = int(ceil(max(wide.x, max(wide.y, wide.z)) - .5));
    for (int t = -far; t <= far; ++t) {
        const int2 q = p + way * t;
        if (any(q < 0) || any(q >= int2(size()))) continue;
        float w = 1.0;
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
    const uint2 id = tileAt(kNear, group.x) * 8u + lane.xy;
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const uint2 key = g.k.Load(int3(p, 0));
    uint result = 0u;
    if (key.y >> 28 != 0u) {
        float2 side;
        float3 along[2], known;
        const Plane m = planeOf(id, key, side, along);
        const float3 v = gatherLess<false>(p, m, widthNear(p) * along[0] / side.x, true, known);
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
static const uint kCells = 8u;  // of the lamp, a side

[shader("compute")]
[numthreads(8, 8, 1)]
void csDownLess(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    if (!inList(group.x, kEdge, g.seen)) return;
    const uint2 id = tileAt(kEdge, group.x) * 8u + lane.xy;
    if (any(id >= size())) return;
    const int2 p = int2(id);
    ShadowFrame* f = g.frame;
    const Pixel x = pixelAt(p);
    const float3 width = widthNear(p);
    for (uint n = 0; n < x.count; ++n) {
        const Surface s = surfaceIn(x, p, n);
        if (!s.lit) continue;
        const uint2 key = keyIn(x, n);
        const About about = aboutPixel(p, uint2(key.x, key.y | 1u << 28));
        const Spot spot = spotOf(f, id, s);
        const uint kept = ownLight(p, s.index);
        float3 result = lightOf(kept), less = 0.0, known = 0.0;
        bool gathered = false;
        for (uint j = 0; j < f->lamps; ++j) {
            float all = 0.0, trust = 0.0;
            [ForceUnroll] for (uint k = 0; k < 4; ++k) all += about.part(k, j), trust += about.near[k] * outlineAt(about.knot[k], j)->trust;
            if (all < 1e-3 || !everFaces(f, j, spot)) continue;
            if (!gathered) {
                float2 side;
                float3 along[2];
                const Plane m = planeOf(id, key, side, along);
                less = gatherLess<true>(p, m, width * along[1] / side.y, false, known), gathered = true;
            }
            const CastLamp l = castLamp(f, 0u, j);
            const bool round = pointsFor(l) == 0u;
            const float3 normal = spot.normal * sideTo(l, spot);
            const float2 at = float2(p) + s.place;
            // Each outline with this pixel's place put in: a constant, a slope, and the square terms, by L.
            float base[4];
            float2 slope[4], over[4];  // and by how much it changes over half the pixel, which the light is a mean of
            [ForceUnroll] for (uint k = 0; k < 4; ++k) {
                Outline* o = outlineAt(about.knot[k], j);
                const float2 d = at - about.from[k], q = d.x * o->m.xy + d.y * o->m.zw;
                base[k] = sumOf(o, d, 0.0);
                const float2 bends = float2(2.0 * o->w[5] * q.x + o->w[6] * q.y, o->w[6] * q.x + 2.0 * o->w[7] * q.y);
                slope[k] = float2(o->w[2], o->w[3]) + bends;
                over[k] = .5 * float2(o->w[0] + dot(bends, o->m.xy), o->w[1] + dot(bends, o->m.zw));
            }
            // Of a round lamp the cells are a little off, .006 at most, which shows in the dark. By a straight edge the part is known:
            // so how far off they are for the straight edge that the outline is nearly is taken from them.
            float3 edge[4] = { float3(0.0), float3(0.0), float3(0.0), float3(0.0) };  // its slope, and its sum at the middle
            float straight = 0.0;
            bool whole = round;
            if (round) [ForceUnroll] for (uint k = 0; k < 4; ++k) {
                Outline* o = outlineAt(about.knot[k], j);
                const float3 bent = float3(o->w[5], o->w[6], o->w[7]);
                float2 to = 0.0;
                [ForceUnroll] for (uint turn = 0; turn < 3; ++turn) {
                    const float2 s2 = slope[k] + float2(2.0 * bent.x * to.x + bent.y * to.y, bent.y * to.x + 2.0 * bent.z * to.y);
                    const float v = base[k] + dot(slope[k], to) + bent.x * to.x * to.x + bent.y * to.x * to.y + bent.z * to.y * to.y;
                    edge[k] = float3(s2, v - dot(s2, to));
                    to -= s2 * (v / max(dot(s2, s2), 1e-12));
                    to /= max(length(to), 1.0);
                }
                const float t = clamp(edge[k].z / max(length(edge[k].xy), 1e-9), -1.0, 1.0);
                straight += about.part(k, j) * (.5 + (t * sqrt(1.0 - t * t) + asin(t)) * .318309886);
            }
            float sent = 0.0, lit = 0.0;
            for (uint c = 0; c < kCells * kCells; ++c) {
                const float2 cellAt = (float2(c % kCells, c / kCells) + .5) * (2.0 / float(kCells)) - 1.0;
                float2 on = cellAt, by[2] = { float2(1.0, 0.0), float2(0.0, 1.0) };
                if (round) on = ontoDisc(cellAt, by);
                float far, weight;
                const float3 way = towards(l, spot.at, on, normal, far, weight);
                if (!(weight > 0.0)) continue;
                const float2 to = onLamp(l, spot.at, way, far);
                whole = whole && length(to - on) < .05;  // the horizon cuts none of it
                float part = 0.0;
                [ForceUnroll] for (uint k = 0; k < 4; ++k) {
                    const float near = about.part(k, j);
                    if (near <= 0.0) continue;
                    Outline* o = outlineAt(about.knot[k], j);
                    const float3 bent = float3(o->w[5], o->w[6], o->w[7]);
                    const float v = base[k] + dot(slope[k], to) + bent.x * to.x * to.x + bent.y * to.x * to.y + bent.z * to.y * to.y;
                    const float2 s2 = slope[k] + float2(2.0 * bent.x * to.x + bent.y * to.y, bent.y * to.x + 2.0 * bent.z * to.y);
                    part += near * litPart(v, sqrt(square(float2(dot(s2, by[0]), dot(s2, by[1])) / float(kCells)) + square(over[k])));
                    if (round) straight -= near * litPart(edge[k].z + dot(edge[k].xy, on), float2(dot(edge[k].xy, by[0]), dot(edge[k].xy, by[1])) / float(kCells)) / float(kCells * kCells);
                }
                lit += weight * part / all, sent += weight;
            }
            if (sent > 0.0) result[j] = lerp(result[j], saturate(lit / sent + (whole ? straight / all : 0.0) + less[j]), saturate(trust));
        }
        keepLight(p, s.index, packLight(result, kept >> 30));
    }
}
