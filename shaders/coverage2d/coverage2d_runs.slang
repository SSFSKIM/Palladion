// Runs of smooth draws. In a tile, draws that cover it whole and change slowly over it are drawn together at four by four
// of its pixels, and every pixel takes the cubic through those. A run turns what lies below it into A + B x below, a
// channel at a time: normal and screen always do, multiply where all below is opaque. Part of coverage2d_compose.slang,
// with PAINTS: the lanes of a tile's group share the work.
static const uint kMostRuns = 8u, kSlots = 16u, kLeast = 3u;  // of a tile; parts that runs are drawn in; draws in a run

groupshared uint sSmooth[256];       // by entry: 1 if it is smooth; then 1 + the run that begins there
groupshared uint sRun[kMostRuns];    // its first entry | its end << 8 | its first part << 16 | a part's draws << 24
groupshared uint sRuns;
groupshared float4 sNodeA[16u * kSlots], sNodeB[16u * kSlots];
groupshared uint4 sLine[64u * kMostRuns];  // A and B, 16 bits a channel

// Whether a cubic through 0, 5, 10 and 15 holds it over the tile whose first pixel is `corner`.
bool smoothOver(Row row, uint2 corner) {
    const uint what = row.what(), kind = what & 15u;
    if ((what & PAINT_RARE) != 0u) return false;
    if (kind == PAINT_SOLID) return true;
    if (kind == PAINT_PICTURE) {  // cells of a third of its width, four pixels or more
        if ((what & (PICTURE_KEPT | PICTURE_OWN)) != PICTURE_KEPT) return false;
        const float4 turn = asfloat(g.places[row.at() + PICTURE_TURN / 4]);
        return dot(turn, turn) <= 0.125f;
    }
    if (kind == PAINT_IMAGE) return false;
    const Place place = Place(g.paints, row);
    float t;
    float3 at;
    if ((what & (PLACE_OUTSIDE | PLACE_BELOW | PLACE_ABOVE)) != 0u || !place.coordinate(corner + 7u, t, at)) return false;
    const float reach = place.u.w, across = 26.0f * reach;  // from the middle to a corner, and half a pixel
    if (kind == PAINT_RADIAL && at.z < 2304.0f * reach * reach) return false;  // within 24 pixels or so of its middle
    float a = t - across, b = t + across;
    const uint spread = PAINT_SPREAD(what);
    if (spread != SPREAD_PAD) {
        const float base = floor(a);
        a -= base;
        b -= base;
        if (b > 1.0f) return false;
        if (spread == SPREAD_REFLECT && base - 2.0f * floor(0.5f * base) != 0.0f) {
            const float c = 1.0f - a;
            a = 1.0f - b;
            b = c;
        }
    }
    const float cells = float(1u << PAINT_BITS(what));
    uint* list = g.paints + row.at();
    float* bends = (float*)(list + list[LIST_BENDS]);
    const float bend = bends[uint(clamp(floor(b * cells), -1.0f, cells) + 1.0f)] - bends[uint(clamp(floor(a * cells), -1.0f, cells) + 1.0f)];
    return bend * (b - a) <= 0.002f;
}

float4 unitOf(uint4 c) { return float4(c) * asfloat(0x33800000u); }
// A draw on top of what a run does so far.
void onto(inout float4 A, inout float4 B, uint mode, float4 c) {
    float4 keep = float4(1.0f - c.w);
    float4 add = c;
    if (mode == BLEND_SCREEN) keep = 1.0f - c;
    else if (mode == BLEND_MULTIPLY) {
        keep = keep + c;
        add = float4(0.0f);
    }
    A = A * keep + add;
    B = B * keep;
}
uint packed(float2 v) {  // from -1/8 to 9/8 or so
    const uint2 k = uint2(clamp((v + 0.125f) * 52428.0f + 0.5f, float2(0.0f), float2(65535.0f)));
    return k.x | (k.y << 16);
}
float4 unpacked(uint2 v) { return float4(float(v.x & 0xFFFFu), float(v.x >> 16), float(v.y & 0xFFFFu), float(v.y >> 16)); }
float4 cubicAt(uint k) {
    const float t = float(k) * 0.2f, u = 1.0f - t, v = 2.0f - t, w = 3.0f - t;
    return float4(((u * v) * w) * (1.0f / 6.0f), ((t * v) * w) * 0.5f, ((t * u) * w) * -0.5f, ((t * u) * v) * (1.0f / 6.0f));
}

