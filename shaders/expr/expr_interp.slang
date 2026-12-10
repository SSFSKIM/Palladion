// The expression pre-pass's hand-written shaders (C1 FD11, contract Y7):
//  * exprInterpret: the fixed interpreter over an expression tape (cpp/render/expr/.../tape.h), used under `tape`
//    presets. Its rules are the operation table's derivative rules in f32, as the emitted kernels'
//    (cpp/render/expr/src/codegen.cpp) and the CPU model's (tape_cpu.cpp).
//  * exprFixup: after either evaluator, the fallback normals of flagged samples and the index stream.
//  * exprFlags: the undetermined normals' flag, and the seam: a range that closes on itself gets equal position bits.
// The ParameterBlock below is the pre-pass ABI (abi.h): its layout is the one bind-group layout of both
// evaluators, and every payload is an array of 4-byte scalars.

struct ExprParams {
    StructuredBuffer<uint> job;
    StructuredBuffer<float> leaves;
    StructuredBuffer<uint> aux;
    StructuredBuffer<float> uv;
    RWStructuredBuffer<uint> outw;
};
ParameterBlock<ExprParams> gExpr;

static const uint kRegs = 64;     // kTapeRegisters
static const uint kCounters = 8;  // kTapeCounters

// abi.h
static const uint kJobCount = 0, kJobMode = 1, kJobGridU = 2, kJobGridV = 3, kJobU0 = 4, kJobU1 = 5, kJobV0 = 6,
                  kJobV1 = 7, kJobSurface = 8, kJobLeafStride = 9, kJobOutA = 10, kJobOutB = 11, kJobOutF = 12,
                  kJobOutI = 13, kJobNoSeam = 14;
static const uint kNoRegion = 0xFFFFFFFFu;
static const uint kFlagNormalFallback = 1, kFlagDerivative = 2, kFlagPosition = 4, kFlagNormalUndetermined = 8;

// lowering.h TapeOp and ExprOp ids
static const uint OpConst = 0, OpLeaf = 1, OpParam = 3, OpAdd = 4, OpSub = 5, OpMul = 6, OpDiv = 7, OpNeg = 8,
                  OpPow = 9, OpSin = 10, OpCos = 11, OpTan = 12, OpAsin = 13, OpAcos = 14, OpAtan = 15, OpAtan2 = 16,
                  OpSinh = 17, OpCosh = 18, OpTanh = 19, OpExp = 20, OpLog = 21, OpSqrt = 22, OpAbs = 23,
                  OpFloor = 24, OpCeil = 25, OpMin = 26, OpMax = 27, OpLt = 28, OpLe = 29, OpEq = 30, OpNot = 31,
                  OpAnd = 32, OpOr = 33, OpSelect = 34, OpLoopIndex = 35, OpLoopBegin = 37, OpMod = 40, OpMov = 60,
                  OpLoopEnd = 61, OpOut = 62;

float jobf(uint w) { return asfloat(gExpr.job[w]); }
bool signbit_(float x) { return (asuint(x) >> 31) != 0; }
bool finite_(float x) { return !isnan(x) && !isinf(x); }
// A zero tangent stays zero even where the factor is infinite.
float tm(float f, float t) { return t == 0.0 ? 0.0 : f * t; }
float tq(float num, float d) { return num == 0.0 ? 0.0 : num / d; }

static const float kNaN = asfloat(0x7fc00000u), kInf = asfloat(0x7f800000u), kPi = 3.14159265358979;

// C's pow, case by case (codegen.cpp's pow_value is the same): the sign of a negative base
// by the exponent's parity, zero and infinite bases, NaN operands.
float powValue(float a, float b) {
    bool integer = floor(b) == b;
    bool odd = integer && abs(b) < 16777216.0 && floor(b * 0.5) != b * 0.5;
    float p = isinf(a) ? (b < 0.0 ? 0.0 : kInf) : pow(abs(a), b);
    float r = a < 0.0 ? ((integer || isinf(a)) ? (odd ? -p : p) : kNaN) : p;
    if (a == 0.0) {
        float z = 0.0 < b ? 0.0 : (b < 0.0 ? kInf : 1.0);
        r = (signbit_(a) && odd) ? -z : z;
    }
    r = (isnan(a) || isnan(b)) ? kNaN : r;
    return (b == 0.0 || a == 1.0 || (a == -1.0 && isinf(b))) ? 1.0 : r;
}

