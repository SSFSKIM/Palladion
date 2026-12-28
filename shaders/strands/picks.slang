// engine.strands, third: which strands are drawn, and by which of their rows.
//
//   csPick   of each strand whether it is seen and stands for others or for itself, and how many of its rows a picture tells from all of them; or how many places
//            between them it takes for the strand to look round, close by
//   csSum    from these counts, by groups of 64 strands, where each group's points begin; and how many there are in all
//   csList   says of each point whose it is
import palladion.gpu.push;
#include "frame.h.slang"
#include "../tier1/half16.slang"
struct Push {
    StrandsHead* head;
    StrandsBody* bodies;
    StrandsWork* work;
    uint* picks;             // [strand of all bodies]: how many points in the upper 16 bits, and by how much wider it is drawn, a half
    uint* sums;              // [group of all bodies]
    StrandsDrawn* drawn;
    PointOf* points;
    uint body, groups;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

float3 placeOfRow(StrandsBody* b, uint row) {
    float* p = b->places + b->placeAt + 3u * row;
    return float3(p[0], p[1], p[2]);
}
bool isPlace(float3 p) { return all((asuint(p) & 0x7F800000u) != 0x7F800000u); }
static const float kBow = 0.2;      // px: a piece may lie so far beside the rows that it leaves out
static const float kLongest = 24.0; // px: of a piece that leaves some out, for the light changes along a strand too
static const float kSharp = 0.03; // and a colour, as it is written, so far from what it has, or a width so far of a px
static const uint kBetween = 8u;    // so many pieces from a row to the next at the most

uint pointsOf(StrandsBody* b, StrandsWork* w, uint strand, out float wider) {
    const uint each = b->each, first = strand * each;
    const bool deep = g.head->perspective != 0.0;
    const BodyHead h = *b->head;
    wider = 0.0;
    // Of itself first, for that is quickest.
    const float3 root = placeOfRow(b, first), at0 = mapped(b->picture[1], root);
    if (!isPlace(root)) return 0u;
    const float z = deep ? max(at0.z, 1e-6) : 1.0, px = b->scale * b->pixel / z;
    float own = b->width;
    if (b->widthAt != ~0u) own *= max(b->looks[b->widthAt + first], b->looks[b->widthAt + first + each / 2u]);
    wider = strandWider((float(strand) + 0.5) / float(b->strands), own * px, b->drawn);
    if (!(wider > 0.0)) return 0u;
    bool seen = false;
    float bent = 0.0, most = 0.0, size = 0.0;
    float2 before = at0.xy / z, way = 0.0;
    [loop] for (uint k = 0; k < each; ++k) {
        const float3 p = placeOfRow(b, first + k), q = mapped(b->picture[1], p);
        if (!isPlace(p)) return 0u;
        seen = seen || seenAt(w, (p - h.from) / h.cell * h.per);
        const float2 on = q.xy / (deep ? max(q.z, 1e-6) : 1.0), u = on - before;
        if (k > 1u) { const float d = length(u - way); bent += d, most = max(most, d); }
        size += length(u), way = u, before = on;
    }
    if (!seen) return 0u;
    // An arc of m rows that turn by d each lies d m m / 8 beside its chord.
    const float rows = float(each - 1u), d = max(bent / max(rows - 1.0, 1.0), 0.5 * most);
    float pieces = max(rows * sqrt(d / (8.0 * kBow)), min(size / kLongest, rows));
    // And so of its width and colour, where a piece is long enough to show them.
    if (pieces < rows && size > 6.0 && (b->widthAt != ~0u || b->colorAt != ~0u)) {
        float off = 0.0;
        [loop] for (uint k = 0; k + 2u < each; ++k) {  // of the row after it
            if (b->widthAt != ~0u) {
                float* w = b->looks + b->widthAt + first + k;
                off = max(off, abs(w[1] - 0.5 * (w[0] + w[2])) * b->width * px);
            }
            if (b->colorAt != ~0u) {
                float* c = b->looks + b->colorAt + 3u * (first + k);
                [ForceUnroll] for (uint j = 0; j < 3u; ++j) off = max(off, abs(c[j + 3u] - 0.5 * (c[j] + c[j + 6u])));
            }
        }
        pieces = max(pieces, min(rows * sqrt(off / kSharp), size / 3.0));
    }
    const bool short_ = size < 2.0 + 2.0 * frac(float(strand) * 0.61803399);  // px: of such a one nobody tells the middle from its ends
    return min(max(uint(ceil(min(pieces, 1e4))), short_ ? 1u : min(each - 1u, 2u)), min(kBetween * (each - 1u), 0x3fffu)) + 1u;
}

groupshared uint gsMany;
[shader("compute")]
[numthreads(64, 1, 1)]
void csPick(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    StrandsBody* b = g.bodies + g.body;
    if (lane == 0u) gsMany = 0u;
    GroupMemoryBarrierWithGroupSync();
    const uint strand = group.x * 64u + lane;
    if (strand < b->strands) {
        float wider;
        const uint n = pointsOf(b, g.work + g.body, strand, wider);
        g.picks[b->first + strand] = n << 16 | (packHalf2(wider, 0.0) & 0xffffu);
        InterlockedAdd(gsMany, n);
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u) g.sums[b->firstGroup + group.x] = gsMany;
}

groupshared uint gsSum[512];
[shader("compute")]
[numthreads(256, 1, 1)]
void csSum(uint lane : SV_GroupIndex) {
    const uint n = g.groups, part = (n + 255u) / 256u, first = min(lane * part, n), end = min(first + part, n);
    uint own = 0u;
    [loop] for (uint i = first; i < end; ++i) own += g.sums[i];
    gsSum[lane] = own;
    uint half_ = 0u;
    [loop] for (uint by = 1u; by < 256u; by *= 2u) {
        GroupMemoryBarrierWithGroupSync();
        const uint v = gsSum[half_ + lane] + (lane >= by ? gsSum[half_ + lane - by] : 0u);
        half_ ^= 256u;
        gsSum[half_ + lane] = v;
    }
    GroupMemoryBarrierWithGroupSync();
    uint sum = gsSum[half_ + lane] - own;
    if (lane == 255u) {
        const uint all = sum + own, has = min(all, g.drawn->room);
        g.drawn->points = all;
        g.drawn->pointGroups[0] = (has + 63u) / 64u, g.drawn->pointGroups[1] = 1u, g.drawn->pointGroups[2] = 1u;
        g.drawn->pieceGroups[0] = (has + 127u) / 128u, g.drawn->pieceGroups[1] = 1u, g.drawn->pieceGroups[2] = 1u;
        float least = 1e30, most = 0.0;
        [loop] for (uint k = 0; k < g.head->bodies; ++k) {
            StrandsBody* b = g.bodies + k;
            const BodyHead h = *b->head;
            float near = 1e30, far = -1e30;
            [loop] for (uint j = 0; j < 24u; ++j) {
                const float z = mapped(b->picture[j >> 3], h.from + h.cell / h.per * select((uint3(j, j >> 1, j >> 2) & 1u) != 0u, h.most, h.least)).z;
                near = min(near, z), far = max(far, z);
            }
            if (far > 0.0) least = min(least, 1.0 / far), most = max(most, 1.0 / max(near, 1e-2 * far));
        }
        g.drawn->least = min(least, most), g.drawn->most = most;
    }
    [loop] for (uint i = first; i < end; ++i) {
        const uint of = g.sums[i];
        g.sums[i] = sum;
        sum += of;
    }
}

groupshared uint gsPick[64];
[shader("compute")]
[numthreads(64, 1, 1)]
void csList(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    StrandsBody* b = g.bodies + g.body;
    const uint strand = group.x * 64u + lane, own = strand < b->strands ? g.picks[b->first + strand] : 0u, n = own >> 16;
    gsPick[lane] = n;
    GroupMemoryBarrierWithGroupSync();
    if (n == 0u) return;
    uint to = g.sums[b->firstGroup + group.x];
    [loop] for (uint k = 0; k < lane; ++k) to += gsPick[k];
    if (to + n > g.drawn->room) {  // the frame is drawn again with more; what is left of the room is nobody's
        const PointOf none = { POINT_LAST, 0u };
        [loop] for (; to < g.drawn->room; ++to) g.points[to] = none;
        return;
    }
    [loop] for (uint k = 0; k < n; ++k) {
        const uint rows = b->each - 1u, row = n - 1u <= rows ? (k * rows + (n - 1u) / 2u) / (n - 1u) : min(k * rows / (n - 1u), rows);
        const uint on = n - 1u <= rows ? 0u : (k * rows - row * (n - 1u)) * 512u / (n - 1u);
        const PointOf p = { strand * b->each + row | on << POINT_ON | (k + 1u == n ? POINT_LAST : 0u), (own & 0xffffu) | g.body << 16 };
        g.points[to + k] = p;
    }
}
