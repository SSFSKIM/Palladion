//! targets spirv
// How much of each of up to 64 lamps arrives at each surface of each pixel (many_arrives.slang has what comes out), at a
// price that hangs on how many shadows' edges cross at a place and not on how many lamps there are. perf/tools/shadows'
// LAMPS.md has the study, what it tried and what it left out; shared_rays.slang does the same for three lamps at a time.
//
// A lamp gives most places nothing that shows, or all of its light, or its light is hidden. So every other pixel sends one
// ray, to a lamp drawn by what each may give there, and a tile of 8 x 8 is told by those of the 24 x 24 pixels about it which
// lamps are open, which hidden, and which are in dispute: reached by some and missed by others, or by too few for what they
// would give. Up to six of those have a place in the tile by name, and each is asked and filtered as shared_rays.slang has
// it, with its own edge's width. More than six: the least of them share the last place. A lamp whose edges can't show beside
// the others is known by blocks of 4 x 4.
//
//   csSort    the tile's lamps, six surfaces to weigh them by, the first rays
//   csNeed    which of them are open, which in dispute, which known by blocks
//   csBlocks  how much of the last arrives, by 4 x 4
//   csPlain   surfaces that no block about them speaks for: they ask for themselves, all of the tile's lamps
//   csRest    rays to the lamps in dispute, and how wide their edges are
//   csAlone, csOwn, csAcross, csDown   as in shared_rays.slang
//   csWidths, csFarAcross, csFarDown   the same filter once more under wide edges, its pixels apart
//   csShape   the filter's smear taken back by what shape a soft edge has
//
// Rules from the study. How sure a few rays are is measured by what the lamp could give, not by what arrives: a strong lamp
// is hidden from a place only when many rays say so. Weak lamps count together: eight that share one shadow show. A block
// remembers one surface, and what others saw is not mixed in. Neighbours belong by plane and normal, never by depth.
#define MANY
#include "../tier1/half16.slang"
#include "trace.slang"

