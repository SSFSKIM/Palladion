// The values of every row of tables, at every step of a frame's shutter (cpp/render/rows). Three passes over one buffer of
// 32-bit words, `values`: what is stored is mixed into it, formulas are worked out in it by kernels of their own
// (cpp/render/expr rows.h), and what was asked for is put together from it. A pass is one line of units, a workgroup of
// 64 rows each, that goes through its records one after another and through each one's steps.
static const uint kFold = 32768;  // workgroups along x; kernels.h's
static const uint kNone = 0xFFFFFFFFu, kNoNumber = 0x7FC00000u;

struct Pass {
    void* records;
    uint* values;
    uint* out;
    uint base, end;      // the units of this dispatch
    uint first, count;   // the records they lie in
};
[[vk::push_constant]] ConstantBuffer<Pass> gPass;

// ---- What is stored (eval/tables.h RowTable::value) ----------------------------------------------------------------

// A value at one step.
struct Mix {
    float* x;        // the sample at or before the moment, or the constants; none: the row's number
    float* y;        // the one after it, where the two are mixed
    float* xRate;    // the change per second at both, where there is one
    float* yRate;
    uint* xPlaces;   // where a row stands in each (RowTable::places); none: where it stands in the table
    uint* yPlaces;
    uint* numbers;   // the author's number of each row; none: the row
    float add0, add1, add2;  // what a place is counted from
    float share, seconds;
    uint first;      // its first unit
    uint rows, width, kind;
    uint at;         // its words in `values`
};
enum Kind : uint { Number, Place, Turn, Color, Light, Whole };  // package.fbs ColumnKind
static const uint kConstant = 8;  // in Mix::kind beside it: what is stored is one value for each row

uint found(uint* places, uint row) {
    if (places == nullptr) return row;
    const uint bits = places[2 * (row / 32)], before = places[2 * (row / 32) + 1], bit = row % 32;
    return (bits >> bit & 1u) != 0 ? before + countbits(bits & ((1u << bit) - 1u)) : kNone;
}
float4 at(float* from, uint row, uint width) {
    float4 v = 0;
    for (uint k = 0; k < width; ++k) v[k] = from[row * width + k];
    return v;
}
// Written out: a driver may fuse inside an intrinsic, which no mark forbids (gpu.h noContract).
float lengthOf(float4 v) { return sqrt(v.x * v.x + v.y * v.y + v.z * v.z + v.w * v.w); }
// (w, 0) q / 2: the change per second of the turn q that goes round at w.
float4 turning(float3 w, float4 q) {
    return float4(.5 * (w.x * q.w + w.y * q.z - w.z * q.y), .5 * (w.y * q.w + w.z * q.x - w.x * q.z),
                  .5 * (w.z * q.w + w.x * q.y - w.y * q.x), -.5 * (w.x * q.x + w.y * q.y + w.z * q.z));
}

[numthreads(64, 1, 1)]
void rowsMix(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint unit = gPass.base + group.y * kFold + group.x;
    if (unit >= gPass.end) return;
    Mix* records = (Mix*)gPass.records;
    uint r = gPass.first;
    for (uint n = gPass.count; n > 1;) {
        const uint half = n / 2;
        if (records[r + half].first <= unit) { r += half; n -= half; }
        else n = half;
    }
    const Mix m = records[r];
    const uint row = (unit - m.first) * 64 + thread.x;
    if (row >= m.rows) return;
    uint* to = gPass.values + (m.at + row * m.width);
    const uint here = found(m.xPlaces, row);
    if (here == kNone) {
        for (uint k = 0; k < m.width; ++k) to[k] = kNoNumber;
        return;
    }
    if (m.x == nullptr) {
        to[0] = asuint(float(m.numbers == nullptr ? row : m.numbers[row]));
        return;
    }
    const uint kind = m.kind & ~kConstant;
    float4 x = at(m.x, (m.kind & kConstant) != 0 ? row : here, m.width);  // a constant is there for every row
    const float4 given = x;
    const bool turn = kind == Kind::Turn;
    if (turn) x /= lengthOf(x);
    const uint after = m.y == nullptr ? kNone : found(m.yPlaces, row);
    if (after != kNone) {
        float4 y = at(m.y, after, m.width), from = 0, to4 = 0;
        const bool slopes = m.xRate != nullptr;
        if (slopes) from = at(m.xRate, here, turn ? 3 : m.width), to4 = at(m.yRate, after, turn ? 3 : m.width);
        // What stands still has one key all the way, so it has one value, to the last bit.
        if (!(all(asuint(given) == asuint(y)) && all(from == 0) && all(to4 == 0))) {
            const float w = m.share;
            if (turn) {
                y /= lengthOf(y);
                if (dot(x, y) < 0) y = -y;
                if (slopes) from = turning(from.xyz, x), to4 = turning(to4.xyz, y);
            }
            if (kind == Kind::Light && m.width == 4) {
                const float alpha = x.w + (y.w - x.w) * w;
                if (alpha != 0) x.xyz = (x.xyz * x.w + (y.xyz * y.w - x.xyz * x.w) * w) / alpha;
                x.w = alpha;
            } else if (slopes) {
                x += (y - x) * (w * w * (3 - 2 * w)) + w * (1 - w) * (from * (1 - w) - to4 * w) * m.seconds;
            } else {
                x += (y - x) * w;
            }
            if (turn) x /= lengthOf(x);
        }
    }
    x.xyz += float3(m.add0, m.add1, m.add2);
    for (uint k = 0; k < m.width; ++k) to[k] = asuint(x[k]);
}

