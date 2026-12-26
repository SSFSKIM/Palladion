// Which points of surfaces that wear an author's shader are asked again. An author writes a hard edge, step() or frac() or a drawn line,
// and the shader is asked once a pixel, so that a pixel through which the edge goes shows one side of it alone. Here, after the authors' kernels
// have answered, each answer is compared with those of the pixels beside it on the same surface. Where it bends, which an even slope
// doesn't, the point is listed, and is worked out at up to 16 places of the pixel (material_points.slang). What lies between the pixels'
// middles is found by their second places (probeWay): a thin line is met by some of the pixels along it, and those between two of them
// are listed with them. Eight by eight pixels a group, which look at four more on each side.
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
    uint* asked;            // writeAsked's
    Twice* twice;
    Slab* slabs;            // of what is asked again
    MaterialRun* runs;
    uint2 origin;           // px: a multiple of eight in x, y; from bit 16 on the picture's size
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<uint4>> first;  // the answers of the first
};
[[vk::push_constant]] ConstantBuffer<Bends> g;

int2 sizeOf() { return int2(g.origin >> 16); }
bool within(int2 p) { return all(p >= 0) && all(p < sizeOf()); }
uint askedAt(int2 p) { return g.asked[uint(p.y) * uint(sizeOf().x) + uint(p.x)]; }

// An answer as an eye takes it (seenAnswer).
float4 seen(uint4 record) { return seenAnswer(unpackMaterial(record, float3(0.0, 0.0, 1.0))); }
// Whose surface it is: the draw, and which copy.
uint2 whose(uint triangle) {
    const Chunk chunk = chunkOf(SHADED, triangle);
    return uint2(chunk.draw, isCopy(SHADED, triangle) ? chunk.place : 0u);
}
// The answer of the same surface at the pixel `p`.
bool beside(Surfaces surfaces, int2 p, uint2 mine, out float4 answer) {
    answer = 0.0;
    if (!within(p)) return false;
    const uint count = surfaceCount(surfaces, p);
    for (uint k = 0u; k < count; ++k) {
        const uint index = k == 0u ? 0u : surfaces.more.Load(int3(p, 0)) + k - 1u;
        const uint triangle = k == 0u ? surfaces.s.Load(int3(p, 0)).y : surfaces.rest[index].w;
        if (any(whose(triangle) != mine)) continue;
        answer = seen(k == 0u ? g.first.Load(int3(p, 0)) : g.others[index]);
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

// The first surfaces' answers from five pixels before the group's to five after, 8 bits a part; kNothing where none is an author's.
static const uint kNothing = 0x00ffffffu, kWide = 18u;
groupshared uint gSeen[kWide * kWide];
groupshared Atomic<uint> gParts[16];  // from four pixels before the group's: whose answers part
groupshared Atomic<uint> gLines[16];  // and those that a thin line was met at
groupshared Atomic<uint> gAny;        // 1: one of the group's pixels is an author's; 2: some about them have answers that part
uint packedSeen(float4 v) {
    const uint w = seenWord(v);
    return w == kNothing ? w - 1u : w;
}
// Of the pixel at `at`, from five before the group's.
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
        const float4 second = ofSeenWord(g.asked[uint(sizeOf().x) * uint(sizeOf().y + p.y) + uint(p.x)]);
        bool shown = false;
        [ForceUnroll] for (uint n = 0u; n < 9u; ++n) {
            float4 v;
            shown = shown || (n != 4u && near(at + uint2(n % 3u, n / 3u) - 1u, v) && most(v - second) * 255.0 < 2.0 * kBend);
        }
        if (!shown) return true;
    }
    return (hasA && hasB && min(most(a - here), most(b - here)) * 255.0 > 2.0 * kBend) || (hasC && hasD && min(most(c - here), most(d - here)) * 255.0 > 2.0 * kBend);
}
// Whether a thin line goes by the group's pixel `t` unseen: one was met within two pixels of it, or within four on both sides.
bool onLine(uint2 t) {
    const uint about[5] = { 0x010u, 0x038u, 0x07cu, 0x038u, 0x010u };
    uint rows[9], any_ = 0u, close = 0u;
    [ForceUnroll] for (uint r = 0u; r < 9u; ++r) {
        rows[r] = gLines[t.y + r].load() >> t.x & 0x1ffu;
        any_ |= rows[r];
        if (r >= 2u && r <= 6u) close |= rows[r] & about[r - 2u];
    }
    if (any_ == 0u) return false;
    if (close != 0u) return true;
    [ForceUnroll] for (uint r = 0u; r < 9u; ++r) {
        uint other = 0u;
        [ForceUnroll] for (uint n = 0u; n < 3u; ++n)
            if (r + n >= 1u && r + n <= 9u) other |= reversebits(rows[9u - r - n]) >> 23;
        if ((rows[r] & (other | other << 1 | other >> 1)) != 0u) return true;
    }
    return false;
}

