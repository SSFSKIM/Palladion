// The form's passes on a card, to know what they cost and that they give what the processor gives. card.py runs them; GLOW.md
// says what each is. Names follow glow.cpp.
static const float PI = 3.14159265;
struct Cell {
    float4 mid;    // middle, size
    float4 light;  // sum of emission times area, and as one number
    float4 cov0;   // xx yy zz xy
    float4 cov1;   // xz yz, bend, even
    float4 n;      // mean normal; area
    float4 nn0;    // xx yy zz xy
    float2 nn1;    // xz yz
    uint skip;     // the next cell where this one is taken whole
    uint map;      // which map; bit 30: it is this very cell's; bit 31: a finest cell
    uint id, first, count, mapOf;
};
struct Box { float3 low, high; };
struct Tri { float3 a, b, c, e; };
struct Args {
    uint2 size;
    uint cells, own, ways, kept, atlas, raysOfMap;
    float open, corners, sharp, astride, close, near;
    uint rays, ownRays;
    float reach, widest, bend, sure, dense, least, few;
};
ConstantBuffer<Args> g;
StructuredBuffer<Cell> cells;
StructuredBuffer<Box> boxes;
StructuredBuffer<Tri> tris;
StructuredBuffer<float3> points;
StructuredBuffer<uint> npoints;
RaytracingAccelerationStructure rest, body;
Texture2D<float4> sends;   // of all maps, each 8 x 8 with a border of one: the light that gets out, and what more reaches a place before the part that hides it
Texture2D<float> hidden;   // that times how far off that part is
SamplerState linear_;
Texture2D<float4> tAt, tG, tN;  // place and whether anything is there, true and smooth normal
RWTexture2D<float4> oWhole;     // matte light, all of it as one number
RWTexture2D<float4> oNear;      // how much of it is close; how wide its light is seen, by the pixel's step to the right and down, in steps
RWTexture2D<float4> oAsked, oSeen;  // of the rays, by channel; with the first the sum of how narrow edges are and with the second how many rays were stopped
RWTexture2D<float> oCount;
RWTexture2D<float2> oWide;      // the filter's half widths
Texture2D<float4> tWhole, tNear, tAsked, tSeen;
Texture2D<float> tCount;
Texture2D<float2> tWide;
RWTexture2D<float4> oLit;
struct Block { float3 at; float asked; float3 n; float seen; float count, is, narrow, stopped; };
RWStructuredBuffer<Block> blocksOut;
StructuredBuffer<Block> blocks;
RWTexture2D<float2> oBend;
Texture2D<float2> tBend;
RWStructuredBuffer<float4> mapOut;
RWStructuredBuffer<uint> counts;
RWStructuredBuffer<uint> list;
StructuredBuffer<uint> listed;

float grey(float3 c) { return dot(c, float3(.34, .46, .20)); }
uint hash(uint a) { a ^= a >> 16; a *= 0x7feb352du; a ^= a >> 15; a *= 0x846ca68bu; a ^= a >> 16; return a; }
float turned(uint i) { return float(hash(i) >> 8) * (1.0 / 16777216.0); }
float radical(uint i) { return float(reversebits(i)) * (1.0 / 4294967296.0); }
float second(uint i) { uint o = 0; for (uint v = 0x80000000u; i != 0; i >>= 1, v ^= v >> 1) if ((i & 1) != 0) o ^= v; return float(o) * (1.0 / 4294967296.0); }
uint share(uint2 p) { uint o = 0; for (uint k = 0; k < 6; ++k) o |= (p.x >> k & 1) << (2 * k) | (p.y >> k & 1) << (2 * k + 1); return o; }
float form(float4 a, float2 b, float3 d) { return a.x * d.x * d.x + a.y * d.y * d.y + a.z * d.z * d.z + 2 * (a.w * d.x * d.y + b.x * d.x * d.z + b.y * d.y * d.z); }
float2 octaOf(float3 d) { d /= abs(d.x) + abs(d.y) + abs(d.z); if (d.z < 0) d.xy = (1 - abs(d.yx)) * select(d.xy < 0, float2(-1), float2(1)); return d.xy * .5 + .5; }
float3 octa(float2 u) { u = 2 * u - 1; float3 o = float3(u, 1 - abs(u.x) - abs(u.y)); if (o.z < 0) o.xy = (1 - abs(o.yx)) * select(o.xy < 0, float2(-1), float2(1)); return normalize(o); }

