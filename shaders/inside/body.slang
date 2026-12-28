// What a body that light wanders in (Surface.inside) keeps: places on its skin at rest, coarser groups of them, and for each place how much
// of the light at which others comes out there. cpp/render/inside/src/body.cpp lays it out (Head), all of it in metres at rest.
#pragma once

static const uint kInsideLevels = 5u, kInsideSpots = 8u, kNoneInside = ~0u;

struct InsideNode {
    float4 at;      // w: how far from a place it is read
    float4 normal;  // w: its area
};
struct InsideSpot { uint triangle; float u, v; };
struct InsideEntry {
    uint whose;     // a node, or kNoneInside where the row has ended
    uint weights;   // of its light, by colour: 9 bits each and 5 of an exponent
};
struct InsideHead {
    float4 way;     // how far light goes by colour before it meets something; w: how much of it goes on ahead then
    float4 color;   // what a thick piece sends back; w: the side of a cell
    uint level[6];  // the first node of each level, the places themselves the first; and how many there are
    uint places, triangles, mask, entries;                        // mask: one less than the cells; entries: of a row at most
    uint nodes, spots, first, members, cells, inside, points, corners, rows;  // where each begins, in words from here
};

uint* wordsOf(InsideHead* h, uint at) { return (uint*)h + at; }
InsideNode nodeOf(InsideHead* h, uint i) { return ((InsideNode*)wordsOf(h, h->nodes))[i]; }
struct InsideTriangle {
    float3 a, b, c;
    float3 at(float2 of) { return a * (1.0 - of.x - of.y) + b * of.x + c * of.y; }
    float3 normal() { return normalize(cross(b - a, c - a)); }
};
InsideTriangle triangleOf(InsideHead* h, uint i) {
    uint* c = wordsOf(h, h->corners + 3u * i);
    float* p = (float*)wordsOf(h, h->points);
    InsideTriangle t;
    t.a = float3(p[3u * c[0]], p[3u * c[0] + 1u], p[3u * c[0] + 2u]), t.b = float3(p[3u * c[1]], p[3u * c[1] + 1u], p[3u * c[1] + 2u]), t.c = float3(p[3u * c[2]], p[3u * c[2] + 1u], p[3u * c[2] + 2u]);
    return t;
}

// places.h, cell_of. The places that a point there may read: how many, and where they stand in `inside`.
uint2 placesAbout(InsideHead* h, float3 at) {
    const int3 q = int3(floor(at / h->color.w));
    const uint cell = ((uint(q.x) * 73856093u) ^ (uint(q.y) * 19349663u) ^ (uint(q.z) * 83492791u)) & h->mask;
    return ((uint2*)wordsOf(h, h->cells))[cell];
}

uint packedShares(float3 w) {
    const float most = max(w.r, max(w.g, w.b));
    if (!(most > 0.0)) return 0u;
    const int e = clamp(int(ceil(log2(most))) , -24, 7);
    const uint3 k = min(uint3(w * exp2(float(9 - e)) + .5), 511u);
    return k.r | k.g << 9 | k.b << 18 | uint(e + 24) << 27;
}
float3 sharesIn(uint w) { return float3(w & 511u, w >> 9 & 511u, w >> 18 & 511u) * exp2(float(int(w >> 27)) - 33.0); }

// A way about `n`, as often as it brings light that comes evenly.
float3 byCosine(float3 n, float2 u) {
    const float turn = 6.28318530718 * u.x, r = sqrt(u.y);
    const float s = n.z >= 0.0 ? 1.0 : -1.0, a = -1.0 / (s + n.z), b = n.x * n.y * a;
    return normalize(float3(1.0 + s * n.x * n.x * a, s * b, -s * n.x) * (r * cos(turn)) + float3(b, s + n.y * n.y * a, -n.y) * (r * sin(turn)) + n * sqrt(max(1.0 - u.y, 0.0)));
}
