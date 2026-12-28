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
    float shown;                 // how much of all this there is to see
    uint metAt;                  // words from here, to where each tile's clouds begin among those of all, which follow
    uint castsAt, othersAt;      // to the clouds that stand in others' light, and to which of them stand in whose
    uint pad0;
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
static const float kGasStep = 1.5;  // cells of a gas: its edges are two wide or more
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

// Those of a tile's clouds, the nearest first, whose grids a line of sight is in from the place `from` on, up to where that stays
// so. The first 128 of a tile have a bit each; it seldom has more, and of those behind them each is asked again, whenever they are.
static const uint kBits = 128u;
struct Within { uint4 which; bool more; float from, until; };
bool crosses(Cloud* c, Sight sight, out float2 at) {
    const float4 own[3] = {c->own[0], c->own[1], c->own[2]}, from = float4(sight.from, 1.0);
    const float3 p = float3(dot(own[0], from), dot(own[1], from), dot(own[2], from)), way = float3(dot(own[0].xyz, sight.way), dot(own[1].xyz, sight.way), dot(own[2].xyz, sight.way));
    const float3 d = select(abs(way) < 1e-20, 1e-20, way), a = -p / d, b = (float3(c->cells) - p) / d, lo = min(a, b), hi = max(a, b);
    at = float2(max(max(lo.x, max(lo.y, lo.z)), 0.0), min(hi.x, min(hi.y, hi.z)));
    return at.x < at.y;
}
struct Clouds {
    Cloud* all;
    uint* list;
    uint count;
    Within within(Sight sight, float s) {
        Within o;
        o.which = uint4(0u), o.more = false, o.from = s, o.until = 1e30;
        [loop] for (uint k = 0u; k < count; ++k) {
            float2 at;
            if (!crosses(all + list[k], sight, at) || s >= at.y) continue;
            o.until = min(o.until, s < at.x ? at.x : at.y);
            if (s < at.x) continue;
            if (k < kBits) o.which[k / 32u] |= 1u << (k % 32u);
            else o.more = true;
        }
        return o;
    }
};
bool none(Within w) { return all(w.which == 0u) && !w.more; }
bool single(Within w) { const uint4 n = countbits(w.which); return n.x + n.y + n.z + n.w == 1u && !w.more; }
// One after the other of these.
struct Each {
    uint4 left;
    uint k;
    static Each of(Within w) { return {w.which, w.more ? kBits : ~0u}; }
    [mutating] bool next(Clouds clouds, Sight sight, Within w, out uint i) {
        i = 0u;
        const uint words = min((clouds.count + 31u) / 32u, 4u);
        for (uint n = 0u; n < words; ++n) {
            if (left[n] == 0u) continue;
            i = 32u * n + firstbitlow(left[n]), left[n] &= left[n] - 1u;
            return true;
        }
        [loop] while (k < clouds.count) {
            float2 at;
            i = k++;
            if (crosses(clouds.all + clouds.list[i], sight, at) && w.from >= at.x && w.from < at.y) return true;
        }
        return false;
    }
};

