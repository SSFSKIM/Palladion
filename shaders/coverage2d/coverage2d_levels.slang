// The tiles whose groups hold levels (coverage2d/groups.h, and levels.h for the
// arithmetic): each has fragments of its own, or one colour in a simple pixel,
// and an end lays them on the level below. The level that is drawn into is
// held by itself, those below it in an array of N: one for nearly every tile,
// which stays in registers. Part of coverage2d_compose.slang, with PAINTS.
//
// The driver takes seconds for each copy of a blend, so a kernel has one: a
// draw, a mask and an end are all operations of one loop.
#include "coverage2d_paint.slang"

static const uint kNobody = 0xFFFFFFFFu;
static const uint kMostBelow = 15u;  // streams.h's kMostLevels, less one

struct End {
    uint fixed;     // the opacity in 2^-24
    float opacity;
    uint blend;
    bool luminance;  // how a mask is read
    bool above;      // colours are held lower than their alphas
};
End endOf(uint entry) {
    const uint4 e = ((uint4*)(g.paints + g.ends))[entry & 0x0FFFFFFFu];
    return End(e.x, asfloat(e.y), e.z & 255u, (e.z >> 8) == 2u, e.w != 0u);
}
uint luminanceOf(uint4 c) { return mulFixed(c.x, 13933u << 8) + mulFixed(c.y, 46871u << 8) + mulFixed(c.z, 4732u << 8); }
uint readMask(uint4 c, End e) {
    if (!e.luminance) return c.w;
    return e.above ? min(luminanceOf(c) << ABOVE_BITS, kOne) : luminanceOf(c);
}

// What an end does to the four positions below. `let`: what its mask lets through there.
void endPoints<let DRAWN : bool>(inout Points below, Points child, float4 let, End e) {
    const float4 k = 1.0f - (1.0f - child.keep) * let * e.opacity;
    if (DRAWN && BLEND_SUMS(e.blend)) below.keep = max(below.keep - (1.0f - k), 0.0f);
    else if (!BLEND_KEEPS(e.blend)) below.keep *= k;
    if (child.entity != kNobody && let.x != 0.0f) below.entity = child.entity;
}
// What a draw does to the positions that it covers.
void drawPoints<let DRAWN : bool>(inout Points at, uint bits, Drawn d, Row row) {
    if (DRAWN && BLEND_SUMS(d.mode)) {
        const bool4 on = bool4((bits & 1u) != 0u, (bits & 2u) != 0u, (bits & 4u) != 0u, (bits & 8u) != 0u);
        at.keep = select(on, max(at.keep - (1.0f - d.keep), 0.0f), at.keep);
        if (on.x) at.entity = row.entity();
    } else at.cover(bits, d.keep, row);
}
Points nobody() {
    Points p;
    p.keep = float4(1.0f);
    p.entity = kNobody;
    return p;
}

// Where a kept layer shows nothing it is not picked either.
bool unseen(Row row, Drawn d) { return ((row.what() & 15u) == PAINT_LAYER || (row.what() & PAINT_EDGE) != 0u) && all(d.color == 0u); }

// One whole opaque form. The CPU list holds a record as for coverage_drawn. The front passes put
// the sole entry itself in the list (from the far end), skipping the record and a dependent load.
void litTile<let DIRECT : uint>(uint3 group, uint q) {
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    const uint at = g.edged == 0u ? g.list - 2u * slot : g.list + 2u * (g.begin + slot);
    const uint tile = g.tiles[at];
    const uint second = g.tiles[at + 1u], entry = g.edged == 0u ? second : g.words[second + 2u];
    const uint2 p = pixelOf(tile, q);
    if (inside(p)) {
        const Row row = rowOf(entry);
        RestPlace rest = { float2(p), float4(1.0f, 0.0f, 0.0f, 1.0f) };
        if (DIRECT == FORM_BRUSH && (row.what() & PAINT_BENT) != 0u)
            rest = restAt(g.paints + netOf(g.paints, g.places, row, PAINT_FORM), p);
        const uint4 c = formAt<DIRECT>(g.paints, g.places, row, p, rest, uint4(0u));
        store<true>(tile, q, p, recordOf(c, float4(0.0f)), row.entity(), based() || (entry >> 30) == 1u);
    }
#ifdef COVERAGE2D_FOUND
    if (q < 8u) g.found[8u * tile + q] = q == 0u ? 1u : 0u;
#endif
}