// ---- What was asked for ----------------------------------------------------------------------------------------------

// Where copies stand: a matrix of 3 rows of 4 for each row, and which child it is, kNone for no copy.
struct Places {
    uint place, turn, size, shown, which, itself;  // words of step 0 in `values`, kNone for none; each has a step after another
    uint sizes;     // how wide `size` is
    uint children;
    uint rows, units;  // of a step
    uint matrices, whichs;  // words of step 0 in `out`
};

[numthreads(64, 1, 1)]
void rowsPlace(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint unit = gPass.base + group.y * kFold + group.x;
    if (unit >= gPass.end) return;
    const Places p = *(Places*)gPass.records;
    const uint step = unit / p.units, row = unit % p.units * 64 + thread.x;
    if (row >= p.rows) return;
    const uint at = step * p.rows + row;
    float* v = (float*)gPass.values;
    const float3 place = p.place == kNone ? 0 : float3(v[p.place + 3 * at], v[p.place + 3 * at + 1], v[p.place + 3 * at + 2]);
    const float4 q = p.turn == kNone ? float4(0, 0, 0, 1)
                                     : float4(v[p.turn + 4 * at], v[p.turn + 4 * at + 1], v[p.turn + 4 * at + 2], v[p.turn + 4 * at + 3]);
    float3 size = 1;
    if (p.size != kNone) size = p.sizes == 1 ? v[p.size + at] : float3(v[p.size + 3 * at], v[p.size + 3 * at + 1], v[p.size + 3 * at + 2]);
    const float4 rows[3] = {
        float4((1 - 2 * (q.y * q.y + q.z * q.z)) * size.x, 2 * (q.x * q.y - q.z * q.w) * size.y, 2 * (q.x * q.z + q.y * q.w) * size.z, place.x),
        float4(2 * (q.x * q.y + q.z * q.w) * size.x, (1 - 2 * (q.x * q.x + q.z * q.z)) * size.y, 2 * (q.y * q.z - q.x * q.w) * size.z, place.y),
        float4(2 * (q.x * q.z - q.y * q.w) * size.x, 2 * (q.y * q.z + q.x * q.w) * size.y, (1 - 2 * (q.x * q.x + q.y * q.y)) * size.z, place.z)};
    // By their bits: what is no number or endless, wherever it comes from, is no copy. So is what was not there.
    bool there = p.itself == kNone || (gPass.values[p.itself + at] & 0x7F800000u) != 0x7F800000u;
    for (uint k = 0; k < 3; ++k) there = there && all((asuint(rows[k]) & 0x7F800000u) != 0x7F800000u);
    if (p.shown != kNone) {
        const uint shown = gPass.values[p.shown + at];
        there = there && (shown & 0x7F800000u) != 0x7F800000u && (shown & 0x7FFFFFFFu) != 0;
    }
    uint which = 0;
    if (p.which != kNone) {
        const uint bits = gPass.values[p.which + at];
        const float near = floor(asfloat(bits) + .5);
        const bool one = (bits & 0x7F800000u) != 0x7F800000u && near >= 0 && near < float(p.children);
        which = one ? uint(near) : kNone;
    }
    for (uint k = 0; k < 3; ++k)
        for (uint j = 0; j < 4; ++j) gPass.out[p.matrices + 12 * at + 4 * k + j] = there ? asuint(rows[k][j]) : 0;
    gPass.out[p.whichs + at] = there ? which : kNone;
}

// A value that is kept as it is.
struct Keep {
    uint first;  // its first unit
    uint from, to, words;
};
[numthreads(64, 1, 1)]
void rowsKeep(uint3 group : SV_GroupID, uint3 thread : SV_GroupThreadID) {
    const uint unit = gPass.base + group.y * kFold + group.x;
    if (unit >= gPass.end) return;
    Keep* records = (Keep*)gPass.records;
    uint r = gPass.first;
    for (uint n = gPass.count; n > 1;) {
        const uint half = n / 2;
        if (records[r + half].first <= unit) { r += half; n -= half; }
        else n = half;
    }
    const Keep k = records[r];
    const uint word = (unit - k.first) * 64 + thread.x;
    if (word < k.words) gPass.out[k.to + word] = gPass.values[k.from + word];
}
