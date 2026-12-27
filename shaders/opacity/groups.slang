// What goes round the kernels that ask the authors' shaders how much covers where a ray goes through (cpp/render/opacity/opacity.h):
//   csHandles  the handles of textures that shaders make for the frame, which are known only as it is recorded, into the shaders' values
//   csRows     the values of copies that have some of their own: a block for each row of their table and each step, the draw's with
//              the row's written over it
//   csGroups   how large the dispatches are that go over the lists, and the lists made empty: a dispatch begins once the one before it
//              is done, so what a list has is told to it here
#include "palladion/opacity_asks.slang"
#include "../view3d/copy_values.slang"

struct HandlesPush {
    uint* handles;  // a word of the head's each, where it goes, one that says nothing, and the handle's two
    uint* asks;
    uint count;
};
[[vk::push_constant]] ConstantBuffer<HandlesPush> gHandles;

[shader("compute")]
[numthreads(64, 1, 1)]
void csHandles(uint3 t : SV_DispatchThreadID) {
    if (t.x >= gHandles.count) return;
    uint* from = gHandles.handles + 4u * t.x;
    gHandles.asks[from[0]] = from[2], gHandles.asks[from[0] + 1u] = from[3];
}

struct RowsPush {
    uint* asks;
    uint* own;     // the product of engine.rows that has the rows' numbers
    uint fields;   // words from the head: a Field for each number, and after it where the first row's is and how many words the rows' are apart
    uint count;    // of them
    uint from, to; // words: the draw's own blocks, one for each step; and where the rows' come
    uint words;    // of a block
    uint steps, rows;
};
[[vk::push_constant]] ConstantBuffer<RowsPush> gRows;

struct OwnNumber { Field field; uint at, apart; };

[shader("compute")]
[numthreads(64, 1, 1)]
void csRows(uint3 t : SV_DispatchThreadID) {
    const uint n = t.x + 64u * 32768u * t.y;
    if (n >= gRows.steps * gRows.rows) return;
    const uint row = n % gRows.rows;
    uint* from = gRows.asks + (gRows.from + gRows.words * (n / gRows.rows));
    uint* to = gRows.asks + (gRows.to + gRows.words * n);
    for (uint k = 0u; k < gRows.words; ++k) to[k] = from[k];
    OwnNumber* fields = (OwnNumber*)(gRows.asks + gRows.fields);
    for (uint k = 0u; k < gRows.count; ++k) to[fields[k].field.word] = bitsOf(fields[k].field, gRows.own[fields[k].at + fields[k].apart * row]);
}

struct GroupsPush {
    OpacityAsks* asks;
    uint4* slabs;  // three words of a dispatch each, and how many entries it goes over
    uint2* cuts;   // of each shader: how many entries a dispatch of its has at most, and its first dispatch; and after the last one's 0 and all of them
};
[[vk::push_constant]] ConstantBuffer<GroupsPush> gGroups;

[shader("compute")]
[numthreads(1, 1, 1)]
void csGroups() {
    OpacityAsks* a = gGroups.asks;
    for (uint k = 0u; k < min(a->codes, kMostOpacityCodes); ++k) {
        const uint asked = a->count[k].load(), listed = min(asked, a->list[k].y), most = gGroups.cuts[k].x;
        a->most[k].max(asked);
        a->count[k].store(0u);
        for (uint at = gGroups.cuts[k].y, from = 0u; at < gGroups.cuts[k + 1u].y; ++at, from += most) {
            const uint of = listed > from ? min(listed - from, most) : 0u, groups = (of + 63u) / 64u;
            gGroups.slabs[at] = uint4(min(groups, 64u), (groups + 63u) / 64u, of != 0u ? 1u : 0u, of);
        }
    }
}
