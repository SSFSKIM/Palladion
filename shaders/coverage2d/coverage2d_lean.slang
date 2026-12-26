// The tiles all of whose paints are PAINT_LEAN: solids, gradients, blurred pictures and upright images. The group works a
// tile's paints out together before any lane walks its pixel's list, which then reads them from the group's memory: paint code
// that merely stands in that walk costs it more than the paints do. The list is taken in batches, as far as the memory holds
// what they paint. Part of coverage2d_levels.slang.
//
//   a soft paint (a gradient, a blurred picture) that covers a tile is nearly always so even there that 25 points say what it
//     is everywhere, by quadratics between them; where they don't, each lane asks for its own pixel's
//   soft paints that lie on one another are one, d to a + b d by channel
//   an image is filtered along its rows once for all pixels of a column
static const uint kPool = 1536u, kBatch = 32u, kPixels = 256u;
static const uint SOFT_ROOM = 105u;  // 25 points, at pixels 0, 4, 8, 12 and 16, then five a row of the tile
// An image's: by the tile's rows, the weights; its columns' the same; the first of each row's four texel rows; the first of each
// column's four texels; its tint; and its flags, how many texel rows there are, and where in the group's memory.
static const uint IMAGE_ACROSS = 16u, IMAGE_FIRSTS = 32u, IMAGE_TINT = 40u, IMAGE_MORE = 41u, IMAGE_HEAD = 42u;
static const uint P_PLAIN = 0u, P_SOFT = 1u, P_IMAGE = 2u, P_OWN = 3u, P_RUN = 4u, P_OPEN = 5u, P_MASK = 6u, P_CLOSE = 7u;
//   P_PLAIN  its colour, then what it lets through
//   P_CLOSE  the end's words
static const float kSoftOff = 0.0009765625f;
groupshared uint4 sPool[kPool];
groupshared uint sRoom[kBatch];
groupshared uint4 sRows[kBatch];  // an image's: low0, low1, until | first << 8 | rows << 16
groupshared uint sPaint[kBatch];  // P_* | blend << 4 | opaque << 8 | edged << 9 | how many a run joins << 10 | place in the pool << 16
groupshared uint sSoft, sJoin, sImages, sOwn, sStop;  // by entry; sJoin: soft, and lies on what is below by a and b alone

uint bitsBelow(uint n) { return n >= 32u ? 0xFFFFFFFFu : (1u << n) - 1u; }
uint placeIn(uint paint) { return paint >> 16; }
uint inRow(uint mask, uint at) {  // how many bits in a row are set from `at` on
    const uint left = ~(mask >> at);
    return left == 0u ? 32u : firstbitlow(left);
}
float3 softWeights(uint at) {  // of the points about pixel `at` of eight
    const float s = float(at) * 0.25f;
    return float3((0.5f * (s - 1.0f)) * (s - 2.0f), s * (2.0f - s), (0.5f * s) * (s - 1.0f));
}
float4 softBy(uint mode, float4 c) { return mode == BLEND_SCREEN ? 1.0f - c : float4(1.0f - c.w); }  // what it leaves of what is below
uint4 softAt(uint at, float3 along) {
    const float4 v = (along.x * asfloat(sPool[at]) + along.y * asfloat(sPool[at + 1u])) + along.z * asfloat(sPool[at + 2u]);
    return uint4(clamp(v, float4(0.0f), float4(1.0f)) * 16777216.0f + 0.5f);
}
uint4 leanAt(Row row, uint2 p) {
    if ((row.what() & 15u) == PAINT_PICTURE) return pictureAt<false>(g.places, row, p, float2(p));
    return gradientAt<false, false>(g.paints, g.places, row, float2(p));
}
// Whether its points, four pixels apart, show all it has: of a gradient a place at which it bends always is seen by the third
// differences where it is the only one in the tile; of more, up to one between two points, each has to be too slight to be seen.
bool mayBeSoft(Row row) {
    if ((g.base & COMPOSE_EXACT) != 0u) return false;
    const uint what = row.what();
    if ((what & 15u) == PAINT_PICTURE) {
        if ((what & PICTURE_OWN) != 0u) return false;
        const float4 turn = abs(asfloat(g.places[row.at() + PICTURE_TURN / 4]));
        return all(turn <= 0.5f);
    }
    const float reach = asfloat((what & 15u) == PAINT_RADIAL ? g.paints[row.more() + PLACE_REACH] : row.more());
    const float2 list = asfloat(*(uint2*)(g.paints + (row.at() + LIST_NARROW)));
    return 32.0f * reach <= list.x || (8.0f * reach <= list.x && 2.0f * reach * list.y <= 0.00048828125f);
}