struct Push {
    ShadowFrame* frame;
    uint* work;    // the lists' head and the tiles' list, then what ManyLamps says
    ManyTile* tables;  // the product's
    uint2* rest;   // and its other surfaces'
    uint4* others;  // Surfaces::rest
    ManyScenes* scenes;  // of a pass that asks rays, or where a surface was
    uint* tiles;   // the arguments of the passes over the tiles' list, whose count is their first,
    uint* owns;    // and of that over the surfaces that ask for themselves
    uint2 light;   // handles: the first surfaces' shares
    uint2 between;  // the same between the filter's two passes
    uint2 heft;    // how much what a surface's rays found counts for its neighbours, five bits a slot; and along which way it goes on to share
    uint2 seen;    // by 4 x 4: the lamps that a first ray missed (xy) and reached (zw)
    uint2 pure;    // the same by the rays of surfaces that lie as the block's own does
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
#ifdef MOVES
uint* copies() { return g.scenes->copied; }
#endif

// The head of `work`: how many surfaces ask for themselves and how many of those are taken; the most of `rest` that a pixel
// names; how many asked for a ManyAlone; and what there was room for of the three. Then what was asked, for who measures.
static const uint kOwnMany = 7u, kTaken = 8u, kRestMost = 9u, kAlones = 10u, kGivenOwn = 11u, kGivenRest = 12u, kGivenAlone = 13u, kAskedSlots = 14u, kAskedRays = 15u, kWorkHead = 16u;
// Of a surface that asks for itself, two words: its pixel; and its number there, 2 bits, along which way it goes on to share,
// 2, whether it has none of the tile's slots and asks all lamps, 1, for each slot by how many rays it asks, 3 bits (raysOf), and for
// each whether the pixels about it differ, so that an edge goes by, 1.
static const uint kAsksAll = 1u << 4, kRaysAt = 5u, kCrossesAt = 23u;
uint raysOf(uint step) { return step == 0u ? 0u : 1u << (step - 1u); }  // 0, 1, 2, 4 .. 64
uint askedBy(uint steps, uint k) { return steps >> (3u * k) & 7u; }
// How many rays a surface's share of a lamp should rest on, its own and those that it hears from neighbours, goes by what the
// lamp can change in the finished picture there: `gives`, all of its light, beside `there`, all that the surface has. What
// they are off by falls by a little more than their number, and half a code of the picture is worth no more of them.
static const float kSure = .5;     // and what a code's half is taken for
static const float kCodes = 45.0;  // that a picture's tones have for a light as strong as what is there
float needOf(float gives, float there) {
    const float codes = kCodes * gives / max(there, 1e-20);
    // By the picture's height, not by its pixels: of pixels finer than those of 1080 lines the eye sees several as one.
    const float finer = min(1080.0 / float(g.frame->camera.height), 1.0);
    return codes < .5 ? 0.0 : pow(codes * kSure, 1.33) * finer * finer;
}
uint stepsFor(float rays, uint most) { return rays < .7 ? 0u : min(uint(1.5 + log2(max(rays, 1.0))), most); }

uint* part(uint bytes) { return (uint*)(uint64_t(g.work) + uint64_t(bytes)); }
uint2 size() { return uint2(g.frame->camera.width, g.frame->camera.height); }
uint2 tilesOf() { return (size() + 7u) / 8u; }
uint2 blocksOf() { return tilesOf() * 2u; }
uint tileIndex(uint2 t) { return t.y * tilesOf().x + t.x; }
uint blockIndex(int2 b) { return uint(b.y) * blocksOf().x + uint(b.x); }
uint* blockAt(int2 b) { return (uint*)(uint64_t(g.tables) + uint64_t(manyOf(g.frame)->blocks)) + kLampBlockWords * blockIndex(b); }
uint4 read4(uint2 handle, int2 p) { return DescriptorHandle<Texture2D<uint4>>(handle).Load(int3(p, 0)); }
void write4(uint2 handle, int2 p, uint4 v) { DescriptorHandle<RWTexture2D<uint4>>(handle).Store(p, v); }
uint2 read2(uint2 handle, int2 p) { return DescriptorHandle<Texture2D<uint2>>(handle).Load(int3(p, 0)); }
uint2 readBack2(uint2 handle, int2 p) { return DescriptorHandle<RWTexture2D<uint2>>(handle).Load(p); }
void write2(uint2 handle, int2 p, uint2 v) { DescriptorHandle<RWTexture2D<uint2>>(handle).Store(p, v); }
uint read1(uint2 handle, int2 p) { return DescriptorHandle<Texture2D<uint>>(handle).Load(int3(p, 0)); }
void write1(uint2 handle, int2 p, uint v) { DescriptorHandle<RWTexture2D<uint>>(handle).Store(p, v); }

struct Pixel {
    uint2 first;
    uint count, more;
};
Pixel pixelAt(int2 p) {
    Pixel o;
    o.first = g.k.Load(int3(p, 0));
    o.count = o.first.y >> 28;
    o.more = o.count > 1u ? g.more.Load(int3(p, 0)) : 0u;
    return o;
}
uint indexIn(Pixel x, uint k) { return k == 0u ? kFirstSurface : x.more + k - 1u; }
uint2 keyIn(Pixel x, uint k) { return k == 0u ? x.first : g.others[x.more + k - 1u].xy; }
Surface surfaceIn(Pixel x, int2 p, uint k) {
    if (k == 0u) return unpackSurface(x.first, g.s.Load(int3(p, 0)), kFirstSurface);
    const uint4 r = g.others[x.more + k - 1u];
    return unpackSurface(r.xy, r.zw, x.more + k - 1u);
}
// What is kept for a surface: a texel for its pixel's first, for another a record; past the room, nothing. Of the others
// `spare` has four words each: the light between the filter's passes, and the heft.
bool roomFor(uint index) { return index < g.frame->room; }
uint* spareOf(uint index) { return part(manyOf(g.frame)->spare) + 4u * index; }
uint2 lightAt(int2 p, uint index) { return index == kFirstSurface ? read2(g.light, p) : roomFor(index) ? g.rest[index] : 0u; }
uint2 ownLight(int2 p, uint index) { return index == kFirstSurface ? readBack2(g.light, p) : roomFor(index) ? g.rest[index] : 0u; }
void keepLight(int2 p, uint index, uint2 v) {
    if (index == kFirstSurface) write2(g.light, p, v);
    else if (roomFor(index)) g.rest[index] = v;
}
uint2 betweenAt(int2 p, uint index) { return index == kFirstSurface ? read2(g.between, p) : roomFor(index) ? uint2(spareOf(index)[0], spareOf(index)[1]) : 0u; }
void keepBetween(int2 p, uint index, uint2 v) {
    if (index == kFirstSurface) write2(g.between, p, v);
    else if (roomFor(index)) spareOf(index)[0] = v.x, spareOf(index)[1] = v.y;
}
uint heftAt(int2 p, uint index) { return index == kFirstSurface ? read1(g.heft, p) : roomFor(index) ? spareOf(index)[2] : 0u; }
void keepHeft(int2 p, uint index, uint v) {
    if (index == kFirstSurface) write1(g.heft, p, v);
    else if (roomFor(index)) spareOf(index)[2] = v;
}
float shareIn(uint2 light, uint k) { return float(tenBits(light, k)) * (1.0 / 1023.0); }
uint2 inTen(uint v, uint k) { return k < 3u ? uint2(v << (10u * k), 0u) : uint2(0u, v << (10u * (k - 3u))); }
uint2 packShare(float v, uint k) { return inTen(uint(saturate(v) * 1023.0 + .5), k); }
static const uint kAsked = 31u;  // the heft of a slot that a surface has asked for itself
uint packHeft(float v) { return min(uint(clamp(4.0 * log2(max(v, 1e-6)) + 20.5, 1.0, 30.0)), 30u); }
float heftIn(uint word, uint k) {
    const uint v = word >> (5u * k) & 31u;
    return v == 0u ? 0.0 : v == kAsked ? 1.0 : exp2((float(v) - 20.0) * .25);
}

// A pixel's place among the points, as shared_rays.slang has it.
uint shareOf(uint2 p) {
    const uint block = (p.x & 1u | (p.y & 1u) << 1) | (p.x >> 1 & 1u | (p.y >> 1 & 1u) << 1) << 2;
    return block + 16u * (p.x >> 2 & 1u | (p.y >> 2 & 1u) << 1);
}
static const uint kEach = 4u;
// Its first two rays go to two halves of the lamp; each two more, which every pixel of a tile then asks, to where a pixel that is
// far from it among the 16 has its own: else what lies at one place of a pattern would always be told by one part of the lamp.
uint pointOf(uint share, uint ray) {
    const uint two = ray >> 1, turned = (two & 1u) * 15u ^ (two >> 1 & 1u) * 6u ^ (two >> 2 & 1u) * 3u;
    return (64u * ((share >> 4) + (ray >> 2)) + 32u * (two & 1u) + 2u * ((share ^ turned) & 15u) + (ray & 1u)) & (kPoints - 1u);
}
uint firstOf(uint share, uint rays) { return (share ^ share >> 2) & (rays - 1u); }
// The rank of a place in its 8 x 8: any run of ranks lies evenly.
float bayer(uint2 p) {
    uint x = p.x ^ p.y, y = p.y, r = 0u;
    for (uint k = 0; k < 3; ++k) r = r << 2 | ((x >> k & 1u) << 1 | (y >> k & 1u));
    return (float(r) + .5) / 64.0;
}
// A lamp that few pixels ask is asked by the same places of every tile: the tiles take turns over the points.
uint turnOf(uint2 t) { return (t.x & 1u) | (t.y & 1u) << 1 | (t.x >> 1 & 1u) << 2 | (t.y >> 1 & 1u) << 3; }

// Rays by the frame's kinds: which scenes a lamp's meet.
void askOf<let near : bool>(uint lamp, Spot spot, Skin skin, CastPoint a, inout Asked o) {
    ShadowFrame* f = g.frame;
    ManyLamps* m = manyOf(f);
    const ManyGives gives = givesOf(f, lamp);
    const uint set = gives.set;
    sSkin = skin, sSkin.gets = max(gives.parts, 1e-3), sSolid = (m->solids >> set & 1u) != 0u, sGlass = (m->glasses >> set & 1u) != 0u;
    if (!sSolid && !sGlass) {  // nothing is ever in its way
        o.arrived += 1.0, o.sent += 1.0, o.shone += .5, o.shines += .5;
        return;
    }
    ask<Asks::Both, near>(g.scenes->solid[set], g.scenes->glass[set], f, lamp, spot, a, o);
}

static const float kNothing = 5e-5;   // of white: a lamp that gives less at most is left out
static const float kFloor = 3e-3;     // light beside which another isn't seen
static const float kEven = .25;       // the part of the first rays that the tile's lamps share evenly, or a weak one goes unasked
static const uint kTries = 2u;
static const float kFewDo = 8.0;      // of a lamp that needs no more rays than this each surface asks one first, not two

groupshared int gLow[3], gHigh[3];
groupshared uint gMost, gRest, gRep[4], gSecond, gTurned;
groupshared Skin gSkin[6];
groupshared uint gHas[6];
groupshared float3 gFlat[4];
groupshared float gPixel[4], gWeigh[64][6], gShine[64][6], gSum[6], gTo[65], gCan[64];
groupshared uint gMiss[4][2], gHit[4][2], gMissHere[4][2], gHitHere[4][2];
int ordered(float x) {
    const int i = asint(x);
    return i < 0 ? i ^ 0x7fffffff : i;
}
float unordered(int i) { return asfloat(i < 0 ? i ^ 0x7fffffff : i); }
float pixelOf(Spot s) { return sqrt(min(dot(s.across, s.across), dot(s.down, s.down))); }

[shader("compute")]
[numthreads(8, 8, 1)]
void csSort(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    ShadowFrame* f = g.frame;
    ManyLamps* m = manyOf(f);
    if (at < 3u) gLow[at] = 0x7fffffff, gHigh[at] = int(0x80000000);
    if (at < 6u) gHas[at] = 0u;
    if (at < 4u) {
        gRep[at] = ~0u;
        for (uint h = 0; h < 2; ++h) gMiss[at][h] = gHit[at][h] = gMissHere[at][h] = gHitHere[at][h] = 0u;
    }
    if (at == 0u) gMost = 0u, gRest = 0u, gSecond = ~0u, gTurned = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (all(id.xy == 0u)) {
        g.tiles[0] = 0u, g.tiles[1] = g.tiles[2] = g.tiles[3] = 1u, g.owns[0] = 0u, g.owns[1] = g.owns[2] = g.owns[3] = 1u;
        g.work[kGivenOwn] = f->list, g.work[kGivenRest] = f->room, g.work[kGivenAlone] = m->aloneRoom;
    }
    const int2 p = int2(id.xy);
    const uint q = (lane.x >> 2) + (lane.y >> 2) * 2u;
    const uint mine = (all((lane.xy & 3u) == 3u) ? 16u : (lane.x * 5u + lane.y * 3u + 2u) & 15u) << 8 | at;
    Pixel x = {};
    Surface s0 = {};
    Spot spot0 = {};
    Skin skin0 = {};
    if (all(id.xy < size())) {
        x = pixelAt(p);
        if (x.count > 1u) InterlockedMax(gRest, x.more + x.count - 1u);
        for (uint k = 0; k < x.count; ++k) {
            const Surface s = surfaceIn(x, p, k);
            const Spot spot = spotOf(f, id.xy, s);
            const Skin skin = skinOf(f, s, spot.at);
            for (uint c = 0; c < 3; ++c) InterlockedMin(gLow[c], ordered(spot.at[c])), InterlockedMax(gHigh[c], ordered(spot.at[c]));
            // No more than this of a unit of light, however it falls: the lobe's height, by what it mirrors seen flat.
            InterlockedMax(gMost, asuint(.3183099 * (skin.matte + .25 / (skin.width * skin.width) * max(skin.mirrors, .25) / max(skin.nv, .05))));
            if (k == 0u) s0 = s, spot0 = spot, skin0 = skin;
            if (k == 1u) InterlockedMin(gSecond, mine);
        }
        if (x.count > 0u) InterlockedMin(gRep[q], mine);
    }
    GroupMemoryBarrierWithGroupSync();
    if (x.count > 0u && gRep[q] == mine) gSkin[q] = skin0, gHas[q] = 1u, gFlat[q] = s0.flat, gPixel[q] = pixelOf(spot0);
    if (x.count > 1u && gSecond == mine) {
        const Surface s = surfaceIn(x, p, 1u);
        gSkin[5] = skinOf(f, s, spotOf(f, id.xy, s).at), gHas[5] = 1u;
    }
    CastLamp lamp = {};
    bool can = at < f->lamps && gLow[0] <= gHigh[0];
    if (can) {
        lamp = castLamp(f, kMoments / 2u, at);
        can = reaches(f, at, lamp, float3(unordered(gLow[0]), unordered(gLow[1]), unordered(gLow[2])), float3(unordered(gHigh[0]), unordered(gHigh[1]), unordered(gHigh[2])), asfloat(gMost), kNothing);
    }
    gCan[at] = can ? 1.0 : 0.0;
    GroupMemoryBarrierWithGroupSync();
    uint turned = 0u;
    if (x.count > 0u) {
        const uint c = gHas[0] != 0u ? 0u : gHas[1] != 0u ? 1u : gHas[2] != 0u ? 2u : 3u;
        const float off = 1.0 - dot(skin0.normal, gSkin[c].normal);
        if (off > .05) turned = uint(off * 1023.0) << 8 | at, InterlockedMax(gTurned, turned);
    }
    GroupMemoryBarrierWithGroupSync();
    if (turned != 0u && gTurned == turned) gSkin[4] = skin0, gHas[4] = 1u;
    GroupMemoryBarrierWithGroupSync();
    for (uint c = 0; c < 6; ++c) {
        const float2 v = can && gHas[c] != 0u ? partsOf(f, at, lamp, gSkin[c]) : 0.0;
        gWeigh[at][c] = v.x + v.y, gShine[at][c] = v.y / max(v.x + v.y, 1e-30);
    }
    GroupMemoryBarrierWithGroupSync();
    if (at < 6u) {
        float sum = 0.0;
        for (uint l = 0; l < f->lamps; ++l) sum += gWeigh[l][at];
        gSum[at] = sum;
    }
    GroupMemoryBarrierWithGroupSync();
    // By what part it has of the light of any of the six, were nothing in the way.
    // And how far off the colour would be at most were what is scattered and what is mirrored to arrive alike.
    float most = 0.0, sum = 0.0, tints = 0.0;
    for (uint c = 0; c < 6; ++c) if (gSum[c] > 0.0) {
        const float w = gWeigh[at][c] / gSum[c], y = gShine[at][c];
        most = max(most, w), sum += w, tints = max(tints, w * y * (1.0 - y) * gSkin[c].tint);
    }
    gTo[at] = sum;
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u) {
        float all = 0.0, many = 0.0, run = 0.0;
        for (uint l = 0; l < f->lamps; ++l) all += gTo[l], many += gCan[l];
        for (uint l = 0; l < 64; ++l) {
            const float w = l < f->lamps && many > 0.0 ? (all > 0.0 ? gTo[l] / all * (1.0 - kEven) + kEven * gCan[l] / many : gCan[l] / many) : 0.0;
            gTo[l] = run, run += w;
        }
        gTo[64] = run;
    }
    GroupMemoryBarrierWithGroupSync();
    uint* stake = part(m->stake) + 65u * tileIndex(group.xy);
    stake[at] = f2h(most) | uint(sqrt(saturate(gTo[at + 1u] - gTo[at])) * 255.0 + .5) << 16 | uint(saturate(tints * 4.0) * 255.0 + .5) << 24;
    if (gTo[64] > 0.0 && ((id.x ^ id.y) & 1u) == 0u)
        for (uint k = 0; k < x.count; ++k) {
            Surface s = s0;
            Spot spot = spot0;
            Skin skin = skin0;
            if (k != 0u) s = surfaceIn(x, p, k), spot = spotOf(f, id.xy, s), skin = skinOf(f, s, spot.at);
            if (!s.lit) continue;
            float to = frac(bayer(id.xy) * 2.0 + float(k) * .618);
            uint pick = 0u;
            bool gives = false;
            for (uint t = 0; t < kTries && !gives; ++t) {
                const float aim = min(to, .9999) * gTo[64];
                pick = 0u;
                for (uint step = 32u; step > 0u; step >>= 1) if (gTo[pick + step] <= aim) pick += step;
                gives = hasLamp(skin.lights, pick) && everFaces(f, pick, spot);
                to = frac(to + .382);
            }
            if (!gives) continue;
            Asked o = {};
            const uint share = shareOf(id.xy) ^ turnOf(group.xy);
            askOf<false>(pick, spot, skin, pointFor(f, pick, spot, pointOf(share, firstOf(share, 2u))), o);
            if (o.sent <= 0.0) continue;
            const float v = o.arrived / o.sent;
            const uint h = pick >> 5, bit = 1u << (pick & 31u);
            const bool here = liesAlike(gSkin[q].at, gFlat[q], gPixel[q], spot.at, dot(skin.normal, gSkin[q].normal)) > 0.0;
            if (v > .001) {
                InterlockedOr(gHit[q][h], bit);
                if (here) InterlockedOr(gHitHere[q][h], bit);
            }
            if (v < .999) {
                InterlockedOr(gMiss[q][h], bit);
                if (here) InterlockedOr(gMissHere[q][h], bit);
            }
        }
    uint2 active = 0u;
    if (at == 0u) for (uint l = 0; l < f->lamps; ++l) if (gCan[l] > 0.0) active |= lampBit(l);
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u) {
        stake[64] = asuint(max(max(max(gSum[0], gSum[1]), max(gSum[2], gSum[3])), max(gHas[4] != 0u ? gSum[4] : 0.0, gHas[5] != 0u ? gSum[5] : 0.0)));
        ManyTile t = {};
        t.open = active;
        g.tables[tileIndex(group.xy)] = t;
        if (gRest != 0u) InterlockedMax(g.work[kRestMost], gRest);
    }
    if (at < 4u) {
        const int2 b = int2(group.xy * 2u + uint2(at & 1u, at >> 1));
        write4(g.seen, b, uint4(gMiss[at][0], gMiss[at][1], gHit[at][0], gHit[at][1]));
        write4(g.pure, b, uint4(gMissHere[at][0], gMissHere[at][1], gHitHere[at][0], gHitHere[at][1]));
        const uint r = gRep[at];
        const uint2 c = uint2(r & 7u, r >> 3 & 7u);
        uint* block = blockAt(b);
        block[0] = 0u, block[1] = 15u << 28;
        if (r != ~0u && r >> 8 != 16u) block[0] = g.k.Load(int3(int2(group.xy * 8u + c), 0)).x, block[1] = octahedral(gSkin[at].normal, 14) | ((c.x & 3u) | (c.y & 3u) << 2) << 28;
    }
}

