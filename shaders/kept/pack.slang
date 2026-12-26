//! targets spirv
// engine.light_key: an instant's light as those that read it want it, all that they ask of a pixel in one place, and those next to
// it near: 4 x 4 of them after one another.
#include "there.slang"

struct Pack {
    uint width, height, nodes, stride;  // stride: uint4 a pixel of `lamps`
    uint around;                        // the light from all round is 0: not there; 1: sky's kKeyForm; 2: view3d's kKnottedForm; 3: kAroundForm
    uint pad0, pad1, pad2;
    DescriptorHandle<Texture2D<uint>> shares[kMostNodes];
    uint* pixels;   // of 1: six words a pixel, k, the light, where it is open, by pixelIn
    uint4* knots;   // of 2
    DescriptorHandle<Texture2D<float4>> part, a, b;
};
struct Push {
    Pack* f;
    uint4* lamps;
    uint4* round;
    DescriptorHandle<Texture2D<uint2>> k;
    DescriptorHandle<Texture2D<uint2>> s;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

uint shareWord(uint node, int2 p) { return node < g.f->nodes ? g.f->shares[node].Load(int3(p, 0)) : ~0u; }

[shader("compute")]
[numthreads(8, 8, 1)]
void csPack(uint3 id : SV_DispatchThreadID) {
    Pack* f = g.f;
    // All of a cell's pixels are written, those past the edge too.
    const uint2 size = uint2(f->width, f->height);
    if (any(id.xy >= (size + kCell - 1u) / kCell * kCell)) return;
    const uint at = pixelIn(size.x, id.xy);
    const int2 p = int2(id.xy);
    const bool inside = all(id.xy < size);
    const uint2 k = inside ? g.k.Load(int3(p, 0)) : uint2(0u);
    const bool lit = k.y >> 28 != 0u && isLit(g.s.Load(int3(p, 0)));
    g.lamps[at * f->stride] = lit ? uint4(k, shareWord(0u, p), shareWord(1u, p)) : uint4(0u);
    for (uint v = 1; v < f->stride; ++v) {
        uint4 w = 0u;
        if (lit) [ForceUnroll] for (uint c = 0; c < 4; ++c) w[c] = shareWord(2u + 4u * (v - 1u) + c, p);
        g.lamps[at * f->stride + v] = w;
    }
    if (f->around == 0u) return;
    uint4 round = 0u;
    if (lit) {
        if (f->around == 1u) {
            uint* w = f->pixels + 6u * at;
            round = uint4(w[2], w[3], w[4], w[5]);
        } else {
            float4 part;
            Opens opens;
            Knots knots = { f->knots, size };
            if (f->around == 2u && !knots.apart(p)) {
                knots.between(p, part, opens);
            } else {
                part = f->part.Load(int3(p, 0));
                opens.a = f->a.Load(int3(p, 0)), opens.b = f->b.Load(int3(p, 0));
            }
            round = uint4(packAround(max(part, 0.0)), packOpens(opens));
        }
    }
    g.round[at] = round;
}
