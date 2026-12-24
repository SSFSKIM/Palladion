// What the passes of exact areas share (name.slang, setup.slang, areas.slang).
//
// A tile of 8 x 8 takes every triangle that one of its samples or of those one pixel round it sees, and the two before and
// the two after each in its mesh's list (with RING those that share a side with it as well). Each of the tile's open pixels
// then looks at the 2D function's 64 places which of them is nearest there. A place that none covers shows the background
// where a sample of the tile does, else what the nearest sample does.
#pragma once
#include "scene.slang"
#include "../../../cpp/render/coverage2d/include/palladion/render/coverage2d/sample_layout.h"
struct Item { uint id, tile; };  // setup.slang puts in the tile's place which of its pixels the triangle may reach
struct Plane { float3 e0, e1, e2, z; uint id, draw, flat, pad; };  // a side's worth at (x, y, 1), px from the tile's corner; id 0: it doesn't reach the tile
struct Named { uint from, count, sky, pad; };                      // a tile's triangles among the items
struct Counts { uint3 setup; uint items; uint3 areas; uint pixels; uint3 dense; uint cut; uint3 fill; uint begin; uint3 later; uint ordinary; uint3 second; uint seconds; uint end, pad0, pad1, pad2; };  // six indirect dispatches
struct Push {
    Scene* scene; Rest* rest; uint* counter; uint2* open; uint* list; uint2* half;
    Item* items; Plane* planes; Named* named; uint* pixels; Counts* counts;
    uint capacity, itemCapacity;
    uint2* touch;  // which of its tile's open pixels each item's triangle may touch
};
[[vk::push_constant]] ConstantBuffer<Push> g;
[[vk::binding(0, 0)]] Texture2DMS<uint> ids;
[[vk::binding(1, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> outK;
[[vk::binding(2, 0)]] [[vk::image_format("rg32ui")]] RWTexture2D<uint2> outS;
[[vk::binding(3, 0)]] [[vk::image_format("r32ui")]] RWTexture2D<uint> outMore;
int2 cornerOf(uint tile) { return int2(tile % g.scene->tiles.x, tile / g.scene->tiles.x) * 8; }
// Which of sixteen of a tile's triangles, from the k0th on, touch a pixel of it.
uint touching(Named t, uint k0, uint bit) {
    uint found = 0;
    uint* word = (uint*)(g.touch + t.from + k0) + (bit >> 5);
    const uint most = min(t.count - k0, 16u);
    [ForceUnroll] for (uint i = 0; i < 16; ++i) found |= (word[2 * min(i, most - 1)] >> (bit & 31) & 1) << i;
    return found & ((1u << most) - 1);
}
