// The forms of a frame's clouds (cloud.slang), from the balls that they are made of: a dispatch for each cloud, a group for each
// block of 8 x 8 x 8 cells, which first finds the balls that say anything about it.
//
// The surface is the balls' common one with heads on it (cloudGrow), the largest a lump wide, on those others half as wide, and
// so on down to twice a billow, from where the walk goes on; lower at its base and where it has stopped growing, which noise
// says, larger still, and more often low on it and in the wind's lee; and cut at one height, a little ragged, with a round rim.
#include "cloud.slang"

struct Ball {
    float3 at; float radius;  // in cells
    float flat;               // its height to its width
    float lumps;              // how much lumps move its surface
    float torn, thin;         // as cloud.slang's mood
    float sheet;              // 1: lumps are drawn out along the wind
    float3 moved;             // of a cloud that grows: how far it is from its place in the full-grown one
};
struct Form {
    uint3 cells; uint perRow;
    uint2 at; uint count;
    float blend;              // over how many cells the surfaces of balls that meet run into each other; 0: a cloud of soft balls
    float3 low; float lump;   // where the grid begins in the cloud's own space; the largest lumps, 0: none. All in cells.
    float3 seed; float billow;
    float2 wind;
    float floor, high;        // where all of it ends below, and how high it is from there
    float torn;               // how much of what has stopped growing is
    uint based; uint pad0, pad1;  // whether it ends below as clouds do
};
struct Cell { float form; uint mood; };
struct Push {
    Form* head;
    Ball* balls;
    DescriptorHandle<Texture2D<float4>> noise;
    DescriptorHandle<SamplerState> linear;
    DescriptorHandle<WTexture2D<float2>> form;
    DescriptorHandle<WTexture2D<float4>> mood, moved;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

static const float kNear = 0.3, kRise = 0.5, kTear = 1.3;  // over what part of a lump balls share a place; of a head's height, where the surface was; and how deep it is torn, in lumps
static const float kFan = 10.0;    // in lumps: how far against the wind the place is from which a sheet's streaks spread
static const float kFeet = 0.35, kSags = 0.6;  // in lumps: how uneven its base is, over about one of them and over several
// Rising air turns to mist at the base and gets thicker from there on, so that one sees into a cloud from below: over what share of its
// height, and how much of it there is at the base.
static const float kThickens = 0.3, kFirstMist = 0.1;
static const float kStands = 1.5;  // a head of its whole height stands on what is so wide for its size
static const uint kBlock = 8u, kCells = kBlock * kBlock * kBlock, kMost = 1024u;
static const uint kThreads = 256u;  // each with two of the cells: a Mac gives a kernel of so many registers no group of 512
// A block takes so many balls at a time, those of them that say anything of it in their order: so all of them count, however many,
// and what they add up to is the same each time it is made.
groupshared uint gsAsked[kMost / 32u];
groupshared uint gsList[kMost], gsCount;
static const uint kMade = kBlock * kBlock * (kBlock + 1u);  // one slice more, which the last one stands beside
groupshared Cell gsMade[kMade];
groupshared uint gsLeast;  // of a distance and kShift, as a float's bits, which are in order above 0
static const float kShift = 4096.0;

// What the balls say of a place: how far it is to the nearest, and to their common surface, which is round where they meet;
// and what those near there are like. All that changes slowly, so it is asked for at every other corner of the cells.
struct Said { float3 out; float away, common, sheet; float2 lumpsTorn; float thin, wide, all; };  // out: from the surface, a unit long where all agree
static const uint kAcross = 5u, kSaid = kAcross * kAcross * (kAcross + 1u);
groupshared Said gsSaid[kSaid];
// Of a cloud that grows, how far its balls have come there: a way that is made of all of theirs, evenly, for the lumps, which then
// go on without a break; and nearly that of the nearest alone for the billows, which would be drawn out between two that part.
struct Came { float3 lumps, billows; float sheet; float2 all; };
groupshared Came gsCame[kSaid];
Came mix(Came a, Came b, float t) { return {lerp(a.lumps, b.lumps, t), lerp(a.billows, b.billows, t), lerp(a.sheet, b.sheet, t), float2(0)}; }
Said mix(Said a, Said b, float t) {
    Said o;
    o.away = lerp(a.away, b.away, t), o.common = lerp(a.common, b.common, t), o.out = lerp(a.out, b.out, t), o.sheet = lerp(a.sheet, b.sheet, t);
    o.lumpsTorn = lerp(a.lumpsTorn, b.lumpsTorn, t), o.thin = lerp(a.thin, b.thin, t), o.wide = lerp(a.wide, b.wide, t), o.all = 0.0;
    return o;
}

float far(Ball b, float3 p, out float3 n) {  // about how far to its surface, and the way out of it
    float3 d = p - b.at;
    d.z /= b.flat;
    const float l = max(length(d), 1e-6);
    n = d / l, n.z /= b.flat;
    const float k = length(n);
    n /= k;
    return (l - b.radius) / k;
}
// No farther than to anything of a soft ball, and from place to place it changes by no more than they are apart.
float clear(Ball b, float3 p) { return (length((p - b.at) / float3(1.0, 1.0, b.flat)) - b.radius) * min(b.flat, 1.0); }
void add(inout Said o, Form h, float3 p, uint many, float width, float nearest) {
    [loop] for (uint n = 0u; n < many; ++n) {
        const Ball b = g.balls[gsList[n]];
        float3 out;
        const float d = far(b, p, out), mine = exp((nearest - d) / width);
        o.away = min(o.away, d), o.common += exp((nearest - d) / h.blend);
        o.all += mine, o.lumpsTorn += mine * float2(b.lumps, b.torn), o.thin += mine * b.thin, o.sheet += mine * b.sheet, o.wide += mine * b.radius, o.out += mine * out;
    }
}
Said said(Said o, Form h, float nearest) {  // of what they add up to
    const float k = 1.0 / max(o.all, 1e-30);
    o.lumpsTorn *= k, o.thin *= k, o.sheet *= k, o.wide *= k, o.out *= k, o.common = min(nearest - h.blend * log(max(o.common, 1e-30)), o.away);
    return o;
}
void add(inout Came o, float3 p, uint many, float width, float nearest) {
    [loop] for (uint n = 0u; n < many; ++n) {
        const Ball b = g.balls[gsList[n]];
        float3 out;
        const float mine = exp((nearest - far(b, p, out)) / width), own = mine * mine * mine * mine;
        o.lumps += mine * b.moved, o.billows += own * b.moved, o.all += float2(mine, own);
    }
}
// A cloud of soft balls, which fill each other up: here what they add up to, and `mood` how far the nearest is.
void add(inout Cell o, float3 p, uint many) {
    float away = asfloat(o.mood);
    [loop] for (uint n = 0u; n < many; ++n) {
        const Ball b = g.balls[gsList[n]];
        const float3 d = (p - b.at) / float3(1.0, 1.0, b.flat);
        const float left = saturate(1.0 - dot(d, d) / (b.radius * b.radius));
        o.form += b.thin * left * left, away = min(away, clear(b, p));
    }
    o.mood = asuint(away);
}
Cell soft(Cell o, Form h, float3 p) {
    const float sum = o.form * saturate(p.z + 0.5 - h.floor);  // of the cell that lies on its floor, what is above that
    return {sum > 0.0 ? min(sum, 1.0) : -max(asfloat(o.mood) - 1.0, 0.0) / kFree, 0xffff0000u};
}
// How far the pattern at a place of a sheet is moved, so that it is drawn out along the wind, and spreads as from one place against it.
float3 streaks(Form h, float3 at) {
    const float2 side = float2(-h.wind.y, h.wind.x);
    const float on = dot(at.xy, h.wind), down = max(on, 0.0);
    return float3(h.wind * (0.85 * on) + side * (dot(at.xy, side) * down / (down + kFan * h.lump)), 0.0);
}
Cell made(Form h, float3 p, Said o, float3 moved) {
    float under = -o.common, torn = o.lumpsTorn.y, base = p.z - h.floor;
    const float thin = saturate(o.thin) * (h.lump > 0.0 && h.based != 0u ? lerp(kFirstMist, 1.0, pow(saturate(base / (kThickens * h.high)), 2.0 / 3.0)) : 1.0);
    if (h.lump > 0.0) {
        if (under > -h.lump) {  // else no head comes as far
            const float tile = 0.25 / h.lump, high = saturate(base / h.high);
            const float3 at = p + h.low - moved, q = at * tile + h.seed;
            const float2 wide = cloudBillows(g.noise, g.linear, q * 0.21 + float3(0.3, 0.6, 0.1));
            float3 out = normalize(o.out);
            const float grows = saturate(1.5 * wide.x - 0.25 + 0.5 * (high - 0.5) + 0.3 * out.z - 0.2 * dot(out.xy, h.wind));
            torn = saturate(torn + h.torn * smoothstep(0.75, 0.15, grows) * lerp(1.0, 0.6, high) * (1.0 - o.sheet));
            float2 a = cloudBillows(g.noise, g.linear, q);
            const float3 shift = o.sheet > 0.01 ? streaks(h, at) : float3(0);
            if (o.sheet > 0.01) a = lerp(a, cloudBillows(g.noise, g.linear, (at - shift) * (1.6 * tile) + float3(0.4, 0.2, 0.9) + h.seed), o.sheet);
            const float much = o.lumpsTorn.x * lerp(1.0, 0.5, cloudBase(base / h.billow, out.z)) * lerp(0.7, 1.1, grows);
            const float3 drawn = float3(h.wind, 0.0) * sqrt(0.85 * o.sheet);
            float size = h.lump, heads = kHigh * much * cloudRound(torn);
            const float busy = kBusy * lerp(cloudBusy(g.noise, g.linear, at / h.billow + float(CLOUD_HEADS) * h.seed), 0.85, smoothstep(0.55, 0.95, grows));  // where it grows it boils
            // Heads wider than what they stand on would break it up.
            for (uint k = 0u; size > 1.5 * h.billow; ++k, size *= 0.5, heads *= kLower)
                cloudGrow(g.noise, g.linear, at - o.sheet * shift + h.seed * (size * float(CLOUD_HEADS)), under, out, size, heads * (k != 0u ? busy : 1.0) * min(kStands * o.wide / size, 1.0), kRise, 1.0, drawn, k);
            under += 0.5 * h.billow - a.y * cloudThreads(torn) * kTear * h.lump * much * min(o.wide / h.lump, 1.0);  // the walk's heads take away
            const float rim = 0.35 * h.lump;
            base = 1.4 * base + ((a.y - 0.5) * kFeet + (wide.y - 0.5) * kSags) * h.lump;
            const float meet = max(rim - abs(under - base), 0.0) / rim;
            under = min(under, base) - 0.25 * meet * meet * rim;
        }
    } else {
        under = min(under, base);
    }
    // At the grid's sides there is nothing, however high the heads stand: what lies past them is taken for the same.
    const float3 room = min(p, float3(h.cells) - p);
    under = min(under, min(room.x, min(room.y, room.z)) - 1.0);
    // Outside, a way that is safe to go: between two heads they are nearer than their tops are high.
    if (under <= 0.0) under = min(0.4 * under, -(o.away - 0.75 * h.lump - 1.0) / kFree);
    return {under / h.billow, uint(saturate(torn) * 65535.0 + 0.5) | uint(sqrt(thin) * 65535.0 + 0.5) << 16u};
}
Came cameAt(uint n, float3 f) {
    const uint up = kAcross * kAcross;
    return mix(mix(mix(gsCame[n], gsCame[n + 1u], f.x), mix(gsCame[n + kAcross], gsCame[n + kAcross + 1u], f.x), f.y),
               mix(mix(gsCame[n + up], gsCame[n + up + 1u], f.x), mix(gsCame[n + up + kAcross], gsCame[n + up + kAcross + 1u], f.x), f.y), f.z);
}
// kGrows: 1: of a cloud whose balls have come from somewhere.
void form<let kGrows : int>(uint3 group, uint i) {
    const Form h = *g.head;
    const uint3 base = group * kBlock;
    const bool hard = h.blend != 0.0;
    // The balls that any place of the block may ask for: of soft ones those that reach it, and those that may be the nearest where none
    // does; of others those not much farther than the nearest.
    const float3 middle = (float3(group) + 0.5) * float(kBlock);
    const float round = hard ? 8.3 : 6.8;  // from there to the farthest place that is asked for
    const float width = max(kNear * h.lump, h.blend);
    float3 out;
    if (i == 0u) gsLeast = asuint(1e30);
    GroupMemoryBarrierWithGroupSync();
    float least = 1e30;
    for (uint k = i; k < h.count; k += kThreads) least = min(least, hard ? far(g.balls[k], middle, out) : clear(g.balls[k], middle));
    if (least < 1e29) InterlockedMin(gsLeast, asuint(max(least + kShift, 0.0)));
    GroupMemoryBarrierWithGroupSync();
    const float nearest = asfloat(gsLeast) - kShift, most = hard ? nearest + 2.8 * round + 4.0 * width : max(nearest + 2.0 * round, round);
    // What they add up to at each place, from nothing on.
    const float3 corner = float3(base) + 2.0 * float3(uint3(i % kAcross, i / kAcross % kAcross, i / (kAcross * kAcross)));
    if (hard) {
        if (i < kSaid) {
            gsSaid[i] = {float3(0), 1e30, 0.0, 0.0, float2(0), 0.0, 0.0, 0.0};
            if (kGrows != 0) gsCame[i] = {float3(0), float3(0), 0.0, float2(0)};
        }
    } else {
        for (uint k = i; k < kMade; k += kThreads) gsMade[k] = {0.0, asuint(1e30)};
    }
    [loop] for (uint first = 0u; first < h.count; first += kMost) {
        const uint words = min((h.count - first + 31u) / 32u, kMost / 32u);
        if (i < words) gsAsked[i] = 0u;
        GroupMemoryBarrierWithGroupSync();
        for (uint k = i; k < min(h.count - first, kMost); k += kThreads) {
            const Ball b = g.balls[first + k];
            if ((hard ? far(b, middle, out) : clear(b, middle)) <= most) InterlockedOr(gsAsked[k / 32u], 1u << (k % 32u));
        }
        GroupMemoryBarrierWithGroupSync();
        if (i < words) {
            uint at = 0u;
            for (uint w = 0u; w < i; ++w) at += countbits(gsAsked[w]);
            for (uint left = gsAsked[i]; left != 0u; left &= left - 1u) gsList[at++] = first + 32u * i + firstbitlow(left);
            if (i + 1u == words) gsCount = at;
        }
        GroupMemoryBarrierWithGroupSync();
        const uint many = gsCount;
        if (hard) {
            if (i < kSaid) {
                Said so = gsSaid[i];
                add(so, h, corner, many, width, nearest);
                gsSaid[i] = so;
                if (kGrows != 0) {
                    Came by = gsCame[i];
                    add(by, corner, many, width, nearest);
                    gsCame[i] = by;
                }
            }
        } else {
            for (uint k = i; k < kMade; k += kThreads) {
                Cell so = gsMade[k];
                add(so, float3(base + uint3(k % kBlock, k / kBlock % kBlock, k / (kBlock * kBlock))) + 0.5, many);
                gsMade[k] = so;
            }
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (hard && i < kSaid) {
        gsSaid[i] = said(gsSaid[i], h, nearest);
        if (kGrows != 0) gsCame[i].lumps /= max(gsCame[i].all.x, 1e-30), gsCame[i].billows /= max(gsCame[i].all.y, 1e-30), gsCame[i].sheet = gsSaid[i].sheet;
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint k = i; k < kMade; k += kThreads) {
        const uint3 in = uint3(k % kBlock, k / kBlock % kBlock, k / (kBlock * kBlock)), at = base + in;
        if (any(at >= h.cells)) continue;
        const float3 p = float3(at) + 0.5;
        if (!hard) {
            gsMade[k] = soft(gsMade[k], h, p);
            continue;
        }
        const uint3 o = in / 2u;
        const float3 f = 0.5 * (float3(in) + 0.5) - float3(o);
        const uint n = (o.z * kAcross + o.y) * kAcross + o.x, up = kAcross * kAcross;
        gsMade[k] = made(h, p, mix(mix(mix(gsSaid[n], gsSaid[n + 1u], f.x), mix(gsSaid[n + kAcross], gsSaid[n + kAcross + 1u], f.x), f.y),
                                   mix(mix(gsSaid[n + up], gsSaid[n + up + 1u], f.x), mix(gsSaid[n + up + kAcross], gsSaid[n + up + kAcross + 1u], f.x), f.y), f.z),
                         kGrows != 0 ? cameAt(n, f).lumps : float3(0));
    }
    GroupMemoryBarrierWithGroupSync();
    // Each beside the one of the next slice, for the looks between them.
    for (uint k = i; k < kCells; k += kThreads) {
        const uint3 in = uint3(k % kBlock, k / kBlock % kBlock, k / (kBlock * kBlock)), at = base + in;
        if (any(at >= h.cells)) continue;
        const Cell a = gsMade[k], b = gsMade[at.z + 1u < h.cells.z ? k + kBlock * kBlock : k];
        const uint2 to = h.at + uint2(at.z % h.perRow, at.z / h.perRow) * h.cells.xy + at.xy;
        g.form.Store(to, float2(a.form, b.form));
        g.mood.Store(to, float4(float2(a.mood & 0xffffu, a.mood >> 16u), float2(b.mood & 0xffffu, b.mood >> 16u)) / 65535.0);
        if (kGrows != 0) {
            const uint3 o = in / 2u;
            const Came came = cameAt((o.z * kAcross + o.y) * kAcross + o.x, 0.5 * (float3(in) + 0.5) - float3(o));
            // A sheet's billows are drawn out along the wind into threads.
            const float3 from = float3(at) + 0.5 + h.low - came.billows;
            g.moved.Store(to, float4(came.billows + came.sheet * streaks(h, from), 0.0));
        }
    }
}
[shader("compute")]
[numthreads(kThreads, 1, 1)]
void csCloudForm(uint3 group : SV_GroupID, uint i : SV_GroupIndex) { form<0>(group, i); }
[shader("compute")]
[numthreads(kThreads, 1, 1)]
void csCloudGrown(uint3 group : SV_GroupID, uint i : SV_GroupIndex) { form<1>(group, i); }