// Which of a tile's lamps are what, a thread a lamp.
static const float kRisk = .1;     // rays that agree are believed where, of the light that arrives, less than this is at stake
static const float kWeak = .05;    // a lamp that may give less than this part of it is known by blocks,
static const float kTogether = .08;  // as long as all of them, the weakest first, give less than this
static const float kTint = .02;    // and one whose two parts' shares, were they one, could be off by this part has both
static const float kStrong = .3;   // of one that may give more the 40 x 40 pixels about the tile are heard, not 24 x 24
groupshared uint4 gSeen[36];
groupshared uint gFar[4], gFlags[8], gTwo[2];
groupshared float gPart[64], gStake[64], gDoubt[64], gThere;
[shader("compute")]
[numthreads(64, 1, 1)]
void csNeed(uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    ShadowFrame* f = g.frame;
    const uint2 tile = group.xy;
    if (any(tile >= tilesOf())) return;
    ManyTile* out_ = g.tables + tileIndex(tile);
    uint* stake = part(manyOf(f)->stake) + 65u * tileIndex(tile);
    const uint2 active = out_->open;
    const int2 last = int2(blocksOf()) - 1;
    if (at < 36u) gSeen[at] = read4(g.seen, clamp(int2(tile) * 2 + int2(at % 6u, at / 6u) - 2, 0, last));
    if (at < 8u) gFlags[at] = 0u;
    if (at < 4u) gFar[at] = 0u;
    if (at < 2u) gTwo[at] = 0u;
    GroupMemoryBarrierWithGroupSync();
    uint4 far = 0u;
    for (uint b = at; b < 100u; b += 64u) {
        const int2 c = int2(b % 10u, b / 10u);
        if (!all(c >= 2 && c < 8)) far |= read4(g.seen, clamp(int2(tile) * 2 + c - 4, 0, last));
    }
    for (uint k = 0; k < 4; ++k) if (far[k] != 0u) InterlockedOr(gFar[k], far[k]);
    const bool here = at < f->lamps && hasLamp(active, at);
    const uint h = at >> 5, bit = 1u << (at & 31u);
    float hit = 0.0, asked = 0.0;
    bool some = false, none = false;  // rays reached it; missed it
    if (here) for (uint b = 0; b < 36u; ++b) {
        const uint2 c = uint2(b % 6u, b / 6u);
        const bool reached = (gSeen[b][2u + h] & bit) != 0u, missed = (gSeen[b][h] & bit) != 0u;
        const float2 e = select(c == 0u || c == 5u, float2(.1), select(c == 1u || c == 4u, float2(.4), float2(.75)));
        if (reached || missed) asked += e.x * e.y;
        hit += e.x * e.y * (reached ? missed ? .5 : 1.0 : 0.0);
        some = some || reached, none = none || missed;
    }
    const float most = here ? h2f(stake[at] & 0xffffu) : 0.0, root = float(stake[at] >> 16 & 255u) * (1.0 / 255.0), chance = root * root, share = asked > 0.0 ? hit / asked : .5;
    gPart[at] = most * share, gStake[at] = most;
    GroupMemoryBarrierWithGroupSync();
    if (at == 0u) {
        float there = 0.0, all = 0.0;
        for (uint l = 0; l < f->lamps; ++l) there += gPart[l], all += gStake[l];
        gThere = there / max(all, 1e-6) + kFloor / max(asfloat(stake[64]), 1e-20);
    }
    GroupMemoryBarrierWithGroupSync();
    if (most > kStrong * gThere) some = some || (gFar[2u + h] & bit) != 0u, none = none || (gFar[h] & bit) != 0u;
    const bool doubt = here && (some == none || most > kRisk * gThere * (chance * 128.0 + 1.0));
    gDoubt[at] = doubt ? most : 0.0;
    GroupMemoryBarrierWithGroupSync();
    float below = 0.0;
    if (doubt) for (uint l = 0; l < f->lamps; ++l) if (gDoubt[l] < most || (gDoubt[l] == most && l <= at)) below += gDoubt[l];
    const bool dispute = doubt && (most > kWeak * gThere || below > kTogether * gThere);
    if (dispute) {
        InterlockedOr(gFlags[2u + h], bit);
        if (float(stake[at] >> 24) * (.25 / 255.0) > kTint * gThere) InterlockedOr(gTwo[h], bit);
    }
    else if (here && (some || (gFar[2u + h] & bit) != 0u || !none)) InterlockedOr(gFlags[some && !none ? h : 4u + h], bit);
    GroupMemoryBarrierWithGroupSync();
    if (at != 0u) return;
    // From here on: what light the tile has of the lamps that no surface asks for itself.
    float sure = 0.0, could = 0.0;
    for (uint l = 0; l < f->lamps; ++l) could += gStake[l];
    for (uint l = 0; l < f->lamps; ++l) if (hasLamp(uint2(gFlags[0] | gFlags[4], gFlags[1] | gFlags[5]), l)) sure += gPart[l];
    stake[64] = asuint(sure / max(could, 1e-6) * asfloat(stake[64]));
    ManyTile t = {};
    t.open = uint2(gFlags[0], gFlags[1]), t.part = uint2(gFlags[4], gFlags[5]);
    uint2 left = uint2(gFlags[2], gFlags[3]), named = left;
    if (countbits(left.x) + countbits(left.y) > kSlots) {
        named = 0u;
        [ForceUnroll] for (uint k = 0; k < kLastSlot; ++k) {
            uint2 those = left;
            uint best = 0u;
            float most_ = -1.0;
            while (any(those != 0u)) {
                const uint l = nextLamp(those);
                if (gStake[l] > most_) most_ = gStake[l], best = l;
            }
            named |= lampBit(best), left &= ~lampBit(best);
        }
        t.rest = left;
    }
    uint free = any(t.rest != 0u) ? 0u : kSlots - countbits(named.x) - countbits(named.y);
    for (uint k = 0; k < kSlots && any(named != 0u); ++k) {
        const uint l = nextLamp(named);
        const bool two = free > 0u && hasLamp(uint2(gTwo[0], gTwo[1]), l);
        t.slots |= inTen(l + 1u | (two ? 1u << 7 : 0u), k);
        if (two) --free, ++k, t.slots |= inTen(l + 1u | 2u << 7, k);
    }
    // From here on the first words of `stake` say of each slot whether one first ray does (kFewDo).
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) {
        float gives = 0.0;
        if (k == kLastSlot && any(t.rest != 0u)) { for (uint2 those = t.rest; any(those != 0u);) gives += gStake[nextLamp(those)]; }
        else if (slotLamp(t.slots, k) != 0u) gives = gStake[slotLamp(t.slots, k) - 1u];
        stake[k] = needOf(gives, gThere) < kFewDo ? 1u : 0u;
    }
    *out_ = t;
    if (t.slots.x != 0u) {
        uint o;
        InterlockedAdd(g.tiles[0], 1u, o);
        g.work[kWorkHead + o] = tile.x | tile.y << 16;
    }
}

// How much of the tile's weak lamps arrives where a block lies: what part of the 5 x 5 about it, of those that lie alike, was
// reached. Counted for all at once, a column of bits a lamp.
void tally(inout uint2 n[5], uint2 b) {
    for (uint k = 0; k < 5; ++k) {
        const uint2 c = n[k] & b;
        n[k] ^= b, b = c;
    }
}
uint counted(uint2 n[5], uint lamp) {
    uint v = 0u;
    for (uint k = 0; k < 5; ++k) v |= (hasLamp(n[k], lamp) ? 1u : 0u) << k;
    return v;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csBlocks(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= blocksOf())) return;
    const int2 b = int2(id.xy), last = int2(blocksOf()) - 1;
    uint* block = blockAt(b);
    uint v[8] = {};
    uint2 lamps = g.tables[tileIndex(id.xy / 2u)].part;
    // A neighbour's too: a surface reads the blocks of other tiles, and those must know its tile's lamps.
    for (uint c = 0; c < 9; ++c) lamps |= g.tables[tileIndex(uint2(clamp(b / 2 + int2(c % 3u, c / 3u) - 1, 0, int2(tilesOf()) - 1)))].part;
    const uint2 seen = uint2(block[0], block[1]);
    if (any(lamps != 0u) && seen.y >> 28 != 15u) {
        const SurfaceCamera camera = g.frame->camera;
        const float3 at = blockPoint(camera, b, seen), normal = fromOctahedral(seen.y & 0xfffffffu, 14);
        const float3 flat = fromOctahedral(g.k.Load(int3(b * 4 + int2(seen.y >> 28 & 3u, seen.y >> 30), 0)).y, 14);
        const float pixel = 3.0 * (camera.perspective != 0.0 ? camera.pixel * asfloat(seen.x) : camera.pixel);
        uint2 hit[5] = {}, miss[5] = {};
        for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x) {
                const int2 q = b + int2(x, y);
                if (any(q < 0) || any(q > last)) continue;
                uint* o = blockAt(q);
                const uint2 there = uint2(o[0], o[1]);
                if (there.y >> 28 == 15u || liesAlike(at, flat, pixel, blockPoint(camera, q, there), dot(normal, fromOctahedral(there.y & 0xfffffffu, 14))) <= 0.0) continue;
                const uint4 m = read4(g.pure, q);
                tally(miss, m.xy), tally(hit, m.zw);
            }
        while (any(lamps != 0u)) {
            const uint l = nextLamp(lamps), h = counted(hit, l), n = counted(miss, l) + h;
            if (n > 0u) v[l >> 3] |= (1u + uint(float(h) / float(n) * 14.0 + .5)) << (4u * (l & 7u));
        }
    }
    for (uint k = 0; k < 8; ++k) block[2u + k] = v[k];
}

bool opensOwn(uint o) { return (o & (o < 32768u ? 63u : 255u)) == 0u; }
void listOwn(uint2 p, uint what) {
    uint o;
    InterlockedAdd(g.work[kOwnMany], 1u, o);
    if (o >= g.frame->list) return;
    if (opensOwn(o)) InterlockedAdd(g.owns[0], 1u);
    uint* own = part(manyOf(g.frame)->lists) + 2u * o;
    own[0] = p.x | p.y << 16, own[1] = what;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csPlain(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= size())) return;
    const int2 p = int2(id.xy);
    const Pixel x = pixelAt(p);
    const ManyTile t = g.tables[tileIndex(id.xy / 8u)];
    const bool lit = any((t.open | t.part | t.slots) != 0u);
    ShadowFrame* f = g.frame;
    if (x.count == 0u) keepLight(p, kFirstSurface, 0u);
    for (uint k = 0; k < x.count; ++k) {
        const Surface s = surfaceIn(x, p, k);
        keepLight(p, s.index, 0u), keepHeft(p, s.index, 0u);
        if (!lit || !s.lit) continue;
        const Spot spot = spotOf(f, id.xy, s);
        uint* near[4];
        float4 much;
        blocksAbout((uint*)(uint64_t(g.tables) + uint64_t(manyOf(f)->blocks)), f->camera, blocksOf(), p, spot.at, s.flat, s.normal, pixelOf(spot), near, much);
        if (all(much <= 0.0)) keepLight(p, s.index, uint2(0u, kAlone)), listOwn(id.xy, k | kAsksAll);
    }
}

// The lamps of a tile's slots, and how a ray of the last one finds whose it is where more than one share that.
struct Slots {
    uint2 names, rest;
    uint many;
    uint lamp(uint k) { return slotLamp(names, k) - 1u; }
    uint part(uint k) { return slotPart(names, k); }
    bool shared(uint k) { return k == kLastSlot && any(rest != 0u); }
};
Slots slotsOf(ManyTile t) {
    Slots o = { t.slots, t.rest, 0u };
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) if (slotLamp(t.slots, k) != 0u) o.many = k + 1u;
    if (any(t.rest != 0u)) o.many = kSlots;
    return o;
}
// One of the lamps that share a slot, by what each may give this surface; `to` from 0 to 1. 64: none gives any.
uint drawn(uint2 rest, Skin skin, float to) {
    float all = 0.0, run = 0.0;
    uint2 those = rest;
    while (any(those != 0u)) {
        const uint l = nextLamp(those);
        all += mayGive(g.frame, l, castLamp(g.frame, kMoments / 2u, l), skin);
    }
    if (all <= 0.0) return 64u;
    uint found = 64u;
    while (any(rest != 0u)) {
        const uint l = nextLamp(rest);
        const float w = mayGive(g.frame, l, castLamp(g.frame, kMoments / 2u, l), skin);
        if (w <= 0.0) continue;
        run += w, found = l;
        if (run > to * all) break;
    }
    return found;
}