[shader("compute")]
[numthreads(256, 1, 1)]
void coverage_lit(uint3 group : SV_GroupID, uint q : SV_GroupIndex) { litTile<FORM_SIMPLE>(group, q); }

[shader("compute")]
[numthreads(256, 1, 1)]
void coverage_brush(uint3 group : SV_GroupID, uint q : SV_GroupIndex) { litTile<FORM_BRUSH>(group, q); }

struct Simple {
    uint4 color;
    Points at;
    bool mask;
};

void levelsTile<let N : uint, let RARE : bool, let DRAWN : bool>(uint3 group, uint lane) {
    const bool value = g.one != 0u;
    const uint slot = value ? 256u * group.x + lane : slotOf(group), q = value ? 0u : lane;
    if (slot >= (value ? g.tiles[g.one] : g.count)) return;
    let pair = g.tiles + g.list + 2u * (g.begin + slot);
    const uint tile = pair[0];
    const uint2 p = pixelOf(tile, q);
    Walk w = Walk(pair[1], q);
    const bool mine = !w.isComplex();
#ifdef COVERAGE2D_FOUND
    foundStart(q);
    uint read = 0u, trips = 0u;
#endif
    if (mine && (kCheck || inside(p))) {
        Simple top;
        top.color = baseColor();
        top.at.reset();
        top.mask = false;
        Simple below[N];
        uint depth = 0u;
        for (uint j = 0u; j < w.entries; ++j) {
#ifdef COVERAGE2D_FOUND
            ++trips;
#endif
            const uint entry = w.record[w.first + j];
            uint4 c;
            uint mode;
            if ((entry >> 30) == 3u) {
                const uint kind = (entry >> 28) & 3u;
                if (kind != 2u) {
                    below[depth++] = top;
                    top.color = uint4(0u);
                    top.at = nobody();
                    top.mask = kind == 1u;
                    continue;
                }
                const End e = endOf(entry);
                float4 let = float4(1.0f);
                uint seen = kOne;
                if (top.mask) {
                    seen = readMask(top.color, e);
                    let = e.luminance ? float4(float(seen) * asfloat(0x33800000u)) : 1.0f - top.at.keep;
                    top = below[--depth];
                }
                const Simple child = top;
                top = below[--depth];
                endPoints<DRAWN>(top.at, child.at, let, e);
                c = mulFixed4(mulFixed4(child.color, seen), e.fixed);
                mode = e.blend;
            } else {
                const uint hit = w.next(entry);
                if (hit == 0u) continue;
#ifdef COVERAGE2D_FOUND
                if (hit != 1u) ++read;
#endif
                let row = rowOf(entry);
                const Drawn d = drawnAt<RARE, DRAWN>(row, p);
                if (RARE && unseen(row, d)) continue;
                uint cover = 65536u, bits = 15u;
                if (hit != 1u) {
                    const uint v = w.record[hit];
                    cover = v & 0x1FFFFu;
                    bits = v >> 17;
                }
                c = scaled(d.color, cover);
                mode = d.mode;
                drawPoints<DRAWN>(top.at, bits, d, row);
            }
            if (any(c != 0u)) top.color = blend<DRAWN>(mode, top.color, c);
        }
        const uint4 y5 = recordOf(top.color, top.at.keep);
        if (value) g.records[tile] = y5;
        else if (inside(p)) store<true>(tile, q, p, y5, top.at.entity, opaqueTile(w.record));
    }
#ifdef COVERAGE2D_FOUND
    foundAdd(trips, read, read, 0u);
    foundEnd(q, tile, 0u);
    uint any_ = 0u;
    if ((w.record[1] & 1u) != 0u) [ForceUnroll] for (uint k = 0u; k < 8u; ++k) any_ |= w.record[2u + k];
    if (any_ == 0u && q < 4u) g.found[8u * tile + 4u + q] = 0u;
#endif
}

struct Complex {
    Fragments f;
    Points at;
    bool mask;
};

