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
// The three across its sides, by the frame's numbers, from its first corner to its second, on to the third, and back; its own where there
// is none.
uint3 beside(uint id, Numbered n) {
    if (!hasSides(n.chunk)) return uint3(id);
    const EdgeRing ring = ringsOf(g.frame)[n.chunk.mesh];
    if (uint64_t(ring.sides) != 0u) {
        uint* at = ring.sides + 3u * n.own;
        return n.first + uint3(at[0], at[1], at[2]);
    }
    // Both triangles of a cell begin at its lower left corner (expr_interp.slang). The first has the lower and the right side, the second
    // the upper and the left one, and between them is the way to the upper right corner: a triangle's first side where the domain runs
    // that way round, and else its last.
    const uint cell = n.own >> 1u, x = cell % ring.across;
    uint* corner = ((Mesh*)(g.shaded + 1))[n.chunk.mesh].indices + 3u * n.own;
    const bool first = (n.own & 1u) == 0u, slanting = corner[1] - corner[0] == ring.across + 2u;
    const uint across = first ? id + 1u : id - 1u;
    const uint row = first ? (cell >= ring.across ? id + 1u - 2u * ring.across : id) : (cell + ring.across < ring.cells ? id - 1u + 2u * ring.across : id);
    const uint column = first ? (x + 1u < ring.across ? id + 3u : id) : (x > 0u ? id - 3u : id);
    // Of the two that aren't slanting the middle one is the right side or the upper one.
    const uint middle = first ? column : row, other = first ? row : column;
    return slanting ? uint3(across, middle, other) : uint3(other, middle, across);
}