// Nearly what a slot's lamps would give a surface with nothing in their way.
float givesIn(Slots slots, uint k, Skin skin) {
    float v = 0.0;
    if (slots.shared(k)) {
        uint2 rest = slots.rest;
        while (any(rest != 0u)) {
            const uint l = nextLamp(rest);
            v += mayGive(g.frame, l, castLamp(g.frame, kMoments / 2u, l), skin);
        }
    } else if (slotLamp(slots.names, k) != 0u) {
        const uint l = slots.lamp(k), part = slots.part(k);
        const float2 o = partsOf(g.frame, l, castLamp(g.frame, kMoments / 2u, l), skin);
        v = part == 0u ? o.x + o.y : part == 1u ? o.x : o.y;
    }
    return v;
}
// What part of a lamp's points counts for what a surface has of a slot: its lobe may see little of a wide lamp at once.
float countsIn(Slots slots, uint k, Skin skin) {
    if (slots.shared(k) || slots.part(k) != 2u) return 1.0;
    const CastLamp l = castLamp(g.frame, kMoments / 2u, slots.lamp(k));
    const float3 to = l.at - skin.at;
    const float size = max(l.halfU, l.halfV) * (l.kind == kCastSun ? 1.0 : rsqrt(max(dot(to, to), 1e-30))), sees = 2.0 * skin.width / max(size, 1e-9);
    return clamp(sees * sees, .1, 1.0);
}
groupshared float gNear[64][6], gMet[64][6], gWide[64][6], gLowest[64][6], gHighest[64][6];
groupshared float2 gFound[64][4][6];  // of a pixel's surfaces: what arrived, of what
groupshared uint gNeeds[6], gAnswers;  // the last: some surface answers light by colours of its own, under whose steps unevenness shows
static const float kWide = 8.0;
// The filter's weights one to four pixels off; the middle's is 2. Whatever the width they are of windows that hold as much of
// each fourth pixel as of any other, and rather sloped than even: a pixel that enters at one side as another with the same points
// leaves at the other shows as an edge.
float4 reachOf(float width, float side) {
    const float x = width / side * .5, three = saturate(x - .5), five = saturate(x * .5 - 1.0), nine = saturate(x * .125 - 1.0);
    return lerp(lerp(float4(three, 0.0, 0.0, 0.0), float4(1.5, 1.0, .5, 0.0), five), float4(2.0, 2.0, 2.0, 1.0), nine);
}
// How many pixels it takes together.
float windowOf(float width, float2 side, float2 part) {
    const float4 x = reachOf(width * part.x, side.x), y = reachOf(width * part.y, side.y);
    return (1.0 + dot(x, float4(1.0))) * (1.0 + dot(y, float4(1.0)));
}
// Along a way on a surface, what of the lamp's widest edge one is that lies across it (shared_rays.slang, partOf).
float partOf(CastLamp l, float3 at, float3 way) {
    if (l.kind == kCastSun || l.kind == kCastBall) return 1.0;
    const float3 to = l.at - at;
    const float leaves = dot(to, l.away);
    const float3 d = way - to * (dot(way, l.away) / (abs(leaves) > 1e-3 * length(to) ? leaves : 1e-3 * length(to)));
    return min(min(l.halfU / max(abs(dot(d, l.u)), 1e-6), l.halfV / max(abs(dot(d, l.v)), 1e-6)) / max(l.halfU, l.halfV), 1.0);
}
// What a ray of a slot counts beside, which must turn slowly from pixel to pixel.
float evenOf(Slots slots, uint j, Skin skin) {
    if (slots.shared(j)) return 1.0;
    const CastLamp l = castLamp(g.frame, kMoments / 2u, slots.lamp(j));
    const uint part = slots.part(j);
    float2 lobe = sends(skin, skin.normal, 1.0);
    if (part == 2u) {
        const float3 to = l.at - skin.at;
        const float one = l.kind == kCastSun ? 1.0 : rsqrt(max(dot(to, to), 1e-30)), size = max(l.halfU, l.halfV) * one;
        lobe = sends(skin, l.kind == kCastSun ? -l.away : to * one, max(size, .1));
    }
    return evenly(l, skin.at, skin.normal) * max(part == 0u ? lobe.x + lobe.y : part == 1u ? lobe.x : lobe.y, 1e-3);
}
// Which way the edge of a slot's lamp runs through a tile: of kWays directions the one along which the first surfaces' shares
// change least. kNoWay: they change along all, as at a corner, or by chance. Surfaces that ask by themselves share what they
// find along it, nine pixels of a line, and ask the parts of the lamp in turn; so an edge narrower than any window that lies
// with the rows still has many rays, and stays as narrow. The four blocks of a tile keep it, above their edges' bits.
static const uint kWays = 15u, kNoWay = 15u;
static const float kRuns = .7;  // how much of their unevenness has to lie across it
static const float kEnds = .5;     // by how much more light one end of a line has than its middle, or than the other end, where it leads over another edge
static const float kEndsBy = 6.0;  // as edges less than so many pixels wide do: of wider ones few rays differ as much by chance
groupshared uint gWay[6];
groupshared float gAcross[6][16];
float2 wayOf(uint k) { return float2(cos(float(k) * (3.14159265 / float(kWays))), sin(float(k) * (3.14159265 / float(kWays)))); }
// Pixel t of a line that way, a step each along the axis it leans to.
int2 stepOf(uint k, int t) {
    const float2 way = wayOf(k);
    return int2(round(way * (float(t) / max(abs(way.x), abs(way.y)))));
}
uint placeOn(uint k, uint2 p) {
    const float2 way = wayOf(k);
    return (abs(way.x) >= abs(way.y) ? p.x : p.y) & 7u;
}
// Which of a tile's lines that way it lies on. Lines next to one another ask other parts of the lamp: were they the same ones, all
// would miss the same sliver of it, and where that alone is seen, at the foot of a wide edge, a whole tile would be dark.
uint lineOf(uint k, uint2 p) {
    const float2 way = wayOf(k);
    const bool across = abs(way.x) >= abs(way.y);
    const float slope = across ? way.y / way.x : way.x / way.y;
    return uint(across ? int(p.y) - int(round(float(p.x) * slope)) : int(p.x) - int(round(float(p.y) * slope)));
}
// The k-th points of the four runs lie together on the lamp, so parts of different runs are as even as one run.
uint runOf(uint line) { return 64u * (line & 3u) + 16u * (line >> 2 & 3u); }
uint wayIn(uint word, uint slot) { return word >> (8u + 4u * slot) & 15u; }
// Of what the tile's first shares differ by, the part that strips across the way tell.
float unevenAcross(uint slot, uint k) {
    const float2 way = wayOf(k);
    float sum[10], many[10], all = 0.0, n = 0.0, square = 0.0;
    [ForceUnroll] for (uint b = 0; b < 10; ++b) sum[b] = many[b] = 0.0;
    for (uint i = 0; i < 64u; ++i) {
        const float2 found = gFound[i][0][slot];
        if (found.y <= 0.0) continue;
        const float v = found.x / found.y;
        const uint b = min(uint((float(i >> 3) - 3.5) * way.x - (float(i & 7u) - 3.5) * way.y + 5.0), 9u);
        sum[b] += v, many[b] += 1.0, all += v, n += 1.0, square += v * v;
    }
    if (n < 24.0) return 0.0;
    float across = 0.0;
    [ForceUnroll] for (uint b = 0; b < 10; ++b) if (many[b] > 0.0) across += sum[b] * sum[b] / many[b];
    const float whole = square - all * all / n;
    return whole > 1e-3 ? (across - all * all / n) / whole : 0.0;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csRest(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID, uint at : SV_GroupIndex) {
    ShadowFrame* f = g.frame;
    const uint where = g.work[kWorkHead + group.x];
    const uint2 tile = uint2(where & 0xffffu, where >> 16), id = tile * 8u + lane.xy;
    const int2 p = int2(id);
    const Slots slots = slotsOf(g.tables[tileIndex(tile)]);
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) gNear[at][k] = gMet[at][k] = gWide[at][k] = gHighest[at][k] = 0.0, gLowest[at][k] = 1.0;
    if (at == 0u) gAnswers = 0u;
    if (at < 6u) gNeeds[at] = 0u;
    GroupMemoryBarrierWithGroupSync();
    Pixel x = {};
    if (all(id < size())) x = pixelAt(p);
    if (at == 0u) InterlockedAdd(g.work[kAskedSlots], slots.many);
    const uint share = shareOf(id);
    // Two rays, or four where an edge's window holds few pixels: a third and fourth after the tile has said so.
    for (uint k = 0; k < min(x.count, 4u); ++k) for (uint j = 0; j < slots.many; ++j) gFound[at][k][j] = 0.0;
    uint* stake = part(manyOf(f)->stake) + 65u * tileIndex(tile);
    const float open = asfloat(stake[64]) + kFloor;
    [loop] for (uint turn = 0; turn < 2; ++turn) {
        [loop] for (uint k = 0; k < min(x.count, 4u); ++k) {
            const Surface s = surfaceIn(x, p, k);
            if (!s.lit || ownLight(p, s.index).y >= kAlone) continue;
            const Spot spot = spotOf(f, id, s);
            const Skin skin = skinOf(f, s, spot.at);
            if (spot.both) InterlockedOr(gAnswers, 1u);
            float gives[6], all = 0.0;
            if (turn == 0u) [ForceUnroll] for (uint j = 0; j < kSlots; ++j) gives[j] = j < slots.many ? givesIn(slots, j, skin) : 0.0, all += gives[j];
            [loop] for (uint j = 0; j < slots.many; ++j) {
                if (slots.part(j) == 2u) continue;  // the one before asks for both
                const bool shared = slots.shared(j);
                uint lamp = shared ? 64u : slots.lamp(j);
                if (!shared && !everFaces(f, lamp, spot)) continue;
                const uint few = stake[j] != 0u ? 1u : min(f->rays, 2u);
                const uint from = turn == 0u ? 0u : few, rays = turn == 0u ? few : gNeeds[j];
                if (from >= rays) continue;
                Asked o = {};
                for (uint t = from; t < rays; ++t) {
                    const uint place = pointOf(share, t ^ firstOf(share, 2u));
                    if (shared) lamp = drawn(slots.rest, skin, frac(float(t) * .618034 + bayer(id)));
                    if (lamp >= 64u) break;
                    const float sentBefore = o.sent, arrivedBefore = o.arrived;
                    askOf<true>(lamp, spot, skin, pointFor(f, lamp, spot, place), o);
                    // Of lamps drawn by what they give, each ray counts alike.
                    if (shared && o.sent > sentBefore) o.arrived = arrivedBefore + (o.arrived - arrivedBefore) / (o.sent - sentBefore), o.sent = sentBefore + 1.0;
                }
                const bool two = j + 1u < kSlots && slots.part(j) == 1u;
                const float2 all_ = float2(o.arrived, o.sent), shine = float2(o.shone, o.shines);
                gFound[at][k][j] += two ? max(all_ - shine, 0.0) : all_;
                if (two) gFound[at][k][j + 1u] += shine;
                if (o.met > 0.0) {
                    const float width = widthBy(o.width, o.met), side = pixelOf(spot);
                    gNear[at][j] += o.width, gMet[at][j] += o.met, gWide[at][j] = max(gWide[at][j], width / side);
                    if (two) gNear[at][j + 1u] += o.keen, gMet[at][j + 1u] += o.met, gWide[at][j + 1u] = max(gWide[at][j + 1u], widthBy(o.keen, o.met) / side);
                    if (turn == 0u && !shared) {
                        const CastLamp l = castLamp(f, 0u, lamp);
                        const float2 sides_ = float2(length(spot.across), length(spot.down)), parts = float2(partOf(l, spot.at, spot.across / sides_.x), partOf(l, spot.at, spot.down / sides_.y));
                        float needs = needOf(gives[j], open + .5 * all) / countsIn(slots, j, skin) / windowOf(width, sides_, parts);
                        if (two) needs = max(needs, needOf(gives[j + 1u], open + .5 * all) / countsIn(slots, j + 1u, skin) / windowOf(widthBy(o.keen, o.met), sides_, parts));
                        InterlockedMax(gNeeds[j], uint(min(needs * 16.0, 1e6)));
                    }
                }
            }
        }
        GroupMemoryBarrierWithGroupSync();
        // Two for each, and as many more as the neediest of the tile's asks for, a power of two of them.
        if (turn == 0u && at < 6u) {
            const uint few = stake[at] != 0u ? 1u : min(f->rays, 2u), most = 8u * f->rays, wanted = clamp((gNeeds[at] + 15u) / 16u, gAnswers != 0u ? kEach : few, most);
            gNeeds[at] = min(1u << firstbithigh(2u * wanted - 1u), most);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    [loop] for (uint k = 0; k < min(x.count, 4u); ++k) {
        const Surface s = surfaceIn(x, p, k);
        if (!s.lit || ownLight(p, s.index).y >= kAlone) continue;
        const Spot spot = spotOf(f, id, s);
        const Skin skin = skinOf(f, s, spot.at);
        uint2 light = 0u;
        uint heft = 0u;
        [loop] for (uint j = 0; j < slots.many; ++j) {
            const float2 found = gFound[at][k][j];
            if (found.y <= 0.0) continue;
            const float v = found.x / found.y;
            light |= packShare(v, j), heft |= packHeft(found.y / (float(slots.part(j) == 2u ? gNeeds[j - 1u] : gNeeds[j]) * evenOf(slots, j, skin))) << (5u * j);
            gLowest[at][j] = min(gLowest[at][j], v), gHighest[at][j] = max(gHighest[at][j], v);
        }
        keepLight(p, s.index, light), keepHeft(p, s.index, heft);
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint c = at; c < 6u * 16u; c += 64u) gAcross[c >> 4][c & 15u] = (c & 15u) < kWays && (c >> 4) < slots.many ? unevenAcross(c >> 4, c & 15u) : 0.0;
    GroupMemoryBarrierWithGroupSync();
    if (at < 6u) {
        float most = kRuns;
        gWay[at] = kNoWay;
        for (uint k = 0; k < kWays; ++k) if (gAcross[at][k] > most) most = gAcross[at][k], gWay[at] = k;
    }
    GroupMemoryBarrierWithGroupSync();
    if (at >= 4u) return;
    const uint2 quarter = uint2(at & 1u, at >> 1);
    uint words[4] = {};
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) words[3] |= gWay[j] << (8u + 4u * j);
    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                    if (j >= slots.many) continue;
        float low = 1.0, high = 0.0, narrow = 0.0, met = 0.0, wide = 0.0;
        for (uint q = 0; q < 16; ++q) {
            const uint i = quarter.x * 4u + (q & 3u) + (quarter.y * 4u + (q >> 2)) * 8u;
            low = min(low, gLowest[i][j]), high = max(high, gHighest[i][j]), narrow += gNear[i][j], met += gMet[i][j], wide = max(wide, gWide[i][j]);
        }
        if (high - low <= 2e-3) continue;
        words[j / 2u] |= max(f2h(met > 0.0 ? widthBy(narrow, met) : 1e-6), 1u) << (16u * (j & 1u));
        if (wide > kWide) words[3] |= 1u << j;
    }
    uint* edge = part(manyOf(f)->edges) + 4u * blockIndex(int2(tile * 2u + quarter));
    for (uint w = 0; w < 4; ++w) edge[w] = words[w];
}

