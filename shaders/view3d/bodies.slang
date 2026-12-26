// The clouds of a frame, walked through for the views that read what lies before their things (body.slang): a group for each
// tile of 8 x 8 lines of sight that may meet one, and for the tiles around those one that says there is nothing.
#include "body.slang"
#include "cloud.slang"
#include "developed.slang"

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
    float shown;                 // how much of all this there is to see
    float3 plain; uint behind;   // what is behind everything: this colour, as it is shown, and twice air.slang's look, which shows light so; or 1: the lamps' sky
};
struct Push {
    WalkHead* head;
    uint* places;
    uint first, pad;             // of the list
    float2 one, lit;             // 1 / the size of the clouds' forms, and of their light
    DescriptorHandle<Texture2D<float2>> form, reach;
    DescriptorHandle<Texture2D<float4>> mood, noise, light;
    DescriptorHandle<Texture2D<float>> sent;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<WTexture2D<float4>> whole;
    DescriptorHandle<Texture2D<float4>> moved;  // of a frame in which a cloud grows
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kPerRow = 64u;  // groups in a row; bodies.cpp
static const float kSteps = 3.0;    // a step, in what is as small as one sees or as the noise goes
static const float kNothing = 1e9;  // cells: so wide that no head is seen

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
static const float kClose = 0.75;  // cells: how far one look toward a sun goes, for the billows' furrows; from there on `reach` has it
float3 sunsAt(Cloud c, CloudLamps* lamps, CloudShapes shapes, float3 p, float gone, float wide, bool close, float2 angle) {
    float3 sum = float3(0);
    [loop] for (uint s = 0u; s < c.suns; ++s) {
        const float3 cells = cloudWay(c, lamps->sunAt[s].xyz);
        const float metres = 1.0 / length(cells);  // a cell's, on that way
        const float3 way = cells * metres;
        float depth = 0.0;
        float3 from = p;
        if (close && c.billows != 0.0)
            depth = kClose * shapes.look(c, p + way * (0.5 * kClose), max(wide, kClose)).x * metres * c.thick, from += way * kClose;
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

// The light that a look shows as this colour; or about it, where none does. Some of it, more where too little of a colour
// comes out, and less where too much.
float3 lightShownAs(uint look, float3 shown) {
    if (look == 0u) return toLight(shown);
    float3 c = max(shown, 1e-4);
    [loop] for (uint k = 0u; k < 16u; ++k) c *= clamp(pow((shown + 1e-3) / (developed(look, toLight(c)) + 1e-3), 0.8), 0.25, 4.0);
    return toLight(c);
}
groupshared float3 gsPlain;  // `plain` as light

[shader("compute")]
[numthreads(8, 8, 1)]
void csWalkBodies(uint3 gid : SV_GroupID, uint3 tid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    WalkHead* h = g.head;
    const uint slot = g.first + gid.y * kPerRow + gid.x;
    if (i == 0u && h->behind != 1u && slot < h->walked) gsPlain = lightShownAs(h->behind >> 1u, h->plain);
    GroupMemoryBarrierWithGroupSync();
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
    const CloudShapes shapes = {g.one, g.form, g.mood, g.noise, g.linear, g.moved};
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
    float3 deep = float3(0);
    float behind = 0.0;  // of a cloud that is lit, what light's 1 stands for
    float before = 0.0;  // how thick it was at the last place, for a metre
    const bool alone = (met & (met - 1u)) == 0u;
    Cloud c = clouds[met != 0u ? firstbitlow(met) : 0u];
    [loop] for (uint step = 0u; step < 2048u && s < end && any(deep < 5.0); ++step) {
        const bool inner = gone > 4.6;
        const float foot = h->perspective != 0u ? h->wide * s : h->wide;
        // How thick it is here, of all clouds together; how far that stays so; and the step that tells what one sees apart.
        float now = 0.0, on = 1e30, stride = 1e30;
        for (uint todo = met; todo != 0u; todo &= todo - 1u) {
            if (!alone) c = clouds[firstbitlow(todo)];
            const float cell = 1.0 / length(cloudWay(c, sight.way));  // how far a cell is, along the view
            const float2 there = shapes.look(c, cloudPlace(c, sight.from + s * sight.way), inner ? kNothing : foot / cell);
            stride = min(stride, inner ? max(foot, 1.4 * cell) : cell * (c.billows != 0.0 ? min(kSteps * max(foot / cell, kFine / c.billows), 1.0) : 1.0));
            on = min(on, there.y * cell), now += c.thick * there.x;
        }
        if (!(now > 0.0) && !(before > 0.0)) {
            s += max(on, stride), gap = true;
            continue;
        }
        const float ahead = now > 0.0 ? max(stride, min(on, 1.0 / (now * sight.metres))) : stride;
        if (s <= first) {  // it is there from the start: the eye is in it
            gap = false, begun = true, before = now, last = s, s += ahead;
            continue;
        }
        // From the last place to this one it grows or falls evenly; its light is that of the middle between them.
        const float from = gap ? s - stride : last, metres = (s - from) * sight.metres, depth = 0.5 * (now + before) * metres;
        if (!begun) walk.begin(max(from, 0.0)), begun = true;
        else if (gap) walk.met(from, grown);
        float whole = 0.0;
        float3 light = float3(0), lose = float3(0);
        for (uint todo = met; todo != 0u; todo &= todo - 1u) {
            if (!alone) c = clouds[firstbitlow(todo)];
            const float3 p = cloudPlace(c, sight.from + 0.5 * (from + s) * sight.way);
            const float wide = inner ? kNothing : foot * length(cloudWay(c, sight.way));
            float part = 1.0;
            if (!alone) {
                const float2 there = shapes.look(c, p, wide);
                if (there.y > 1.0 && there.x == 0.0) continue;
                part = c.thick * (there.x + 1e-12 / pow(1e-2 + there.y, 4.0));  // where none is, the nearest's
            }
            whole += part;
            if (c.level == 0.0) {
                light += part * exp(-gone) * (depth < 1e-3 ? 1.0 - 0.5 * depth : (1.0 - exp(-depth)) / depth) * c.colour, lose += part;
                continue;
            }
            const float3 k = cloudTaken(c), share = depth * k;
            const float3 on1 = select(share < 1e-3, 1.0 - 0.5 * share, (1.0 - exp(-share)) / max(share, 1e-20));
            light += part * c.level * (sunsAt(c, lamps, shapes, p, gone + 0.5 * depth, wide, !inner, angle)
                                       + exp(-deep) * on1 * c.colour * ((1.0 - kThrown) / (4.0 * 3.14159265)) * thrownAt(c, p));
            lose += part * k, behind = c.level;
        }
        if (whole > 0.0) grown.rgb += depth / whole * light, deep += depth / whole * lose;
        gone += depth, grown.a = 1.0 - exp(-gone);
        walk.met(s, grown);
        gap = false, before = now, last = s, s += ahead;
    }
    // Of what is behind it a part is thrown forward, and so still comes nearly from there: that is why a cloud's edge is soft.
    const float3 through = behind > 0.0 ? max(exp(-deep) - exp(-gone), 0.0) * (h->behind == 1u ? behind * lamps->sky(toward) : gsPlain) * lamps->around(toward) : float3(0);
    if (any(through > 0.0) && grown.a > 0.0)
        [ForceUnroll] for (int k = 0; k < 10; ++k) walk.place[k].grown.rgb += through * (walk.place[k].grown.a / grown.a);
    [ForceUnroll] for (int k = 0; k < 10; ++k) walk.place[k].grown *= h->shown;
    g.whole.Store(texel, walk.end(h->range, g.places + bodyRecords(h->tiles) + (slot * (BODY_SIDE * BODY_SIDE) + tid.y * BODY_SIDE + tid.x) * BODY_RECORD));
}
