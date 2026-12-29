// The tiles all of whose paints are PAINT_LEAN: solids, gradients, blurred pictures and upright images. The group works a
// tile's paints out together before any lane walks its pixel's list, which then reads them from the group's memory: paint code
// that merely stands in that walk costs it more than the paints do. The list is taken in batches, as far as the memory holds
// what they paint. Part of coverage2d_levels.slang.
//
//   a soft paint (a gradient, a blurred picture) that covers a tile is nearly always so even there that 25 points say what it
//     is everywhere, by quadratics between them; where they don't, each lane asks for its own pixel's
//   an image is filtered along its rows once for all pixels of a column
static const uint kPool = 2100u, kBatch = 32u, kPixels = 256u;
static const uint SOFT_ROOM = 105u;  // 25 points, at pixels 0, 4, 8, 12 and 16, then five a row of the tile
// An image's: by the tile's rows, the weights; its columns' the same; the first of each row's four texel rows; the first of each
// column's four texels; its tint; its picture's head (its flags, how many texel rows there are); then those rows.
static const uint IMAGE_ACROSS = 32u, IMAGE_FIRSTS = 64u, IMAGE_TINT = 80u, IMAGE_MORE = 82u, IMAGE_HEAD = 84u;
static const uint P_PLAIN = 0u, P_SOFT = 1u, P_IMAGE = 2u, P_OWN = 3u, P_OPEN = 4u, P_MASK = 5u, P_CLOSE = 6u, P_MADE = 7u;
//   P_PLAIN  its colour, then what it lets through
//   P_CLOSE  the end's words
//   P_MADE   nothing: its number is in sRows
static const float kSoftOff = 0.0009765625f;
groupshared uint2 sPool[kPool];  // a colour by sixteen bits a channel, or half of what is held whole
uint2 packed16(float4 c) {
    uint4 v = uint4(clamp(c, float4(0.0f), float4(1.0f)) * 65535.0f + 0.5f);
    v = max(v, select(c > 0.0f, uint4(1u), uint4(0u)));  // what is there at all stays, however faint: it has an id
    return uint2(v.x | v.y << 16, v.z | v.w << 16);
}
float4 unpacked16(uint2 v) { return float4(uint4(v.x & 0xFFFFu, v.x >> 16, v.y & 0xFFFFu, v.y >> 16)); }  // of 65535ths
void hold(uint at, float4 c) { sPool[at] = packed16(c); }
float4 heldRaw(uint at) { return unpacked16(sPool[at]); }
static const float kHeld = 1.0f / 65535.0f;
float4 held(uint at) { return heldRaw(at) * kHeld; }
void holdWhole(uint at, uint4 v) { sPool[at] = v.xy, sPool[at + 1u] = v.zw; }
uint4 heldWhole(uint at) { return uint4(sPool[at], sPool[at + 1u]); }
// What an image's four texels along a row come to, of 255ths, which a sharp filter takes a little beyond them: 170 to each, from
// where nothing is, so that nothing stays nothing.
static const float kAlongFrom = 10880.0f, kAlongUnit = 170.0f;
void holdAlong(uint at, float4 c) { hold(at, (c * kAlongUnit + kAlongFrom) * kHeld); }
float4 heldAlong(uint at) { return heldRaw(at) - kAlongFrom; }
groupshared uint sRoom[kBatch];
groupshared uint4 sRows[kBatch];  // an image's: low0, low1, until | first << 8 | rows << 16; P_MADE: its number
groupshared uint sPaint[kBatch];  // P_* | blend << 4 | opaque << 8 | edged << 9 | place in the pool << 16
groupshared uint sSoft, sImages, sOwn, sStop;  // by entry

