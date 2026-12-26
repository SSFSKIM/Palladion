// Which points of painted surfaces are asked again. An author writes a hard edge, step() or frac() or a drawn line, and the surface's
// shader is asked once a pixel, so that a pixel through which the edge goes shows one side of it alone. Here each answer is compared
// with those of the pixels beside it on the same surface: where it bends, which an even slope doesn't, the point is listed, and is
// worked out at up to 16 places of the pixel (material_points.slang). Over the runs that find_materials.slang lists, after the
// authors' kernels have answered for them.
import palladion.shader;
import palladion.graph.material_points;
#include "palladion/msaa.slang"
#include "scene_types.slang"
#include "half16.slang"
#define SHADED g.shaded
#include "shade.slang"
#include "surfaces.slang"

struct Slab { uint x; Atomic<uint> y; uint z; Atomic<uint> runs; };  // find_materials.slang's
struct Bends {
    Shaded* shaded;
    uint* points;
    MaterialRun* runs;      // the slab's first
    Slab* slab;             // its own dispatch
    MaterialView* view;
    uint4* rest;            // the view's Surfaces
    uint4* others;          // the answers of a pixel's further surfaces
    Slab* slabs;            // of what is asked again: the material's first
    MaterialRun* again;     // likewise its first run
    uint* marks;            // where a pixel's two answers part
    uint code, shift;       // whose slabs they are, and 1 << shift runs to one of what is asked again
    uint told;              // the material's Code::reads
    uint size;              // px: the width, and the height from bit 16 on
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<uint4>> first;  // the answers of the first
};
[[vk::push_constant]] ConstantBuffer<Bends> g;

int2 sizeOf() { return int2(g.size & 0xffffu, g.size >> 16); }
Surfaces surfacesOf() { const Surfaces v = { g.rest, g.k, g.s, g.more }; return v; }

