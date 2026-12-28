// Of which of the picture's tiles a frame's copies of flat pictures ask what solid stands at each pixel, and how near what is
// seen through there is (cpp's crowd.h, engine.crowd.asks): where some of them are neither before all that is in a tile nor behind it.
// One thread a copy, or a piece of one.
#include "crowd_behind.slang"
struct Push {
    CrowdHead* head;
    float* copies;
    SolidTile* tiles;
    uint* asks;  // a word for each tile, nothing at first
};
[[vk::push_constant]] ConstantBuffer<Push> gPush;
static const float kEither = 0.02;  // a pixel beside the copy, at which its plane still counts, may be so much nearer or farther
static const float kSide = float(kSolidTile);

[numthreads(64, 1, 1)]
void crowdAsks(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    CrowdHead* head = gPush.head;
    CrowdFound* found = crowdFound(head);
    const uint i = (group.y * 1024 + group.x) * 64 + thread.x, fine = found->fine, low = fine + found->coarse;
    if (i >= low + found->cards) return;
    const bool coarse = i >= fine && i < low, card = i >= low;
    const uint piece = ((uint*)gPush.copies)[i * crowdStride(head->poses) + 9 * head->poses + 6], last = head->poses - 1;
    const int2 size = int2(head->tiles);
    [loop] for (uint k = 0; k < (coarse ? 1u : head->slices); ++k) {
        const uint p0 = coarse ? 0 : min(k, last), p1 = coarse ? last : min(k + 1, last);
        const Leaf from = leafAt(gPush.copies, head->poses, i, p0);
        Leaf to = leafAt(gPush.copies, head->poses, i, p1);
        if (!card && p1 == p0 + 1) to = leafAfter(gPush.copies, head->poses, i, p0);
        Swept way = sweptOver(head, from, to, coarse ? 1.5 * float(head->coarse) : 0.7);  // of the coarse layer's texels some lie beside the copy
        if (piece != 0) {
            const uint grid = crowdGrid(head);
            way = within(way, float2(cellOf(piece) << crowdCellBits(grid, coarse)), float(crowdCell(grid, coarse)));
        }
        if (!way.any) continue;
        float2 near = float2(1e30, 0.0), lo = 1e30, hi = -1e30;
        [ForceUnroll] for (uint c = 0; c < 8; ++c) {
            const Leaf l = c < 4 ? from : to;
            const float z = l.corner.z + ((c & 1) != 0 ? l.across.z : 0.0) + ((c & 2) != 0 ? l.up.z : 0.0);
            if (z > head->near) near = float2(min(near.x, 1.0 / z), max(near.y, 1.0 / z));
            else near.y = 1e30;
        }
        near *= float2(1.0 - kEither, 1.0 + kEither);
        [ForceUnroll] for (uint c = 0; c < 4; ++c) {
            const float2 at = sweptAt(way, bool2((c & 1) != 0, (c & 2) != 0));
            lo = min(lo, at), hi = max(hi, at);
        }
        const int2 a = max(int2(floor(clamp(lo / kSide, -1.0, 65536.0))), 0), b = min(int2(floor(clamp(hi / kSide, -1.0, 65536.0))), size - 1);
        [loop] for (int y = a.y; y <= b.y; ++y)
            [loop] for (int x = a.x; x <= b.x; ++x) {
                const uint at = uint(y * size.x + x);
                const SolidTile tile = gPush.tiles[at];
                if (near.y < tile.least) continue;  // behind all of it
                const uint asks = (near.x <= tile.most ? ASKS_SOLID : 0u) | (tile.veiled != 0u ? ASKS_VEIL : 0u);
                if ((asks & ~gPush.asks[at]) == 0u || !reaches(way, float2(x, y) * kSide, kSide)) continue;
                InterlockedOr(gPush.asks[at], asks);
            }
    }
}