float3 letsOut(uint map, float3 to, float far, float even) {
    const float w = float(g.ways);
    const float2 u = octaOf(to) * w;  // in the map's texels
    const uint across = g.atlas / (g.ways + 2);
    const float2 at = (float2(map % across, map / across) * (w + 2) + 1 + u) / float(g.atlas);
    const float4 s = sends.SampleLevel(linear_, at, 0);
    // what the mean of the four directions falls short of one: a flat face's cosine is that much too small
    const float2 q = u - .5, f = frac(q), c = floor(q) + .5;
    float3 way = 0;
    for (uint k = 0; k < 4; ++k) { const float2 z = float2(k & 1, k >> 1); float2 p = c + z; if (p.x < 0 || p.x > w) p = float2(clamp(p.x, .5, w - .5), w - p.y); if (p.y < 0 || p.y > w) p = float2(w - p.x, clamp(p.y, .5, w - .5)); way += octa(p / w) * (lerp(1 - f.x, f.x, z.x) * lerp(1 - f.y, f.y, z.y)); }
    const float full = 1 + (1 - even) * (1 / length(way) - 1);
    float3 o = s.rgb * full;
    if (s.w <= 0) return o;
    const float off = hidden.SampleLevel(linear_, at, 0) / s.w, t = saturate(1.5 - far / off * 1.5), more = s.w * full * t * t * (3 - 2 * t), have = grey(o);
    return more > 0 ? (have > 0 ? o * (1 + more / have) : float3(more)) : o;
}
float facesOf(Cell q, float3 to) {
    const float even = q.cov1.w, two = max(form(q.nn0, q.nn1, to) * (1 - even), 0), all = q.cov1.z * sqrt(two), up = -dot(q.n.xyz, to);
    return even + max(up, 0) + .5 * max(all - abs(up), 0) * exp(-.7 * up * up / max(two - up * up, 1e-9));
}
float cornersLight(Tri t, float3 at, float3 n) {
    float3 q[3] = {t.a - at, t.b - at, t.c - at}, p[4];
    if (dot(q[0], cross(t.b - t.a, t.c - t.a)) >= 0) return 0;
    uint k = 0;
    for (uint i = 0; i < 3; ++i) { const float3 a = q[i], b = q[(i + 1) % 3]; const float da = dot(a, n), db = dot(b, n); if (da > 0 && k < 4) p[k++] = a; if (da * db < 0 && k < 4) p[k++] = a + (b - a) * (da / (da - db)); }
    if (k < 3) return 0;
    float sum = 0;
    for (uint i = 0; i < k; ++i) { const float3 a = normalize(p[i]), b = normalize(p[(i + 1) % k]), c = cross(a, b); const float s = length(c); if (s > 1e-9) sum += atan2(s, dot(a, b)) * dot(n, c) / s; }
    return max(-sum, 0) / (2 * PI);
}
struct Part { float3 m; float out, close; float3 to; float far; };
// One cell's light at a place, as sumCells has it.
bool part(uint i, Cell k, float3 at, float3 n, out Part o) {
    o = {};
    const float3 d = k.mid.xyz - at;
    const float d2 = dot(d, d), dist = sqrt(max(d2, 1e-12)), size = k.mid.w;
    const float3 to = d / dist;
    const bool mapped = (k.map >> 30 & 1) != 0, leaf = (k.map >> 31) != 0;
    const float faces = facesOf(k, to);
    if (faces <= 1e-6) return false;
    o.close = (k.map & 0x3fffffff) < g.own ? saturate(2 - 2 * dist / g.close) : 0;
    float3 light = letsOut(k.map & 0x3fffffff, -to, dist, k.cov1.w);
    float by = 1;
    if (mapped) { const float most = k.light.w * faces, has = grey(light); if (has > most) light *= most / has;
        if (o.close > 0) { const float have = max(grey(light), 1e-20); by = saturate(have / max(most, 1e-20)); light = lerp(light * (most / have), k.light.rgb * faces, o.close); } }
    else { const Cell u = cells[k.mapOf]; by = saturate(grey(light) / max(u.light.w * facesOf(u, to), 1e-20)); light = k.light.rgb * faces; }
    const float h = dot(d, n), sg = sqrt(max(form(k.cov0, k.cov1.xy, n), 0)) * 1.7320508 + 1e-9;
    const Box b = boxes[i];
    const float3 half_ = (b.high - b.low) * .5;
    const float c = dot((b.high + b.low) * .5 - at, n), r = dot(abs(n), half_), high = min(h + sg, c + r), low = max(h - sg, c - r);
    const float up = low >= 0 ? h : high <= 0 ? 0 : high * high / (2 * max(high - low, 1e-9));
    float solid;
    if (mapped) {
        const float3 cd = float3(k.cov0.x * d.x + k.cov0.w * d.y + k.cov1.x * d.z, k.cov0.w * d.x + k.cov0.y * d.y + k.cov1.y * d.z, k.cov1.x * d.x + k.cov1.y * d.y + k.cov0.z * d.z);
        const float e = (7.5 * dot(d, cd) / d2 - 1.5 * size * size) / d2 - (h > sg ? 3 * dot(n, cd) / (h * d2) : 0);
        solid = clamp(1 + e, .4, 1.6) / d2;
    } else solid = 1 / (d2 + max(k.n.w * faces / PI, size * size));
    o.m = light * (solid * up / dist / PI);
    if (leaf && size / dist > g.corners) {
        float3 sum = 0;
        for (uint t = k.first; t < k.first + k.count; ++t) sum += tris[t].e * cornersLight(tris[t], at, n);
        o.m = lerp(o.m, sum, min((size / dist / g.corners - 1) * 2, 1));
    }
    o.out = by, o.to = to, o.far = dist;
    o.m *= by + (1 - by) * o.close;
    return grey(o.m) > 0;
}
bool finer(uint i, Cell k, float3 at, float3 n) {
    if ((k.map >> 31) != 0) return false;
    float ratio = k.mid.w / max(length(k.mid.xyz - at), 1e-9);
    if (ratio > g.open) return true;
    if (ratio * g.astride <= g.open) return false;
    const Box b = boxes[i];
    return abs(dot((b.high + b.low) * .5 - at, n)) < dot(abs(n), (b.high - b.low) * .5);
}

