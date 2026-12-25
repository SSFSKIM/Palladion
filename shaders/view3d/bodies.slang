// The clouds of a frame, walked through for the views that read what lies before their things (body.slang): a group for each
// tile of 8 x 8 lines of sight that may meet one, and for the tiles around those one that says there is nothing.
#include "body.slang"
#include "cloud.slang"

struct WalkHead {
    float3 eye; uint perspective;
    float3 across; uint clouds;  // from a line of sight's place in the picture, -1 to 1 and up
    float3 up; uint tilesAcross;
    float3 ahead; uint tiles;    // of the whole picture; and then the list of those that are walked
    float2 scale, first;         // a texel's middle to that place
    BodyRange range;
    uint2 size;                  // texels
    uint walked;                 // of the list, the first; those after them are nothing
    uint cloudsAt;               // words from here, to the clouds and then the lamps
    float wide;                  // a texel, as wide as it is at the distance 1, or everywhere where lines of sight are parallel
    uint pad0;
};
struct Push {
    WalkHead* head;
    uint* places;
    uint first, pad;             // of the list
    float2 one, lit;             // 1 / the size of the clouds' shapes, and of their light
    DescriptorHandle<Texture2D<float4>> grids, noise, light;
    DescriptorHandle<Texture2D<float2>> reach;
    DescriptorHandle<Texture2D<float>> sent;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<WTexture2D<float4>> whole;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kPerRow = 64u;  // groups in a row; bodies.cpp

// A line of sight: at the distance s along the view it is at from + s * way.
struct Sight { float3 from, way; float metres; };
Sight sightOf(WalkHead* h, uint2 texel) {
    const float2 q = float2(texel) * h->scale + h->first;
    const float3 side = h->across * q.x + h->up * q.y;
    Sight o;
    o.from = h->eye, o.way = h->ahead;
    if (h->perspective != 0u) o.way += side;
    else o.from += side;
    o.metres = length(o.way);
    return o;
}

// Light in a cloud: what a droplet at the place p of its grid sends toward the eye, for each optical depth there, `gone` of which
// lie before it.
static const uint kClose = 5u;  // looks toward a sun close by, where the billows' furrows are; from there on `reach` has it
float3 sunsAt(Cloud c, CloudLamps* lamps, CloudShapes shapes, float3 p, float gone, float fine, bool close, float2 angle) {
    float3 sum = float3(0);
    [loop] for (uint s = 0u; s < c.suns; ++s) {
        const float3 cells = cloudWay(c, lamps->sunAt[s].xyz);
        const float metres = 1.0 / length(cells);  // a cell's, on that way
        const float3 way = cells * metres;
        float depth = 0.0;
        float3 from = p;
        if (close && c.tile != 0.0) {
            static const float kFar = 3.0;  // cells
            float at = 0.0;
            [loop] for (uint k = 1u; k <= kClose; ++k) {
                const float next = kFar * float(k * k) / float(kClose * kClose), long = next - at;
                depth += long * shapes.thick(c, p + way * (at + 0.5 * long), min(fine, cloudFine(c, long)));
                at = next;
            }
            depth *= metres * c.thick, from += way * kFar;
        }
        float t;
        const float2 place = lightGrid(c).place(lightPlace(c, from), t), v = g.reach.SampleLevel(g.linear, (place + float2(0.0, float(s * c.litRows))) * g.lit, 0.0);
        const float all = depth + lerp(v.x, v.y, t) + gone;
        sum += lamps->sunLight[s].rgb * exp(-kThrown * all * (1.0 - c.colour)) * g.sent.SampleLevel(g.linear, float2(angle[s], cloudSentAt(0.0, all).y), 0.0);
    }
    return sum * c.colour;
}
float3 thrownAt(Cloud c, float3 p) {  // the light there that has been thrown about
    float t;
    float2 next;
    const float2 at = lightGrid(c).place(lightPlace(c, p), t, next);
    return lerp(g.light.SampleLevel(g.linear, at * g.lit, 0.0).rgb, g.light.SampleLevel(g.linear, next * g.lit, 0.0).rgb, t);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csWalkBodies(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID) {
    WalkHead* h = g.head;
    const uint slot = g.first + gid.y * kPerRow + gid.x;
    const uint tile = ((uint*)(h + 1))[slot];
    if (tile == 0xffffffffu) return;
    const uint2 texel = uint2(tile % h->tilesAcross, tile / h->tilesAcross) * BODY_SIDE + tid.xy;
    if (slot >= h->walked) {
        if (all(texel < h->size)) g.whole.Store(texel, float4(0));
        return;
    }
    if (all(tid.xy == 0u)) g.places[tile] = slot;
    if (any(texel >= h->size)) return;
    const Sight sight = sightOf(h, texel);
    const CloudShapes shapes = {g.one, g.grids, g.noise, g.linear};
    Cloud* clouds = (Cloud*)((uint*)h + h->cloudsAt);
    CloudLamps* lamps = (CloudLamps*)(clouds + h->clouds);
    const float3 toward = sight.way / sight.metres;
    const float2 angle = float2(cloudSentAt(dot(toward, lamps->sunAt[0].xyz), 0.0).x, cloudSentAt(dot(toward, lamps->sunAt[1].xyz), 0.0).x);

    // Where it goes through the grids.
    float s = 1e30, end = 0.0;
    uint met = 0u;
    for (uint k = 0u; k < h->clouds; ++k) {
        const Cloud c = clouds[k];
        const float3 p = cloudPlace(c, sight.from), way = cloudWay(c, sight.way), d = select(abs(way) < 1e-20, 1e-20, way);
        const float3 a = -p / d, b = (float3(c.cells) - p) / d;
        const float3 lo = min(a, b), hi = max(a, b);
        const float in = max(max(lo.x, max(lo.y, lo.z)), 0.0), out = min(hi.x, min(hi.y, hi.z));
        if (in < out) met |= 1u << k, s = min(s, in), end = max(end, out);
    }
    float4 grown = float4(0);
    BodyWalk<10> walk;
    walk.begin(min(s, 1e30));
    const float first = s;
    bool begun = false, gap = true;
    // The optical depth so far, all of it; and what light takes for it that has been thrown about, which goes deeper.
    float gone = 0.0, last = 0.0;
    float3 deep = float3(0), behind = float3(0);
    float before = 0.0;  // how thick it was at the last place, for a metre
    const bool alone = (met & (met - 1u)) == 0u;
    for (uint step = 0u; step < 2048u && s < end && any(deep < 5.0); ++step) {
        const bool inner = gone > 4.6;
        const float foot = h->perspective != 0u ? h->wide * s : h->wide;
        // How thick each cloud is here, and how far it is to the next thing.
        float now = 0.0, on = 1e30, stride = 1e30;
        for (uint todo = met; todo != 0u; todo &= todo - 1u) {
            const Cloud c = clouds[firstbitlow(todo)];
            const float cell = 1.0 / length(cloudWay(c, sight.way));  // how far a cell is, along the view
            const float3 p = cloudPlace(c, sight.from + s * sight.way);
            const float2 there = shapes.grid(c, p);
            stride = min(stride, inner ? max(foot, 1.4 * cell) : cell * clamp(foot / cell, c.tile != 0.0 ? min(1.0 / (c.tile * kFiner * 32.0), 1.0) : 1.0, 1.0));
            on = min(on, max(there.y - 1.0, 0.0) * cell);
            if (there.x > 0.0) now += c.thick * shapes.thick(c, p, there.x, inner ? 0.0 : cloudFine(c, foot / cell));
        }
        if (!(now > 0.0) && !(before > 0.0)) {
            s += max(on, stride), gap = true;
            continue;
        }
        if (s <= first) {  // it is there from the start: the eye is in it
            gap = false, begun = true, before = now, last = s, s += stride;
            continue;
        }
        // From the last place to this one it grows or falls evenly; its light is that of the middle between them.
        const float from = gap ? s - stride : last, metres = (s - from) * sight.metres, depth = 0.5 * (now + before) * metres;
        if (!begun) walk.begin(max(from, 0.0)), begun = true;
        else if (gap) walk.met(from, grown);
        float whole = 0.0;
        float3 light = float3(0), lose = float3(0);
        for (uint todo = met; todo != 0u; todo &= todo - 1u) {
            const Cloud c = clouds[firstbitlow(todo)];
            const float3 p = cloudPlace(c, sight.from + 0.5 * (from + s) * sight.way);
            const float fine = inner ? 0.0 : cloudFine(c, foot * length(cloudWay(c, sight.way)));
            float part = 1.0;
            if (!alone) {
                const float2 there = shapes.grid(c, p);
                if (there.y > 1.0) continue;
                part = c.thick * max(shapes.thick(c, p, there.x, fine), 1e-6);
            }
            whole += part;
            if (c.level == 0.0) {
                light += part * exp(-gone) * (depth < 1e-3 ? 1.0 - 0.5 * depth : (1.0 - exp(-depth)) / depth) * c.colour, lose += part;
                continue;
            }
            const float3 k = cloudTaken(c), share = depth * k;
            const float3 on1 = select(share < 1e-3, 1.0 - 0.5 * share, (1.0 - exp(-share)) / max(share, 1e-20));
            light += part * c.level * (sunsAt(c, lamps, shapes, p, gone + 0.5 * depth, fine, !inner, angle)
                                       + exp(-deep) * on1 * c.colour * ((1.0 - kThrown) / (4.0 * 3.14159265)) * thrownAt(c, p));
            lose += part * k, behind = float3(c.level);
        }
        if (whole > 0.0) grown.rgb += depth / whole * light, deep += depth / whole * lose;
        gone += depth, grown.a = 1.0 - exp(-gone);
        walk.met(s, grown);
        gap = false, before = now, last = s, s += stride;
    }
    // Of the sky behind it a part is thrown forward, and so still comes nearly from there.
    const float3 through = max(exp(-deep) - exp(-gone), 0.0) * behind * lamps->sky(toward);
    if (any(through > 0.0) && grown.a > 0.0)
        [ForceUnroll] for (int k = 0; k < 10; ++k) walk.place[k].grown.rgb += through * (walk.place[k].grown.a / grown.a);
    g.whole.Store(texel, walk.end(h->range, g.places + bodyRecords(h->tiles) + (slot * (BODY_SIDE * BODY_SIDE) + tid.y * BODY_SIDE + tid.x) * BODY_RECORD));
}
