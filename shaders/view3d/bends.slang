// Which points of surfaces that wear an author's shader are asked again. An author writes a hard edge, step() or frac() or a drawn line,
// and the shader is asked once a pixel, so that a pixel through which the edge goes shows one side of it alone. Here, after the authors' kernels
// have answered, each answer is compared with those of the pixels beside it on the same surface. Where it bends, which an even slope
// doesn't, the point is listed, and is worked out at up to 16 places of the pixel (material_points.slang). What lies between the pixels'
// middles is found by their second places (probeWay): a thin line is met by some of the pixels along it, and those between two of them
// are listed with them. Eight by eight pixels a group, which look at kAlong more on each side.
import palladion.shader;
import palladion.graph.material_points;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "surfaces.slang"

struct Slab { uint x; Atomic<uint> y; uint z; Atomic<uint> runs; };  // find_materials.slang's
struct Twice { uint shift, slabs, runs, asks; };  // of a material what is asked again: 1 << shift runs to a slab, its first slab and run, and whether any is
struct Bends {
    Shaded* shaded;
    uint* points;
    MaterialView* view;
    MaterialLook* looks;
    uint4* rest;            // the view's Surfaces
    uint4* others;          // the answers of a pixel's further surfaces
    uint* asked;            // askedPlace's
    Twice* twice;
    Slab* slabs;            // of what is asked again
    MaterialRun* runs;
    uint2 origin;           // px: a multiple of eight in x, y; from bit 16 on the picture's size
    uint asking;            // kLooksTwice and the rest, of all of the frame's shaders
    uint counts;            // how many shaders those are; from bit 16 on how many words lie between the counts of their runs and those of their points
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
};
[[vk::push_constant]] ConstantBuffer<Bends> g;

int2 sizeOf() { return int2(g.origin >> 16); }
bool within(int2 p) { return all(p >= 0) && all(p < sizeOf()); }
uint size() { return uint(sizeOf().x) | uint(sizeOf().y) << 16; }
uint asked(uint plane, int2 p) { return g.asked[askedPlace(plane, size(), materialTarget(p))]; }
// The group's own tile, the fifth, and those about it: what one says for all of its pixels is not written for each. All pixels asked about lie in these.
groupshared EvenTile gTiles[9];
groupshared int2 gCorner;
EvenTile tileAt(int2 p) {
    const uint2 t = uint2(p - gCorner + 8) >> 3;
    return gTiles[t.x + 3u * t.y];
}
uint askedAt(int2 p) {
    const EvenTile t = tileAt(p);
    return t.at != 0u ? t.of(uint2(p) & 7u) : asked(kAskedAt, p);
}
float4 seenAt(int2 p) {
    const EvenTile t = tileAt(p);
    return t.at != 0u ? t.seen(float2(uint2(p) & 7u)) : ofSeenWord(asked(kAskedSeen, p));
}
// And of the pixel's surface `k`, whose place among the further ones is `index`. The room for those is learned: 0 past it, where the frame is
// drawn again if an author's shader is among them.
uint askedOf(int2 p, uint k, uint index) {
    if (k == 0u) return askedAt(p);
    return index < g.view->pairs ? g.asked[askedPlace(kAskedAt, uint(sizeOf().x) | uint(sizeOf().y) << 16, kOfRest | index)] : 0u;
}

// An answer as an eye takes it (seenAnswer).
float4 seen(uint4 record) { return seenAnswer(unpackMaterial(record, float3(0.0, 0.0, 1.0))); }
// Whose surface it is: the draw, and which copy.
uint2 whose(uint triangle) {
    const Chunk chunk = chunkOf(SHADED, triangle);
    return uint2(chunk.draw, isCopy(SHADED, triangle) ? chunk.place : 0u);
}
// The answer of the same surface at the pixel `p`: of the triangle `own`, or of another one of its thing, `mine`.
bool beside(Surfaces surfaces, int2 p, uint own, uint2 mine, out float4 answer) {
    answer = 0.0;
    if (!within(p)) return false;
    const uint count = surfaceCount(surfaces, p);
    for (uint k = 0u; k < count; ++k) {
        const uint index = k == 0u ? 0u : surfaces.more.Load(int3(p, 0)) + k - 1u;
        const uint triangle = k == 0u ? surfaces.s.Load(int3(p, 0)).y : surfaces.rest[index].w;
        if (triangle != own && any(whose(triangle) != mine)) continue;
        if (askedOf(p, k, index) == 0u) return false;  // nobody has answered for it
        answer = k == 0u ? seenAt(p) : seen(g.others[index]);
        return true;
    }
    return false;
}