uint bitsBelow(uint n) { return n >= 32u ? 0xFFFFFFFFu : (1u << n) - 1u; }
uint placeIn(uint paint) { return paint >> 16; }
float3 softWeights(uint at) {  // of the points about pixel `at` of eight
    const float s = float(at) * 0.25f;
    return float3((0.5f * (s - 1.0f)) * (s - 2.0f), s * (2.0f - s), (0.5f * s) * (s - 1.0f));
}
float4 softAt(uint at, float3 along, bool opaque) {
    float4 c = ((along.x * heldRaw(at) + along.y * heldRaw(at + 1u)) + along.z * heldRaw(at + 2u)) * kHeld;
    if (opaque) c.w = 1.0f;
    c = clamp(c, float4(0.0f), float4(1.0f));
    return float4(min(c.xyz, float3(c.w)), c.w);
}
float4 unitOf(uint4 c) { return float4(c) * asfloat(0x33800000u); }
uint4 leanAt(Row row, uint2 p) {
    if ((row.what() & 15u) == PAINT_PICTURE) return pictureAt<false, true>(g.places, row, p, float2(p));
    return gradientAt<false, false>(g.paints, g.places, row, pixelPlace(g.paints, g.places, row, row.what() & 15u, p, false));
}
// Whether its points, four pixels apart, show all it has: of a gradient a place at which it bends always is seen by the third
// differences, each over 12 pixels, where it is the only one in those; of more, up to one between two points, each has to be too
// slight to be seen. (`reach`: what it changes by over half a pixel.)
bool mayBeSoft(Row row, uint2 corner) {
    if ((g.base & COMPOSE_EXACT) != 0u) return false;
    const uint what = row.what();
    if ((what & 15u) == PAINT_PICTURE) {
        uint at = row.at(), of = what;
        if ((what & PICTURE_GROWN) != 0u) {  // the narrowest step in the tile, which lies at one of its corners
            uint least = GROWN_MOST;
            [loop] for (uint k = 0u; k < 4u; ++k) {
                const Between b = Between(g.places + at, float2(corner + 16u * uint2(k & 1u, k >> 1)));
                if (b.next < 0.0f) return false;
                least = min(least, b.step);
            }
            at += (1u + least) * (PICTURE_WORDS / 4);
            of = g.places[at + PICTURE_WHAT / 4][PICTURE_WHAT % 4];
        }
        if ((of & PICTURE_OWN) != 0u) return false;
        const float4 turn = abs(asfloat(g.places[at + PICTURE_TURN / 4]));
        return all(turn <= 0.5f);
    }
    const float reach = asfloat((what & 15u) == PAINT_RADIAL ? g.paints[row.more() + PLACE_REACH] : row.more());
    uint* list = g.paints + row.at();
    const float narrow = asfloat(list[LIST_NARROW]);
    return 24.0f * reach <= narrow || (8.0f * reach <= narrow && 2.0f * reach * asfloat(list[LIST_BEND]) <= 0.00048828125f);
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
            const bool made = isMade(entry);
            let row = made ? madeRow(entry) : rowOf(entry);
            const uint what = row.what(), kind = made ? PAINT_SOLID : what & 15u, mode = PAINT_BLEND(what);
            if (made) {
                sRows[q].x = numberOf(entry);
                paint = P_MADE;
            } else if (kind == PAINT_IMAGE) {
                const ImageRows rows = ImageRows(ImageLine(g.places + row.at(), 1u), corner.y);
                sRows[q] = uint4(uint(rows.low0), uint(rows.low1), rows.until | rows.first << 8 | rows.rows << 16, 0u);
                paint = P_IMAGE, room = IMAGE_HEAD + 16u * rows.rows;
                InterlockedOr(sImages, 1u << q);
            } else if (kind != PAINT_SOLID) {
                if (mayBeSoft(row, corner)) {
                    paint = P_SOFT, room = SOFT_ROOM;
                    InterlockedOr(sSoft, 1u << q);
                } else {
                    paint = P_OWN, room = kPixels;
                    InterlockedOr(sOwn, 1u << q);
                }
            }
            paint |= mode << 4 | ((what & PAINT_OPAQUE) != 0u ? 256u : 0u) | (entry >> 31) << 9;
            if (kind == PAINT_SOLID && !made) room = 3u;
        } else {
            const uint kind = (entry >> 28) & 3u;
            paint = kind == 0u ? P_OPEN : kind == 1u ? P_MASK : P_CLOSE;
            if (paint == P_CLOSE) room = 2u;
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
            holdWhole(placeIn(paint), asuint(unitOf(row.color)));
            sPool[placeIn(paint) + 2u].x = asuint(solidOf(row.color, row.keep(), row.what()).keep.x);
        } else if (kind == P_CLOSE) holdWhole(placeIn(paint), ((uint4*)(g.paints + g.ends))[list[q] & 0x0FFFFFFFu]);
    }
    const uint soft = sSoft & bitsBelow(count), images = sImages & bitsBelow(count), softs = countbits(soft), k = q & 31u;
    if (k < 25u) [loop] for (uint l = q >> 5; l < softs; l += 8u) {
        const uint j = nthSetBit(soft, l);
        hold(placeIn(sPaint[j]) + k, unitOf(leanAt(rowOf(list[j]), corner + 4u * uint2(k % 5u, k / 5u))));
    }
    [loop] for (uint n = q; n < 32u * countbits(images); n += 256u) {  // along each image's two axes
        const uint j = nthSetBit(images, n >> 5), at = placeIn(sPaint[j]), axis = 1u - ((n >> 4) & 1u), i = n & 15u;
        const ImageLine line = ImageLine(g.places + rowOf(list[j]).at(), axis);
        const uint begin = axis == 0u ? corner.x : corner.y;
        const ImageAxis a = line.at(int(begin + i) << 8);
        holdWhole(at + IMAGE_ACROSS * (1u - axis) + 2u * i, asuint(a.weights));
        if ((i & 1u) != 0u) continue;
        // One lane writes both: Metal stores one component by reading all and writing them back, and lanes that do so together undo each other.
        const uint4 rows = sRows[j];
        uint2 cells;
        [unroll] for (uint c = 0u; c < 2u; ++c) {
            const uint cell = c == 0u ? uint(a.cell) : uint(line.at(int(begin + i + c) << 8).cell);
            cells[c] = axis == 0u ? cell : i + c < (rows.z & 255u) ? cell - rows.x : ((rows.z >> 8) & 255u) + (cell - rows.y);
        }
        sPool[at + IMAGE_FIRSTS + 8u * (1u - axis) + (i >> 1)] = cells;
    }
    if (q < count && ((images >> q) & 1u) != 0u) {
        let row = rowOf(list[q]);
        const uint4 head = g.places[row.at()];
        holdWhole(placeIn(sPaint[q]) + IMAGE_TINT, row.color);
        holdWhole(placeIn(sPaint[q]) + IMAGE_MORE, head);
    }
    GroupMemoryBarrierWithGroupSync();
    [loop] for (uint m = images; m != 0u; m &= m - 1u) {
        // In range without an image too: where every lane has left a loop, lavapipe still reads what they would all read alike.
        const uint j = firstbitlow(m) & 31u, at = min(placeIn(sPaint[j]), kPool - IMAGE_HEAD), i = q & 15u;
        const uint4 rows = sRows[j], head = heldWhole(at + IMAGE_MORE);
        const float4 weights = asfloat(heldWhole(at + IMAGE_ACROSS + 2u * i));
        uint* copy = addressOf(head.xy) + sPool[at + IMAGE_FIRSTS + 8u + (i >> 1)][i & 1u];
        [loop] for (uint r = q >> 4; r < (rows.z >> 16); r += 16u) {
            const uint first = (rows.z >> 8) & 255u, of = r < first ? rows.x + r : rows.y + (r - first);
            holdAlong(at + IMAGE_HEAD + 16u * r + i, imageAlong(copy + of * head.z, weights));
        }
    }
    [loop] for (uint n = q; n < 20u * softs; n += 256u) {  // the third differences along the lines, which a quadratic has none of
        const uint l = n / 20u, m = n - 20u * l, line = (m >> 1) % 5u, begin = m & 1u, along = m < 10u ? 1u : 5u, j = nthSetBit(soft, l);
        const uint at = placeIn(sPaint[j]) + line * (6u - along) + begin * along;
        const float4 d = (held(at) - held(at + 3u * along)) - 3.0f * (held(at + along) - held(at + 2u * along));
        if (any(abs(d) > kSoftOff)) InterlockedAnd(sSoft, ~(1u << j));
    }
    GroupMemoryBarrierWithGroupSync();
    uint rough = soft & ~sSoft;
    const uint used = placeIn(sPaint[count - 1u]) + sRoom[count - 1u], more = (kPool - used) / kPixels;
    if (countbits(rough) > more) count = nthSetBit(rough, more);
    rough &= bitsBelow(count);
    const uint even = soft & ~rough & bitsBelow(count);
    if (mine) [loop] for (uint m = (sOwn & bitsBelow(count)) | rough; m != 0u; m &= m - 1u) {
        const uint j = firstbitlow(m);
        const uint at = ((rough >> j) & 1u) != 0u ? used + kPixels * countbits(rough & bitsBelow(j)) : placeIn(sPaint[j]);
        hold(at + q, unitOf(leanAt(rowOf(list[j]), corner + uint2(q & 15u, q >> 4))));
    }
    GroupMemoryBarrierWithGroupSync();
    if (((rough >> q) & 1u) != 0u && q < count) sPaint[q] = (sPaint[q] & 0xFFF0u) | P_OWN | (used + kPixels * countbits(rough & bitsBelow(q))) << 16;
    [loop] for (uint n = q; n < 80u * countbits(even); n += 256u) {
        const uint l = n / 80u, m = n - 80u * l, y = m / 5u, at = placeIn(sPaint[nthSetBit(even, l)]), of = at + 10u * (y >> 3) + m % 5u;
        const float3 w = softWeights(y & 7u);
        hold(at + 25u + m, ((w.x * heldRaw(of) + w.y * heldRaw(of + 5u)) + w.z * heldRaw(of + 10u)) * kHeld);
    }
    if (q == 0u) sSoft = sImages = sOwn = 0u, sStop = kBatch;
    GroupMemoryBarrierWithGroupSync();
    return count;
}

