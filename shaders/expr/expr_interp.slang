// The expression pre-pass's hand-written shaders (C1 FD11, contract Y7):
//  * exprInterpret: the fixed interpreter over an expression tape (cpp/render/expr/.../tape.h), used under `tape`
//    presets. Its rules are the operation table's derivative rules in f32, as the emitted kernels'
//    (cpp/render/expr/src/codegen.cpp) and the CPU model's (tape_cpu.cpp).
//  * exprFixup: after either evaluator, the fallback normals of flagged samples and the index stream.
// The ParameterBlock below is the pre-pass ABI (abi.h): its layout is the one bind-group layout of both
// evaluators, and every payload is an array of 4-byte scalars.

#ifndef EXPR_TAPE_ALONE  // of who includes this for tapeAt, and has a gExpr of its own (view3d/formula_hits.slang)
struct ExprParams {
    StructuredBuffer<uint> job;
    StructuredBuffer<float> leaves;
    StructuredBuffer<uint> aux;
    StructuredBuffer<float> uv;
    RWStructuredBuffer<uint> outw;
};
ParameterBlock<ExprParams> gExpr;
#endif

static const uint kRegs = 64;     // kTapeRegisters
static const uint kCounters = 8;  // kTapeCounters

// abi.h
static const uint kJobCount = 0, kJobMode = 1, kJobGridU = 2, kJobGridV = 3, kJobU0 = 4, kJobU1 = 5, kJobV0 = 6,
                  kJobV1 = 7, kJobSurface = 8, kJobLeafStride = 9, kJobOutA = 10, kJobOutB = 11, kJobOutF = 12,
                  kJobOutI = 13;
static const uint kNoRegion = 0xFFFFFFFFu;
static const uint kFlagNormalFallback = 1, kFlagDerivative = 2, kFlagPosition = 4, kFlagNormalUndetermined = 8;

// lowering.h TapeOp and ExprOp ids
static const uint OpConst = 0, OpLeaf = 1, OpParam = 2, OpAdd = 3, OpSub = 4, OpMul = 5, OpDiv = 6, OpNeg = 7,
                  OpPow = 8, OpSin = 9, OpCos = 10, OpTan = 11, OpAsin = 12, OpAcos = 13, OpAtan = 14, OpAtan2 = 15,
                  OpSinh = 16, OpCosh = 17, OpTanh = 18, OpExp = 19, OpLog = 20, OpSqrt = 21, OpAbs = 22,
                  OpFloor = 23, OpCeil = 24, OpMin = 25, OpMax = 26, OpLt = 27, OpLe = 28, OpEq = 29, OpNot = 30,
                  OpAnd = 31, OpOr = 32, OpSelect = 33, OpLoopIndex = 34, OpLoopBegin = 36, OpMod = 39, OpSampled = 40, OpRandom = 44,
                  OpMov = 60,
                  OpLoopEnd = 61, OpOut = 62;

float jobf(uint w) { return asfloat(gExpr.job[w]); }
bool signbit_(float x) { return (asuint(x) >> 31) != 0; }
bool finite_(float x) { return !isnan(x) && !isinf(x); }
// A zero tangent stays zero even where the factor is infinite.
float tm(float f, float t) { return t == 0.0 ? 0.0 : f * t; }
float tq(float num, float d) { return num == 0.0 ? 0.0 : num / d; }

static const float kNaN = asfloat(0x7fc00000u), kInf = asfloat(0x7f800000u), kPi = 3.14159265358979;

