// Of a blurred frame's first view: in which tiles it can be seen that the shaders' numbers are others at the second view's moment. The
// shaders have answered at its points with both (engine.materials.wide's `numbers`), before what bends is asked again, so nothing that
// moves is in the difference and no edge is asked for twice. A tile where no answer can be told from its other one is lit once: it shows
// the first moment's, as it does in the next frame, so what drifts slowly over a shot goes on doing so evenly.
//
// The answers are those of the pixels' middles, and an edge that has passed some shows in part of the pixels next to them too, so a tile
// counts also where one beside it changes at their common border (told_tiles.slang). An edge that goes less than a pixel between the two
// moments passes the middles of some pixels along it and not of others; where it passes none about a tile, the tile shows it at the
// first moment's place. So does a tile whose only change is in marks too thin for any middle to meet: what it shows of them is the first
// moment's too, half a shutter from their mean.
import palladion.shader;
import palladion.gpu.push;
#include "half16.slang"
#include "palladion/msaa.slang"
#include "surfaces.slang"
#include "told_bits.slang"
struct Chunk { uint draw, place, looks, places, mesh, indices, triangles; };  // shade.slang's

struct Tell {
    uint* chunks;    // view3d::chunk_draws' words
    uint* bits;      // of each draw, whether it was asked twice; and after all of those, whether it counts as another without being asked
    uint4* rest;     // Surfaces', whose textures are below
    uint* told;      // a word for each tile: 1 where the two can be told apart, and kBeside* where they can at its border
    uint4* others0;  // the answers of a pixel's further surfaces, with the view's own numbers
    uint4* others1;  // and with the other's
    [MayBeNull] Chunk* copies;
    uint2 size;
    uint room;       // of the two
    uint count;      // of `chunks`; the copies' come after them
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<uint4>> first0;
    DescriptorHandle<Texture2D<uint4>> first1;
};
[[vk::push_constant]] ConstantBuffer<Tell> g;

// 0: nothing of its numbers changes; 1: it was asked twice; 2: it counts as another.
uint askedOf(uint triangle) {
    const uint chunk = (triangle - 1u) >> (g.chunks[0] & 31u), draws = g.chunks[1u + (g.chunks[0] >> 5u)];
    const uint draw = chunk < g.count ? g.chunks[1u + chunk] : g.copies[chunk - g.count].draw;
    if (draw >= draws) return 0u;  // a card
    return g.bits[draw >> 5u] >> (draw & 31u) & 1u | (g.bits[(draws + 31u >> 5u) + (draw >> 5u)] >> (draw & 31u) & 1u) << 1u;
}

static const float kCode = 1.0 / 255.0;
bool past(float3 a, float3 b, float3 most) { return any(abs(a - b) > most); }
// Whether an eye could tell one from the other in the picture. As seenAnswer has them, a code apart; and since that is what they look like
// in an even light, more strictly what a stronger one, a lamp's highlight or a glow would bring out.
bool apart(uint4 a, uint4 b) {
    if (all(a == b)) return false;
    const MaterialRecord p = unpackMaterial(a, float3(0.0, 0.0, 1.0)), q = unpackMaterial(b, float3(0.0, 0.0, 1.0));
    if (p.alone != q.alone || p.shown != q.shown || p.bent != q.bent) return true;
    if (answersApart(seenAnswer(p), seenAnswer(q)) >= kCode || abs(p.opacity - q.opacity) >= kCode) return true;
    if (p.shown) return false;
    if (past(p.emitted, q.emitted, max(max(p.emitted.x, max(p.emitted.y, p.emitted.z)), 1.0) / 64.0)) return true;
    if (p.alone) return false;
    if (answersApart(seenAnswer(p.emitted, true, 1.0), seenAnswer(q.emitted, true, 1.0)) >= kCode) return true;
    // A step of what a record keeps is no difference.
    const float3 base = sqrt(p.base);
    if (past(base, sqrt(q.base), max(base * kCode, 1.5 / 1023.0))) return true;
    if (abs(sqrt(p.open) - sqrt(q.open)) >= kCode) return true;  // where hardly any of the sky's light came, a little more is much
    if (max(abs(p.metal - q.metal), abs(p.roughness - q.roughness)) > 1.5 * kCode) return true;
    const float width = max(p.roughness * p.roughness, sqrt(p.spread));  // how far a highlight reaches, as a normal's change
    return abs(p.spread - q.spread) > max(p.spread, width * width) / 64.0 + 1e-4 || (p.bent && distance(p.normal, q.normal) > width / 128.0);
}
bool changes(int2 xy) {
    const uint count = g.k.Load(int3(xy, 0)).y >> 28;
    if (count == 0u) return false;
    uint asked = askedOf(g.s.Load(int3(xy, 0)).y);
    if (asked > 1u || (asked != 0u && apart(g.first0.Load(int3(xy, 0)), g.first1.Load(int3(xy, 0))))) return true;
    const uint first = count > 1u ? g.more.Load(int3(xy, 0)) : 0u;
    for (uint i = first; i < first + count - 1u; ++i) {
        asked = askedOf(g.rest[i].w);
        if (asked > 1u || (asked != 0u && i < g.room && apart(g.others0[i], g.others1[i]))) return true;  // past the room the frame is drawn again
    }
    return false;
}

groupshared Atomic<uint> gTold;
[shader("compute")]
[numthreads(16, 16, 1)]
void csTold(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const uint2 xy = gid.xy * 16u + lid.xy;
    if (i == 0u) gTold.store(0u);
    GroupMemoryBarrierWithGroupSync();
    const uint bits = 1u | (lid.x == 0u ? kBesideLeft : 0u) | (lid.x == 15u ? kBesideRight : 0u) | (lid.y == 0u ? kBesideUp : 0u) | (lid.y == 15u ? kBesideDown : 0u);
    if (all(xy < g.size) && (gTold.load() & bits) != bits && changes(int2(xy))) gTold.or(bits);
    GroupMemoryBarrierWithGroupSync();
    if (i == 0u) g.told[gid.y * ((g.size.x + 15u) / 16u) + gid.x] = gTold.load();
}
