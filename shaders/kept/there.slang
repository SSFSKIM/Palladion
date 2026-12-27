// Where a surface of one picture stands at another instant of the scene, and what the light of that instant (a key,
// engine.light_key) says of the place. A place is a thing and a point of it, never a pixel: what is found goes with the thing,
// whoever moved, it or the camera.
#pragma once
#include "../view3d/surfaces.slang"
#include "../view3d/copied.slang"
#include "../sky/parts.slang"

static const uint kMostKeys = 6u, kMostLevels = 3u, kMostNodes = 8u, kLampsOfNode = 3u;
static const uint kNoPart = 255u;

struct KeyPlace {          // there.h's
    SurfaceCamera camera;  // the key's picture, its margin with it, in the key's own space
    float4 ahead, x, y;    // of a way from the camera's origin: its depth; its pixel, the last two over the depth in perspective
};
struct Carried {      // a draw at the key's instant
    float4 row[3];    // take a point of it, in the space of the picture that asks, to where it is there, in the key's space
    uint there;       // 0: it isn't; 2: its copies stand elsewhere, by the CopiedThere of number; 3: its corners do, by the ReshapedThere
    uint number;      // among the Tables' of either sort
    uint pad0, pad1;
};
struct CopiedThere {  // where a draw's copies stand there
    uint* which;      // which child each row shows, and where it stands: three rows of four (cpp/render/rows)
    float* matrices;
    float4 space[3];  // from what those lead to, to the key's space; and from the mesh's own space to the copied child's
    float4 below[3];
    uint child, rows, pad0, pad1;
};
struct ReshapedThere {  // where the corners are of a draw that changes its shape: as large as the other
    float* now;       // of the picture that asks, six floats a corner, and of the key's instant; null: there are none
    float* then;
    uint* corners;    // the draw's triangles, which are the same at both
    uint first, pad;  // the draw's first chunk
    float4 here[3];   // from the space of the corners to the picture's, and at the key's instant to the key's
    float4 there[3];
};
struct KeyLight {     // of a key, as a pass is recorded: its product (light_key.v1)
    uint4* lamps;     // by pixelIn, `stride` of them a pixel: its first surface's k, and two nodes' shares; then the others', four in each
    uint4* round;     // by pixelIn: packAround, packOpens
};
// What a kernel needs to find places in several keys; there.h fills it. After it, in words from its start: the draw of each chunk
// (view3d::chunk_draws), and for each key a Carried a draw.
struct Finder {
    SurfaceCamera camera;  // of the picture that asks, its margin with it
    uint draws, chunks, carried, keys;
    uint stride[kMostKeys];  // of each key's `lamps`
    uint pad0, pad1;
    KeyPlace key[kMostKeys];
    uint part[kMostKeys][6];  // by key, for each of 24 lamps of the picture's nodes a byte: its place among the key's, or kNoPart
};
struct Found {  // what of a key lies about a place: four pixels, by how much each counts; none: it doesn't show it
    float share[4];
    uint at[4];         // by pixelIn
    uint2 lamps[4];     // the shares of the first two nodes there
    uint2 tile;         // of 8 x 8, that the place itself is in
    bool some;
};
struct Tables {  // what a recorded pass adds: the addresses
    KeyLight key[kMostKeys];
    uint* span[kMostLevels];
    uint* copies;           // the product of engine.copies of the picture that asks; null: it has none
    CopiedPlaces places;
};
static const uint kPlacesAt = 16u * kMostKeys + 8u * kMostLevels + 8u;
CopiedPlaces* placesOf(Tables* t) { return (CopiedPlaces*)(uint64_t(t) + kPlacesAt); }

static const uint kCell = 4u;
uint pixelIn(uint width, uint2 p) {
    const uint2 cell = p / kCell, on = p - cell * kCell;
    return (cell.y * ((width + kCell - 1u) / kCell) + cell.x) * kCell * kCell + on.y * kCell + on.x;
}

