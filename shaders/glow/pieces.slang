// What gives off light, cut into pieces no longer than a cell of its body's (cpp/ir glow.h has the rule), each with the light
// that it gives as other things get it, and the key that says in which cell it lies. Counted first and then made, a piece a
// lane, so that a wall of two triangles is as quick as a mesh of as many pieces.
//
// It fetches triangles as every kernel does: a vertex is six words, its place first; a mesh's, a formula's of the frame or a
// posed one's alike. A copy's place comes from its row.
#include "../common/palladion/light_colour.slang"
#include "../rays/let_by.slang"
#include "cell.slang"

struct Shine {              // a draw that gives off light; cpp/render/glow's
    float* vertices;
    uint* indices;
    uint64_t image;         // of a RayImage: what its light is multiplied by, or 0 (Metal allows no pointer to textures here)
    float* light;           // of copies that have their own: three a row, or null
    float* fade;            // likewise how opaque each is
    uint* takes;            // what draws let by (view3d/takes.h), a word each, which name images and cutters from there on
    float* rows;            // of copies: twelve a row, or null
    uint* which;            // and which child each row shows
    float own[12];          // to its body's own frame: from the mesh, or from where the rows' matrices lead
    float below[12];        // of copies, from the mesh to where those begin
    float glow[3];          // linear, as it is stated with `turns`, else light
    float part;             // of it that reaches others: lights_others times its opacity
    uint first, triangles;  // its triangles' numbers over all of these, row after row
    uint body, child;
    uint draw;              // whose word that is, where `takes` is not null
    uint flags;
    uint every;             // one triangle of so many stands for them: a mesh so fine that all of them would be too many
    uint worn;              // 1 + its Worn, where an author's shader says what light it gives: that kernel then takes what is written here times
                            // its own answer
};
struct Worn {               // what the corners hold: view3d/corner_values.slang's ImageHead
    uint* skin;
    uint uv[2], color, value;
    uint across, down;
    uint reads;             // of the shader (palladion.shader's kReads*)
    uint look, code;        // of the frame's looks, and whose shader it is
    uint pad;
};
struct Code {
    uint from, to;          // triangles
    uint words, pad;        // of a point
};
struct PieceRun { uint first, count, words, at; };  // piece_points.slang's
static const uint kBothSides = 1, kTurns = 2, kImageUv2 = 4;  // `flags`
struct Body {
    float place[12];
    float perHalf, side;
    uint bits, mask;
};
struct Build {
    Shine* shines;
    Body* bodies;
    uint* tried;       // kSizes words a block of triangles: how many pieces at each size; then where the block's begin
    uint* starts;      // by triangle: its first piece, and after the last how many there are
    uint* args;        // four words: the dispatch over the pieces
    Piece* pieces;     // as they are made
    uint64_t* keys;
    Piece* sorted;     // and in the order of their cells
    uint* order;
    uint shineCount, triangles, room;
    uint bits;         // of a place, three times: below the body's
    Worn* worn;        // by shine
    Code* codes;
    PieceRun* runs;    // by code
    uint* points;
    uint* wornArgs;    // four words a code: the dispatch over its pieces
    uint codeCount, perspective;
    float eye[3], tall, ahead[3], pad0, anchor[3], pad1;
};
struct Push {
    Build* build;
    uint of;     // csSorted: how many pieces there are, by address
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<Push> g;

static const uint kTriangles = 256;  // a block
static const uint kSizes = 6;        // sides that are tried: 1, 2, 4, 8 and 16 times a cell's, and none, which cuts nothing

typedef float Rows[12];
float3 pointBy(Rows m, float3 p) { return float3(dot(float3(m[0], m[1], m[2]), p) + m[3], dot(float3(m[4], m[5], m[6]), p) + m[7], dot(float3(m[8], m[9], m[10]), p) + m[11]); }
float3 wayBy(Rows m, float3 p) { return float3(dot(float3(m[0], m[1], m[2]), p), dot(float3(m[4], m[5], m[6]), p), dot(float3(m[8], m[9], m[10]), p)); }

struct Cut {  // ir::GlowCut
    float3 corner[3];
    uint first;    // which of the triangle's corners the first is
    float across;
    uint rows;
};
uint partsOf(float length_) { return uint(clamp(ceil(length_ - 1e-3), 1.0, 4096.0)); }
Cut cutOf(float3 a, float3 b, float3 c, float side) {
    const float3 facing = float3(length(c - b), length(a - c), length(b - a)) / side;
    Cut o;
    o.first = facing.x <= facing.y && facing.x <= facing.z ? 0 : facing.y <= facing.z ? 1 : 2;
    if (o.first == 0) o.corner[0] = a, o.corner[1] = b, o.corner[2] = c, o.across = facing.x, o.rows = partsOf(max(facing.y, facing.z));
    else if (o.first == 1) o.corner[0] = b, o.corner[1] = c, o.corner[2] = a, o.across = facing.y, o.rows = partsOf(max(facing.z, facing.x));
    else o.corner[0] = c, o.corner[1] = a, o.corner[2] = b, o.across = facing.z, o.rows = partsOf(max(facing.x, facing.y));
    return o;
}
uint columnsOf(Cut c, uint row) { return partsOf(c.across * (float(row + 1) / float(c.rows))); }
uint piecesOf(Cut c, uint row) { return row != 0 ? 2 * columnsOf(c, row) : columnsOf(c, row); }
uint piecesOf(Cut c) {
    uint all = 0;
    for (uint row = 0; row < c.rows; ++row) all += piecesOf(c, row);
    return all;
}

struct Face {  // a triangle of a shine
    float3 corner[3];    // in its body's own frame
    uint3 at;            // its corners' numbers in the mesh
    uint number, row;    // in the mesh; of a copy
    bool turned;         // its second and third corner were changed over, as its place mirrors it
    bool there;
};
uint shineOf(Build* b, uint triangle) {
    uint lo = 0, hi = b->shineCount;
    while (hi - lo > 1) {
        const uint m = (lo + hi) / 2;
        if (b->shines[m].first <= triangle) lo = m; else hi = m;
    }
    return lo;
}
float3 vertexOf(Shine* s, uint k) { return float3(s->vertices[6 * k], s->vertices[6 * k + 1], s->vertices[6 * k + 2]); }
Face faceOf(Shine* s, uint triangle) {
    Face o;
    const uint n = triangle - s->first, each = (s->triangles + s->every - 1) / s->every;
    o.row = n / each, o.number = (n % each) * s->every, o.there = true;
    o.at = uint3(s->indices[3 * o.number], s->indices[3 * o.number + 1], s->indices[3 * o.number + 2]);
    float3 p[3] = { vertexOf(s, o.at.x), vertexOf(s, o.at.y), vertexOf(s, o.at.z) };
    if (s->rows != nullptr) {
        Rows m;
        for (uint k = 0; k < 12; ++k) m[k] = s->rows[12 * o.row + k];
        o.there = s->which[o.row] == s->child;
        for (uint k = 0; k < 3; ++k) p[k] = pointBy(s->own, pointBy(m, pointBy(s->below, p[k])));
        const float3 x = wayBy(s->own, wayBy(m, wayBy(s->below, float3(1, 0, 0)))), y = wayBy(s->own, wayBy(m, wayBy(s->below, float3(0, 1, 0)))), z = wayBy(s->own, wayBy(m, wayBy(s->below, float3(0, 0, 1))));
        o.turned = dot(cross(x, y), z) < 0;
    } else {
        for (uint k = 0; k < 3; ++k) p[k] = pointBy(s->own, p[k]);
        o.turned = dot(cross(wayBy(s->own, float3(1, 0, 0)), wayBy(s->own, float3(0, 1, 0))), wayBy(s->own, float3(0, 0, 1))) < 0;
    }
    if (o.turned) { const float3 q = p[1]; p[1] = p[2], p[2] = q; }
    o.corner[0] = p[0], o.corner[1] = p[1], o.corner[2] = p[2];
    const float3 n_ = cross(p[1] - p[0], p[2] - p[0]);
    const float twice = dot(n_, n_);
    o.there = o.there && twice > 0 && twice < 1e30;  // no number is not
    return o;
}
// Dispatches over pieces go in rows of 1,024 groups, as a card may take no more than 65,535 one way: which piece a lane has.
uint nth(uint3 id) { return id.y << 16 | id.x; }
// How large a cut's side is at a size, in cells; the last cuts nothing.
float sideAt(uint size) { return size + 1 < kSizes ? float(1u << size) : 1e30; }
uint countOf(Build* b, uint triangle, uint size) {
    Shine* s = b->shines + shineOf(b, triangle);
    const Face f = faceOf(s, triangle);
    if (!f.there) return 0;
    return piecesOf(cutOf(f.corner[0], f.corner[1], f.corner[2], b->bodies[s->body].side * sideAt(size))) * ((s->flags & kBothSides) != 0 ? 2 : 1);
}

groupshared uint gTried[kSizes];
[shader("compute")]
[numthreads(256, 1, 1)]
void csTry(uint3 group: SV_GroupID, uint lane: SV_GroupIndex) {
    Build* b = g.build;
    const uint t = group.x * kTriangles + lane;
    if (lane < kSizes) gTried[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    if (t < b->triangles) {
        Shine* s = b->shines + shineOf(b, t);
        const Face f = faceOf(s, t);
        if (f.there)
            for (uint k = 0; k < kSizes; ++k)
                InterlockedAdd(gTried[k], min(piecesOf(cutOf(f.corner[0], f.corner[1], f.corner[2], b->bodies[s->body].side * sideAt(k))) * ((s->flags & kBothSides) != 0 ? 2 : 1), 0xffffffu));  // so that a block's sum doesn't go round
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane < kSizes) b->tried[group.x * (kSizes + 1) + lane] = gTried[lane];
}

groupshared uint gSum[512];
uint before(uint lane, uint own) {
    gSum[lane] = own;
    uint half_ = 0;
    for (uint by = 1; by < 256; by *= 2) {
        GroupMemoryBarrierWithGroupSync();
        const uint v = gSum[half_ + lane] + (lane >= by ? gSum[half_ + lane - by] : 0);
        half_ ^= 256;
        gSum[half_ + lane] = v;
    }
    GroupMemoryBarrierWithGroupSync();
    return gSum[half_ + lane] - own;
}

// Of the blocks' sums, which may be more in all than a word holds: the halves apart.
groupshared uint gTriedHigh[kSizes];
uint triedAt(uint size) { const uint high = gTriedHigh[size] + (gTried[size] >> 16); return high > 0xffff ? ~0u : high << 16 | (gTried[size] & 0xffff); }
// The smallest size at which all pieces have room, and where each block's begin.
[shader("compute")]
[numthreads(256, 1, 1)]
void csChoose(uint lane: SV_GroupIndex) {
    Build* b = g.build;
    const uint blocks = (b->triangles + kTriangles - 1) / kTriangles, each = (blocks + 255) / 256, first = lane * each, end = min(first + each, blocks);
    if (lane < kSizes) gTried[lane] = 0, gTriedHigh[lane] = 0;
    GroupMemoryBarrierWithGroupSync();
    for (uint k = 0; k < kSizes; ++k) {
        uint own = 0;
        for (uint j = first; j < end; ++j) own = min(own + min(b->tried[j * (kSizes + 1) + k], 1u << 30), 1u << 30);
        InterlockedAdd(gTried[k], own & 0xffff), InterlockedAdd(gTriedHigh[k], own >> 16);
    }
    GroupMemoryBarrierWithGroupSync();
    uint size = 0;
    while (size + 1 < kSizes && triedAt(size) > b->room) ++size;
    uint own = 0;
    for (uint j = first; j < end; ++j) own += b->tried[j * (kSizes + 1) + size];
    uint sum = before(lane, own);
    for (uint j = first; j < end; ++j) {
        const uint of = b->tried[j * (kSizes + 1) + size];
        b->tried[j * (kSizes + 1) + kSizes] = sum;
        sum += of;
    }
    if (lane != 0) return;
    const uint all = min(triedAt(size), b->room);
    b->starts[b->triangles] = all, b->starts[b->triangles + 1] = size;
    b->args[0] = min((all + 63) / 64, 1024), b->args[1] = (all + 0xffff) >> 16, b->args[2] = 1, b->args[3] = 0;
}

[shader("compute")]
[numthreads(256, 1, 1)]
void csStarts(uint3 group: SV_GroupID, uint lane: SV_GroupIndex) {
    Build* b = g.build;
    const uint t = group.x * kTriangles + lane;
    const uint own = t < b->triangles ? countOf(b, t, b->starts[b->triangles + 1]) : 0;
    const uint had = before(lane, own);
    if (t < b->triangles) b->starts[t] = b->tried[group.x * (kSizes + 1) + kSizes] + had;
}

// What an image says at a place of a triangle, `wide` across.
float3 pictured(RayImage* h, Face f, float2 corner, float area, float wide) {
    const SurfaceImage m = h->image;
    float2 a, b, c;
    if (h->across != 0) {  // a formula's: its cells in rows
        const uint cell = f.number >> 1, first = cell / (h->across - 1) * h->across + cell % (h->across - 1);
        uint second = first + 1, third = first + h->across + 1;
        if ((f.number & 1) != 0) second = third, third = first + h->across;
        if (h->indices != 0) { const uint other = second; second = third, third = other; }
        const float2 sides = 1.0 / float2(h->across - 1, h->down - 1);
        a = float2(first % h->across, first / h->across) * sides, b = float2(second % h->across, second / h->across) * sides - a, c = float2(third % h->across, third / h->across) * sides - a;
    } else {
        float2* uv = (float2*)(h->mesh + h->uv);
        a = uv[f.at.x], b = uv[f.at.y] - a, c = uv[f.at.z] - a;
    }
    const float2 s = float2(dot(m.u.xy, b), dot(m.v.xy, b)), t = float2(dot(m.u.xy, c), dot(m.v.xy, c)), n = texelsOf(m);
    const float texels = sqrt(abs(s.x * t.y - s.y * t.x) * n.x * n.y / max(2 * area, 1e-30));  // to a metre
    return nonuniform(m.image).SampleLevel(nonuniform(m.sampler), imageAt(m, a + b * corner.x + c * corner.y), log2(max(wide * texels, 1.0))).rgb;
}

// What a draw gives off at a place of a triangle, `by` its corners, as a mean over about `wide` metres: the one place where a glow is read.
float3 lightOf(Shine* s, Face f, float3 by, float wide) {
    float3 light = float3(s->glow[0], s->glow[1], s->glow[2]);
    if (s->light != nullptr) {
        const float3 v = float3(s->light[3 * f.row], s->light[3 * f.row + 1], s->light[3 * f.row + 2]);
        light = any((asuint(v) & 0x7F800000u) == 0x7F800000u) ? 0 : (s->flags & kTurns) != 0 ? v : toLight(v);  // one without a number isn't drawn
    }
    if (s->fade != nullptr) light *= (asuint(s->fade[f.row]) & 0x7F800000u) == 0x7F800000u ? 0 : saturate(s->fade[f.row]);
    if (s->image != 0) light *= pictured((RayImage*)s->image, f, by.yz, length(cross(f.corner[1] - f.corner[0], f.corner[2] - f.corner[0])) / 2, wide);
    if ((s->flags & kTurns) != 0) light = toLight(light);
    light *= s->part;
    const uint word = s->takes != nullptr ? s->takes[s->draw] : 0u;
    if (imaged(word)) {  // holes, and what an image leaves of it
        const float3 p = vertexOf(s, f.at.x) * by.x + vertexOf(s, f.at.y) * by.y + vertexOf(s, f.at.z) * by.z;
        float3x4 placed;
        placed[0] = float4(s->own[0], s->own[1], s->own[2], s->own[3]), placed[1] = float4(s->own[4], s->own[5], s->own[6], s->own[7]), placed[2] = float4(s->own[8], s->own[9], s->own[10], s->own[11]);
        light *= 1 - lets(takenAt(uint64_t(s->takes), word, f.number, by.yz, p, placed, wide));
    }
    return max(light, 0.0);
}
// Whose pieces lie where: those of one shader lie one after another, as its triangles do.
[shader("compute")]
[numthreads(1, 1, 1)]
void csRuns() {
    Build* b = g.build;
    const uint all = b->starts[b->triangles];
    uint at = 0;
    for (uint k = 0; k < b->codeCount; ++k) {
        const Code c = b->codes[k];
        const uint first = min(b->starts[c.from], all), count = min(b->starts[c.to], all) - first;
        b->runs[k].first = first, b->runs[k].count = count, b->runs[k].words = c.words, b->runs[k].at = at;
        b->wornArgs[4 * k] = min((count + 63) / 64, 1024), b->wornArgs[4 * k + 1] = (count + 0xffff) >> 16, b->wornArgs[4 * k + 2] = 1, b->wornArgs[4 * k + 3] = 0;
        at += count * c.words;
    }
}

float2 wornUv(Worn* w, uint i, uint set) {
    if (w->across != 0) return float2(i % w->across, i / w->across % w->down) / float2(w->across - 1, w->down - 1);
    uint* at = w->skin + w->uv[set] + 2 * i;
    return float2(asfloat(at[0]), asfloat(at[1]));
}
float4 wornColor(Worn* w, uint i) { uint* at = w->skin + w->color + 4 * i; return float4(asfloat(at[0]), asfloat(at[1]), asfloat(at[2]), asfloat(at[3])); }
void put2(uint* to, float2 v) { to[0] = asuint(v.x), to[1] = asuint(v.y); }
void put3(uint* to, float3 v) { to[0] = asuint(v.x), to[1] = asuint(v.y), to[2] = asuint(v.z); }
void put4(uint* to, float4 v) { put3(to, v.xyz), to[3] = asuint(v.w); }
// A piece as an author's shader is asked about it: piece_points.slang's record. `p`: in the anchored world; `by`: how much the
// triangle's corners count at the piece's.
void writePoint(Build* b, Shine* s, Face f, Body body, Piece p, float3 by[3], bool back, uint* to) {
    Worn* w = b->worn + (s->worn - 1);
    const float3 anchor = float3(b->anchor[0], b->anchor[1], b->anchor[2]), a = corner(p, 0), x = corner(p, 1) - a, y = corner(p, 2) - a, middle = a + (x + y) * (1.0 / 3.0) + anchor;
    const float3 m = (by[0] + by[1] + by[2]) * (1.0 / 3.0), dx = by[1] - by[0], dy = by[2] - by[0];  // each of the two sums to 0
    // From the mesh to the scene, along its three axes.
    float3 axis[3] = { float3(1, 0, 0), float3(0, 1, 0), float3(0, 0, 1) };
    for (uint k = 0; k < 3; ++k) {
        if (s->rows != nullptr) {
            Rows row;
            for (uint j = 0; j < 12; ++j) row[j] = s->rows[12 * f.row + j];
            axis[k] = wayBy(row, wayBy(s->below, axis[k]));
        }
        axis[k] = wayBy(body.place, wayBy(s->own, axis[k]));
    }
    float3 own[3], out[3];
    for (uint k = 0; k < 3; ++k) own[k] = vertexOf(s, f.at[k]), out[k] = float3(s->vertices[6 * f.at[k] + 3], s->vertices[6 * f.at[k] + 4], s->vertices[6 * f.at[k] + 5]);
    const float3 ux = cross(axis[1], axis[2]), uy = cross(axis[2], axis[0]), uz = cross(axis[0], axis[1]);
    const float side = back ? -1.0 : 1.0, hand = dot(axis[0], ux) < 0 ? -1.0 : 1.0;
    const float3 n = out[0] * m.x + out[1] * m.y + out[2] * m.z, flat = normalize(cross(x, y));
    const float3 leans = (ux * n.x + uy * n.y + uz * n.z) * (side * hand);
    const float3 normal = dot(leans, leans) > 0 ? normalize(leans) : flat;
    to[0] = w->look | (back ? 0u : 1u << 31);
    put3(to + 1, middle), put3(to + 4, x), put3(to + 7, y);
    const float3 o1 = own[1] - own[0], o2 = own[2] - own[0];
    put3(to + 10, own[0] + o1 * m.y + o2 * m.z), put3(to + 13, o1 * dx.y + o2 * dx.z), put3(to + 16, o1 * dy.y + o2 * dy.z);
    put3(to + 19, normal), put3(to + 22, flat);
    const float3 way = middle - float3(b->eye[0], b->eye[1], b->eye[2]);
    to[25] = asuint(b->tall * (b->perspective != 0 ? max(dot(way, float3(b->ahead[0], b->ahead[1], b->ahead[2])), .1 * length(way)) : 1.0));
    uint at = 26;
    [ForceUnroll] for (uint set = 0; set < 2; ++set) {
        if ((w->reads & (1u << set)) == 0) continue;
        const float2 v = wornUv(w, f.at.x, set), v1 = wornUv(w, f.at.y, set) - v, v2 = wornUv(w, f.at.z, set) - v;
        put2(to + at, v + v1 * m.y + v2 * m.z), put2(to + at + 2, v1 * dx.y + v2 * dx.z), put2(to + at + 4, v1 * dy.y + v2 * dy.z);
        at += 6;
        if (set != 0) continue;
        const float turns = v1.x * v2.y - v2.x * v1.y < 0 ? -1.0 : 1.0;  // corner_values.slang's triangleTangent
        const float3 t = (o1 * v2.y - o2 * v1.y) * turns, along = axis[0] * t.x + axis[1] * t.y + axis[2] * t.z;
        put4(to + at, dot(along, along) > 0 ? float4(normalize(along), turns * hand) : float4(0.0));
        at += 4;
    }
    if ((w->reads & 4u) != 0) {
        const float4 v = wornColor(w, f.at.x), v1 = wornColor(w, f.at.y) - v, v2 = wornColor(w, f.at.z) - v;
        put4(to + at, v + v1 * m.y + v2 * m.z), put4(to + at + 4, v1 * dx.y + v2 * dx.z), put4(to + at + 8, v1 * dy.y + v2 * dy.z);
        at += 12;
    }
    if ((w->reads & 8u) != 0) {
        float* v = s->vertices + w->value;
        const float3 all = float3(v[f.at.x], v[f.at.y], v[f.at.z]);
        put3(to + at, float3(dot(all, m), dot(all, dx), dot(all, dy)));
    }
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csPieces(uint3 at_: SV_DispatchThreadID) {
    const uint id = nth(at_);
    Build* b = g.build;
    if (id >= b->starts[b->triangles]) return;
    uint lo = 0, hi = b->triangles;
    while (hi - lo > 1) {  // the last that begins there or before: those without a piece begin where the next does
        const uint m = (lo + hi) / 2;
        if (b->starts[m] <= id) lo = m; else hi = m;
    }
    const uint triangle = lo;
    Shine* s = b->shines + shineOf(b, triangle);
    const Face f = faceOf(s, triangle);
    const Body body = b->bodies[s->body];
    const Cut cut = cutOf(f.corner[0], f.corner[1], f.corner[2], body.side * sideAt(b->starts[b->triangles + 1]));
    uint k = id - b->starts[triangle];
    const bool both = (s->flags & kBothSides) != 0, back = both && (k & 1) != 0;
    if (both) k >>= 1;
    uint row = 0;
    for (uint many = piecesOf(cut, 0); row + 1 < cut.rows && k >= many; many = piecesOf(cut, row)) k -= many, ++row;
    // Its corners by how far along from the first corner and how far over from the second to the third.
    const float many = float(columnsOf(cut, row)), near = float(row) / float(cut.rows), far = float(row + 1) / float(cut.rows);
    const uint column = row != 0 ? k / 2 : k;
    const float left = float(column) / many, right = float(column + 1) / many;
    float2 at[3] = { float2(near, left), float2(far, left), float2(far, right) };
    if (row != 0 && (k & 1) != 0) at[1] = float2(far, right), at[2] = float2(near, right);
    float3 q[3];
    float2 middle = 0;  // how much the cut's second and third corner count there
    for (uint c = 0; c < 3; ++c) {
        const float2 w = float2(at[c].x * (1 - at[c].y), at[c].x * at[c].y);
        q[c] = cut.corner[0] + (cut.corner[1] - cut.corner[0]) * w.x + (cut.corner[2] - cut.corner[0]) * w.y;
        middle += w / 3;
    }
    if (back) { const float3 o = q[1]; q[1] = q[2], q[2] = o; }
    // The middle as the mesh's own corners have it, for what is on the surface there.
    const float3 w = float3(1 - middle.x - middle.y, middle);
    float3 by = cut.first == 0 ? w : cut.first == 1 ? w.zxy : w.yzx;
    if (f.turned) by = by.xzy;
    const float3 mid = (q[0] + q[1] + q[2]) * (1.0 / 3.0), n = cross(q[1] - q[0], q[2] - q[0]);
    const float wide = sqrt(length(n));
    const float3 light = lightOf(s, f, by, wide);
    Piece p;
    for (uint c = 0; c < 3; ++c) { const float3 v = pointBy(body.place, q[c]); p.corner[3 * c] = v.x, p.corner[3 * c + 1] = v.y, p.corner[3 * c + 2] = v.z; }
    p.light[0] = light.x, p.light[1] = light.y, p.light[2] = light.z;
    b->pieces[id] = p;
    if (s->worn != 0) {
        float3 each[3];
        for (uint c = 0; c < 3; ++c) {
            const float2 v = float2(at[c].x * (1 - at[c].y), at[c].x * at[c].y);
            const float3 w = float3(1 - v.x - v.y, v);
            each[c] = cut.first == 0 ? w : cut.first == 1 ? w.zxy : w.yzx;
            if (f.turned) each[c] = each[c].xzy;
        }
        if (back) { const float3 o = each[1]; each[1] = each[2], each[2] = o; }
        PieceRun* run = b->runs + b->worn[s->worn - 1].code;
        writePoint(b, s, f, body, p, each, back, b->points + (run->at + (id - run->first) * run->words));
    }
    const uint3 where = uint3(clamp(floor(mid * body.perHalf), 0.0, float((1u << body.bits) - 1)));
    uint64_t key = uint64_t(s->body);
    for (uint bit = b->bits; bit-- > 0;) key = key << 3 | uint64_t((where.z >> bit & 1) << 2 | (where.y >> bit & 1) << 1 | (where.x >> bit & 1));
    b->keys[id] = grey(light) > 0 ? key : ~uint64_t(0);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csSorted(uint3 at_: SV_DispatchThreadID) {
    const uint id = nth(at_);
    Build* b = g.build;
    if (id < b->starts[b->triangles]) b->sorted[id] = b->pieces[b->order[id]];
}