// C's atan2 on the signed axes and with both arguments infinite, where backends differ; elsewhere the intrinsic.
float atan2Value(float y, float x) {
    if (isnan(y) || isnan(x)) return kNaN;
    float sy = signbit_(y) ? -1.0 : 1.0;
    if (isinf(y) && isinf(x)) return sy * (x > 0.0 ? 0.25 * kPi : 0.75 * kPi);
    if (x == 0.0) return y == 0.0 ? sy * (signbit_(x) ? kPi : 0.0) : sy * (0.5 * kPi);
    if (y == 0.0) return x > 0.0 ? y : sy * kPi;
    return atan2(y, x);
}

// a mod b with the operation table's sign rule (codegen.cpp's mod_value is the same): the quotient's floor, the
// remainder from it, b added where the remainder's sign is not b's, a zero given b's sign. `k`: the quotient of the
// side taken.
float modValue(float a, float b, out float k) {
    float q = floor(a / b);
    float p = isinf(b) ? (isinf(a) ? kNaN : a) : a - b * q;
    bool step = p != 0.0 && ((p < 0.0) != (b < 0.0));
    k = step ? q - 1.0 : q;
    float r = step ? p + b : p;
    return r == 0.0 ? (signbit_(b) ? -0.0 : 0.0) : r;
}

// tanh saturated where f32's tanh is 1 (|x| >= 10), so a backend's overflowing form
// cannot make it NaN; a signed zero and NaN pass through.
float tanhValue(float x) { return (isnan(x) || x == 0.0) ? x : tanh(clamp(x, -10.0, 10.0)); }

struct Sample {
    float u, v;
    uint leafBase;
};

Sample sampleOf(uint i, uint step) {
    Sample s;
    uint mode = gExpr.job[kJobMode];
    uint gu = max(gExpr.job[kJobGridU], 1u), gv = gExpr.job[kJobGridV];
    uint x = i % gu, y = i / gu;
    float fu = float(x) / float(gu < 2u ? 1u : gu - 1u);
    float fv = float(y) / float(gv < 2u ? 1u : gv - 1u);
    float u0 = jobf(kJobU0), v0 = jobf(kJobV0);
    if (mode == 0u) {
        s.u = gExpr.uv[2u * i];
        s.v = gExpr.uv[2u * i + 1u];
    } else {
        s.u = u0 + (jobf(kJobU1) - u0) * fu;
        s.v = v0 + (jobf(kJobV1) - v0) * fv;
    }
    s.leafBase = step * gExpr.job[kJobLeafStride];
    return s;
}

// Writes position, derivatives, normal and flags, replacing what is not finite (abi.h).
void writeSample(uint i, uint step, float3 P, float3 Pu, float3 Pv) {
    uint count = gExpr.job[kJobCount];
    bool surface = gExpr.job[kJobSurface] != 0u;
    float3 cr = float3(Pu.y * Pv.z - Pu.z * Pv.y, Pu.z * Pv.x - Pu.x * Pv.z, Pu.x * Pv.y - Pu.y * Pv.x);
    float3 dir = surface ? cr : Pu;
    float m = max(abs(dir.x), max(abs(dir.y), abs(dir.z)));
    bool okN = finite_(dir.x) && finite_(dir.y) && finite_(dir.z) && 0.0 < m;
    float3 n = dir / (okN ? m : 1.0);
    float len = sqrt(n.x * n.x + (n.y * n.y + n.z * n.z));
    n = okN ? n / len : float3(0.0);
    bool okP = finite_(P.x) && finite_(P.y) && finite_(P.z);
    bool okD = finite_(Pu.x) && finite_(Pu.y) && finite_(Pu.z) && finite_(Pv.x) && finite_(Pv.y) && finite_(Pv.z);
    uint flags = (okN ? 0u : kFlagNormalFallback) + ((okD ? 0u : kFlagDerivative) + (okP ? 0u : kFlagPosition));
    uint a = gExpr.job[kJobOutA] + step * count * 6u + 6u * i;
    uint bRegion = gExpr.job[kJobOutB];
    uint b = bRegion + step * count * 6u + 6u * i;
    gExpr.outw[a + 0u] = asuint(finite_(P.x) ? P.x : 0.0);
    gExpr.outw[a + 1u] = asuint(finite_(P.y) ? P.y : 0.0);
    gExpr.outw[a + 2u] = asuint(finite_(P.z) ? P.z : 0.0);
    gExpr.outw[a + 3u] = asuint(n.x);
    gExpr.outw[a + 4u] = asuint(n.y);
    gExpr.outw[a + 5u] = asuint(n.z);
    if (bRegion != kNoRegion) {
        gExpr.outw[b + 0u] = asuint(finite_(Pu.x) ? Pu.x : 0.0);
        gExpr.outw[b + 1u] = asuint(finite_(Pu.y) ? Pu.y : 0.0);
        gExpr.outw[b + 2u] = asuint(finite_(Pu.z) ? Pu.z : 0.0);
        gExpr.outw[b + 3u] = asuint(finite_(Pv.x) ? Pv.x : 0.0);
        gExpr.outw[b + 4u] = asuint(finite_(Pv.y) ? Pv.y : 0.0);
        gExpr.outw[b + 5u] = asuint(finite_(Pv.z) ? Pv.z : 0.0);
    }
    gExpr.outw[gExpr.job[kJobOutF] + step * count + i] = flags;
}

