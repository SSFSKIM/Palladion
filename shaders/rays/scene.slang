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
    float time;                  // between the steps, as scene/moments.h's Along counts it,
    uint steps;                  // of which the rows have so many, one after another from `matrices` and `which` on; 0: it is those of one step
    uint2 none;
};
struct CopiesPush {
    CopiesOf* of;
    uint* rows;            // a product of engine.rows
    uint64_t* structures;
    uint* records;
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

// A row at the steps of the shutter.
struct Row {
    uint* which;
    float* matrices;
    uint rows, row, steps;
    uint here;  // a bit for each step at which it is there: has a size, and shows the child that it does at the step that the time is next to

    float at(int step, uint k) { return matrices[12 * (step * rows + row) + k]; }
    float3 side(int step, uint k) { return float3(at(step, k), at(step, 4 + k), at(step, 8 + k)); }
    bool there(int step) { return step >= 0 && step < int(steps) && (here >> step & 1u) != 0u; }
    float3 way(int step) { return float3(at(step + 1, 3) - at(step, 3), at(step + 1, 7) - at(step, 7), at(step + 1, 11) - at(step, 11)); }
};
// The steps that `here` tells, as scene/moments.cpp's Along has it.
uint stepsOf(Row r, uint shown) {
    float size[8], most = 0;
    const uint steps = min(r.steps, 8u);
    for (uint k = 0; k < steps; ++k) {
        const float3 x = r.side(k, 0), y = r.side(k, 1), z = r.side(k, 2);
        size[k] = r.which[k * r.rows + r.row] == shown ? max(length(cross(x, y)), max(length(cross(y, z)), length(cross(z, x)))) : 0.0;
        most = max(most, size[k]);
    }
    uint out = 0;
    for (uint k = 0; k < steps; ++k) out |= (size[k] > 1e-6 * most ? 1u : 0u) << k;
    return out;
}
// Along's: whether a way leads from a step to the next one, or it jumps.
bool goes(Row r, int step) {
    if (!r.there(step) || !r.there(step + 1)) return false;
    const bool before = r.there(step - 1), after = r.there(step + 2);
    if (!before && !after) return true;
    const float3 own = r.way(step), a = before ? r.way(step - 1) : 0, b = after ? r.way(step + 1) : 0;
    if (dot(own, own) <= 16.0 * max(dot(a, a), dot(b, b))) return true;
    return !(before && after) && dot(own, before ? a : b) >= 0.0;
}
// One matrix on its way to another, which turns and grows evenly. A row's sides stand upright on one another.
Matrix between(Matrix a, Matrix b, float share) {
    float3 x[3], y[3], sides[3];
    float from[3], to[3], least = -1e30, most = 1e30;  // of `share`, for what grows
    uint flat = 0, flats = 0;
    for (uint k = 0; k < 3; ++k) {
        x[k] = float3(a[k], a[4 + k], a[8 + k]), y[k] = float3(b[k], b[4 + k], b[8 + k]);
        from[k] = length(x[k]), to[k] = length(y[k]);
        if (to[k] > from[k]) least = max(least, -.75 * from[k] / (to[k] - from[k]));
        if (to[k] < from[k]) most = min(most, (from[k] - .25 * to[k]) / (from[k] - to[k]));
        if (from[k] == 0.0 || to[k] == 0.0) flat = k, ++flats;
    }
    const float grown = min(max(share, least), most);
    for (uint k = 0; k < 3; ++k) {
        sides[k] = lerp(x[k], y[k], grown);
        if (from[k] > 0.0) x[k] /= from[k];
        if (to[k] > 0.0) y[k] /= to[k];
    }
    if (flats == 1u) {  // where its thickness would lie, on the same side at both
        const float3 xs = cross(x[(flat + 1) % 3], x[(flat + 2) % 3]), ys = cross(y[(flat + 1) % 3], y[(flat + 2) % 3]);
        const float s = dot(xs, x[flat]) + dot(ys, y[flat]) < 0.0 ? -1.0 : 1.0;
        x[flat] = s * xs, y[flat] = s * ys;
    }
    float r[9];  // the turn from the one to the other, row after row
    for (uint i = 0; i < 9; ++i) r[i] = y[0][i / 3] * x[0][i % 3] + y[1][i / 3] * x[1][i % 3] + y[2][i / 3] * x[2][i % 3];
    const float volume = r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) + r[2] * (r[3] * r[7] - r[4] * r[6]);
    if (flats <= 1u && volume > 0.0) {
        const float3 twice = float3(r[7] - r[5], r[2] - r[6], r[3] - r[1]);  // the axis, times two sines
        const float sine = .5 * length(twice), cosine = .5 * (r[0] + r[4] + r[8] - 1.0);
        float3 axis = sine > 0.0 ? twice / (2.0 * sine) : 0.0;
        if (cosine <= -.9) {  // near half a turn the sines say little: the longest column of what the turn keeps
            const uint best = r[4] > r[0] ? (r[8] > r[4] ? 2 : 1) : r[8] > r[0] ? 2 : 0;
            for (uint i = 0; i < 3; ++i) axis[i] = .5 * (r[3 * i + best] + r[3 * best + i]) - (i == best ? cosine : 0.0);
            axis = normalize(axis) * (dot(axis, twice) < 0.0 ? -1.0 : 1.0);
        }
        const float angle = atan2(sine, cosine) * share, c = cos(angle), s = sin(angle);
        for (uint k = 0; k < 3; ++k) sides[k] = (x[k] * c + cross(axis, x[k]) * s + axis * (dot(axis, x[k]) * (1.0 - c))) * lerp(from[k], to[k], grown);
    }
    Matrix o;
    for (uint i = 0; i < 3; ++i) {
        for (uint k = 0; k < 3; ++k) o[4 * i + k] = sides[k][i];
        o[4 * i + 3] = a[4 * i + 3] + (b[4 * i + 3] - a[4 * i + 3]) * share;
    }
    return o;
}
// Where a row stands at a time of the shutter, as Along::at has it.
Matrix along(Row r, float time) {
    int step = clamp(int(floor(time)), 0, int(r.steps) - 2);
    const int nearer = time - float(step) < .5 ? step : step + 1;
    bool led = goes(r, step);
    if (!led) step = nearer == step ? step - 1 : step + 1, led = goes(r, step);
    Matrix a, b;
    bool same = true;
    for (uint k = 0; k < 12; ++k) {
        a[k] = r.at(led ? step : nearer, k), b[k] = led ? r.at(step + 1, k) : a[k];
        same = same && a[k] == b[k];
    }
    if (same) return a;
    const float u = time - float(step);
    Matrix o = between(a, b, u);
    const float3 own = r.way(step);
    const bool before = goes(r, step - 1), after = goes(r, step + 1);
    if (any(own != 0.0) && (before || after)) {
        const float3 to = after ? .5 * (r.way(step + 1) - own) : 0.0, from = before ? .5 * (r.way(step - 1) - own) : -to;
        const float3 aside = u * (1.0 - u) * ((1.0 - u) * from - u * (after ? to : -from));
        o[3] += aside.x, o[7] += aside.y, o[11] += aside.z;
    }
    return o;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void csCopies(uint3 id: SV_DispatchThreadID) {
    const uint row = id.x;
    if (row >= gCopies.of[0].rows) return;
    // Of all that share the place the steps and the time are one.
    const float time = gCopies.of[0].time;
    const uint steps = gCopies.of[0].steps, nearest = steps == 0u ? 0u : uint(clamp(int(floor(time + .5)), 0, int(steps) - 1));
    const uint shown = gCopies.rows[gCopies.of[0].which + nearest * gCopies.of[0].rows + row];
    uint at = 0;
    while (at + 1 < gCopies.count && gCopies.of[at].child != shown) ++at;
    const CopiesOf of = gCopies.of[at];
    const uint64_t structure = gCopies.structures[of.what & 0xFFFFFFu];
    if (shown == of.child) {
        Matrix m;
        if (steps == 0u) {
            for (uint k = 0; k < 12; ++k) m[k] = asfloat(gCopies.rows[of.matrices + 12 * row + k]);
        } else {
            Row r = { gCopies.rows + of.which, (float*)(gCopies.rows + of.matrices), of.rows, row, steps, 0 };
            r.here = stepsOf(r, shown);
            m = along(r, time);
        }
        m = through(through(of.space, m), of.below);
        if (thick(m)) {
            uint words[12];
            for (uint k = 0; k < 12; ++k) words[k] = asuint(m[k]);
            writeInstance(gCopies.records, of.first + row, words, of.index, of.what, structure);
            return;
        }
    }
    writeNoInstance(gCopies.records, of.first + row, float3(of.space[3], of.space[7], of.space[11]), structure, gCopies.absent != 0u);
}

struct CornersPush {
    float* points;  // six a point: where it is, its normal
    uint* indices;  // six a cell
    float* to;      // nine a triangle
    uint* flags;    // one a point (abi.h's F)
    uint cells;
    uint row;       // points from one row of the grid to the next
};
[[vk::push_constant]] ConstantBuffer<CornersPush> gCorners;

float3 point(uint i) { return float3(gCorners.points[6 * i], gCorners.points[6 * i + 1], gCorners.points[6 * i + 2]); }

static const uint kFlagPosition = 4;  // the point has no place, and lies at zero

// A triangle that the surface's indices leave out lies in one point: of its cell, where the cell has one.
[shader("compute")]
[numthreads(64, 1, 1)]
void csCorners(uint3 id: SV_DispatchThreadID) {
    if (id.x >= gCorners.cells) return;
    uint* cell = gCorners.indices + 6 * id.x;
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
            float* to = gCorners.to + 18 * id.x + 9 * t + 3 * k;
            to[0] = p.x;
            to[1] = p.y;
            to[2] = p.z;
        }
    }
}

struct FlatPush {
    float* to;  // as gCorners.to
    uint cells;
    uint row;
};
[[vk::push_constant]] ConstantBuffer<FlatPush> gFlat;

[shader("compute")]
[numthreads(64, 1, 1)]
void csFlat(uint3 id: SV_DispatchThreadID) {
    if (id.x >= gFlat.cells) return;
    const uint across = gFlat.row - 1;
    const float2 at = float2(id.x % across, id.x / across);
    static const float2 corner[6] = { float2(0, 0), float2(1, 0), float2(0, 1), float2(0, 1), float2(1, 0), float2(1, 1) };
    float* to = gFlat.to + 18 * id.x;
    for (uint k = 0; k < 6; ++k) to[3 * k] = at.x + corner[k].x, to[3 * k + 1] = at.y + corner[k].y, to[3 * k + 2] = 0.0;
}
