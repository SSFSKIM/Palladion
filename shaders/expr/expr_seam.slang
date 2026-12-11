// The expression pre-pass's seam (abi.h, "A range that closes on itself"), in a module of its own so that the
// interpreter's passes and the emitted kernels stay what they are without it:
//  * exprSeamDecide, a second dispatch of the fix-up pass: one thread for each pair of end samples decides it, and
//    each workgroup writes its pairs' bits, combined, to its own seam word.
//  * exprSeamCopy, a second dispatch of the flags pass: where a range closed, its last column's (row's) positions are
//    written with its first's.
// Both run over gridV + gridU threads per step (u pairs, then v pairs) and are recorded only for a grid surface with
// the weld on. The ParameterBlock is the pre-pass ABI's, the same as expr_interp.slang's.

struct ExprParams {
    StructuredBuffer<uint> job;
    StructuredBuffer<float> leaves;
    StructuredBuffer<uint> aux;
    StructuredBuffer<float> uv;
    RWStructuredBuffer<uint> outw;
};
ParameterBlock<ExprParams> gExpr;

// abi.h
static const uint kJobCount = 0, kJobGridU = 2, kJobGridV = 3, kJobOutA = 10, kJobOutF = 12, kJobOutS = 14;
static const uint kFlagPosition = 4;
static const uint kGroup = 64;  // abi.h kGroupSize: threads per workgroup, and pairs per seam word

bool finite_(float x) { return !isnan(x) && !isinf(x); }
float3 positionAt(uint a, uint j) {
    uint o = a + 6u * j;
    return float3(asfloat(gExpr.outw[o]), asfloat(gExpr.outw[o + 1u]), asfloat(gExpr.outw[o + 2u]));
}

// The bound: a pair of end samples coincides when
// |a_k - b_k| <= kSeamCell (n - 1) c + kSeamMag max(|a_k|, |b_k|) for each coordinate k. Derivation: the end of a
// closed range is its start plus a period only up to the f32 rounding of the end parameter as the expression carries
// it, half an ulp of f32(2 pi) at unit scale, which is 2^-25 of the closing curve's length, about (n - 1) c; and up to
// f32 rounding of coordinates of the pair's magnitude, a few ulp. Measured at K8.s on Vulkan (L4), both evaluators:
// closed seams at about 2^-11 of the bound at unit scale, and at 1/4 of it for a range starting at 1000 rad; on Metal
// they were bit-equal already.
static const float kSeamCell = 1.0 / 16384.0;  // 2^-14
static const float kSeamMag = 1.0 / 262144.0;  // 2^-18: 32 to 64 ulp of the magnitude
static const uint kSeamOpenU = 1u, kSeamOpenV = 2u, kSeamExtentU = 4u, kSeamExtentV = 8u;  // the seam word's bits

float maxAbs3(float3 d) { return max(abs(d.x), max(abs(d.y), abs(d.z))); }
bool posFlag(uint f, uint j) { return (gExpr.outw[f + j] & kFlagPosition) != 0u; }

// One pair of end samples of the range along u (alongU) or v: the open bit when the pair does not coincide within the
// bound, the extent bit when the range has a cell of non-zero length beside it.
uint seamPair(uint a, uint f, uint gu, uint gv, bool alongU, uint k) {
    uint n = alongU ? gu : gv, m = alongU ? gv : gu, st = alongU ? 1u : gu;
    uint openBit = alongU ? kSeamOpenU : kSeamOpenV, extentBit = alongU ? kSeamExtentU : kSeamExtentV;
    uint j0 = alongU ? k * gu : k, jl = j0 + (n - 1u) * st;
    float cell = 0.0;
    for (int d = -1; d <= 1; ++d) {
        int kk = int(k) + d;
        if (kk < 0 || kk >= int(m)) continue;
        uint q0 = alongU ? uint(kk) * gu : uint(kk), ql = q0 + (n - 1u) * st;
        if (!posFlag(f, q0) && !posFlag(f, q0 + st)) cell = max(cell, maxAbs3(positionAt(a, q0 + st) - positionAt(a, q0)));
        if (!posFlag(f, ql) && !posFlag(f, ql - st)) cell = max(cell, maxAbs3(positionAt(a, ql) - positionAt(a, ql - st)));
    }
    if (!finite_(cell)) return openBit;
    uint bits = 0.0 < cell ? extentBit : 0u;
    bool p0 = posFlag(f, j0), pl = posFlag(f, jl);
    if (p0 || pl) return (p0 && pl) ? bits : bits | openBit;
    float3 A = positionAt(a, j0), B = positionAt(a, jl);
    // Per coordinate: a large coordinate's rounding allowance excuses a gap in that coordinate only.
    float3 bound = kSeamCell * float(n - 1u) * cell + kSeamMag * max(abs(A), abs(B));
    bool3 near = abs(B - A) <= bound;
    return (near.x && near.y && near.z) ? bits : bits | openBit;
}