// A normal by a matrix: by two ways across it, which any matrix takes with it. One that is mirrored on the way has its other side out.
float3 turned(float3x3 turn, float3 normal) {
    const float3 a = normalize(abs(normal.z) < .7 ? cross(normal, float3(0, 0, 1)) : cross(normal, float3(1, 0, 0))), b = cross(normal, a);
    const float3 n = cross(mul(turn, a), mul(turn, b));
    return dot(n, n) > 0.0 ? normalize(determinant(turn) < 0.0 ? -n : n) : normal;
}
// The copy of one of the draws, from where it is in the picture to where its row stands at the key's instant.
bool copyThere(Tables* t, uint copy, CopiedThere* c, out float4 row[3]) {
    row = {};
    CopiedPlaces* places = placesOf(t);
    const CopiedPlace a = *copyAt(t->copies, places->now, copy);
    const uint number = a.word >> 2;
    if (number >= c->rows || c->which[number] != c->child) return false;
    float4* m = (float4*)(c->matrices + 12u * number);
    float3 b[4];  // its axes and origin there
    [ForceUnroll] for (uint j = 0; j < 4; ++j) {
        const float4 q = float4(c->below[0][j], c->below[1][j], c->below[2][j], j == 3u ? 1.0 : 0.0);
        const float4 r = float4(dot(m[0], q), dot(m[1], q), dot(m[2], q), q.w);
        b[j] = float3(dot(c->space[0], r), dot(c->space[1], r), dot(c->space[2], r));
    }
    const float3 x = float3(a.turn[0], a.turn[1], a.turn[2]), y = float3(a.turn[3], a.turn[4], a.turn[5]), z = float3(a.turn[6], a.turn[7], a.turn[8]);
    const float3 u = cross(y, z), v = cross(z, x), w = cross(x, y);
    const float volume = dot(x, u);
    if (volume == 0.0) return false;
    const float3 from = (float3(a.high[0], a.high[1], a.high[2]) - float3(places->originHigh[0], places->originHigh[1], places->originHigh[2])) +
                        (float3(a.low[0], a.low[1], a.low[2]) - float3(places->originLow[0], places->originLow[1], places->originLow[2]));
    [ForceUnroll] for (uint r = 0; r < 3; ++r) {
        const float3 by = (u * b[0][r] + v * b[1][r] + w * b[2][r]) / volume;
        row[r] = float4(by, b[3][r] - dot(by, from));
    }
    return true;
}
float3 cornerOf(float* points, uint i) { return float3(points[6u * i], points[6u * i + 1u], points[6u * i + 2u]); }
bool isPoint(float3 p) { return all(abs(p) < 1e30); }  // false of no number, too
// A point of a triangle where the same three corners have it at the key's instant.
bool cornersThere(Finder* f, ReshapedThere* r, uint triangle, inout float3 at, inout float3 flat) {
    if (r->now == nullptr || r->then == nullptr) return false;
    const uint bits = ((uint*)f + f->chunks)[0] & 31u, n = triangle - 1u;
    const uint one = 3u * ((((n >> bits) - r->first) << bits) + (n & ((1u << bits) - 1u)));
    float3 a[3], b[3];
    [ForceUnroll] for (uint k = 0; k < 3; ++k) {
        const uint i = r->corners[one + k];
        const float4 p = float4(cornerOf(r->now, i), 1.0), q = float4(cornerOf(r->then, i), 1.0);
        if (!isPoint(p.xyz) || !isPoint(q.xyz)) return false;
        a[k] = float3(dot(r->here[0], p), dot(r->here[1], p), dot(r->here[2], p)), b[k] = float3(dot(r->there[0], q), dot(r->there[1], q), dot(r->there[2], q));
    }
    const float3 x = a[1] - a[0], y = a[2] - a[0], d = at - a[0], up = cross(x, y), u = b[1] - b[0], v = b[2] - b[0], then = cross(u, v);
    const float all2 = dot(up, up);
    if (!(all2 > 0.0) || !(dot(then, then) > 0.0)) return false;
    at = b[0] + u * (dot(cross(d, y), up) / all2) + v * (dot(cross(x, d), up) / all2);
    flat = normalize(dot(up, flat) < 0.0 ? -then : then);
    return true;
}
struct Whose { uint draw, copy, triangle; };  // the thing that a surface is of
Whose whoseIs(Finder* f, Tables* t, uint triangle) {
    Whose o = { drawIn((uint*)f + f->chunks, triangle), 0u, triangle };
    if (o.draw < f->draws || t->copies == nullptr) return o;
    CopiedPlaces* places = placesOf(t);
    o.copy = copyOf(t->copies, places, triangle);
    o.draw = t->copies[places->chunks + 7u * (((triangle - 1u) >> places->bits) - places->first)];
    return o;
}
// A surface's point and plane as they are at the key's instant.
bool thereIn(Finder* f, Tables* t, uint key, Whose whose, inout float3 at, inout float3 flat) {
    if (whose.draw >= f->draws) return false;
    const Carried c = *((Carried*)((uint*)f + f->carried) + f->draws * key + whose.draw);
    if (c.there == 0u) return false;
    if (c.there == 3u) return cornersThere(f, (ReshapedThere*)(t + 1) + c.number, whose.triangle, at, flat);
    float4 row[3] = { c.row[0], c.row[1], c.row[2] };
    if (c.there == 2u && !copyThere(t, whose.copy, (CopiedThere*)(t + 1) + c.number, row)) return false;
    const float3x3 turn = float3x3(row[0].xyz, row[1].xyz, row[2].xyz);
    at = mul(turn, at) + float3(row[0].w, row[1].w, row[2].w);
    flat = turned(turn, flat);
    return true;
}

