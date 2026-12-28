// The light in a frame's clouds, each in a grid of its own (cloud.slang), for the walk that shows them.
//
// Light that a droplet throws goes on nearly as it came. What has been thrown a few times only, from a sun toward the eye,
// the walk works out by itself, from how much cloud lies on both ways (`reach`). All other light in a cloud has been thrown
// so often that it is taken for light that each throw sends anywhere, with throws as much rarer (similarity): what of it is
// at a place, from all sides together, is `light`.
//   Within the cloud it spreads from cell to cell as heat does, on a grid half as fine (csSpread), first on two that are coarser
// still, so that it gets everywhere in a few rounds (csUp, csDown); from one side of a furrow to
// the other it goes on straight lines, which are told apart from the first by the air that they have crossed (csCross). What
// leaves a cell for good or for another part of the cloud is what reaches the first air. An empty cell hands nothing on: it
// would lead light round to the cloud's dark side. And what of a line is cut off counts as staying: a white cloud loses
// nothing, so that a leak of a hundredth drains all of it.
//   Then each cell of the grid itself looks round, along fourteen lines through the cloud to the sky.
//   A grid stands for every cloud of its shape that stands alike toward the suns, wherever it is, so none of this knows of the
// others in the sky. What they take is known of each once more, by a picture of it as a sun sees it: how much of it lies on a
// line, from where to where, and how much of what light has been thrown about gets by there, which is a soft matter (csCast,
// csSoft). Whoever shows a cloud asks the pictures of those that stand in its way (cloudOthers); for that, how much of the light
// here came from the suns is carried along with it, the fourth number.
#include "cloud.slang"

struct LightHead { CloudLamps lamps; uint clouds, pad0, pad1, pad2; };  // the clouds follow it
struct Push {
    LightHead* head;
    float* work;                      // of this cloud: the floats of its cells, and then those of the coarse ones
    uint cloud, colour;               // csSpread: 1: the other half of the blocks; 2: the first time; and 4 times the grid. csUp, csDown: which grid
    float2 one, lit;                  // 1 / the size of the shapes' picture, and of the lights'
    DescriptorHandle<Texture2D<float2>> form;
    DescriptorHandle<Texture2D<float4>> mood, noise, from;
    DescriptorHandle<Texture2D<float2>> density;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<WTexture2D<float4>> to;
    DescriptorHandle<WTexture2D<float2>> pairs;
    DescriptorHandle<Texture2D<float4>> moved;  // of a frame in which a cloud grows
};
[[vk::push_constant]] ConstantBuffer<Push> g;

Cloud* clouds() { return (Cloud*)(g.head + 1); }
// A cloud as a sun sees it, a texel after the other: in cells of its light's grid, from the middle of what the picture shows.
struct Cast {
    float3 middle; float texel;  // so many cells
    float3 across; uint size;    // two halves: how wide and how high the picture is
    float3 down; uint at;        // and where it begins, among those of light
    float3 way; float metres;    // toward the sun; and a cell's length on it
    uint work;                   // where in `work` its texels begin, four floats each
    float soft;                  // texels: over which way light gets sideways
    uint pad0, pad1;
};
Cast* casts() { return (Cast*)(clouds() + g.head->clouds); }
uint2 halves(uint v) { return uint2(v & 0xffffu, v >> 16u); }
CloudShapes shapes() { return {g.one, g.form, g.mood, g.noise, g.linear, g.moved}; }
// ---- what stands in `work` ----
uint count(uint3 n) { return n.x * n.y * n.z; }
uint cell(uint3 n, uint3 at) { return (at.z * n.y + at.y) * n.x + at.x; }
uint3 coarse(Cloud c, uint grid) { return (c.lit + (2u << grid) - 1u) >> (grid + 1u); }  // each half as fine as the one before
// Of each cell: how thick it is; then for each sun the optical depth toward it; then what comes from the panels, three.
float* reachOf(Cloud c, uint sun) { return g.work + count(c.lit) * (1u + sun); }
float* panelsOf(Cloud c) { return g.work + count(c.lit) * (1u + c.suns); }
// Then the coarse ones.
float* coarseOf(Cloud c) { return g.work + (count(c.lit) * (1u + c.suns + (g.head->lamps.panels != 0u ? 3u : 0u)) + 3u & ~3u); }