groupshared uint gPart[kGroup];

// The decision. Thread i of a step decides u pair i (row i) for i < gridV and v pair i - gridV (column i - gridV) for
// i < gridV + gridU; the rest of the last workgroup contribute nothing. Each workgroup ORs its threads' bits through
// group memory and its thread 0 writes the result, zero included, to the workgroup's seam word, so every seam word is
// written by exactly one thread in every recording. Reads: positions (P of A) and flag words (F) of the end columns
// (rows) and the ones beside them, which the evaluation pass wrote and nothing in the fix-up pass writes (its main
// dispatch writes normals, the N words of A, and the index stream I). Writes: the step's seam words only.
[shader("compute")]
[numthreads(64, 1, 1)]
void exprSeamDecide(uint3 gid : SV_DispatchThreadID, uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    uint i = gid.x, step = gid.y;
    uint count = gExpr.job[kJobCount];
    uint gu = max(gExpr.job[kJobGridU], 1u), gv = gExpr.job[kJobGridV];
    uint a = gExpr.job[kJobOutA] + step * count * 6u;
    uint f = gExpr.job[kJobOutF] + step * count;
    uint bits = 0u;
    if (i < gv) {
        if (gu >= 3u) bits = seamPair(a, f, gu, gv, true, i);
    } else if (i < gv + gu) {
        if (gv >= 3u) bits = seamPair(a, f, gu, gv, false, i - gv);
    }
    gPart[lt.x] = bits;
    GroupMemoryBarrierWithGroupSync();  // every thread of the workgroup reaches it: no thread returns above
    if (lt.x != 0u) return;
    uint word = 0u;
    for (uint t = 0u; t < kGroup; ++t) word |= gPart[t];
    uint words = (gv + gu + kGroup - 1u) / kGroup;
    gExpr.outw[gExpr.job[kJobOutS] + step * words + grp.x] = word;
}

// The copy. Thread y < gridV writes sample (gridU - 1, y) from (0, y) where u closes; thread gridV + x writes
// (x, gridV - 1) from (x, 0) where v closes; the corner's writer is the last column's thread where u closes (from
// (0, 0) when v closes too), the last row's where v alone does, so each destination has one writer and no source is a
// destination. The copy is unconditional: a position-flagged destination takes its source's bits too (within a closed
// range a pair is flagged on both sides or on neither, and neither side is drawn). Reads: the step's seam words, written
// in the fix-up pass, and the first column's (row's) positions. Writes: the last column's (row's) positions, the P
// words of A, which the flags pass's main dispatch neither reads nor writes (it reads the flag words and the N words of
// A and writes the flag words).
[shader("compute")]
[numthreads(64, 1, 1)]
void exprSeamCopy(uint3 gid : SV_DispatchThreadID) {
    uint i = gid.x, step = gid.y;
    uint gu = max(gExpr.job[kJobGridU], 1u), gv = gExpr.job[kJobGridV];
    if (i >= gv + gu) return;
    uint words = (gv + gu + kGroup - 1u) / kGroup;
    uint sw = gExpr.job[kJobOutS] + step * words;
    uint sb = 0u;
    for (uint w = 0u; w < words; ++w) sb |= gExpr.outw[sw + w];
    bool cu = gu >= 3u && (sb & kSeamOpenU) == 0u && (sb & kSeamExtentU) != 0u;
    bool cv = gv >= 3u && (sb & kSeamOpenV) == 0u && (sb & kSeamExtentV) != 0u;
    uint dst, src;
    if (i < gv) {  // u: row y = i
        if (!cu) return;
        dst = i * gu + gu - 1u;
        src = (cv && i + 1u == gv) ? 0u : i * gu;
    } else {  // v: column x = i - gridV; the corner is the u thread's when u closes
        uint x = i - gv;
        if (!cv || (cu && x + 1u == gu)) return;
        dst = (gv - 1u) * gu + x;
        src = x;
    }
    uint a = gExpr.job[kJobOutA] + step * gExpr.job[kJobCount] * 6u;
    gExpr.outw[a + 6u * dst + 0u] = gExpr.outw[a + 6u * src + 0u];
    gExpr.outw[a + 6u * dst + 1u] = gExpr.outw[a + 6u * src + 1u];
    gExpr.outw[a + 6u * dst + 2u] = gExpr.outw[a + 6u * src + 2u];
}