// What another tile knows of this one's lamps: for each slot of this, four bits: its slot there; or that all of the lamp's
// light arrives, or none; or that its blocks know; or that the two can't be compared.
static const uint kThereOpen = 6u, kThereDark = 7u, kThereBlocks = 8u, kThereNot = 9u;
uint thereOf(Slots mine, ManyTile t) {
    uint o = 0u;
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) {
            if (k >= mine.many) continue;
        uint v = kThereDark;
        if (mine.shared(k)) v = any(t.rest != 0u) ? kLastSlot : kThereNot;
        else {
            const uint name = tenBits(mine.names, k), lamp = (name & 127u) - 1u;
            if (name == 0u) v = kThereNot;
            else if (hasLamp(t.open, lamp)) v = kThereOpen;
            else if (hasLamp(t.part, lamp)) v = kThereBlocks;
            else if (hasLamp(t.rest, lamp)) v = kLastSlot;
            else [ForceUnroll] for (uint j = 0; j < kSlots; ++j)  // the same part, or its both
                if (slotLamp(t.slots, j) == lamp + 1u && (tenBits(t.slots, j) == name || slotPart(t.slots, j) != 2u)) v = j;
        }
        o |= v << (4u * k);
    }
    return o;
}
static const uint kSame = 0x543210u;
// The tiles that a surface's neighbours lie in, by what they know of its lamps: its own, and along a line one before and after.
struct Around {
    uint2 tile;
    uint before, after;
};
Around aroundOf(uint2 id, Slots mine, bool down) {
    Around o;
    o.tile = id / 8u, o.before = o.after = 0x999999u;
    const uint2 count = tilesOf(), place = id & 7u;
    const uint at = down ? place.y : place.x, tile = down ? o.tile.y : o.tile.x, end = down ? count.y : count.x;
    const uint2 way = down ? uint2(0, 1) : uint2(1, 0);
    if (at < 4u && tile > 0u) o.before = thereOf(mine, g.tables[tileIndex(o.tile - way)]);
    if (at > 3u && tile + 1u < end) o.after = thereOf(mine, g.tables[tileIndex(o.tile + way)]);
    return o;
}
uint thereAt(Around o, uint2 q, bool down) {
    const uint at = down ? q.y >> 3 : q.x >> 3, own = down ? o.tile.y : o.tile.x;
    return at == own ? kSame : at < own ? o.before : o.after;
}
// A neighbour's share of this surface's slot k, and what it counts.
float2 told(uint there, uint k, int2 q, uint2 light, uint heft) {
    const uint v = there >> (4u * k) & 15u;
    if (v < kSlots) return float2(shareIn(light, v), heftIn(heft, v));
    if (v == kThereOpen) return float2(1.0, 1.0);
    if (v == kThereDark) return float2(0.0, 1.0);
    return 0.0;
}

// The edges' widths about a pixel, of its tile's slots: between the four blocks about it, of those that have an edge. `spread`: where none
// of the four has, what csWidths gave them.
float widthIn(uint* edge, uint slot) { return h2f(edge[slot / 2u] >> (16u * (slot & 1u)) & 0xffffu); }
struct Widths { float of[6]; bool any_; };
Widths widthsNear(int2 p, Slots mine, bool spread = false) {
    const int2 corner = (p - 2) >> 2, last = int2(blocksOf()) - 1;
    float sum[6], heard[6], widest[6];
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) sum[k] = heard[k] = widest[k] = 0.0;
    uint* edges = part(manyOf(g.frame)->edges);
    const uint blocks = blocksOf().x * blocksOf().y;
    for (uint c = 0; c < 4; ++c) {
        const int2 q = clamp(corner + int2(c & 1u, c >> 1), 0, last);
        const uint2 t = uint2(q) / 2u;
        const ManyTile other = g.tables[tileIndex(t)];
        if (other.slots.x == 0u) continue;  // nothing is written of its edges
        const uint there = all(t == uint2(p) / 8u) ? kSame : thereOf(mine, other);
        const float2 d = 1.0 - abs((float2(p) + .5) / 4.0 - (float2(q) + .5));
        const float w = max(d.x * d.y, 1e-3);
        uint* edge = edges + 4u * blockIndex(q);
        [ForceUnroll] for (uint k = 0; k < kSlots; ++k) {
            if (k >= mine.many) continue;
            const uint v = there >> (4u * k) & 15u;
            if (v >= kSlots) continue;
            const float width = widthIn(edge, v);
            if (width > 0.0) sum[k] += w * narrowness(width), heard[k] += w;
            else if (spread) widest[k] = max(widest[k], widthIn(edge + 4u * blocks, v));
        }
    }
    Widths o;
    o.any_ = false;
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) o.of[k] = heard[k] > 0.0 ? widthBy(sum[k], heard[k]) : widest[k], o.any_ = o.any_ || o.of[k] > 0.0;
    return o;
}
// At the dark foot of a wide edge few rays meet light, and a block of 4 x 4 in which none does has no width of its own: without one its
// surfaces wouldn't hear of the light beside them, and the edge would end in steps. It takes that of the widest edge about it. But not
// where one less than half as wide goes by as well: a thing near by throws its sharp shadow into the wide one of another, and what
// is dark behind the sharp line is that thing's.
groupshared uint4 gEdges[36];
groupshared uint gThereIn[9];
[shader("compute")]
[numthreads(36, 1, 1)]
void csWidths(uint3 group : SV_GroupID, uint at : SV_GroupIndex) {
    const uint where = g.work[kWorkHead + group.x];
    const int2 tile = int2(where & 0xffffu, where >> 16), count = int2(tilesOf());
    const Slots slots = slotsOf(g.tables[tileIndex(uint2(tile))]);
    uint* edges = part(manyOf(g.frame)->edges);
    if (at < 9u) {
        const int2 q = tile + int2(at % 3u, at / 3u) - 1;
        gThereIn[at] = 0x999999u;
        if (at == 4u) gThereIn[at] = kSame;
        else if (all(q >= 0) && all(q < count)) {
            const ManyTile other = g.tables[tileIndex(uint2(q))];
            if (other.slots.x != 0u) gThereIn[at] = thereOf(slots, other);  // else nothing is written of its edges
        }
    }
    const int2 b = tile * 2 + int2(at % 6u, at / 6u) - 2;
    gEdges[at] = 0u;
    if (all(b >= 0) && all(b < count * 2)) {
        uint* edge = edges + 4u * blockIndex(b);
        gEdges[at] = uint4(edge[0], edge[1], edge[2], edge[3]);
    }
    GroupMemoryBarrierWithGroupSync();
    if (at >= 4u) return;
    const int2 mine = 2 + int2(at & 1u, at >> 1);
    uint4 words = gEdges[mine.y * 6 + mine.x];
    [ForceUnroll] for (uint k = 0; k < kSlots; ++k) {
        if (k >= slots.many || (words[k / 2u] >> (16u * (k & 1u)) & 0xffffu) != 0u) continue;
        float widest = 0.0, narrowest = 1e30;
        for (uint i = 0; i < 36u; ++i) {
            const int2 q = int2(i % 6u, i / 6u), off = q - mine;
            const uint v = gThereIn[(q.y / 2) * 3 + q.x / 2] >> (4u * k) & 15u;
            if (v >= kSlots || off.x * off.x + off.y * off.y > 9) continue;
            const float width = h2f(gEdges[i][v / 2u] >> (16u * (v & 1u)) & 0xffffu);
            if (width > 0.0) narrowest = min(narrowest, width);
            if ((gEdges[i].w >> v & 1u) != 0u) widest = max(widest, width);
        }
        if (widest > 0.0 && narrowest >= .5 * widest) words[k / 2u] |= max(f2h(widest), 1u) << (16u * (k & 1u));
    }
    uint* edge = edges + 4u * (blocksOf().x * blocksOf().y + blockIndex(tile * 2 + int2(at & 1u, at >> 1)));
    for (uint w = 0; w < 4; ++w) edge[w] = words[w];
}
uint wideAbout(int2 p, Slots mine) {
    uint o = 0u;
    uint* edges = part(manyOf(g.frame)->edges);
    for (uint b = 0; b < 9; ++b) {
        const int2 q = clamp((p >> 2) + int2(b % 3u, b / 3u) - 1, 0, int2(blocksOf()) - 1);
        const uint2 t = uint2(q) / 2u;
        const ManyTile other = g.tables[tileIndex(t)];
        if (other.slots.x == 0u) continue;
        const uint there = all(t == uint2(p) / 8u) ? kSame : thereOf(mine, other), wide = edges[4u * blockIndex(q) + 3u] & 63u;
        if (wide != 0u) [ForceUnroll] for (uint k = 0; k < kSlots; ++k) if (k < mine.many) if ((there >> (4u * k) & 15u) < kSlots && (wide >> (there >> (4u * k) & 15u) & 1u) != 0u) o |= 1u << k;
    }
    return o;
}