// The texel rows of an image that a tile sees: two stretches of the copy where a border of what repeats lies in the tile.
struct ImageRows {
    uint until, first;  // the pixel row from which on it is the second, and how many texel rows the first has
    int low0, low1;
    uint rows;
    __init(ImageLine line, uint top) {
        const ImageAxis a = line.at(fineOf(float2(float(top))).y), b = line.at(fineOf(float2(float(top + 15u))).y);
        until = 16u;
        first = uint(abs(a.cell - b.cell)) + 4u;
        low0 = min(a.cell, b.cell);
        low1 = 0;
        rows = first;
        if (a.moved == b.moved && a.back == b.back) return;
        int last = a.cell, next = b.cell;
        [loop] for (uint y = 1u; y < 16u; ++y) {
            const ImageAxis c = line.at(fineOf(float2(float(top + y))).y);
            if (c.moved != a.moved || c.back != a.back) {
                until = y;
                next = c.cell;
                break;
            }
            last = c.cell;
        }
        first = uint(abs(a.cell - last)) + 4u;
        low0 = min(a.cell, last);
        low1 = min(next, b.cell);
        rows = first + uint(abs(next - b.cell)) + 4u;
    }
};

// Makes the paints of the entries from `from` on, and says how many of them. A lane that is not `mine` helps with what is made
// together.
uint paintsOf(uint* list, uint left, uint tile, uint q, bool mine) {
    const uint2 corner = pixelOf(tile, 0u);
    if (q < kBatch && q < left) {
        const uint entry = list[q];
        uint paint = P_PLAIN, room = 0u;
        if ((entry >> 30) != 3u) {
            let row = rowOf(entry);
            const uint what = row.what(), kind = what & 15u, mode = PAINT_BLEND(what);
            if (kind == PAINT_IMAGE) {
                const ImageRows rows = ImageRows(ImageLine(g.places + row.at(), 1u), corner.y);
                sRows[q] = uint4(uint(rows.low0), uint(rows.low1), rows.until | rows.first << 8 | rows.rows << 16, 0u);
                paint = P_IMAGE, room = IMAGE_HEAD + 16u * rows.rows;
                InterlockedOr(sImages, 1u << q);
            } else if (kind != PAINT_SOLID) {
                if (mayBeSoft(row)) {
                    paint = P_SOFT, room = SOFT_ROOM;
                    InterlockedOr(sSoft, 1u << q);
                    // Which draw is picked is known of each alone.
                    if ((g.base >> 31) == 0u && (entry >> 31) == 0u && (mode == BLEND_NORMAL || mode == BLEND_SCREEN)) InterlockedOr(sJoin, 1u << q);
                } else {
                    paint = P_OWN, room = kPixels;
                    InterlockedOr(sOwn, 1u << q);
                }
            }
            paint |= mode << 4 | ((what & PAINT_OPAQUE) != 0u ? 256u : 0u) | (entry >> 31) << 9;
            if (kind == PAINT_SOLID) room = 2u;
        } else {
            const uint kind = (entry >> 28) & 3u;
            paint = kind == 0u ? P_OPEN : kind == 1u ? P_MASK : P_CLOSE;
            if (paint == P_CLOSE) room = 1u;
        }
        sPaint[q] = paint;
        sRoom[q] = room;
    }
    GroupMemoryBarrierWithGroupSync();
    uint count = min(left, kBatch);
    const uint most = kPool - (sSoft != 0u ? kPixels : 0u);  // what is not even after all has a pixel's room more
    if (q < count) {
        uint at = 0u;
        for (uint j = 0u; j < q; ++j) at += sRoom[j];
        if (at + sRoom[q] > most) InterlockedMin(sStop, q);
        sPaint[q] |= at << 16;
    }
    GroupMemoryBarrierWithGroupSync();
    count = min(count, sStop);
    if (q < count) {
        const uint paint = sPaint[q], kind = paint & 15u;
        if (kind == P_PLAIN) {
            let row = rowOf(list[q]);
            sPool[placeIn(paint)] = row.color;
            sPool[placeIn(paint) + 1u].x = asuint(solidOf(row.color, row.keep(), row.what()).keep.x);
        } else if (kind == P_CLOSE) sPool[placeIn(paint)] = ((uint4*)(g.paints + g.ends))[list[q] & 0x0FFFFFFFu];
    }
    const uint soft = sSoft & bitsBelow(count), images = sImages & bitsBelow(count), softs = countbits(soft), k = q & 31u;
    if (k < 25u) [loop] for (uint l = q >> 5; l < softs; l += 8u) {
        const uint j = nthSetBit(soft, l);
        sPool[placeIn(sPaint[j]) + k] = asuint(float4(leanAt(rowOf(list[j]), corner + 4u * uint2(k % 5u, k / 5u))) * asfloat(0x33800000u));
    }
    [loop] for (uint n = q; n < 32u * countbits(images); n += 256u) {  // along each image's two axes
        const uint j = nthSetBit(images, n >> 5), at = placeIn(sPaint[j]), axis = 1u - ((n >> 4) & 1u), i = n & 15u;
        uint4* place = g.places + rowOf(list[j]).at();
        const ImageAxis a = ImageLine(place, axis).at(int((axis == 0u ? corner.x : corner.y) + i) << 8);
        sPool[at + IMAGE_ACROSS * (1u - axis) + i] = asuint(a.weights);
        uint cell = uint(a.cell);
        if (axis != 0u) {
            const uint4 rows = sRows[j];
            cell = i < (rows.z & 255u) ? cell - rows.x : ((rows.z >> 8) & 255u) + (cell - rows.y);
        }
        sPool[at + IMAGE_FIRSTS + 4u * (1u - axis) + (i >> 2)][i & 3u] = cell;
    }
    if (q < count && ((images >> q) & 1u) != 0u) {
        let row = rowOf(list[q]);
        const uint4 head = g.places[row.at()];
        sPool[placeIn(sPaint[q]) + IMAGE_TINT] = row.color;
        sPool[placeIn(sPaint[q]) + IMAGE_MORE] = head;
    }
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint m = images; m != 0u; m &= m - 1u) {
        const uint j = firstbitlow(m), at = placeIn(sPaint[j]), i = q & 15u;
        const uint4 rows = sRows[j], head = sPool[at + IMAGE_MORE];
        const float4 weights = asfloat(sPool[at + IMAGE_ACROSS + i]);
        uint* copy = addressOf(head.xy) + sPool[at + IMAGE_FIRSTS + 4u + (i >> 2)][i & 3u];
        [loop] for (uint r = q >> 4; r < (rows.z >> 16); r += 16u) {
            const uint first = (rows.z >> 8) & 255u, of = r < first ? rows.x + r : rows.y + (r - first);
            sPool[at + IMAGE_HEAD + 16u * r + i] = asuint(imageAlong(copy + of * head.z, weights));
        }
    }
    [loop] for (uint n = q; n < 20u * softs; n += 256u) {  // the third differences along the lines, which a quadratic has none of
        const uint l = n / 20u, m = n - 20u * l, line = (m >> 1) % 5u, begin = m & 1u, along = m < 10u ? 1u : 5u, j = nthSetBit(soft, l);
        const uint at = placeIn(sPaint[j]) + line * (6u - along) + begin * along;
        const float4 d = (asfloat(sPool[at]) - asfloat(sPool[at + 3u * along])) - 3.0f * (asfloat(sPool[at + along]) - asfloat(sPool[at + 2u * along]));
        if (any(abs(d) > kSoftOff)) InterlockedAnd(sSoft, ~(1u << j));
    }
    GroupMemoryBarrierWithGroupSync();
    uint rough = soft & ~sSoft;
    const uint used = placeIn(sPaint[count - 1u]) + sRoom[count - 1u], more = (kPool - used) / kPixels;
    if (countbits(rough) > more) count = nthSetBit(rough, more);
    rough &= bitsBelow(count);
    const uint even = soft & ~rough & bitsBelow(count), joins = sJoin & even, runs = joins & ~(joins << 1) & (joins >> 1);
    if (k < 25u) [loop] for (uint r = q >> 5; r < countbits(runs); r += 8u) {
        const uint j = nthSetBit(runs, r), n = inRow(joins, j), at = placeIn(sPaint[j]) + k;
        float4 a = asfloat(sPool[at]), b = softBy((sPaint[j] >> 4) & 15u, a);
        [loop] for (uint m = 1u; m < n; ++m) {
            const float4 c = asfloat(sPool[at + SOFT_ROOM * m]), kept = softBy((sPaint[j + m] >> 4) & 15u, c);
            a = c + kept * a;
            b = kept * b;
        }
        sPool[at] = asuint(a);
        sPool[at + SOFT_ROOM] = asuint(b);
    }
    if (mine) [loop] for (uint m = (sOwn & bitsBelow(count)) | rough; m != 0u; m &= m - 1u) {
        const uint j = firstbitlow(m);
        const uint at = ((rough >> j) & 1u) != 0u ? used + kPixels * countbits(rough & bitsBelow(j)) : placeIn(sPaint[j]);
        sPool[at + q] = leanAt(rowOf(list[j]), corner + uint2(q & 15u, q >> 4));
    }
    GroupMemoryBarrierWithGroupSync();
    if (q < count) {
        const uint paint = sPaint[q];
        if (((rough >> q) & 1u) != 0u) sPaint[q] = (paint & 0xFFF0u) | P_OWN | (used + kPixels * countbits(rough & bitsBelow(q))) << 16;
        else if (((runs >> q) & 1u) != 0u) sPaint[q] = (paint & 0xFFFF03F0u) | P_RUN | inRow(joins, q) << 10;
    }
    const uint lines = (even & ~joins) | (joins & ~(joins << 1)) | (runs << 1);
    [loop] for (uint n = q; n < 80u * countbits(lines); n += 256u) {
        const uint l = n / 80u, m = n - 80u * l, y = m / 5u, at = placeIn(sPaint[nthSetBit(lines, l)]), of = at + 10u * (y >> 3) + m % 5u;
        const float3 w = softWeights(y & 7u);
        sPool[at + 25u + m] = asuint((w.x * asfloat(sPool[of]) + w.y * asfloat(sPool[of + 5u])) + w.z * asfloat(sPool[of + 10u]));
    }
    if (q == 0u) sSoft = sJoin = sImages = sOwn = 0u, sStop = kBatch;
    GroupMemoryBarrierWithGroupSync();
    return count;
}

