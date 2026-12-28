// From where to where in each tile of a walk through a body what is seen of it lies (body.slang): made after the walk, whoever walked, where more than
// one step of the shutter reads it. A step lays its slabs over that (air.slang, BodySeen), and so moves the light by how far away it is and not by how
// far away the body's box is.
#include "body.slang"

struct Push {
    uint* places;
    float least, per;
    uint across, tiles;
    uint walked, pad;
    uint2 size;  // texels
    DescriptorHandle<Texture2D<float4>> whole;
};
[[vk::push_constant]] ConstantBuffer<Push> g;
static const uint kPerRow = 64u;  // groups in a row; bodies.cpp
static const float kLittle = 1.0 / 64.0;  // what lies before the first and behind the last of the two distances, of what is seen

[shader("compute")]
[numthreads(64, 1, 1)]
void csBodiesLie(uint3 group : SV_GroupID, uint index : SV_GroupIndex) {
    const uint tile = (group.y * kPerRow + group.x) * 64u + index;
    if (tile >= g.tiles) return;
    BodyTexels o;
    o.body.places = g.places, o.body.whole = g.whole, o.scale = 1.0, o.across = g.across, o.tiles = g.tiles, o.last = int2(g.size) - 1;
    o.range.least = g.least, o.range.per = g.per, o.far = 0.0;
    uint from = BODY_NOWHERE, to = 0u;
    const uint2 corner = uint2(tile % g.across, tile / g.across) * BODY_SIDE;
    [loop] for (uint k = 0u; k < BODY_SIDE * BODY_SIDE; ++k) {
        const uint2 at = corner + uint2(k % BODY_SIDE, k / BODY_SIDE);
        if (any(at >= g.size)) continue;
        const float4 end = o.whole(int2(at));
        const float all = bodySeen(end);
        if (!(all > 0.0)) continue;
        uint* r = o.record(int2(at));
        const float first = o.range.at(r[0] & 0xffffu), last = o.range.at(r[0] >> 16);
        uint low[BODY_INNER], high[BODY_INNER];
        bodyBits(r, low, high);
        const float a = lerp(first, last, bodyReach(low, high, end, kLittle * all) / 1023.0), b = lerp(first, last, bodyReach(low, high, end, (1.0 - kLittle) * all) / 1023.0);
        from = min(from, max(o.range.code(a), 1u) - 1u), to = max(to, min(o.range.code(b) + 1u, 65535u));
    }
    g.places[bodyLies(g.tiles, g.walked) + tile] = from | to << 16;
}
