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
RWTexture2D<float2> oNear;      // how much of it is close
RWTexture2D<float4> oShare;     // asked, seen (as one number here), narrowness, count
Texture2D<float4> tWhole;
Texture2D<float2> tNear;
Texture2D<float4> tShare;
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
    const float bend = q.cov1.z, even = q.cov1.w, all = bend * sqrt(max(form(q.nn0, q.nn1, to) * (1 - even), 0));
    return even + max(.5 * (all - dot(q.n.xyz, to)), bend < .9999 ? .01 * all : 0);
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
struct Part { float3 m; float out, close; };
// One cell's light at a place, as sumCells has it.
bool part(uint i, Cell k, float3 at, float3 n, out Part o) {
    o = {};
    const float3 d = k.mid.xyz - at;
    const float d2 = dot(d, d), dist = sqrt(max(d2, 1e-12)), size = k.mid.w;
    const float3 to = d / dist;
    const bool mapped = (k.map >> 30 & 1) != 0, leaf = (k.map >> 31) != 0;
    const float faces = facesOf(k, to);
    float3 light = letsOut(k.map & 0x3fffffff, -to, dist, k.cov1.w);
    float by = 1;
    if (mapped) { const float most = k.light.w * faces, has = grey(light); if (has > most) light *= most / has; }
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
    o.close = leaf && !mapped ? saturate(2 - 2 * dist / g.close) : 0, o.out = by;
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

// The light with nothing else in the way.
[shader("compute")] [numthreads(8, 8, 1)]
void csSum(uint3 id : SV_DispatchThreadID) {
    const float4 at = tAt[id.xy];
    if (at.w == 0) { oWhole[id.xy] = 0, oNear[id.xy] = 0; return; }
    const float3 n = tN[id.xy].xyz;
    float3 m = 0;
    float close = 0;
    for (uint i = 0; i < g.cells;) {
        const Cell k = cells[i];
        if (finer(i, k, at.xyz, n)) { ++i; continue; }
        Part p;
        if (part(i, k, at.xyz, n, p)) m += p.m, close += p.close * grey(p.m);
        i = k.skip;
    }
    oWhole[id.xy] = float4(m, grey(m)), oNear[id.xy] = float2(close, 0);
}

float brings(uint i, float3 x, float3 n) {
    const Cell k = cells[i];
    const float3 d = k.mid.xyz - x;
    const float d2 = max(dot(d, d), 1e-8), far = sqrt(d2);
    const float3 to = d / far;
    const float s = (k.map >> 30 & 1) != 0 ? grey(letsOut(k.map & 0x3fffffff, -to, far, 0)) : k.light.w * facesOf(k, to);
    return s * (max(dot(to, n), 0) + .3 * k.mid.w / far) / d2;
}
float3 placeIn(uint i, float u, float3 x, float3 n, bool close) {
    if ((cells[i].map & 0x3fffffff) < g.own && !close) i = cells[i].mapOf;
    [loop] for (;;) {
        const Cell k = cells[i];
        if ((k.map >> 31) != 0) { if (close) break; }
        if (!close && (k.map >> 30 & 1) != 0 && (k.map & 0x3fffffff) < g.own) {
            const uint2 q = min(uint2(octaOf(normalize(x - k.mid.xyz)) * g.ways), g.ways - 1);
            const uint at = ((k.map & 0x3fffffff) * g.ways + q.y) * g.ways + q.x, many = npoints[at];
            return many == 0 ? k.mid.xyz : points[at * g.kept + min(uint(u * many), many - 1)];
        }
        const uint l = i + 1, r = cells[l].skip;
        const float a = brings(l, x, n), e = brings(r, x, n), f = a + e > 0 ? a / (a + e) : .5;
        if (u < f) u /= f, i = l; else u = (u - f) / max(1 - f, 1e-9), i = r;
        u = min(u, .999999);
    }
    const Cell k = cells[i];
    float all = 0;
    for (uint t = k.first; t < k.first + k.count; ++t) all += grey(tris[t].e) * max(-dot(cross(tris[t].b - tris[t].a, tris[t].c - tris[t].a), tris[t].a - x), 0);
    u *= all;
    for (uint t = k.first; t < k.first + k.count; ++t) { const float p = grey(tris[t].e) * max(-dot(cross(tris[t].b - tris[t].a, tris[t].c - tris[t].a), tris[t].a - x), 0); if (u < p || t + 1 == k.first + k.count) return (tris[t].a + tris[t].b + tris[t].c) / 3; u -= p; }
    return k.mid.xyz;
}
float meets(RaytracingAccelerationStructure s, float3 o, float3 d, float near, float far) {
    RayDesc r = {o, near, d, max(far, near)};
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(s, RAY_FLAG_FORCE_OPAQUE, 0xff, r);
    q.Proceed();
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? q.CommittedRayT() : 1e30;
}
// About `many` cells of a place asked; as ask in glow.cpp, the share as one number.
float4 ask(uint2 px, float many, uint salt) {
    const float3 at = tAt[px].xyz, n = tN[px].xyz, gn = tG[px].xyz, from = at + gn * 1e-4;
    const float all = tWhole[px].w;
    const uint sh = share(px);
    const float r0 = radical(sh), r1 = second(sh);
    float4 o = 0;
    float count = 0;
    for (uint i = 0; i < g.cells;) {
        const Cell k = cells[i];
        if (finer(i, k, at, n)) { ++i; continue; }
        Part p;
        if (part(i, k, at, n, p)) {
            const float c = grey(p.m) / all, want = many * c, t = frac(r0 + turned(k.id ^ salt));
            for (uint r = 0; r < 64 && float(r) + t < want; ++r) {
                const float3 to = placeIn(i, frac(r1 + turned((k.id ^ salt) + 7) + r * .618034), at, n, p.close > 0) - from;
                const float far = length(to), weight = c / min(want, 1) / (want > 1 ? ceil(want - t) : 1);
                const float3 d = to / far;
                const float gl = dot(gn, d);
                const float3 e = gl > 0 ? d : normalize(d - gn * (gl - 1e-4));
                float hit = dot(d, n) <= 0 ? 1e30 : meets(rest, from, e, 1e-4, max(far - (p.close > 0 ? .0002 * far : g.near), 2e-4)), open = hit < 1e29 ? 0 : 1;
                if (open > 0 && p.close > 0) { const float self = meets(body, from, e, 0, far * .9998 - 1e-5); if (self < 1e29) hit = self, open = p.out * (1 - p.close) / (p.out + (1 - p.out) * p.close); }
                o.x += weight, o.y += weight * open, count += 1;
                if (hit < 1e29) o.z += 1 / max(hit, 1e-4) - 1 / far;
            }
        }
        i = k.skip;
    }
    o.w = count;
    return o;
}
[shader("compute")] [numthreads(8, 8, 1)]
void csFirst(uint3 id : SV_DispatchThreadID) { oShare[id.xy] = tAt[id.xy].w > 0 && tWhole[id.xy].w > 0 ? ask(id.xy, 1, 0) : 0; }

// The tiles of 8 x 8 about which first rays disagree.
[shader("compute")] [numthreads(1, 1, 1)]
void csNeed(uint3 id : SV_DispatchThreadID) {
    const int2 size = int2(g.size);
    bool open = false, stopped = false;
    for (int y = -6; y < 14; ++y) for (int x = -6; x < 14; ++x) { const int2 p = int2(id.xy) * 8 + int2(x, y); if (any(p < 0) || any(p >= size)) continue; const float4 s = tShare[p]; if (s.w > 0) open |= s.y > 0, stopped |= s.y < s.x; }
    if (open && stopped) { uint i; InterlockedAdd(counts[0], 1, i); list[i] = id.x | id.y << 16; }
}
[shader("compute")] [numthreads(8, 8, 1)]
void csRest(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    const uint t = listed[group.x];
    const uint2 p = uint2(t & 0xffff, t >> 16) * 8 + lane.xy;
    if (any(p >= g.size) || tAt[p].w == 0 || tWhole[p].w <= 0) return;
    oShare[p] = ask(p, float(g.rays), 0);
}
// Rays of a pixel's own, here for the pixels that the processor's run would list: too near, or an edge narrower than three pixels.
[shader("compute")] [numthreads(64, 1, 1)]
void csOwn(uint3 id : SV_DispatchThreadID) {
    const uint t = listed[id.x];
    const uint2 p = uint2(t & 0xffff, t >> 16);
    if (t == ~0u) return;
    oShare[p] = ask(p, float(g.ownRays), 0x9e37u);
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
