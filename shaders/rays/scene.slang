// What cpp/render/rays builds its structures from, where a build cannot read it as it lies.
//   csPlace    the frame's instances (rays.h, Placed) as the records the top structure is built from
//              (gpu::InstanceRecord), each with the address of its structure.
//   csCopies   the instances of copies (rays.h, CopiesOf), after those: one for each row of a table, of the one mesh among those
//              that share the place which the row shows.
//   csCorners  a formula surface's triangles at one step as their corners alone, so that a structure is refitted from
//              step to step: a refit may move corners and change nothing else, and the surface's own indices
//              (expr.streams.v1) change where a point of it comes to be or ceases to.
//   csFlat     the triangles of a grid of points that lie in a plane, one apart: what a large surface of as many points is
//              refitted from in every frame.
import palladion.gpu.rays;
import palladion.gpu.push;
#include "../view3d/between.slang"

struct PlacePush {
    uint* placed;          // 14 words each: rows of the transform; index and mask; structure and flags
    uint64_t* structures;
    uint* records;         // the device's instance records (palladion.gpu.rays)
    uint count;
    uint pad;
};
[[vk::push_constant]] ConstantBuffer<PlacePush> gPlace;

[shader("compute")]
[numthreads(64, 1, 1)]
void csPlace(uint3 id: SV_DispatchThreadID) {
    if (id.x >= gPlace.count) return;
    uint* from = gPlace.placed + 14 * id.x;
    const uint what = from[13];
    writeInstance(gPlace.records, id.x, from, from[12], what, gPlace.structures[what & 0xFFFFFFu]);
}

struct CopiesOf {
    float space[12], below[12];  // rows of four: from where the rows' matrices lead to the scene, and from the mesh to where they begin
    uint matrices, which;        // words in the rows' product
    uint rows, child;
    uint first;                  // its first record
    uint index, what;            // a placed one's last two words
    uint work;
    uint forms, apart;           // where in the push's its rows' begin; and the structures from form to form, 0: there is one
    uint coarser;                // the structure of the mesh's first coarser list, 0: every copy has all of its triangles
    uint alone;                  // 1: it is at the one step
    uint other, otherWhich;      // the same words of the other of two steps
    float gone;                  // how much of the way from the first of the two to the last has gone by
    uint pad;
    float otherSpace[12], otherBelow[12];
};
struct CopiesPush {
    CopiesOf* of;
    uint* rows;            // a product of engine.rows
    uint64_t* structures;
    uint* records;
    [MayBeNull] uint* forms;  // the frame's table of them (cpp/render/shapes form.h); null: no copy here has several
    uint absent;           // DeviceFacts::rays.absentInstances
    uint count;            // how many of them share a place for each row, which shows one of them at most
};
[[vk::push_constant]] ConstantBuffer<CopiesPush> gCopies;

typedef float Matrix[12];
Matrix through(Matrix a, Matrix b) {
    Matrix o;
    for (uint r = 0; r < 3; ++r)
        for (uint k = 0; k < 4; ++k) o[4 * r + k] = a[4 * r] * b[k] + a[4 * r + 1] * b[4 + k] + a[4 * r + 2] * b[8 + k] + (k == 3 ? a[4 * r + 3] : 0.0);
    return o;
}
// What casters.cpp's instance_transform makes of a matrix without an inverse. False where it leaves a line or a point.
bool thick(inout Matrix m) {
    float most = 0;
    for (uint r = 0; r < 3; ++r)
        for (uint k = 0; k < 3; ++k) most = max(most, abs(m[4 * r + k]));
    if (!(most > 1e-37 && most < 1e37)) return false;
    float3 u[3];
    for (uint k = 0; k < 3; ++k) u[k] = float3(m[k], m[4 + k], m[8 + k]) / most;
    static const float kThin = 1e-6;
    const float volume = dot(cross(u[0], u[1]), u[2]);
    if (abs(volume) >= kThin) return true;
    uint flat = 0;
    float widest = -1;
    float3 normal = 0;
    for (uint k = 0; k < 3; ++k) {
        const float3 n = cross(u[(k + 1) % 3], u[(k + 2) % 3]);
        const float w = dot(n, n);
        if (w > widest) widest = w, normal = n, flat = k;
    }
    if (!(widest > 1e-24)) return false;
    normal *= (volume < 0 ? -most : most) * kThin / sqrt(widest);
    for (uint r = 0; r < 3; ++r) m[4 * r + flat] += normal[r];
    return true;
}

