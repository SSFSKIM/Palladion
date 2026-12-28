// The light that what glows throws on the surfaces of a view, from the cells that engine.glow made of it.
//
//   csTiles   for each 16 x 16 pixels one cut of the tree, or two where they lie at two depths: cells that are small against how
//             far off they are, fine enough for each pixel of the tile
//   csFields  what the far ones of a tile's cells give anywhere in it, all together: they are most of them
//   csPlaces  one pixel of every 2 x 2: its light with nothing in the way, summed over the tile's cells, its mean way and how
//             wide it is spread, and some rays to places in those cells whose light got out, by how much each gives
//   csBlocks, csBend, csWide   how far a share of the light may be told of its neighbours, along rows and columns: as the
//             rays themselves say, which know how far off what stops them is and where what they find begins to bend
//   csAcross, csDown   that filter, over the places of one plane
//   csRead    each surface of each pixel, from the places about it that lie on it, turned to its own normal; or on a list, where
//             there are none or the shadow is too narrow to be told
//   csOwn, csOwnAcross, csOwnDown   those, by rays of their own
//
// A place is asked in the same way in every frame: what it throws its lots by is its pixel and the cells' names, so nothing boils
// and nothing here knows of another frame. Light is told as what a matte white surface sends back of it.
#include "../view3d/surfaces.slang"
#include "../rays/let_by.slang"
#include "../cells/cells.slang"
#include "cell.slang"

struct Block { float3 at; float count; float3 n; float is; float3 asked; float narrow; float3 seen; float stopped; float3 squares; float pad; };
struct Own { float3 whole; uint asked[2], seen[2]; };  // halves
struct Asker { uint pixel, what, says[2], whole[2]; };  // `list` below
struct Listed { uint cell, name; float gives; };  // about what it gives in the middle of its tile; less than 0: each place sums it up for itself
// What a tile's far cells give together, anywhere in a box about its surfaces: light that grows evenly with the normal's turn, between the
// box's eight corners.
struct Field {
    float3 mid; float leans;       // how far from the mean normal its surfaces lean: of their sine
    float3 x; float near;          // the box's axes over their half lengths; how much of the light is near cells', about
    float3 y; float all;           // what all cells give, about
    float3 z; float reach;
    float3 half_; float pad;       // of the box along the world's axes
    float v[72];                   // corner, colour, axis
    float way[4], w0[3], w1[3], unused[2];  // of the far cells, by what they give: the sum of ways and of what they give, and of the ways' products
};

struct View {  // what a pass is told, in a row of its table: cpp/render/glow's light.cpp
    SurfaceCamera camera;
    float3 shift;        // from the scene's origin to the anchor that the cells' places are counted from, less: a cell's place here is its own less this
    float scale;         // light is kept times this
    // engine.glow's product
    Head* head;
    Lit* lit;
    Walk* walk;
    Pair* pairs;
    Leaf* leaves;
    Cell* cells;
    Piece* pieces;
    float* running;
    uint* kept;
    uint* maps;
    uint* owners;
    // The CPU's
    float* dots;         // of each of the 81 squares between a map's directions, how far its four agree: six products
    uint* starts;        // view3d::chunk_starts' words, or null
    // The view's surfaces and what is kept for them
    uint4* others;
    uint2* rest;         // of a pixel's other surfaces, by Surface::index: three halves of light, and how much is let by
    uint* glints;        // what a gloss sees: view3d/lamps_of.slang's LitGlow says how it lies
    // Own
    uint4* tiles;        // two a tile: where its list begins, how many cells are in it, and how a surface is told to be of the second: view3d/surfaces.slang's ofSecond
    Listed* listed;      // the cells of the tiles' lists
    Field* fields;       // of each list
    Block* blocks;
    Asker* list;         // the surfaces that ask for themselves: the pixel; which of its surfaces, in 255ths from the eighth bit on how much
                         // what they hear themselves counts beside what the places about say, and from the sixteenth on by how many rays; and
                         // what those say, in halves; and the light with nothing in the way, from them too: the fourth is 0 where they can't tell
    Own* own;
    uint4* sums;
    uint* counts;        // the dispatches over the list, three words, and its length; from the eighth on how many cells the tiles list, how many
                         // surfaces, the most of `rest` that any has, and how many glints: more than there is room for, and the frame is drawn again
    uint64_t textures;   // where their handles lie, by the numbers below, each as the pass has it, to read or to write; no pointer to them, which Metal
                         // refuses in what a push leads to
    uint room, listedRoom, listRoom, restRoom, glintRoom, unused;
    uint rays, raysOwn;
};
struct Push {
    View* view;
    uint asks, pad;
    DescriptorHandle<RaytracingAccelerationStructure> scene;  // of all that is opaque, by the masks of glowing bodies
};
[[vk::push_constant]] ConstantBuffer<Push> g;

static const uint kTile = 16;
static const uint K = 0, S = 1, More = 2, Whole = 3, Way = 4, Asked = 5, Seen = 6, Spread = 7, Bend = 8, Wide = 9, RowsAsked = 10, RowsSeen = 11, Share = 12, Index = 13, Squares = 14, Light = 15;
static const float kOpen = .15;       // a cell is taken whole where its size is under this part of how far off it is
static const float kCorners = .35;    // over this, a leaf's pieces are summed up corner by corner
static const float kAstride = 2.5;    // a cell that the place's horizon cuts counts as so much nearer
static const float kTurned = .8;      // a tile's normals that agree less than this part in two
static const float kFair = .05, kFairMost = 4, kFairLeast = 3;  // what gives little may be told more roughly
static const float kHere = .5;        // and for one place of a tile no cell is larger than this part of its way
static const float kSmooth = .12;     // a cell is far where a tile is under this part of the way to it
static const float kReach = .2, kWidest = 24, kBend = .1, kSure = 1, kDense = 20, kLeast = 3, kAlike = .6;

SurfaceCamera* eye() { return (SurfaceCamera*)g.view; }  // its first
uint2 size() { return uint2(g.view->camera.width, g.view->camera.height); }
uint2 half2() { return (size() + 1) / 2; }
int2 quarter() { return (int2(size()) + 3) / 4; }
bool isPair(uint n) { return n < g.view->room; }
bool isLeaf(uint n) { return n >= 2 * g.view->room; }
float turned(uint i) { return float(hashOf(i) >> 8) * (1.0 / 16777216.0); }
// A place's two numbers, from 0 to 1. The first ones of its 2 x 2, 4 x 4 and so on are spread evenly over both, and any other block's too, each by a turn
// of its own: so what few of them bring, in a narrow strip as well, errs to no side.
uint mixing(uint x, uint by) { x += by, x ^= x * 0x6c50b47cu, x ^= x * 0xb82f1e52u, x ^= x * 0xc7afe638u, x ^= x * 0x8d22f6e6u; return x; }
float2 lotsOf(uint2 p) {
    uint i = 0, o = 0;
    for (uint k = 0; k < 13; ++k) i |= (p.x >> k & 1) << (2 * k) | (p.y >> k & 1) << (2 * k + 1);
    for (uint v = 0x80000000u, j = i; j != 0; j >>= 1, v ^= v >> 1) if ((j & 1) != 0) o ^= v;
    return float2(reversebits(mixing(i, 0x51633e2du)) >> 8, reversebits(mixing(reversebits(o), 0x68bc21ebu)) >> 8) * (1.0 / 16777216.0);
}

// Nine bits for each colour and five for their exponent.
uint sharedExponent(float3 c) {
    c = clamp(c, 0.0, 65408.0);
    const float top = max(c.x, max(c.y, c.z));
    const float e = max(floor(log2(max(top, 1e-9))) + 1.0, -15.0);
    const float up = top * exp2(9.0 - e) > 511.4 ? e + 1.0 : e;
    const uint3 m = uint3(min(c * exp2(9.0 - up) + 0.5, 511.0));
    return m.x | m.y << 9 | m.z << 18 | uint(up + 15.0) << 27;
}
struct Box { float3 off, half_; };
Box boxOf(uint b[3], float size) { const float2 x = wholes(b[0]), y = wholes(b[1]), z = wholes(b[2]); Box o; o.half_ = float3(x, y.x) * size, o.off = float3(y.y, z) * size; return o; }
float formOf(uint a[3], float3 d) { const float2 x = wholes(a[0]), y = wholes(a[1]), z = wholes(a[2]); return x.x * d.x * d.x + x.y * d.y * d.y + y.x * d.z * d.z + 2 * (y.y * d.x * d.y + z.x * d.x * d.z + z.y * d.y * d.z); }
float3 lightOf(Lit k) { return float3(k.light[0], k.light[1], k.light[2]); }
float3 midOf(Lit k) { return float3(k.mid[0], k.mid[1], k.mid[2]) - g.view->shift; }
float3 midOf(Walk k) { return float3(k.mid[0], k.mid[1], k.mid[2]) - g.view->shift; }