float3 side(int2 p, int2 by, float3 at, float3 n) {
    for (int k = 1; k >= -1; k -= 2) { const int2 q = p + by * k; if (any(q < 0) || any(q >= int2(g.size))) continue; const float4 x = tAt[q]; if (x.w == 0) continue; const float3 d = x.xyz - at; if (abs(dot(d, n)) < .35 * length(d) + 1e-5) return d * k; }
    return 0;
}

// The light with nothing else in the way.
[shader("compute")] [numthreads(8, 8, 1)]
void csSum(uint3 id : SV_DispatchThreadID) {
    const float4 at = tAt[id.xy];
    if (at.w == 0) { oWhole[id.xy] = 0, oNear[id.xy] = 0; return; }
    const float3 n = tN[id.xy].xyz;
    float3 m = 0, way = 0, w0 = 0, w1 = 0;
    float close = 0, sum = 0;
    for (uint i = 0; i < g.cells;) {
        const Cell k = cells[i];
        if (finer(i, k, at.xyz, n)) { ++i; continue; }
        Part p;
        if (part(i, k, at.xyz, n, p)) {
            const float c = grey(p.m), f = c / max(p.far * p.far, 1e-9);
            m += p.m, sum += c, close += p.close * c, way += p.to * c;
            w0 += p.to * p.to * c + k.cov0.xyz * f, w1 += p.to.xxy * p.to.yzz * c + float3(k.cov0.w, k.cov1.xy) * f;
        }
        i = k.skip;
    }
    oWhole[id.xy] = float4(m, sum);
    const float by = 1 / max(sum, 1e-20);
    way *= by, w0 = w0 * by - way * way, w1 = w1 * by - way.xxy * way.yzz;
    const float3 g_ = tG[id.xy].xyz;
    const float3 ax = side(int2(id.xy), int2(1, 0), at.xyz, g_), ay = side(int2(id.xy), int2(0, 1), at.xyz, g_);
    const float lx = length(ax), ly = length(ay);
    oNear[id.xy] = float4(close * by, lx > 0 ? 3.46 * sqrt(max(form(float4(w0, w1.x), w1.yz, ax / lx), 1e-10)) / lx : 0, ly > 0 ? 3.46 * sqrt(max(form(float4(w0, w1.x), w1.yz, ay / ly), 1e-10)) / ly : 0, 1.5 * max(lx, ly) + 1e-4);
}