float4 imageIn(uint at, uint q) {
    const uint y = q >> 4;
    const float4 by = asfloat(heldWhole(at + 2u * y)), tint = asfloat(heldWhole(at + IMAGE_TINT));
    const uint row = at + IMAGE_HEAD + 16u * sPool[at + IMAGE_FIRSTS + (y >> 1)][y & 1u] + (q & 15u);
    float4 sum = by.x * heldAlong(row);
    sum = sum + by.y * heldAlong(row + 16u);
    sum = sum + by.z * heldAlong(row + 32u);
    sum = sum + by.w * heldAlong(row + 48u);
    return imageUnits(sum * (1.0f / kAlongUnit), heldWhole(at + IMAGE_MORE)[IMAGE_FLAGS], tint);
}

// `blend` in binary32: what these tiles paint is so rounded before it is laid, and no picture of theirs has to be the
// processor's to the bit (COMPOSE_EXACT is drawn by coverage_drawn).
float4 blendUnits(uint mode, float4 d, float4 s) {
    if (mode == BLEND_NORMAL) return min(s + d * (1.0f - s.w), float4(1.0f));  // a group's picture can hold more light than its alpha
    if (mode == BLEND_SCALE) return d * s.w;
    if (mode == BLEND_PLUS) return float4(min(d.xyz + s.xyz, float3(1.0f)), d.w);
    if (mode == BLEND_ATOP) return float4(min(s.xyz * d.w + d.xyz * (1.0f - s.w), float3(1.0f)), d.w);
    const float both = s.w * d.w;
    const float3 a = s.xyz * d.w, b = d.xyz * s.w;
    float3 t;
    if (mode == BLEND_SCREEN) t = (a + b) - min(s.xyz * d.xyz, b);
    else if (mode == BLEND_MULTIPLY) t = s.xyz * d.xyz;
    else if (mode == BLEND_DARKEN) t = min(a, b);
    else if (mode == BLEND_LIGHTEN) t = max(a, b);
    else {
        const float3 in_ = min(d.xyz, float3(d.w)), own = min(s.xyz, float3(s.w));
        if (mode == BLEND_OVERLAY) {
            const bool3 dark = 2.0f * in_ <= float3(d.w);
            const float3 x = 2.0f * (select(dark, own, d.w - in_) * select(dark, in_, s.w - own));
            t = select(dark, x, both - min(x, float3(both)));
        } else if (d.w > 0.0f) {  // soft light
            const float3 x = in_ / d.w, ax = s.w * x;
            const float3 up = select(x <= 0.25f, ((16.0f * x - 12.0f) * x + 4.0f) * x, sqrt(x));
            t = d.w * select(2.0f * own <= float3(s.w), ax - min((s.w - 2.0f * own) * (x * (1.0f - x)), ax), ax + (2.0f * own - s.w) * (up - min(up, x)));
        } else t = float3(0.0f);
    }
    return float4(min((t + s.xyz * (1.0f - d.w)) + d.xyz * (1.0f - s.w), float3(1.0f)), s.w + (1.0f - s.w) * d.w);
}