// What a map says it sends one way: light over the cell's weight, and what more of it reaches a place before the part that hides
// it. A mean of four directions falls short of one, which is made good.
float4 mapAt(uint map, float3 to, float far, out float3 from) {  // `from`: of the light, in the cell's box, -1 to 1
    const float2 u = octaOf(to) * float(kWays) + .5;
    const uint2 at = min(uint2(u), kWays);
    const float2 f = u - float2(at);
    const float w[4] = { (1 - f.x) * (1 - f.y), f.x * (1 - f.y), (1 - f.x) * f.y, f.x * f.y };
    static const uint kAcross = kWays + 2, kTexels = kAcross * kAcross;
    uint* m = g.view->maps + map * (kTexels * 3 + kTexels / 2);
    float* d = g.view->dots + 6 * (at.y * (kWays + 1) + at.x);
    float4 s = 0;
    float off = 0, by = 0;
    from = 0;
    const float all = w[0] * w[0] + w[1] * w[1] + w[2] * w[2] + w[3] * w[3] + 2 * (w[0] * (w[1] * d[0] + w[2] * d[1] + w[3] * d[2]) + w[1] * (w[2] * d[3] + w[3] * d[4]) + w[2] * w[3] * d[5]);
    for (uint k = 0; k < 4; ++k) {
        const uint t = (at.y + (k >> 1)) * kAcross + at.x + (k & 1);
        const float4 one = float4(wholes(m[2 * t]), wholes(m[2 * t + 1]));
        const uint place = m[2 * kTexels + kTexels / 2 + t];
        s += w[k] * one;
        from += w[k] * abs(grey(one.rgb)) * (float3(place & 1023, place >> 10 & 1023, place >> 20 & 1023) - 511.5), by += w[k] * abs(grey(one.rgb));
        off += w[k] * wholes(m[2 * kTexels + t / 2])[t & 1];
    }
    from *= 1 / max(by * 511.5, 1e-20);
    const float up = 1 / sqrt(max(all, .25));
    const float3 o = max(s.rgb, 0) * up;
    const float have = grey(o);
    if (s.w <= 0) return float4(o, have);
    const float t = saturate(1.5 - far * s.w / max(off, 1e-20) * 1.5), more = s.w * up * t * t * (3 - 2 * t);
    return float4(more > 0 ? (have > 0 ? o * (1 + more / have) : float3(more)) : o, have + more);
}
float facesOf(Lit q, float3 to) {
    const float2 xy = wholes(q.normal[0]), z = wholes(q.normal[1]);
    const float two = max(formOf(q.normals, to), 0), all = z.y * sqrt(two), up = -dot(float3(xy, z.x), to);
    return max(up, 0) + .5 * max(all - abs(up), 0) * exp(-.7 * up * up / max(two - up * up, 1e-9));
}
float cornersLight(float3 a_, float3 b_, float3 c_, float3 n) {  // from the place
    float3 q[3] = { a_, b_, c_ }, p[4];
    if (dot(a_, cross(b_ - a_, c_ - a_)) >= 0) return 0;
    uint k = 0;
    for (uint i = 0; i < 3; ++i) {
        const float3 a = q[i], b = q[(i + 1) % 3];
        const float da = dot(a, n), db = dot(b, n);
        if (da > 0 && k < 4) p[k++] = a;
        if (da * db < 0 && k < 4) p[k++] = a + (b - a) * (da / (da - db));
    }
    if (k < 3) return 0;
    float sum = 0;
    for (uint i = 0; i < k; ++i) {
        const float3 a = normalize(p[i]), b = normalize(p[(i + 1) % k]), c = cross(a, b);
        const float s = length(c);
        if (s > 1e-9) sum += atan2(s, dot(a, b)) * dot(n, c) / s;
    }
    return max(-sum, 0) / (2 * 3.14159265);
}
// How near the place is to a cell whose own body its rays have to look at: 1 to 0.
float nearOf(uint number, uint map, float dist) { return isPair(number) ? 0.0 : saturate(2 - 2 * dist / (kClose * asfloat(g.view->owners[2 * map]))); }

struct Part { float3 m; float c, out, close, far; float3 to; };
// What one cell gives a place with nothing else in the way.
Part part(uint number, Lit k, float3 at, float3 n) {
    Part o = {};
    const float size = k.size;
    const Box b = boxOf(k.box, size);
    const bool mapped = !isLeaf(number);
    // A pair's own map lies behind the cells'.
    const uint map = isPair(number) ? g.view->room + number : k.map;
    float3 d = midOf(k) - at;
    if (dot(d + b.off, n) + dot(abs(n), b.half_) <= 0) return o;
    if (mapped) {
        // What a body sends one way comes from some place in the cell, not from its middle: of what stands in a mould from the edge that is open.
        const float far = length(d);
        float3 from;
        mapAt(map, -d / max(far, 1e-9), far, from);
        d += (b.off + from * b.half_) * (1 - nearOf(number, k.map, far));
    }
    const float d2 = max(dot(d, d), 1e-12), dist = sqrt(d2);
    const float3 to = d / dist;
    o.to = to, o.far = dist, o.out = 1;
    const float h = dot(d, n), c = dot(midOf(k) - at + b.off, n), r = dot(abs(n), b.half_);
    const float faces = facesOf(k, to);
    if (faces <= 1e-6) return o;
    const float3 gives = lightOf(k);
    const float w = grey(gives);
    o.close = nearOf(number, k.map, dist);
    float3 unused;
    float4 sent = mapAt(map, -to, dist, unused);
    float3 all = gives * faces;
    if (mapped) {
        sent *= w;
        const float most = w * faces, has = max(sent.w, 1e-20);
        all = lerp(sent.rgb * min(most / has, 1), all, o.close);
        if (o.close > 0) all = lerp(sent.rgb * (most / has), gives * faces, o.close), o.out = saturate(has / max(most, 1e-20));
    } else {
        o.out = saturate(sent.w / max(facesOf(g.view->lit[g.view->room + k.map], to), 1e-20));
    }
    const float sg = size * sqrt(max(formOf(k.spread, n), 0)) * 1.7320508 + 1e-9;
    const float high = min(h + sg, c + r), low = max(h - sg, c - r);
    const float up = low >= 0 ? h : high <= 0 ? 0 : high * high / (2 * max(high - low, 1e-9));
    float solid;
    if (mapped) {
        const float2 x = wholes(k.spread[0]), y = wholes(k.spread[1]), z = wholes(k.spread[2]);
        const float3 cd = float3(x.x * d.x + y.y * d.y + z.x * d.z, y.y * d.x + x.y * d.y + z.y * d.z, z.x * d.x + z.y * d.y + y.x * d.z) * (size * size);
        const float e = (7.5 * dot(d, cd) / d2 - 1.5 * size * size) / d2 - (h > sg ? 3 * dot(n, cd) / (h * d2) : 0);
        solid = clamp(1 + e, .4, 1.6) / d2;
    } else solid = 1 / (d2 + size * size * max(wholes(k.area).x * faces / 3.14159265, 1));
    o.m = all * (solid * up / dist / 3.14159265);
    if (!mapped && size / dist > kCorners) {
        float3 sum = 0;
        const uint looked = min(k.many, 64);  // of more, evenly so many: a mesh much finer than its cells
        for (uint t = 0; t < looked; ++t) {
            const Piece p = g.view->pieces[k.from + (looked == k.many ? t : uint(uint64_t(t) * k.many / looked))];
            const float3 from = at + g.view->shift;
            sum += light(p) * (cornersLight(corner(p, 0) - from, corner(p, 1) - from, corner(p, 2) - from, n) * float(k.many) / float(looked));
        }
        o.m = lerp(o.m, sum, min((size / dist / kCorners - 1) * 2, 1));
    }
    o.m *= o.out + (1 - o.out) * o.close;
    o.c = grey(o.m);
    return o;
}

// Of a cell that is far off and all above the horizon: a colour and a way, whose product with a normal is what it gives there.
float3 sends(uint number, Lit k, float3 at, out float3 way, out float3 d) {
    const Box b = boxOf(k.box, k.size);
    const bool mapped = !isLeaf(number);
    const uint map = isPair(number) ? g.view->room + number : k.map;
    float3 from;
    d = midOf(k) - at;
    if (mapped) {
        const float far = length(d);
        mapAt(map, -d / max(far, 1e-9), far, from);
        d += b.off + from * b.half_;
    }
    const float d2 = max(dot(d, d), 1e-12), dist = sqrt(d2), size = k.size;
    const float3 to = d / dist, gives = lightOf(k);
    const float faces = facesOf(k, to);
    way = 0;
    if (faces <= 1e-6) return 0;
    const float4 sent = mapAt(map, -to, dist, from);
    if (!mapped) {
        way = d / (d2 + size * size * max(wholes(k.area).x * faces / 3.14159265, 1)) / dist;
        return gives * faces * (saturate(sent.w / max(facesOf(g.view->lit[g.view->room + k.map], to), 1e-20)) / 3.14159265);
    }
    const float2 x = wholes(k.spread[0]), y = wholes(k.spread[1]), z = wholes(k.spread[2]);
    const float3 cd = float3(x.x * d.x + y.y * d.y + z.x * d.z, y.y * d.x + x.y * d.y + z.y * d.z, z.x * d.x + z.y * d.y + y.x * d.z) * (size * size);
    way = (d * clamp(1 + (7.5 * dot(d, cd) / d2 - 1.5 * size * size) / d2, .4, 1.6) - 3 * cd / d2) / (d2 * dist);
    return sent.rgb * (grey(gives) * min(faces / max(sent.w, 1e-20), 1) / 3.14159265);
}
// Whether a cell of the tile's cut is too coarse for this place of it: the cut goes by all that lies in the tile, and only so fine as there is room for.
bool tooCoarse(uint number, Walk k, float3 at) {
    if (isLeaf(number)) return false;
    const float3 d = midOf(k) - at;
    return k.size * k.size > kHere * kHere * dot(d, d);
}
// The same as part, of what is below it where it is too coarse.
Part partHere(uint number, float3 at, float3 n) {
    const View v = *g.view;
    if (!tooCoarse(number, v.walk[number], at)) return part(number, v.lit[number], at, n);
    Part o = {};
    uint open[32];
    uint many = 1, left = 64;
    open[0] = number;
    while (many > 0) {
        const uint i = open[--many];
        const Walk k = v.walk[i];
        const uint below = isPair(i) ? 2 : k.many;
        if (tooCoarse(i, k, at) && below <= left && many + below <= 32) {
            left -= below;
            for (uint j = 0; j < below; ++j) open[many++] = isPair(i) && j == 1 ? k.many : k.from + j;
            continue;
        }
        const Part p = part(i, v.lit[i], at, n);
        o.m += p.m, o.c += p.c, o.out += p.out * p.c, o.close += p.close * p.c, o.far += p.far * p.c, o.to += p.to * p.c;
    }
    const float by = 1 / max(o.c, 1e-30);
    o.out *= by, o.close *= by, o.far *= by, o.to *= by;
    return o;
}
// Adds a cell's part to the sum of ways and of their products, for how wide the light is spread as a place sees it.
void spreads(Lit q, Part p, inout float3 way, inout float3 w0, inout float3 w1) {
    const float f = p.c * q.size * q.size / max(p.far * p.far, 1e-9);
    const float2 x = wholes(q.spread[0]), y = wholes(q.spread[1]), z = wholes(q.spread[2]);
    way += p.to * p.c, w0 += p.to * p.to * p.c + float3(x, y.x) * f, w1 += p.to.xxy * p.to.yzz * p.c + float3(y.y, z) * f;
}
// Whether a surface leans no further than those that a tile's far cells were found for: one that lies between the tile's samples, as a thin wall in a floor's
// crack, may; and whether it lies among them, as what stands far behind the tile's nearest may not. Else every cell counts as near.
bool liesSo(Field* f, float3 at, float3 n) {
    const float c = dot(n, f->z) * length(f->z) / dot(f->z, f->z);
    const float3 off = at - f->mid;
    return c > 0 && 1 - c * c <= f->leans * f->leans && dot(off, off) <= 4 * f->reach * f->reach;
}
// What the far cells give at a place.
float3 fieldAt(Field* f, float3 at, float3 n) {
    const float3 p = at - f->mid, u = clamp(float3(dot(p, f->x), dot(p, f->y), dot(p, f->z)), -1.5, 1.5) * .5 + .5;
    float3 o = 0;
    for (uint k = 0; k < 8; ++k) {
        const float w = ((k & 1) != 0 ? u.x : 1 - u.x) * ((k & 2) != 0 ? u.y : 1 - u.y) * ((k & 4) != 0 ? u.z : 1 - u.z);
        const uint a = 9 * k;
        o += w * float3(dot(n, float3(f->v[a], f->v[a + 1], f->v[a + 2])), dot(n, float3(f->v[a + 3], f->v[a + 4], f->v[a + 5])), dot(n, float3(f->v[a + 6], f->v[a + 7], f->v[a + 8])));
    }
    return max(o, 0);
}

