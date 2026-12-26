// The passes round the evaluation of a surface that is cut by the picture (cpp/render/patches/grid.h says how; the streams'
// layout is cpp/render/exprnodes' layout.h). Before it, exprPlacePatches says where each sample stands: the shares of the
// range, and u and v for the evaluators, which take them as explicit points (abi.h, kModePoints). After it, exprFixupPatches
// writes the fallback normals and the index stream, and exprFlagsPatches marks what stayed undetermined and closes the range's seam.
//
// A dispatch is a chunk of workgroups over the records of frame_data.h, as in bind.py's module, one record for each surface
// and step.

struct Chunk {
    uint* job;      // the records; the words of the patches lie behind them
    float* leaves;
    uint* aux;
    float* uv;      // u and v of every sample
    uint* outw;
    uint64_t textures;  // read by the evaluators alone
    uint unitBase;  // the dispatch's first unit
    uint unitEnd;   // one past its last
    uint first;     // the first of the records that they belong to
    uint count;
};
[[vk::push_constant]] ConstantBuffer<Chunk> gPush;

// kernels.h kFold; frame_data.h Record, in words.
static const uint kFold = 32768u, kRecord = 24, kUv = 18, kFirst = 19, kMain = 21, kPatches = 23;
// abi.h's job.
static const uint kJobCount = 0, kJobU0 = 4, kJobU1 = 5, kJobV0 = 6, kJobV1 = 7, kJobOutA = 10, kJobOutF = 12, kJobOutI = 13, kJobPlaces = 15;
static const uint kFlagNormalFallback = 1, kFlagPosition = 4, kFlagNormalUndetermined = 8;
// kJobPlaces: whether the record's surface has shares, and whether it is the one that says u and v for all of its steps.
static const uint kShares = 1u, kValues = 2u;

struct Unit {
    bool live;
    uint group;
    uint* record;
};
Unit unitOf(uint3 grp, uint axis) {
    Unit u = {};
    const uint id = gPush.unitBase + grp.y * kFold + grp.x;
    u.live = id < gPush.unitEnd;
    if (!u.live) return u;
    uint at = gPush.first;
    for (uint n = gPush.count; n > 1u;) {
        const uint step = n / 2u;
        if (gPush.job[(at + step) * kRecord + kFirst + axis] <= id) at += step, n -= step;
        else n = step;
    }
    u.record = gPush.job + at * kRecord;
    u.group = id - u.record[kFirst + axis];
    return u;
}

// ---- What scene::Patches' words say (grid.cpp, packed)