// A key's pixel shows the place if a surface there faces as it does and lies in its plane.
static const float kFaces = .9, kOffPlane = 1.5, kEnough = .02;
Found foundIn(Finder* f, Tables* t, uint key, Whose whose, float3 at, float3 flat) {
    Found o = {};
    if (!thereIn(f, t, key, whose, at, flat)) return o;
    const KeyPlace p = f->key[key];
    const float3 way = at - p.camera.origin;
    const bool perspective = p.camera.perspective != 0.0;
    const float deep = perspective ? dot(way, p.ahead.xyz) : 1.0;
    if (!(deep > 0.0)) return o;
    const float2 px = float2(dot(way, p.x.xyz), dot(way, p.y.xyz)) / deep;
    const int2 size = int2(p.camera.width, p.camera.height);
    if (any(px < 0.0) || any(px >= float2(size))) return o;
    const float plane = dot(way, flat), off = kOffPlane * (perspective ? p.camera.pixel * deep : p.camera.pixel);
    const float2 low = floor(px - .5), on = px - .5 - low;
    uint4* lamps = t->key[key].lamps;
    const uint stride = f->stride[key];
    float sum = 0.0;
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        const float2 d = float2(c & 1u, c >> 1);
        const int2 q = clamp(int2(low + d), 0, size - 1);
        const float2 one = select(d == 1.0, on, 1.0 - on);
        o.at[c] = pixelIn(uint(size.x), uint2(q));
        const uint4 w = lamps[o.at[c] * stride];
        o.lamps[c] = w.zw;
        if (w.y >> 28 == 0u || dot(fromOctahedral(w.y, 14), flat) < kFaces) continue;
        const float2 middle = float2(q) + .5;
        const float3 aside = p.camera.across * middle.x + p.camera.down * middle.y;
        const float there = dot(p.camera.ahead * asfloat(w.x) + aside * (perspective ? asfloat(w.x) : 1.0), flat);
        if (abs(there - plane) >= off) continue;
        o.share[c] = max(one.x * one.y, 1e-3);
        sum += o.share[c];
    }
    if (sum < kEnough) return o;
    [ForceUnroll] for (uint c = 0; c < 4; ++c) o.share[c] /= sum;
    o.tile = uint2(px) / 8u;
    o.some = true;
    return o;
}
// How much of one of the key's lamps arrives there.
float lampThere(Finder* f, Tables* t, uint key, Found o, uint part) {
    const uint node = part / kLampsOfNode, by = 10u * (part % kLampsOfNode);
    float sum = 0.0;
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        if (o.share[c] == 0.0) continue;
        const uint w = node < 2u ? o.lamps[c][node] : t->key[key].lamps[o.at[c] * f->stride[key] + 1u + (node - 2u) / 4u][(node - 2u) & 3u];
        sum += o.share[c] * float(w >> by & 1023u);
    }
    return sum * (1.0 / 1023.0);
}
struct RoundLight { float4 part; Opens opens; };
RoundLight roundThere(Tables* t, uint key, Found o) {
    RoundLight v = {};
    [ForceUnroll] for (uint c = 0; c < 4; ++c) {
        if (o.share[c] == 0.0) continue;
        const uint4 w = t->key[key].round[o.at[c]];
        const Opens q = opensOf(w.zw);
        v.part += o.share[c] * aroundOf(w.xy);
        v.opens.a += o.share[c] * q.a, v.opens.b += o.share[c] * q.b;
    }
    return v;
}
RoundLight between(RoundLight a, RoundLight b, float t) {
    RoundLight v;
    v.part = lerp(a.part, b.part, t);
    v.opens.a = lerp(a.opens.a, b.opens.a, t), v.opens.b = lerp(a.opens.b, b.opens.b, t);
    return v;
}
float apartBy(float4 a, float4 b) {
    const float4 d = abs(a - b);
    return max(max(d.x, d.y), max(d.z, d.w));
}
// The key's part that is lamp `lamp` of the picture's nodes, counted node after node.
uint partOf(Finder* f, uint key, uint lamp) { return f->part[key][lamp >> 2] >> 8u * (lamp & 3u) & 255u; }

// A span's map (light_span.v1): a word a tile of the picture of the key that was made later, by rows: a bit for each of that key's
// lamps where the two keys don't tell, and kRoundOff for the light from all round.
static const uint kRoundOff = 1u << 31;
uint spanAt(Finder* f, uint* map, uint key, uint2 tile) { return map[tile.y * ((f->key[key].camera.width + 7u) / 8u) + tile.x]; }