// A pixel's levels in binary32. All that lie below the one drawn into are in memory: a lane's registers say how many tiles
// a unit has in hand at once, and one level held there costs more than its reads do. FLAT: nobody asks what is let through
// at the four positions, nor for ids (COMPOSE_FLAT).
struct LeanLevels<let FLAT : bool> {
    float4 top;
    Points at;
    uint depth, masks;  // a bit for each level: whether it is a mask
    float4 below[kMostBelow];
    Points belowAt[kMostBelow];
    [mutating] void start() {
        top = unitOf(baseColor());
        if (!FLAT) at.reset();
        depth = masks = 0u;
    }
    [mutating] void open(bool mask) {
        below[depth] = top;
        if (!FLAT) belowAt[depth] = at;
        ++depth;
        masks = masks << 1u | uint(mask);
        top = float4(0.0f);
        if (!FLAT) at = nobody();
    }
    [mutating] void pop() {
        --depth;
        masks >>= 1u;
        top = below[depth];
        if (!FLAT) at = belowAt[depth];
    }
    // What the level that ends lays on the one below (Levels::close).
    [mutating] float4 close(End e) {
        float4 let = float4(1.0f);
        float seen = 1.0f;
        if ((masks & 1u) != 0u) {
            seen = e.luminance ? (top.x * (13933.0f / 65536.0f) + top.y * (46871.0f / 65536.0f)) + top.z * (4732.0f / 65536.0f) : top.w;
            if (!FLAT) let = e.luminance ? float4(seen) : 1.0f - at.keep;
            pop();
        }
        const float4 child = top;
        const Points childAt = at;
        pop();
        if (!FLAT) endPoints<false>(at, childAt, let, e);
        return child * (seen * e.opacity);
    }
};