struct SetUp {
    EdgePlane plane;   // `id` 0: it isn't drawn here
    uint2 touch;       // the tile's pixels that it may touch
    bool front;
};
// A corner about a pixel's upper left corner, in pixels times w, so that a small or thin triangle keeps its sides.
float3 aboutPixel(float4 q, int2 p) {
    const float2 px = 2.0 / pictureSize();
    return float3((q.xy - (float2(p) * px * float2(1.0, -1.0) + float2(-1.0, 1.0)) * q.w) * float2(1.0, -1.0) / px, q.w);
}
void positionsOf(Numbered n, out float3 p[3]) {
    const Mesh mesh = ((Mesh*)(g.shaded + 1))[n.chunk.mesh];
    uint* at = mesh.indices + 3u * n.own;
    [ForceUnroll] for (uint k = 0; k < 3; ++k) p[k] = words3(mesh.vertices + 6u * at[k]);
}
// Whether a triangle's corners wind as a front face's do.
bool frontOf(uint id, int2 corner) {
    const Numbered n = numbered(id);
    const Placed place = placeOf(n.chunk);
    float3 p[3], v[3];
    positionsOf(n, p);
    [ForceUnroll] for (uint k = 0; k < 3; ++k) v[k] = aboutPixel(clipAt(g.shaded->step, place.point(p[k])), corner);
    return dot(v[0], cross(v[1], v[2])) < 0.0;
}
SetUp setUp(uint id, Numbered n, int2 corner) {
    SetUp o = {};
    o.plane.id = 0u, o.touch = 0u;
    if (!hasSides(n.chunk)) {
        o.plane.id = id, o.plane.draw = n.chunk.draw, o.plane.flags = kPlaneLeaves;
        o.plane.a = o.plane.b = o.plane.c = float3(0.0, 0.0, 1.0), o.plane.z = 0.0;
        o.touch = ~0u;
        return o;
    }
    const Placed place = placeOf(n.chunk);
    float3 p[3];
    positionsOf(n, p);
    float3 v[3];
    float3 z;
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const float4 q = clipAt(g.shaded->step, place.point(p[k]));
        v[k] = aboutPixel(q, corner), z[k] = q.z;
    }
    float3 a = cross(v[1], v[2]), b = cross(v[2], v[0]), c = cross(v[0], v[1]);
    const float all3 = dot(v[0], a);
    // y runs down here, so what winds as a front face does has its sign turned.
    const bool front = all3 < 0.0;
    if (all3 == 0.0) return o;
    o.front = front;
    if ((n.chunk.places & kFlagDoubleSided) == 0u && front == place.mirrored) return o;
    const float3 flat = place.normal(cross(p[1] - p[0], p[2] - p[0]));
    const float3 own = flat / max(length(flat), 1e-30);
    const float by = 1.0 / all3;
    a *= by, b *= by, c *= by;
    o.plane.a = a, o.plane.b = b, o.plane.c = c, o.plane.z = a * z.x + b * z.y + c * z.z;
    o.plane.id = id, o.plane.draw = n.chunk.draw, o.plane.flat = octahedral(own, 14), o.plane.flags = (n.chunk.looks >> 2u & kCutKind) != 0u ? kPlaneLeaves : 0u;

    // Where the corner of a pixel that lies furthest in is inside each side.
    uint2 columns = uint2(0u, 7u), rows = columns;
    if (min(v[0].z, min(v[1].z, v[2].z)) > 0.0) {
        const float2 e = v[0].xy / v[0].z, f = v[1].xy / v[1].z, h = v[2].xy / v[2].z;
        const float2 low = min(e, min(f, h)) - 1e-3, high = max(e, max(f, h)) + 1e-3;
        if (any(high < 0.0) || any(low >= 8.0)) return o;
        const uint2 from = uint2(clamp(low, 0.0, 7.0)), last = uint2(clamp(high, 0.0, 7.0));
        columns = uint2(from.x, last.x), rows = uint2(from.y, last.y);
    }
    const float3 most = float3(a.z + max(a.x, 0.0) + max(a.y, 0.0), b.z + max(b.x, 0.0) + max(b.y, 0.0), c.z + max(c.x, 0.0) + max(c.y, 0.0));
    // Row by row: from where on and up to where every side lets a pixel in.
    const float3 across = float3(a.x, b.x, c.x), down = float3(a.y, b.y, c.y), by_x = -1.0 / across;
    uint2 touch = 0u;
    [ForceUnroll] for (uint y = 0; y < 8; ++y) {
        const float3 row = most + down * float(y), at_x = row * by_x;
        const float low = max(across.x > 0.0 ? at_x.x : 0.0, max(across.y > 0.0 ? at_x.y : 0.0, across.z > 0.0 ? at_x.z : 0.0));
        const float high = min(across.x < 0.0 ? at_x.x : 7.0, min(across.y < 0.0 ? at_x.y : 7.0, across.z < 0.0 ? at_x.z : 7.0));
        if (any(across == 0.0 && row < 0.0) || !(low <= 7.0) || !(high >= 0.0)) continue;
        const uint from = uint(ceil(max(low - 1e-3, 0.0))), last = uint(min(high + 1e-3, 7.0));
        if (from <= last) touch[y >> 2u] |= ((2u << last) - (1u << from)) << (8u * (y & 3u));
    }
    // A thin one's sides meet far out: no further than its corners.
    const uint row = ((2u << columns.y) - (1u << columns.x)) * 0x01010101u;
    const uint2 to8 = uint2(rows.y >= 3u ? ~0u : (1u << (8u * rows.y + 8u)) - 1u, rows.y >= 7u ? ~0u : rows.y >= 4u ? (1u << (8u * rows.y - 24u)) - 1u : 0u);
    const uint2 from8 = uint2(rows.x >= 4u ? 0u : ~0u << (8u * rows.x), rows.x >= 4u ? ~0u << (8u * rows.x - 32u) : ~0u);
    o.touch = touch & row & to8 & from8;
    return o;
}

// At which places a x + b y + c is not below zero, with x and y from the pixel's corner.
uint2 halfPlane(float a, float b, float c) {
    const float size = sqrt(a * a + b * b), d = (c + 0.5 * (a + b)) / size;
    if (d >= 0.7072) return ~0u;
    if (!(d > -0.7072)) return 0u;
    const float u = b / (abs(a) + abs(b));  // a square's way round
    const float turn = a >= 0.0 ? 1.0 + u : 3.0 - u;
    return g.frame->half[(uint(turn * 128.0 + 0.5) & 511u) * 128u + min(uint((d + 0.7072) * (128.0 / 1.4144)), 127u)];
}
uint2 covered(EdgePlane t, float3 here) {
    const float a = dot(t.a, here), b = dot(t.b, here), c = dot(t.c, here);
    uint2 m = ~0u;
    if (a + min(t.a.x, 0.0) + min(t.a.y, 0.0) < 0.0) m &= halfPlane(t.a.x, t.a.y, a);
    if (b + min(t.b.x, 0.0) + min(t.b.y, 0.0) < 0.0) m &= halfPlane(t.b.x, t.b.y, b);
    if (c + min(t.c.x, 0.0) + min(t.c.y, 0.0) < 0.0) m &= halfPlane(t.c.x, t.c.y, c);
    return m;
}