// Finds a tile's runs and draws them. `multiply`: all below them is opaque.
void drawRuns(uint tile, uint* record, uint lane, bool multiply) {
    const uint entries = record[0], first = (record[1] & 1u) != 0u ? 10u : 2u;
    const uint2 corner = pixelOf(tile, 0u);
    if (lane == 0u) sRuns = 0u;
    {
        uint is = 0u;
        if (lane < entries) {
            const uint entry = record[first + lane];
            if ((entry >> 31) == 0u) {
                const Row row = rowOf(entry);
                const uint mode = PAINT_BLEND(row.what());
                if (mode == BLEND_NORMAL || mode == BLEND_SCREEN || (multiply && mode == BLEND_MULTIPLY)) is = smoothOver(row, corner) ? 1u : 0u;
            }
        }
        sSmooth[lane] = is;
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u && entries <= 255u) {
        uint runs = 0u, all_ = 0u, begin = 0u;
        for (uint j = 0u; j <= entries; ++j) {
            const bool is = j < entries && sSmooth[j] != 0u;
            sSmooth[j] = 0u;
            if (is) continue;
            if (j - begin >= kLeast && runs < kMostRuns) {
                sSmooth[begin] = 1u + runs;
                sRun[runs++] = begin | (j << 8);
                all_ += j - begin;
            }
            begin = j + 1u;
        }
        const uint each = runs == 0u ? 1u : (all_ + kSlots - runs - 1u) / (kSlots - runs);
        uint slot = 0u;
        for (uint r = 0u; r < runs; ++r) {
            const uint n = (sRun[r] >> 8) - (sRun[r] & 255u);
            sRun[r] |= (slot << 16) | (each << 24);
            slot += (n + each - 1u) / each;
        }
        sRuns = runs;
    }
    GroupMemoryBarrierWithGroupSync();
    const uint runs = sRuns;
    if (runs == 0u) return;
    {   // sixteen lanes a part
        const uint slot = lane >> 4, node = lane & 15u;
        uint j = 0u, end = 0u;
        for (uint r = 0u; r < runs; ++r) {
            const uint run = sRun[r], from = (run >> 16) & 255u, each = run >> 24, stop = (run >> 8) & 255u;
            if (slot < from) break;
            j = (run & 255u) + (slot - from) * each;
            end = min(j + each, stop);
        }
        float4 A = float4(0.0f), B = float4(1.0f);
        const uint2 p = corner + 5u * uint2(node & 3u, node >> 2);
        for (; j < end; ++j) {
            const DrawnF d = drawnF(g.paints, g.places, rowOf(record[first + j]), p);
            onto(A, B, d.mode, d.color);
        }
        sNodeA[lane] = A;
        sNodeB[lane] = B;
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane < 16u * runs) {  // a run's parts, one on another
        const uint run = sRun[lane >> 4], node = lane & 15u, from = (run >> 16) & 255u, each = run >> 24;
        const uint parts = (((run >> 8) & 255u) - (run & 255u) + each - 1u) / each;
        if (parts > 1u) {
            float4 A = sNodeA[16u * from + node], B = sNodeB[16u * from + node];
            for (uint k = 1u; k < parts; ++k) {
                const float4 b = sNodeB[16u * (from + k) + node];
                A = A * b + sNodeA[16u * (from + k) + node];
                B = B * b;
            }
            sNodeA[16u * from + node] = A;
            sNodeB[16u * from + node] = B;
        }
    }
    GroupMemoryBarrierWithGroupSync();
    for (uint i = lane; i < 64u * runs; i += 256u) {  // along x
        const uint from = 16u * ((sRun[i >> 6] >> 16) & 255u) + 4u * ((i >> 4) & 3u);
        const float4 w = cubicAt(i & 15u);
        const float4 A = ((w.x * sNodeA[from] + w.y * sNodeA[from + 1u]) + w.z * sNodeA[from + 2u]) + w.w * sNodeA[from + 3u];
        const float4 B = ((w.x * sNodeB[from] + w.y * sNodeB[from + 1u]) + w.z * sNodeB[from + 2u]) + w.w * sNodeB[from + 3u];
        sLine[i] = uint4(packed(A.xy), packed(A.zw), packed(B.xy), packed(B.zw));
    }
    GroupMemoryBarrierWithGroupSync();
}
// A run at pixel q, on `below`; gives the entry after it.
uint runAt(uint run, uint q, float4 w, inout float4 below, out float keep) {
    const uint at = 64u * run + (q & 15u);
    float4 A = float4(0.0f), B = float4(0.0f);
    [ForceUnroll] for (uint j = 0u; j < 4u; ++j) {
        const uint4 v = sLine[at + 16u * j];
        A += w[j] * unpacked(v.xy);
        B += w[j] * unpacked(v.zw);
    }
    A = A * (1.0f / 52428.0f) - 0.125f;
    B = B * (1.0f / 52428.0f) - 0.125f;
    below = clamp(A + B * below, float4(0.0f), float4(1.0f));
    keep = clamp(B.w, 0.0f, 1.0f);
    return (sRun[run] >> 8) & 255u;
}
