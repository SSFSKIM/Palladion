// The expression pre-pass's hand-written shaders (C1 FD11, contract Y7):
//  * exprInterpret: the fixed interpreter over an expression tape (cpp/render/expr/.../tape.h), used under `tape`
//    presets. Its rules are the operation table's derivative rules in f32, as the emitted kernels'
//    (cpp/render/expr/src/codegen.cpp) and the CPU model's (tape_cpu.cpp).
//  * exprFixup: after either evaluator, the fallback normals of flagged samples and the index stream.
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
                  kJobOutI = 13;
static const uint kNoRegion = 0xFFFFFFFFu;
static const uint kFlagNormalFallback = 1, kFlagDerivative = 2, kFlagPosition = 4, kFlagNormalUndetermined = 8;

// lowering.h TapeOp and ExprOp ids
static const uint OpConst = 0, OpLeaf = 1, OpParam = 3, OpAdd = 4, OpSub = 5, OpMul = 6, OpDiv = 7, OpNeg = 8,
                  OpPow = 9, OpSin = 10, OpCos = 11, OpTan = 12, OpAsin = 13, OpAcos = 14, OpAtan = 15, OpAtan2 = 16,
                  OpSinh = 17, OpCosh = 18, OpTanh = 19, OpExp = 20, OpLog = 21, OpSqrt = 22, OpAbs = 23,
                  OpFloor = 24, OpCeil = 25, OpMin = 26, OpMax = 27, OpLt = 28, OpLe = 29, OpEq = 30, OpNot = 31,
                  OpAnd = 32, OpOr = 33, OpSelect = 34, OpLoopIndex = 35, OpLoopBegin = 37, OpMov = 60,
                  OpLoopEnd = 61, OpOut = 62;

float jobf(uint w) { return asfloat(gExpr.job[w]); }
bool signbit_(float x) { return (asuint(x) >> 31) != 0; }
bool finite_(float x) { return !isnan(x) && !isinf(x); }
// A zero tangent stays zero even where the factor is infinite.
float tm(float f, float t) { return t == 0.0 ? 0.0 : f * t; }
float tq(float num, float d) { return num == 0.0 ? 0.0 : num / d; }

float powValue(float a, float b) {
    float p = pow(abs(a), b);
    bool integer = floor(b) == b;
    bool odd = integer && abs(b) < 16777216.0 && floor(b * 0.5) != b * 0.5;
    float r = a < 0.0 ? (integer ? (odd ? -p : p) : asfloat(0x7fc00000u)) : p;
    if (a == 0.0) {
        float z = 0.0 < b ? 0.0 : (b < 0.0 ? asfloat(0x7f800000u) : 1.0);
        r = (signbit_(a) && odd) ? -z : z;
    }
    return (b == 0.0 || a == 1.0) ? 1.0 : r;
}

float atan2Value(float y, float x) {
    if (y == 0.0 && x == 0.0) {
        float r = signbit_(x) ? 3.14159265358979 : 0.0;
        return signbit_(y) ? -r : r;
    }
    return atan2(y, x);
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
        float av = rv[ia], aa = ra[ia], ab = rb[ia];
        float bv = rv[ib], ba = ra[ib], bb = rb[ib];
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
        case OpTanh: { float r = tanh(av); float f = 1.0 - r * r; ov = r; oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpExp: { float r = exp(av); ov = r; oa = tm(r, aa); ob = tm(r, ab); } break;
        case OpLog: { float f = 1.0 / av; ov = log(av); oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpSqrt: { float r = sqrt(av); float f = 0.5 / r; ov = r; oa = tm(f, aa); ob = tm(f, ab); } break;
        case OpAbs: { bool neg = signbit_(av); ov = abs(av); oa = neg ? -aa : aa; ob = neg ? -ab : ab; } break;
        case OpFloor: ov = floor(av); break;
        case OpCeil: ov = ceil(av); break;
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

[shader("compute")]
[numthreads(64, 1, 1)]
void exprFixup(uint3 gid : SV_DispatchThreadID) {
    uint i = gid.x, step = gid.y;
    uint count = gExpr.job[kJobCount];
    if (i >= count) return;
    bool grid = gExpr.job[kJobMode] != 0u;
    uint gu = max(gExpr.job[kJobGridU], 1u), gv = gExpr.job[kJobGridV];
    uint x = i % gu, y = i / gu;
    uint a = gExpr.job[kJobOutA] + step * count * 6u;
    uint f = gExpr.job[kJobOutF] + step * count;
    uint flags = gExpr.outw[f + i];

    if ((flags & kFlagNormalFallback) != 0u) {
        float3 P = positionAt(a, i);
        float3 sum = float3(0.0);
        if (grid && gExpr.job[kJobSurface] != 0u && gv > 1u) {
            // The ring of eight neighbours, counter-clockwise in (u, v) from +u.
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
        } else if (grid && gExpr.job[kJobSurface] == 0u && gu > 1u) {
            // A curve: from the previous sample to the next, either end standing in at the ends.
            uint lo = x > 0u ? i - 1u : i, hi = x + 1u < gu ? i + 1u : i;
            bool ok = ((gExpr.outw[f + lo] | gExpr.outw[f + hi]) & kFlagPosition) == 0u;
            sum = ok ? positionAt(a, hi) - positionAt(a, lo) : float3(0.0);
        }
        float m = max(abs(sum.x), max(abs(sum.y), abs(sum.z)));
        bool ok = (flags & kFlagPosition) == 0u && finite_(sum.x) && finite_(sum.y) && finite_(sum.z) && 0.0 < m;
        float3 n = sum / (ok ? m : 1.0);
        float len = sqrt(n.x * n.x + (n.y * n.y + n.z * n.z));
        n = ok ? n / len : float3(0.0);
        uint o = a + 6u * i;
        gExpr.outw[o + 3u] = asuint(n.x);
        gExpr.outw[o + 4u] = asuint(n.y);
        gExpr.outw[o + 5u] = asuint(n.z);
        if (!ok) flags |= kFlagNormalUndetermined;
    }
    // Every thread writes its flag word, so this pass writes whenever it runs: a pass that declares a write it does
    // not perform must not stand between a producer and its reader (the Metal backend's derived synchronisation).
    gExpr.outw[f + i] = flags;

    // The index stream: thread (x, y) writes cell (x, y).
    if (grid && gv > 1u && x + 1u < gu && y + 1u < gv) {
        uint cells = (gu - 1u) * (gv - 1u);
        uint c = y * (gu - 1u) + x;
        uint o = gExpr.job[kJobOutI] + step * cells * 6u + 6u * c;
        uint i00 = i, i10 = i + 1u, i01 = i + gu, i11 = i + gu + 1u;
        // This pass rewrites a flag word with its position bit unchanged, so a neighbour's position bit reads the same
        // whichever write it sees.
        bool p00 = (gExpr.outw[f + i00] & kFlagPosition) != 0u, p10 = (gExpr.outw[f + i10] & kFlagPosition) != 0u;
        bool p01 = (gExpr.outw[f + i01] & kFlagPosition) != 0u, p11 = (gExpr.outw[f + i11] & kFlagPosition) != 0u;
        bool drop0 = p00 || p10 || p11, drop1 = p00 || p11 || p01;
        gExpr.outw[o + 0u] = i00;
        gExpr.outw[o + 1u] = drop0 ? i00 : i10;
        gExpr.outw[o + 2u] = drop0 ? i00 : i11;
        gExpr.outw[o + 3u] = i00;
        gExpr.outw[o + 4u] = drop1 ? i00 : i11;
        gExpr.outw[o + 5u] = drop1 ? i00 : i01;
    }
}