Stand standOf(Matrix m) {
    Stand o;
    o.x = float3(m[0], m[4], m[8]), o.y = float3(m[1], m[5], m[9]), o.z = float3(m[2], m[6], m[10]), o.at = float3(m[3], m[7], m[11]);
    return o;
}
Matrix rowsOf(Stand p) {
    Matrix o;
    for (uint r = 0; r < 3; ++r) o[4 * r] = p.x[r], o[4 * r + 1] = p.y[r], o[4 * r + 2] = p.z[r], o[4 * r + 3] = p.at[r];
    return o;
}
// Where a row of a table puts a mesh, by the words of its matrix.
Matrix placeOf(float space[12], uint words, float below[12]) {
    Matrix m;
    for (uint k = 0; k < 12; ++k) m[k] = asfloat(gCopies.rows[words + k]);
    return through(through(space, m), below);
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csCopies(uint3 id: SV_DispatchThreadID) {
    const uint row = id.x;
    if (row >= gCopies.of[0].rows) return;
    const uint shown = gCopies.rows[gCopies.of[0].which + row];
    uint at = 0;
    while (at + 1 < gCopies.count && gCopies.of[at].child != shown) ++at;
    const CopiesOf of = gCopies.of[at];
    const uint said = (of.apart | of.coarser) == 0u ? 0u : gCopies.forms[of.forms + row];
    const uint64_t structure = gCopies.structures[said >> 28 != 0u && of.coarser != 0u ? of.coarser + (said >> 28) - 1u : (of.what & 0xFFFFFFu) + (said & 0x0FFFFFFFu) * of.apart];
    if (shown == of.child) {
        Matrix m = placeOf(of.space, of.matrices + 12 * row, of.below);
        if (of.alone == 0u && gCopies.rows[of.otherWhich + row] == shown)
        {
            const Stand near = standOf(m), far = standOf(placeOf(of.otherSpace, of.other + 12 * row, of.otherBelow));
            Stand now;
            if (of.gone < .5) now = standBetween(near, far, of.gone);
            else now = standBetween(far, near, of.gone);
            m = rowsOf(now);
        }
        if (thick(m)) {
            uint words[12];
            for (uint k = 0; k < 12; ++k) words[k] = asuint(m[k]);
            writeInstance(gCopies.records, of.first + row, words, of.index, of.what, structure);
            return;
        }
    }
    writeNoInstance(gCopies.records, of.first + row, float3(of.space[3], of.space[7], of.space[11]), structure, gCopies.absent != 0u);
}

// A field in the space of its table. Its layout stays while the forms sway: three matrix rows per
// copy, then the mesh's indices offset into a copy-major array of positions. Hidden triangles collapse
// to one point at their stem, never NaN: the active set and the indices may not change in a Vulkan update.
struct FieldLayoutPush {
    uint* rows;
    uint* indices;
    uint* to;
    uint count, child;
    float4 below0, below1, below2;
    uint vertices, corners, first, end;
    uint steps, tableRows;
    [MayBeNull] uint* selected;
};
[[vk::push_constant]] ConstantBuffer<FieldLayoutPush> gLayout;

[shader("compute")]
[numthreads(64, 1, 1)]
void csFieldLayout(uint3 id: SV_DispatchThreadID) {
    const uint i = gLayout.first + id.y * (32768u * 64u) + id.x;
    if (i >= gLayout.end) return;
    const uint rows = gLayout.count, steps = gLayout.steps;
    const bool selected = rows != gLayout.tableRows;
    const uint masks = (selected ? 13u : 12u) * rows;
    gLayout.to[masks + (steps > 1u ? rows : 0u) + i] = gLayout.indices[i % gLayout.corners] + i / gLayout.corners * gLayout.vertices;
    if (i >= rows) return;
    const uint original = selected ? gLayout.selected[i] : i;
    if (selected) gLayout.to[12u * rows + i] = original;
    // The row stays put but may show a different child or none. A hidden row's matrix can be zero:
    // take it from a step where the row is visible. Collapse only the steps where it isn't.
    uint shown = 0u, row = original;
    for (uint s = 0; s < steps; ++s) {
        const uint at = s * gLayout.tableRows + original;
        if (gLayout.rows[12u * gLayout.tableRows * steps + at] == gLayout.child) {
            shown |= 1u << s;
            row = at;
        }
    }
    if (steps > 1u) gLayout.to[masks + i] = shown;
    Matrix m, below;
    [ForceUnroll] for (uint k = 0; k < 4; ++k) {
        m[k] = asfloat(gLayout.rows[12u * row + k]);
        m[4 + k] = asfloat(gLayout.rows[12u * row + 4 + k]);
        m[8 + k] = asfloat(gLayout.rows[12u * row + 8 + k]);
        below[k] = gLayout.below0[k];
        below[4 + k] = gLayout.below1[k];
        below[8 + k] = gLayout.below2[k];
    }
    m = through(m, below);
    const bool casts = shown != 0u && thick(m);
    [ForceUnroll] for (uint k = 0; k < 12; ++k)
        gLayout.to[12u * i + k] = casts || k % 4u == 3u ? asuint(m[k]) : 0u;
}

struct FieldPush {
    float4* layout;
    float* points;
    [MayBeNull] uint* forms;
    float* to;
    uint vertices, first, formWords, end;
    uint masks, bit, rowNumbers, pad;
};
[[vk::push_constant]] ConstantBuffer<FieldPush> gField;

[shader("compute")]
[numthreads(64, 1, 1)]
void csField(uint3 id: SV_DispatchThreadID) {
    const uint i = gField.first + id.y * (32768u * 64u) + id.x;
    if (i >= gField.end) return;
    const uint row = i / gField.vertices, vertex = i % gField.vertices;
    const uint original = gField.rowNumbers == 0u ? row : ((uint*)gField.layout)[gField.rowNumbers + row];
    const uint form = gField.formWords == 0u ? 0u : gField.forms[original] & 0x0FFFFFFFu;
    float* v = gField.points + form * gField.formWords + 6u * vertex;
    float4 p = float4(v[0], v[1], v[2], 1.0);
    if (gField.masks != 0u && (((uint*)gField.layout)[gField.masks + row] & gField.bit) == 0u)
        p.xyz = 0.0;
    [ForceUnroll] for (uint r = 0; r < 3; ++r) gField.to[3u * i + r] = dot(gField.layout[3u * row + r], p);
}

struct CornersPush {
    float* points;  // six a point: where it is, its normal
    uint* indices;  // six a cell
    float* to;      // nine a triangle
    uint* flags;    // one a point (abi.h's F)
    uint cells;
    uint row;       // points from one row of the grid to the next
    uint fold;      // threads in a row of groups
    uint room;      // cells of the structure: those past `cells` lie in one point
};
[[vk::push_constant]] ConstantBuffer<CornersPush> gCorners;

float3 point(uint i) { return float3(gCorners.points[6 * i], gCorners.points[6 * i + 1], gCorners.points[6 * i + 2]); }

static const uint kFlagPosition = 4;  // the point has no place, and lies at zero

// A triangle that the surface's indices leave out lies in one point: of its cell, where the cell has one.
[shader("compute")]
[numthreads(64, 1, 1)]
void csCorners(uint3 id: SV_DispatchThreadID) {
    const uint c = id.y * gCorners.fold + id.x;
    if (c >= gCorners.room) return;
    if (c >= gCorners.cells) {
        const float3 p = point(gCorners.indices[0]);
        for (uint k = 0; k < 6; ++k) {
            float* to = gCorners.to + 18 * c + 3 * k;
            to[0] = p.x, to[1] = p.y, to[2] = p.z;
        }
        return;
    }
    uint* cell = gCorners.indices + 6 * c;
    const uint first = cell[0];
    uint kept = first;
    if ((gCorners.flags[first] & kFlagPosition) != 0) {
        const uint others[3] = { first + 1, first + gCorners.row, first + gCorners.row + 1 };
        for (uint k = 0; k < 3; ++k)
            if ((gCorners.flags[others[k]] & kFlagPosition) == 0) kept = others[k];
    }
    for (uint t = 0; t < 2; ++t) {
        uint* corner = cell + 3 * t;
        const bool dropped = corner[0] == corner[1];
        for (uint k = 0; k < 3; ++k) {
            const float3 p = point(dropped ? kept : corner[k]);
            float* to = gCorners.to + 18 * c + 9 * t + 3 * k;
            to[0] = p.x;
            to[1] = p.y;
            to[2] = p.z;
        }
    }
}

struct FlatPush {
    float* to;  // as gCorners.to
    uint cells;
    uint row;   // points in a row; 0: patches of 16 x 16 cells
    uint fold;  // threads in a row of groups
};
[[vk::push_constant]] ConstantBuffer<FlatPush> gFlat;

// Where the n-th square of Hilbert's curve lies, of 2^16.
uint2 alongCurve(uint n) {
    uint2 at = 0;
    for (uint side = 1u; side < 256u; side *= 2u, n /= 4u) {
        const uint x = (n >> 1) & 1u, y = (n ^ x) & 1u;
        if (y == 0u) {
            if (x == 1u) at = side - 1u - at;
            at = at.yx;
        }
        at += side * uint2(x, y);
    }
    return at;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csFlat(uint3 id: SV_DispatchThreadID) {
    const uint n = id.y * gFlat.fold + id.x;
    if (n >= gFlat.cells) return;
    const uint across = gFlat.row - 1;
    const float2 at = gFlat.row != 0u ? float2(n % across, n / across) : float2(16u * alongCurve(n / 256u) + uint2(n % 16u, n / 16u % 16u));
    static const float2 corner[6] = { float2(0, 0), float2(1, 0), float2(0, 1), float2(0, 1), float2(1, 0), float2(1, 1) };
    float* to = gFlat.to + 18 * n;
    for (uint k = 0; k < 6; ++k) to[3 * k] = at.x + corner[k].x, to[3 * k + 1] = at.y + corner[k].y, to[3 * k + 2] = 0.0;
}