[shader("compute")]
[numthreads(64, 1, 1)]
void exprInterpret(uint3 gid : SV_DispatchThreadID) {
    uint i = gid.x, step = gid.y;
    if (i >= gExpr.job[kJobCount]) return;
    Sample sm = sampleOf(i, step);
    // Not zeroed: a tape writes every register (all three channels) before it reads it, and
    // zeroing 3 x kRegs floats per thread cost more than the evaluation itself (a pass over
    // 768 bytes of thread memory per sample).
    float rv[kRegs], ra[kRegs], rb[kRegs];
    uint counter[kCounters];
    float3 P = float3(0.0), Pu = float3(0.0), Pv = float3(0.0);
    uint n = gExpr.aux[0];
    uint pc = 1u;
    while (pc <= n) {
        uint w0 = gExpr.aux[4u * pc], A = gExpr.aux[4u * pc + 1u], B = gExpr.aux[4u * pc + 2u],
             C = gExpr.aux[4u * pc + 3u];
        uint op = w0 & 255u, d = (w0 >> 8u) & (kRegs - 1u);
        uint ia = A & (kRegs - 1u), ib = B & (kRegs - 1u), ic = C & (kRegs - 1u);
        // Registers are read only by instructions that have them as operands (tape.h's
        // tape_undefined_read proves those were written); other fields are literals.
        bool unary = op == OpMov || op == OpOut || op == OpNeg || (op >= OpSin && op <= OpCeil && op != OpAtan2) ||
                     op == OpNot;
        bool binary = (op >= OpAdd && op <= OpPow && op != OpNeg) || op == OpAtan2 || op == OpMin || op == OpMax ||
                      (op >= OpLt && op <= OpSelect && op != OpNot) || op == OpMod;
        float av = 0.0, aa = 0.0, ab = 0.0, bv = 0.0, ba = 0.0, bb = 0.0;
        if (unary || binary) { av = rv[ia]; aa = ra[ia]; ab = rb[ia]; }
        if (binary) { bv = rv[ib]; ba = ra[ib]; bb = rb[ib]; }
        float ov = 0.0, oa = 0.0, ob = 0.0;
        bool write = true;
        uint next = pc + 1u;
        switch (op) {
        case OpConst: ov = asfloat(A); break;
        case OpLeaf: ov = gExpr.leaves[sm.leafBase + A]; break;
        case OpParam:
            ov = A == 0u ? sm.u : sm.v;
            oa = A == 0u ? 1.0 : 0.0;
            ob = A == 0u ? 0.0 : 1.0;
            break;
        case OpLoopIndex: ov = float(counter[A & (kCounters - 1u)]); break;
        case OpLoopBegin:
            write = false;
            counter[B & (kCounters - 1u)] = 0u;
            if (A == 0u) next = C;
            break;
        case OpLoopEnd: {
            write = false;
            uint k = counter[A & (kCounters - 1u)] + 1u;
            counter[A & (kCounters - 1u)] = k;
            if (k < C) next = B;
        } break;
        case OpMov: ov = av; oa = aa; ob = ab; break;
        case OpOut:
            write = false;
            if (d == 0u) { P.x = av; Pu.x = aa; Pv.x = ab; }
            else if (d == 1u) { P.y = av; Pu.y = aa; Pv.y = ab; }
            else { P.z = av; Pu.z = aa; Pv.z = ab; }
            break;
        case OpAdd: ov = av + bv; oa = aa + ba; ob = ab + bb; break;
        case OpSub: ov = av - bv; oa = aa - ba; ob = ab - bb; break;
        case OpMul: ov = av * bv; oa = tm(bv, aa) + tm(av, ba); ob = tm(bv, ab) + tm(av, bb); break;
        case OpDiv: {
            float q = av / bv;
            ov = q; oa = tq(aa - tm(q, ba), bv); ob = tq(ab - tm(q, bb), bv);
        } break;
        case OpNeg: ov = -av; oa = -aa; ob = -ab; break;
        case OpPow: {
            float r = powValue(av, bv);
            float ka = bv == 0.0 ? 0.0 : bv * powValue(av, bv - 1.0);
            float kb = r == 0.0 ? 0.0 : r * log(av);
            ov = r; oa = tm(ka, aa) + tm(kb, ba); ob = tm(ka, ab) + tm(kb, bb);
        } break;
        case OpSin: { float f = cos(av); ov = sin(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpCos: { float f = -sin(av); ov = cos(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpTan: { float r = tan(av); float f = 1.0 + r * r; ov = r; oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpAsin: { float f = 1.0 / sqrt(1.0 - av * av); ov = asin(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpAcos: { float f = -(1.0 / sqrt(1.0 - av * av)); ov = acos(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpAtan: { float f = 1.0 / (1.0 + av * av); ov = atan(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpAtan2: {
            float s2 = bv * bv + av * av;
            ov = atan2Value(av, bv);
            oa = tq(tm(bv, aa) - tm(av, ba), s2);
            ob = tq(tm(bv, ab) - tm(av, bb), s2);
        } break;
        case OpSinh: { float f = cosh(av); ov = sinh(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpCosh: { float f = sinh(av); ov = cosh(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpTanh: { float r = tanhValue(av); float f = 1.0 - r * r; ov = r; oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpExp: { float r = exp(av); ov = r; oa = tm(r, aa); ob = tm(r, ab); } break;
        case OpLog: { float f = 1.0 / av; ov = log(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpSqrt: { float r = sqrt(av); float f = 0.5 / r; ov = r; oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpAbs: { bool neg = signbit_(av); ov = abs(av); oa = neg ? -aa : aa; ob = neg ? -ab : ab; } break;
        case OpFloor: ov = floor(av); break;
        case OpCeil: ov = ceil(av); break;
        case OpMod: {
            float k;
            ov = modValue(av, bv, k);
            oa = aa - tm(k, ba);
            ob = ab - tm(k, bb);
        } break;
        case OpMin:
        case OpMax: {
            bool eq = av == bv;
            bool first = op == OpMin ? (av < bv || (eq && signbit_(av))) : (bv < av || (eq && !signbit_(av)));
            ov = isnan(av) ? av : (isnan(bv) ? bv : (first ? av : bv));
            oa = first ? aa : ba;
            ob = first ? ab : bb;
        } break;
        case OpLt: ov = av < bv ? 1.0 : 0.0; break;
        case OpLe: ov = av <= bv ? 1.0 : 0.0; break;
        case OpEq: ov = av == bv ? 1.0 : 0.0; break;
        case OpNot: ov = av != 0.0 ? 0.0 : 1.0; break;
        case OpAnd: ov = (av != 0.0 && bv != 0.0) ? 1.0 : 0.0; break;
        case OpOr: ov = (av != 0.0 || bv != 0.0) ? 1.0 : 0.0; break;
        case OpSelect: {
            bool c = av != 0.0;
            ov = c ? bv : rv[ic]; oa = c ? ba : ra[ic]; ob = c ? bb : rb[ic];
        } break;
        default: write = false; break;
        }
        if (write) { rv[d] = ov; ra[d] = oa; rb[d] = ob; }
        pc = next;
    }
    writeSample(i, step, P, Pu, Pv);
}

float3 positionAt(uint a, uint j) {
    uint o = a + 6u * j;
    return float3(asfloat(gExpr.outw[o]), asfloat(gExpr.outw[o + 1u]), asfloat(gExpr.outw[o + 2u]));
}

// The orientation of the domain: -1 where exactly one of u and v runs backwards (a surface), or where u
// does (a curve). Winding and fallback normals follow the parameters' directions, not the grid's.
float orientation(bool surface) {
    float su = jobf(kJobU1) < jobf(kJobU0) ? -1.0 : 1.0, sv = jobf(kJobV1) < jobf(kJobV0) ? -1.0 : 1.0;
    return surface ? su * sv : su;
}

// Pass 2: the fallback normals and the index stream. It reads the flag words and positions the evaluation pass
// wrote and writes only flagged samples' normals and each cell's indices, words no other thread of this pass reads,
// so it has no race. Thread 0 always writes its normal (re-writing it where it is not replaced), so the pass
// performs the write it declares whenever it runs (the Metal backend's derived synchronisation needs that).
[shader("compute")]
[numthreads(64, 1, 1)]
void exprFixup(uint3 gid : SV_DispatchThreadID) {
    uint i = gid.x, step = gid.y;
    uint count = gExpr.job[kJobCount];
    if (i >= count) return;
    bool grid = gExpr.job[kJobMode] != 0u;
    bool surface = gExpr.job[kJobSurface] != 0u;
    uint gu = max(gExpr.job[kJobGridU], 1u), gv = gExpr.job[kJobGridV];
    uint x = i % gu, y = i / gu;
    uint a = gExpr.job[kJobOutA] + step * count * 6u;
    uint f = gExpr.job[kJobOutF] + step * count;
    uint flags = gExpr.outw[f + i];
    uint o = a + 6u * i;
    bool fallback = (flags & kFlagNormalFallback) != 0u;
    if (fallback || i == 0u) {
        float3 n = float3(asfloat(gExpr.outw[o + 3u]), asfloat(gExpr.outw[o + 4u]), asfloat(gExpr.outw[o + 5u]));
        if (fallback) {
            float3 P = positionAt(a, i);
            float3 sum = float3(0.0);
            if (grid && surface && gv > 1u) {
                // The ring of eight neighbours, counter-clockwise in the grid's (x, y) from +x.
                int2 ring[8] = { int2(1, 0), int2(1, 1), int2(0, 1), int2(-1, 1), int2(-1, 0), int2(-1, -1), int2(0, -1),
                                 int2(1, -1) };
                for (uint k = 0; k < 8u; ++k) {
                    int2 p = int2(int(x), int(y)) + ring[k];
                    int2 q = int2(int(x), int(y)) + ring[(k + 1u) & 7u];
                    bool okp = p.x >= 0 && p.y >= 0 && p.x < int(gu) && p.y < int(gv);
                    bool okq = q.x >= 0 && q.y >= 0 && q.x < int(gu) && q.y < int(gv);
                    if (!okp || !okq) continue;
                    uint jp = uint(p.y) * gu + uint(p.x), jq = uint(q.y) * gu + uint(q.x);
                    if (((gExpr.outw[f + jp] | gExpr.outw[f + jq]) & kFlagPosition) != 0u) continue;
                    sum += cross(positionAt(a, jp) - P, positionAt(a, jq) - P);
                }
            } else if (grid && !surface && gu > 1u) {
                // A curve: from the previous sample to the next, either end standing in at the ends.
                uint lo = x > 0u ? i - 1u : i, hi = x + 1u < gu ? i + 1u : i;
                bool ok = ((gExpr.outw[f + lo] | gExpr.outw[f + hi]) & kFlagPosition) == 0u;
                sum = ok ? positionAt(a, hi) - positionAt(a, lo) : float3(0.0);
            }
            sum *= orientation(surface);
            float m = max(abs(sum.x), max(abs(sum.y), abs(sum.z)));
            bool ok = (flags & kFlagPosition) == 0u && finite_(sum.x) && finite_(sum.y) && finite_(sum.z) && 0.0 < m;
            n = sum / (ok ? m : 1.0);
            float len = sqrt(n.x * n.x + (n.y * n.y + n.z * n.z));
            n = ok ? n / len : float3(0.0);  // zero: undetermined, which pass 3 flags
        }
        gExpr.outw[o + 3u] = asuint(n.x);
        gExpr.outw[o + 4u] = asuint(n.y);
        gExpr.outw[o + 5u] = asuint(n.z);
    }

    // The index stream: thread (x, y) writes cell (x, y), counter-clockwise seen from N's side.
    if (grid && surface && gv > 1u && x + 1u < gu && y + 1u < gv) {
        uint cells = (gu - 1u) * (gv - 1u);
        uint c = y * (gu - 1u) + x;
        uint ob = gExpr.job[kJobOutI] + step * cells * 6u + 6u * c;
        uint i00 = i, i10 = i + 1u, i01 = i + gu, i11 = i + gu + 1u;
        bool p00 = (gExpr.outw[f + i00] & kFlagPosition) != 0u, p10 = (gExpr.outw[f + i10] & kFlagPosition) != 0u;
        bool p01 = (gExpr.outw[f + i01] & kFlagPosition) != 0u, p11 = (gExpr.outw[f + i11] & kFlagPosition) != 0u;
        bool drop0 = p00 || p10 || p11, drop1 = p00 || p11 || p01;
        bool flip = orientation(true) < 0.0;  // the grid's counter-clockwise is clockwise in (u, v)
        gExpr.outw[ob + 0u] = i00;
        gExpr.outw[ob + 1u] = drop0 ? i00 : (flip ? i11 : i10);
        gExpr.outw[ob + 2u] = drop0 ? i00 : (flip ? i10 : i11);
        gExpr.outw[ob + 3u] = i00;
        gExpr.outw[ob + 4u] = drop1 ? i00 : (flip ? i01 : i11);
        gExpr.outw[ob + 5u] = drop1 ? i00 : (flip ? i11 : i01);
    }
}

// The seam (abi.h, "A range that closes on itself"): a pair of end samples coincides when
// |a_k - b_k| <= kSeamCell (n - 1) c + kSeamMag max(|a_k|, |b_k|) for each coordinate k. Derivation: the end of a closed range is its start
// plus a period only up to the f32 rounding of the end parameter as the expression carries it, half an ulp of f32(2 pi)
// at unit scale, which is 2^-25 of the closing curve's length, about (n - 1) c; and up to f32 rounding of coordinates of
// the pair's magnitude, a few ulp. Measured at K8.s on Vulkan (L4), both evaluators: closed seams at about 2^-11 of the
// bound at unit scale, and at 1/4 of it for a range starting at 1000 rad; on Metal they were bit-equal already.
static const float kSeamCell = 1.0 / 16384.0;  // 2^-14
static const float kSeamMag = 1.0 / 262144.0;  // 2^-18: 32 to 64 ulp of the magnitude
static const uint kSeamOpenU = 1u, kSeamOpenV = 2u, kSeamExtentU = 4u, kSeamExtentV = 8u;
groupshared uint gSeam;

float maxAbs3(float3 d) { return max(abs(d.x), max(abs(d.y), abs(d.z))); }
bool posFlag(uint f, uint j) { return (gExpr.outw[f + j] & kFlagPosition) != 0u; }
// Pass 3's workgroup 0 owns the flag words of the two outer columns and rows at each end of the grid, which its seam
// decision reads; every other thread of the pass leaves them to it.
bool seamRow(uint y, uint gv) { return y < 2u || y + 2u >= gv; }
bool seamOwned(uint x, uint y, uint gu, uint gv) { return seamRow(y, gv) || x < 2u || x + 2u >= gu; }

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

uint flagsOf(uint a, uint f, uint i) {
    uint flags = gExpr.outw[f + i];
    uint o = a + 6u * i;
    if ((flags & kFlagNormalFallback) != 0u && (gExpr.outw[o + 3u] | gExpr.outw[o + 4u] | gExpr.outw[o + 5u]) == 0u)
        flags |= kFlagNormalUndetermined;
    return flags;
}

// Pass 3: the flag words, and the seam. A fallback normal pass 2 left zero is undetermined. Each flag word is read
// and written by one thread, except those workgroup 0 owns, which its threads read before a barrier and write after
// it. Workgroup 0 decides whether each range closes (every pair of its end samples coincides within the bound, and
// the range has extent) and, where one does, writes the first column's (row's) position bits into the last's; the
// positions it reads are only those of the outer columns and rows, which no other thread of this pass writes, and it
// writes the last column's (row's) only after a barrier. Thread 0 always writes its flag word, so the pass performs
// the write it declares.
[shader("compute")]
[numthreads(64, 1, 1)]
void exprFlags(uint3 gid : SV_DispatchThreadID, uint3 grp : SV_GroupID, uint3 lt : SV_GroupThreadID) {
    uint i = gid.x, step = gid.y;
    uint count = gExpr.job[kJobCount];
    uint gu = max(gExpr.job[kJobGridU], 1u), gv = gExpr.job[kJobGridV];
    bool seam = gExpr.job[kJobMode] != 0u && gExpr.job[kJobSurface] != 0u && gv > 1u;
    uint a = gExpr.job[kJobOutA] + step * count * 6u;
    uint f = gExpr.job[kJobOutF] + step * count;
    if (i < count && !(seam && seamOwned(i % gu, i / gu, gu, gv))) gExpr.outw[f + i] = flagsOf(a, f, i);
    if (grp.x != 0u) return;  // uniform over the workgroup: the barriers below are reached by all of it or none

    uint t = lt.x;
    if (t == 0u) gSeam = 0u;
    GroupMemoryBarrierWithGroupSync();
    bool weld = seam && gExpr.job[kJobNoSeam] == 0u;  // uniform over the dispatch
    uint mu = (weld && gu >= 3u) ? gv : 0u, mv = (weld && gv >= 3u) ? gu : 0u;
    for (uint k = t; k < mu + mv; k += 64u) {
        uint bits = k < mu ? seamPair(a, f, gu, gv, true, k) : seamPair(a, f, gu, gv, false, k - mu);
        if (bits != 0u) InterlockedOr(gSeam, bits);
    }
    // No thread of this pass reads a word of `out` another thread wrote earlier in it: the decision above read the
    // outer columns' and rows' positions and flag words, which nothing in the pass has written yet; below, the copy
    // reads only first-column (row) positions, which nothing in the pass writes, and owned flag words, which are written
    // only after the next barrier; the owned flag words' writers read their own word and their own normal. So the
    // barriers order buffer reads before buffer writes (write after read) by execution alone: the memory side of a
    // barrier is needed only for gSeam.
    AllMemoryBarrierWithGroupSync();  // every read of the decision's positions and flags before any write below
    uint sb = gSeam;
    bool cu = mu != 0u && (sb & kSeamOpenU) == 0u && (sb & kSeamExtentU) != 0u;
    bool cv = mv != 0u && (sb & kSeamOpenV) == 0u && (sb & kSeamExtentV) != 0u;
    uint nu = cu ? gv : 0u, nv = cv ? (cu ? gu - 1u : gu) : 0u;
    // One writer per target: the last column (every row, the corner included) when u closes, then the last row (but
    // the corner when u closes); the source is never a target.
    for (uint k = t; k < nu + nv; k += 64u) {
        uint x = k < nu ? gu - 1u : k - nu, y = k < nu ? k : gv - 1u;
        uint sx = (cu && x == gu - 1u) ? 0u : x, sy = (cv && y == gv - 1u) ? 0u : y;
        uint j = y * gu + x, js = sy * gu + sx;
        if (posFlag(f, j) || posFlag(f, js)) continue;
        gExpr.outw[a + 6u * j + 0u] = gExpr.outw[a + 6u * js + 0u];
        gExpr.outw[a + 6u * j + 1u] = gExpr.outw[a + 6u * js + 1u];
        gExpr.outw[a + 6u * j + 2u] = gExpr.outw[a + 6u * js + 2u];
    }
    AllMemoryBarrierWithGroupSync();  // the copy's reads of flag words before they are written
    if (!seam) return;
    // The owned flag words: the rows {0, 1, gv-2, gv-1}, then the columns {0, 1, gu-2, gu-1} outside them, each once.
    uint rows[4] = { 0u, 1u, gv - 2u, gv - 1u }, cols[4] = { 0u, 1u, gu < 2u ? 0u : gu - 2u, gu - 1u };
    for (uint k = t; k < 4u * gu + 4u * gv; k += 64u) {
        uint x, y, r;
        if (k < 4u * gu) {
            r = k / gu; x = k % gu; y = rows[r];
            bool dup = false;
            for (uint q = 0u; q < r; ++q) dup = dup || rows[q] == y;
            if (dup || y >= gv) continue;
        } else {
            uint k2 = k - 4u * gu;
            r = k2 / gv; y = k2 % gv; x = cols[r];
            bool dup = seamRow(y, gv) || x >= gu;
            for (uint q = 0u; q < r; ++q) dup = dup || cols[q] == x;
            if (dup) continue;
        }
        uint j = y * gu + x;
        if (j < count) gExpr.outw[f + j] = flagsOf(a, f, j);
    }
}
