// What cpp/render/rays builds its structures from, where a build cannot read it as it lies.
//   csPlace    the frame's instances (rays.h, Placed) as the records the top structure is built from
//              (gpu::InstanceRecord), each with the address of its structure.
//   csCorners  a formula surface's triangles at one step as their corners alone, so that a structure is refitted from
//              step to step: a refit may move corners and change nothing else, and the surface's own indices
//              (expr.streams.v1) change where a point of it comes to be or ceases to.
//   csFlat     the triangles of a grid of points that lie in a plane, one apart: what a large surface of as many points is
//              refitted from in every frame.
struct PlacePush {
    uint* placed;          // 14 words each: rows of the transform; index and mask; structure and flags
    uint64_t* structures;
    uint* records;         // 16 words each
    uint count;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<PlacePush> gPlace;

[shader("compute")]
[numthreads(64, 1, 1)]
void csPlace(uint3 id: SV_DispatchThreadID) {
    if (id.x >= gPlace.count) return;
    uint* from = gPlace.placed + 14 * id.x;
    uint* to = gPlace.records + 16 * id.x;
    for (uint k = 0; k < 13; ++k) to[k] = from[k];
    const uint what = from[13];
    to[13] = what & 0xFF000000u;
    const uint64_t structure = gPlace.structures[what & 0xFFFFFFu];
    to[14] = uint(structure);
    to[15] = uint(structure >> 32);
}

struct CornersPush {
    float* points;  // six a point: where it is, its normal
    uint* indices;  // six a cell
    float* to;      // nine a triangle
    uint* flags;    // one a point (abi.h's F)
    uint cells;
    uint row;       // points from one row of the grid to the next
};
[[vk::push_constant]] ConstantBuffer<CornersPush> gCorners;

float3 point(uint i) { return float3(gCorners.points[6 * i], gCorners.points[6 * i + 1], gCorners.points[6 * i + 2]); }

static const uint kFlagPosition = 4;  // the point has no place, and lies at zero

// A triangle that the surface's indices leave out lies in one point: of its cell, where the cell has one.
[shader("compute")]
[numthreads(64, 1, 1)]
void csCorners(uint3 id: SV_DispatchThreadID) {
    if (id.x >= gCorners.cells) return;
    uint* cell = gCorners.indices + 6 * id.x;
    const uint first = cell[0];
    uint kept = first;
    if ((gCorners.flags[first] & kFlagPosition) != 0) {
        const uint others[3] = { first + 1, first + gCorners.row, first + gCorners.row + 1 };
        for (uint k = 0; k < 3; ++k)
            if ((gCorners.flags[others[k]] & kFlagPosition) == 0) kept = others[k];
    }
    for (uint t = 0; t < 2; ++t) {
        uint* corner = cell + 3 * t;
        const bool dropped = corner[0] == corner[1];
        for (uint k = 0; k < 3; ++k) {
            const float3 p = point(dropped ? kept : corner[k]);
            float* to = gCorners.to + 18 * id.x + 9 * t + 3 * k;
            to[0] = p.x;
            to[1] = p.y;
            to[2] = p.z;
        }
    }
}

struct FlatPush {
    float* to;  // as gCorners.to
    uint cells;
    uint row;
};
[[vk::push_constant]] ConstantBuffer<FlatPush> gFlat;

[shader("compute")]
[numthreads(64, 1, 1)]
void csFlat(uint3 id: SV_DispatchThreadID) {
    if (id.x >= gFlat.cells) return;
    const uint across = gFlat.row - 1;
    const float2 at = float2(id.x % across, id.x / across);
    static const float2 corner[6] = { float2(0, 0), float2(1, 0), float2(0, 1), float2(0, 1), float2(1, 0), float2(1, 1) };
    float* to = gFlat.to + 18 * id.x;
    for (uint k = 0; k < 6; ++k) to[3 * k] = at.x + corner[k].x, to[3 * k + 1] = at.y + corner[k].y, to[3 * k + 2] = 0.0;
}