uint4 imageIn(uint at, uint q) {
    const uint y = q >> 4;
    const float4 by = asfloat(sPool[at + y]), tint = asfloat(sPool[at + IMAGE_TINT]);
    const uint row = at + IMAGE_HEAD + 16u * sPool[at + IMAGE_FIRSTS + (y >> 2)][y & 3u] + (q & 15u);
    float4 sum = by.x * asfloat(sPool[row]);
    sum = sum + by.y * asfloat(sPool[row + 16u]);
    sum = sum + by.z * asfloat(sPool[row + 32u]);
    sum = sum + by.w * asfloat(sPool[row + 48u]);
    return imageColour(sum, sPool[at + IMAGE_MORE][IMAGE_FLAGS], tint);
}

[shader("compute")]
[numthreads(256, 1, 1)]
void coverage_few(uint3 group : SV_GroupID, uint q : SV_GroupIndex) {
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    let pair = g.tiles + g.list + 2u * (g.begin + slot);
    const uint tile = pair[0];
    const uint2 p = pixelOf(tile, q);
    Walk w = Walk(pair[1], q);
    const bool mine = !w.isComplex() && (kCheck || inside(p));
#ifdef COVERAGE2D_FOUND
    foundStart(q);
    uint read = 0u, trips = 0u;
#endif
    if (q == 0u) sSoft = sJoin = sImages = sOwn = 0u, sStop = kBatch;
    GroupMemoryBarrierWithGroupSync();
    Levels<kMostBelow, false> on;
    on.start();
    [loop] for (uint from = 0u; from < w.entries;) {
        const uint count = paintsOf(w.record + (w.first + from), w.entries - from, tile, q, mine);
#ifdef COVERAGE2D_FOUND
        if (mine) trips += count;
#endif
        if (mine) [loop] for (uint j = 0u; j < count; ++j) {
            const uint paint = sPaint[j], kind = paint & 15u, at = paint >> 16;
            const uint line = at + 25u + 5u * (q >> 4) + 2u * ((q >> 3) & 1u);
            uint mode = (paint >> 4) & 15u;
            uint4 c;
            if (kind == P_RUN) {
                const float3 along = softWeights(q & 7u);
                const uint4 a = softAt(line, along), b = softAt(line + SOFT_ROOM, along), d = on.top.color;
                on.top.color = min(a + uint4(mulFixed(d.x, b.x), mulFixed(d.y, b.y), mulFixed(d.z, b.z), mulFixed(d.w, b.w)), kOne);
                on.top.at.keep *= float(b.w) * asfloat(0x33800000u);
                j += ((paint >> 10) & 63u) - 1u;
                continue;
            }
            if (kind == P_OPEN || kind == P_MASK) {
                on.open(kind == P_MASK);
                continue;
            }
            if (kind == P_CLOSE) {
                const End e = endBy(sPool[at]);
                c = on.close(e);
                mode = e.blend;
            } else {
                const uint hit = w.next((paint & 512u) << 22);
                if (hit == 0u) continue;
#ifdef COVERAGE2D_FOUND
                if (hit != 1u) ++read;
#endif
                float keep;
                if (kind == P_PLAIN) {
                    c = sPool[at];
                    keep = asfloat(sPool[at + 1u].x);
                } else {
                    if (kind == P_SOFT) {
                        c = softAt(line, softWeights(q & 7u));
                        if ((paint & 256u) != 0u) c.w = kOne;
                        c.xyz = min(c.xyz, c.w);
                    } else if (kind == P_IMAGE) c = imageIn(at, q);
                    else c = sPool[at + q];
                    if (all(c == 0u)) continue;
                    keep = BLEND_KEEPS(mode) ? 1.0f : float(kOne - c.w) * asfloat(0x33800000u);
                }
                uint cover = 65536u, bits = 15u;
                if (hit != 1u) {
                    const uint v = w.record[hit];
                    cover = v & 0x1FFFFu;
                    bits = v >> 17;
                }
                c = scaled(c, cover);
                if ((bits & 1u) != 0u) {
                    on.top.at.keep.x *= keep;
                    if ((g.base >> 31) != 0u) on.top.at.entity = rowOf(w.record[w.first + from + j]).entity();
                }
                if ((bits & 2u) != 0u) on.top.at.keep.y *= keep;
                if ((bits & 4u) != 0u) on.top.at.keep.z *= keep;
                if ((bits & 8u) != 0u) on.top.at.keep.w *= keep;
            }
            if (any(c != 0u)) on.top.color = blend<false>(mode, on.top.color, c);
        }
        from += count;
        GroupMemoryBarrierWithGroupSync();
    }
    if (mine && inside(p)) store<true>(tile, q, p, recordOf(on.top.color, on.top.at.keep), on.top.at.entity, opaqueTile(w.record));
#ifdef COVERAGE2D_FOUND
    foundAdd(trips, read, read, 0u);
    foundEnd(q, tile, 0u);
    uint any_ = 0u;
    if ((w.record[1] & 1u) != 0u) [ForceUnroll] for (uint k = 0u; k < 8u; ++k) any_ |= w.record[2u + k];
    if (any_ == 0u && q < 4u) g.found[8u * tile + 4u + q] = 0u;
#endif
}