// ---- What a pass reads and writes -------------------------------------------------------------------------------------

float4 read4(uint t, int2 p) { return ((DescriptorHandle<Texture2D<float4>>*)g.view->textures)[t].Load(int3(p, 0)); }
float2 read2(uint t, int2 p) { return ((DescriptorHandle<Texture2D<float2>>*)g.view->textures)[t].Load(int3(p, 0)); }
uint read1(uint t, int2 p) { return ((DescriptorHandle<Texture2D<uint>>*)g.view->textures)[t].Load(int3(p, 0)); }
uint2 readKey(uint t, int2 p) { return ((DescriptorHandle<Texture2D<uint2>>*)g.view->textures)[t].Load(int3(p, 0)); }
void write4(uint t, int2 p, float4 v) { ((DescriptorHandle<RWTexture2D<float4>>*)g.view->textures)[t].Store(p, v); }
void write2(uint t, int2 p, float2 v) { ((DescriptorHandle<RWTexture2D<float2>>*)g.view->textures)[t].Store(p, v); }
void write1(uint t, int2 p, uint v) { ((DescriptorHandle<RWTexture2D<uint>>*)g.view->textures)[t].Store(p, v); }

uint countAt(int2 p) { return min(readKey(K, p).y >> 28, 4); }
Surface surfaceOf(int2 p, uint k) {
    if (k == 0) return unpackSurface(readKey(K, p), readKey(S, p), kFirstSurface);
    const uint index = read1(More, p) + k - 1;
    const uint4 r = g.view->others[index];
    return unpackSurface(r.xy, r.zw, index);
}
// A surface as a place that light is asked at.
struct Spot {
    float3 at, flat, normal;
    float3 across, down;  // a pixel's sides on it
    float depth, off;     // and how far off it rays begin
    bool lit;
};
Spot spotOf(int2 p, Surface s, bool rays) {
    const SurfaceCamera c = g.view->camera;
    Spot o;
    o.at = surfacePoint(eye(), p, s), o.flat = s.flat, o.normal = s.normal, o.depth = s.depth, o.lit = s.lit;
    sides(c, sight(c, float2(p) + s.place), s.depth, s.flat, o.across, o.down);
    o.off = !rays ? 0 : rayBegins(c, o.at, s.depth, o.across, o.down, s.lift, g.view->starts == nullptr ? 0.0 : asfloat(surfaceDraw(g.view->starts, s)));
    return o;
}
// How far off a plane a neighbour may lie and be on it: some one and a half pixels' step along it.
float stepOf(Spot s) { return 1.5 * max(length(s.across), length(s.down)); }
// Which of its four pixels a place is of: the next one round where that sees nothing that is lit.
uint2 pixelOf(uint2 place, float which) { const uint k = uint(which + .5) - 1; return place * 2 + uint2(k & 1, k >> 1); }

// ---- The cells of a tile ----------------------------------------------------------------------------------------------

static const uint kMost = 384, kQueue = 2048, kMostGlints = 96, kUnder = 0x80000000u;
static const float kOpenGlints = .2;  // a gloss sees cells of this part of how far off they are as balls
static const uint kTurns = 8;
static const uint kRounds = 1024;  // more than any tree takes; a broken one must not hold the card
groupshared uint gQueue[kQueue], gTo[64], gCost[64], gOut[kMost], gGlints[kMostGlints], gHead, gTail, gMany, gShown, gBare;
groupshared float gTotal[64], gNear[64];
groupshared float3 gLow[64], gHigh[64], gTurn[64];

