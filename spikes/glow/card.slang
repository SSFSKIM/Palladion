// The form's passes on a card, to know what they cost and that they give what the processor gives. card.py runs them; GLOW.md
// says what each is. Names follow glow.cpp.
static const float PI = 3.14159265;
struct Cell {      // 96 bytes; what is small is kept against the cell's size, as 16-bit floats
    float3 mid; float size;
    float3 light;  // sum of emission times area
    uint cov[3];   // xx yy zz xy xz yz over size squared
    uint nn[3];    // the same of the normals
    uint n[2];     // mean normal, even
    uint bend;     // bend; area over size squared
    uint box[3];   // half of the box, and its middle less `mid`, over size
    uint map;      // which map; bit 30: it is this very cell's; bit 31: a finest cell
    uint id, first, count, mapOf;
};
struct Walk { float3 mid; float size, w; uint box[3]; uint skip, map; };
struct Tri { float3 a, b, c, e; };
struct Args {
    uint2 size;
    uint cells, own, ways, kept, atlas, raysOfMap;
    float open, corners, astride, close, near, fair, fairMost, fairLeast;
    uint rays, ownRays;
    float reach, widest, bend, sure, dense, least, few;
    float3 from, right, up, ahead;
};
ConstantBuffer<Args> g;
StructuredBuffer<Cell> cells;
StructuredBuffer<Walk> walk;
StructuredBuffer<uint> ids;
StructuredBuffer<Tri> tris;
StructuredBuffer<float3> points;
StructuredBuffer<uint> npoints;
RaytracingAccelerationStructure rest, body;
Texture2D<float4> sends;   // of all maps, each 8 x 8 with a border of one: the light that gets out, and what more reaches a place before the part that hides it
Texture2D<float> hidden;   // that times how far off that part is
Texture2D<float> full;     // what the mean of a map's four directions falls short of one, over a map
SamplerState linear_;
Texture2D<float4> tAt, tG, tN;  // place and whether anything is there, true and smooth normal
Texture2D<float> tDeep;         // depth along the camera's axis, 0 where nothing is
Texture2D<float4> tTurn;        // the smooth normal in 8 bits
RWStructuredBuffer<uint2> tileOut;  // of a tile of 8 x 8: where its list of cells starts, how many
RWStructuredBuffer<uint> tileCells;
StructuredBuffer<uint2> tile;
StructuredBuffer<uint> tileList;
RWTexture2D<float4> oFlag;      // of one pixel in four: whether light came, whether rays were stopped, how narrow edges are and of how many
Texture2D<float4> tFlag;
RWStructuredBuffer<uint> tileState; // 0: nothing, 1: all rays about arrive, 2: none, 3: they disagree
StructuredBuffer<uint> tileSays;
RWTexture2D<float4> oWhole;     // matte light
RWTexture2D<float4> oNear;      // how much of it is close; how wide its light is seen, by the pixel's step to the right and down, in steps
RWTexture2D<float4> oAsked, oSeen;  // of the rays, by channel; with the first how many
Texture2D<float4> tWhole, tNear, tAsked, tSeen;
RWTexture2D<float2> oWide;      // the filter's half widths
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