// A surface's plane and which of a neighbour's surfaces lies on it, as shared_rays.slang has them.
struct Plane {
    float3 flat, at3, across, down;
    float ahead, x, y, at, tolerance;
    float2 side;
};
float along(Plane m, float2 px, float depth) {
    const float aside = m.x * px.x + m.y * px.y;
    return g.frame->camera.perspective != 0.0 ? depth * (m.ahead + aside) : depth * m.ahead + aside;
}
Plane planeOf(uint2 p, uint2 key) {
    const SurfaceCamera c = g.frame->camera;
    const float2 px = float2(p) + .5;
    Plane m;
    m.flat = fromOctahedral(key.y, 14);
    m.ahead = dot(c.ahead, m.flat), m.x = dot(c.across, m.flat), m.y = dot(c.down, m.flat);
    m.at = along(m, px, asfloat(key.x));
    const float3 way = sight(c, px);
    sides(c, way, asfloat(key.x), m.flat, m.across, m.down);
    m.side = float2(length(m.across), length(m.down));
    m.at3 = c.origin + way * asfloat(key.x) + (c.perspective == 0.0 ? c.across * px.x + c.down * px.y : float3(0.0));
    m.tolerance = 1.0 / (m.side.x * 1.5 + 1e-4);
    return m;
}
bool matching(Plane m, int2 p, out uint index, out float weight) {
    const uint2 first = g.k.Load(int3(p, 0));
    const uint n = first.y >> 28;
    index = kFirstSurface;
    weight = 0.0;
    if (n == 0u) return false;
    weight = saturate(1.0 - abs(along(m, float2(p) + .5, asfloat(first.x)) - m.at) * m.tolerance);
    if (weight > 0.0 && dot(fromOctahedral(first.y, 14), m.flat) > .9) return true;
    if (n == 1u) return false;
    const uint more = g.more.Load(int3(p, 0));
    for (uint j = 0; j + 1u < n; ++j) {
        const uint2 key = g.others[more + j].xy;
        weight = saturate(1.0 - abs(along(m, float2(p) + .5, asfloat(key.x)) - m.at) * m.tolerance);
        index = more + j;
        if (weight > 0.0 && dot(fromOctahedral(key.y, 14), m.flat) > .9) return true;
    }
    return false;
}
static const float kOpen = .5, kFull = .6;  // of a window of five pixels each way, and how much of it is on the surface
static const float kEachWay = .75;         // and of its less way: one that lets by what every other pixel tells shows stripes
static const uint kCalm = 16u;

[shader("compute")]
[numthreads(8, 8, 1)]
void csAlone(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    ShadowFrame* f = g.frame;
    const uint where = g.work[kWorkHead + group.x];
    const uint2 id = uint2(where & 0xffffu, where >> 16) * 8u + lane.xy;
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const Slots slots = slotsOf(g.tables[tileIndex(id / 8u)]);
    const Widths width = widthsNear(p, slots);
    if (!width.any_) return;
    const uint wide = wideAbout(p, slots);
    const Pixel x = pixelAt(p);
    const Around rows = aroundOf(id, slots, false), columns = aroundOf(id, slots, true);
    for (uint k = 0; k < x.count; ++k) {
        const Surface s = surfaceIn(x, p, k);
        const uint2 mine = lightAt(p, s.index);
        const uint heft = heftAt(p, s.index);
        if (!s.lit || heft == 0u || mine.y >= kAlone) continue;
        const Plane m = planeOf(id, keyIn(x, k));
        float low[6], high[6], room[6], least[6], cover[6], partly[2][6], pixels[2][6];  // the last: how many its window has along each way
        float4 reach[2][6];
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                    if (j >= slots.many) continue;
            low[j] = high[j] = shareIn(mine, j), room[j] = least[j] = cover[j] = 1.0;
            float2 across = 1.0;
            if (!slots.shared(j)) {
                const CastLamp l = castLamp(f, 0u, slots.lamp(j));
                across = float2(partOf(l, m.at3, m.across / m.side.x), partOf(l, m.at3, m.down / m.side.y));
            }
            for (uint axis = 0; axis < 2; ++axis) {
                float4 r = reachOf(width.of[j] * across[axis], m.side[axis]);
                pixels[axis][j] = 1.0 + r.x + r.y + r.z + r.w;
                r.y = min(r.y, 1.0);  // no farther than two pixels are looked at
                const float holds = (2.0 + 2.0 * (r.x + r.y)) / 7.0;
                reach[axis][j] = r, room[j] *= holds, least[j] = min(least[j], holds);
            }
        }
        uint many = 1u;
        [ForceUnroll] for (uint axis = 0; axis < 2; ++axis) {
            const int2 way = axis == 0u ? int2(1, 0) : int2(0, 1);
            float all_[6];
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) all_[j] = 2.0;
            [loop] for (int t = -2; t <= 2; ++t) {
                const int2 q = p + way * t;
                if (t == 0 || any(q < 0) || any(q >= int2(size()))) continue;
                uint index;
                float w;
                if (!matching(m, q, index, w)) continue;
                const uint2 light = lightAt(q, index);
                if (light.y >= kAlone) continue;
                const uint there = axis == 0u ? thereAt(rows, uint2(q), false) : thereAt(columns, uint2(q), true), weighs = heftAt(q, index);
                ++many;
                [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                    if (j >= slots.many) continue;
                    const float2 v = told(there, j, q, light, weighs);
                    if (v.y <= 0.0) continue;
                    low[j] = min(low[j], v.x), high[j] = max(high[j], v.x);
                    all_[j] += w * (abs(t) == 1 ? reach[axis][j].x : reach[axis][j].y);
                }
            }
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j < slots.many) partly[axis][j] = all_[j] / 7.0, cover[j] *= partly[axis][j], pixels[axis][j] = max(pixels[axis][j] * all_[j] / (2.0 + 2.0 * (reach[axis][j].x + reach[axis][j].y)), 1.0);
        }
        // Its window is too small, or too little of it lies on its surface.
        uint* firsts = part(manyOf(f)->stake) + 65u * tileIndex(id / 8u);
        const uint edgeWord = part(manyOf(f)->edges)[4u * blockIndex(p >> 2) + 3u];
        uint asks = 0u, steps = 0u, crosses = 0u;
        bool row = true, column = true;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            if (j >= slots.many || width.of[j] <= 0.0 || (heft >> (5u * j) & 31u) == 0u) continue;
            if (many * (firsts[j] != 0u ? 1u : f->rays) >= (firsts[j] != 0u ? kCalm / 2u : kCalm) && high[j] - low[j] <= 2e-3 && (wide >> j & 1u) == 0u) continue;
            if (room[j] >= kOpen && least[j] >= kEachWay && cover[j] >= kFull * room[j]) continue;
            asks |= 1u << j;
            if (high[j] - low[j] > .02) crosses |= 1u << j;
            row = row && partly[0][j] >= .9, column = column && partly[1][j] >= .9;
        }
        if (asks == 0u) continue;
        const Skin skin = skinOf(f, s, spotOf(f, id, s).at);
        float gives[6], there = asfloat(part(manyOf(f)->stake)[65u * tileIndex(id / 8u) + 64u]) + kFloor;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            gives[j] = 0.0;
            if (j < slots.many) gives[j] = givesIn(slots, j, skin), there += gives[j] * shareIn(mine, j);
        }
        uint goes = row ? 1u : column ? 2u : 3u, ways = ~0u;
        float runs[6];  // how many of a line's pixels that way lie on its surface
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            runs[j] = 0.0;
            const uint k_ = wayIn(edgeWord, j);
            if ((asks >> j & 1u) == 0u || k_ == kNoWay) continue;
            runs[j] = 1.0;
            uint2 tile = id / 8u;
            uint there_ = kSame;
            float2 before = 0.0, after = 0.0;  // what the first rays say of the line on either side
            for (int t = -4; t <= 4; ++t) {
                const int2 q = p + stepOf(k_, t);
                uint index;
                float w;
                if (t == 0 || any(q < 0) || any(q >= int2(size())) || !matching(m, q, index, w)) continue;
                runs[j] += abs(t) == 4 ? .5 * w : w;
                if (any(uint2(q) / 8u != tile)) tile = uint2(q) / 8u, there_ = !any(tile != id / 8u) ? kSame : thereOf(slots, g.tables[tileIndex(tile)]);
                const uint2 light = lightAt(q, index);
                if (light.y >= kAlone) continue;
                const float2 v = told(there_, j, q, light, heftAt(q, index));
                if (v.y <= 0.0) continue;
                if (t < 0) before += float2(v.x, 1.0);
                else after += float2(v.x, 1.0);
            }
            // Where a shadow ends, the tile's way leads out of it: such a surface has to know by itself.
            if (width.of[j] < kEndsBy * m.side.x && before.y > 0.0 && after.y > 0.0 && abs(before.x / before.y - after.x / after.y) > kEnds) runs[j] = 1.0;
            ways &= ~(1u << j);
        }
        if (ways != ~0u) goes = goes == 1u ? 0u : 3u;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            if ((asks >> j & 1u) == 0u) continue;
            const bool runs_ = (ways >> j & 1u) == 0u;
            const float hears = runs_ ? runs[j] : min(goes <= 1u ? pixels[0][j] : goes == 2u ? pixels[1][j] : 1.0, 4.0);  // after four pixels their points come again
            steps |= stepsFor((needOf(gives[j], there) / countsIn(slots, j, skin)) / hears, (wide >> j & 1u) != 0u ? 7u : 5u) << (3u * j);
        }
        if (steps != 0u) listOwn(id, k | goes << 2 | steps << kRaysAt | crosses << kCrossesAt);
    }
}