float3 taken(Cloud c) { return cloudTaken(c); }
// And what of that is thrown on.
float3 thrown(Cloud c) { return c.colour * (1.0 - kThrown) / taken(c); }

float densityAt(Cloud c, float3 p) {  // of a place in the light's grid, 0 to 1
    float t;
    const float2 at = lightGrid(c).place(p, t), v = g.density.SampleLevel(g.linear, at * g.lit, 0.0);
    return lerp(v.x, v.y, t);
}
float4 lightAt(Cloud c, float3 p) {
    float t;
    float2 next;
    const float2 at = lightGrid(c).place(p, t, next);
    return lerp(g.from.SampleLevel(g.linear, at * g.lit, 0.0), g.from.SampleLevel(g.linear, next * g.lit, 0.0), t);
}
float mean(float3 v) { return dot(v, float3(1.0 / 3.0)); }
float4 with(float3 v) { return float4(v, mean(v)); }  // what holds of the suns' part, whose colour isn't told
// A line from a place of the light's grid out of it: cells a metre, and how many metres it is within.
struct Line { float3 way; float metres, step; uint steps; };
Line lineOf(Cloud c, float3 p, float3 world, float cells, float most = 1e30) {
    Line o;
    o.way = cloudWay(c, world) / litCell(c);
    const float3 d = select(abs(o.way) < 1e-20, 1e-20, o.way), end = max(-p / d, (float3(c.lit) - p) / d);
    o.metres = clamp(min(end.x, min(end.y, end.z)), 0.0, most);
    o.steps = uint(ceil(o.metres * length(o.way) / cells));
    o.step = o.metres / float(max(o.steps, 1u));
    return o;
}
// From a place on a line, `at` metres along it: how much farther nothing begins, in metres.
float freeAlong(Cloud c, float3 p, Line l, float at) { return shapes().free(c, shapePlace(c, p + l.way * at)) / (litCell(c) * length(l.way)); }
static const float kOpaque = 160.0;  // an optical depth behind which no sun is seen
static const float kNever = 1e4;    // and that of a sun which is told to leave this cloud out
static const float kNobody = asfloat(0x80000000u);  // what stands for a cell that nobody asks: as good as 0, and known by its sign
float depthAlong(Cloud c, float3 p, Line l) {
    float sum = 0.0;
    [loop] for (float at = 0.5 * l.step; at < l.metres && sum * c.thick < kOpaque;) {
        const float m = densityAt(c, p + l.way * at);
        sum += m * l.step, at += l.step;
        if (!(m > 0.0)) at += max(freeAlong(c, p, l, at) - l.step, 0.0);
    }
    return sum * c.thick;
}
// Whether nobody asks a cell: it is empty, and so are those beside it.
bool idle(Cloud c, uint3 t) {
    if (g.work[cell(c.lit, t)] > 0.0) return false;
    float sum = 0.0;
    for (uint k = 0u; k < 27u; ++k) sum += g.work[cell(c.lit, clamp(int3(t) + int3(k % 3u, k / 3u % 3u, k / 9u) - 1, 0, int3(c.lit) - 1))];
    return !(sum > 0.0);
}

static const uint kWays = 14u;
float3 way(uint k) {  // evenly all round
    const float z = 1.0 - 2.0 * (float(k) + 0.5) / float(kWays), a = 2.39996323 * float(k), s = sqrt(1.0 - z * z);
    return float3(s * cos(a), s * sin(a), z);
}
// Where in a coarse cell the k-th of these begins, from its middle: all over it, for what leaves it leaves from near its rim.
float3 within(uint k) { return float3(uint3(k & 1u, k >> 1u & 1u, k >> 2u & 1u)) - 0.5; }
float3 skyAt(float3 d) { return g.head->lamps.sky(d); }

