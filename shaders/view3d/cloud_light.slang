// The light in a frame's clouds, each in a grid of its own (cloud.slang), for the walk that shows them.
//
// Light that a droplet throws goes on nearly as it came. What has been thrown a few times only, from a sun toward the eye,
// the walk works out by itself, from how much cloud lies on both ways (`reach`). All other light in a cloud has been thrown
// so often that it is taken for light that each throw sends anywhere, with throws as much rarer (similarity): what of it is
// at a place, from all sides together, is `light`.
//   Within the cloud it spreads from cell to cell as heat does, on a grid half as fine (csSpread); from one side of a furrow to
// the other it goes on straight lines, which are told apart from the first by the air that they have crossed (csCross). What
// leaves a cell for good or for another part of the cloud is what reaches the first air. An empty cell hands nothing on: it
// would lead light round to the cloud's dark side. And what of a line is cut off counts as staying: a white cloud loses
// nothing, so that a leak of a hundredth drains all of it.
//   Then each cell of the grid itself looks round, along fourteen lines through the cloud to the sky, twice.
#include "cloud.slang"

struct LightHead { CloudLamps lamps; uint clouds, pad0, pad1, pad2; };  // the clouds follow it
struct Push {
    LightHead* head;
    float* work;                      // of this cloud: the floats of its cells, and then those of the coarse ones
    uint cloud, colour;               // of the eight kinds of blocks in csSpread
    float2 one, lit;                  // 1 / the size of the shapes' picture, and of the lights'
    DescriptorHandle<Texture2D<float2>> form;
    DescriptorHandle<Texture2D<float4>> mood, noise, from;
    DescriptorHandle<Texture2D<float2>> density;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<WTexture2D<float4>> to;
    DescriptorHandle<WTexture2D<float2>> pairs;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

Cloud* clouds() { return (Cloud*)(g.head + 1); }
CloudShapes shapes() { return {g.one, g.form, g.mood, g.noise, g.linear}; }
// ---- what stands in `work` ----
uint count(uint3 n) { return n.x * n.y * n.z; }
uint cell(uint3 n, uint3 at) { return (at.z * n.y + at.y) * n.x + at.x; }
uint3 coarse(Cloud c) { return (c.lit + 1u) / 2u; }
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
float3 lightAt(Cloud c, float3 p) {
    float t;
    float2 next;
    const float2 at = lightGrid(c).place(p, t, next);
    return lerp(g.from.SampleLevel(g.linear, at * g.lit, 0.0).rgb, g.from.SampleLevel(g.linear, next * g.lit, 0.0).rgb, t);
}
// A line from a place of the light's grid out of it: cells a metre, and how many metres it is within.
struct Line { float3 way; float metres, step; uint steps; };
Line lineOf(Cloud c, float3 p, float3 world, float cells, float most = 1e30) {
    Line o;
    o.way = 0.5 * cloudWay(c, world);
    const float3 d = select(abs(o.way) < 1e-20, 1e-20, o.way), end = max(-p / d, (float3(c.lit) - p) / d);
    o.metres = clamp(min(end.x, min(end.y, end.z)), 0.0, most);
    o.steps = uint(ceil(o.metres * length(o.way) / cells));
    o.step = o.metres / float(max(o.steps, 1u));
    return o;
}
float depthAlong(Cloud c, float3 p, Line l) {
    float sum = 0.0;
    [loop] for (uint k = 0u; k < l.steps; ++k) sum += densityAt(c, p + l.way * ((float(k) + 0.5) * l.step));
    return sum * l.step * c.thick;
}

static const uint kWays = 14u;
float3 way(uint k) {  // evenly all round
    const float z = 1.0 - 2.0 * (float(k) + 0.5) / float(kWays), a = 2.39996323 * float(k), s = sqrt(1.0 - z * z);
    return float3(s * cos(a), s * sin(a), z);
}
float3 skyAt(float3 d) { return g.head->lamps.sky(d); }

// How thick each cell is, on the mean of eight places of it.
[shader("compute")]
[numthreads(4, 4, 4)]
void csThick(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    if (any(t >= c.lit)) return;
    float sum = 0.0;
    for (uint k = 0u; k < 8u; ++k) {
        const float3 p = float3(t) + 0.25 + 0.5 * float3(uint3(k & 1u, k >> 1u & 1u, k >> 2u)), at = 2.0 * p + 0.5 * float3(c.cells) - float3(c.lit);
        if (all(at > 0.0) && all(at < float3(c.cells))) sum += shapes().look(c, at, cloudFine(c, 1.0)).x;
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
// How much cloud lies between a cell and each lamp, that of other clouds too; and what comes from the panels.
[shader("compute")]
[numthreads(4, 4, 4)]
void csReach(uint3 t : SV_DispatchThreadID) {
    LightHead* h = g.head;
    const Cloud c = clouds()[g.cloud];
    if (any(t >= c.lit)) return;
    const float3 p = float3(t) + 0.5;
    const uint i = cell(c.lit, t);
    // Its place in the clouds' world, for the other clouds: the rows' inverse.
    const float3 at = 2.0 * p + 0.5 * float3(c.cells) - float3(c.lit) - float3(c.own[0].w, c.own[1].w, c.own[2].w);
    const float3 x = c.own[0].xyz, y = c.own[1].xyz, z = c.own[2].xyz, yz = cross(y, z);
    const float3 world = (at.x * yz + at.y * cross(z, x) + at.z * cross(x, y)) / dot(x, yz);
    float3 panels = float3(0);
    for (uint n = 0u; n < c.suns + h->lamps.panels; ++n) {
        const bool sun = n < c.suns;
        const uint k = sun ? n : n - c.suns;
        const float3 to = sun ? h->lamps.sunAt[k].xyz : h->lamps.panelAt[k].xyz - world;
        const float far = sun ? 1e30 : length(to);
        const float3 d = sun ? to : to / max(far, 1e-20);
        float depth = depthAlong(c, p, lineOf(c, p, d, 1.0, far));
        for (uint o = 0u; o < h->clouds; ++o) {
            if (o == g.cloud) continue;
            const Cloud other = clouds()[o];
            const float3 there = lightPlace(other, cloudPlace(other, world)), way = 0.5 * cloudWay(other, d), w = select(abs(way) < 1e-20, 1e-20, way);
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
            const float faces = -dot(d, h->lamps.panelWay[k].xyz), shines = h->lamps.panelWay[k].w != 0.0 ? abs(faces) : max(faces, 0.0);
            panels += exp(-depth * taken(c)) * h->lamps.panelLight[k].rgb * (shines / (far * far + h->lamps.panelAt[k].w));
        }
    }
    if (h->lamps.panels != 0u) { float* o = panelsOf(c) + 3u * i; o[0] = panels.r, o[1] = panels.g, o[2] = panels.b; }
}
float3 direct(Cloud c, uint i) {  // what comes to a cell from the lamps
    float3 sum = float3(0);
    for (uint s = 0u; s < c.suns; ++s) sum += g.head->lamps.sunLight[s].rgb * exp(-reachOf(c, s)[i] * taken(c));
    if (g.head->lamps.panels != 0u) { float* o = panelsOf(c) + 3u * i; sum += float3(o[0], o[1], o[2]); }
    return sum;
}

// ---- the spread, on a grid half as fine ----
struct Coarse {  // sixteen floats
    float3 in; float thick;     // what comes from lamps and sky; how thick it is, 0 to 1
    float3 light; float pad0;   // what is there
    float3 away; float pad1;    // the share of all ways on which light gets to the air
    float3 across; float pad2;  // what comes from other parts of the cloud through the air
};
Coarse* coarseCells(Cloud c) { return (Coarse*)coarseOf(c); }
static const float kAir = 0.1;  // as thin as this is a gap
[shader("compute")]
[numthreads(4, 4, 4)]
void csCoarse(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    const uint3 n = coarse(c);
    if (any(t >= n)) return;
    Coarse o;
    o.thick = o.pad0 = o.pad1 = o.pad2 = 0.0, o.in = o.across = o.away = float3(0);
    for (uint k = 0u; k < 8u; ++k) {
        const uint3 at = min(2u * t + uint3(k & 1u, k >> 1u & 1u, k >> 2u), c.lit - 1u);
        const uint i = cell(c.lit, at);
        o.thick += g.work[i] / 8.0, o.in += direct(c, i) / 8.0;
    }
    const float3 p = 2.0 * (float3(t) + 0.5), lose = taken(c);
    for (uint k = 0u; k < kWays; ++k) {
        const float3 d = way(k);
        const Line l = lineOf(c, p, d, 2.0);
        float3 left = float3(1), gap = float3(0);
        bool past = false;
        [loop] for (uint s = 0u; s < l.steps; ++s) {
            const float m = densityAt(c, p + l.way * ((float(s) + 0.5) * l.step));
            if (m <= kAir && !past) past = true, gap = left;
            left *= exp(-m * c.thick * l.step * lose);
            if (all(left < 0.004)) { left = float3(0); break; }
        }
        o.away += (past ? gap : left) / float(kWays), o.in += skyAt(d) * left * (4.0 * 3.14159265 / float(kWays));
    }
    o.light = o.in;
    coarseCells(c)[cell(n, t)] = o;
}
[shader("compute")]
[numthreads(4, 4, 4)]
void csCross(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    const uint3 n = coarse(c);
    if (any(t >= n)) return;
    Coarse* cells = coarseCells(c);
    const float3 p = 2.0 * (float3(t) + 0.5), lose = taken(c), sends = thrown(c) / float(kWays);
    float3 sum = float3(0);
    for (uint k = 0u; k < kWays; ++k) {
        const Line l = lineOf(c, p, way(k), 2.0);
        float3 left = float3(1);
        bool past = false;
        [loop] for (uint s = 0u; s < l.steps && any(left > 0.004); ++s) {
            const float3 at = p + l.way * ((float(s) + 0.5) * l.step);
            const float m = densityAt(c, at);
            past = past || m <= kAir;
            if (!(m > 0.0)) continue;
            const float3 on = exp(-m * c.thick * l.step * lose);
            if (past) sum += left * (1.0 - on) * sends * cells[cell(n, min(uint3(0.5 * at), n - 1u))].light;
            left *= on;
        }
    }
    cells[cell(n, t)].across = sum;
}
// A block of 8 x 8 x 8 cells after the other, of those that touch no other of their kind; within a block red and black in turn.
static const uint kSide = 10u;
groupshared float gsEase[kSide * kSide * kSide];  // 0: an empty cell
groupshared float3 gsLight[kSide * kSide * kSide];
[shader("compute")]
[numthreads(8, 8, 8)]
void csSpread(uint3 group : SV_GroupID, uint3 tid : SV_GroupThreadID) {
    const Cloud c = clouds()[g.cloud];
    const uint3 n = coarse(c), block = group * uint3(2, 1, 1) + uint3((group.y + group.z + g.colour) & 1u, 0, 0), base = block * 8u;
    const float3 lose = taken(c);
    const float mean = dot(lose, float3(1.0 / 3.0));
    // How long a cell is along each axis, in metres, and light's ease to go on: a third of the way between two throws.
    const float3 own = float3(length(c.own[0].xyz), length(c.own[1].xyz), length(c.own[2].xyz)), metres = 4.0 / own;
    const float air = 4.0 * min(metres.x, min(metres.y, metres.z));
    // The block and a rim round it: 1000 cells by 512 threads.
    for (uint k = tid.z * 64u + tid.y * 8u + tid.x; k < kSide * kSide * kSide; k += 512u) {
        const int3 at = int3(base) - 1 + int3(k % kSide, k / kSide % kSide, k / (kSide * kSide));
        float ease = 0.0;
        float3 light = float3(0);
        // The rim's own edges are nobody's to ask for, and belong to blocks that are worked on now.
        const int3 rim = int3(at < int3(base)) + int3(at > int3(base) + 7);
        if (rim.x + rim.y + rim.z < 2 && all(at >= 0) && all(at < int3(n))) {
            const Coarse o = coarseCells(c)[cell(n, uint3(at))];
            ease = o.thick > 0.0 ? 1.0 / (3.0 * c.thick * mean * o.thick + 3.0 / air) : 0.0, light = o.light;
        }
        gsEase[k] = ease, gsLight[k] = light;
    }
    GroupMemoryBarrierWithGroupSync();
    const uint3 me = base + tid;
    const bool here = all(me < n);
    const uint i = (tid.z + 1u) * kSide * kSide + (tid.y + 1u) * kSide + tid.x + 1u;
    static const uint kNext[3] = {1u, kSide, kSide * kSide};
    Coarse o;
    o.thick = 0.0, o.in = o.light = o.away = o.across = float3(0);
    if (here) o = coarseCells(c)[cell(n, me)];
    const float k = c.thick * o.thick;
    const bool empty = here && o.thick <= 0.0;
    const float3 share = 1.0 / (metres * metres);
    float around = 0.0;
    float side[6];
    [ForceUnroll] for (uint a = 0u; a < 3u; ++a)
        [ForceUnroll] for (uint s = 0u; s < 2u; ++s) {
            const float mine = gsEase[i], theirs = gsEase[s == 0u ? i - kNext[a] : i + kNext[a]];
            side[2u * a + s] = !(theirs > 0.0) ? 0.0 : empty ? 1.0 : share[a] * 2.0 * mine * theirs / (mine + theirs);
            around += side[2u * a + s];
        }
    float3 stays = k * lose * (1.0 - thrown(c) * (1.0 - o.away)) + around, comes = k * lose * (o.in + o.across);
    float ease = 1.5;
    if (empty) {  // what goes through it: from afar, and from the mist beside it
        const float3 beside = max(1.0 - o.away, 1e-3);
        ease = 1.0, stays = around > 0.0 ? around / beside : max(o.away, 0.3), comes = around > 0.0 ? (o.in + o.across) * around / beside : o.in + o.across;
    }
    [ForceUnroll] for (uint sweep = 0u; sweep < 8u; ++sweep) {
        if (here && ((tid.x + tid.y + tid.z + sweep) & 1u) == 0u) {
            float3 sum = comes;
            [ForceUnroll] for (uint a = 0u; a < 3u; ++a) sum += side[2u * a] * gsLight[i - kNext[a]] + side[2u * a + 1u] * gsLight[i + kNext[a]];
            const float3 was = gsLight[i];
            gsLight[i] = max(was + ease * (sum / max(stays, 1e-30) - was), 0.0);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (here) coarseCells(c)[cell(n, me)].light = gsLight[i];
}

// ---- and what each cell sees, on the grid itself ----
uint2 texel(Cloud c, uint3 t) { return c.litAt + uint2(t.z % c.litPerRow, t.z / c.litPerRow) * c.lit.xy + t.xy; }
[shader("compute")]
[numthreads(4, 4, 4)]
void csFirst(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    if (any(t >= c.lit)) return;
    const uint3 n = coarse(c);
    const float3 p = clamp(0.5 * (float3(t) + 0.5) - 0.5, 0.0, float3(n) - 1.0), f = min(floor(p), max(float3(n) - 2.0, 0.0)), s = p - f;
    float3 sum = float3(0);
    for (uint k = 0u; k < 8u; ++k) {
        const uint3 o = uint3(k & 1u, k >> 1u & 1u, k >> 2u);
        const float3 w = select(o == 1u, s, 1.0 - s);
        sum += coarseCells(c)[cell(n, min(uint3(f) + o, n - 1u))].light * w.x * w.y * w.z;
    }
    g.to.Store(texel(c, t), float4(sum, 0.0));
}
[shader("compute")]
[numthreads(4, 4, 4)]
void csLook(uint3 t : SV_DispatchThreadID) {
    const Cloud c = clouds()[g.cloud];
    if (any(t >= c.lit)) return;
    const float3 p = float3(t) + 0.5, lose = taken(c), sends = thrown(c) / (4.0 * 3.14159265);
    float3 sum = float3(0);
    for (uint k = 0u; k < kWays; ++k) {
        const float3 d = way(k);
        const Line l = lineOf(c, p, d, 1.0);
        float3 left = float3(1), got = float3(0);
        [loop] for (uint s = 0u; s < l.steps && any(left > 0.005); ++s) {
            const float3 at = p + l.way * ((float(s) + 0.5) * l.step);
            const float depth = densityAt(c, at) * c.thick * l.step;
            if (!(depth > 0.0)) continue;
            const float3 on = exp(-depth * lose);
            got += left * (1.0 - on) * sends * lightAt(c, at), left *= on;
        }
        sum += got + left * skyAt(d);
    }
    sum *= 4.0 * 3.14159265 / float(kWays);
    // The last time what the suns send is left out: the walk has it by itself.
    const uint i = cell(c.lit, t);
    if (g.colour == 0u) sum += direct(c, i);
    else if (g.head->lamps.panels != 0u) { float* o = panelsOf(c) + 3u * i; sum += float3(o[0], o[1], o[2]); }
    g.to.Store(texel(c, t), float4(sum, 0.0));
}