float brings(uint i, float3 x, float3 n) {
    const Cell k = cells[i];
    const float3 d = k.mid.xyz - x;
    const float d2 = max(dot(d, d), 1e-8), far = sqrt(d2);
    const float3 to = d / far;
    const float s = (k.map >> 30 & 1) != 0 ? grey(letsOut(k.map & 0x3fffffff, -to, far, 0)) : k.light.w * facesOf(k, to);
    return s * (max(dot(to, n), 0) + .3 * k.mid.w / far) / d2;
}
float sendsTo(Tri t, float3 x, float3 n, float size) { const float3 d = t.a - x; const float d2 = max(dot(d, d), 1e-8); return grey(t.e) * max(-dot(cross(t.b - t.a, t.c - t.a), d), 0) * (max(dot(d, n), 0) + .1 * size) / (d2 * d2); }
float3 placeIn(uint i, float u, float3 x, float3 n, bool close) {
    if ((cells[i].map & 0x3fffffff) < g.own && !close) i = cells[i].mapOf;
    [loop] for (;;) {
        const Cell k = cells[i];
        if ((k.map >> 31) != 0) { if (close) break; }
        if (!close && (k.map >> 30 & 1) != 0 && (k.map & 0x3fffffff) < g.own) {
            const uint2 q = min(uint2(octaOf(normalize(x - k.mid.xyz)) * g.ways), g.ways - 1);
            const uint at = ((k.map & 0x3fffffff) * g.ways + q.y) * g.ways + q.x, many = npoints[at];
            if (many == 0) return k.mid.xyz;
            float by[8], sum = 0;
            for (uint j = 0; j < many; ++j) { const float3 d = points[at * g.kept + j] - x; const float d2 = max(dot(d, d), 1e-8); by[j] = max(dot(d, n), 0) / (d2 * sqrt(d2)), sum += by[j]; }
            uint j = min(uint(u * many), many - 1);
            if (sum > 0) { u *= sum; for (j = 0; j + 1 < many && u >= by[j]; ++j) u -= by[j]; }
            return points[at * g.kept + j];
        }
        const uint l = i + 1, r = cells[l].skip;
        const float a = brings(l, x, n), e = brings(r, x, n), f = a + e > 0 ? a / (a + e) : .5;
        if (u < f) u /= f, i = l; else u = (u - f) / max(1 - f, 1e-9), i = r;
        u = min(u, .999999);
    }
    const Cell k = cells[i];
    float all = 0;
    for (uint t = k.first; t < k.first + k.count; ++t) all += sendsTo(tris[t], x, n, k.mid.w);
    u *= all;
    for (uint t = k.first; t < k.first + k.count; ++t) { const float p = sendsTo(tris[t], x, n, k.mid.w); if (u < p || t + 1 == k.first + k.count) return (tris[t].a + tris[t].b + tris[t].c) / 3; u -= p; }
    return k.mid.xyz;
}
float meets(RaytracingAccelerationStructure s, float3 o, float3 d, float near, float far) {
    RayDesc r = {o, near, d, max(far, near)};
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(s, RAY_FLAG_FORCE_OPAQUE, 0xff, r);
    q.Proceed();
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? q.CommittedRayT() : 1e30;
}
// About `many` cells of a place asked; as ask in glow.cpp.
struct Heard { float3 asked, seen; float narrow, stopped, count; };
Heard ask(uint2 px, float many, uint salt) {
    const float3 at = tAt[px].xyz, n = tN[px].xyz, gn = tG[px].xyz, from = at + gn * 1e-4;
    const float all = tWhole[px].w;
    const uint sh = share(px);
    const float r0 = radical(sh), r1 = second(sh);
    Heard o = {};
    for (uint i = 0; i < g.cells;) {
        const Cell k = cells[i];
        if (finer(i, k, at, n)) { ++i; continue; }
        Part p;
        if (part(i, k, at, n, p)) {
            const float c = grey(p.m) / all, want = many * c, t = frac(r0 + turned(k.id ^ salt));
            const float3 tint = p.m / max(grey(p.m), 1e-20);
            for (uint r = 0; r < 64 && float(r) + t < want; ++r) {
                const float3 to = placeIn(i, frac(r1 + turned((k.id ^ salt) + 7) + r * .618034), at, n, p.close > 0) - from;
                const float far = length(to), weight = c / min(want, 1) / (want > 1 ? ceil(want - t) : 1);
                const float3 d = to / far;
                if (dot(d, n) <= 0) continue;
                const float gl = dot(gn, d);
                const float3 e = gl > 0 ? d : normalize(d - gn * (gl - 1e-4));
                float hit = meets(rest, from, e, 1e-4, max(far - (p.close > 0 ? .0002 * far : g.near), 2e-4)), open = hit < 1e29 ? 0 : 1;
                if (open > 0 && p.close > 0) { const float self = meets(body, from, e, 0, far * .9998 - 1e-5); if (self < 1e29) hit = self, open = p.out * (1 - p.close) / (p.out + (1 - p.out) * p.close); }
                o.asked += tint * weight, o.seen += tint * (weight * open), o.count += 1;
                if (hit < 1e29) o.narrow += 1 / max(hit, 1e-4) - 1 / far, o.stopped += 1;
            }
        }
        i = k.skip;
    }
    return o;
}
void write(uint2 p, Heard o) { oAsked[p] = float4(o.asked, o.narrow), oSeen[p] = float4(o.seen, o.stopped), oCount[p] = o.count; }
[shader("compute")] [numthreads(8, 8, 1)]
void csFirst(uint3 id : SV_DispatchThreadID) { Heard o = {}; if (tAt[id.xy].w > 0 && tWhole[id.xy].w > 0) o = ask(id.xy, 1, 0); write(id.xy, o); }