// The nearest whole numbers modulo 2^32, and PCG's hash of three with a seed: palladion.shader's random(seed, 0, cell), as
// codegen.cpp's whole_bits and chance.
uint wholeBits(float x) {
    float under = floor(x), n = under + (x - under >= 0.5 ? 1.0 : 0.0), size = abs(n);  // from 2^23 on x + 0.5 is rounded
    uint bits = uint(size - floor(size * 0x1p-32) * 0x1p32);
    return n < 0.0 ? 0u - bits : bits;
}
float chance(uint seed, float3 x) {
    if (!(finite_(x.x) && finite_(x.y) && finite_(x.z))) return kNaN;
    uint3 v = uint3(wholeBits(x.x), wholeBits(x.y), wholeBits(x.z)) ^ uint3(seed, 0u, seed * 0x85ebca6bu);
    v = v * 1664525u + 1013904223u;
    v += v.yzx * v.zxy;
    v ^= v >> 16u;
    v += v.yzx * v.zxy;
    return float(v.x >> 8) * 0x1p-24;
}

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

// sin, tan and sinh, by the first two terms of their series where x is small and a card's own may be 0 or lose its digits
// (codegen.cpp's odd_value). `divided`: the instruction's second word, 1 where the tape asks for it.
float oddValue(float x, float third, float own, uint divided) { return divided != 0u && abs(x) < 0x1p-5 ? x * (1.0 + x * x * third) : own; }
float sinValue(float x, uint divided) { return oddValue(x, -1.0 / 6.0, sin(x), divided); }
float tanValue(float x, uint divided) { return oddValue(x, 1.0 / 3.0, tan(x), divided); }
float sinhValue(float x, uint divided) { return oddValue(x, 1.0 / 6.0, sinh(x), divided); }

// tanh saturated where f32's tanh is 1 (|x| >= 10), so a backend's overflowing form
// cannot make it NaN; a signed zero and NaN pass through.
float tanhValue(float x) { return (isnan(x) || x == 0.0) ? x : tanh(clamp(x, -10.0, 10.0)); }

// A column at x, its header at word h (columns.h). A curve's slope is its own; for legacy straight tables
// mix the slopes unless folded. At either end x may be a rounding outside, past it the slope is zero.
float sampledValue(uint h, float x, out float slope) {
    uint at = gExpr.aux[h], word = gExpr.aux[h + 1u], count = word & 0x1FFFFFFFu;
    bool smooth = word < 0x80000000u;  // else the table has corners: its segment's own slope
    float scale = asfloat(gExpr.aux[h + 3u]), last = float(count) - 1.0;
    float free = (x - asfloat(gExpr.aux[h + 2u])) * scale;
    float s = 0.0 < free ? (free < last ? free : last) : 0.0;
    float whole = floor(s), low = whole < last ? whole : last - 1.0, f = s - low;
    uint i = uint(low);
    float a = asfloat(gExpr.aux[at + i]), b = asfloat(gExpr.aux[at + i + 1u]), rise = b - a;
    if ((word & 0x40000000u) != 0u) {
        slope = 0.0;
        return finite_(x) ? (f < 0.5 ? a : b) : kNaN;
    }
    bool curve = (word & 0x20000000u) != 0u;
    bool left = smooth && i > 0u, right = smooth && i + 2u < count;
    float prev = left ? asfloat(gExpr.aux[at + i - 1u]) : a;
    float next = right ? asfloat(gExpr.aux[at + i + 2u]) : b;
    float before = left && (!curve || finite_(prev)) ? 0.5 * (b - prev) : rise;
    float after = right && (!curve || finite_(next)) ? 0.5 * (next - a) : rise;
    bool inside = abs(free - s) <= 0x1p-20 * (last + abs(x) * scale);
    if (curve) {
        float q = 3.0 * rise - 2.0 * before - after, r = before + after - 2.0 * rise;
        slope = inside ? (before + f * (2.0 * q + f * (3.0 * r))) * scale : 0.0;
        return finite_(x) ? (f < 1.0 ? a + f * (before + f * (q + f * r)) : b) : kNaN;
    }
    slope = inside ? (before + f * (after - before)) * scale : 0.0;
    return finite_(x) ? (f < 1.0 ? a + f * rise : b) : kNaN;
}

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