float most(float4 v) { return max(max(abs(v.x), abs(v.y)), max(abs(v.z), abs(v.w))); }
static const float kBend = 4.0;  // codes: less is nothing that anybody sees
// How far `here` is off the straight line between its two neighbours. One alone tells no slope from an edge.
float bend(float4 here, bool hasA, float4 a, bool hasB, float4 b) {
    const float one = max(hasA ? most(a - here) : 0.0, hasB ? most(b - here) : 0.0);
    if (!hasA || !hasB) return 127.5 * one;
    const float bent = 0.5 * most(a + b - 2.0 * here);
    return 255.0 * (one > 0.25 ? max(bent, 0.5 * one) : bent);
}

// How far along a thin line the pixels that met it lie, at most, and as many about the group are looked at.
static const uint kAlong = 6u, kAbout = 8u + 2u * kAlong;
// The first surfaces' answers from a pixel more on each side, 8 bits a part; kNothing where none is an author's.
static const uint kNothing = 0x00ffffffu, kWide = kAbout + 2u;
groupshared uint gSeen[kWide * kWide];
groupshared Atomic<uint> gParts[kAbout];  // from kAlong pixels before the group's: whose answers part
groupshared Atomic<uint> gLines[kAbout];  // and those that a thin line was met at
groupshared Atomic<uint> gApart;      // the most that two answers part by there, in codes
groupshared Atomic<uint> gAny;        // 1: one of the group's pixels is an author's; 2: some about them have answers that part
// Of the pixel at `at`, from kAlong and one before the group's.
bool near(uint2 at, out float4 v) {
    const uint w = gSeen[at.y * kWide + at.x];
    v = ofSeenWord(w);
    return w != kNothing;
}
// Whether something that no pixel about it shows was met there, which a thin line is: at its second place, or in its middle, unlike
// both sides of it.
bool lineAt(uint2 at, int2 p) {
    float4 here, a, b, c, d;
    if (!near(at, here)) return false;
    const bool hasA = near(at - uint2(1, 0), a), hasB = near(at + uint2(1, 0), b), hasC = near(at - uint2(0, 1), c), hasD = near(at + uint2(0, 1), d);
    if ((gParts[at.y - 1u].load() >> (at.x - 1u) & 1u) != 0u) {
        const float4 second = ofSeenWord(asked(kAskedSecond, p));
        bool shown = false;
        [ForceUnroll] for (uint n = 0u; n < 9u; ++n) {
            float4 v;
            shown = shown || (n != 4u && near(at + uint2(n % 3u, n / 3u) - 1u, v) && most(v - second) * 255.0 < 2.0 * kBend);
        }
        if (!shown) return true;
    }
    return (hasA && hasB && min(most(a - here), most(b - here)) * 255.0 > 2.0 * kBend) || (hasC && hasD && min(most(c - here), most(d - here)) * 255.0 > 2.0 * kBend);
}
// Whether a thin line goes by the group's pixel `t` unseen: one was met within two pixels of it, or within kAlong on both sides.
bool onLine(uint2 t) {
    static const uint kSpan = 2u * kAlong + 1u, kAll = (1u << kSpan) - 1u;
    const uint about[5] = { 1u << kAlong, 7u << (kAlong - 1u), 31u << (kAlong - 2u), 7u << (kAlong - 1u), 1u << kAlong };
    uint rows[kSpan], any_ = 0u, close = 0u;
    [ForceUnroll] for (uint r = 0u; r < kSpan; ++r) {
        rows[r] = gLines[t.y + r].load() >> t.x & kAll;
        any_ |= rows[r];
        if (r + 2u >= kAlong && r <= kAlong + 2u) close |= rows[r] & about[r + 2u - kAlong];
    }
    if (any_ == 0u) return false;
    if (close != 0u) return true;
    [ForceUnroll] for (uint r = 0u; r < kSpan; ++r) {
        uint other = 0u;
        [ForceUnroll] for (uint n = 0u; n < 3u; ++n)
            if (r + n >= 1u && r + n <= kSpan) other |= reversebits(rows[kSpan - r - n]) >> (32u - kSpan);
        if ((rows[r] & (other | other << 1 | other >> 1)) != 0u) return true;
    }
    return false;
}

