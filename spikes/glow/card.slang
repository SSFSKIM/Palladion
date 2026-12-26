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
    float reach, widest, bend, sure, dense, least, alike;
    uint tile, placeRays, early, part, listed, dry, half_;
    float uneven;
    uint mapsAll, moves;
    float3 from, right, up, ahead;
};
ConstantBuffer<Args> g;
StructuredBuffer<Cell> cells;
StructuredBuffer<Walk> walk;
struct Span { uint id, from, to; };  // a cell's own number; and which of the cells' own maps it holds: they follow one another
StructuredBuffer<Span> spans;
StructuredBuffer<float3> cellMoves;  // how far each goes while the shutter is open
StructuredBuffer<float> run;     // by direction and own map: what this map and all before it send there, as one number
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
RWStructuredBuffer<uint4> tileOut;  // of a tile's nearer part and of its farther one: where its list of cells starts, how many; from which depth on a pixel belongs to the farther
RWStructuredBuffer<uint> tileCells;
StructuredBuffer<uint4> tile;
StructuredBuffer<uint> tileList;
// Of the places, one in 2 x 2 pixels.
RWTexture2D<float4> oWhole;     // matte light with nothing in the way; 1 + which of the four pixels it is of, 0: none
RWTexture2D<float4> oWay;       // the mean way of its light; how many rays
RWTexture2D<float4> oAsked, oSeen;  // of its rays, by channel; how narrow edges are, and of how many rays
RWTexture2D<float2> oWide;      // the filter's half widths in pixels; the first below 0 where the pixels there ask for themselves
Texture2D<float4> tWhole, tWay, tAsked, tSeen;
Texture2D<float2> tWide;
struct Block { float3 at; float asked; float3 n; float seen; float count, is, narrow, stopped; };
RWStructuredBuffer<Block> blocksOut;
StructuredBuffer<Block> blocks;
RWTexture2D<float2> oBend;
Texture2D<float2> tBend;
RWTexture2D<float4> oShare;     // what part arrives, by channel
Texture2D<float4> tShare;
// Of the pixels.
RWTexture2D<float4> oLit;
RWTexture2D<uint> oIndex;       // where in the list a pixel is, plus one
Texture2D<uint> tIndex;
struct Own { float3 whole; uint asked[2], seen[2]; };  // 16-bit floats
RWStructuredBuffer<Own> ownOut;
StructuredBuffer<Own> ownIn;
RWStructuredBuffer<uint4> sumOut;
StructuredBuffer<uint4> sumIn;
RWStructuredBuffer<float4> mapOut;
RWStructuredBuffer<uint> counts;
RWStructuredBuffer<uint2> list;   // x | y << 16; which surface of the pixel (bits 0, 1), step (2, 3), part (4 to 11)
StructuredBuffer<uint2> listed;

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
float3 side(int2 p, int2 by, float3 at, float3 n) {  // to the nearer of the two pixels beside it that may lie on its surface
    float3 best = 0;
    float least = 1e30;
    for (int k = 1; k >= -1; k -= 2) { const int2 q = p + by * k; if (any(q < 0) || any(q >= int2(g.size))) continue; const float4 x = tAt[q]; if (x.w == 0) continue; const float3 d = x.xyz - at; const float l = length(d); if (abs(dot(d, n)) < .35 * l + 1e-5 && l < least) best = d * k, least = l; }
    return best;
}
// The cells of a tile: one cut of the tree, fine enough for each of its pixels.
static const uint kMost = 384, kQueue = 1024;
groupshared float4 gLow, gHigh;
groupshared uint gQueue[kQueue], gTo[64], gOut[kMost], gHead, gTail, gMany;
groupshared float gTotal[64];
// The cells of a tile: one cut of the tree, fine enough for each of its pixels. The group works through the tree together, 64 cells a round, each lane's in the order of its number: so the list is the same however the lanes run.
[shader("compute")] [numthreads(64, 1, 1)]
void csTiles(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint2 across = (g.size + g.tile - 1) / g.tile;
    const uint me = group.x, tile_ = me / 2;
    if (tile_ >= across.x * across.y) return;
    const uint2 t = uint2(tile_ % across.x, tile_ / across.x) * g.tile;
    const uint step = g.tile / 8;
    const uint2 p = t + uint2(lane & 7, lane >> 3) * step + (lane * 5 + (lane >> 3)) % step;
    float4 at = 0;
    if (all(p < g.size)) at = tAt[p];
    // Two lists where a tile holds things at two depths: one cut would be too coarse for either.
    const float z = at.w > 0 ? tDeep[p] : 0;
    gTotal[lane] = z;
    GroupMemoryBarrierWithGroupSync();
    float zLow = 1e30, zHigh = 0;
    for (uint k = 0; k < 64; ++k) if (gTotal[k] > 0) zLow = min(zLow, gTotal[k]), zHigh = max(zHigh, gTotal[k]);
    const float split = zHigh > 1.2 * zLow ? sqrt(zLow * zHigh) : 1e30;
    if (z >= split ? (me & 1) == 0 : (me & 1) != 0) at.w = 0;
    const float3 turn = at.w > 0 ? tN[p].xyz : 0;
    const float3 low = WaveActiveMin(at.w > 0 ? at.xyz : 1e9), high = WaveActiveMax(at.w > 0 ? at.xyz : -1e9);
    const float3 way = WaveActiveSum(turn);
    // waves of 32 lanes: the two halves by way of the group's memory
    const uint half_ = lane / 32;
    static const uint kAt = 0;
    if (lane % 32 == 0) for (uint k = 0; k < 3; ++k) gQueue[half_ * 9 + k] = asuint(low[k]), gQueue[half_ * 9 + 3 + k] = asuint(high[k]), gQueue[half_ * 9 + 6 + k] = asuint(way[k]);
    GroupMemoryBarrierWithGroupSync();
    float3 lo, hi, n;
    for (uint k = 0; k < 3; ++k) lo[k] = min(asfloat(gQueue[k]), asfloat(gQueue[9 + k])), hi[k] = max(asfloat(gQueue[3 + k]), asfloat(gQueue[12 + k])), n[k] = asfloat(gQueue[6 + k]) + asfloat(gQueue[15 + k]);
    n = normalize(n + 1e-9);
    gTotal[lane] = at.w > 0 ? dot(n, turn) : 1;
    GroupMemoryBarrierWithGroupSync();
    if (lo.x > hi.x || g.cells == 0) { if (lane == 0) tileOut[me] = uint4(0, 0, asuint(split), 0); return; }
    float even = 1;
    for (uint k = 0; k < 64; ++k) even = min(even, gTotal[k]);
    const float turned_ = sqrt(saturate(1 - even * even)) + (even < 0 ? 1 : 0);
    const float3 mid = (lo + hi) * .5, reach = (hi - lo) * .5;
    // about how much light there is in all, by a coarse cut; then the cut itself, coarser until it fits
    float total = 0, open = g.open;
    [loop] for (uint turnOf = 0; turnOf < 8; ++turnOf) {
        GroupMemoryBarrierWithGroupSync();
        if (lane == 0) gQueue[0] = 0, gHead = 0, gTail = 1, gMany = 0;
        gTotal[lane] = 0;
        GroupMemoryBarrierWithGroupSync();
        [loop] for (;;) {
            const uint from = gHead, to = gTail, many = gMany;
            GroupMemoryBarrierWithGroupSync();
            if (from >= to || many > kMost) break;
            uint what = 0, i = 0, right = 0;  // 1: taken whole, 2: its halves
            if (from + lane < to) {
                i = gQueue[(from + lane) % kQueue];
                const Walk k = walk[i];
                const bool leaf = (k.map >> 31) != 0;
                const float3 d = k.mid - mid;
                if (turnOf == 0) {
                    const float d2 = max(dot(d, d), 1e-8);
                    if (!leaf && k.size * k.size > .16 * d2) what = 2; else gTotal[lane] += k.w / (d2 + k.size * k.size);
                } else if (k.w > 0) {
                    what = 1;
                    if (!leaf) {
                        // while the cut doesn't fit, the tile counts for less and less of its own size
                        const float3 off = max(abs(d) - reach / float(1u << (2 * (turnOf - 1))), 0);
                        const float d2 = dot(off, off);
                        float ratio = k.size / sqrt(max(d2, 1e-12)) * clamp(sqrt(k.w / (d2 + k.size * k.size) / (total * g.fair)), 1 / g.fairMost, g.fairLeast);
                        if (ratio <= open && ratio * g.astride > open) {
                            const Box b = boxOf(k.box, k.size);
                            const float3 c = d + b.off;
                            if (abs(dot(c, n)) < dot(abs(n), b.half_ + reach) + turned_ * (length(c) + length(b.half_))) ratio *= g.astride;
                        }
                        if (ratio > open) what = 2;
                    }
                }
                if (what == 2) right = walk[i + 1].skip;
            }
            gTo[lane] = what;
            GroupMemoryBarrierWithGroupSync();
            uint halves_ = 0, whole = 0;
            for (uint k = 0; k < lane; ++k) halves_ += gTo[k] == 2, whole += gTo[k] == 1;
            if (what == 2) gQueue[(to + 2 * halves_) % kQueue] = i + 1, gQueue[(to + 2 * halves_ + 1) % kQueue] = right;
            if (what == 1 && many + whole < kMost) gOut[many + whole] = i;
            GroupMemoryBarrierWithGroupSync();
            if (lane == 63) gHead = min(from + 64, to), gTail = to + 2 * (halves_ + (what == 2 ? 1 : 0)), gMany = many + whole + (what == 1 ? 1 : 0);
            GroupMemoryBarrierWithGroupSync();
            if (gTail - gHead > kQueue - 128) { if (lane == 0) gMany = kMost + 1; GroupMemoryBarrierWithGroupSync(); break; }
        }
        GroupMemoryBarrierWithGroupSync();
        if (turnOf == 0) { for (uint k = 0; k < 64; ++k) total += gTotal[k]; continue; }
        if (gMany <= kMost) break;
        open *= 1.4;
    }
    const uint many = min(gMany, kMost);
    if (lane == 0) { uint at_; InterlockedAdd(counts[0], many, at_); gHead = at_; }
    GroupMemoryBarrierWithGroupSync();
    for (uint k = lane; k < many; k += 64) tileCells[gHead + k] = gOut[k];
    if (lane == 0) tileOut[me] = uint4(gHead, many, asuint(split), 0);
}