// The tape at a place: the position and what it changes by with u and with v.
void tapeAt(Sample sm, out float3 P, out float3 Pu, out float3 Pv) {
    // Not zeroed: a tape writes every register (all three channels) before it reads it, and
    // zeroing 3 x kRegs floats per thread cost more than the evaluation itself (a pass over
    // 768 bytes of thread memory per sample).
    float rv[kRegs], ra[kRegs], rb[kRegs];
    uint counter[kCounters];
    P = float3(0.0), Pu = float3(0.0), Pv = float3(0.0);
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
                     op == OpNot || op == OpSampled;
        bool binary = (op >= OpAdd && op <= OpPow && op != OpNeg) || op == OpAtan2 || op == OpMin || op == OpMax ||
                      (op >= OpLt && op <= OpSelect && op != OpNot) || op == OpMod || op == OpRandom;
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
        case OpSin: { float f = cos(av); ov = sinValue(av, B); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpCos: { float f = -sinValue(av, B); ov = cos(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpTan: { float r = tanValue(av, B); float f = 1.0 + r * r; ov = r; oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpAsin: { float f = 1.0 / sqrt(1.0 - av * av); ov = asin(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpAcos: { float f = -(1.0 / sqrt(1.0 - av * av)); ov = acos(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpAtan: { float f = 1.0 / (1.0 + av * av); ov = atan(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpAtan2: {
            float s2 = bv * bv + av * av;
            ov = atan2Value(av, bv);
            oa = tq(tm(bv, aa) - tm(av, ba), s2);
            ob = tq(tm(bv, ab) - tm(av, bb), s2);
        } break;
        case OpSinh: { float f = cosh(av); ov = sinhValue(av, B); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpCosh: { float f = sinhValue(av, B); ov = cosh(av); oa = tm(f, aa); ob = tm(f, ab); } break;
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
        case OpSampled: {
            float f;
            ov = sampledValue(B, av, f);
            oa = tm(f, aa);
            ob = tm(f, ab);
        } break;
        case OpRandom: ov = chance((A >> 16u) | (B & 0xFFFF0000u), float3(av, bv, rv[ic])); break;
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
}

#ifndef EXPR_TAPE_ALONE
[shader("compute")]
[numthreads(64, 1, 1)]
void exprInterpret(uint3 gid : SV_DispatchThreadID) {
    uint i = gid.x, step = gid.y;
    if (i >= gExpr.job[kJobCount]) return;
    float3 P, Pu, Pv;
    tapeAt(sampleOf(i, step), P, Pu, Pv);
    writeSample(i, step, P, Pu, Pv);
}

float3 positionAt(uint a, uint j) {
    uint o = a + 6u * j;
    return float3(asfloat(gExpr.outw[o]), asfloat(gExpr.outw[o + 1u]), asfloat(gExpr.outw[o + 2u]));
}

// The cross product, written out: a driver may fuse inside an intrinsic, which no mark forbids (gpu.h noContract).
float3 crossOf(float3 a, float3 b) { return float3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }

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
                    sum += crossOf(positionAt(a, jp) - P, positionAt(a, jq) - P);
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

// Pass 3: the flag words, each read and written by its own thread only: a fallback normal pass 2 left zero is
// undetermined. Every thread writes its word, so the pass performs the write it declares.
[shader("compute")]
[numthreads(64, 1, 1)]
void exprFlags(uint3 gid : SV_DispatchThreadID) {
    uint i = gid.x, step = gid.y;
    uint count = gExpr.job[kJobCount];
    if (i >= count) return;
    uint f = gExpr.job[kJobOutF] + step * count;
    uint o = gExpr.job[kJobOutA] + step * count * 6u + 6u * i;
    uint flags = gExpr.outw[f + i];
    if ((flags & kFlagNormalFallback) != 0u && (gExpr.outw[o + 3u] | gExpr.outw[o + 4u] | gExpr.outw[o + 5u]) == 0u)
        flags |= kFlagNormalUndetermined;
    gExpr.outw[f + i] = flags;
}
#endif
