// What a body of strands makes of light from each of kWays ways: a light of 1 from there goes round in it, from strand to strand, until no more comes of it
// (strands.h.slang's Answer). For many ways at once.
//
// At each cell the light that has come round is held as strands leave it: thrown about a strand it keeps the angle to it at which it came, so it lies about a cone
// round the cell's strands; how much, the mean of its ways, and the mean square of their part along the strands. A round asks, from each cell, 32 ways about that
// cone what the strands there send back of the light that they have. It is found in the coarsest cells first, where a round goes far. Finer cells begin with that
// light and with the ways that it comes, and ask again, round after round, only what is near them: what lies beyond is asked once, of the coarser cells.
import palladion.gpu.push;
#include "make.h.slang"
struct Push {
    Ask* ask;
    BodyHead* head;
    uint* look;
    [MayBeNull] Counts* counts;
    [MayBeNull] uint* list;              // the level's active cells
    [MayBeNull] Aim* aims;               // [way in the batch * room + cell]
    [MayBeNull] Answer* answers;
    uint first;                          // cell of this dispatch
    uint which;                          // the level, the batch's first way and that of the next coarser level's batch, 8 bits each
    uint room;                           // aims' stride
    float fast, on;                      // see hasten
    uint pad;
    DescriptorHandle<Texture2D<float4>> cells, held, held1, held2;  // of this level, and those of levels 1 and 2 when done
    DescriptorHandle<RWTexture2D<float4>> to;
    DescriptorHandle<SamplerState> smooth;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static uint sLevel = g.which & 255u, sBatch = g.which >> 8 & 255u, sCoarser = g.which >> 16 & 255u;

// The light at a level: volumes of two for each way of a batch. LIGHT: what has come round, and what of the light itself arrives. WAYS: their mean, and the
// mean square of their part along the strands.
static const uint kBatches[kLevels] = { 8u, 16u, kWays };  // how many ways of light a level's picture has (body.cpp)
static const uint HELD_LIGHT = 0u, HELD_WAYS = 1u;
uint2 heldTexel(uint3 cell, uint way, uint which, uint level) {
    const uint side = sideOf(level);
    return uint2(cell.z % kSlices, cell.z / kSlices) * side + cell.xy + uint2(0u, (2u * way + which) * (kVolume.y >> (2u * level)));
}
struct Held { float4 light, ways; };
Held heldAt(DescriptorHandle<Texture2D<float4>> t, float3 at, uint way, uint level) {
    const float side = float(sideOf(level));
    at = clamp(at / float(1u << level), 0.5, side - 0.5);
    const float2 perTexel = 1.0 / float2(uint2(kVolume.x >> level, 2u * kBatches[level] * (kVolume.y >> (2u * level))));
    const float z = at.z - 0.5, low = min(floor(z), side - 2.0);
    const uint k = uint(low);
    const float2 a = (float2(heldTexel(uint3(0u, 0u, k), way, HELD_LIGHT, level)) + at.xy) * perTexel, b = (float2(heldTexel(uint3(0u, 0u, k + 1u), way, HELD_LIGHT, level)) + at.xy) * perTexel;
    const float2 next = float2(0.0, float(kVolume.y >> (2u * level)) * perTexel.y);
    const Held o = { lerp(t.SampleLevel(g.smooth, a, 0.0), t.SampleLevel(g.smooth, b, 0.0), z - low), lerp(t.SampleLevel(g.smooth, a + next, 0.0), t.SampleLevel(g.smooth, b + next, 0.0), z - low) };
    return o;
}

// The ways that a cell asks: about a cone round `t`, by a normal over the sine to it, cut at -1 and 1. And what came from beyond kNearSteps cells, of those.
static const uint kAsked = 32u;
static const float2 kReach = float2(5.5, 13.5);            // from where on a way goes over the cells of level 1 and 2
static const uint kNearSteps[2] = { 6u, 7u };              // what a level asks by itself: 6 cells and 14
// What of the light itself arrives, as far as the ways that a level asks tell of it: what they find in its way is what sends it on.
float arrives(BodyOf b, float3 at, float3 to, float from, uint level) { return through(b, at, to, from, 1e6, level, kReach); }
struct Aim { uint middle, a, b, c, d; };  // the normal's middle and variance; what came: its colour, its ways and their square times how much it was, as halves
uint twoOf(float a, float b) { return f2h(a) | f2h(b) << 16; }
static const float3 kLuma = float3(0.2627, 0.6780, 0.0593);
struct Came { float3 much; float4 ways; };
struct Cone { float middle, wide; };
struct Way { float3 d; float over; };     // `over`: the solid angle that it stands for
Way askedWay(Cone c, float3x3 ax, uint k) {  // a spiral: each at a height and a turn of its own
    const float low = -1.0 - c.middle, high = 1.0 - c.middle, r = rsqrt(c.wide) * 0.70710678;
    const float e0 = erf1(low * r), e1 = erf1(high * r), u = lerp(e0, e1, (float(k) + 0.5) / float(kAsked));
    const float s = clamp(c.middle + unerf(u) / r, -0.999, 0.999), across = sqrt(1.0 - s * s), a = 2.0 * kStrandPi * frac(0.61803399 * float(k) + 0.25);
    const float density = exp(-0.5 * (s - c.middle) * (s - c.middle) / c.wide) * rsqrt(c.wide) * 0.39894228 * 2.0 / max(e1 - e0, 1e-6);
    const Way o = { ax[0] * (across * cos(a)) + ax[1] * (across * sin(a)) + ax[2] * s, 2.0 * kStrandPi / density / float(kAsked) };
    return o;
}
// For light from `to`: as wide as the widest of what one strand makes of it, for a narrower one leaves some of the light out; or as wide as what is held here.
Cone coneOf(Strand look, float3 to, float3 t, float coherent, float4 light, float4 ways) {
    Cone c = { clamp(dot(to, t), -0.95, 0.95), min(4.0 * look.along.x + 2.0 * (1.0 - coherent) + 0.01, 4.0) };
    if (light.y > 0.0) {
        const float m = dot(ways.xyz, t);
        c.middle = clamp(m, -0.95, 0.95), c.wide = clamp(uncut(clamp(ways.w - m * m, 0.0, 0.3333)), c.wide, 8.0);
    }
    return c;
}

// What is sent back towards -d by the strands of `y`, of the light held there and of the light itself.
float3 sentBack(BodyOf b, Strand look, Cell y, float3 colour, float3 tips, float3 d, float3 to, float3 guess, Held h) {
    float one;
    const float3 ty = mainWay(y, guess, 3u, one), v = -d;
    const float stray = 0.5 * (1.0 - one);  // the variance of its strands' ways, to each side
    const float sv = dot(v, ty), cv = sqrt(max(1.0 - sv * sv, 1e-3));
    const float3 side = (v - ty * sv) / cv, loss = strandLoss(look, colour);
    const Turns row = rowAt(b, cv);
    const float leans = clamp(dot(tips, ty), -1.0, 1.0), sl = dot(to, ty);
    const float3 off = v + to - ty * (sv + sl);
    const Parts4 own = partsOf(row, loss, dot(side, to - ty * sl) * rsqrt(max(1.0 - sl * sl, 1e-3)), 1.0);
    const float4 m = strandAlong(seenAs(look, sv, leans, stray * dot(off, off) / max(cv * cv, 0.05)), sl);
    float3 sends = (own.of[0] * m[0] + own.of[1] * m[1] + own.of[2] * m[2] + own.of[3] * m[3]) * h.light.w;
    const float mean = dot(h.ways.xyz, ty);
    const Lobe lobe = lobeOf(mean, h.ways.w);
    const Parts4 held = partsOf(row, loss, side, (h.ways.xyz - ty * mean) * rsqrt(max(1.0 - h.ways.w, 0.05)));
    const float4 n = strandAlong(seenAs(look, sv, leans, lobe.wide + stray), lobe.middle);
    sends += (held.of[0] * n[0] + held.of[1] * n[1] + held.of[2] * n[2] + held.of[3] * n[3]) * h.light.rgb;
    return sends / (2.0 * kStrandPi);
}
struct March { float3 got; float dark; float at; };
// A step along `d`, among the cells `way`, over the cells of a level, whose light is `t`'s.
void goOn(inout March m, BodyOf b, Strand look, float3 p, float3 d, Going way_, float3 to, float3 guess, float end, uint level, DescriptorHandle<Texture2D<float4>> t, uint way) {
    const float now = min(float(1u << level), end - m.at);
    const float3 q = p + way_.on * (m.at + 0.5 * now);
    const Cell y = cellAt(b, q, level);
    const float cover = covers(y, d) / way_.many, all = cover + y.solid;
    if (all > 1e-5) {
        // The light is read where the way is stopped on the mean in this step: near its beginning where they are dense, or light would go a cell in a round where
        // it truly goes a hair's breadth.
        const float thick = all * now, lost = exp(-thick);
        const float mean = thick > 0.01 ? 1.0 / thick - lost / (1.0 - lost) : 0.5;
        const float3 met = p + way_.on * (m.at + mean * now);
        const float weight = exp(-m.dark) * (1.0 - lost) / all;
        if (cover > 1e-5) {
            const float by = 1.0 / max(y.all, 1e-9);
            m.got += sentBack(b, look, y, cellsAt(b, q, CELLS_COLOR, level).xyz * by, cellsAt(b, q, CELLS_TIPS, level).xyz * by, d, to, guess, heldAt(t, met, way, level)) * (weight * cover);
        }
        if (y.solid > 0.01) {  // matte, by the light over its face
            const float3 f = cellsAt(b, q, CELLS_FACES, level).xyz, n = f * rsqrt(max(dot(f, f), 1e-12));
            // That is known a cell over it, and the strands which stand there are still in the way of the light itself.
            const float side = float(1u << level), faces = dot(n, to);
            const Held h = heldAt(t, met + goingOf(b.per, n + 1e-9).on * side, way, level);
            const float3 falls = h.light.w * max(faces, 0.0) * exp(-covers(y, to) / goingOf(b.per, to).many * side / max(faces, 0.25)) + h.light.rgb * max(0.25 + 0.5 * dot(h.ways.xyz, n), 0.0);
            m.got += cellsAt(b, q, CELLS_SKIN, level).rgb / y.solid * falls * (weight * y.solid / kStrandPi);
        }
        m.dark += thick;
    }
    m.at += now;
}
void take(inout Came c, float3 got, Way w, float3 t) {
    const float3 in = got * w.over;
    const float s = dot(w.d, t);
    c.much += in, c.ways += dot(in, kLuma) * float4(w.d, s * s);
}

// One cell and one way of the light.
struct Asker {
    BodyOf b;
    Strand look;
    uint3 cell;
    uint way, index;                     // of the batch; of `aims`
    float3 at, to, t;
    float coherent;
};
bool asked(uint i) { return i < g.counts->cells[sLevel]; }
Asker askerOf(uint i, uint way) {
    Asker a;
    a.b = bodyOf(g.head, g.look, g.cells, g.smooth);
    a.look = strandOf(g.ask->roughness, g.ask->tilt, g.ask->specular);
    a.cell = cellOf(g.list[i]), a.way = way, a.index = way * g.room + i;
    a.at = askedAt(a.b, a.cell, sLevel), a.to = wayOf(sBatch + way, kWays);
    a.t = mainWay(cellAt(a.b, a.at, sLevel), kGuess, 8u, a.coherent);
    return a;
}
Held heldHere(Asker a) {
    const Held h = { g.held.Load(int3(heldTexel(a.cell, a.way, HELD_LIGHT, sLevel), 0)), g.held.Load(int3(heldTexel(a.cell, a.way, HELD_WAYS, sLevel), 0)) };
    return h;
}
void hold(Asker a, float4 light, float4 ways) { g.to[heldTexel(a.cell, a.way, HELD_LIGHT, sLevel)] = light, g.to[heldTexel(a.cell, a.way, HELD_WAYS, sLevel)] = ways; }

// What a round leaves, further on than it says: each round takes a part of what is still wrong, and how the last two went tells where they go (Chebyshev's way for
// a sum whose terms fall by a known factor at the least). `to` still has the light of the round before the last.
void hasten(Asker a, Held h, Came c) {
    float3 much = h.light.rgb;
    float4 ways = h.ways * dot(much, kLuma);
    much += g.on * (c.much - much), ways += g.on * (c.ways - ways);
    if (g.fast != 1.0) {
        const float3 last = g.to[heldTexel(a.cell, a.way, HELD_LIGHT, sLevel)].rgb;
        const float4 lastWays = g.to[heldTexel(a.cell, a.way, HELD_WAYS, sLevel)] * dot(last, kLuma);
        much = last + g.fast * (much - last), ways = lastWays + g.fast * (ways - lastWays);
    }
    much = max(much, 0.0);
    ways /= max(dot(much, kLuma), 1e-20);
    ways.w = saturate(ways.w), ways.xyz *= min(rsqrt(max(dot(ways.xyz, ways.xyz), 1e-12)), 1.0);
    hold(a, float4(much, h.light.w), ways);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csClear(uint3 t : SV_DispatchThreadID) { g.to[t.xy] = 0.0; }
// What of the light itself arrives.
[shader("compute")]
[numthreads(64, 1, 1)]
void csFirst(uint3 t3 : SV_DispatchThreadID) {
    if (!asked(t3.x + g.first)) return;
    const Asker a = askerOf(t3.x + g.first, t3.y);
    hold(a, float4(0.0, 0.0, 0.0, arrives(a.b, a.at, a.to, 0.0, sLevel)), 0.0);
}
// And what the coarser cells next to these have, to begin with.
[shader("compute")]
[numthreads(64, 1, 1)]
void csBegin(uint3 t3 : SV_DispatchThreadID) {
    if (!asked(t3.x + g.first)) return;
    const Asker a = askerOf(t3.x + g.first, t3.y);
    const uint way = sBatch + a.way;
    const Held h = heldAt(g.held1, a.at, way - sCoarser, sLevel + 1u);
    hold(a, float4(h.light.rgb, arrives(a.b, a.at, a.to, 0.0, sLevel)), h.ways);
}
// A round in the coarsest cells.
[shader("compute")]
[numthreads(64, 1, 1)]
void csWhole(uint3 t3 : SV_DispatchThreadID) {
    if (!asked(t3.x + g.first)) return;
    const Asker a = askerOf(t3.x + g.first, t3.y);
    const Held h = heldHere(a);
    const Cone cone = coneOf(a.look, a.to, a.t, a.coherent, h.light, h.ways);
    const float3x3 ax = axesOf(a.t);
    Came c = (Came)0;
    [loop] for (uint k = 0; k < kAsked; ++k) {
        const Way w = askedWay(cone, ax, k);
        const Going way = goingOf(a.b.per, w.d);
        const float end = leaves(a.b, a.at, way.on);
        March m = (March)0;
        [loop] for (uint j = 0; j < 40u && m.at < end && m.dark < 9.0; ++j) goOn(m, a.b, a.look, a.at, w.d, way, a.to, a.t, end, sLevel, g.held, a.way);
        take(c, m.got, w, a.t);
    }
    hasten(a, h, c);
}
// Once for a level: the ways to ask, by the light that it begins with, and what comes of them from beyond the near steps.
[shader("compute")]
[numthreads(64, 1, 1)]
void csFar(uint3 t3 : SV_DispatchThreadID) {
    if (!asked(t3.x + g.first)) return;
    const Asker a = askerOf(t3.x + g.first, t3.y);
    const Held h = heldHere(a);
    const Cone cone = coneOf(a.look, a.to, a.t, a.coherent, h.light, h.ways);
    const float3x3 ax = axesOf(a.t);
    const uint way = sBatch + a.way;
    const float side = float(1u << sLevel), from = float(kNearSteps[sLevel]) * side;
    Came c = (Came)0;
    [loop] for (uint k = 0; k < kAsked; ++k) {
        const Way w = askedWay(cone, ax, k);
        const Going going = goingOf(a.b.per, w.d);
        const float end = leaves(a.b, a.at, going.on);
        if (end <= from) continue;
        March m = (March)0;
        [loop] for (uint i = 0; i < kNearSteps[sLevel] && m.dark < 9.0; ++i) {
            const Cell y = cellAt(a.b, a.at + going.on * (m.at + 0.5 * side), sLevel);
            m.dark += (covers(y, w.d) / going.many + y.solid) * side, m.at += side;
        }
        m.at = from;
        [loop] for (uint j = 0; j < 44u && m.at < end && m.dark < 9.0; ++j) {
            const bool next = sLevel == 0u && m.at < kReach.y;
            if (next) goOn(m, a.b, a.look, a.at, w.d, going, a.to, a.t, end, 1u, g.held1, way - sCoarser);
            else goOn(m, a.b, a.look, a.at, w.d, going, a.to, a.t, end, 2u, g.held2, way);
        }
        take(c, m.got, w, a.t);
    }
    const Aim o = { twoOf(cone.middle, cone.wide), twoOf(c.much.x, c.much.y), twoOf(c.much.z, c.ways.x), twoOf(c.ways.y, c.ways.z), twoOf(c.ways.w, 0.0) };
    g.aims[a.index] = o;
}
// A round of what is near.
[shader("compute")]
[numthreads(64, 1, 1)]
void csRound(uint3 t3 : SV_DispatchThreadID) {
    if (!asked(t3.x + g.first)) return;
    const Asker a = askerOf(t3.x + g.first, t3.y);
    const Aim aim = g.aims[a.index];
    const float2 of = unpackHalf2(aim.middle), y = unpackHalf2(aim.b), z = unpackHalf2(aim.c);
    const Cone cone = { of.x, of.y };
    const float3x3 ax = axesOf(a.t);
    Came c = { float3(unpackHalf2(aim.a), y.x), float4(y.y, z, unpackHalf2(aim.d).x) };
    [loop] for (uint k = 0; k < kAsked; ++k) {
        const Way w = askedWay(cone, ax, k);
        const Going way = goingOf(a.b.per, w.d);
        const float end = leaves(a.b, a.at, way.on);
        March m = (March)0;
        [loop] for (uint j = 0; j < kNearSteps[sLevel] && m.at < end && m.dark < 9.0; ++j) goOn(m, a.b, a.look, a.at, w.d, way, a.to, a.t, end, sLevel, g.held, a.way);
        take(c, m.got, w, a.t);
    }
    hasten(a, heldHere(a), c);
}
// What is kept of it.
[shader("compute")]
[numthreads(64, 1, 1)]
void csKeep(uint3 t3 : SV_DispatchThreadID) {
    const uint i = t3.x + g.first;
    if (!asked(i)) return;
    const Asker a = askerOf(i, t3.y);
    const Held h = heldHere(a);
    g.answers[i * kWays + sBatch + a.way] = answerOf(h.light.rgb, h.ways, float2(h.light.w, arrives(a.b, a.at, a.to, kNear, 0u)));
}