void levelsComplexTile<let N : uint, let RARE : bool, let DRAWN : bool>(uint3 group, uint lane) {
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    let pair = g.tiles + g.list + 2u * (g.begin + slot);
    const uint tile = pair[0];
    let record = g.words + pair[1];
    const ComplexPixels pixels = ComplexPixels(record);
#ifdef COVERAGE2D_FOUND
    foundStart(lane);
    uint read = 0u, most = 0u, trips = 0u, batches = 0u;
#endif
    for (uint n = lane; n < pixels.total; n += 32u) {
        const uint q = pixels.at(n);
        const uint2 p = pixelOf(tile, q);
        if (!kCheck && !inside(p)) continue;
        Walk w = Walk(pair[1], q);
        Complex top;
        top.f.reset(baseColor());
        top.at.reset();
        top.mask = false;
        Complex below[N];
        uint depth = 0u;
#ifdef COVERAGE2D_FOUND
        uint here = 0u;
        ++batches;
#endif
        for (uint j = 0u; j < w.entries; ++j) {
#ifdef COVERAGE2D_FOUND
            ++trips;
#endif
            const uint entry = w.record[w.first + j];
            // Operations 0 to 5 are a mask's fragments, 6 to 11 those of the level that ends; a draw is the last alone.
            uint k = 11u;
            uint2 m[kFragments];
            Drawn d[kFragments];
            End e;
            const bool ends = (entry >> 30) == 3u;
            if (ends) {
                const uint kind = (entry >> 28) & 3u;
                if (kind != 2u) {
                    below[depth++] = top;
                    top.f.reset(uint4(0u));
                    top.at = nobody();
                    top.mask = kind == 1u;
                    continue;
                }
                e = endOf(entry);
                k = 6u;
                float4 let = float4(1.0f);
                if (top.mask) {
                    k = 0u;
                    if (!e.luminance) let = 1.0f - top.at.keep;
                    [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
                        const uint seen = readMask(top.f.color[f], e);
                        m[f] = seen == kOne ? uint2(0u) : top.f.mask[f];
                        d[f] = Drawn(uint4(seen), float4(1.0f), BLEND_SCALE);
                        const uint bits = pointBits(top.f.mask[f]);
                        if (e.luminance) let = select(bool4((bits & 1u) != 0u, (bits & 2u) != 0u, (bits & 4u) != 0u, (bits & 8u) != 0u),
                                                      float4(float(seen) * asfloat(0x33800000u)), let);
                    }
                    top = below[--depth];
                }
                endPoints<DRAWN>(below[depth - 1u].at, top.at, let, e);
            } else {
                const uint hit = w.next(entry);
                if (hit == 0u) continue;
#ifdef COVERAGE2D_FOUND
                if (hit != 1u) here += 2u;
#endif
                let row = rowOf(entry);
                d[5] = drawnAt<RARE, DRAWN>(row, p);
                if (RARE && unseen(row, d[5])) continue;
                m[5] = uint2(0xFFFFFFFFu);
                if (hit != 1u) m[5] = uint2(w.record[hit], w.record[hit + 1u]);
                drawPoints<DRAWN>(top.at, pointBits(m[5]), d[5], row);
            }
            for (; k < 12u; ++k) {
                if (k == 6u) {  // the group's picture is whole: lay it down
                    [ForceUnroll] for (uint f = 0u; f < kFragments; ++f) {
                        const uint4 c = mulFixed4(top.f.color[f], e.fixed);
                        m[f] = any(c != 0u) ? top.f.mask[f] : uint2(0u);
                        d[f] = Drawn(c, float4(1.0f), e.blend);
                    }
                    top = below[--depth];
                }
                top.f.apply<DRAWN>(m[k % 6u], d[k % 6u]);
            }
        }
        if (inside(p)) store<true>(tile, q, p, recordOf(top.f.mean(), top.at.keep), top.at.entity, opaqueTile(w.record));
#ifdef COVERAGE2D_FOUND
        read += here;
        most = max(most, here);
#endif
    }
#ifdef COVERAGE2D_FOUND
    foundAdd(trips, read, most, batches);
    foundEnd(lane, tile, 4u);
#endif
}

#define COVERAGE2D_LEVELS(NAME, THREADS, BODY, N, RARE, DRAWN)   \
    [shader("compute")] [numthreads(THREADS, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { BODY<N, RARE, DRAWN>(group, lane); }

COVERAGE2D_LEVELS(coverage_few, 256, levelsTile, 1u, false, false)
COVERAGE2D_LEVELS(coverage_few_complex, 32, levelsComplexTile, 1u, false, false)
COVERAGE2D_LEVELS(coverage_many, 256, levelsTile, kMostBelow, true, false)
COVERAGE2D_LEVELS(coverage_many_complex, 32, levelsComplexTile, kMostBelow, true, false)
COVERAGE2D_LEVELS(coverage_drawn, 256, levelsTile, kMostBelow, true, true)
COVERAGE2D_LEVELS(coverage_drawn_complex, 32, levelsComplexTile, kMostBelow, true, true)