float brings(uint i, float3 x, float3 n) {
    const Cell k = cells[i];
    const float3 d = k.mid - x;
    const float d2 = max(dot(d, d), 1e-8), far = sqrt(d2);
    const float3 to = d / far;
    const float s = (k.map >> 30 & 1) != 0 ? mapAt(k.map & 0x3fffffff, -to, far, 0).w : grey(k.light) * facesOf(k, to);
    return s * (max(dot(to, n), 0) + .3 * k.size / far) / d2;
}
// About the same for a cell with a map, by one look at it.
float bringsAbout(uint i, float3 x, float3 n) {
    const Walk k = walk[i];
    const float3 d = k.mid - x;
    const float d2 = max(dot(d, d), 1e-8), far = sqrt(d2);
    const uint map = k.map & 0x3fffffff, across = g.atlas / (g.ways + 2);
    const uint2 q = min(uint2(octaOf(-d / far) * g.ways), g.ways - 1);
    const float4 s = sends.Load(int3(uint2(map % across, map / across) * (g.ways + 2) + 1 + q, 0));
    return (grey(s.rgb) + 1e-9) * (max(dot(d, n) / far, 0) + .3 * k.size / far) / d2;
}
float sendsTo(Tri t, float3 x, float3 n, float size) { const float3 d = t.a - x; const float d2 = max(dot(d, d), 1e-8); return grey(t.e) * max(-dot(cross(t.b - t.a, t.c - t.a), d), 0) * (max(dot(d, n), 0) + .1 * size) / (d2 * d2); }
// The place in a cell that a ray goes to: a map of the cell's by what each sends that way, then one of the places whose light got out there.
float3 aimAt(uint i, float u, float3 x) {
    const float3 mid = walk[i].mid;
    const Span k = spans[i];
    const uint2 q = min(uint2(octaOf(normalize(x - mid)) * g.ways), g.ways - 1);
    const uint d = q.y * g.ways + q.x, row = d * (g.own + 1);
    uint lo = k.from, hi = k.to;
    float before = run[row + lo], after = run[row + hi];
    if (after <= before) return mid;
    const float want = lerp(before, after, u);
    while (hi - lo > 1) { const uint m = (lo + hi) / 2; const float r = run[row + m]; if (r <= want) lo = m, before = r; else hi = m, after = r; }
    const uint at = lo * g.ways * g.ways + d, many = npoints[at];
    if (many == 0) return mid;
    return points[at * g.kept + min(uint(saturate((want - before) / max(after - before, 1e-20)) * many), many - 1)];
}
float3 placeIn(uint i, float u, float3 x, float3 n, bool close) {
    if (!close && g.dry != 2) return aimAt(i, u, x);
    if ((walk[i].map & 0x3fffffff) < g.own && !close) i = cells[i].mapOf;
    [loop] for (;;) {
        const uint map = walk[i].map;
        if ((map >> 31) != 0) { if (close) break; }
        if (!close && (map >> 30 & 1) != 0 && (map & 0x3fffffff) < g.own) {
            const float3 mid = walk[i].mid;
            const uint2 q = min(uint2(octaOf(normalize(x - mid)) * g.ways), g.ways - 1);
            const uint at = ((map & 0x3fffffff) * g.ways + q.y) * g.ways + q.x, many = npoints[at];
            if (many == 0) return mid;
            float by[8], sum = 0;
            for (uint j = 0; j < many; ++j) { const float3 d = points[at * g.kept + j] - x; const float d2 = max(dot(d, d), 1e-8); by[j] = max(dot(d, n), 0) / (d2 * sqrt(d2)), sum += by[j]; }
            uint j = min(uint(u * many), many - 1);
            if (sum > 0) { u *= sum; for (j = 0; j + 1 < many && u >= by[j]; ++j) u -= by[j]; }
            return points[at * g.kept + j];
        }
        const uint l = i + 1, r = walk[l].skip;
        const bool about = (walk[l].map >> 30 & 1) != 0 && (walk[r].map >> 30 & 1) != 0;
        const float a = about ? bringsAbout(l, x, n) : brings(l, x, n), e = about ? bringsAbout(r, x, n) : brings(r, x, n), f = a + e > 0 ? a / (a + e) : .5;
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
    if (g.dry == 1) return 1e30;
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
struct Heard { float3 m, way, asked, seen; float narrow, stopped, count, close; float2 wide; };
struct Pick { uint cell; float u, weight, few; float3 tint; };
// What a ray to a cell finds: how far it came (1e30: all the way) and what part of the light it lets by.
float2 sent(Pick a, float3 at, float3 n, float3 gn, bool any_, out float far, out bool under) {
    const float3 from = at + gn * 1e-4;
    const Walk q = walk[a.cell];
    const float dist = length(q.mid - at), near = (q.map & 0x3fffffff) < g.own ? saturate(2 - 2 * dist / g.close) : 0;
    const float3 to = placeIn(a.cell, a.u, at, n, near > 0) - from;
    far = length(to);
    const float3 d = to / far;
    under = dot(d, n) <= 0;
    if (under) return 0;
    const float gl = dot(gn, d);
    const float3 e = gl > 0 ? d : normalize(d - gn * (gl - 1e-4));
    float hit = meets(rest, from, e, 1e-4, max(far - (near > 0 ? .0002 * far : g.near), 2e-4), any_);
    float open = hit < 1e29 ? 0 : 1;
    if (open > 0 && near > 0) {
        const float self = meets(body, from, e, 0, far * .9998 - 1e-5, any_);
        if (self < 1e29) { hit = self, open = 0; if (near < 1) { const Part p = part(cells[a.cell], at, n); open = p.out * (1 - near) / (p.out + (1 - p.out) * near); } }
    }
    return float2(hit, open);
}
// A place's light with nothing else in the way, and of its cells about `many` asked by rays; as sumCells and ask in glow.cpp. The cells it asks are those whose part lies over a number that belongs to place and cell. early: so many first; where they all say `about`, no more.
Heard look(uint2 px, uint sh, uint many, uint early, float about, uint salt, bool first) {
    Heard o = {};
    const float3 at = tAt[px].xyz, n = tN[px].xyz, gn = tG[px].xyz;
    const uint at_ = 2 * (px.y / g.tile * ((g.size.x + g.tile - 1) / g.tile) + px.x / g.tile);
    uint2 l = tile[at_].xy;
    if (tDeep[px] >= asfloat(tile[at_].z)) l = tile[at_ + 1].xy;
    if (l.y == 0) l = tile[at_ ^ 1].xy;  // a pixel between the tile's samples
    float c[kMost];
    float all = 0, close = 0;
    float3 way = 0, w0 = 0, w1 = 0;
    for (uint k = 0; k < l.y; ++k) {
        const Cell q = cells[tileList[l.x + k]];
        Part p;
        if (g.moves == 0) p = part(q, at, n);
        else {  // an open shutter over a body that moves: the mean of two of its moments
            const float3 goes = cellMoves[tileList[l.x + k]] * .28868;
            const Part a = part(q, at + goes, n), b = part(q, at - goes, n);
            p = a, p.m = (a.m + b.m) * .5, p.c = (a.c + b.c) * .5, p.out = (a.out + b.out) * .5, p.close = (a.close + b.close) * .5;
        }
        c[k] = p.c, all += p.c, o.m += p.m;
        if (first) {
            const float f = p.c * q.size * q.size / max(p.far * p.far, 1e-9);
            const float2 x = halves(q.cov[0]), y = halves(q.cov[1]), z = halves(q.cov[2]);
            close += p.close * p.c, way += p.to * p.c, w0 += p.to * p.to * p.c + float3(x, y.x) * f, w1 += p.to.xxy * p.to.yzz * p.c + float3(y.y, z) * f;
        }
    }
    if (all <= 0) return o;
    const float by = 1 / all;
    if (first) {
        o.close = close * by, o.way = way *= by, w0 = w0 * by - way * way, w1 = w1 * by - way.xxy * way.yzz;
        const float3 ax = side(int2(px), int2(1, 0), at, gn), ay = side(int2(px), int2(0, 1), at, gn);
        const float lx = length(ax), ly = length(ay);
        const float3 x = ax / max(lx, 1e-9), y = ay / max(ly, 1e-9);
        o.wide = float2(lx > 0 ? 3.46 * sqrt(max(dot(w0, x * x) + 2 * dot(w1, x.xxy * x.yzz), 1e-10)) / lx : 0, ly > 0 ? 3.46 * sqrt(max(dot(w0, y * y) + 2 * dot(w1, y.xxy * y.yzz), 1e-10)) / ly : 0);
    }
    const float r0 = radical(sh), r1 = second(sh);
    Pick pick[16];
    float3 tint_;
    uint picks = 0;
    for (uint k = 0; k < l.y; ++k) {
        const float part_ = c[k] * by, want = many * part_, want1 = early * part_;
        const uint i = tileList[l.x + k], id = spans[i].id ^ salt;
        const float t = frac(r0 + turned(id));
        if (t >= want) continue;
        const float weight = part_ / min(want, 1) / (want > 1 ? ceil(want - t) : 1), few = part_ / min(want1, 1) / (want1 > 1 ? ceil(want1 - t) : 1), u = r1 + turned(id + 7);
        if (picks < 16) tint_ = cells[i].light / max(grey(cells[i].light), 1e-20);
        for (uint r = 0; float(r) + t < want && picks < 16; ++r) { Pick a; a.cell = i, a.u = frac(u + r * .618034), a.weight = weight, a.few = float(r) + t < want1 ? few : 0, a.tint = tint_; pick[picks++] = a; }
    }
    // the first ones first
    float open[16];
    [ForceUnroll] for (uint turn = 0; turn < 2; ++turn) {
        for (uint k = 0; k < picks; ++k) {
            if ((pick[k].few > 0) == (turn == 1)) continue;
            float far;
            bool under;
            const float2 x = sent(pick[k], at, n, gn, !first || (g.half_ != 0 && (k & 1) != 0), far, under);
            open[k] = under ? -1 : x.y;
            if (under) continue;
            o.count += 1;
            if (x.x < 1e29) o.narrow += 1 / max(x.x, 1e-4) - 1 / far, o.stopped += 1;
        }
        const bool done = turn == 1 || (o.count > 0 && (o.stopped == 0 || o.stopped == o.count) && abs((o.stopped == 0 ? 1 : 0) - about) < .02);
        if (!done) continue;
        for (uint k = 0; k < picks; ++k) {
            const float w = turn == 1 ? pick[k].weight : pick[k].few;
            if (w <= 0 || open[k] < 0) continue;
            const float3 tint = pick[k].tint * w;
            o.asked += tint, o.seen += tint * open[k];
        }
        break;
    }
    return o;
}
// About one and a half pixels' step on a surface, for the test whether a neighbour lies on it; and where a pixel lies.
float3 through(uint2 p) { const float2 q = (float2(p) + .5) / float2(g.size) * 2 - 1; return g.ahead + g.right * q.x - g.up * q.y; }
float stepAt(uint2 p) { const float3 v = through(p); return 3 * tDeep[p] * length(g.right) / float(g.size.x) * length(v) / max(abs(dot(normalize(v), tG[p].xyz)), .1) + 1e-4; }
uint2 pixelOf(uint2 place, float which) { const uint k = uint(which + .5) - 1; return place * 2 + uint2(k & 1, k >> 1); }
[shader("compute")] [numthreads(8, 8, 1)]
void csPlaces(uint3 id : SV_DispatchThreadID) {
    const uint first = ((id.x ^ id.y) & 1) + 2 * ((id.y & 1) ^ (id.x >> 1 & 1));
    float which = 0;
    for (uint k = 0; k < 4 && which == 0; ++k) { const uint2 p = id.xy * 2 + uint2((first ^ k) & 1, (first ^ k) >> 1); if (all(p < g.size) && tDeep[p] > 0) which = 1 + (first ^ k); }
    Heard h = {};
    if (which > 0) h = look(pixelOf(id.xy, which), share(id.xy), g.placeRays, g.placeRays, 2, 0, true);
    oWhole[id.xy] = float4(h.m, which), oWay[id.xy] = float4(h.way, h.count), oAsked[id.xy] = float4(h.asked, h.narrow), oSeen[id.xy] = float4(h.seen, h.stopped), oWide[id.xy] = h.wide;
}

// How far a share may be told, as the rays themselves say. By blocks of 2 x 2 places: what was asked and seen on the block's own surface.
[shader("compute")] [numthreads(8, 8, 1)]
void csBlocks(uint3 id : SV_DispatchThreadID) {
    Block o = {};
    float step = 0;
    const uint2 half_ = (g.size + 1) / 2;
    for (uint k = 0; k < 4; ++k) {
        const uint2 q = id.xy * 2 + uint2(k & 1, k >> 1);
        if (any(q >= half_)) continue;
        const float which = tWhole[q].w, n = tWay[q].w;
        if (which == 0 || n == 0) continue;
        const uint2 p = pixelOf(q, which);
        const float4 a = tAsked[q], s = tSeen[q];
        const float3 at = tAt[p].xyz, turn = tN[p].xyz;
        o.narrow += a.w, o.stopped += s.w;
        if (o.is == 0) o.is = 1, o.at = at, o.n = turn, step = stepAt(p);
        else if (abs(dot(at - o.at, o.n)) > step || dot(turn, o.n) < .9) continue;
        o.asked += grey(a.rgb), o.seen += grey(s.rgb), o.count += n;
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
    const int2 size = (int2(g.size) + 3) / 4;
    const Block o = blocks[id.y * size.x + id.x];
    float2 by = 0;
    if (o.is > 0) {
        // where all rays about agree there is nothing to hold
        float3 t = 0;
        for (int y = -3; y <= 3; ++y) for (int x = -3; x <= 3; ++x) { const int2 p = int2(id.xy) + int2(x, y); if (any(p < 0) || any(p >= size)) continue; const Block q = blocks[p.y * size.x + p.x]; t += float3(q.stopped, q.count, 0); }
        by = t.x == 0 || t.x == t.y ? 1.0 / 24 : 1 / float2(wideAlong(int2(id.xy), o, int2(1, 0)), wideAlong(int2(id.xy), o, int2(0, 1)));
    }
    oBend[id.xy] = by;
}
// Each place's widths in pixels, and whether the pixels there ask for themselves.
Texture2D<float2> tSpread;
[shader("compute")] [numthreads(8, 8, 1)]
void csWide(uint3 id : SV_DispatchThreadID) {
    const int2 b = int2(id.xy / 2), size = (int2(g.size) + 3) / 4;
    float2 sum = 0, narrow = 0;
    float by = 0;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        const int2 p = b + int2(x, y);
        if (any(p < 0) || any(p >= size)) continue;
        const Block q = blocks[p.y * size.x + p.x];
        const float2 w = tBend[p];
        narrow += float2(q.narrow, q.stopped);
        if (w.x <= 0) continue;
        const float t = (2 - abs(x)) * (2 - abs(y));
        sum += t * w, by += t;
    }
    const float2 bends = by > 0 ? by / sum : 1e9;
    const float fast = narrow.y > 0 ? narrow.x / narrow.y : 0;
    const float2 wide = fast > 0 ? tSpread[id.xy] / fast : float2(1e9);
    const bool dense = min(bends.x, bends.y) < g.dense;
    const float2 win = max(min(clamp(g.reach * wide, 1, g.widest), bends * (dense ? .5 : 1)), 1);
    oWide[id.xy] = float2(narrow.y > 0 && tWay[id.xy].w > 0 && (dense || min(wide.x, wide.y) < g.least) ? -win.x : win.x, win.y);
}
// The places' filter: rows, then columns. A neighbour counts where it lies on the place's plane and faces the same way.
struct Sum { float3 asked, seen; };
Sum along(uint2 id, int2 by, float width) {
    Sum o = {};
    const uint2 px = pixelOf(id, tWhole[id].w);
    const float z = tDeep[px], tol = 2 * stepAt(px);
    const float3 n = tTurn[px].xyz, gn = tG[px].xyz;
    const float a = dot(through(px), gn) * z;
    const float wide = max(width * .5, 1);
    const int R = int(ceil(wide));
    const int2 half_ = int2(g.size + 1) / 2;
    for (int u = -R; u <= R; ++u) {
        const int2 q = int2(id) + by * u;
        if (any(q < 0) || any(q >= half_)) continue;
        const float k = 1 - abs(u) / (wide + 1), which = tWhole[q].w;
        if (k <= 0 || which == 0) continue;
        const uint2 p = pixelOf(q, which);
        if (abs(dot(through(p), gn) * tDeep[p] - a) > tol || dot(tTurn[p].xyz, n) < .9) continue;
        o.asked += tAsked[q].rgb * k, o.seen += tSeen[q].rgb * k;
    }
    return o;
}
[shader("compute")] [numthreads(8, 8, 1)]
void csAcross(uint3 id : SV_DispatchThreadID) {
    Sum o = {};
    if (tWhole[id.xy].w > 0) o = along(id.xy, int2(1, 0), abs(tWide[id.xy].x));
    oAsked[id.xy] = float4(o.asked, 0), oSeen[id.xy] = float4(o.seen, 0);
}
[shader("compute")] [numthreads(8, 8, 1)]
void csDown(uint3 id : SV_DispatchThreadID) {
    float3 o = 0;
    if (tWhole[id.xy].w > 0) { const Sum s = along(id.xy, int2(0, 1), tWide[id.xy].y); o = select(s.asked > 1e-20, s.seen / max(s.asked, 1e-20), 0); }
    oShare[id.xy] = float4(o, 0);
}
// Each pixel: read from the places about it that lie on its surface, each turned to the pixel's own normal; or put on the list, where none does or where the places say that it asks for itself.
float readAt(uint2 px, out float3 light, out float share_, out bool alone) {
    light = 0, share_ = 0, alone = false;
    const float z = tDeep[px], tol = stepAt(px);
    const float3 n = tTurn[px].xyz, gn = tG[px].xyz;
    const float a = dot(through(px), gn) * z;
    const int2 half_ = int2(g.size + 1) / 2;
    float sum = 0, least = 1e30, most = 0;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        const int2 q = int2(px / 2) + int2(x, y);
        if (any(q < 0) || any(q >= half_)) continue;
        const float4 m = tWhole[q];
        if (m.w == 0) continue;
        const uint2 p = pixelOf(q, m.w);
        const float2 d = max(2.5 - abs(float2(p) - float2(px)), 0);
        const float f = d.x * d.y;
        if (f <= 0) continue;
        const float3 turn = tTurn[p].xyz;
        if (abs(dot(through(p), gn) * tDeep[p] - a) > tol || dot(turn, n) < g.alike) continue;
        alone |= tWide[q].x < 0;
        const float3 way = tWay[q].xyz, s = tShare[q].rgb;
        const float k = (max(dot(way, n), 0) + .1) / (max(dot(way, turn), 0) + .1);
        alone |= k < .5 || k > 2;  // turned so far that it has to look for itself
        const float lum = grey(m.rgb) * k;
        if (all(d >= .5)) least = min(least, lum), most = max(most, lum);
        light += m.rgb * s * (f * k), share_ += grey(s) * f, sum += f;
    }
    if (most > least * (1 + g.uneven)) alone = true;
    if (sum > 0) light /= sum, share_ /= sum;
    return sum;
}
groupshared uint found;
[shader("compute")] [numthreads(8, 8, 1)]
void csRead(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex) {
    if (index == 0) found = 0;
    GroupMemoryBarrierWithGroupSync();
    const bool some = all(id.xy < g.size) && tDeep[id.xy] > 0;
    float3 light = 0;
    bool mine = false;
    uint at = 0;
    if (some) { float s; bool alone; mine = readAt(id.xy, light, s, alone) <= 0 || alone; if (mine) InterlockedAdd(found, 1, at); }
    GroupMemoryBarrierWithGroupSync();
    uint many = found;
    if (index == 0 && many > 0) { uint from; InterlockedAdd(counts[0], many, from); found = from; }
    GroupMemoryBarrierWithGroupSync();
    if (any(id.xy >= g.size)) return;
    if (mine) list[found + at] = uint2(id.x | id.y << 16, g.part << 4);
    oIndex[id.xy] = mine ? found + at + 1 : 0;
    oLit[id.xy] = float4(light, some ? 1 : 0);
}
uint pack(float a, float b) { return f32tof16(a) | f32tof16(b) << 16; }
[shader("compute")] [numthreads(64, 1, 1)]
void csOwn(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.listed) return;
    const uint at = listed[id.x].x;
    const uint2 p = uint2(at & 0xffff, at >> 16);
    float3 light;
    float about;
    bool alone;
    if (readAt(p, light, about, alone) <= 0) about = 2;
    const Heard h = look(p, share(p), about > 1.5 ? 4 : g.ownRays, g.early, about, 0x9e37u, false);
    Own o;
    o.whole = h.m, o.asked[0] = pack(h.asked.x, h.asked.y), o.asked[1] = pack(h.asked.z, h.count), o.seen[0] = pack(h.seen.x, h.seen.y), o.seen[1] = pack(h.seen.z, h.stopped);
    ownOut[id.x] = o;
}
// Among the listed pixels: rows, then columns.
float2 widthsAt(uint2 px, out float tol) {
    const float z = tDeep[px], step = stepAt(px);
    const float3 n = tTurn[px].xyz, gn = tG[px].xyz;
    const float a = dot(through(px), gn) * z;
    const int2 half_ = int2(g.size + 1) / 2;
    float2 o = 24;
    tol = step;
    bool some = false;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        const int2 q = int2(px / 2) + int2(x, y);
        if (any(q < 0) || any(q >= half_) || tWhole[q].w == 0) continue;
        const uint2 p = pixelOf(q, tWhole[q].w);
        if (abs(dot(through(p), gn) * tDeep[p] - a) > 2 * step || dot(tTurn[p].xyz, n) < .9) continue;
        o = min(o, abs(tWide[q])), some = true;
    }
    return some ? min(o, 12) : 2;
}
Sum mineAlong(uint2 px, int2 by, float width, float tol, bool rows) {
    Sum o = {};
    const float3 n = tTurn[px].xyz, gn = tG[px].xyz;
    const float a = dot(through(px), gn) * tDeep[px];
    const int R = int(ceil(width));
    for (int u = -R; u <= R; ++u) {
        const int2 p = int2(px) + by * u;
        if (any(p < 0) || any(p >= int2(g.size))) continue;
        const float k = 1 - abs(u) / (width + 1);
        const uint i = tIndex[p];
        if (k <= 0 || i == 0 || abs(dot(through(p), gn) * tDeep[p] - a) > tol || dot(tTurn[p].xyz, n) < .9) continue;
        if (rows) { const Own q = ownIn[i - 1]; o.asked += float3(halves(q.asked[0]), halves(q.asked[1]).x) * k, o.seen += float3(halves(q.seen[0]), halves(q.seen[1]).x) * k; }
        else { const uint4 q = sumIn[i - 1]; o.asked += float3(halves(q.x), halves(q.y).x) * k, o.seen += float3(halves(q.y).y, halves(q.z)) * k; }
    }
    return o;
}
[shader("compute")] [numthreads(64, 1, 1)]
void csOwnAcross(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.listed) return;
    const uint at = listed[id.x].x;
    const uint2 p = uint2(at & 0xffff, at >> 16);
    float tol;
    const Sum o = mineAlong(p, int2(1, 0), widthsAt(p, tol).x, tol, true);
    sumOut[id.x] = uint4(pack(o.asked.x, o.asked.y), pack(o.asked.z, o.seen.x), pack(o.seen.y, o.seen.z), 0);
}
[shader("compute")] [numthreads(64, 1, 1)]
void csOwnDown(uint3 id : SV_DispatchThreadID) {
    if (id.x >= g.listed) return;
    const uint at = listed[id.x].x;
    const uint2 p = uint2(at & 0xffff, at >> 16);
    float tol;
    const Sum o = mineAlong(p, int2(0, 1), widthsAt(p, tol).y, tol, false);
    oLit[p] = float4(ownIn[id.x].whole * select(o.asked > 1e-20, o.seen / max(o.asked, 1e-20), 0), 1);
}

