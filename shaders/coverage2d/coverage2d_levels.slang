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
End endBy(uint4 e) { return End(e.x, asfloat(e.y), e.z & 255u, (e.z >> 8) == 2u, e.w != 0u); }
End endOf(uint entry) { return endBy(((uint4*)(g.paints + g.ends))[entry & 0x0FFFFFFFu]); }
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
    if (child.entity != kNobody && any(let != 0.0f)) below.entity = child.entity;
}
// What a draw does to the positions that it covers.
void drawPoints<let DRAWN : bool>(inout Points at, uint bits, Drawn d, Row row) {
    if (DRAWN && BLEND_SUMS(d.mode)) {
        const bool4 on = bool4((bits & 1u) != 0u, (bits & 2u) != 0u, (bits & 4u) != 0u, (bits & 8u) != 0u);
        at.keep = select(on, max(at.keep - (1.0f - d.keep), 0.0f), at.keep);
        if (bits != 0u) at.entity = row.entity();
    } else at.cover(bits, d.keep, row);
}
Points nobody() {
    Points p;
    p.keep = float4(1.0f);
    p.entity = kNobody;
    return p;
}

// The paints that a pass before made (paint_layout.h, MADE_BY): by number their tiles and rows, and their colours.
uint* madeOf(uint number) { return g.words + (g.one + 2u * number); }
bool isMade(uint entry) { return (entry & MADE_ENTRY) != 0u; }
uint numberOf(uint entry) { return entry & (MADE_ENTRY - 1u); }
Row madeRow(uint entry) { return rowOf(madeOf(numberOf(entry))[1]); }
float4 madeAt(uint number, uint q, bool opaque) {
    const uint2 v = ((uint2*)g.found)[256u * number + q];
    const float4 c = float4(uint4(v.x & 0xFFFFu, v.x >> 16, v.y & 0xFFFFu, v.y >> 16)) * (1.0f / 65535.0f);
    return float4(c.xyz, opaque ? 1.0f : c.w);
}
Drawn madeDrawn(uint entry, uint q, Row row) {
    Drawn r;
    r.color = uint4(madeAt(numberOf(entry), q, (row.what() & PAINT_OPAQUE) != 0u) * 16777216.0f + 0.5f);
    r.mode = PAINT_BLEND(row.what());
    r.keep = BLEND_KEEPS(r.mode) ? float4(1.0f) : float4(kOne - r.color.w) * asfloat(0x33800000u);
    return r;
}

struct Simple {
    uint4 color;
    Points at;
    bool mask;
};
Simple ground() {  // what the draws of a tile lie on
    Simple r;
    r.color = baseColor();
    r.at.reset();
    r.mask = false;
    return r;
}
// The levels of a pixel: the one drawn into, and those below it.
struct Levels<let N : uint, let DRAWN : bool> {
    Simple top;
    uint depth;
    Simple below[N];
    [mutating] void start() {
        top = ground();
        depth = 0u;
    }
    [mutating] void open(bool mask) {
        below[depth++] = top;
        top.color = uint4(0u);
        top.at = nobody();
        top.mask = mask;
    }
    // What the level that ends lays on the one below.
    [mutating] uint4 close(End e) {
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
        return mulFixed4(mulFixed4(child.color, seen), e.fixed);
    }
};