// Whole light or none, by the first few of its own rays and by those it had asked before. `crosses`: the pixels about it differ, so an
// edge goes by. Then the whole is believed after sixteen, and none not before four times as many as it was to ask: a tenth of a lamp
// that a place still sees at the foot of a shadow is as much light there as twice what is there without it, and as the lamp then
// stands low, that tenth may be one of its points in fifty.
static const uint kFirstOwn = 4u;
bool settledBy(uint asked, Asked o, float before, bool crosses) {
    if (o.sent <= 0.0) return false;
    const bool none = o.arrived == 0.0, whole = o.arrived >= .9999 * o.sent;
    if (crosses) return asked == 4u * kFirstOwn && whole;
    return asked == kFirstOwn ? none && before == 0.0 || whole && before >= .9999 : asked == 2u * kFirstOwn && (none || whole);
}
void widen(int2 p, Pixel x, uint k, Surface s, inout Within to) {
    const Plane m = planeOf(uint2(p), keyIn(x, k));
    uint on = 0u;  // left, right, up, down
    [ForceUnroll] for (uint i = 0; i < 4; ++i) {
        const int2 q = p + (i < 2u ? int2(int(2u * i) - 1, 0) : int2(0, int(2u * i) - 5));
        if (any(q < 0) || any(q >= int2(size()))) continue;
        uint index;
        float w;
        if (pixelAt(q).count == 1u && surfaceIn(pixelAt(q), q, 0u).samples == 15u && matching(m, q, index, w)) on |= 1u << i;
    }
    [ForceUnroll] for (uint c = 0; c < 4; ++c)
        if ((s.seen >> c & 1u) != 0u && (on >> (c & 1u) & 1u) != 0u && (on >> (2u + (c >> 1)) & 1u) != 0u)
            to.corner[c] = float2(c & 1u, c >> 1) - s.place;
}
// A surface with none of the tile's slots: five of its lamps by what each may give it, and the others together.
Slots chosen(uint2 lamps, Skin skin, out uint steps) {
    Slots o = {};
    float weigh[5];
    uint name[5];
    [ForceUnroll] for (uint k = 0; k < kLastSlot; ++k) weigh[k] = 0.0, name[k] = 0u;
    float all = 0.0;
    while (any(lamps != 0u)) {
        uint l = nextLamp(lamps);
        float w = mayGive(g.frame, l, castLamp(g.frame, kMoments / 2u, l), skin);
        if (w <= 0.0) continue;
        all += w;
        [ForceUnroll] for (uint k = 0; k < kLastSlot; ++k) if (w > weigh[k]) {
            const float w1 = weigh[k];
            const uint l1 = name[k];
            weigh[k] = w, name[k] = l + 1u;
            w = w1, l = l1 - 1u;
            if (l1 == 0u) break;
        }
        if (w > 0.0 && l < 64u) o.rest |= lampBit(l);
    }
    [ForceUnroll] for (uint k = 0; k < kLastSlot; ++k) if (name[k] != 0u) o.names[k / 3u] |= name[k] << (10u * (k % 3u)), o.many = k + 1u;
    if (any(o.rest != 0u)) o.many = kSlots;
    // It knows of no light but these, so it takes half of theirs for what is there; and where they are asked not at all it is all of it.
    float some = 0.0;
    steps = 0u;
    [ForceUnroll] for (uint k = 0; k < kLastSlot; ++k) if (name[k] != 0u) steps |= stepsFor(needOf(weigh[k], .5 * all), 5u) << (3u * k), some += weigh[k];
    if (any(o.rest != 0u)) steps |= stepsFor(needOf(all - some, .5 * all), 5u) << (3u * kLastSlot);
    return o;
}
uint keptHeft(int2 p, uint index) { return index == kFirstSurface ? DescriptorHandle<RWTexture2D<uint>>(g.heft).Load(p) : roomFor(index) ? spareOf(index)[2] : 0u; }
// What `asked` rays of a surface's own found. Of one that shares with none, a few are put to what it had, each by the
// light it stands for. Else no: what it had is told by the part of the lamp that its place in the pattern asks, and a neighbour across
// the way that is shared along has another.
void put(Slots slots, uint j, uint firstRays, Skin skin, float2 found, uint asked, bool all_, bool along, inout uint2 light, inout uint hefts) {
    if (!all_ && found.y <= 0.0) return;  // it saw none of the lamp that way, which says nothing: what it had stays
    float v = found.y > 0.0 ? found.x / found.y : 0.0;
    if (!all_) {
        const float one = float(firstRays) * evenOf(slots, j, skin), had = asked < 8u && !along ? heftIn(hefts, j) * one : 0.0, sum = had + found.y;
        if (sum > 0.0) v = (shareIn(light, j) * had + found.x) / sum;
        hefts = hefts & ~(31u << (5u * j)) | kAsked << (5u * j);
    }
    light = light & ~inTen(1023u, j) | packShare(v, j);
}
[shader("compute")]
[numthreads(64, 1, 1)]
void csOwn() {
    ShadowFrame* f = g.frame;
    ManyLamps* m = manyOf(f);
    const uint many = min(g.work[kOwnMany], f->list);
    uint* owns = part(m->lists);
    int2 p = 0;
    uint index = 0u, what = 0u, set = 0u, left = 0u, j = 0u, asked = 0u, tried = 0u, rays = 0u, pairs = 0u, hefts = 0u;
    Spot spot = {};
    Skin skin = {};
    Slots slots = {};
    uint2 light = 0u;
    uint edgeWord = ~0u;  // of a surface that may share along an edge
    Asked o = {};
    for (;;) {
        if (left == 0u) {
            uint next;
            InterlockedAdd(g.work[kTaken], 1u, next);
            if (next >= many) break;
            const uint at = owns[2u * next];
            what = owns[2u * next + 1u];
            const uint2 px = uint2(at & 0xffffu, at >> 16);
            p = int2(px);
            const Pixel x = pixelAt(p);
            const Surface s = surfaceIn(x, p, what & 3u);
            index = s.index, spot = spotOf(f, px, s), skin = skinOf(f, s, spot.at);
            widen(p, x, what & 3u, s, spot.within);
            const ManyTile t = g.tables[tileIndex(px / 8u)];
            if ((what & kAsksAll) != 0u) {
                uint2 lamps = t.open | t.part | t.rest;
                [ForceUnroll] for (uint k = 0; k < kSlots; ++k) if (slotLamp(t.slots, k) != 0u) lamps |= lampBit(slotLamp(t.slots, k) - 1u);
                uint steps;
                slots = chosen(lamps, skin, steps), light = ~0u, set = 0u, edgeWord = ~0u, what |= steps << kRaysAt;
            } else {
                slots = slotsOf(t), light = ownLight(p, index);
                const uint goes = what >> 2 & 3u;
                set = goes <= 1u ? 16u * (px.x & 3u) + runOf(px.y) : goes == 2u ? 16u * (px.y & 3u) + runOf(px.x) : 0u;
                edgeWord = goes == 0u || goes == 3u ? part(m->edges)[4u * blockIndex(p >> 2) + 3u] : ~0u;
                hefts = keptHeft(p, index);
            }
            left = pairs = 0u;
            [ForceUnroll] for (uint k = 0; k < kSlots; ++k) if (askedBy(what >> kRaysAt, k) != 0u) left |= 1u << k;
            for (uint k = 0; k < slots.many; ++k) if (!slots.shared(k) && (slotLamp(slots.names, k) == 0u || !everFaces(f, slots.lamp(k), spot))) left &= ~(1u << k);
            [ForceUnroll] for (uint k = 0; k < kLastSlot; ++k) if (slots.part(k) == 1u && (left >> k & 3u) != 0u) left = left & ~(2u << k) | 1u << k, pairs |= 1u << k;  // the two by the same rays
            j = firstbitlow(left), asked = tried = 0u, o = {};
        }
        if (left != 0u) {
            const uint way = wayIn(edgeWord, j);
            const bool along = way != kNoWay || (what >> 2 & 3u) != 3u;
            const bool all_ = (what & kAsksAll) != 0u, shared = slots.shared(j), two = (pairs >> j & 1u) != 0u;
            const uint asks = min(max(raysOf(askedBy(what >> kRaysAt, j)), two ? raysOf(askedBy(what >> kRaysAt, j + 1u)) : 0u), 4u * f->own);
            uint lamp = shared ? drawn(slots.rest, skin, frac((float(asked) + bayer(uint2(p))) * .618034)) : slots.lamp(j);
            if (lamp < 64u) {
                const CastPoint a = pointAt(f, pointsFor(castLamp(f, 0u, lamp)), ((way == kNoWay ? set : asks * placeOn(way, uint2(p)) + runOf(lineOf(way, uint2(p)))) + tried) & (kPoints - 1u), spot);
                const float sentBefore = o.sent, arrivedBefore = o.arrived;
                askOf<false>(lamp, spot, skin, a, o);
                if (shared && o.sent > sentBefore) o.arrived = arrivedBefore + (o.arrived - arrivedBefore) / (o.sent - sentBefore), o.sent = sentBefore + 1.0;
                // Of a lamp half under the surface's horizon only the part above it is asked, by as many rays.
                ++tried;
                if (shared || o.sent > sentBefore) ++asked, ++rays;
            } else asked = asks;
            const bool crosses = !shared && (what >> kCrossesAt >> j & 1u) != 0u;
            const uint most = crosses && lamp < 64u && (o.arrived == 0.0 || asked > asks) ? min(4u * asks, kPoints) : asks;
            const bool done = asked >= most || tried >= kPoints || (asks < 64u && !shared && settledBy(asked, o, all_ || (two && shareIn(light, j) != shareIn(light, j + 1u)) ? -1.0 : shareIn(light, j), crosses));
            if (!done) continue;
            const float2 whole = float2(o.arrived, o.sent), shine = float2(o.shone, o.shines), rest = two ? max(whole - shine, 0.0) : whole;
            const uint first_ = part(m->stake)[65u * tileIndex(uint2(p) / 8u) + j] != 0u ? 1u : f->rays;
            put(slots, j, first_, skin, rest, asked, all_, along, light, hefts);
            if (two) put(slots, j + 1u, first_, skin, shine, asked, all_, along, light, hefts);
            left &= left - 1u, j = firstbitlow(left), asked = tried = 0u, o = {};
            if (left != 0u) continue;
        }
        if ((what & kAsksAll) != 0u) {
            uint k;
            InterlockedAdd(g.work[kAlones], 1u, k);
            if (k < m->aloneRoom) {
                const ManyAlone a = { slots.names, light, slots.rest };
                ((ManyAlone*)(uint64_t(g.tables) + uint64_t(m->alone)))[k] = a;
            }
            keepLight(p, index, uint2(0u, kAlone | k)), keepHeft(p, index, 0u);
            continue;
        }
        keepLight(p, index, light);
        keepHeft(p, index, hefts & 0x3fffffffu | (what >> 2 & 3u) << 30);
    }
    InterlockedAdd(g.work[kAskedRays], rays);
}