// Light in a cloud: what a droplet at the place p of its grid sends toward the eye, for each optical depth there, `gone` of which
// lie before it.
static const float kClose = 0.75;  // cells: how far one look toward a sun goes, for the billows' furrows; from there on `reach` has it
float3 sunsAt(Cloud c, CloudLamps* lamps, CloudShapes shapes, float3 p, float gone, float2 others, float wide, bool close, float2 angle) {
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
        const float all = depth + lerp(v.x, v.y, t) + gone + others[s];
        sum += lamps->sunLight[s].rgb * exp(-kThrown * all * (1.0 - c.colour)) * g.sent.SampleLevel(g.linear, float2(angle[s], cloudSentAt(0.0, all).y), 0.0);
    }
    return sum * c.colour;
}
float3 thrownAt(Cloud c, CloudLamps* lamps, float3 p, float2 others) {  // the light there that has been thrown about
    float t;
    float2 next;
    const float2 at = lightGrid(c).place(lightPlace(c, p), t, next);
    const float4 v = lerp(g.light.SampleLevel(g.linear, at * g.lit, 0.0), g.light.SampleLevel(g.linear, next * g.lit, 0.0), t);
    if (c.others == 0u) return v.rgb;
    // The suns' part of it goes where others stand in their way, and has their colour.
    const float3 one = leavesOut(c, 0u) ? float3(0) : lamps->sunLight[0].rgb, two = c.suns < 2u || leavesOut(c, 1u) ? float3(0) : lamps->sunLight[1].rgb;
    const float all = dot(one + two, float3(1.0 / 3.0));
    return max(v.rgb - v.a / max(all, 1e-20) * (one * (1.0 - others.x) + two * (1.0 - others.y)), 0.0);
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
    const CloudShapes shapes = {g.one, g.form, g.mood, g.noise, g.linear, g.moved};
    Cloud* clouds = (Cloud*)((uint*)h + h->cloudsAt);
    CloudLamps* lamps = (CloudLamps*)(clouds + h->clouds);
    const float3 toward = sight.way / sight.metres;
    const float2 angle = float2(cloudSentAt(dot(toward, lamps->sunAt[0].xyz), 0.0).x, cloudSentAt(dot(toward, lamps->sunAt[1].xyz), 0.0).x);

    // Where it goes through the grids. A sky has hundreds of clouds and a place is in few of them, so only those are looked at.
    uint* met = (uint*)h + h->metAt;
    const Clouds mist = {clouds, met + h->walked + 1u + met[slot], met[slot + 1u] - met[slot]};
    CloudCast* casts = (CloudCast*)((uint*)h + h->castsAt);
    uint* others = (uint*)h + h->othersAt;
    Within here = mist.within(sight, -1.0);
    float s = here.until;
    here = mist.within(sight, s);
    const float3 round = lamps->round(toward);
    float3 sent = float3(0);  // the light so far of the clouds' own
    float4 grown = float4(0);
    BodyWalk<10> walk;
    walk.begin(s);
    const float first = s;
    bool begun = false, gap = true;
    // The optical depth so far, all of it; and what light takes for it that has been thrown about, which goes deeper.
    float gone = 0.0, last = 0.0;
    float3 deep = float3(0);
    float level = 0.0;   // of a cloud that is lit, what light's 1 stands for
    float before = 0.0;  // how thick it was at the last place, for a metre
    uint held = ~0u, k = 0u;
    Cloud c = clouds[0];
    [loop] for (uint step = 0u; step < 2048u && s < 1e30 && any(deep < 5.0); ++step) {
        if (none(here)) {  // between two of them
            s = here.until, gap = true, before = 0.0;
            if (s < 1e30) here = mist.within(sight, s);
            continue;
        }
        const bool inner = gone > 4.6;
        const float foot = h->perspective != 0u ? h->wide * s : h->wide;
        // How thick it is here, of all clouds together; how far that stays so; and the step that tells what one sees apart.
        float now = 0.0, on = 1e30, stride = 1e30;
        [loop] for (Each each = Each::of(here); each.next(mist, sight, here, k);) {
            if (held != k) held = k, c = clouds[mist.list[k]];
            const float cell = 1.0 / length(cloudWay(c, sight.way));  // how far a cell is, along the view
            const float2 there = shapes.look(c, cloudPlace(c, sight.from + s * sight.way), inner ? kNothing : foot / cell);
            const float cells = kGas && (c.moods & 4u) != 0u ? kGasStep : 1.0;
            stride = min(stride, inner ? max(foot, 1.4 * cells * cell) : cells * cell * (c.billows != 0.0 ? min(kSteps * max(foot / cell, kFine / c.billows), 1.0) : 1.0));
            on = min(on, there.y * cell), now += c.thick * there.x;
        }
        const bool ends = s >= here.until;  // where one begins or ends there is nothing of it yet, so this place is still that of those before
        if (!(now > 0.0) && !(before > 0.0)) {
            gap = true;
            if (ends) here = mist.within(sight, s);  // and the same place once more: how far one may go from here on the next ones say too
            else s = min(s + max(on, stride), here.until);
            continue;
        }
        const float ahead = now > 0.0 ? max(stride, min(on, 1.0 / (now * sight.metres))) : stride;
        if (s <= first) {  // it is there from the start: the eye is in it
            gap = false, begun = true, before = now, last = s, s = min(s + ahead, here.until);
            continue;
        }
        if (!gap && s == last) {
            before = now, s = min(s + ahead, here.until);
            continue;
        }
        // From the last place to this one it grows or falls evenly; its light is that of the middle between them.
        const float from = gap ? s - stride : last, metres = (s - from) * sight.metres, depth = 0.5 * (now + before) * metres;
        if (!begun) walk.begin(max(from, 0.0)), begun = true;
        else if (gap) walk.met(from, grown);
        float whole = 0.0;
        float3 light = float3(0), lose = float3(0);
        const bool alone = single(here);
        const float3 middle = sight.from + 0.5 * (from + s) * sight.way;
        [loop] for (Each each = Each::of(here); each.next(mist, sight, here, k);) {
            if (held != k) held = k, c = clouds[mist.list[k]];
            const float3 p = cloudPlace(c, middle);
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
            CloudShade shade = {float2(0.0), float2(1.0)};
            if (c.others != 0u) shade = cloudOthers(g.light, g.linear, g.lit, casts, others + c.othersAt, c.others, middle);
            light += part * c.level * (sunsAt(c, lamps, shapes, p, gone + 0.5 * depth, shade.depth, wide, !inner, angle)
                                       + exp(-deep) * on1 * c.colour * ((1.0 - kThrown) / (4.0 * 3.14159265)) * thrownAt(c, lamps, p, shade.soft));
            lose += part * k, level = c.level;
        }
        if (whole > 0.0) sent += depth / whole * light, deep += depth / whole * lose;
        gone += depth;
        // Of what is behind a part is thrown forward here, once or often, and comes on all the same: that is why a cloud's edge is soft.
        // Thrown once or twice it is still that of about there, whatever that is, and so hides nothing; often, that of all round it.
        const float3 thrown = max(exp(-deep) - exp(-gone), 0.0);
        const float near = 1.0 / (1.0 + 0.5 * gone);
        grown = float4(sent + (1.0 - near) * level * thrown * round, 1.0 - exp(-gone) - near * dot(thrown, float3(0.2126, 0.7152, 0.0722)));
        walk.met(s, grown);
        gap = false, before = now, last = s;
        if (ends) here = mist.within(sight, s);
        else s = min(s + ahead, here.until);
    }
    [ForceUnroll] for (int k = 0; k < 10; ++k) walk.place[k].grown *= h->shown;
    g.whole.Store(texel, walk.end(h->range, g.places + bodyRecords(h->tiles) + (slot * (BODY_SIDE * BODY_SIDE) + tid.y * BODY_SIDE + tid.x) * BODY_RECORD));
}
