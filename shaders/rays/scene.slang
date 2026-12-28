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
    uint other, otherWhich;      // the same words of another step, or these again
    float gone;                  // how much of the way to that has gone by
    uint pad;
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

// Where a row is that two of its places tell, as cpp's scene::Between has it: its origin goes straight on, it turns evenly about
// that, and grows by as much in equal times. What the turn leaves over is grown, so both ends are what they were, whatever is
// taken for the turn. `s`: 0 at `a`, the nearer, and 1 at `b`. Where that has no volume, or it would be turned inside out, it
// keeps the shape that it has at `a`.
float3x3 aboutOrigin(Matrix m) { return float3x3(m[0], m[1], m[2], m[4], m[5], m[6], m[8], m[9], m[10]); }
float3x3 turnBy(float3 n, float angle) {
    const float c = cos(angle), s = sin(angle);
    const float3 k = (1 - c) * n;
    return float3x3(k.x * n.x + c, k.x * n.y - s * n.z, k.x * n.z + s * n.y, k.y * n.x + s * n.z, k.y * n.y + c, k.y * n.z - s * n.x,
                    k.z * n.x - s * n.y, k.z * n.y + s * n.x, k.z * n.z + c);
}
Matrix betweenOf(Matrix a, Matrix b, float s) {
    const float3x3 from = aboutOrigin(a), to = aboutOrigin(b);
    float3x3 now = from;
    const float volume = determinant(from), other = determinant(to);
    if (volume * other > 0) {
        now = from + (to - from) * s;
        // `to` times the inverse of `from`, each by its size: a turn, where it has grown alike all ways.
        const float3x3 inverse = transpose(float3x3(cross(from[1], from[2]), cross(from[2], from[0]), cross(from[0], from[1]))) / volume;
        const float3x3 way = mul(to, inverse) / pow(other / volume, 1.0 / 3.0);
        const float3 twice = float3(way[2][1] - way[1][2], way[0][2] - way[2][0], way[1][0] - way[0][1]);
        const float sine = length(twice) / 2, cosine = (way[0][0] + way[1][1] + way[2][2] - 1) / 2, angle = atan2(sine, cosine);
        if (sine > 1e-5 && cosine > -.95) {
            const float3 axis = twice / (2 * sine);
            now = mul(turnBy(axis, angle * s), from + (mul(turnBy(axis, -angle), to) - from) * s);
        }
        if (determinant(now) * volume <= 0) now = from;
    }
    Matrix o;
    for (uint r = 0; r < 3; ++r) {
        for (uint k = 0; k < 3; ++k) o[4 * r + k] = now[r][k];
        o[4 * r + 3] = a[4 * r + 3] + (b[4 * r + 3] - a[4 * r + 3]) * s;
    }
    return o;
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
    const uint64_t structure = gCopies.structures[of.what & 0xFFFFFFu];
    if (shown == of.child) {
        Matrix m;
        for (uint k = 0; k < 12; ++k) m[k] = asfloat(gCopies.rows[of.matrices + 12 * row + k]);
        if (of.other != of.matrices && gCopies.rows[of.otherWhich + row] == shown) {
            Matrix other;
            for (uint k = 0; k < 12; ++k) other[k] = asfloat(gCopies.rows[of.other + 12 * row + k]);
            m = betweenOf(m, other, of.gone);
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