void gather<let down : bool>(uint group, uint2 lane) {
    ShadowFrame* f = g.frame;
    const uint where = g.work[kWorkHead + group];
    const uint2 id = uint2(where & 0xffffu, where >> 16) * 8u + lane;
    if (any(id >= size())) return;
    const int2 p = int2(id), way = down ? int2(0, 1) : int2(1, 0);
    const Slots slots = slotsOf(g.tables[tileIndex(id / 8u)]);
    const Widths width = widthsNear(p, slots, true);
    const Pixel x = pixelAt(p);
    const Around around = aroundOf(id, slots, down);
    for (uint k = 0; k < max(x.count, 1u); ++k) {
        const uint index = indexIn(x, k);
        const uint2 kept = down ? betweenAt(p, index) : lightAt(p, index);
        const uint heft = heftAt(p, index), goes = heft >> 30;
        uint2 result = kept;
        if (width.any_ && x.count > 0u && kept.y < kAlone && heft != 0u) {
            const Plane m = planeOf(id, keyIn(x, k));
            float4 reach[6];
            const uint ways = !down && (goes == 0u || goes == 3u) ? part(manyOf(f)->edges)[4u * blockIndex(p >> 2) + 3u] : ~0u;
            uint runs = 0u;
            float sum[6], all[6], alike[6];  // the last: how much of a neighbour's is a mean already, of a row's pixels, which counts as any other
            int far = 0;
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                    if (j >= slots.many) continue;
                float across = 1.0, aside = 1.0;
                if (!slots.shared(j)) {
                    const CastLamp l = castLamp(f, 0u, slots.lamp(j));
                    across = partOf(l, m.at3, down ? m.down / m.side.y : m.across / m.side.x);
                    if (down) aside = partOf(l, m.at3, m.across / m.side.x);
                }
                alike[j] = down ? saturate(reachOf(width.of[j] * aside, m.side.x).x) : 0.0;
                reach[j] = reachOf(width.of[j] * across, down ? m.side.y : m.side.x);
                const bool own = (heft >> (5u * j) & 31u) == kAsked;
                if (width.of[j] <= 0.0 || (own && (down ? goes != 2u : goes > 1u || wayIn(ways, j) != kNoWay))) reach[j] = 0.0;
                if (own && wayIn(ways, j) != kNoWay) runs |= 1u << j;
                far = max(far, reach[j].w > 0.0 ? 4 : reach[j].z > 0.0 ? 3 : reach[j].x > 0.0 ? 1 : 0);
                const float w = lerp(max(heftIn(heft, j), 1e-3), 1.0, alike[j]) * 2.0;
                sum[j] = shareIn(kept, j) * w, all[j] = w;
            }
            // What it asked itself is told along the edge too.
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                if ((runs >> j & 1u) == 0u) continue;
                const float mine = shareIn(kept, j), off = width.of[j] < kEndsBy * m.side.x ? kEnds : 1.0;
                uint2 tile = id / 8u;
                uint there = kSame;
                bool on = true;
                for (int i = 0; i < 8; ++i) {
                    const int t = i < 4 ? i + 1 : 3 - i;
                    if (i == 4) on = true;
                    const int2 q = p + stepOf(wayIn(ways, j), t);
                    uint near;
                    float w;
                    if (!on || any(q < 0) || any(q >= int2(size())) || !matching(m, q, near, w)) continue;
                    if (any(uint2(q) / 8u != tile)) tile = uint2(q) / 8u, there = !any(tile != id / 8u) ? kSame : thereOf(slots, g.tables[tileIndex(tile)]);
                    const uint2 light = lightAt(q, near);
                    if (light.y >= kAlone) continue;
                    const float2 v = told(there, j, q, light, heftAt(q, near));
                    on = v.y <= 0.0 || abs(v.x - mine) <= off;
                    if (on && v.y > 0.0) sum[j] += v.x * w * (abs(t) == 4 ? 1.0 : 2.0), all[j] += w * (abs(t) == 4 ? 1.0 : 2.0);
                }
            }
            if (far > 0 || runs != 0u) {
                for (int t = -far; t <= far; ++t) {
                    const int2 q = p + way * t;
                    if (t == 0 || any(q < 0) || any(q >= int2(size()))) continue;
                    uint near;
                    float w;
                    if (!matching(m, q, near, w)) continue;
                    const uint there = thereAt(around, uint2(q), down);
                    // The pass across is over the listed tiles alone: of the others nothing between is written, or asked for.
                    const uint2 light = down && there != kSame && g.tables[tileIndex(uint2(q) / 8u)].slots.x == 0u ? uint2(0u) : down ? betweenAt(q, near) : lightAt(q, near);
                    if (light.y >= kAlone) continue;
                    const uint weighs = heftAt(q, near);
                    const float4 off = select(uint4(abs(t)) == uint4(1, 2, 3, 4), float4(1.0), float4(0.0));
                    [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                        const float r = j < slots.many ? dot(reach[j], off) : 0.0;
                        if (r <= 0.0) continue;
                        float2 v = told(there, j, q, light, weighs);
                        if (v.y > 0.0) v.y = lerp(v.y, 1.0, alike[j]);
                        sum[j] += v.x * v.y * w * r, all[j] += v.y * w * r;
                    }
                }
                result = 0u;
                [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (j < slots.many) result |= packShare(sum[j] / all[j], j);
            }
        }
        if (down) keepLight(p, index, result);
        else keepBetween(p, index, result);
    }
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csAcross(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { gather<false>(group.x, lane.xy); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csDown(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { gather<true>(group.x, lane.xy); }

// Under an edge that is many times as wide as nine pixels the filter goes round once more, its pixels some apart. Every tile asks the same
// parts of the lamp, so what two rays a pixel are off by swings to and fro as an edge goes over them, six to ten pixels a swing: nine
// lie within one, and more of them don't help, but thirty cover several and are off by a third as much. A pixel counts only with the one
// as far away on the other side, or a border would shift the edge. And only as far as the share goes on as an edge of that width can: a
// round lamp's rises by 1.27 of the way over it at most, so what differs more lies past another edge, of something nearer.
static const float kRises = 1.5, kRough = .05;  // the last: what is left of the rays' unevenness
static const float kFar = 45.0;  // pixels of an edge for each that they are apart
static const float kMostFar = 4.0;
float farOf(float width, float side) {
    const float apart = min(width / (side * kFar), kMostFar);
    return apart < 1.34 ? 0.0 : apart;
}
bool goesFar(Slots slots, uint j, uint heft) { return j < slots.many && !slots.shared(j) && slots.part(j) != 2u && (heft >> (5u * j) & 31u) != kAsked; }
void gatherFar<let down : bool>(uint group, uint2 lane) {
    const uint where = g.work[kWorkHead + group];
    const uint2 id = uint2(where & 0xffffu, where >> 16) * 8u + lane;
    if (any(id >= size())) return;
    const int2 p = int2(id), way = down ? int2(0, 1) : int2(1, 0);
    const uint2 kept = read2(g.between, p), first = g.k.Load(int3(p, 0));
    uint2 result = kept;
    const Slots slots = slotsOf(g.tables[tileIndex(id / 8u)]);
    if (first.y >> 28 != 0u && kept.y < kAlone) {
        const Widths width = widthsNear(p, slots, true);
        const uint heft = heftAt(p, kFirstSurface);
        Plane m = planeOf(id, first);
        const float side = down ? m.side.y : m.side.x;
        float apart[6], sum[6], counts[6], narrowest = 1e30, most = 0.0;
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            apart[j] = goesFar(slots, j, heft) && width.of[j] > 0.0 ? farOf(width.of[j], side) : 0.0;
            if (apart[j] > 0.0) {
                apart[j] = farOf(width.of[j] * partOf(castLamp(g.frame, 0u, slots.lamp(j)), m.at3, down ? m.down / m.side.y : m.across / m.side.x), side);
                narrowest = min(narrowest, width.of[j]);
            }
            sum[j] = 2.0 * shareIn(kept, j), counts[j] = 2.0, most = max(most, apart[j]);
        }
        if (most > 0.0) {
            m.tolerance = 1.0 / max(1.5 * m.side.x, .04 * narrowest);
            uint2 tile = id / 8u;
            uint there = kSame;
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                if (apart[j] <= 0.0) continue;
                const float mine = shareIn(kept, j);
                bool goes = true;
                [loop] for (uint t = 1; t <= 4u && goes; ++t) {
                    float2 pair = 0.0;
                    float w = t == 4u ? 1.0 : 2.0;
                    const float differs = kRises * float(t) * apart[j] * side / width.of[j] + kRough;
                    [loop] for (uint end = 0; end < 2; ++end) {
                        const int2 q = p + way * int(round(float(t) * apart[j])) * (end != 0u ? 1 : -1);
                        uint near;
                        float lies;
                        if (any(q < 0) || any(q >= int2(size())) || !matching(m, q, near, lies) || near != kFirstSurface) {
                            w = 0.0;
                            break;
                        }
                        if (any(uint2(q) / 8u != tile)) tile = uint2(q) / 8u, there = all(tile == id / 8u) ? kSame : thereOf(slots, g.tables[tileIndex(tile)]);
                        const uint2 light = there != kSame && g.tables[tileIndex(tile)].slots.x == 0u ? uint2(0u) : read2(g.between, q);
                        const float2 v = light.y >= kAlone ? 0.0 : told(there, j, q, light, 0u);
                        const uint slot = there >> (4u * j) & 15u;
                        bool wide = light.y < kAlone && (slot < kSlots || v.y > 0.0);
                        if (wide && slot < kSlots && g.tables[tileIndex(tile)].slots.x != 0u) {  // not from a thin thing's shadow that lies in the wide one
                            const float there_ = widthIn(part(manyOf(g.frame)->edges) + 4u * blockIndex(q >> 2), slot);
                            wide = there_ <= 0.0 || there_ > .5 * width.of[j];
                        }
                        if (!wide) {
                            w = 0.0;
                            break;
                        }
                        if (abs(v.x - mine) > differs) {
                            w = 0.0, goes = false;
                            break;
                        }
                        pair[end] = v.x, w *= lies;
                    }
                    sum[j] += w * (pair.x + pair.y), counts[j] += 2.0 * w;
                }
                result = result & ~inTen(1023u, j) | packShare(sum[j] / counts[j], j);
            }
        }
    }
    write2(g.light, p, result);
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csFarAcross(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { gatherFar<false>(group.x, lane.xy); }
[shader("compute")]
[numthreads(8, 8, 1)]
void csFarDown(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) { gatherFar<true>(group.x, lane.xy); }

// What the filter smears of an edge, taken back. A round lamp comes out from behind a straight edge in a known way: its light starts
// as the power 1.5 of the way from where the shadow is full, and ends so. A window that reaches over the start makes light of it on the
// dark side, up to ten codes of a picture there, and shade past the end. How much that is follows from the share itself, two times over:
// from its slope and how far the window spreads, which holds whatever shape the edge has, but is noise where the edge is wide; and
// from the spread beside the edge's measured width. The less of the two is taken back, so nothing in the middle of a thin thing's
// shadow, and little where edges cross.
static const float kBends = .167, kBendsBy = .228;
float spreadOf(float4 reach) { return dot(reach, float4(1.0, 4.0, 9.0, 16.0)) / (1.0 + dot(reach, float4(1.0))); }  // its variance, in pixels
[shader("compute")]
[numthreads(8, 8, 1)]
void csShape(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    const uint where = g.work[kWorkHead + group.x];
    const uint2 id = uint2(where & 0xffffu, where >> 16) * 8u + lane.xy;
    if (any(id >= size())) return;
    const int2 p = int2(id);
    const uint2 kept = read2(g.between, p);
    const Slots slots = slotsOf(g.tables[tileIndex(id / 8u)]);
    const uint2 first = g.k.Load(int3(p, 0));
    uint soft = 0u;
    if (first.y >> 28 != 0u && kept.y < kAlone) [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
        const uint share = tenBits(kept, j);
        if (j < slots.many && !slots.shared(j) && slots.part(j) != 2u && share != 0u && share != 1023u) soft |= 1u << j;
    }
    uint2 result = kept;
    if (soft != 0u) {
        const Widths width = widthsNear(p, slots, true);
        const uint heft = heftAt(p, kFirstSurface), goes = heft >> 30;
        const Plane m = planeOf(id, first);
        // Its slope, by the pixels three to each side that go on with it.
        float2 slope[6];
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) slope[j] = 0.0;
        [ForceUnroll] for (uint way = 0; way < 2; ++way) {
            const Around around = aroundOf(id, slots, way != 0u);
            float ends[2][6], apart = 0.0;
            [ForceUnroll] for (uint side = 0; side < 2; ++side) {
                [ForceUnroll] for (uint j = 0; j < kSlots; ++j) ends[side][j] = shareIn(kept, j);
                const int2 q = p + (way != 0u ? int2(0, 3) : int2(3, 0)) * (side != 0u ? 1 : -1);
                uint near;
                float w;
                if (any(q < 0) || any(q >= int2(size())) || !matching(m, q, near, w) || near != kFirstSurface) continue;
                const uint there = thereAt(around, uint2(q), way != 0u);
                const uint2 light = there != kSame && g.tables[tileIndex(uint2(q) / 8u)].slots.x == 0u ? uint2(0u) : read2(g.between, q);
                if (light.y >= kAlone) continue;
                apart += 3.0;
                [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
                    const float2 v = told(there, j, q, light, 0u);
                    if ((there >> (4u * j) & 15u) < kSlots || v.y > 0.0) ends[side][j] = v.x;
                }
            }
            [ForceUnroll] for (uint j = 0; j < kSlots; ++j) if (apart > 0.0) slope[j][way] = (ends[1][j] - ends[0][j]) / apart;
        }
        [ForceUnroll] for (uint j = 0; j < kSlots; ++j) {
            if ((soft >> j & 1u) == 0u || width.of[j] <= 0.0) continue;
            const float dark = shareIn(kept, j), bright = 1.0 - dark;
            float2 spread = float2(spreadOf(reachOf(width.of[j], m.side.x)), spreadOf(reachOf(width.of[j], m.side.y)));
            if (goesFar(slots, j, heft)) {
                const CastLamp l = castLamp(g.frame, 0u, slots.lamp(j));
                const float2 far = float2(farOf(width.of[j] * partOf(l, m.at3, m.across / m.side.x), m.side.x), farOf(width.of[j] * partOf(l, m.at3, m.down / m.side.y), m.side.y));
                spread += 5.5 * far * far;
            }
            if ((heft >> (5u * j) & 31u) == kAsked) spread = float2(goes == 1u ? spread.x : 0.0, goes == 2u ? spread.y : 0.0);
            const float much = dot(slope[j] * slope[j], spread), low = much / (dark * dark), high = much / (bright * bright);
            const float told_ = dark * min(kBends * low * (1.0 + low), 1.0) - bright * min(kBends * high * (1.0 + high), 1.0);
            const float2 wide = spread * m.side * m.side;
            const float most = kBendsBy * 4.0 * max(wide.x, wide.y) / (width.of[j] * width.of[j]) * abs(pow(dark, -1.0 / 3.0) - pow(bright, -1.0 / 3.0));
            result = result & ~inTen(1023u, j) | packShare(dark - clamp(told_, -most, most), j);
        }
    }
    write2(g.light, p, result);
}