// One whole opaque form. The CPU list holds a record as for coverage_drawn. The front passes put
// the sole entry itself in the list (from the far end), skipping the record and a dependent load.
void litTile<let DIRECT : uint>(uint3 group, uint q) {
    if (elsewhere(group)) return;
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    const uint at = g.edged == 0u ? g.list - 2u * slot : g.list + 2u * (g.begin + slot);
    const uint tile = g.tiles[at];
    const uint second = g.tiles[at + 1u], entry = g.edged == 0u ? second : g.words[second + 2u];
    const uint2 p = pixelOf(tile, q);
    if (inside(p)) {
        const Row row = rowOf(entry);
        const PixelPlace place = pixelPlace(g.paints, g.places, row, PAINT_FORM, p, DIRECT == FORM_BRUSH && (row.what() & PAINT_BENT) != 0u);
        const uint4 c = formAt<DIRECT>(g.paints, g.places, row, place, uint4(0u));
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

// Where a list has its tile of a slot: the front passes put creased tiles in from the far end too.
uint pairOf<let CREASED : bool>(uint slot) { return CREASED && g.edged == 0u ? g.list - 2u * slot : g.list + 2u * (g.begin + slot); }

void levelsTile<let N : uint, let RARE : bool, let DRAWN : bool, let CREASED : bool>(uint3 group, uint q) {
    if (elsewhere(group)) return;
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    let pair = g.tiles + pairOf<CREASED>(slot);
    const uint tile = pair[0];
    const uint2 p = pixelOf(tile, q);
    Walk w = Walk(pair[1], q);
#ifdef COVERAGE2D_FOUND
    foundStart(q);
    uint read = 0u, trips = 0u;
#endif
    if (!w.isComplex() && (kCheck || inside(p))) {
        Levels<N, DRAWN> at;
        at.start();
        for (uint j = 0u; j < w.entries; ++j) {
#ifdef COVERAGE2D_FOUND
            ++trips;
#endif
            const uint entry = w.record[w.first + j];
            uint4 c;
            uint mode, cover = 65536u;
            if ((entry >> 30) == 3u) {
                const uint kind = (entry >> 28) & 3u;
                if (kind != 2u) {
                    at.open(kind == 1u);
                    continue;
                }
                const End e = endOf(entry);
                c = at.close(e);
                mode = e.blend;
            } else {
                const uint hit = w.next(entry);
                if (hit == 0u) continue;
#ifdef COVERAGE2D_FOUND
                if (hit != 1u) ++read;
#endif
                let row = rowOf(entry);
                const Drawn d = drawnAt<RARE, DRAWN, DRAWN, CREASED>(row, p);
                if (unseen(row, d)) continue;
                uint bits = 15u;
                if (hit != 1u) {
                    const uint v = w.record[hit];
                    cover = v & 0x1FFFFu;
                    bits = v >> 17;
                }
#ifdef LIGHT
                c = d.color;
#else
                c = scaled(d.color, cover);
#endif
                mode = d.mode;
                drawPoints<DRAWN>(at.top.at, bits, d, row);
            }
#ifdef LIGHT
            if (any(c != 0u)) at.top.color = mixedLight(at.top.color, blend<DRAWN>(mode, at.top.color, c), cover);
#else
            if (any(c != 0u)) at.top.color = blend<DRAWN>(mode, at.top.color, c);
#endif
        }
        if (inside(p)) store<true>(tile, q, p, recordOf(at.top.color, at.top.at.keep), at.top.at.entity, opaqueTile(w.record));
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

void levelsComplexTile<let N : uint, let RARE : bool, let DRAWN : bool, let MADE : bool, let CREASED : bool>(uint3 group, uint lane) {
    if (elsewhere(group)) return;
    const uint slot = slotOf(group);
    if (slot >= g.count) return;
    let pair = g.tiles + pairOf<CREASED>(slot);
    const uint tile = pair[0];
    let record = g.words + pair[1];
    if (MADE && (record[1] & 1u) == 0u) return;  // of a list of all tiles that aren't joined, one that has no such pixels
    const ComplexPixels pixels = ComplexPixels(record);
    const uint2 part = pixels.part(group.z);
    if (part.x >= part.y) return;
#ifdef COVERAGE2D_FOUND
    foundStart(lane);
    uint read = 0u, most = 0u, trips = 0u, batches = 0u;
#endif
    for (uint n = part.x + lane; n < part.y; n += 32u) {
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
                const bool made = MADE && isMade(entry);
                let row = made ? madeRow(entry) : rowOf(entry);
                if (made) d[5] = madeDrawn(entry, q, row);
                else d[5] = drawnAt<RARE, DRAWN, RARE, CREASED>(row, p);
                if (unseen(row, d[5])) continue;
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
        if (inside(p)) store<true>(tile, q, p, recordOf(meanOf(top.f), top.at.keep), top.at.entity, opaqueTile(w.record));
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

#define COVERAGE2D_LEVELS(NAME, THREADS, BODY, ...)   \
    [shader("compute")] [numthreads(THREADS, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) { BODY<kMostBelow, __VA_ARGS__>(group, lane); }

COVERAGE2D_LEVELS(coverage_many, 256, levelsTile, true, false, false)
COVERAGE2D_LEVELS(coverage_many_complex, 32, levelsComplexTile, true, false, false, false)
COVERAGE2D_LEVELS(coverage_drawn, 256, levelsTile, true, true, false)
COVERAGE2D_LEVELS(coverage_drawn_complex, 32, levelsComplexTile, true, true, false, false)
COVERAGE2D_LEVELS(coverage_creased, 256, levelsTile, true, true, true)
COVERAGE2D_LEVELS(coverage_creased_complex, 32, levelsComplexTile, true, true, false, true)
COVERAGE2D_LEVELS(coverage_made_complex, 32, levelsComplexTile, true, false, true, false)

// The tiles that have one value each (H_VALUE): their draws are of one colour (EVEN_PAINT), and all cover. A lane a tile, whose
// record it writes.
[shader("compute")]
[numthreads(256, 1, 1)]
void coverage_values(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    if (elsewhere(group)) return;
    const uint slot = 256u * group.x + lane;
    if (slot >= g.tiles[g.one]) return;
    let pair = g.tiles + g.list + 2u * slot;
    let record = g.words + pair[1];
    Levels<kMostBelow, true> at;
    at.start();
    const uint entries = record[0], first = (record[1] & 1u) != 0u ? 10u : 2u;
    [loop] for (uint j = 0u; j < entries; ++j) {
        const uint entry = record[first + j];
        uint4 c;
        uint mode;
        if ((entry >> 30) == 3u) {
            const uint kind = (entry >> 28) & 3u;
            if (kind != 2u) {
                at.open(kind == 1u);
                continue;
            }
            const End e = endOf(entry);
            c = at.close(e);
            mode = e.blend;
        } else {
            let row = rowOf(entry);
            Drawn d = solidOf(row.color, row.keep(), row.what());
            if ((row.what() & 15u) == PAINT_FORM) {
                const uint2 p = pixelOf(pair[0], 0u);
                d.color = formAt<FORM_SIMPLE>(g.paints, g.places, row, pixelPlace(g.paints, g.places, row, PAINT_FORM, p, false), uint4(0u));
                if (unseen(row, d)) continue;
                d.keep = float4(BLEND_KEEPS(d.mode) ? 1.0f : float(kOne - d.color.w) * asfloat(0x33800000u));
            }
            c = d.color;
            mode = d.mode;
            drawPoints<true>(at.top.at, 15u, d, row);
        }
        if (any(c != 0u)) at.top.color = blend<true>(mode, at.top.color, c);
    }
    g.records[pair[0]] = recordOf(at.top.color, at.top.at.keep);
}

// Makes one paint all over one tile, whose kernel then reads it: `madeOf`'s with the number that the list has at `group`.
void makePaint<let CLASS : uint>(uint3 group, uint q) {
    if (elsewhere(group)) return;
    const uint number = g.tiles[g.list + group.x];
    const Row row = rowOf(madeOf(number)[1]);
    const uint2 p = pixelOf(madeOf(number)[0], q);
    const bool bent = (row.what() & PAINT_BENT) != 0u;
    uint4 c;
    if (CLASS == MADE_FORM) c = formAt<FORM_SIMPLE>(g.paints, g.places, row, pixelPlace(g.paints, g.places, row, PAINT_FORM, p, false), uint4(0u));
    else if (CLASS == MADE_BRUSH) c = formAt<FORM_BRUSH>(g.paints, g.places, row, pixelPlace(g.paints, g.places, row, PAINT_FORM, p, bent), uint4(0u));
    else if (CLASS == MADE_IMAGE) c = imageOn(g.places + row.at(), asfloat(row.color), pixelPlace(g.paints, g.places, row, PAINT_IMAGE, p, bent));
    else c = drawnAt<true, true, true, false>(row, p).color;
    // What is there at all stays, however faint: it has an id.
    const uint4 v = max(uint4(float4(c) * (65535.0f / 16777216.0f) + 0.5f), select(c != 0u, uint4(1u), uint4(0u)));
    ((uint2*)g.found)[256u * number + q] = uint2(v.x | v.y << 16, v.z | v.w << 16);
}
#define COVERAGE2D_MAKE(NAME, CLASS)                  \
    [shader("compute")] [numthreads(256, 1, 1)] \
    void NAME(uint3 group : SV_GroupID, uint q : SV_GroupIndex) { makePaint<CLASS>(group, q); }
COVERAGE2D_MAKE(coverage_make_form, MADE_FORM)
COVERAGE2D_MAKE(coverage_make_brush, MADE_BRUSH)
COVERAGE2D_MAKE(coverage_make_paint, MADE_PAINT)
COVERAGE2D_MAKE(coverage_make_image, MADE_IMAGE)

#include "coverage2d_lean.slang"
#include "coverage2d_join.slang"