static const uint kTop = 20u, kUnit = 24u, kSide = 17u, kPoints = kSide * kSide, kCells = 16u * 16u;
static const uint kHead = 10u;
static const float kMargin = 1e-3;
float power(uint n) { return asfloat((127u - n) << 23); }  // 2^-n, exactly
struct Grid {
    uint* words;
    property uint count { get { return words[0]; } }
    property uint2 bases { get { return uint2(words[1], words[2]); } }
    property bool2 closed { get { return bool2((words[3] & 1u) != 0u, (words[3] & 2u) != 0u); } }
    // L at a place.
    float level(uint2 at) {
        const uint shift = words[4], across = words[5];
        const uint2 most = (bases << (kUnit - shift)) - 1u, tile = min(at >> shift, most);
        uint t = words[6] + 5u * (tile.y * across + tile.x), side = shift;
        at -= tile << shift;
        float sum = 0.0, rest = 1.0;
        for (;;) {
            const float2 f = float2(at) * power(side);
            const float2 a = pointAt(t), b = pointAt(t + 1u), c = pointAt(t + 2u), d = pointAt(t + 3u);
            const float2 low = a + (b - a) * f.x, high = c + (d - c) * f.x, here = low + (high - low) * f.y;
            const uint parts = words[t + 4u];
            const float more = parts != 0u ? clamp(here.y, 0.0, 1.0) : 0.0;
            if (more < 1.0) sum += rest * (1.0 - more) * here.x;
            rest *= more;
            if (!(rest > 0.0)) return sum;
            --side;
            const uint2 part = min(at >> side, 1u);  // the far edge belongs to the last one
            t = parts + 5u * (2u * part.y + part.x), at -= part << side;
        }
    }
    float2 pointAt(uint corner) {
        const uint at = words[corner];
        return float2(asfloat(words[at]), asfloat(words[at + 1u]));
    }
    // An end that is the other one again has that one's level.
    uint2 held(uint2 at) {
        const uint2 end = bases << kUnit;
        return uint2(closed.x && at.x == end.x ? 0u : at.x, closed.y && at.y == end.y ? 0u : at.y);
    }
    // Where a point stands, in shares of the range: grid.cpp's slide().
    float2 slide(uint2 at) {
        const float2 by = power(kUnit) / float2(bases);
        float part = 1.0;
        float2 share = float2(at) * by;
        for (;;) {
            const uint both = at.x | at.y;
            const uint bit = both == 0u ? kUnit : min(uint(firstbitlow(both)), kUnit);
            const int own = int(kTop) - int(bit);
            if (own <= 0) return share;
            const float w = clamp(float(own) - (level(held(at)) - kMargin), 0.0, 1.0);
            if (!(w > 0.0)) return share;
            const uint2 to = at & ~(1u << bit);
            const float2 there = float2(to) * by;
            if (part == 1.0 && w == 1.0) share = there;
            else part *= w, share += part * (there - float2(at) * by);
            at = to;
        }
    }
};
// Which patch a sample is of, and which of its points; of those behind the patches', one of an edge whose places the other
// end has.
struct Sample {
    uint patch;
    uint2 at;
    bool other;
    uint way;    // of another's: the end of u, or of v
};
Sample sampleOf(Grid g, uint i) {
    Sample s = {};
    const uint own = g.count * kPoints;
    s.other = i >= own;
    if (!s.other) {
        s.patch = i / kPoints;
        const uint r = i % kPoints;
        s.at = uint2(r % kSide, r / kSide);
        return s;
    }
    const uint j = i - own, edge = g.words[g.words[9] + j / kSide], along = j % kSide;
    s.patch = edge >> 1, s.way = edge & 1u;
    s.at = s.way == 0u ? uint2(16u, along) : uint2(along, 16u);
    return s;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void exprPlacePatches(uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    const Unit u = unitOf(grp, 0u);
    if (!u.live) return;
    const uint i = u.group * 64u + lt.x, count = u.record[kJobCount], what = u.record[kJobPlaces];
    if (i >= count || what == 0u) return;
    const Grid g = { gPush.job + u.record[kPatches] };
    const Sample s = sampleOf(g, i);
    uint* patch = g.words + kHead + 3u * s.patch;
    const uint2 at = (uint2(patch[1], patch[2]) * 16u + s.at) << (kUnit - 4u - patch[0]);
    float2 share = g.slide(at);
    if ((what & kShares) != 0u) {
        uint* to = gPush.outw + u.record[kJobOutA] + 6u * count + 2u * i;
        to[0] = asuint(share.x), to[1] = asuint(share.y);
    }
    if ((what & kValues) == 0u) return;
    if (s.other) {
        const uint2 end = g.bases << kUnit;
        if (g.closed.x && at.x == end.x) share.x = 0.0;
        if (g.closed.y && at.y == end.y) share.y = 0.0;
    }
    const float2 from = float2(asfloat(u.record[kJobU0]), asfloat(u.record[kJobV0])), to = float2(asfloat(u.record[kJobU1]), asfloat(u.record[kJobV1]));
    // Not a rounding past the end: a formula need not be good there.
    const float2 value = clamp(from + (to - from) * share, min(from, to), max(from, to));
    float* uv = gPush.uv + u.record[kUv] + 2u * i;
    uv[0] = value.x, uv[1] = value.y;
}

float3 positionAt(uint a, uint i) { return float3(asfloat(gPush.outw[a + 6u * i]), asfloat(gPush.outw[a + 6u * i + 1u]), asfloat(gPush.outw[a + 6u * i + 2u])); }
float2 shareAt(Unit u, uint i) {
    uint* at = gPush.outw + u.record[kJobOutA] + 6u * u.record[kJobCount] + 2u * i;
    return float2(asfloat(at[0]), asfloat(at[1]));
}
bool finite(float x) { return !isnan(x) && !isinf(x); }
// Whether a patch's point lies on a side of it that is an end of the range and hardly longer than a point, beside the patch: 1
// where that side goes along u, 2 along v, and 0.
uint atPole(uint a, uint first, uint2 at, float2 share) {
    const float3 P = positionAt(a, first + at.y * kSide + at.x);
    const float2 past = length2(positionAt(a, first + at.y * kSide + (at.x < 8u ? 16u : 0u)) - P, positionAt(a, first + (at.y < 8u ? 16u : 0u) * kSide + at.x) - P);
    if ((share.y == 0.0 || share.y == 1.0) && past.x < 1e-3 * past.y) return 1u;
    return (share.x == 0.0 || share.x == 1.0) && past.y < 1e-3 * past.x ? 2u : 0u;
}
// The normal of the patch's cells round a pole, times their size: of all of them, since the side's points are one. A cell alone may
// be a sliver whose points have slid together. So may a whole row, which then lies at the pole itself: the first counts that doesn't.
float3 roundPole(Unit u, uint first, uint2 at, bool along_u) {
    const uint a = u.record[kJobOutA], f = u.record[kJobOutF], step = along_u ? 1u : kSide, over = along_u ? kSide : 1u;
    const bool end = (along_u ? at.y : at.x) >= 8u;
    const float2 here = shareAt(u, first + (end ? 16u * over : 0u)), past = shareAt(u, first + (end ? 0u : 16u * over));
    const float whole = along_u ? abs(past.y - here.y) : abs(past.x - here.x);
    uint row = 1u;
    for (; row < 16u; row *= 2u) {
        const float2 there = shareAt(u, first + (end ? 16u - row : row) * over);
        if ((along_u ? abs(there.y - here.y) : abs(there.x - here.x)) * 32.0 >= whole) break;
    }
    const float3 P = positionAt(a, first + at.y * kSide + at.x);
    const uint line = first + (end ? 16u - row : row) * over;
    float3 sum = 0.0;
    for (uint k = 0u; k < 16u; ++k) {
        const uint p = line + k * step, q = p + step;
        if (((gPush.outw[f + p] | gPush.outw[f + q]) & kFlagPosition) == 0u) sum += cross(positionAt(a, p) - P, positionAt(a, q) - P);
    }
    return end == along_u ? sum : -sum;
}
float2 length2(float3 a, float3 b) { return float2(length(a), length(b)); }

// As expr_interp.slang's exprFixup, each patch a grid of its own: a normal that the formula has none for is the mesh's round
// the point. So is one at a pole, an end of the range that is all one point: where that lies at pi, one of the slopes is a
// rounding of nought, and the normal by it lies anywhere. And a triangle with a point that has no place is written as one point.
[shader("compute")]
[numthreads(64, 1, 1)]
void exprFixupPatches(uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    const Unit u = unitOf(grp, 1u);
    if (!u.live) return;
    const uint i = u.group * 64u + lt.x, count = u.record[kJobCount];
    if (i >= count) return;
    const Grid g = { gPush.job + u.record[kPatches] };
    const uint a = u.record[kJobOutA], f = u.record[kJobOutF];
    uint* out_ = gPush.outw;
    const uint flags = out_[f + i];
    const bool flipped = (asfloat(u.record[kJobU1]) < asfloat(u.record[kJobU0])) != (asfloat(u.record[kJobV1]) < asfloat(u.record[kJobV0]));
    const Sample s = sampleOf(g, i);
    const uint first = s.patch * kPoints;
    const bool fallback = (flags & kFlagNormalFallback) != 0u;
    const float2 share = shareAt(u, i);
    const uint pole = s.other ? 0u : atPole(a, first, s.at, share);
    if (!s.other && (fallback || pole != 0u)) {
        const float3 P = positionAt(a, i);
        float3 sum = pole != 0u ? roundPole(u, first, s.at, pole == 1u) : float3(0.0);
        // The eight beside it in the patch, counter-clockwise.
        static const int2 kRing[8] = { int2(1, 0), int2(1, 1), int2(0, 1), int2(-1, 1), int2(-1, 0), int2(-1, -1), int2(0, -1), int2(1, -1) };
        for (uint k = 0u; k < 8u && pole == 0u; ++k) {
            const int2 p = int2(s.at) + kRing[k], q = int2(s.at) + kRing[(k + 1u) & 7u];
            if (any(p < 0) || any(q < 0) || any(p >= int(kSide)) || any(q >= int(kSide))) continue;
            const uint jp = first + uint(p.y) * kSide + uint(p.x), jq = first + uint(q.y) * kSide + uint(q.x);
            if (((out_[f + jp] | out_[f + jq]) & kFlagPosition) != 0u) continue;
            sum += cross(positionAt(a, jp) - P, positionAt(a, jq) - P);
        }
        if (flipped) sum = -sum;
        const float m = max(abs(sum.x), max(abs(sum.y), abs(sum.z)));
        const bool ok = (flags & kFlagPosition) == 0u && finite(sum.x) && finite(sum.y) && finite(sum.z) && 0.0 < m;
        float3 n = sum / (ok ? m : 1.0);
        n = ok ? n / sqrt(dot(n, n)) : float3(0.0);  // zero: undetermined
        if (fallback || ok) out_[a + 6u * i + 3u] = asuint(n.x), out_[a + 6u * i + 4u] = asuint(n.y), out_[a + 6u * i + 5u] = asuint(n.z);
    }
    if (s.other || any(s.at >= 16u)) return;
    const uint i00 = i, i10 = i + 1u, i01 = i + kSide, i11 = i + kSide + 1u;
    const bool p00 = (flags & kFlagPosition) != 0u, p10 = (out_[f + i10] & kFlagPosition) != 0u;
    const bool p01 = (out_[f + i01] & kFlagPosition) != 0u, p11 = (out_[f + i11] & kFlagPosition) != 0u;
    const bool drop0 = p00 || p10 || p11, drop1 = p00 || p11 || p01;
    // Where the levels change quickly a sliver may turn over in u and v as its points slide: it is wound by what it is, or it
    // would be seen from behind and shaded so.
    const float2 p = shareAt(u, i00), q = shareAt(u, i11) - p, r = shareAt(u, i10) - p, t = shareAt(u, i01) - p;
    const bool turn0 = (r.x * q.y - r.y * q.x < 0.0) != flipped, turn1 = (q.x * t.y - q.y * t.x < 0.0) != flipped;
    uint* to = out_ + u.record[kJobOutI] + 6u * (s.patch * kCells + s.at.y * 16u + s.at.x);
    to[0] = i00, to[1] = drop0 ? i00 : turn0 ? i11 : i10, to[2] = drop0 ? i00 : turn0 ? i10 : i11;
    to[3] = i00, to[4] = drop1 ? i00 : turn1 ? i01 : i11, to[5] = drop1 ? i00 : turn1 ? i11 : i01;
}

// Each sample's own flags; and where a range closes, the position by the other end's u or v, which the samples there have, is
// given to the edge at this end. The edge keeps its normals: a crease where a range closes shades as one.
[shader("compute")]
[numthreads(64, 1, 1)]
void exprFlagsPatches(uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    const Unit u = unitOf(grp, 1u);
    if (!u.live) return;
    const uint i = u.group * 64u + lt.x, count = u.record[kJobCount];
    if (i >= count) return;
    const uint a = u.record[kJobOutA], o = a + 6u * i, f = u.record[kJobOutF] + i;
    uint* out_ = gPush.outw;
    uint flags = out_[f];
    if ((flags & kFlagNormalFallback) != 0u && (out_[o + 3u] | out_[o + 4u] | out_[o + 5u]) == 0u) flags |= kFlagNormalUndetermined;
    out_[f] = flags;
    const Grid g = { gPush.job + u.record[kPatches] };
    const Sample s = sampleOf(g, i);
    // A number that a colour follows has no shares: at a range's two ends it is what the formula says there.
    if (!s.other || (flags & kFlagPosition) != 0u || u.record[kJobPlaces] == 0u) return;
    // The corner of both ends is the first edge's.
    uint* patch = g.words + kHead + 3u * s.patch;
    if (s.way == 1u && s.at.x == 16u && g.closed.x && patch[1] + 1u == g.bases.x << patch[0]) return;
    const uint to = a + 6u * (s.patch * kPoints + s.at.y * kSide + s.at.x);
    out_[to] = out_[o], out_[to + 1u] = out_[o + 1u], out_[to + 2u] = out_[o + 2u];
}