// `asked`: writeAsked's of the surface `k` of the pixel. `all`: its answers part, or a line may pass between the places asked first.
void list(uint asked, int2 p, uint k, Surface s, bool all, float4 here) {
    const bool byLook = (asked & kByLook) != 0u;
    const uint word = (asked & ~(kParts | kByLook)) - 1u, code = g.looks[byLook ? word : g.points[word + 1u] & 0x7fffffffu].code;
    const Twice twice = g.twice[code];
    if (twice.asks == 0u) return;
    uint* counts = (uint*)g.view + (g.view->againListed + code);
    const uint place = ((Atomic<uint>*)counts)->add(1u), room = g.view->againRoom;
    if (place >= room) return;  // the frame is drawn again
    uint* entry = g.points + (g.view->again + kAgainWords * (room * code + place));
    entry[0] = byLook ? materialPlace(p, k) : word, entry[2] = seenWord(here), entry[1] = againWord(s.samples, countbits(s.seen) == countbits(s.samples) ? 0u : 1u + firstbitlow(s.seen), all);
    if (place % kRunPoints != 0u) return;
    const uint next = place / kRunPoints;
    const MaterialRun one = { next, kAgain | code };
    g.runs[twice.runs + next] = one;
    Slab* slab = g.slabs + (twice.slabs + (next >> twice.shift));
    slab->runs.add(1u);
    if ((next & 63u) == 0u) slab->y.add(1u);
}

[shader("compute")]
[numthreads(8, 8, 1)]
void csBends(uint3 group : SV_GroupID, uint3 t : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const int2 corner = int2((g.origin & 0xffffu) + 8u * group.xy), p = corner + int2(t.xy);
    if (i < 16u) gParts[i].store(0u), gLines[i].store(0u);
    if (i == 0u) gAny.store(0u);
    GroupMemoryBarrierWithGroupSync();
    const Surfaces surfaces = { g.rest, g.k, g.s, g.more };
    const bool is = within(p);
    const uint count = is ? surfaceCount(surfaces, p) : 0u;
    [ForceUnroll] for (uint n = 0u; n < 4u; ++n) {
        const uint2 at = t.xy + 8u * uint2(n & 1u, n >> 1);
        const int2 q = corner - 4 + int2(at);
        const uint word = within(q) ? askedAt(q) : 0u;
        if ((word & kParts) != 0u) gParts[at.y].or(1u << at.x), gAny.or(2u);
        if (word != 0u && all(q >= corner) && all(q < corner + 8)) gAny.or(1u);
    }
    if (count > 1u) gAny.or(1u);
    GroupMemoryBarrierWithGroupSync();
    const uint any_ = gAny.load();
    if ((any_ & 1u) == 0u) return;
    // Near answers that part a line's other ends are looked for: more of them.
    const uint side = (any_ & 2u) != 0u ? kWide : 10u, off = (kWide - side) / 2u;
    for (uint n = i; n < side * side; n += 64u) {
        const uint2 at = uint2(n % side, n / side) + off;
        const int2 q = corner - 5 + int2(at);
        gSeen[at.y * kWide + at.x] = within(q) && askedAt(q) != 0u ? packedSeen(seen(g.first.Load(int3(q, 0)))) : kNothing;
    }
    GroupMemoryBarrierWithGroupSync();
    if ((any_ & 2u) != 0u)
        [ForceUnroll] for (uint n = 0u; n < 4u; ++n) {
            const uint2 at = t.xy + 8u * uint2(n & 1u, n >> 1);
            if (lineAt(at + 1u, corner - 4 + int2(at))) gLines[at.y].or(1u << at.x);
        }
    GroupMemoryBarrierWithGroupSync();
    if (count == 0u) return;
    const uint word = askedAt(p);
    bool line = false;
    if (word != 0u) {
        line = (word & kParts) != 0u || ((any_ & 2u) != 0u && onLine(t.xy));
        if (count == 1u && !line) {  // most are as those beside them, whosever they are
            float4 here, a, b, c, d;
            const uint2 at = t.xy + 5u;
            near(at, here);
            const bool hasA = near(at - uint2(1, 0), a), hasB = near(at + uint2(1, 0), b), hasC = near(at - uint2(0, 1), c), hasD = near(at + uint2(0, 1), d);
            if (hasA && hasB && hasC && hasD && max(bend(here, true, a, true, b), bend(here, true, c, true, d)) < kBend - 1.0) return;
        }
    }
    for (uint k = 0u; k < count; ++k) {
        const Surface s = surfaceAt(surfaces, p, k);
        const uint of = k == 0u ? word : g.asked[2u * uint(sizeOf().x) * uint(sizeOf().y) + s.index];
        if (of == 0u) continue;
        const uint2 mine = whose(s.triangle);
        const float4 here = seen(k == 0u ? g.first.Load(int3(p, 0)) : g.others[s.index]);
        float4 a, b, c, d;
        const bool hasA = beside(surfaces, p - int2(1, 0), mine, a), hasB = beside(surfaces, p + int2(1, 0), mine, b);
        const bool hasC = beside(surfaces, p - int2(0, 1), mine, c), hasD = beside(surfaces, p + int2(0, 1), mine, d);
        const bool sure = (k == 0u && line) || (!hasA && !hasB && !hasC && !hasD);  // or nothing tells of it
        const float bent = max(bend(here, hasA, a, hasB, b), bend(here, hasC, c, hasD, d));
        if (sure || bent >= kBend) list(of, p, k, s, (of & kParts) != 0u || (k == 0u && line), here);
    }
}