// The tiles of 8 x 8 about which first rays disagree.
[shader("compute")] [numthreads(1, 1, 1)]
void csNeed(uint3 id : SV_DispatchThreadID) {
    const int2 size = int2(g.size);
    bool open = false, stopped = false;
    for (int y = -6; y < 14; ++y) for (int x = -6; x < 14; ++x) { const int2 p = int2(id.xy) * 8 + int2(x, y); if (any(p < 0) || any(p >= size)) continue; if (tCount[p] > 0) open |= tSeen[p].y > 0, stopped |= tSeen[p].w > 0; }
    if (open && stopped) { uint i; InterlockedAdd(counts[0], 1, i); list[i] = id.x | id.y << 16; }
}
[shader("compute")] [numthreads(8, 8, 1)]
void csRest(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    const uint t = listed[group.x];
    const uint2 p = uint2(t & 0xffff, t >> 16) * 8 + lane.xy;
    if (any(p >= g.size) || tAt[p].w == 0 || tWhole[p].w <= 0) return;
    write(p, ask(p, float(g.rays), 0));
}
// How far a share may be told, as the rays themselves say. By blocks of 4 x 4 pixels: what was asked and seen on the block's own surface.
static const uint2 kFrom[4] = {uint2(1, 1), uint2(2, 2), uint2(3, 0), uint2(0, 3)};
[shader("compute")] [numthreads(8, 8, 1)]
void csBlocks(uint3 id : SV_DispatchThreadID) {
    Block o = {};
    float step = 0;
    for (uint k = 0; k < 4 && o.is == 0; ++k) {
        const uint2 p = id.xy * 4 + kFrom[k];
        if (any(p >= g.size) || tAt[p].w == 0 || tWhole[p].w <= 0) continue;
        o.is = 1, o.at = tAt[p].xyz, o.n = tN[p].xyz, step = tNear[p].w;
    }
    for (uint k = 0; k < 16; ++k) {
        const uint2 p = id.xy * 4 + uint2(k & 3, k >> 2);
        if (any(p >= g.size)) continue;
        const float4 a = tAsked[p], s = tSeen[p];
        o.narrow += a.w, o.stopped += s.w;
        if (o.is == 0 || tAt[p].w == 0 || abs(dot(tAt[p].xyz - o.at, o.n)) > step || dot(tN[p].xyz, o.n) < .9) continue;
        o.asked += grey(a.rgb), o.seen += grey(s.rgb), o.count += tCount[p];
    }
    blocksOut[id.y * ((g.size.x + 3) / 4) + id.x] = o;
}
// asked, seen, count over blocks lo to hi away along an axis and `across` to its sides
float3 band(int2 at, Block o, int2 along, int lo, int hi, int across) {
    const int2 size = (int2(g.size) + 3) / 4;
    float3 t = 0;
    for (int a = lo; a <= hi; ++a) for (int c = -across; c <= across; ++c) {
        const int2 p = at + along * a + along.yx * c;
        if (any(p < 0) || any(p >= size)) continue;
        const Block q = blocks[p.y * size.x + p.x];
        if (q.is == 0 || dot(q.n, o.n) < .9) continue;
        const float3 d = q.at - o.at;
        if (abs(dot(d, o.n)) > .12 * length(d) + 1e-3) continue;
        t += float3(q.asked, q.seen, q.count);
    }
    return t;
}
float wideAlong(int2 at, Block o, int2 along) {
    static const int in_[3] = {1, 0, 0}, lo[3] = {3, 2, 1}, hi[3] = {5, 3, 1};
    static const float size[4] = {24, 12, 6, 2};
    float wide = 24;
    for (int r = 0; r < 3; ++r) {
        const float3 c = band(at, o, along, -in_[r], in_[r], 3 - r), a = band(at, o, along, -hi[r], -lo[r], 3 - r), b = band(at, o, along, lo[r], hi[r], 3 - r);
        if (c.x <= 0) break;
        const float C = c.y / c.x, A = a.x > 0 ? a.y / a.x : C, B = b.x > 0 ? b.y / b.x : C, m = (a.y + b.y + c.y) / (a.x + b.x + c.x);
        const bool two = a.z >= .3 * b.z && b.z >= .3 * a.z;
        const float D = two ? abs(.5 * (A + B) - C) : a.z > b.z ? abs(A - C) : abs(B - C);
        const float most = g.bend * m + .002 + g.sure * sqrt(max(m * (1 - m), .003) * (1 / max(a.z + b.z, 1) + 1 / max(c.z, 1)));
        if (D <= most) break;
        const float next = size[r + 1] / size[r], t = max(sqrt(most / D), next);
        wide = size[r] * t;
        if (t > next) break;
    }
    return wide;
}
[shader("compute")] [numthreads(8, 8, 1)]
void csBend(uint3 id : SV_DispatchThreadID) {
    const Block o = blocks[id.y * ((g.size.x + 3) / 4) + id.x];
    // where all rays about agree there is nothing to hold
    oBend[id.xy] = o.is == 0 ? 0 : 1 / float2(wideAlong(int2(id.xy), o, int2(1, 0)), wideAlong(int2(id.xy), o, int2(0, 1)));
}
// Each pixel's widths, and the pixels that ask for themselves.
[shader("compute")] [numthreads(8, 8, 1)]
void csWide(uint3 id : SV_DispatchThreadID) {
    const int2 b = int2(id.xy / 4), size = (int2(g.size) + 3) / 4;
    const float4 near = tNear[id.xy];
    float2 sum = 0, narrow = 0;
    float by = 0, count = 0, n = 0;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        const int2 p = b + int2(x, y);
        if (any(p < 0) || any(p >= size)) continue;
        const Block q = blocks[p.y * size.x + p.x];
        const float2 w = tBend[p];
        narrow += float2(q.narrow, q.stopped);
        if (w.x <= 0) continue;
        const float t = (2 - abs(x)) * (2 - abs(y));
        sum += t * w, by += t, count += q.count, n += 1;
    }
    const float2 bends = by > 0 ? by / sum : 1e9;
    const float fast = narrow.y > 0 ? narrow.x / narrow.y : 0;
    const float2 wide = select(near.yz <= 0, 0, fast > 0 ? near.yz / fast : float2(1e9));
    const bool dense = min(bends.x, bends.y) < g.dense;
    const float2 win = max(min(clamp(g.reach * wide, 1, g.widest), bends * (dense ? .5 : 1)), 1);
    oWide[id.xy] = win;
    if (tAt[id.xy].w == 0 || tWhole[id.xy].w <= 0 || tCount[id.xy] == 0 || narrow.y == 0) return;
    const float have = count / max(n * 16, 1) * (win.x + 1) * (win.y + 1);
    if (!dense && min(wide.x, wide.y) >= g.least && have >= g.few && near.x < .15) return;
    uint i;
    InterlockedAdd(counts[0], 1, i);
    list[i] = id.x | id.y << 16;
}
// The filter: rows, then columns.
struct Sum { float3 asked, seen; };
Sum along(uint2 px, int2 by, float width) {
    Sum o = {};
    const float3 at = tAt[px].xyz, n = tN[px].xyz, gn = tG[px].xyz;
    const float tol = tNear[px].w;
    const int R = int(ceil(width));
    for (int u = -R; u <= R; ++u) {
        const int2 p = int2(px) + by * u;
        if (any(p < 0) || any(p >= int2(g.size))) continue;
        const float k = 1 - abs(u) / (width + 1);
        const float4 q = tAt[p];
        if (k <= 0 || q.w == 0 || abs(dot(q.xyz - at, gn)) > tol || dot(tN[p].xyz, n) < .9) continue;
        o.asked += tAsked[p].rgb * k, o.seen += tSeen[p].rgb * k;
    }
    return o;
}
[shader("compute")] [numthreads(8, 8, 1)]
void csRows(uint3 id : SV_DispatchThreadID) {
    Sum o = {};
    if (tAt[id.xy].w > 0 && tWhole[id.xy].w > 0) o = along(id.xy, int2(1, 0), tWide[id.xy].x);
    oAsked[id.xy] = float4(o.asked, 0), oSeen[id.xy] = float4(o.seen, 0);
}
[shader("compute")] [numthreads(8, 8, 1)]
void csColumns(uint3 id : SV_DispatchThreadID) {
    if (tAt[id.xy].w == 0 || tWhole[id.xy].w <= 0) { oLit[id.xy] = 0; return; }
    const Sum o = along(id.xy, int2(0, 1), tWide[id.xy].y);
    oLit[id.xy] = float4(tWhole[id.xy].rgb * select(o.asked > 1e-20, o.seen / max(o.asked, 1e-20), 0), 1);
}
// Rays of a pixel's own.
[shader("compute")] [numthreads(64, 1, 1)]
void csOwn(uint3 id : SV_DispatchThreadID) {
    const uint t = listed[id.x];
    const uint2 p = uint2(t & 0xffff, t >> 16);
    if (t == ~0u) return;
    write(p, ask(p, float(g.ownRays), 0x9e37u));
}

