// The pixels that a pass leaves to another. Most pixels of a view show one triangle, or one surface, and a kernel that does
// them alone runs with half the registers of one that can do any pixel, so twice the threads: on an L4 in less than half the
// time. It files the pixels that it cannot do, and the second kernel does those by an indirect dispatch: on Metal, where a
// dispatch is kept short, by direct ones, a stretch of the list each, whose groups past its end do nothing.
//
// The words: the second's groups, in rows of kLeftAcross, 1, and how many pixels are filed, all 0 before the first pass; then
// a word a pixel, column | row << 16, with room for every pixel of the view.
#pragma once
static const uint kLeftHead = 4u;  // id_step.h's, there in bytes
static const uint kLeftAcross = 4096u;  // a device may take no more than 65,535 groups a side: all of a large picture's are more
groupshared uint groupLeft[2];
groupshared uint groupLeftAt;

// By every thread of a group of 64, once: `lane` of it leaves pixel `p`, or does not. The group's lie together.
void fileLeft(uint* list, int2 p, bool left, uint lane) {
    if (lane == 0u) groupLeft[0] = groupLeft[1] = 0u;
    GroupMemoryBarrierWithGroupSync();
    if (left) InterlockedOr(groupLeft[lane >> 5], 1u << (lane & 31u));
    GroupMemoryBarrierWithGroupSync();
    const uint first = countbits(groupLeft[0]), all = first + countbits(groupLeft[1]);
    if (lane == 0u && all != 0u) {
        uint at;
        InterlockedAdd(list[3], all, at);
        const uint groups = (at + all + 63u) / 64u;
        InterlockedMax(list[0], min(groups, kLeftAcross));
        InterlockedMax(list[1], (groups + kLeftAcross - 1u) / kLeftAcross);
        InterlockedMax(list[2], 1u);
        groupLeftAt = at;
    }
    GroupMemoryBarrierWithGroupSync();
    if (!left) return;
    const uint before = lane < 32u ? countbits(groupLeft[0] & ((1u << lane) - 1u)) : first + countbits(groupLeft[1] & ((1u << (lane - 32u)) - 1u));
    list[kLeftHead + groupLeftAt + before] = uint(p.x) | uint(p.y) << 16;
}
// The pixel of a thread of the second kernel's, whose groups have 64 in a row; false past the last. On Metal a dispatch from
// the picture's row `row` does as much of the list as those rows have pixels, `width` a row, made whole groups.
bool leftPixel(uint* list, uint2 at, uint width, uint row, out int2 p) {
    uint thread;
    __target_switch {
        case metal: thread = at.x + (width + 63u & ~63u) * (row + at.y);
        default: thread = at.x + 64u * kLeftAcross * at.y;
    }
    p = 0;
    if (thread >= list[3]) return false;
    const uint w = list[kLeftHead + thread];
    p = int2(w & 0xffffu, w >> 16);
    return true;
}
