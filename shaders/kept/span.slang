//! targets spirv
// engine.light_span: what two instants of light say of the time between them, once for every frame there, in the picture of the one
// that was made later. By tile and part of the light: where the two differ in as many as `seeds` pixels by as much as an edge that
// goes by, and what lies between such tiles. Two keys that agree on a place don't prove the time between: a strip of sun over a thing
// that runs through it is dark at both and was lit meanwhile. But where the strip was and where it is they differ, on both
// sides, so all between places that differ is asked too: the map is grown by a reach and shrunk again. What passes wholly between the
// two marks tiles before that (between.slang).
#include "there.slang"

struct Span {
    uint nodes, round;     // the later key's: of its lamps; whether both have the light from all round
    uint reach, seeds;     // tiles; pixels of a tile
    float differs;         // of a lamp or of a part of the light from all round
    uint places, pad1, pad2;
    Finder find;           // from the later key's picture, whose surfaces are here, to the other's, key 0; key 1 is its own
};
struct Push {
    Span* f;
    Tables* t;         // key 0: the other one's light; key 1: this one's own
    uint* map;
    uint* grown;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kFindAt = 32u;  // of Span::find, whose address Slang takes of no field
Finder* finder() { return (Finder*)(uint64_t(g.f) + kFindAt); }
uint2 size() { return uint2(finder()->camera.width, finder()->camera.height); }
uint2 tiles() { return (size() + 7u) / 8u; }

static const uint kRoundAt = kMostNodes * kLampsOfNode;
groupshared uint differ[kRoundAt + 1u];

[shader("compute")]
[numthreads(8, 8, 1)]
void csHold(uint3 id : SV_DispatchThreadID, uint3 tile : SV_GroupID, uint lane : SV_GroupIndex) {
    if (lane <= kRoundAt) differ[lane] = 0u;
    GroupMemoryBarrierWithGroupSync();
    Span* f = g.f;
    Finder* find = finder();
    if (all(id.xy < size())) {
        const int2 p = int2(id.xy);
        const uint2 k = g.k.Load(int3(p, 0));
        const Surface s = unpackSurface(k, g.s.Load(int3(p, 0)), kFirstSurface);
        if (k.y >> 28 != 0u && s.lit) {
            const Found other = foundIn(find, g.t, 0u, whoseIs(find, g.t, s.triangle), surfacePoint(&find->camera, p, s), s.flat);
            if (other.some) {
                const uint at = pixelIn(size().x, id.xy), stride = find->stride[1];
                for (uint lamp = 0; lamp < kLampsOfNode * f->nodes; ++lamp) {
                    const uint part = partOf(find, 0u, lamp), node = lamp / kLampsOfNode;
                    if (part == kNoPart) continue;
                    const uint4 w = g.t->key[1].lamps[at * stride + (node < 2u ? 0u : 1u + (node - 2u) / 4u)];
                    const float own = float((node < 2u ? w[2u + node] : w[(node - 2u) & 3u]) >> 10u * (lamp % kLampsOfNode) & 1023u) * (1.0 / 1023.0);
                    if (abs(own - lampThere(find, g.t, 0u, other, part)) > f->differs) InterlockedAdd(differ[lamp], 1u);
                }
                if (f->round != 0u && apartBy(aroundOf(g.t->key[1].round[at].xy), roundThere(g.t, 0u, other).part) > f->differs) InterlockedAdd(differ[kRoundAt], 1u);
            }
        }
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane != 0u) return;
    uint bits = 0u;
    for (uint lamp = 0; lamp < kLampsOfNode * f->nodes; ++lamp)
        if (differ[lamp] >= f->seeds) bits |= 1u << lamp;
    if (differ[kRoundAt] >= f->seeds) bits |= kRoundOff;
    g.map[tile.y * tiles().x + tile.x] = bits;
}
// The map grown by the reach, a thread a tile; and shrunk by it again, together with what it was.
[shader("compute")]
[numthreads(8, 8, 1)]
void csGrow(uint3 id : SV_DispatchThreadID) {
    const int2 n = int2(tiles()), p = int2(id.xy);
    if (any(p >= n)) return;
    const int reach = int(g.f->reach);
    uint bits = 0u;
    for (int y = max(p.y - reach, 0); y <= min(p.y + reach, n.y - 1); ++y)
        for (int x = max(p.x - reach, 0); x <= min(p.x + reach, n.x - 1); ++x) bits |= g.map[y * n.x + x];
    g.grown[p.y * n.x + p.x] = bits;
}
[shader("compute")]
[numthreads(8, 8, 1)]
void csClose(uint3 id : SV_DispatchThreadID) {
    const int2 n = int2(tiles()), p = int2(id.xy);
    if (any(p >= n)) return;
    const int reach = int(g.f->reach);
    uint bits = ~0u;
    for (int y = max(p.y - reach, 0); y <= min(p.y + reach, n.y - 1); ++y)
        for (int x = max(p.x - reach, 0); x <= min(p.x + reach, n.x - 1); ++x) bits &= g.grown[y * n.x + x];
    g.map[p.y * n.x + p.x] |= bits;
}