// The maps: for each cell of the maps' size and each of 64 directions, what is sent there and what of it gets out.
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

// ---- From the cells' own maps to all: running sums by direction, in three steps; a larger cell's map is a difference of two.
struct Row { float4 a; float b; };  // what gets out, by channel; what more reaches a place before the part that hides it; that times its distance
StructuredBuffer<float4> mapIn;
RWStructuredBuffer<Row> rowsOut;
StructuredBuffer<Row> rowsIn;
RWStructuredBuffer<Row> partsOut;
StructuredBuffer<Row> partsIn;
RWStructuredBuffer<float> runOut;
static const uint kRun = 128;
Row rowAt(uint map, uint d) { Row o; o.a = mapIn[(map * 64 + d) * 2], o.b = mapIn[(map * 64 + d) * 2 + 1].x; return o; }
[shader("compute")] [numthreads(64, 1, 1)]
void csRunParts(uint3 group : SV_GroupID, uint d : SV_GroupIndex) {
    Row o = {};
    for (uint m = group.x * kRun; m < min((group.x + 1) * kRun, g.own); ++m) { const Row r = rowAt(m, d); o.a += r.a, o.b += r.b; }
    partsOut[group.x * 64 + d] = o;
}
[shader("compute")] [numthreads(64, 1, 1)]
void csRun(uint3 group : SV_GroupID, uint d : SV_GroupIndex) {
    Row o = {};
    for (uint k = 0; k < group.x; ++k) { const Row r = partsIn[k * 64 + d]; o.a += r.a, o.b += r.b; }
    const uint first = group.x * kRun;
    if (first == 0) rowsOut[d] = o, runOut[d * (g.own + 1)] = 0;
    for (uint m = first; m < min(first + kRun, g.own); ++m) {
        const Row r = rowAt(m, d);
        o.a += r.a, o.b += r.b;
        rowsOut[(m + 1) * 64 + d] = o, runOut[d * (g.own + 1) + m + 1] = grey(o.a.rgb) + 1e-3 * o.a.w;
    }
}
StructuredBuffer<uint> mapCell;  // by map, whose
RWTexture2D<float4> sendsOut;
RWTexture2D<float> hiddenOut;
[shader("compute")] [numthreads(10, 10, 1)]
void csAtlas(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    const uint map = group.x;
    if (map >= g.mapsAll) return;
    // the border: over an edge the octahedron folds
    int2 q = int2(lane.xy) - 1;
    const int w = int(g.ways);
    if (q.x < 0 || q.x >= w) q = int2(clamp(q.x, 0, w - 1), w - 1 - q.y);
    if (q.y < 0 || q.y >= w) q = int2(w - 1 - q.x, clamp(q.y, 0, w - 1));
    const uint d = uint(q.y * w + q.x), across = g.atlas / (g.ways + 2);
    Row o;
    if (map < g.own) o = rowAt(map, d);
    else { const Span k = spans[mapCell[map]]; const Row a = rowsIn[k.from * 64 + d], b = rowsIn[k.to * 64 + d]; o.a = max(b.a - a.a, 0), o.b = max(b.b - a.b, 0); }
    const uint2 to = uint2(map % across, map / across) * (g.ways + 2) + lane.xy;
    sendsOut[to] = o.a, hiddenOut[to] = o.b;
}