// How thick each cell is, on the mean of eight places of it.
[shader("compute")]
[numthreads(4, 4, 4)]
void csThick(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    if (any(t >= c.lit)) return;
    const float wide = litCell(c);
    const float2 middle = shapes().look(c, shapePlace(c, float3(t) + 0.5), 0.5 * wide);
    float sum = 8.0 * middle.x;
    if (middle.y < 0.87 * wide) {
        sum = 0.0;
        for (uint k = 0u; k < 8u; ++k) {
            const float3 at = shapePlace(c, float3(t) + 0.25 + 0.5 * float3(uint3(k & 1u, k >> 1u & 1u, k >> 2u)));
            if (all(at > 0.0) && all(at < float3(c.cells))) sum += shapes().look(c, at, 0.5 * wide).x;
        }
    }
    g.work[cell(c.lit, t)] = sum / 8.0;
}
// A slice beside the next one, for the looks between them.
[shader("compute")]
[numthreads(4, 4, 4)]
void csPairs(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    if (any(t >= c.lit)) return;
    const uint2 to = c.litAt + uint2(t.z % c.litPerRow, t.z / c.litPerRow) * c.lit.xy + t.xy;
    const uint next = min(t.z + 1u, c.lit.z - 1u);
    const uint which = g.colour;  // 0: how thick; from 1 on: toward a sun
    const uint2 pair = uint2(cell(c.lit, t), cell(c.lit, uint3(t.xy, next)));
    float* of = g.work + count(c.lit) * which;
    g.pairs.Store(to + uint2(0u, which != 0u ? (which - 1u) * c.litRows : 0u), float2(of[pair.x], of[pair.y]));
}
// How much of its cloud lies between a cell and each sun; and what comes from the panels, past other clouds too.
[shader("compute")]
[numthreads(4, 4, 4)]
void csReach(uint3 t : SV_DispatchThreadID) {
    LightHead* h = g.head;
    const Cloud c = clouds()[g.cloud];
    if (any(t >= c.lit)) return;
    const float3 p = float3(t) + 0.5;
    const uint i = cell(c.lit, t);
    if (idle(c, t)) {
        for (uint k = 0u; k < c.suns; ++k) reachOf(c, k)[i] = leavesOut(c, k) ? kNever : kNobody;
        if (h->lamps.panels != 0u) { float* o = panelsOf(c) + 3u * i; o[0] = o[1] = o[2] = kNobody; }
        return;
    }
    // Its place in the clouds' world, for the other clouds: the rows' inverse.
    const float3 at = shapePlace(c, p) - float3(c.own[0].w, c.own[1].w, c.own[2].w);
    const float3 x = c.own[0].xyz, y = c.own[1].xyz, z = c.own[2].xyz, yz = cross(y, z);
    const float3 world = (at.x * yz + at.y * cross(z, x) + at.z * cross(x, y)) / dot(x, yz);
    const float metres = litCell(c) / length(x);  // a bulb is no nearer to all of a cell than about half of that
    float3 panels = float3(0);
    for (uint n = 0u; n < c.suns + h->lamps.panels; ++n) {
        const bool sun = n < c.suns;
        const uint k = sun ? n : n - c.suns, bit = sun ? k : kSuns + k;
        if (leavesOut(c, bit)) {
            if (sun) reachOf(c, k)[i] = kNever;
            continue;
        }
        const float3 to = sun ? h->lamps.sunAt[k].xyz : h->lamps.panelAt[k].xyz - world;
        const float far = sun ? 1e30 : length(to);
        const float3 d = sun ? to : to / max(far, 1e-20);
        float depth = depthAlong(c, p, lineOf(c, p, d, 1.0, far));
        for (uint o = sun ? h->clouds : 0u; o < h->clouds; ++o) {
            const Cloud other = clouds()[o];
            if (o == g.cloud || leavesOut(other, bit)) continue;
            const float3 there = lightPlace(other, cloudPlace(other, world)), way = cloudWay(other, d) / litCell(other), w = select(abs(way) < 1e-20, 1e-20, way);
            const float3 a = -there / w, b = (float3(other.lit) - there) / w, lo = min(a, b), hi = max(a, b);
            const float first = max(max(lo.x, max(lo.y, lo.z)), 0.0), last = min(min(hi.x, min(hi.y, hi.z)), far);
            if (first < last) {
                const float3 begin = there + way * first;
                depth += depthAlong(other, begin, lineOf(other, begin, d, 1.0, last - first));
            }
        }
        if (sun) {
            reachOf(c, k)[i] = depth;
        } else {
            panels += exp(-depth * taken(c)) * h->lamps.panelLight[k].rgb * (h->lamps.shines(k, -d) / (far * far + 0.25 * metres * metres + h->lamps.panelAt[k].w));
        }
    }
    if (h->lamps.panels != 0u) { float* o = panelsOf(c) + 3u * i; o[0] = panels.r, o[1] = panels.g, o[2] = panels.b; }
}
// Whether that is a cell which nobody asked: what it would have from the lamps isn't known.
bool unasked(Cloud c, uint i) {
    for (uint s = 0u; s < c.suns; ++s) if (asuint(reachOf(c, s)[i]) == asuint(kNobody)) return true;
    return g.head->lamps.panels != 0u && asuint(panelsOf(c)[3u * i]) == asuint(kNobody);
}
float4 fromSuns(Cloud c, uint i) {
    float4 sum = float4(0);
    for (uint s = 0u; s < c.suns; ++s) sum += with(g.head->lamps.sunLight[s].rgb * exp(-reachOf(c, s)[i] * taken(c)));
    return sum;
}
float4 direct(Cloud c, uint i) {  // what comes to a cell from the lamps
    float4 sum = fromSuns(c, i);
    if (g.head->lamps.panels != 0u) { float* o = panelsOf(c) + 3u * i; sum.rgb += float3(o[0], o[1], o[2]); }
    return sum;
}