float4 seen(uint4 record) {
    const MaterialRecord r = unpackMaterial(record, float3(0.0, 0.0, 1.0));
    return seenAnswer(r.emitted, !r.shown, r.opacity);
}
// Whose surface it is: the draw, and which copy.
uint2 whose(uint triangle) {
    const Chunk chunk = chunkOf(SHADED, triangle);
    return uint2(chunk.draw, isCopy(SHADED, triangle) ? chunk.place : 0u);
}
// The answer of the same surface at the pixel `p`.
bool beside(Surfaces surfaces, int2 p, uint2 mine, out float4 answer) {
    answer = 0.0;
    if (any(p < 0) || any(p >= sizeOf())) return false;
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
// In codes: less is nothing that anybody sees, and up to the second a pixel's error is as small with four places.
static const float kBend = 4.0, kFew = 24.0;
// How far `here` is off the straight line between its two neighbours. One alone tells no slope from an edge.
float bend(float4 here, bool hasA, float4 a, bool hasB, float4 b) {
    const float x = hasA ? most(a - here) : 0.0, y = hasB ? most(b - here) : 0.0, one = max(x, y);
    if (hasA && hasB) {
        const float bent = 0.5 * most(a + b - 2.0 * here);
        return one > 0.25 ? max(bent, 0.5 * one) : bent;
    }
    return 0.5 * one;
}
// Whether one of the pixels about `p` has two answers that part (probeWay): the pixel itself, those beside it and corner to corner, and
// the next after those beside it, which is as far as a thin line goes unseen by any.
bool parts(int2 p) {
    const uint around[5] = { 0x4u, 0xeu, 0x1fu, 0xeu, 0x4u };  // of five pixels in a row, two to the left on
    const uint across = (uint(sizeOf().x) + 31u) / 32u;
    uint met = 0u;
    [ForceUnroll] for (int y = 0; y < 5; ++y) {
        const int row = p.y + y - 2;
        if (row < 0 || row >= sizeOf().y) continue;
        const uint* words = g.marks + uint(row) * across;
        const uint at = uint(p.x) / 32u, bit = uint(p.x) & 31u;
        uint five = bit < 2u ? words[at] << (2u - bit) : words[at] >> (bit - 2u);
        if (bit < 2u && at > 0u) five |= words[at - 1u] >> (30u + bit);
        if (bit > 29u && at + 1u < across) five |= words[at + 1u] << (34u - bit);
        met |= five & around[y];
    }
    return met != 0u;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csBends(uint3 group : SV_GroupID, uint i : SV_GroupIndex) {
    const uint n = group.x + 64u * group.y;
    if (n >= g.slab->runs.load()) return;
    const MaterialRun run = g.runs[n];
    if (i >= run.count) return;
    const uint at = run.first + i * (materialPointWords(g.told & 255u) + arrivingWords(g.told));
    uint* from = g.points + at;
    // Its pixel, from where it is.
    const float3 to = asfloat(uint3(from[2], from[3], from[4])) - g.view->origin;
    const float3 across = g.view->across, down = g.view->down, axis = cross(down, across);
    const float depth = dot(to, axis) / dot(g.view->ahead, axis);
    const float3 aside = (to - g.view->ahead * depth) / (g.view->perspective != 0.0 ? depth : 1.0);
    const float3 u = cross(down, axis), v = cross(axis, across);
    const int2 p = int2(floor(float2(dot(aside, u) / dot(across, u), dot(aside, v) / dot(down, v))));
    if (any(p < 0) || any(p >= sizeOf())) return;
    const Surfaces surfaces = surfacesOf();
    const uint count = surfaceCount(surfaces, p), target = from[0];
    Surface s = {};
    uint k = 0u;
    for (; k < count; ++k) {
        s = surfaceAt(surfaces, p, k);
        if (target == (k == 0u ? materialTarget(p) : kOfRest | s.index)) break;
    }
    if (k >= count) return;
    const float4 here = seen(k == 0u ? g.first.Load(int3(p, 0)) : g.others[s.index]);
    const bool parted = parts(p);
    float4 a, b, c, d;
    // Most pixels are as those beside them, whosever they are.
    if (!parted && count == 1u && all(p > 0) && all(p + 1 < sizeOf())) {
        a = seen(g.first.Load(int3(p - int2(1, 0), 0))), b = seen(g.first.Load(int3(p + int2(1, 0), 0)));
        c = seen(g.first.Load(int3(p - int2(0, 1), 0))), d = seen(g.first.Load(int3(p + int2(0, 1), 0)));
        if (max(max(most(a - here), most(b - here)), max(most(c - here), most(d - here))) * 255.0 < kBend) return;
    }
    const uint2 mine = whose(s.triangle);
    const bool hasA = beside(surfaces, p - int2(1, 0), mine, a), hasB = beside(surfaces, p + int2(1, 0), mine, b);
    const bool hasC = beside(surfaces, p - int2(0, 1), mine, c), hasD = beside(surfaces, p + int2(0, 1), mine, d);
    const bool alone = !hasA && !hasB && !hasC && !hasD;
    const float bent = 255.0 * max(bend(here, hasA, a, hasB, b), bend(here, hasC, c, hasD, d));
    if (!parted && !alone && bent < kBend) return;
    uint* counts = (uint*)g.view + (g.view->againListed + g.code);
    const uint place = ((Atomic<uint>*)counts)->add(1u), room = g.view->againRoom;
    if (place >= room) return;  // the frame is drawn again
    uint* entry = g.points + (g.view->again + 2u * (room * g.code + place));
    entry[0] = at, entry[1] = againWord(s.samples, countbits(s.seen) == countbits(s.samples) ? 0u : 1u + firstbitlow(s.seen), !parted && !alone && bent < kFew);
    if (place % kRunPoints != 0u) return;
    const uint next = place / kRunPoints;
    const MaterialRun one = { next, kAgain | g.code };
    g.again[next] = one;
    Slab* slab = g.slabs + (next >> g.shift);
    slab->runs.add(1u);
    if ((next & 63u) == 0u) slab->y.add(1u);
}