// The group works through the tree together, 64 cells a round, each lane's in the order of its number: so the list is the same
// however the lanes run.
[shader("compute")]
[numthreads(64, 1, 1)]
void csTiles(uint3 id: SV_DispatchThreadID, uint lane: SV_GroupIndex) {
    const View v = *g.view;
    const uint2 across = (size() + kTile - 1) / kTile;
    const uint me = id.y * 2 * across.x + id.x / 64;
    const uint2 t = uint2(id.x / 128, id.y) * kTile;
    // One pixel in four, by a pattern that visits each row and column.
    const uint2 p = t + uint2(lane & 7, lane >> 3) * 2 + ((lane * 5 + (lane >> 3)) & 1);
    float z = 0;
    float3 at = 0, turn = 0;
    // Or, where that sees nothing that is lit, whatever is about it: a tile with one lit surface anywhere has its list.
    [loop] for (uint k = 0; k < 4 && z == 0; ++k) {
        const uint2 q = t + uint2(lane & 7, lane >> 3) * 2 + ((p + uint2(k & 1, k >> 1)) & 1);
        const uint many = all(q < size()) ? countAt(int2(q)) : 0;
        for (uint j = 0; j < many && z == 0; ++j) {
            const Surface s = surfaceOf(int2(q), j);
            if (s.lit) z = s.depth, at = surfacePoint(eye(), int2(q), s), turn = s.normal;
        }
    }
    // Two lists where a tile holds things at two depths, or that face two ways: one cut would be too coarse for either.
    gTotal[lane] = z;
    GroupMemoryBarrierWithGroupSync();
    float zLow = 1e30, zHigh = 0, next = 1e30;
    for (uint k = 0; k < 64; ++k) if (gTotal[k] > 0) { zLow = min(zLow, gTotal[k]), zHigh = max(zHigh, gTotal[k]); if (gTotal[k] > z) next = min(next, gTotal[k]); }
    // Where one thing stands before another there is a gap between their depths; a floor that lies aslant has none, and is halved.
    gNear[lane] = z > 0 && next < 1e29 ? next - z : 0;
    GroupMemoryBarrierWithGroupSync();
    uint widest = 0;
    for (uint k = 1; k < 64; ++k) if (gNear[k] > gNear[widest]) widest = k;
    const bool apart = gNear[widest] > .4 * (zHigh - zLow) && gNear[widest] > 8 * v.camera.pixel * (v.camera.perspective != 0 ? zHigh : 1);
    float split = apart ? gTotal[widest] + .5 * gNear[widest] : zHigh > 1.2 * zLow ? sqrt(zLow * zHigh) : 1e30;
    // Where a ball stands on a floor there is none at its foot: there the two part by the ways they face. Of its two normals that differ most each
    // draws those nearer to it.
    gTurn[lane] = z > 0 ? turn : 0;
    GroupMemoryBarrierWithGroupSync();
    float3 mean = 0, one = 0, other = 0;
    for (uint k = 0; k < 64; ++k) mean += gTurn[k];
    float least = 1e30;
    for (uint k = 0; k < 64; ++k) if (gTotal[k] > 0 && dot(gTurn[k], mean) < least) least = dot(gTurn[k], mean), one = gTurn[k];
    least = 1e30;
    for (uint k = 0; k < 64; ++k) if (gTotal[k] > 0 && dot(gTurn[k], one) < least) least = dot(gTurn[k], one), other = gTurn[k];
    uint facing_ = 0;
    if (!apart && least < kTurned) {
        facing_ = octahedral(normalize(other - one), 15) | 1u << 31;
        split = .5 * dot(fromOctahedral(facing_, 15), one + other);
    }
    GroupMemoryBarrierWithGroupSync();
    const bool mine = z > 0 && ofSecond(asuint(split), facing_, z, turn) == ((me & 1) != 0);
    gLow[lane] = mine ? at : 1e30, gHigh[lane] = mine ? at : -1e30, gTurn[lane] = mine ? turn : 0;
    for (uint by = 32; by > 0; by /= 2) {
        GroupMemoryBarrierWithGroupSync();
        if (lane < by) gLow[lane] = min(gLow[lane], gLow[lane + by]), gHigh[lane] = max(gHigh[lane], gHigh[lane + by]), gTurn[lane] += gTurn[lane + by];
    }
    GroupMemoryBarrierWithGroupSync();
    const float3 lo = gLow[0], hi = gHigh[0], n = normalize(gTurn[0] + 1e-9);
    GroupMemoryBarrierWithGroupSync();
    if (lo.x > hi.x || v.head->cells == 0) {
        if (lane == 0) {
            uint* t = v.glints + 4 * (id.y * across.x + id.x / 128);
            g.view->tiles[me] = uint4(0, 0, asuint(split), facing_), t[1 + (me & 1)] = 0;
            if ((me & 1) == 0) t[0] = asuint(split), t[3] = facing_;
        }
        return;
    }
    gTotal[lane] = mine ? dot(n, turn) : 1;
    GroupMemoryBarrierWithGroupSync();
    float even = 1;
    for (uint k = 0; k < 64; ++k) even = min(even, gTotal[k]);
    const float leans = sqrt(saturate(1 - even * even)) + (even < 0 ? 1 : 0);
    const float3 mid = (lo + hi) * .5, reach = (hi - lo) * .5;
    // Its box: across the picture, down it on the surfaces, and along their normal.
    const float3 right = v.camera.across, over = right - n * dot(right, n), ax = normalize(length(over) > .1 * length(right) ? over : abs(n.z) < .9 ? cross(n, float3(0, 0, 1)) : cross(n, float3(1, 0, 0))), ay = cross(n, ax);
    gTurn[lane] = mine ? abs(float3(dot(at - mid, ax), dot(at - mid, ay), dot(at - mid, n))) : 0;
    for (uint by = 32; by > 0; by /= 2) {
        GroupMemoryBarrierWithGroupSync();
        if (lane < by) gTurn[lane] = max(gTurn[lane], gTurn[lane + by]);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0) {
        const float3 far = max(gTurn[0] * 1.15, 1e-4 * zLow);
        Field* f = g.view->fields + me;
        f->mid = mid, f->leans = leans + .1, f->x = ax / far.x, f->y = ay / far.y, f->z = n / far.z, f->reach = length(far), f->half_ = reach;
    }
    // About how much light there is in all, by a coarse cut; then the cut itself, coarser until it fits. The last one always does: it opens a cell only
    // while there is room for all that would then be listed, and so it holds all the light, too.
    float total = 0, open = kOpen, openGlints = kOpenGlints;
    [loop] for (uint turnOf = 0; turnOf < kTurns; ++turnOf) {
        GroupMemoryBarrierWithGroupSync();
        if (lane == 0) gQueue[0] = v.head->root, gHead = 0, gTail = 1, gMany = 0, gShown = 0, gBare = 1;
        gTotal[lane] = 0;
        GroupMemoryBarrierWithGroupSync();
        [loop] for (uint rounds = 0; rounds < kRounds; ++rounds) {
            const uint from = gHead, to = gTail, many = gMany, shown = gShown, bare = gBare;  // `bare`: how many that wait lie under no glint
            GroupMemoryBarrierWithGroupSync();
            if (from >= to || many > kMost) break;
            uint what = 0, i = 0, below = 0, under = 0;  // `what`, 1: taken whole, 2: what is below it; `under`: one above it is a glint
            bool glint = false, wasBare = false;
            Walk k = {};
            if (from + lane < to) {
                i = gQueue[(from + lane) % kQueue], under = i & kUnder, i &= ~kUnder, k = v.walk[i], wasBare = under == 0;
                const bool leaf = isLeaf(i);
                const float3 d = midOf(k) - mid;
                if (turnOf == 0) {
                    const float d2 = max(dot(d, d), 1e-8);
                    if (!leaf && k.size * k.size > .16 * d2) what = 2; else gTotal[lane] += k.weight / (d2 + k.size * k.size);
                } else if (k.weight > 0) {
                    what = 1;
                    if (!leaf) {
                        // While the cut doesn't fit, the tile counts for less and less of its own size.
                        const float3 off = max(abs(d) - reach / float(1u << (2 * (turnOf - 1))), 0);
                        const float d2 = dot(off, off);
                        glint = under == 0 && k.size < openGlints * sqrt(d2);
                        float ratio = k.size / sqrt(max(d2, 1e-12)) * clamp(sqrt(k.weight / (d2 + k.size * k.size) / (total * kFair)), 1 / kFairMost, kFairLeast);
                        if (ratio <= open && ratio * kAstride > open) {
                            const Box b = boxOf(k.box, k.size);
                            const float3 c = d + b.off;
                            if (abs(dot(c, n)) < dot(abs(n), b.half_ + reach) + leans * (length(c) + length(b.half_))) ratio *= kAstride;
                        }
                        if (ratio > open) what = 2;
                    }
                    glint = under == 0 && (glint || what == 1);
                    if (glint) under = kUnder;
                }
                if (what == 2) below = isPair(i) ? 2 : k.many;
            }
            if (turnOf + 1 == kTurns) {
                gCost[lane] = what == 2 ? (below - 1) | (under == 0 ? (below - 1) << 16 : 0u) : 0u;
                GroupMemoryBarrierWithGroupSync();
                uint cost = 0;
                for (uint j = 0; j < lane; ++j) cost += gCost[j];
                if (what == 2 && many + (to - from) + (cost & 0xffff) + below - 1 > kMost) what = 1, below = 0;
                if (what != 0 && under == 0 && (what == 1 || shown + bare + (cost >> 16) + below - 1 > kMostGlints)) glint = true, under = kUnder;
                GroupMemoryBarrierWithGroupSync();
            }
            gCost[lane] = (what == 2 && under == 0 ? below : 0) | (wasBare ? 1u << 16 : 0u);
            gTo[lane] = (what == 1 ? 1 : below << 1) | (glint ? 1u << 16 : 0u);
            GroupMemoryBarrierWithGroupSync();
            uint pushed = 0, whole = 0, seen = 0;
            for (uint j = 0; j < lane; ++j) pushed += gTo[j] >> 1 & 0x7fff, whole += gTo[j] & 1, seen += gTo[j] >> 16;
            if (glint && shown + seen < kMostGlints) gGlints[shown + seen] = i;
            if (what == 2) for (uint j = 0; j < below; ++j) gQueue[(to + pushed + j) % kQueue] = (isPair(i) && j == 1 ? k.many : k.from + j) | under;
            if (what == 1 && many + whole < kMost) gOut[many + whole] = i;
            GroupMemoryBarrierWithGroupSync();
            if (lane == 63) gHead = min(from + 64, to), gTail = to + pushed + (what == 2 ? below : 0), gMany = many + whole + (what == 1 ? 1 : 0), gShown = shown + seen + (glint ? 1 : 0);
            if (lane == 63) for (uint j = 0; j < 64; ++j) gBare += (gCost[j] & 0xffff) - (gCost[j] >> 16);
            GroupMemoryBarrierWithGroupSync();
            if (gTail - gHead > kQueue - 512) {
                GroupMemoryBarrierWithGroupSync();
                if (lane == 0) gMany = kMost + 1;
                GroupMemoryBarrierWithGroupSync();
                break;
            }
        }
        GroupMemoryBarrierWithGroupSync();
        if (turnOf == 0) {
            for (uint k = 0; k < 64; ++k) total += gTotal[k];
            continue;
        }
        if (gMany <= kMost && gShown <= kMostGlints) break;
        if (gMany > kMost) open *= 1.4;
        if (gShown > kMostGlints) openGlints *= 1.6;
    }
    uint many = min(gMany, kMost), shown = min(gShown, kMostGlints);
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0) { uint first, glints; InterlockedAdd(g.view->counts[8], many, first), InterlockedAdd(g.view->counts[11], shown, glints); gHead = first, gTail = glints; }
    GroupMemoryBarrierWithGroupSync();
    const uint first = gHead, glints = gTail;
    if (glints + shown > v.glintRoom) shown = 0;
    if (lane == 0) {
        uint* t = v.glints + 4 * (id.y * across.x + id.x / 128);
        t[1 + (me & 1)] = shown == 0 ? 0 : glints | shown << 25;
        if ((me & 1) == 0) t[0] = asuint(split), t[3] = facing_;
    }
    // Each as an ellipse, and what it sends to where the lines of sight through the tile's corners meet the surfaces' plane: the next tile's meet it there, too.
    uint* to = v.glints + 4 * across.x * across.y;
    for (uint k = lane; k < shown; k += 64) {
        const Lit q = v.lit[gGlints[k]];
        const Box b = boxOf(q.box, q.size);
        const float3 at_ = midOf(q), n_ = normalize(at_ - mid), u = normalize(cross(n_, abs(n_.z) < .7 ? float3(0, 0, 1) : float3(1, 0, 0))), w = cross(n_, u);
        const float2 sx = wholes(q.spread[0]), sy = wholes(q.spread[1]), sz = wholes(q.spread[2]);
        const float3 cu = float3(sx.x * u.x + sy.y * u.y + sz.x * u.z, sy.y * u.x + sx.y * u.y + sz.y * u.z, sz.x * u.x + sz.y * u.y + sy.x * u.z);
        const float3 cw = float3(sx.x * w.x + sy.y * w.y + sz.x * w.z, sy.y * w.x + sx.y * w.y + sz.y * w.z, sz.x * w.x + sz.y * w.y + sy.x * w.z);
        const float uu = dot(u, cu), uw = dot(u, cw), ww = dot(w, cw), half_ = (uu + ww) * .5, off = sqrt((uu - ww) * (uu - ww) * .25 + uw * uw);
        const float large = max(half_ + off, 1e-12), small = max(half_ - off, .0025 * large), turn = .5 * atan2(2 * uw, uu - ww);
        const float3 a = (u * cos(turn) + w * sin(turn)) * (2 * q.size * sqrt(large)), c = (w * cos(turn) - u * sin(turn)) * (2 * q.size * sqrt(small));
        uint* o = to + 10 * (glints + k);
        o[0] = asuint(at_.x), o[1] = asuint(at_.y), o[2] = asuint(at_.z), o[3] = halves(a.x, a.y), o[4] = halves(a.z, c.x), o[5] = halves(c.y, c.z);
    }
    const SurfaceCamera eye_ = v.camera;
    for (uint k = lane; k < 4 * shown; k += 64) {
        const float2 px = float2(t) + float2(k & 1, k >> 1 & 1) * kTile;
        const float3 aside = eye_.across * px.x + eye_.down * px.y, o = eye_.origin + (eye_.perspective != 0 ? 0 : aside), sight_ = eye_.ahead + (eye_.perspective != 0 ? aside : 0);
        const float down = dot(sight_, n), z_ = abs(down) > 1e-6 ? dot(mid - o, n) / down : zHigh;
        const float low = (me & 1) != 0 && facing_ == 0 ? split : zLow, high = (me & 1) != 0 || facing_ != 0 ? zHigh : min(zHigh, split);
        const float3 at_ = o + sight_ * clamp(z_, .8 * low, 1.25 * high);
        const uint i = gGlints[k >> 2];
        float3 way, d;
        const float3 color = sends(i, v.lit[i], at_, way, d) * (length(way) * dot(d, d) * v.scale);
        to[10 * (glints + (k >> 2)) + 6 + (k & 3)] = sharedExponent(max(color, 0));
    }
    if (first + many > v.listedRoom) many = 0;  // the frame is drawn again with more room
    for (uint k = lane; k < many; k += 64) { const uint i = gOut[k]; g.view->listed[first + k].cell = i, g.view->listed[first + k].name = v.lit[i].name; }
    if (lane == 0) g.view->tiles[me] = uint4(first, many, asuint(split), facing_);
}
// Whether a cell counts among a tile's far ones: so far off that what it gives goes evenly from one end of the tile to the other, and above
// the horizon of all that lies in it.
bool isFar(uint i, Lit k, Field* f, float3 n) {
    const Box b = boxOf(k.box, k.size);
    const float3 d = midOf(k) - f->mid, c = d + b.off;
    if (f->reach > kSmooth * (length(c) - length(b.half_))) return false;
    if (!isPair(i) && length(d) - f->reach < kClose * asfloat(g.view->owners[2 * k.map])) return false;
    if (isLeaf(i) && k.size > kCorners * (length(d) - f->reach)) return false;
    return dot(c, n) > dot(abs(n), b.half_ + f->half_) + f->leans * (length(c) + length(b.half_));
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csFields(uint3 id: SV_DispatchThreadID, uint lane: SV_GroupIndex) {
    const View v = *g.view;
    const uint me = id.y * 2 * ((size().x + kTile - 1) / kTile) + id.x / 64;
    const uint2 l = v.tiles[me].xy;
    Field* f = v.fields + me;
    if (l.y == 0) return;
    const float3 n = normalize(f->z);
    // Each corner by eight lanes.
    const float3 end = select((lane & uint3(1, 2, 4)) != 0, float3(1), float3(-1));
    const float3 at = f->mid + f->x * (end.x / dot(f->x, f->x)) + f->y * (end.y / dot(f->y, f->y)) + f->z * (end.z / dot(f->z, f->z));
    float3 red = 0, green = 0, blue = 0;
    for (uint j = lane >> 3; j < l.y; j += 8) {
        const uint i = v.listed[l.x + j].cell;
        const Lit k = v.lit[i];
        if (!isFar(i, k, f, n)) continue;
        float3 way, d;
        const float3 c = sends(i, k, at, way, d);
        red += c.r * way, green += c.g * way, blue += c.b * way;
    }
    gLow[lane] = red, gHigh[lane] = green, gTurn[lane] = blue;
    for (uint by = 32; by >= 8; by /= 2) {
        GroupMemoryBarrierWithGroupSync();
        if (lane < by) gLow[lane] += gLow[lane + by], gHigh[lane] += gHigh[lane + by], gTurn[lane] += gTurn[lane + by];
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane < 8) for (uint k = 0; k < 3; ++k) f->v[9 * lane + k] = gLow[lane][k], f->v[9 * lane + 3 + k] = gHigh[lane][k], f->v[9 * lane + 6 + k] = gTurn[lane][k];
    GroupMemoryBarrierWithGroupSync();
    // What each gives in the middle.
    float3 way = 0, w0 = 0, w1 = 0;
    float far = 0, near = 0;
    for (uint j = lane; j < l.y; j += 64) {
        const uint i = v.listed[l.x + j].cell;
        const Lit k = v.lit[i];
        const Part p = part(i, k, f->mid, n);
        const bool all_ = isFar(i, k, f, n);
        if (all_) { far += p.c; spreads(k, p, way, w0, w1); } else near += p.c + 1e-30;
        v.listed[l.x + j].gives = all_ ? p.c : -p.c - 1e-30;
    }
    gLow[lane] = way, gHigh[lane] = w0, gTurn[lane] = w1, gTotal[lane] = far, gNear[lane] = near;
    for (uint by = 32; by > 0; by /= 2) {
        GroupMemoryBarrierWithGroupSync();
        if (lane < by) gLow[lane] += gLow[lane + by], gHigh[lane] += gHigh[lane + by], gTurn[lane] += gTurn[lane + by], gTotal[lane] += gTotal[lane + by], gNear[lane] += gNear[lane + by];
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane > 0) return;
    f->near = gNear[0], f->all = gNear[0] + gTotal[0], f->way[3] = gTotal[0];
    for (uint k = 0; k < 3; ++k) f->way[k] = gLow[0][k], f->w0[k] = gHigh[0][k], f->w1[k] = gTurn[0][k];
}

// ---- Rays to them -----------------------------------------------------------------------------------------------------

float brings(uint i, float3 x, float3 n) {
    const Lit k = g.view->lit[i];
    const float3 d = midOf(k) - x;
    const float d2 = max(dot(d, d), .25 * k.size * k.size), far = sqrt(d2);
    const float3 to = d / far;
    return grey(lightOf(k)) * facesOf(k, to) * (max(dot(to, n), 0) + .3 * k.size / far) / (3.14159265 * d2);
}
float sendsTo(Piece t, float3 x, float3 n, float size) {  // x as the pieces' places are
    const float3 d = corner(t, 0) - x;
    const float d2 = max(dot(d, d), 1e-8);
    return grey(light(t)) * max(-dot(facing(t), d), 0) * (max(dot(d, n), 0) + .1 * size) / (d2 * d2);
}
// The place in a cell that a ray goes to, and whose cell that is: of its cells one by what each sends that way, then one of the
// places whose light got out there.
float3 aimAt(uint i, float u, float3 x, out uint whose) {
    const View v = *g.view;
    const Lit k = v.lit[i];
    const float3 mid = midOf(k);
    const uint2 q = min(uint2(octaOf(normalize(x - mid)) * kWays), kWays - 1);
    const uint d = q.y * kWays + q.x, row = d * (v.room + 1);
    uint lo = k.map, hi = k.to;
    whose = lo;
    float before = v.running[row + lo], after = v.running[row + hi];
    if (after <= before) return mid;
    const float want = lerp(before, after, u);
    while (hi - lo > 1) { const uint m = (lo + hi) / 2; const float r = v.running[row + m]; if (r <= want) lo = m, before = r; else hi = m, after = r; }
    whose = lo;
    uint* places = v.kept + (lo * kDirections + d) * 8;
    const uint many = places[0] >> 30 | (places[1] >> 30) << 2;
    if (many == 0) return mid;
    const uint at = places[min(uint(saturate((want - before) / max(after - before, 1e-20)) * many), many - 1)];
    const Walk c = v.walk[v.room + lo];
    const Box b = boxOf(c.box, c.size);
    return midOf(c) + b.off - b.half_ + (float3(at & 1023, at >> 10 & 1023, at >> 20 & 1023) + .5) / 1024 * 2 * b.half_;
}
// Close by: one of the cell's own pieces, by what each brings.
float3 pieceIn(uint i, float u, float3 x, float3 n, out float3 color) {
    color = lightOf(g.view->lit[i]);
    const View v = *g.view;
    if (!isLeaf(i)) {
        Walk k = v.walk[i];
        k.many = min(k.many, 8);
        float by[8], all = 0;
        for (uint j = 0; j < k.many; ++j) by[j] = brings(k.from + j, x, n) + 1e-20, all += by[j];
        u *= all, i = k.from;
        for (uint j = 0; j < k.many; ++j) {
            i = k.from + j;
            if (u < by[j] || j + 1 == k.many) { u = min(u / by[j], .999999); break; }
            u -= by[j];
        }
    }
    const Walk k = v.walk[i];
    const uint looked = min(k.many, 64);
    const float3 from = x + v.shift;
    float all = 0;
    for (uint t = 0; t < looked; ++t) all += sendsTo(v.pieces[k.from + uint(uint64_t(t) * k.many / looked)], from, n, k.size);
    u *= all;
    for (uint t = 0; t < looked; ++t) {
        const Piece p = v.pieces[k.from + uint(uint64_t(t) * k.many / looked)];
        const float s = sendsTo(p, from, n, k.size);
        if (u < s || t + 1 == looked) {
            color = light(p);
            return (corner(p, 0) + corner(p, 1) + corner(p, 2)) * (1.0 / 3.0) - v.shift;
        }
        u -= s;
    }
    return midOf(k);
}
float meets(float3 from, float3 way, uint mask, float near, float far) {
    if (g.asks == 0 || mask == 0) return 1e30;
    RayDesc r;
    r.Origin = from, r.Direction = way, r.TMin = near, r.TMax = max(far, near);
    RayQuery<RAY_FLAG_FORCE_OPAQUE> q;
    q.TraceRayInline(g.scene, RAY_FLAG_NONE, mask, r);
    q.Proceed();
    return q.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? q.CommittedRayT() : 1e30;
}
struct Heard { float3 m, way, asked, seen, squares; float narrow, stopped, count; float2 wide; };
struct Pick { uint cell; float u, weight; };
// What a ray to a cell finds: how far it came (1e30: all the way) and what part of the light it lets by. `color`: of what it goes to, which of a
// large cell is one thing of several, by what each sends: as light of a grey of 1.
float2 sent(Pick a, Spot s, out float far, out bool under, out float3 color) {
    while (isPair(a.cell)) {
        const Walk k = g.view->walk[a.cell];
        if (!tooCoarse(a.cell, k, s.at)) break;
        const float x = brings(k.from, s.at, s.normal) + 1e-20, share = x / (x + brings(k.many, s.at, s.normal) + 1e-20);
        if (a.u < share) a.cell = k.from, a.u /= share; else a.cell = k.many, a.u = min((a.u - share) / max(1 - share, 1e-6), .999999);
    }
    const Lit q = g.view->lit[a.cell];
    const float dist = length(midOf(q) - s.at), near = nearOf(a.cell, q.map, dist);
    const float3 from = s.at + s.flat * s.off;
    uint whose = q.map;
    const float3 to = (near > 0 ? pieceIn(a.cell, a.u, s.at, s.normal, color) : aimAt(a.cell, a.u, s.at, whose)) - from;
    far = length(to);
    const float3 d = to / far;
    if (near <= 0) {
        float3 unused;
        color = mapAt(whose, -d, far, unused).rgb;
        if (grey(color) <= 0) color = lightOf(g.view->lit[g.view->room + whose]);
    }
    color /= max(grey(color), 1e-20);
    under = dot(d, s.normal) <= 0;
    if (under) return 0;
    const float side = asfloat(g.view->owners[2 * whose]);
    const uint body = g.view->owners[2 * whose + 1];
    const float gl = dot(s.flat, d);
    const float3 e = gl > 0 ? d : normalize(d - s.flat * (gl - 1e-4));
    // What stands against the body is in its maps, and so is what of the body itself stands near the cell; close by a ray looks for both.
    const float apart = far - kClose * side;
    float hit = near <= 0 && apart > 0 ? meets(from, e, 255, 0, apart) : 1e30;
    if (hit > 1e29) hit = meets(from, e, 255 & ~body, near <= 0 ? max(apart, 0) : 0, far - (near > 0 ? .0002 * far : .5 * side));
    float open = hit < 1e29 ? 0 : 1;
    if (open > 0 && near > 0) {
        const float self = meets(from, e, body, 0, far * .9998 - s.off);
        if (self < 1e29) {
            hit = self, open = 0;
            if (near < 1) { const Part p = part(a.cell, q, s.at, s.normal); open = p.out * (1 - near) / (p.out + (1 - p.out) * near); }
        }
    }
    return float2(hit, open);
}
// The list of what a pixel sees at a depth, facing so.
uint listOf(uint2 px, float depth, float3 normal) {
    const uint at = 2 * (px.y / kTile * ((size().x + kTile - 1) / kTile) + px.x / kTile);
    const uint2 by = g.view->tiles[at].zw;
    const uint mine = at + (ofSecond(by.x, by.y, depth, normal) ? 1 : 0);
    return g.view->tiles[mine].y == 0 ? mine ^ 1 : mine;  // a pixel between the tile's samples
}
// A place's light with nothing else in the way, and of its cells about `many` asked by rays: those whose part lies over a number
// that belongs to the place and the cell. `whole`: the light with nothing in the way is asked for, too.
Heard look(uint2 px, Spot s, float2 lots, uint many, uint salt, bool first, bool whole = true) {
    Heard o = {};
    const View v = *g.view;
    const uint list_ = listOf(px, s.depth, s.normal);
    const uint2 l = uint2(v.tiles[list_].x, min(v.tiles[list_].y, kMost));
    if (l.y == 0) return o;
    Field* f = v.fields + list_;
    const bool so = liesSo(f, s.at, s.normal);
    o.m = so ? fieldAt(f, s.at, s.normal) : 0;
    // The near ones, each as it is from here.
    float c[kMost];
    float all = 0, near = 0;
    float3 way = 0, w0 = 0, w1 = 0;
    for (uint k = 0; k < l.y; ++k) {
        const Listed e = v.listed[l.x + k];
        c[k] = e.gives;
        if ((e.gives < 0 || !so) && !whole) c[k] = brings(e.cell, s.at, s.normal);
        else if (e.gives < 0 || !so) {
            const Lit q = v.lit[e.cell];
            const Part p = partHere(e.cell, s.at, s.normal);
            c[k] = p.c, near += p.c, o.m += p.m;
            if (first) spreads(q, p, way, w0, w1);
        }
        all += c[k];
    }
    const float gives = whole ? grey(o.m) : all;
    if (all <= 0 || gives <= 0) return o;
    if (first) {
        o.way = near > 0 ? way / near : 0;
        const float by = 1 / all;
        if (so) way += float3(f->way[0], f->way[1], f->way[2]), w0 += float3(f->w0[0], f->w0[1], f->w0[2]), w1 += float3(f->w1[0], f->w1[1], f->w1[2]);
        way *= by, w0 = w0 * by - way * way, w1 = w1 * by - way.xxy * way.yzz;
        const float lx = max(length(s.across), 1e-9), ly = max(length(s.down), 1e-9);
        const float3 x = s.across / lx, y = s.down / ly;
        o.wide = float2(3.46 * sqrt(max(dot(w0, x * x) + 2 * dot(w1, x.xxy * x.yzz), 1e-10)) / lx, 3.46 * sqrt(max(dot(w0, y * y) + 2 * dot(w1, y.xxy * y.yzz), 1e-10)) / ly);
    }
    const float r0 = lots.x, r1 = lots.y, by = many / all;
    Pick pick[24];
    uint picks = 0;
    for (uint k = 0; k < l.y && picks < 24; ++k) {
        const float want = c[k] * by;
        const uint id = v.listed[l.x + k].name ^ salt;
        const float t = frac(r0 + turned(id));
        if (t >= want) continue;
        const uint i = v.listed[l.x + k].cell;
        const Part p = partHere(i, s.at, s.normal);
        const float weight = p.c / (gives * min(want, 1) * (want > 1 ? ceil(want - t) : 1));
        const float u = r1 + turned(id + 7);
        for (uint r = 0; float(r) + t < want && picks < 24; ++r) { Pick a; a.cell = i, a.u = frac(u + r * .618034), a.weight = weight; pick[picks++] = a; }
    }
    for (uint k = 0; k < picks; ++k) {
        float far;
        bool under;
        float3 tint;
        const float2 x = sent(pick[k], s, far, under, tint);
        if (under) continue;
        tint *= pick[k].weight;
        o.count += 1;
        if (x.x < 1e29) o.narrow += 1 / max(x.x, 1e-4) - 1 / far, o.stopped += 1;
        o.asked += tint, o.seen += tint * x.y, o.squares += tint * tint;
    }
    return o;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csPlaces(uint3 id: SV_DispatchThreadID) {
    if (any(id.xy >= half2())) return;
    const uint first = ((id.x ^ id.y) & 1) + 2 * ((id.y & 1) ^ (id.x >> 1 & 1));
    float which = 0;
    for (uint k = 0; k < 4 && which == 0; ++k) {
        const uint2 p = id.xy * 2 + uint2((first ^ k) & 1, (first ^ k) >> 1);
        if (all(p < size()) && countAt(int2(p)) != 0 && isLit(readKey(S, int2(p)))) which = 1 + (first ^ k);
    }
    Heard h = {};
    if (which > 0) {
        const uint2 p = pixelOf(id.xy, which);
        h = look(p, spotOf(int2(p), surfaceOf(int2(p), 0), true), lotsOf(id.xy), g.view->rays, 0, true);
    }
    const int2 q = int2(id.xy);
    write4(Whole, q, float4(h.m * g.view->scale, which)), write4(Way, q, float4(h.way, h.count));
    write4(Asked, q, float4(h.asked, h.narrow)), write4(Seen, q, float4(h.seen, h.stopped)), write2(Spread, q, h.wide), write4(Squares, q, float4(h.squares, 0));
}

// ---- How far a share may be told, as the rays themselves say -----------------------------------------------------------

// By blocks of 2 x 2 places: what was asked and seen on the block's own surface.
[shader("compute")]
[numthreads(8, 8, 1)]
void csBlocks(uint3 id: SV_DispatchThreadID) {
    if (any(id.xy >= uint2(quarter()))) return;
    Block o = {};
    float step = 0;
    for (uint k = 0; k < 4; ++k) {
        const uint2 q = id.xy * 2 + uint2(k & 1, k >> 1);
        if (any(q >= half2())) continue;
        const float which = read4(Whole, int2(q)).w, n = read4(Way, int2(q)).w;
        if (which == 0 || n == 0) continue;
        const int2 p = int2(pixelOf(q, which));
        const float4 a = read4(Asked, int2(q)), s = read4(Seen, int2(q));
        const Spot x = spotOf(p, surfaceOf(p, 0), false);
        o.narrow += a.w, o.stopped += s.w;
        if (o.is == 0) o.is = 1, o.at = x.at, o.n = x.normal, step = stepOf(x);
        else if (abs(dot(x.at - o.at, o.n)) > step || dot(x.normal, o.n) < .9) continue;
        o.asked += a.rgb, o.seen += s.rgb, o.squares += read4(Squares, int2(q)).rgb, o.count += n;
    }
    g.view->blocks[id.y * quarter().x + id.x] = o;
}
struct Band { float3 asked, seen, squares; float count; };
// What was asked over blocks lo to hi away along an axis and `across` to its sides.
Band band(int2 at, Block o, int2 along, int lo, int hi, int across) {
    const int2 all_ = quarter();
    Band t = {};
    for (int a = lo; a <= hi; ++a) for (int c = -across; c <= across; ++c) {
        const int2 p = at + along * a + along.yx * c;
        if (any(p < 0) || any(p >= all_)) continue;
        const Block q = g.view->blocks[p.y * all_.x + p.x];
        if (q.is == 0 || dot(q.n, o.n) < .9) continue;
        const float3 d = q.at - o.at;
        if (abs(dot(d, o.n)) > .12 * length(d) + 1e-3) continue;
        t.asked += q.asked, t.seen += q.seen, t.squares += q.squares, t.count += q.count;
    }
    return t;
}
// Each colour by itself: of two glows of two colours one may be hidden along a sharp line where the other is not.
float wideAlong(int2 at, Block o, int2 along) {
    static const int in_[3] = { 1, 0, 0 }, lo[3] = { 3, 2, 1 }, hi[3] = { 5, 3, 1 };
    static const float size_[4] = { 24, 12, 6, 2 };
    float wide = 24;
    for (int r = 0; r < 3; ++r) {
        const Band c = band(at, o, along, -in_[r], in_[r], 3 - r), a = band(at, o, along, -hi[r], -lo[r], 3 - r), b = band(at, o, along, lo[r], hi[r], 3 - r);
        const float top = max(c.asked.x, max(c.asked.y, c.asked.z));
        if (top <= 0) break;
        const bool two = a.count >= .3 * b.count && b.count >= .3 * a.count;
        float over = 0;
        for (uint k = 0; k < 3; ++k) {
            if (c.asked[k] < .02 * top) continue;
            const float C = c.seen[k] / c.asked[k], A = a.asked[k] > 0 ? a.seen[k] / a.asked[k] : C, B = b.asked[k] > 0 ? b.seen[k] / b.asked[k] : C;
            const float sides = a.asked[k] + b.asked[k], m = saturate((a.seen[k] + b.seen[k] + c.seen[k]) / (sides + c.asked[k]));
            const float D = two ? abs(.5 * (A + B) - C) : a.count > b.count ? abs(A - C) : abs(B - C);
            const float most = kBend * m + .002 + kSure * sqrt(max(m * (1 - m), .003) * ((a.squares[k] + b.squares[k]) / max(sides * sides, 1e-20) + c.squares[k] / (c.asked[k] * c.asked[k])));
            over = max(over, D / most * sqrt(c.asked[k] / top));
        }
        if (over <= 1) break;
        const float next = size_[r + 1] / size_[r], t = max(sqrt(1 / over), next);
        wide = size_[r] * t;
        if (t > next) break;
    }
    return wide;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csBend(uint3 id: SV_DispatchThreadID) {
    const int2 all_ = quarter();
    if (any(int2(id.xy) >= all_)) return;
    const Block o = g.view->blocks[id.y * all_.x + id.x];
    float2 by = 0;
    if (o.is > 0) {
        // Where all rays about agree there is nothing to hold.
        float2 t = 0;
        for (int y = -3; y <= 3; ++y) for (int x = -3; x <= 3; ++x) {
            const int2 p = int2(id.xy) + int2(x, y);
            if (any(p < 0) || any(p >= all_)) continue;
            const Block q = g.view->blocks[p.y * all_.x + p.x];
            t += float2(q.stopped, q.count);
        }
        by = t.x == 0 || t.x == t.y ? 1.0 / 24 : 1 / float2(wideAlong(int2(id.xy), o, int2(1, 0)), wideAlong(int2(id.xy), o, int2(0, 1)));
    }
    write2(Bend, int2(id.xy), by);
}
// Each place's widths in places; and how far the pixels there have to ask for themselves, 0 to 1. Between the two the light is mixed, so that
// no line runs where one way of asking begins.
[shader("compute")]
[numthreads(8, 8, 1)]
void csWide(uint3 id: SV_DispatchThreadID) {
    if (any(id.xy >= half2())) return;
    const int2 b = int2(id.xy / 2), all_ = quarter();
    const Block mine = g.view->blocks[b.y * all_.x + b.x];
    float2 sum = 0, narrow = 0;
    float by = 0, on = 0;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        const int2 p = b + int2(x, y);
        if (any(p < 0) || any(p >= all_)) continue;
        const Block q = g.view->blocks[p.y * all_.x + p.x];
        const float2 w = read2(Bend, p);
        if (q.is > 0 && dot(q.n, mine.n) > .9 && abs(dot(q.at - mine.at, mine.n)) < .12 * length(q.at - mine.at) + 1e-3) on += q.count;
        narrow += float2(q.narrow, q.stopped);
        if (w.x <= 0) continue;
        const float t = (2 - abs(x)) * (2 - abs(y));
        sum += t * w, by += t;
    }
    const float2 bends = by > 0 ? by / sum : 1e9;
    const float fast = narrow.y > 0 ? narrow.x / narrow.y : 0;
    const float2 wide = fast > 0 ? read2(Spread, int2(id.xy)) / fast : float2(1e9);
    const float bent = saturate((kWidest - min(bends.x, bends.y)) / (kWidest - kDense)), slim = saturate(2 - min(wide.x, wide.y) / kLeast);
    // Along a straight edge nothing changes, however narrow its shadow is across: what the blocks find even is told on.
    const float2 straight = 10 * saturate((bends - 12) / 12);
    const float2 win = max(min(max(clamp(kReach * wide, 1, kWidest), straight), bends * (1 - .5 * bent)), 1);
    // On a thin thing few places lie to be told of: its pixels ask, and more.
    const float few = 1 - saturate(on / (.6 * 9 * 4 * float(g.view->rays)));
    write4(Wide, int2(id.xy), float4(win, narrow.y > 0 && read4(Way, int2(id.xy)).w > 0 ? max(max(bent, slim), min(2 * few, 1)) : 0, few));
}
// The places' filter: rows, then columns. A neighbour counts where it lies on the place's plane and faces the same way.
struct Sum { float3 asked, seen; };
Sum along(uint2 id, int2 by, float width, uint asked, uint seen) {
    Sum o = {};
    const int2 px = int2(pixelOf(id, read4(Whole, int2(id)).w));
    const Spot s = spotOf(px, surfaceOf(px, 0), false);
    const float tol = 2 * stepOf(s), wide = max(width * .5, 1);
    const int R = min(int(ceil(wide)), 16);
    for (int u = -R; u <= R; ++u) {
        const int2 q = int2(id) + by * u;
        if (any(q < 0) || any(q >= int2(half2()))) continue;
        const float k = 1 - abs(u) / (wide + 1), which = read4(Whole, q).w;
        if (k <= 0 || which == 0) continue;
        const int2 p = int2(pixelOf(uint2(q), which));
        const Surface f = surfaceOf(p, 0);
        if (abs(dot(surfacePoint(eye(), p, f) - s.at, s.flat)) > tol || dot(f.normal, s.normal) < .9) continue;
        o.asked += read4(asked, q).rgb * k, o.seen += read4(seen, q).rgb * k;
    }
    return o;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAcross(uint3 id: SV_DispatchThreadID) {
    if (any(id.xy >= half2())) return;
    Sum o = {};
    const int2 q = int2(id.xy);
    if (read4(Whole, q).w > 0) o = along(id.xy, int2(1, 0), read4(Wide, q).x, Asked, Seen);
    write4(RowsAsked, q, float4(o.asked, 0)), write4(RowsSeen, q, float4(o.seen, 0));
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csDown(uint3 id: SV_DispatchThreadID) {
    if (any(id.xy >= half2())) return;
    float3 o = 0;
    const int2 q = int2(id.xy);
    if (read4(Whole, q).w > 0) {
        const Sum s = along(id.xy, int2(0, 1), read4(Wide, q).y, RowsAsked, RowsSeen);
        o = select(s.asked > 1e-20, s.seen / max(s.asked, 1e-20), 0);
    }
    write4(Share, q, float4(o, 0));
}

// ---- Each surface -----------------------------------------------------------------------------------------------------

// What far cells give it, by its own normal, and what near ones do from the places about it that lie on it, each turned to its normal; and
// what of both is let by, from those. What they count for; `alone`: how far they say that it asks for itself.
float readAt(int2 px, Spot s, out float3 light_, out float3 whole, out float lets, out float alone, out float few) {
    light_ = 0, whole = 0, lets = 0, alone = 0, few = 0;
    const uint list_ = listOf(uint2(px), s.depth, s.normal);
    if (g.view->tiles[list_].y == 0) return 1;
    Field* f = g.view->fields + list_;
    const bool so = liesSo(f, s.at, s.normal), some = f->near > 0 || !so;
    const float3 far = so ? fieldAt(f, s.at, s.normal) * g.view->scale : 0;
    const float tol = stepOf(s);
    float sum = 0;
    float3 share = 0;
    bool turned_ = false;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        const int2 q = px / 2 + int2(x, y);
        if (any(q < 0) || any(q >= int2(half2()))) continue;
        const float4 m = read4(Whole, q);
        if (m.w == 0) continue;
        const int2 p = int2(pixelOf(uint2(q), m.w));
        const float2 d = max(2.5 - abs(float2(p) - float2(px)), 0);
        const float w = d.x * d.y;
        if (w <= 0) continue;
        const Surface o = surfaceOf(p, 0);
        const float3 at = surfacePoint(eye(), p, o);
        if (abs(dot(at - s.at, s.flat)) > tol || dot(o.normal, s.normal) < kAlike) continue;
        const float2 says = read4(Wide, q).zw;
        alone = max(alone, says.x), few = max(few, says.y);
        const float3 let = read4(Share, q).rgb;
        share += let * w, sum += w;
        if (!some) continue;
        const float3 near = so ? max(m.rgb - fieldAt(f, at, o.normal) * g.view->scale, 0) : m.rgb, way = read4(Way, q).xyz;
        const float k = (max(dot(way, s.normal), 0) + .1) / (max(dot(way, o.normal), 0) + .1);
        if ((k < .5 || k > 2) && grey(near) > .1 * grey(m.rgb)) alone = 1, turned_ = true;  // turned so far that it has to look for itself
        light_ += near * let * (w * k), whole += near * (w * k);
    }
    if (sum > 0) light_ = (light_ + far * share) / sum, whole = far + whole / sum, lets = grey(share) / sum;
    if (turned_) whole = -1;
    return sum;
}
void keep(int2 p, uint index, float4 v) {
    if (index == kFirstSurface) write4(Light, p, v);
    else if (index < g.view->restRoom) g.view->rest[index] = uint2(halves(v.x, v.y), halves(v.z, v.w));
}
groupshared uint gFound, gRest;
[shader("compute")]
[numthreads(8, 8, 1)]
void csRead(uint3 id: SV_DispatchThreadID, uint lane: SV_GroupIndex) {
    if (lane == 0) gFound = 0, gRest = 0;
    GroupMemoryBarrierWithGroupSync();
    const int2 p = int2(id.xy);
    uint count = 0, mine = 0, at = 0;
    Asker own[4];
    if (all(id.xy < size())) {
        count = countAt(p);
        if (count == 0) write4(Light, p, 0);
        for (uint k = 0; k < count; ++k) {
            const Surface f = surfaceOf(p, k);
            float3 light_ = 0, whole = 0;
            float lets = 0;
            if (f.lit) {
                float alone, few;
                if (readAt(p, spotOf(p, f, false), light_, whole, lets, alone, few) <= 0) alone = 1, few = 1, whole = -1;
                if (alone > 1.0 / 255) mine |= 1u << k, own[k].pixel = id.x | id.y << 16, own[k].what = (k | uint(alone * 255 + .5) << 8 | uint(float(g.view->raysOwn) * (1 + 2 * few) + .5) << 16), own[k].says[0] = halves(light_.x, light_.y), own[k].says[1] = halves(light_.z, lets), own[k].whole[0] = halves(whole.x, whole.y), own[k].whole[1] = halves(whole.z, whole.x < 0 ? 0 : 1);
            }
            keep(p, f.index, float4(light_, lets));
            if (k + 1 == count && k > 0) InterlockedMax(gRest, f.index + 1);
        }
        if (mine != 0) InterlockedAdd(gFound, countbits(mine), at);
    }
    GroupMemoryBarrierWithGroupSync();
    uint many = gFound;
    if (lane == 0) {
        if (gRest != 0) InterlockedMax(g.view->counts[10], gRest);
        if (many > 0) { uint from; InterlockedAdd(g.view->counts[9], many, from); gFound = from; }
    }
    GroupMemoryBarrierWithGroupSync();
    if (any(id.xy >= size())) return;
    uint to = gFound + at;
    for (uint k = 0; k < count; ++k)
        if ((mine >> k & 1) != 0) { if (to < g.view->listRoom) g.view->list[to] = own[k]; ++to; }
    write1(Index, p, (mine & 1) != 0 && gFound + at < g.view->listRoom ? gFound + at + 1 : 0);
}
[shader("compute")]
[numthreads(1, 1, 1)]
void csAll() {  // the dispatches over the list
    uint* c = g.view->counts;
    const uint many = min(c[9], g.view->listRoom);
    c[0] = min((many + 63) / 64, 1024), c[1] = (many + 0xffff) >> 16, c[2] = 1, c[3] = many;  // rows of 1,024 groups: a card may take no more than 65,535 one way
    c[12] = g.view->listedRoom, c[13] = g.view->listRoom, c[14] = g.view->restRoom, c[15] = g.view->glintRoom;
}
// `whole`: what is heard here with the places' part in it.
float4 mixed(uint i, float3 whole, float3 asked, float3 seen) {
    const Asker l = g.view->list[i];
    const float3 share = select(asked > 1e-20, seen / max(asked, 1e-20), 0);
    return lerp(float4(wholes(l.says[0]), wholes(l.says[1])), float4(whole * share, grey(share)), float(l.what >> 8 & 255) / 255);
}
bool listedAt(uint i, out int2 p, out uint k) {
    p = 0, k = 0;
    if (i >= g.view->counts[3]) return false;
    const Asker l = g.view->list[i];
    p = int2(l.pixel & 0xffff, l.pixel >> 16), k = l.what & 255;
    return true;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwn(uint3 at: SV_DispatchThreadID) {
    const uint id = at.y << 16 | at.x;
    int2 p;
    uint k;
    if (!listedAt(id, p, k)) return;
    const Surface f = surfaceOf(p, k);
    const Asker asker = g.view->list[id];
    const bool told = wholes(asker.whole[1]).y > 0;
    const Heard h = look(uint2(p), spotOf(p, f, true), lotsOf(uint2(p)), asker.what >> 16, 0x9e37u + k, false, !told);
    Own o;
    o.whole = told ? float3(wholes(asker.whole[0]), wholes(asker.whole[1]).x) : h.m * g.view->scale;
    o.asked[0] = halves(h.asked.x, h.asked.y), o.asked[1] = halves(h.asked.z, h.count), o.seen[0] = halves(h.seen.x, h.seen.y), o.seen[1] = halves(h.seen.z, h.stopped);
    if (k == 0) g.view->own[id] = o;
    else keep(p, f.index, mixed(id, o.whole, h.asked, h.seen));  // no neighbour is known for these
}
// Among the listed: rows, then columns. As wide as the places about say, at most 12.
float2 widthsAt(int2 px, Spot s, out float tol) {
    const float step = stepOf(s);
    tol = step;
    float2 o = 24;
    bool some = false;
    for (int y = -1; y <= 1; ++y) for (int x = -1; x <= 1; ++x) {
        const int2 q = px / 2 + int2(x, y);
        if (any(q < 0) || any(q >= int2(half2()))) continue;
        const float which = read4(Whole, q).w;
        if (which == 0) continue;
        const int2 p = int2(pixelOf(uint2(q), which));
        const Surface f = surfaceOf(p, 0);
        if (abs(dot(surfacePoint(eye(), p, f) - s.at, s.flat)) > 2 * step || dot(f.normal, s.normal) < .9) continue;
        o = min(o, read4(Wide, q).xy), some = true;
    }
    return some ? min(o, 12) : 2;
}
Sum mineAlong(int2 px, Spot s, int2 by, float width, float tol, bool rows) {
    Sum o = {};
    const int R = min(int(ceil(width)), 16);
    for (int u = -R; u <= R; ++u) {
        const int2 p = px + by * u;
        if (any(p < 0) || any(p >= int2(size()))) continue;
        const float k = 1 - abs(u) / (width + 1);
        const uint i = read1(Index, p);
        if (k <= 0 || i == 0) continue;
        const Surface f = surfaceOf(p, 0);
        if (abs(dot(surfacePoint(eye(), p, f) - s.at, s.flat)) > tol || dot(f.normal, s.normal) < .9) continue;
        if (rows) { const Own q = g.view->own[i - 1]; o.asked += float3(wholes(q.asked[0]), wholes(q.asked[1]).x) * k, o.seen += float3(wholes(q.seen[0]), wholes(q.seen[1]).x) * k; }
        else { const uint4 q = g.view->sums[i - 1]; o.asked += float3(wholes(q.x), wholes(q.y).x) * k, o.seen += float3(wholes(q.y).y, wholes(q.z)) * k; }
    }
    return o;
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnAcross(uint3 at: SV_DispatchThreadID) {
    const uint id = at.y << 16 | at.x;
    int2 p;
    uint k;
    if (!listedAt(id, p, k) || k != 0) return;
    const Spot s = spotOf(p, surfaceOf(p, 0), false);
    float tol;
    const Sum o = mineAlong(p, s, int2(1, 0), widthsAt(p, s, tol).x, tol, true);
    g.view->sums[id] = uint4(halves(o.asked.x, o.asked.y), halves(o.asked.z, o.seen.x), halves(o.seen.y, o.seen.z), 0);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwnDown(uint3 at: SV_DispatchThreadID) {
    const uint id = at.y << 16 | at.x;
    int2 p;
    uint k;
    if (!listedAt(id, p, k) || k != 0) return;
    const Spot s = spotOf(p, surfaceOf(p, 0), false);
    float tol;
    const Sum o = mineAlong(p, s, int2(0, 1), widthsAt(p, s, tol).y, tol, false);
    keep(p, kFirstSurface, mixed(id, g.view->own[id].whole, o.asked, o.seen));
}