// ---- a cloud as a sun sees it ----
[shader("compute")]
[numthreads(8, 8, 1)]
void csCast(uint3 t : SV_DispatchThreadID) {
    const Cast of = casts()[g.colour];
    const Cloud c = clouds()[g.cloud];
    const uint2 size = halves(of.size);
    if (any(t.xy >= size)) return;
    const float2 q = (float2(t.xy) + 0.5 - 0.5 * float2(size)) * of.texel;
    const float3 from = of.middle + of.across * q.x + of.down * q.y, d = select(abs(of.way) < 1e-20, 1e-20, -of.way);
    const float3 a = -from / d, b = (float3(c.lit) - from) / d, lo = min(a, b), hi = max(a, b);
    const float in = max(lo.x, max(lo.y, lo.z)), out = min(hi.x, min(hi.y, hi.z));
    float sum = 0.0, first = 0.0, last = 0.0;
    if (in < out) {
        const float step = (out - in) / ceil(out - in);
        [loop] for (float at = in + 0.5 * step; at < out;) {
            const float3 p = from + d * at;
            const float m = densityAt(c, p);
            if (m > 0.0) {
                if (!(sum > 0.0)) first = at - 0.5 * step;
                sum += m * step, last = at + 0.5 * step;
            }
            at += step;
            if (!(m > 0.0)) at += max(shapes().free(c, shapePlace(c, p)) / litCell(c) - step, 0.0);
        }
    }
    ((float4*)g.work)[of.work + t.y * size.x + t.x] = float4(min(sum * c.thick * of.metres, 1e3), first, last, 0.0);
}
// And how much of what is thrown about on its way gets by there: the mean of what does round it.
[shader("compute")]
[numthreads(8, 8, 1)]
void csSoft(uint3 t : SV_DispatchThreadID) {
    const Cast of = casts()[g.colour];
    const int2 size = int2(halves(of.size)), me = int2(t.xy);
    if (any(me >= size)) return;
    float4* from = (float4*)g.work + of.work;
    float2 gets = float2(0), between = float2(0);
    float has = 0.0;
    static const uint kLooks = 48u;
    for (uint k = 0u; k < kLooks; ++k) {  // evenly over a round place, as many as it takes to be smooth
        const float a = 2.39996323 * float(k), r = sqrt((float(k) + 0.5) / float(kLooks));
        const int2 at = me + int2(round(float2(cos(a), sin(a)) * r * of.soft));
        const float weight = exp(-2.0 * r * r);
        float depth = 0.0;
        if (all(at >= 0) && all(at < size)) {
            const float4 v = from[at.y * size.x + at.x];
            depth = v.x;
            if (depth > 0.0) between += weight * v.yz, has += weight;
        }
        gets += weight * float2(exp(-(1.0 - kThrown) * depth), 1.0);
    }
    const float4 own = from[me.y * size.x + me.x];
    const float2 range = own.x > 0.0 ? own.yz : has > 0.0 ? between / has : float2(0.0, 1.0);
    g.to.Store(halves(of.at) + t.xy, float4(own.x, range, gets.x / gets.y));
}

