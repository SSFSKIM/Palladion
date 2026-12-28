// For engine.shutter.need (view3d/shutter.h): in which tiles of the first view it can be seen that the shaders' numbers are others at the
// second view's moment. They have answered at the first view's surfaces with both (engine.materials.wide's `numbers`), so nothing that
// moves is in the difference. A tile where no pixel's two answers can be told apart is not marked: it shows the first moment's, as it does
// in the next frame, so what drifts slowly over a shot goes on doing so evenly.
import palladion.shader;
import palladion.gpu.push;
#include "half16.slang"
#include "palladion/msaa.slang"
#include "surfaces.slang"
#include "distinct.slang"
struct Chunk { uint draw, place, looks, places, mesh, indices, triangles; };  // shade.slang's

struct Tell {
    uint* chunks;    // view3d::chunk_draws' words
    uint* bits;      // of each draw, whether it was asked twice
    uint4* rest;     // Surfaces', whose textures are below
    List* own;       // moved.slang's
    uint4* others0;  // the answers of a pixel's further surfaces, with the view's own numbers
    uint4* others1;  // and with the other's
    [MayBeNull] Chunk* copies;
    uint2 size;
    uint2 room;      // of the two
    uint count;      // of `chunks`; the copies' come after them
    uint layers;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
    DescriptorHandle<Texture2D<uint>> more;
    DescriptorHandle<Texture2D<uint4>> first0;
    DescriptorHandle<Texture2D<uint4>> first1;
};
[[vk::push_constant]] ConstantBuffer<Tell> g;

bool askedTwice(uint triangle) {
    const uint chunk = (triangle - 1u) >> (g.chunks[0] & 31u);
    const uint draw = chunk < g.count ? g.chunks[1u + chunk] : g.copies[chunk - g.count].draw;
    if (draw >= g.chunks[1u + (g.chunks[0] >> 5u)]) return false;  // a card
    return (g.bits[draw >> 5u] >> (draw & 31u) & 1u) != 0u;
}
uint4 other(uint of, uint at) { return at < g.room[of] ? (of == 0u ? g.others0 : g.others1)[at] : 0u; }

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
    if (max(abs(p.metal - q.metal), abs(p.roughness - q.roughness)) > 1.5 * kCode) return true;
    const float width = max(p.roughness * p.roughness, sqrt(p.spread));  // how far a highlight reaches, as a normal's change
    return abs(p.spread - q.spread) > max(p.spread, width * width) / 64.0 + 1e-4 || (p.bent && distance(p.normal, q.normal) > width / 128.0);
}
bool toldApart(uint4 a, uint4 b) {
    const bool pairs = isPair(a), others = isPair(b);
    if (!pairs && !others) return apart(a, b);
    if (pairs && others) {
        if (a.x != b.x) return true;  // the second's part
        return apart(other(0u, a.y), other(1u, b.y)) || apart(other(0u, a.y + 1u), other(1u, b.y + 1u));
    }
    const uint4 whole = pairs ? b : a;
    const uint of = pairs ? 0u : 1u, at = pairs ? a.y : b.y;
    return apart(whole, other(of, at)) || apart(whole, other(of, at + 1u));
}

bool changes(int2 xy) {
    const uint count = g.k.Load(int3(xy, 0)).y >> 28;
    if (count == 0u) return false;
    if (askedTwice(g.s.Load(int3(xy, 0)).y) && toldApart(g.first0.Load(int3(xy, 0)), g.first1.Load(int3(xy, 0)))) return true;
    const uint first = count > 1u ? g.more.Load(int3(xy, 0)) : 0u;
    for (uint i = first; i < first + count - 1u; ++i)
        if (askedTwice(g.rest[i].w) && toldApart(other(0u, i), other(1u, i))) return true;
    return false;
}

groupshared Atomic<uint> gTold;
[shader("compute")]
[numthreads(16, 16, 1)]
void csTold(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID, uint i : SV_GroupIndex) {
    const uint2 tiles = (g.size + 15u) / 16u, xy = gid.xy * 16u + lid.xy;
    if (i == 0u) gTold.store(0u);
    GroupMemoryBarrierWithGroupSync();
    if (all(xy < g.size) && gTold.load() == 0u && changes(int2(xy))) gTold.store(1u);
    GroupMemoryBarrierWithGroupSync();
    if (i != 0u || gTold.load() == 0u) return;
    const uint at = gid.y * tiles.x + gid.x;
    g.own[at].n |= kChanging;
    if (g.layers == 2u) g.own[2u * tiles.x * tiles.y + at].n |= kChanging;
}