float2 halves(uint x) { return float2(f16tof32(x & 0xffff), f16tof32(x >> 16)); }
struct Box { float3 off, half_; };
Box boxOf(uint b[3], float size) { const float2 x = halves(b[0]), y = halves(b[1]), z = halves(b[2]); Box o; o.half_ = float3(x, y.x) * size, o.off = float3(y.y, z) * size; return o; }
float formOf(uint a[3], float3 d) { const float2 x = halves(a[0]), y = halves(a[1]), z = halves(a[2]); return x.x * d.x * d.x + x.y * d.y * d.y + y.x * d.z * d.z + 2 * (y.y * d.x * d.y + z.x * d.x * d.z + z.y * d.y * d.z); }
float grey(float3 c) { return dot(c, float3(.34, .46, .20)); }
uint hash(uint a) { a ^= a >> 16; a *= 0x7feb352du; a ^= a >> 15; a *= 0x846ca68bu; a ^= a >> 16; return a; }
float turned(uint i) { return float(hash(i) >> 8) * (1.0 / 16777216.0); }
float radical(uint i) { return float(reversebits(i)) * (1.0 / 4294967296.0); }
float second(uint i) { uint o = 0; for (uint v = 0x80000000u; i != 0; i >>= 1, v ^= v >> 1) if ((i & 1) != 0) o ^= v; return float(o) * (1.0 / 4294967296.0); }
uint share(uint2 p) { uint o = 0; for (uint k = 0; k < 6; ++k) o |= (p.x >> k & 1) << (2 * k) | (p.y >> k & 1) << (2 * k + 1); return o; }
float form(float4 a, float2 b, float3 d) { return a.x * d.x * d.x + a.y * d.y * d.y + a.z * d.z * d.z + 2 * (a.w * d.x * d.y + b.x * d.x * d.z + b.y * d.y * d.z); }
float2 octaOf(float3 d) { d /= abs(d.x) + abs(d.y) + abs(d.z); if (d.z < 0) d.xy = (1 - abs(d.yx)) * select(d.xy < 0, float2(-1), float2(1)); return d.xy * .5 + .5; }
float3 octa(float2 u) { u = 2 * u - 1; float3 o = float3(u, 1 - abs(u.x) - abs(u.y)); if (o.z < 0) o.xy = (1 - abs(o.yx)) * select(o.xy < 0, float2(-1), float2(1)); return normalize(o); }