// ---- the spread, on a grid half as fine ----
struct Coarse {  // twenty floats; the fourth of light is the suns' part of it
    float4 in;                  // what comes from lamps and sky
    float4 light;               // what is there
    float3 away; float thick;   // the share of all ways on which light gets to the air; how thick it is, 0 to 1
    float3 out; float pad0;     // and of those on which it gets out of the cloud
    float4 across;              // what comes from other parts of the cloud through the air
};
Coarse* coarseCells(Cloud c, uint grid) {
    Coarse* at = (Coarse*)coarseOf(c);
    for (uint k = 0u; k < grid; ++k) at = at + count(coarse(c, k));
    return at;
}
static const float kAir = 0.1;  // as thin as this is a gap
[shader("compute")]
[numthreads(4, 4, 4)]
void csCoarse(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    const uint3 n = coarse(c, 0u);
    if (any(t >= n)) return;
    Coarse o;
    o.thick = o.pad0 = 0.0, o.in = o.across = float4(0), o.away = o.out = float3(0);
    float known = 0.0;
    for (uint k = 0u; k < 8u; ++k) {
        const uint3 at = min(2u * t + uint3(k & 1u, k >> 1u & 1u, k >> 2u), c.lit - 1u);
        const uint i = cell(c.lit, at);
        o.thick += g.work[i] / 8.0;
        if (!unasked(c, i)) o.in += direct(c, i), known += 1.0;
    }
    o.in /= max(known, 1.0);
    const float3 p = 2.0 * (float3(t) + 0.5), lose = taken(c);
    if (!(o.thick > 0.0)) {  // and nothing beside it: nobody asks
        float sum = 0.0;
        for (uint k = 0u; k < 27u; ++k) sum += densityAt(c, p + 2.0 * (float3(uint3(k % 3u, k / 3u % 3u, k / 9u)) - 1.0));
        if (!(sum > 0.0)) {
            o.in = o.light = float4(0), o.away = o.out = float3(1), coarseCells(c, 0u)[cell(n, t)] = o;
            return;
        }
    }
    for (uint k = 0u; k < kWays; ++k) {
        const float3 d = way(k), from = p + within(k);
        const Line l = lineOf(c, from, d, 2.0);
        float3 left = float3(1), gap = float3(0);
        bool past = false;
        [loop] for (float at = 0.5 * l.step; at < l.metres;) {
            const float m = densityAt(c, from + l.way * at);
            if (m <= kAir && !past) past = true, gap = left;
            left *= exp(-m * c.thick * l.step * lose), at += l.step;
            if (all(left < 0.004)) { left = float3(0); break; }
            if (!(m > 0.0)) at += max(freeAlong(c, from, l, at) - l.step, 0.0);
        }
        o.away += (past ? gap : left) / float(kWays), o.out += left / float(kWays), o.in.rgb += skyAt(d) * left * (4.0 * 3.14159265 / float(kWays));
    }
    o.light = o.in;
    coarseCells(c, 0u)[cell(n, t)] = o;
}
[shader("compute")]
[numthreads(4, 4, 4)]
void csCross(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    const uint3 n = coarse(c, 0u);
    if (any(t >= n)) return;
    Coarse* cells = coarseCells(c, 0u);
    const float3 p = 2.0 * (float3(t) + 0.5), lose = taken(c), sends = thrown(c) / float(kWays);
    float4 sum = float4(0);
    const float3 away = cells[cell(n, t)].away, out = cells[cell(n, t)].out;
    if (all(away <= out)) return;  // what gets to the air gets out
    for (uint k = 0u; k < kWays; ++k) {
        const float3 from = p + within(k);
        const Line l = lineOf(c, from, way(k), 2.0);
        float3 left = float3(1);
        bool past = false;
        [loop] for (float at = 0.5 * l.step; at < l.metres && any(left > 0.004);) {
            const float3 place = from + l.way * at;
            const float m = densityAt(c, place);
            past = past || m <= kAir, at += l.step;
            if (!(m > 0.0)) {
                at += max(freeAlong(c, from, l, at) - l.step, 0.0);
                continue;
            }
            const float3 on = exp(-m * c.thick * l.step * lose);
            if (past) sum += with(left * (1.0 - on) * sends) * cells[cell(n, min(uint3(0.5 * place), n - 1u))].light;
            left *= on;
        }
    }
    cells[cell(n, t)].across = sum;
}
// Of a grid's cells, eight of the finer one's as one; and that one's light, from where it is known already.
[shader("compute")]
[numthreads(4, 4, 4)]
void csUp(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    const uint3 n = coarse(c, g.colour), fine = coarse(c, g.colour - 1u);
    if (any(t >= n)) return;
    Coarse* from = coarseCells(c, g.colour - 1u);
    Coarse o;
    o.thick = o.pad0 = 0.0, o.in = o.across = float4(0), o.away = o.out = float3(0);
    for (uint k = 0u; k < 8u; ++k) {
        const uint3 at = 2u * t + uint3(k & 1u, k >> 1u & 1u, k >> 2u);
        if (any(at >= fine)) continue;
        const Coarse f = from[cell(fine, at)];
        o.thick += f.thick, o.in += f.thick * f.in, o.away += f.thick * f.away, o.out += f.thick * f.out;
    }
    const float all = max(o.thick, 1e-20);
    o.in /= all, o.away /= all, o.out /= all, o.thick /= 8.0, o.light = o.in;
    if (o.thick <= 0.0) o.away = o.out = float3(1);
    coarseCells(c, g.colour)[cell(n, t)] = o;
}
[shader("compute")]
[numthreads(4, 4, 4)]
void csDown(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    const uint3 n = coarse(c, g.colour), wide = coarse(c, g.colour + 1u);
    if (any(t >= n)) return;
    Coarse* to = coarseCells(c, g.colour);
    if (!(to[cell(n, t)].thick > 0.0)) return;
    const float3 p = clamp(0.5 * (float3(t) + 0.5) - 0.5, 0.0, float3(wide) - 1.0), f = floor(p), s = p - f;
    float4 sum = float4(0);
    float has = 0.0;
    for (uint k = 0u; k < 8u; ++k) {  // an empty one knows nothing
        const uint3 o = uint3(k & 1u, k >> 1u & 1u, k >> 2u);
        const Coarse a = coarseCells(c, g.colour + 1u)[cell(wide, min(uint3(f) + o, wide - 1u))];
        const float3 w = select(o == 1u, s, 1.0 - s);
        const float much = w.x * w.y * w.z * a.thick;
        sum += a.light * much, has += much;
    }
    if (has > 0.0) to[cell(n, t)].light = sum / has;
}
// A block of 8 x 8 x 8 cells after the other, of those that touch no other of their kind; within a block red and black in turn. A thread
// has two cells that lie side by side, a red and a black one: a Mac gives a kernel of so many registers no group of 512.
static const uint kSide = 10u;
groupshared float gsEase[kSide * kSide * kSide];  // 0: an empty cell
groupshared float4 gsLight[kSide * kSide * kSide];
static const uint kNext[3] = {1u, kSide, kSide * kSide};
struct Spread {  // of one cell: what its light comes to, from its six neighbours' and its own
    bool here;
    uint i;  // where it is in the block with its rim
    float4 stays, comes;
    float ease;
    float side[6];
    void go() {
        if (!here) return;
        float4 sum = comes;
        [ForceUnroll] for (uint a = 0u; a < 3u; ++a) sum += side[2u * a] * gsLight[i - kNext[a]] + side[2u * a + 1u] * gsLight[i + kNext[a]];
        const float4 was = gsLight[i];
        gsLight[i] = max(was + ease * (sum / max(stays, 1e-30) - was), 0.0);
    }
};
Spread spreadAt(Cloud c, Coarse* cells, uint3 n, uint3 base, uint3 in, float3 lose, float3 metres) {
    const uint3 me = base + in;
    Spread s;
    s.here = all(me < n);
    s.i = (in.z + 1u) * kSide * kSide + (in.y + 1u) * kSide + in.x + 1u;
    Coarse o;
    o.thick = 0.0, o.in = o.light = o.across = float4(0), o.away = o.out = float3(0);
    if (s.here) o = cells[cell(n, me)];
    // First as if across the air all were as light as here, which gives the whole cloud its light at once; after that it is known.
    const bool even = (g.colour & 2u) != 0u;
    const float3 lost = even ? o.out : o.away;
    const float4 from = even ? o.in : o.in + o.across;
    const float k = c.thick * o.thick;
    const bool empty = s.here && o.thick <= 0.0;
    const float3 share = 1.0 / (metres * metres);
    float around = 0.0;
    [ForceUnroll] for (uint a = 0u; a < 3u; ++a)
        [ForceUnroll] for (uint b = 0u; b < 2u; ++b) {
            const float mine = gsEase[s.i], theirs = gsEase[b == 0u ? s.i - kNext[a] : s.i + kNext[a]];
            s.side[2u * a + b] = !(theirs > 0.0) ? 0.0 : empty ? 1.0 : share[a] * 2.0 * mine * theirs / (mine + theirs);
            around += s.side[2u * a + b];
        }
    s.stays = with(k * lose * (1.0 - thrown(c) * (1.0 - lost))) + around, s.comes = with(k * lose) * from;
    s.ease = 1.5;
    if (empty) {  // what goes through it: from afar, and from the mist beside it
        const float4 beside = with(max(1.0 - lost, 1e-3));
        s.ease = 1.0, s.stays = around > 0.0 ? around / beside : with(max(lost, 0.3)), s.comes = around > 0.0 ? from * around / beside : from;
    }
    return s;
}
[shader("compute")]
[numthreads(4, 8, 8)]
void csSpread(uint3 group : SV_GroupID, uint3 tid : SV_GroupThreadID) {
    const Cloud c = clouds()[g.cloud];
    const uint grid = g.colour >> 2u;
    Coarse* cells = coarseCells(c, grid);
    const uint3 n = coarse(c, grid), block = group * uint3(2, 1, 1) + uint3((group.y + group.z + (g.colour & 1u)) & 1u, 0, 0), base = block * 8u;
    const float3 lose = taken(c);
    // How long a cell is along each axis, in metres, and light's ease to go on: a third of the way between two throws.
    const float3 own = float3(length(c.own[0].xyz), length(c.own[1].xyz), length(c.own[2].xyz)), metres = float(2u << grid) * litCell(c) / own;
    const float air = min(metres.x, min(metres.y, metres.z));
    // The block and a rim round it: 1000 cells by 256 threads.
    for (uint k = tid.z * 32u + tid.y * 4u + tid.x; k < kSide * kSide * kSide; k += 256u) {
        const int3 at = int3(base) - 1 + int3(k % kSide, k / kSide % kSide, k / (kSide * kSide));
        float ease = 0.0;
        float4 light = float4(0);
        // The rim's own edges are nobody's to ask for, and belong to blocks that are worked on now.
        const int3 rim = int3(at < int3(base)) + int3(at > int3(base) + 7);
        if (rim.x + rim.y + rim.z < 2 && all(at >= 0) && all(at < int3(n))) {
            const Coarse o = cells[cell(n, uint3(at))];
            ease = o.thick > 0.0 ? 1.0 / (3.0 * c.thick * mean(lose) * o.thick + 3.0 / air) : 0.0, light = o.light;
        }
        gsEase[k] = ease, gsLight[k] = light;
    }
    GroupMemoryBarrierWithGroupSync();
    // Of its two cells the one whose x + y + z is even goes first.
    const uint odd = (tid.y + tid.z) & 1u;
    const uint3 redAt = uint3(2u * tid.x + odd, tid.yz), blackAt = uint3(2u * tid.x + 1u - odd, tid.yz);
    const Spread red = spreadAt(c, cells, n, base, redAt, lose, metres), black = spreadAt(c, cells, n, base, blackAt, lose, metres);
    [ForceUnroll] for (uint sweep = 0u; sweep < 4u; ++sweep) {
        red.go();
        GroupMemoryBarrierWithGroupSync();
        black.go();
        GroupMemoryBarrierWithGroupSync();
    }
    if (red.here) cells[cell(n, base + redAt)].light = gsLight[red.i];
    if (black.here) cells[cell(n, base + blackAt)].light = gsLight[black.i];
}