#ifdef LIGHT
float4 mixedUnits(float4 below, float4 above, float cover) {  // mixedLight, of units
    return cover >= 1.0f ? above : clamp(unlightOf(lerp(lightOf(below), lightOf(above), cover)), float4(0.0f), float4(1.0f));
}
#endif

void leanTile<let FLAT : bool>(uint3 group, uint q) {
    if (elsewhere(group)) return;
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
    if (q == 0u) sSoft = sImages = sOwn = 0u, sStop = kBatch;
    GroupMemoryBarrierWithGroupSync();
    LeanLevels<FLAT> on;
    on.start();
    [loop] for (uint from = 0u; from < w.entries;) {
        const uint count = paintsOf(w.record + (w.first + from), w.entries - from, tile, q, mine);
#ifdef COVERAGE2D_FOUND
        if (mine) trips += count;
#endif
        if (mine) [loop] for (uint j = 0u; j < count; ++j) {
            const uint paint = sPaint[j], kind = paint & 15u, at = paint >> 16;
            uint mode = (paint >> 4) & 15u;
            float4 c;
            float cover = 1.0f;
            if (kind == P_OPEN || kind == P_MASK) {
                on.open(kind == P_MASK);
                continue;
            }
            if (kind == P_CLOSE) {
                const End e = endBy(heldWhole(at));
                c = on.close(e);
                mode = e.blend;
            } else {
                const uint hit = w.next((paint & 512u) << 22);
                if (hit == 0u) continue;
#ifdef COVERAGE2D_FOUND
                if (hit != 1u) ++read;
#endif
                if (kind == P_SOFT) c = softAt(at + 25u + 5u * (q >> 4) + 2u * ((q >> 3) & 1u), softWeights(q & 7u), (paint & 256u) != 0u);
                else if (kind == P_IMAGE) c = imageIn(at, q);
                else if (kind == P_MADE) c = madeAt(sRows[j].x, q, (paint & 256u) != 0u);
                else if (kind == P_PLAIN) c = asfloat(heldWhole(at));
                else c = held(at + q);
                if (!FLAT) {
                    const float keep = kind == P_PLAIN ? asfloat(sPool[at + 2u].x) : BLEND_KEEPS(mode) ? 1.0f : 1.0f - c.w;
                    const uint bits = hit != 1u ? w.record[hit] >> 17 : 15u;
                    if (kind == P_PLAIN || any(c != 0.0f)) {
                        if (bits != 0u && (g.base >> 31) != 0u) {
                            const uint entry = w.record[w.first + from + j];
                            on.at.entity = (kind == P_MADE ? madeRow(entry) : rowOf(entry)).entity();
                        }
                        on.at.keep *= select(bool4((bits & 1u) != 0u, (bits & 2u) != 0u, (bits & 4u) != 0u, (bits & 8u) != 0u), float4(keep), float4(1.0f));
                    }
                }
                if (hit != 1u) cover = float(w.record[hit] & 0x1FFFFu) * (1.0f / 65536.0f);
            }
#ifdef LIGHT
            if (cover > 0.0f) on.top = mixedUnits(on.top, blendUnits(mode, on.top, c), cover);
#else
            on.top = blendUnits(mode, on.top, cover * c);
#endif
        }
        from += count;
        GroupMemoryBarrierWithGroupSync();
    }
    if (mine && inside(p)) store<!FLAT>(tile, q, p, recordOf(uint4(on.top * 16777216.0f + 0.5f), FLAT ? float4(0.0f) : on.at.keep), FLAT ? 0u : on.at.entity, opaqueTile(w.record));
#ifdef COVERAGE2D_FOUND
    foundAdd(trips, read, read, 0u);
    foundEnd(q, tile, 0u);
    uint any_ = 0u;
    if ((w.record[1] & 1u) != 0u) [ForceUnroll] for (uint k = 0u; k < 8u; ++k) any_ |= w.record[2u + k];
    if (any_ == 0u && q < 4u) g.found[8u * tile + 4u + q] = 0u;
#endif
}

[shader("compute")]
[numthreads(256, 1, 1)]
void coverage_few(uint3 group : SV_GroupID, uint q : SV_GroupIndex) { leanTile<false>(group, q); }

[shader("compute")]
[numthreads(256, 1, 1)]
void coverage_few_flat(uint3 group : SV_GroupID, uint q : SV_GroupIndex) { leanTile<true>(group, q); }