// A point that bends. `of`: kAskedAt's of the surface `k` of the pixel.
struct Bent {
    uint word, code, how;  // where the point is, whose, and strengthOf
    bool is;
};
// `strength`: in codes.
Bent bentOf(uint of, int2 p, float strength) {
    Bent b;
    b.word = (of & ~(kParts | kByLook)) - 1u, b.code = g.looks[(of & kByLook) != 0u ? b.word : g.points[b.word + 1u] & 0x7fffffffu].code;
    // Two answers that bend alike don't lose their places at one moment, but one after another.
    b.how = strengthOf(strength, 1.5 * frac(52.9829189 * frac(dot(float2(p), float2(0.06711056, 0.00583715)))) - 0.75);
    b.is = g.twice[b.code].asks != 0u;
    return b;
}
uint* bentCounts() { return (uint*)g.view + (g.view->againListed + (g.counts & 0xffffu)); }
uint* howCounts(uint code) { return bentCounts() + ((g.counts & 0xffffu) + kStrengths * code); }
// `all`: its answers part, or a line may pass between the places asked first.
void list(Bent b, uint place, uint of, int2 p, uint k, Surface s, bool all, float4 here) {
    const uint room = g.view->againRoom;
    if (place >= room) return;  // the frame is drawn again
    uint* entry = g.points + (g.view->again + kAgainWords * (room * ((g.counts & 0xffffu) + b.code) + place));
    entry[0] = (of & kByLook) != 0u ? materialPlace(p, k) : b.word, entry[2] = seenWord(here);
    entry[1] = ((of & kParts) != 0u ? kSurelyParts : 0u) | withOdd(withStrength(againWord(s.samples, countbits(s.seen) == countbits(s.samples) ? 0u : 1u + firstbitlow(s.seen), all), b.how), ((p.x ^ p.y) & 1) != 0);
}
void listAlone(Bent b, uint of, int2 p, uint k, Surface s, bool all, float4 here) {
    if (!b.is) return;
    ((Atomic<uint>*)(howCounts(b.code) + b.how / 16u))->add(1u);
    list(b, ((Atomic<uint>*)(bentCounts() + b.code))->add(1u), of, p, k, s, all, here);
}
// The pixels of a group are counted at once, since a list's one number is what all groups wait for: those whose first surface wears what the most
// of them do, or nearly: the material of the lowest number.
groupshared Atomic<uint> gCode, gBent[2], gHow[kStrengths];
groupshared uint gPlace;

// From how strong a bend on, in half octaves from 4 codes, a film's points have 16 places where nothing bounds them: 24 codes, of which they leave
// two thirds of one, as 8 leave of the half. More places than that nobody sees.
static const float kEnough = 5.17;
// How many places in all are given to the material `code`: those of its first answers, and what can be had for a part of a millisecond, `origin.y`:
// so a cheap one keeps all of its edges, and a dear one that is small in the picture.
float placesGiven(uint code) {
    const uint codes = g.counts & 0xffffu;
    const uint runs = ((uint*)g.view)[g.view->listed - (g.counts >> 16) - codes + code];
    return float(kRunPoints * runs) * ((g.asking & kLooksTwice) != 0u ? 0.5 : 1.0) + float(g.origin.y);  // the second places are half as many
}
// From how strong a bend on they have 16 of them each: kEnough where there are enough for that.
float strongest(uint code) {
    if ((g.asking & kBounded) == 0u) return 0.0;
    uint* counts = (uint*)g.view + (g.view->againListed + 2u * (g.counts & 0xffffu) + kStrengths * code);
    const float given = placesGiven(code), enough = kEnough;
    float before = 0.0;
    [loop] for (float from = enough; from < float(kStrengths) + 7.0; from += 1.0) {
        float all = 0.0;
        [loop] for (uint n = 0u; n < kStrengths; ++n) all += float(counts[n]) * float(min(placesFrom(float(n) + 0.5, from), (g.asking & kFewPlaces) != 0u ? 8u : 16u));
        if (all <= given) return from == enough ? enough : from - (given - all) / max(before - all, 1.0);
        before = all;
    }
    return float(kStrengths) + 6.0;
}
groupshared float gFrom;
static const uint kPickAcross = 1024u;  // materials.cpp's
// The points of the material `origin.x` that bend, sixty-four a group, once all are listed: those that are asked again go to its list, with how many
// places they have, and into runs.
[shader("compute")]
[numthreads(64, 1, 1)]
void csPick(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const uint code = g.origin.x, codes = g.counts & 0xffffu, room = g.view->againRoom;
    uint* counts = (uint*)g.view + g.view->againListed;
    const uint at = 64u * (group.x + kPickAcross * group.y) + i, all = min(counts[codes + code], room);
    if (at - i >= all) return;
    if (i == 0u) gFrom = strongest(code);
    GroupMemoryBarrierWithGroupSync();
    if (at >= all) return;
    uint* from = g.points + (g.view->again + kAgainWords * (room * (codes + code) + at));
    const uint word = from[1], most = placesFrom(float(strengthIn(word)) / 16.0, gFrom);
    if (most == 0u) return;
    const uint place = ((Atomic<uint>*)(counts + code))->add(1u);
    uint* to = g.points + (g.view->again + kAgainWords * (room * code + place));
    // Where there are too few places, one that a line may go by has the first four alone unless they show it, or the line is a strong one: one that is
    // a quarter of a pixel wide meets them or the middle.
    const bool all_ = (word & kSurelyParts) != 0u || float(strengthIn(word)) / 16.0 >= 2.0 * gFrom - kEnough;
    to[0] = from[0], to[1] = withPlaces(all_ ? word : withoutAll(word), most), to[2] = from[2];
    if (place % kAgainRun != 0u) return;
    const Twice twice = g.twice[code];
    const uint next = place / kAgainRun;
    const MaterialRun one = { next, kAgain | code };
    g.runs[twice.runs + next] = one;
    Slab* slab = g.slabs + (twice.slabs + (next >> twice.shift));
    slab->runs.add(1u);
    if ((next & 63u) == 0u) slab->y.add(1u);
}