// ---- and what each cell sees, on the grid itself ----
uint2 texel(Cloud c, uint3 t) { return c.litAt + uint2(t.z % c.litPerRow, t.z / c.litPerRow) * c.lit.xy + t.xy; }
[shader("compute")]
[numthreads(4, 4, 4)]
void csFirst(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    if (any(t >= c.lit)) return;
    if (idle(c, t)) {
        g.to.Store(texel(c, t), float4(0));
        return;
    }
    const uint3 n = coarse(c, 0u);
    const float3 p = clamp(0.5 * (float3(t) + 0.5) - 0.5, 0.0, float3(n) - 1.0), f = min(floor(p), max(float3(n) - 2.0, 0.0)), s = p - f;
    float4 sum = float4(0);
    for (uint k = 0u; k < 8u; ++k) {
        const uint3 o = uint3(k & 1u, k >> 1u & 1u, k >> 2u);
        const float3 w = select(o == 1u, s, 1.0 - s);
        sum += coarseCells(c, 0u)[cell(n, min(uint3(f) + o, n - 1u))].light * w.x * w.y * w.z;
    }
    g.to.Store(texel(c, t), sum);
}
[shader("compute")]
[numthreads(4, 4, 4)]
void csLook(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    if (any(t >= c.lit)) return;
    const uint i = cell(c.lit, t);
    if (idle(c, t)) {
        g.to.Store(texel(c, t), float4(0));
        return;
    }
    // What the suns send is left out: the walk has it by itself. Where no way leads to the air, the coarse light is as good.
    const uint3 n = coarse(c, 0u);
    if (all(coarseCells(c, 0u)[cell(n, min(t / 2u, n - 1u))].away <= 0.0)) {
        g.to.Store(texel(c, t), max(g.from.Load(int3(int2(texel(c, t)), 0)) - fromSuns(c, i), 0.0));
        return;
    }
    const float3 p = float3(t) + 0.5, lose = taken(c), sends = thrown(c) / (4.0 * 3.14159265);
    float4 sum = float4(0);
    for (uint k = 0u; k < kWays; ++k) {
        const float3 d = way(k);
        const Line l = lineOf(c, p, d, 1.0);
        float3 left = float3(1);
        float4 got = float4(0);
        [loop] for (float at = 0.5 * l.step; at < l.metres && any(left > 0.005);) {
            const float3 place = p + l.way * at;
            const float depth = densityAt(c, place) * c.thick * l.step;
            at += l.step;
            if (!(depth > 0.0)) {
                at += max(freeAlong(c, p, l, at) - l.step, 0.0);
                continue;
            }
            const float3 on = exp(-depth * lose);
            got += with(left * (1.0 - on) * sends) * lightAt(c, place), left *= on;
        }
        sum += got + float4(left * skyAt(d), 0.0);
    }
    sum *= 4.0 * 3.14159265 / float(kWays);
    if (g.head->lamps.panels != 0u) { float* o = panelsOf(c) + 3u * i; sum.rgb += float3(o[0], o[1], o[2]); }
    g.to.Store(texel(c, t), sum);
}
