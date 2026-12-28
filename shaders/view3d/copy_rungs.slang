// How coarse each copy is drawn in a frame (cpp's rungs.h): by its mesh's coarsest list that is nowhere further off what the full mesh
// shows than a part of a pixel, at the nearest that any of it is to the eye. One word a row, which the raster and rays both go by.
#include "thins.slang"
static const uint kFold = 32768;  // workgroups along x
static const uint kFormMask = 0x0FFFFFFFu, kRungs = 3;

struct Draw {
    [MayBeNull] uint* which;  // which child each row shows, in the shutter's middle; null: its words are handed on
    float* matrices;          // where each stands: three rows of four
    [MayBeNull] uint* forms;  // of the frame's table of forms, its first row's; null: its copies have one
    uint rows, child, firstUnit, first;  // `first`: its first word
    float space[9], at[3];    // from where the rows' matrices lead to the camera, by rows; and there that place's origin
    float below[9], middle[3];  // from the mesh to where they begin; and there the middle of its box
    float reach;              // from which its corners are so far off, before the row's matrix
    float far[kRungs];        // of each list, in the mesh's units
    float half[3];            // of the mesh's box where the rows begin, half its sides: those that thin (thins.slang); 0: they don't
};
struct Push {
    Draw* draws;
    uint* out;
    float perMetre, flat;  // how many pixels a metre is at a distance of one, at most; and at any, where the view is no perspective
    float most;            // of a pixel that a copy may be off
    uint count, base, end;
    float focal;           // as perMetre, in the picture's middle: at least
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;

float3x3 square(float m[9]) { return float3x3(m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7], m[8]); }
// At least by how much `m` lengthens any way: exact where its columns stand at right angles.
float stretch(float3x3 m) {
    const float3x3 s = mul(transpose(m), m);
    const float3 all = abs(s[0]) + abs(s[1]) + abs(s[2]);
    return sqrt(max(all.x, max(all.y, all.z)));
}

[shader("compute")]
[numthreads(64, 1, 1)]
void copyRungs(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint unit = gPush.base + group.y * kFold + group.x;
    if (unit >= gPush.end) return;
    uint k = 0;
    for (uint n = gPush.count; n > 1;) {
        const uint half = n / 2;
        if (gPush.draws[k + half].firstUnit <= unit) { k += half; n -= half; }
        else n = half;
    }
    const Draw d = gPush.draws[k];
    const uint row = (unit - d.firstUnit) * 64 + thread.x;
    if (row >= d.rows) return;
    uint word = d.forms != nullptr ? d.forms[row] & kFormMask : 0u;
    if (d.which != nullptr && d.which[row] == d.child) {
        float4* at = (float4*)(d.matrices + 12 * row);
        const float4 r[3] = { at[0], at[1], at[2] };
        const float3x3 there = mul(square(d.space), float3x3(r[0].xyz, r[1].xyz, r[2].xyz));
        const float3 middle = mul(there, float3(d.middle[0], d.middle[1], d.middle[2])) + mul(square(d.space), float3(r[0].w, r[1].w, r[2].w)) + float3(d.at[0], d.at[1], d.at[2]);
        const float nearest = length(middle) - d.reach * stretch(there);
        const float pixels = gPush.flat + (gPush.perMetre > 0.0 ? gPush.perMetre / max(nearest, 1e-20) : 0.0);
        float off = stretch(mul(there, square(d.below))) * pixels;
        if (d.half[0] + d.half[1] + d.half[2] > 0.0) {
            // It may be drawn larger, by as much as grownOf along one side: more, the smaller it is.
            const float least = gPush.flat + gPush.focal / max(length(middle) + d.reach * stretch(there), 1e-20);
            const float3x3 ways = transpose(there);
            const float3 side = 2.0 * least * float3(d.half[0] * length(ways[0]), d.half[1] * length(ways[1]), d.half[2] * length(ways[2]));
            const float high = max(side.x, max(side.y, side.z)), wide = max(min(side.x, side.y), min(max(side.x, side.y), side.z));
            if (!(wide > 0.0)) off = 1e30;
            else if (wide < kLeast) off *= max(grownOf(min(shareOf(wide, high, d.rows), 1.0)), 1.0);
        }
        // False for what is no number, too: such a copy keeps all its triangles.
        if (nearest > 0.0 || gPush.perMetre == 0.0)
            for (uint c = 0; c < kRungs; ++c)
                if (off * d.far[c] <= gPush.most) word = (word & kFormMask) | (c + 1u) << 28;
    }
    gPush.out[d.first + row] = word;
}