float4 mapAt(uint map, float3 to, float far, float even) {
    const float w = float(g.ways);
    const float2 u = octaOf(to);
    const uint across = g.atlas / (g.ways + 2);
    const float2 at = (float2(map % across, map / across) * (w + 2) + 1 + u * w) / float(g.atlas);
    const float4 s = sends.SampleLevel(linear_, at, 0);
    const float up = 1 + (1 - even) * full.SampleLevel(linear_, u, 0);
    float3 o = s.rgb * up;
    if (s.w <= 0) return float4(o, grey(o));
    const float off = hidden.SampleLevel(linear_, at, 0) / s.w, t = saturate(1.5 - far / off * 1.5), more = s.w * up * t * t * (3 - 2 * t), have = grey(o);
    return float4(more > 0 ? (have > 0 ? o * (1 + more / have) : float3(more)) : o, have + more);
}
float facesOf(Cell q, float3 to) {
    const float2 z = halves(q.n[1]), xy = halves(q.n[0]);
    const float even = z.y, two = max(formOf(q.nn, to) * (1 - even), 0), all = halves(q.bend).x * sqrt(two), up = -dot(float3(xy, z.x), to);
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
struct Part { float3 m; float c, out, close, far; float3 to; };
// One cell's light at a place, as sumCells has it.
Part part(Cell k, float3 at, float3 n) {
    Part o = {};
    const float3 d = k.mid - at;
    const float d2 = max(dot(d, d), 1e-12), dist = sqrt(d2), size = k.size;
    const float3 to = d / dist;
    o.to = to, o.far = dist, o.out = 1;
    const Box b = boxOf(k.box, size);
    const float h = dot(d, n), c = h + dot(b.off, n), r = dot(abs(n), b.half_);
    if (c + r <= 0) return o;
    const float faces = facesOf(k, to);
    if (faces <= 1e-6) return o;
    const bool mapped = (k.map >> 30 & 1) != 0, leaf = (k.map >> 31) != 0;
    const float w = grey(k.light), even = halves(k.n[1]).y;
    o.close = (k.map & 0x3fffffff) < g.own ? saturate(2 - 2 * dist / g.close) : 0;
    const float4 sent = mapAt(k.map & 0x3fffffff, -to, dist, even);
    float3 light = k.light * faces;
    if (mapped) {
        const float most = w * faces, has = max(sent.w, 1e-20);
        light = lerp(sent.rgb * min(most / has, 1), light, o.close);
        if (o.close > 0) light = lerp(sent.rgb * (most / has), k.light * faces, o.close), o.out = saturate(has / max(most, 1e-20));
    } else { const Cell u = cells[k.mapOf]; o.out = saturate(sent.w / max(grey(u.light) * facesOf(u, to), 1e-20)); }
    const float sg = size * sqrt(max(formOf(k.cov, n), 0)) * 1.7320508 + 1e-9;
    const float high = min(h + sg, c + r), low = max(h - sg, c - r);
    const float up = low >= 0 ? h : high <= 0 ? 0 : high * high / (2 * max(high - low, 1e-9));
    float solid;
    if (mapped) {
        const float2 x = halves(k.cov[0]), y = halves(k.cov[1]), z = halves(k.cov[2]);
        const float3 cd = float3(x.x * d.x + y.y * d.y + z.x * d.z, y.y * d.x + x.y * d.y + z.y * d.z, z.x * d.x + z.y * d.y + y.x * d.z) * (size * size);
        const float e = (7.5 * dot(d, cd) / d2 - 1.5 * size * size) / d2 - (h > sg ? 3 * dot(n, cd) / (h * d2) : 0);
        solid = clamp(1 + e, .4, 1.6) / d2;
    } else solid = 1 / (d2 + size * size * max(halves(k.bend).y * faces / PI, 1));
    o.m = light * (solid * up / dist / PI);
    if (leaf && size / dist > g.corners) {
        float3 sum = 0;
        for (uint t = k.first; t < k.first + k.count; ++t) sum += tris[t].e * cornersLight(tris[t], at, n);
        o.m = lerp(o.m, sum, min((size / dist / g.corners - 1) * 2, 1));
    }
    o.m *= o.out + (1 - o.out) * o.close;
    o.c = grey(o.m);
    return o;
}
float3 side(int2 p, int2 by, float3 at, float3 n) {
    for (int k = 1; k >= -1; k -= 2) { const int2 q = p + by * k; if (any(q < 0) || any(q >= int2(g.size))) continue; const float4 x = tAt[q]; if (x.w == 0) continue; const float3 d = x.xyz - at; if (abs(dot(d, n)) < .35 * length(d) + 1e-5) return d * k; }
    return 0;
}
// The cells of a tile: one cut of the tree, fine enough for each of its pixels.
static const uint kMost = 192;
[shader("compute")] [numthreads(64, 1, 1)]
void csTiles(uint3 id : SV_DispatchThreadID) {
    const uint2 across = (g.size + 7) / 8;
    if (id.x >= across.x * across.y) return;
    const uint2 t = uint2(id.x % across.x, id.x / across.x) * 8;
    float3 low = 1e9, high = -1e9, n = 0;
    uint some = 0;
    for (uint k = 0; k < 64; ++k) { const uint2 p = t + uint2(k & 7, k >> 3); if (any(p >= g.size)) continue; const float4 a = tAt[p]; if (a.w == 0) continue; low = min(low, a.xyz), high = max(high, a.xyz), n += tN[p].xyz, ++some; }
    if (some == 0 || g.cells == 0) { tileOut[id.x] = 0; return; }
    n = normalize(n + 1e-9);
    float even = 1;
    for (uint k = 0; k < 64; ++k) { const uint2 p = t + uint2(k & 7, k >> 3); if (any(p >= g.size)) continue; if (tAt[p].w > 0) even = min(even, dot(n, tN[p].xyz)); }
    const float turned_ = sqrt(saturate(1 - even * even)) + (even < 0 ? 1 : 0);
    const float3 mid = (low + high) * .5, half_ = (high - low) * .5;
    float total = 0;
    for (uint i = 0; i < g.cells;) {
        const Walk k = walk[i];
        const float3 d = k.mid - mid;
        const float d2 = max(dot(d, d), 1e-8);
        if ((k.map >> 31) == 0 && k.size * k.size > .16 * d2) { ++i; continue; }
        total += k.w / (d2 + k.size * k.size), i = k.skip;
    }
    uint found[kMost], many = 0;
    float open = g.open;
    for (uint again = 0; again < 6; ++again) {
        many = 0;
        for (uint i = 0; i < g.cells && many <= kMost;) {
            const Walk k = walk[i];
            if (k.w <= 0) { i = k.skip; continue; }
            if ((k.map >> 31) == 0) {
                const float3 d = max(abs(k.mid - mid) - half_, 0);
                const float d2 = dot(d, d);
                float ratio = k.size / sqrt(max(d2, 1e-12)) * clamp(sqrt(k.w / (d2 + k.size * k.size) / (total * g.fair)), 1 / g.fairMost, g.fairLeast);
                if (ratio <= open && ratio * g.astride > open) {
                    const Box b = boxOf(k.box, k.size);
                    const float3 c = k.mid + b.off - mid;
                    if (abs(dot(c, n)) < dot(abs(n), b.half_ + half_) + turned_ * (length(c) + length(b.half_))) ratio *= g.astride;
                }
                if (ratio > open) { ++i; continue; }
            }
            if (many < kMost) found[many] = i;
            ++many, i = k.skip;
        }
        if (many <= kMost) break;
        open *= 1.5;
    }
    many = min(many, kMost);
    uint at;
    InterlockedAdd(counts[0], many, at);
    for (uint k = 0; k < many; ++k) tileCells[at + k] = found[k];
    tileOut[id.x] = uint2(at, many);
}

float brings(uint i, float3 x, float3 n) {
    const Cell k = cells[i];
    const float3 d = k.mid - x;
    const float d2 = max(dot(d, d), 1e-8), far = sqrt(d2);
    const float3 to = d / far;
    const float s = (k.map >> 30 & 1) != 0 ? mapAt(k.map & 0x3fffffff, -to, far, 0).w : grey(k.light) * facesOf(k, to);
    return s * (max(dot(to, n), 0) + .3 * k.size / far) / d2;
}
float sendsTo(Tri t, float3 x, float3 n, float size) { const float3 d = t.a - x; const float d2 = max(dot(d, d), 1e-8); return grey(t.e) * max(-dot(cross(t.b - t.a, t.c - t.a), d), 0) * (max(dot(d, n), 0) + .1 * size) / (d2 * d2); }
float3 placeIn(uint i, float u, float3 x, float3 n, bool close) {
    if ((cells[i].map & 0x3fffffff) < g.own && !close) i = cells[i].mapOf;
    [loop] for (;;) {
        const Cell k = cells[i];
        if ((k.map >> 31) != 0) { if (close) break; }
        if (!close && (k.map >> 30 & 1) != 0 && (k.map & 0x3fffffff) < g.own) {
            const uint2 q = min(uint2(octaOf(normalize(x - k.mid)) * g.ways), g.ways - 1);
            const uint at = ((k.map & 0x3fffffff) * g.ways + q.y) * g.ways + q.x, many = npoints[at];
            if (many == 0) return k.mid;
            float by[8], sum = 0;
            for (uint j = 0; j < many; ++j) { const float3 d = points[at * g.kept + j] - x; const float d2 = max(dot(d, d), 1e-8); by[j] = max(dot(d, n), 0) / (d2 * sqrt(d2)), sum += by[j]; }
            uint j = min(uint(u * many), many - 1);
            if (sum > 0) { u *= sum; for (j = 0; j + 1 < many && u >= by[j]; ++j) u -= by[j]; }
            return points[at * g.kept + j];
        }
        const uint l = i + 1, r = walk[l].skip;
        const float a = brings(l, x, n), e = brings(r, x, n), f = a + e > 0 ? a / (a + e) : .5;
        if (u < f) u /= f, i = l; else u = (u - f) / max(1 - f, 1e-9), i = r;
        u = min(u, .999999);
    }
    const Cell k = cells[i];
    float all = 0;
    for (uint t = k.first; t < k.first + k.count; ++t) all += sendsTo(tris[t], x, n, k.size);
    u *= all;
    for (uint t = k.first; t < k.first + k.count; ++t) { const float p = sendsTo(tris[t], x, n, k.size); if (u < p || t + 1 == k.first + k.count) return (tris[t].a + tris[t].b + tris[t].c) / 3; u -= p; }
    return k.mid;
}
float meets(RaytracingAccelerationStructure s, float3 o, float3 d, float near, float far, bool any_ = false) {
    RayDesc r = {o, near, d, max(far, near)};
    if (any_) {
        RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH> q;
        q.TraceRayInline(s, RAY_FLAG_FORCE_OPAQUE, 0xff, r);
        q.Proceed();
        return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? q.CommittedRayT() : 1e30;
    }
    RayQuery<RAY_FLAG_NONE> q;
    q.TraceRayInline(s, RAY_FLAG_FORCE_OPAQUE, 0xff, r);
    q.Proceed();
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? q.CommittedRayT() : 1e30;
}
struct Heard { float3 m, asked, seen; float narrow, stopped, count, close; float2 wide; };
// A place's light with nothing else in the way, and of its cells about `many` asked by rays; as sumCells and ask in glow.cpp. The cells a pixel asks are those whose part lies over a number that belongs to pixel and cell.
Heard look(uint2 px, uint many, uint salt, bool any_, bool spread) {
    Heard o = {};
    const float3 at = tAt[px].xyz, n = tN[px].xyz, gn = tG[px].xyz;
    const uint2 l = tile[px.y / 8 * ((g.size.x + 7) / 8) + px.x / 8];
    float c[kMost];
    float all = 0, close = 0;
    float3 way = 0, w0 = 0, w1 = 0;
    for (uint k = 0; k < l.y; ++k) {
        const Cell q = cells[tileList[l.x + k]];
        const Part p = part(q, at, n);
        c[k] = p.c, all += p.c, o.m += p.m;
        close += p.close * p.c;
        if (spread) {
            const float f = p.c * q.size * q.size / max(p.far * p.far, 1e-9);
            const float2 x = halves(q.cov[0]), y = halves(q.cov[1]), z = halves(q.cov[2]);
            way += p.to * p.c, w0 += p.to * p.to * p.c + float3(x, y.x) * f, w1 += p.to.xxy * p.to.yzz * p.c + float3(y.y, z) * f;
        }
    }
    if (all <= 0) return o;
    const float by = 1 / all;
    o.close = close * by;
    if (spread) {
        way *= by, w0 = w0 * by - way * way, w1 = w1 * by - way.xxy * way.yzz;
        const float3 ax = side(int2(px), int2(1, 0), at, gn), ay = side(int2(px), int2(0, 1), at, gn);
        const float lx = length(ax), ly = length(ay);
        const float3 x = ax / max(lx, 1e-9), y = ay / max(ly, 1e-9);
        o.wide = float2(lx > 0 ? 3.46 * sqrt(max(dot(w0, x * x) + 2 * dot(w1, x.xxy * x.yzz), 1e-10)) / lx : 0, ly > 0 ? 3.46 * sqrt(max(dot(w0, y * y) + 2 * dot(w1, y.xxy * y.yzz), 1e-10)) / ly : 0);
    }
    if (many == 0) return o;
    const uint sh = share(px);
    const float r0 = radical(sh), r1 = second(sh);
    const float3 from = at + gn * 1e-4;
    struct Pick { uint cell; float u, weight; };
    Pick pick[24];
    uint picks = 0;
    for (uint k = 0; k < l.y; ++k) {
        const float part_ = c[k] * by, want = many * part_;
        const uint i = tileList[l.x + k], id = ids[i] ^ salt;
        const float t = frac(r0 + turned(id));
        if (t >= want) continue;
        const float weight = part_ / min(want, 1) / (want > 1 ? ceil(want - t) : 1), u = r1 + turned(id + 7);
        for (uint r = 0; float(r) + t < want && picks < 24; ++r) { pick[picks].cell = i, pick[picks].u = frac(u + r * .618034), pick[picks].weight = weight; ++picks; }
    }
    for (uint k = 0; k < picks; ++k) {
        const Cell q = cells[pick[k].cell];
        const float dist = length(q.mid - at), near = (q.map & 0x3fffffff) < g.own ? saturate(2 - 2 * dist / g.close) : 0;
        const float3 to = placeIn(pick[k].cell, pick[k].u, at, n, near > 0) - from;
        const float far = length(to);
        const float3 d = to / far;
        if (dot(d, n) <= 0) continue;
        const float gl = dot(gn, d);
        const float3 e = gl > 0 ? d : normalize(d - gn * (gl - 1e-4));
        float hit = meets(rest, from, e, 1e-4, max(far - (near > 0 ? .0002 * far : g.near), 2e-4), any_);
        float open = hit < 1e29 ? 0 : 1;
        if (open > 0 && near > 0) { const float self = meets(body, from, e, 0, far * .9998 - 1e-5, any_); if (self < 1e29) { hit = self, open = 0; if (near < 1) { const Part p = part(q, at, n); open = p.out * (1 - near) / (p.out + (1 - p.out) * near); } } }
        const float3 tint = q.light / max(grey(q.light), 1e-20) * pick[k].weight;
        o.asked += tint, o.seen += tint * open, o.count += 1;
        if (hit < 1e29) o.narrow += 1 / max(hit, 1e-4) - 1 / far, o.stopped += 1;
    }
    return o;
}
uint2 sparse(uint2 h) { return h * 2 + uint2((h.x ^ h.y) & 1, h.y & 1 ^ h.x >> 1 & 1); }
// First one pixel in four, to know where rays disagree.
[shader("compute")] [numthreads(8, 8, 1)]
void csSparse(uint3 id : SV_DispatchThreadID) {
    const uint2 p = sparse(id.xy);
    float4 o = 0;
    if (all(p < g.size) && tAt[p].w > 0) { const Heard h = look(p, 4, 0, false, false); o = float4(h.seen.y > 0 ? 1 : 0, h.stopped > 0 ? 1 : 0, h.narrow, h.stopped); if (h.count == 0) o.x = 1; }
    oFlag[id.xy] = o;
}
[shader("compute")] [numthreads(64, 1, 1)]
void csNeed(uint3 id : SV_DispatchThreadID) {
    const uint2 across = (g.size + 7) / 8;
    if (id.x >= across.x * across.y) return;
    if (tile[id.x].y == 0) { tileState[id.x] = 0; return; }
    const int2 t = int2(id.x % across.x, id.x / across.x) * 4, size = int2(g.size) / 2;
    float2 any_ = 0;
    for (int y = -3; y < 7; ++y) for (int x = -3; x < 7; ++x) { const int2 p = t + int2(x, y); if (any(p < 0) || any(p >= size)) continue; any_ = max(any_, tFlag[p].xy); }
    tileState[id.x] = any_.x > 0 ? (any_.y > 0 ? 3 : 1) : any_.y > 0 ? 2 : 1;
}
// Then each: its light, and where they disagree its rays.
[shader("compute")] [numthreads(8, 8, 1)]
void csLight(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID) {
    const uint state = tileSays[group.y * ((g.size.x + 7) / 8) + group.x];
    Heard h = {};
    if (state != 0 && state != 2 && tAt[id.xy].w > 0) h = look(id.xy, state == 3 ? g.rays : 0, 0, true, state == 3 && g.rays > 0);
    if (state != 3) h.asked = h.seen = h.count = any(h.m > 0) ? 1 : 0;
    oWhole[id.xy] = float4(h.m, 1), oNear[id.xy] = float4(h.close, h.wide, state == 3 ? 1 : 0), oAsked[id.xy] = float4(h.asked, h.count), oSeen[id.xy] = float4(h.seen, 0);
}
[shader("compute")] [numthreads(64, 1, 1)]
void csOwn(uint3 id : SV_DispatchThreadID) {
    const uint t = listed[id.x];
    if (t == ~0u) return;
    const uint2 p = uint2(t & 0xffff, t >> 16);
    const Heard h = look(p, g.ownRays, 0x9e37u, true, false);
    oAsked[p] = float4(h.asked, h.count), oSeen[p] = float4(h.seen, 0);
}

// How far a share may be told, as the rays themselves say. By blocks of 4 x 4 pixels: what was asked and seen on the block's own surface.
// About one and a half pixels' step on a surface, for the test whether a neighbour lies on it.
float stepAt(uint2 p) { const float z = tDeep[p]; const float2 q = (float2(p) + .5) / float2(g.size) * 2 - 1; const float3 v = g.ahead + g.right * q.x - g.up * q.y; return 3 * z * length(g.right) / float(g.size.x) * length(v) / max(abs(dot(normalize(v), tG[p].xyz)), .1); }
static const uint2 kFrom[4] = {uint2(1, 1), uint2(2, 2), uint2(3, 0), uint2(0, 3)};
[shader("compute")] [numthreads(8, 8, 1)]
void csBlocks(uint3 id : SV_DispatchThreadID) {
    Block o = {};
    float step = 0;
    for (uint k = 0; k < 4 && o.is == 0; ++k) {
        const uint2 p = id.xy * 4 + kFrom[k];
        if (any(p >= g.size) || tAt[p].w == 0 || tAsked[p].w == 0) continue;
        o.is = 1, o.at = tAt[p].xyz, o.n = tN[p].xyz, step = stepAt(p) + 1e-4;
    }
    for (uint k = 0; k < 16; ++k) {
        const uint2 p = id.xy * 4 + uint2(k & 3, k >> 2);
        if (any(p >= g.size)) continue;
        const float4 a = tAsked[p], s = tSeen[p];
        if (o.is == 0 || tAt[p].w == 0 || abs(dot(tAt[p].xyz - o.at, o.n)) > step || dot(tN[p].xyz, o.n) < .9) continue;
        o.asked += grey(a.rgb), o.seen += grey(s.rgb), o.count += a.w;
    }
    for (uint k = 0; k < 4; ++k) { const float4 f = tFlag[id.xy * 2 + uint2(k & 1, k >> 1)]; o.narrow += f.z, o.stopped += f.w; }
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
    if (near.w == 0 || tAsked[id.xy].w == 0) return;
    const float have = count / max(n * 16, 1) * (win.x + 1) * (win.y + 1);
    if (!dense && min(wide.x, wide.y) >= g.least && have >= g.few && near.x < .15) return;
    uint i;
    InterlockedAdd(counts[0], 1, i);
    list[i] = id.x | id.y << 16;
}
// The filter: rows, then columns. A neighbour counts where it lies on the pixel's plane and faces the same way; the plane's depth runs along a line of pixels as one over a line.
struct Sum { float3 asked, seen; };
Sum along(uint2 px, int2 by, float width) {
    Sum o = {};
    const float z = tDeep[px];
    const float3 n = tTurn[px].xyz, gn = tG[px].xyz;
    const float2 q = (float2(px) + .5) / float2(g.size) * 2 - 1, dq = float2(by) / float2(g.size) * 2;
    const float a = dot(g.ahead + g.right * q.x - g.up * q.y, gn), b = dot(g.right * dq.x - g.up * dq.y, gn), tol = stepAt(px) + 1e-4;
    const int R = int(ceil(width));
    for (int u = -R; u <= R; ++u) {
        const int2 p = int2(px) + by * u;
        if (any(p < 0) || any(p >= int2(g.size))) continue;
        const float k = 1 - abs(u) / (width + 1), y = tDeep[p];
        if (k <= 0 || y == 0 || abs(y * (a + b * u) - z * a) > tol || dot(tTurn[p].xyz, n) < .9) continue;
        o.asked += tAsked[p].rgb * k, o.seen += tSeen[p].rgb * k;
    }
    return o;
}
[shader("compute")] [numthreads(8, 8, 1)]
void csRows(uint3 id : SV_DispatchThreadID) {
    Sum o = {};
    if (tDeep[id.xy] > 0) o = along(id.xy, int2(1, 0), tWide[id.xy].x);
    oAsked[id.xy] = float4(o.asked, 0), oSeen[id.xy] = float4(o.seen, 0);
}
[shader("compute")] [numthreads(8, 8, 1)]
void csColumns(uint3 id : SV_DispatchThreadID) {
    if (tDeep[id.xy] == 0) { oLit[id.xy] = 0; return; }
    const Sum o = along(id.xy, int2(0, 1), tWide[id.xy].y);
    oLit[id.xy] = float4(tWhole[id.xy].rgb * select(o.asked > 1e-20, o.seen / max(o.asked, 1e-20), 0), 1);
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
