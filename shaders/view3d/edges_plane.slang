// A triangle's sides and depth over a tile, and the triangles beside it in its mesh.
#pragma once
// Of a triangle's number: what it is of, and where it stands in its mesh.
struct Numbered {
    Chunk chunk;
    uint own;     // its number in the mesh
    uint first;   // the frame's number of the mesh's first
};
Numbered numbered(uint id) {
    Numbered n;
    n.chunk = chunkOf(g.shaded, id);
    n.own = n.chunk.indices / 3u + ((id - 1u) & ((1u << g.shaded->bits) - 1u));
    n.first = id - n.own;
    return n;
}
bool hasSides(Chunk c) { return c.mesh != kCardChunk; }
// All that is asked of a triangle. Each turn of reading says where the next one reads, and waits for the card's memory; so what can be
// read together stands together, before anything asks for it.
struct TriangleRead {
    Numbered n;
    Placed place;
    float3 p[3];
    uint3 beside;  // the three across its sides, by the frame's numbers, from its first corner to its second, on to the third, and back; its own where there is none
};
// Of a formula's surface: both triangles of a cell begin at its lower left corner (expr_interp.slang). The first has the lower and the right
// side, the second the upper and the left one, and between them is the way to the upper right corner: a triangle's first side where the
// domain runs that way round, and else its last. (Not by the corners' numbers: beside a fold a cell has other ones, abi.h.)
uint3 besideInCells(uint id, uint own, EdgeRing ring) {
    const uint cell = own >> 1u, x = cell % ring.across, cells = ring.cells >> 1u;
    const bool first = (own & 1u) == 0u, slanting = first == ((ring.cells & 1u) != 0u);
    const uint across = first ? id + 1u : id - 1u;
    const uint row = first ? (cell >= ring.across ? id + 1u - 2u * ring.across : id) : (cell + ring.across < cells ? id - 1u + 2u * ring.across : id);
    const uint column = first ? (x + 1u < ring.across ? id + 3u : id) : (x > 0u ? id - 3u : id);
    // Of the two that aren't slanting the middle one is the right side or the upper one.
    const uint middle = first ? column : row, other = first ? row : column;
    return slanting ? uint3(across, middle, other) : uint3(other, middle, across);
}
TriangleRead readOf(uint id) {
    TriangleRead r;
    r.n = numbered(id), r.beside = id;
    r.place = {};
    [ForceUnroll] for (uint k = 0; k < 3; ++k) r.p[k] = float3(0.0);
    const Chunk c = r.n.chunk;
    if (!hasSides(c)) return r;
    const Run run = g.shaded->runs[c.places >> kRunFrom];
    const Mesh mesh = ((Mesh*)(g.shaded + 1))[c.mesh];
    const EdgeRing ring = ringsOf(g.frame)[c.mesh];
    uint* corner = mesh.indices + 3u * r.n.own;
    const uint3 at = uint3(corner[0], corner[1], corner[2]);
    uint3 sides = uint3(0u);
    if (uint64_t(ring.sides) != 0u) {
        uint* side = ring.sides + 3u * r.n.own;
        sides = uint3(side[0], side[1], side[2]);
    }
    [ForceUnroll] for (uint k = 0; k < 3; ++k) r.p[k] = words3(mesh.vertices + 6u * at[k]);
    r.place = placedAt(run.places + (c.place - run.first), g.shaded->step);
    if (uint64_t(ring.sides) == 0u) r.beside = besideInCells(id, r.n.own, ring);
    else [ForceUnroll] for (uint k = 0; k < 3; ++k) r.beside[k] = sides[k] < kRingEnd ? r.n.first + sides[k] : acrossEnd(g.frame, ring, sides[k] & ~kRingEnd, id);
    return r;
}

// A triangle over a pixel: a side is a function of (x, y, 1), from the pixel's upper left corner on, not below zero inside.
struct Tri {
    float3 a, b, c;  // the sides across from its first corner, its second and its third
    float3 z;        // the raster's depth
    float2 low, high;  // the box round its corners, in pixels; all there is where one lies behind the eye
    float3 way;      // its own normal, on the side that its corners wind for: a tube's far wall faces the other way
    uint id, draw;
    bool there;      // it is drawn and touches the pixel
    bool front;
    bool leaves;     // an image cuts holes into it, the plane before the eye or the last one ends it here, or it is a card's: a pixel with it stays as it is
    // The function of one of its sides, by the order in which the mesh has its neighbours.
    float3 side(uint s) { return s == 0u ? c : s == 1u ? a : b; }
};
// The most that a side's function comes to in the pixel, and the least.
float mostOf(float3 side) { return side.z + max(side.x, 0.0) + max(side.y, 0.0); }
float leastOf(float3 side) { return side.z + min(side.x, 0.0) + min(side.y, 0.0); }
// A corner about the pixel's, in pixels times w, so that a small or thin triangle keeps its sides.
float3 aboutPixel(float4 q, int2 p) {
    const float2 px = 2.0 / pictureSize();
    return float3((q.xy - (float2(p) * px * float2(1.0, -1.0) + float2(-1.0, 1.0)) * q.w) * float2(1.0, -1.0) / px, q.w);
}
Tri over(uint id, TriangleRead r, int2 pixel) {
    const Chunk chunk = r.n.chunk;
    Tri t = {};
    t.id = id, t.draw = chunk.draw;
    if (!hasSides(chunk)) {
        t.there = t.leaves = true;
        return t;
    }
    float3 v[3], z;
    bool beyond = false;
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const float4 q = clipAt(g.shaded->step, r.place.point(r.p[k]));
        v[k] = aboutPixel(q, pixel), z[k] = q.z;
        beyond = beyond || q.z > q.w || q.z < 0.0;
    }
    const float3 a = cross(v[1], v[2]), b = cross(v[2], v[0]), c = cross(v[0], v[1]);
    const float all3 = dot(v[0], a);
    t.front = all3 < 0.0;  // y runs down here, so what winds as a front face does has its sign turned
    if (all3 == 0.0 || ((chunk.places & kFlagDoubleSided) == 0u && t.front == r.place.mirrored)) return t;
    const float by = 1.0 / all3;
    t.a = a * by, t.b = b * by, t.c = c * by, t.z = t.a * z.x + t.b * z.y + t.c * z.z;
    t.there = mostOf(t.a) >= 0.0 && mostOf(t.b) >= 0.0 && mostOf(t.c) >= 0.0;
    // A thin one's sides meet far out: no further than its corners.
    t.low = -1e9, t.high = 1e9;
    if (min(v[0].z, min(v[1].z, v[2].z)) > 0.0) {
        const float2 e = v[0].xy / v[0].z, f = v[1].xy / v[1].z, h = v[2].xy / v[2].z;
        t.low = min(e, min(f, h)), t.high = max(e, max(f, h));
        t.there = t.there && all(t.high >= -1e-3) && all(t.low <= 1.0 + 1e-3);
    }
    const float3 flat = r.place.normal(cross(r.p[1] - r.p[0], r.p[2] - r.p[0]));
    t.way = flat / max(length(flat), 1e-30);
    t.leaves = (chunk.looks >> 2u & kCutKind) != 0u || (beyond && (mostOf(t.z) > 1.0 || leastOf(t.z) < 0.0));
    return t;
}