// Whether nothing bends between the group's tile and the one on its left, right, upper or lower side: both are even, and go on alike.
bool goesOn(uint side) {
    const bool down = side >= 2u, after = (side & 1u) != 0u;
    const int2 way = down ? int2(0, after ? 1 : -1) : int2(after ? 1 : -1, 0);
    if (!within(gCorner + 8 * way)) return true;
    const EvenTile mine = gTiles[4], other = gTiles[4 + way.x + 3 * way.y];
    if (mine.at == 0u || other.at == 0u) return false;
    [ForceUnroll] for (uint end = 0u; end < 2u; ++end) {  // both are planes: what holds at the border's ends holds between them
        const float along = 7.0 * float(end), last = after ? 8.0 : -1.0, first = after ? 0.0 : 7.0;
        if (255.0 * most(mine.seen(down ? float2(along, last) : float2(last, along)) - other.seen(down ? float2(along, first) : float2(first, along))) > 2.0 * (kBend - 2.0 * kEvenOff)) return false;
    }
    return true;
}

// Whether two answers of a pixel part there (partedPlace).
bool parted(int2 corner, uint k) {
    const int2 p = corner + 8 * (int2(k % 3u, k / 3u) - 1);
    return within(p) && g.asked[partedPlace(size(), materialTarget(p))] != 0u;
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csBends(uint3 group : SV_GroupID, uint3 t : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const int2 corner = int2((g.origin & 0xffffu) + 8u * group.xy), p = corner + int2(t.xy);
    if (i < kAbout) gParts[i].store(0u), gLines[i].store(0u);
    if (i == 0u) gCorner = corner, gAny.store(0u), gApart.store(0u), gCode.store(~0u), gBent[0].store(0u), gBent[1].store(0u);
    if (i < kStrengths) gHow[i].store(0u);
    if (i < 9u) {
        const int2 q = corner + 8 * (int2(i % 3u, i / 3u) - 1);
        gTiles[i] = {};
        if (within(q)) gTiles[i] = readEvenTile(g.asked, size(), materialTarget(q));
    }
    GroupMemoryBarrierWithGroupSync();
    if (i < 4u && !goesOn(i)) gAny.or(4u);
    if (i < 9u && (g.asking & kLooksTwice) != 0u && parted(corner, i)) gAny.or(2u);
    GroupMemoryBarrierWithGroupSync();
    if (gAny.load() == 0u) return;
    GroupMemoryBarrierWithGroupSync();  // before what follows writes what this one read
    const Surfaces surfaces = { g.rest, g.k, g.s, g.more };
    const bool is = within(p);
    const uint count = is ? surfaceCount(surfaces, p) : 0u;
    if (count > 1u || (is && askedAt(p) != 0u)) gAny.or(1u);
    GroupMemoryBarrierWithGroupSync();
    const uint any_ = gAny.load();
    if ((any_ & 1u) == 0u) return;
    // Near answers that part a line's other ends are looked for: more of them.
    const uint side = (any_ & 2u) != 0u ? kWide : 10u, off = (kWide - side) / 2u;
    for (uint n = i; n < side * side; n += 64u) {
        const uint2 at = uint2(n % side, n / side) + off;
        const int2 q = corner - int(kAlong + 1u) + int2(at);
        uint w = kNothing;
        const uint of = within(q) ? askedAt(q) : 0u;
        if (of != 0u) w = seenWord(seenAt(q)), w -= w == kNothing ? 1u : 0u;
        gSeen[at.y * kWide + at.x] = w;
        if ((of & kParts) == 0u || any(at == 0u) || any(at > kAbout)) continue;
        gParts[at.y - 1u].or(1u << (at.x - 1u));
        gApart.max(uint(255.0 * most(ofSeenWord(asked(kAskedSecond, q)) - ofSeenWord(w))));
    }
    GroupMemoryBarrierWithGroupSync();
    if ((any_ & 2u) != 0u)
        for (uint n = i; n < kAbout * kAbout; n += 64u) {
            const uint2 at = uint2(n % kAbout, n / kAbout);
            if (lineAt(at + 1u, corner - int(kAlong) + int2(at))) gLines[at.y].or(1u << at.x);
        }
    GroupMemoryBarrierWithGroupSync();
    const uint word = count != 0u ? askedAt(p) : 0u;
    bool line = false, flat = count == 0u;
    if (word != 0u) {
        line = (word & kParts) != 0u || ((any_ & 2u) != 0u && onLine(t.xy));
        if (count == 1u && !line) {  // most are as those beside them, whosever they are
            float4 here, a, b, c, d;
            const uint2 at = t.xy + kAlong + 1u;
            near(at, here);
            const bool hasA = near(at - uint2(1, 0), a), hasB = near(at + uint2(1, 0), b), hasC = near(at - uint2(0, 1), c), hasD = near(at + uint2(0, 1), d);
            flat = hasA && hasB && hasC && hasD && max(bend(here, true, a, true, b), bend(here, true, c, true, d)) < kBend - 1.0;
        }
    }
    Bent first = {};
    Surface own = {};
    float4 shown = 0.0;
    for (uint k = 0u; k < count && !flat; ++k) {
        const Surface s = surfaceAt(surfaces, p, k);
        const uint of = k == 0u ? word : askedOf(p, k, s.index);
        if (of == 0u) continue;
        const uint2 mine = whose(s.triangle);
        const float4 here = k == 0u ? seenAt(p) : seen(g.others[s.index]);
        float4 a, b, c, d;
        const bool hasA = beside(surfaces, p - int2(1, 0), s.triangle, mine, a), hasB = beside(surfaces, p + int2(1, 0), s.triangle, mine, b);
        const bool hasC = beside(surfaces, p - int2(0, 1), s.triangle, mine, c), hasD = beside(surfaces, p + int2(0, 1), s.triangle, mine, d);
        const bool sure = (k == 0u && line) || (!hasA && !hasB && !hasC && !hasD);  // or nothing tells of it
        const float bent = max(bend(here, hasA, a, hasB, b), bend(here, hasC, c, hasD, d));
        if (!sure && bent < kBend) continue;
        // A line that no answer here has met is as strong as what was met of it near by.
        const Bent it = bentOf(of, p, !sure ? bent : k == 0u && line ? max(bent, float(gApart.load())) : max(bent, 24.0));
        if (k == 0u) first = it, own = s, shown = here;
        else listAlone(it, of, p, k, s, (of & kParts) != 0u, here);
    }
    if (first.is) gCode.min(first.code);
    GroupMemoryBarrierWithGroupSync();
    const bool together = first.is && first.code == gCode.load();
    if (together) gBent[i / 32u].or(1u << (i & 31u)), gHow[first.how / 16u].add(1u);
    GroupMemoryBarrierWithGroupSync();
    const uint2 bits = uint2(gBent[0].load(), gBent[1].load());
    if (all(bits == 0u)) return;
    if (i == 0u) gPlace = ((Atomic<uint>*)(bentCounts() + gCode.load()))->add(countbits(bits.x) + countbits(bits.y));
    if (i < kStrengths && gHow[i].load() != 0u) ((Atomic<uint>*)(howCounts(gCode.load()) + i))->add(gHow[i].load());
    GroupMemoryBarrierWithGroupSync();
    const uint before = countbits(bits.x & (i < 32u ? (1u << i) - 1u : ~0u)) + (i < 32u ? 0u : countbits(bits.y & ((1u << (i - 32u)) - 1u)));
    if (together) list(first, gPlace + before, word, p, 0u, own, line, shown);
    else if (first.is) listAlone(first, word, p, 0u, own, line, shown);
}