// The maps: for each cell of 8 cm and each of 64 directions, what is sent there and what of it gets out.
struct MapCell { float3 mid; uint first; uint count; uint3 pad; };
StructuredBuffer<MapCell> mapCells;
[shader("compute")] [numthreads(64, 1, 1)]
void csMaps(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint d : SV_GroupIndex) {
    const MapCell k = mapCells[group.x];
    const uint2 q = uint2(d % g.ways, d / g.ways);
    const float3 mid = octa((float2(q) + .5) / g.ways);
    float3 sum = 0;
    for (uint t = k.first; t < k.first + k.count; ++t) sum += tris[t].e * (.5 * max(dot(cross(tris[t].b - tris[t].a, tris[t].c - tris[t].a), mid), 0));
    const float all = grey(sum);
    float open = 0, back = 0, far = 0;
    if (all > 0) {
        // the rays' triangles in one walk: they are asked for in rising order
        const float turn = radical(hash(d) ^ 0x55u);
        uint t = k.first;
        Tri x = tris[t];
        float3 c = cross(x.b - x.a, x.c - x.a);
        float upTo = grey(x.e) * .5 * max(dot(c, mid), 0);
        for (uint r = 0; r < g.raysOfMap; ++r) {
            const float u = (r + turn) / g.raysOfMap * all;
            while (upTo <= u && t + 1 < k.first + k.count) { x = tris[++t], c = cross(x.b - x.a, x.c - x.a), upTo += grey(x.e) * .5 * max(dot(c, mid), 0); }
            const float3 n = normalize(c);
            float3 to = octa((float2(q) + frac(float2(r * .7548777 + radical(d), r * .5698403 + radical(hash(d))))) / g.ways);
            if (dot(n, to) < .02) to = mid;
            const float3 o = (x.a + x.b + x.c) / 3 + n * 1e-4;
            if (meets(rest, o, to, 1e-4, g.near) < 1e29) continue;
            const float hit = meets(body, o, to, 1e-4, 1e6);
            if (hit < 1e29) back += 1, far += hit; else open += 1;
        }
    }
    const float l = all / g.raysOfMap;
    mapOut[(group.x * 64 + d) * 2] = float4(sum * open / g.raysOfMap, back * l), mapOut[(group.x * 64 + d) * 2 + 1] = far * l;
}
