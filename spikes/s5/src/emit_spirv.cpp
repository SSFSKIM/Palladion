// Direct ExprIR -> SPIR-V 1.5 emitter (Vulkan's target language, no front end). It emits the
// same compute kernel as emit_kernel (emit.cpp is the semantic reference): same bindings, same
// per-node formulas, same structural zero-derivative elision, same hoisted-constant order.
#include "emit.hpp"
#include <cstring>
#include <unordered_map>

namespace s5 {
namespace {

enum : uint32_t {
  OpExtInstImport = 11, OpExtInst = 12, OpMemoryModel = 14, OpEntryPoint = 15, OpExecutionMode = 16,
  OpCapability = 17, OpTypeVoid = 19, OpTypeBool = 20, OpTypeInt = 21, OpTypeFloat = 22, OpTypeVector = 23,
  OpTypeRuntimeArray = 29, OpTypeStruct = 30, OpTypePointer = 32, OpTypeFunction = 33, OpConstant = 43,
  OpFunction = 54, OpFunctionEnd = 56, OpVariable = 59, OpLoad = 61, OpStore = 62, OpAccessChain = 65,
  OpDecorate = 71, OpMemberDecorate = 72, OpCompositeExtract = 81, OpConvertUToF = 112, OpFNegate = 127,
  OpISub = 130, OpIAdd = 128, OpFAdd = 129, OpFSub = 131, OpIMul = 132, OpFMul = 133, OpUDiv = 134,
  OpFDiv = 136, OpUMod = 137, OpSelect = 169, OpIEqual = 170, OpUGreaterThanEqual = 174, OpFOrdEqual = 180,
  OpFUnordNotEqual = 183, OpFOrdLessThan = 184, OpPhi = 245, OpSelectionMerge = 247, OpLabel = 248,
  OpBranch = 249, OpBranchConditional = 250, OpReturn = 253,
};
enum : uint32_t { DecBlock = 2, DecArrayStride = 6, DecBuiltIn = 11, DecNonWritable = 24, DecBinding = 33,
                  DecDescriptorSet = 34, DecOffset = 35 };
enum : uint32_t { SCInput = 1, SCStorageBuffer = 12 };
enum : uint32_t { GLFloor = 8, GLSin = 13, GLCos = 14, GLTan = 15, GLExp = 27, GLLog = 28, GLSqrt = 31,
                  GLUMax = 41, GLCross = 68, GLNormalize = 69 };

struct W {
  std::vector<uint32_t> w;
  void op(uint32_t opc, std::initializer_list<uint32_t> args) {
    w.push_back(opc | (uint32_t)(args.size() + 1) << 16);
    w.insert(w.end(), args);
  }
};

struct Sym { uint32_t v = 0, a = 0, b = 0; bool az = true, bz = true; };

struct Spv {
  uint32_t next = 1;
  W head, deco, types, code;
  uint32_t glsl, tVoid, tFn, tBool, tU32, tF32, tV2, tV3, tUV3;
  uint32_t pInUV3, pSBu32, pSBf32, pSBv2;
  uint32_t vGid, vP, vUV, vOut, vC;
  std::unordered_map<uint32_t, uint32_t> fconst, uconst;

  uint32_t id() { return next++; }
  uint32_t cf(float f) {
    uint32_t bits; std::memcpy(&bits, &f, 4);
    auto it = fconst.find(bits); if (it != fconst.end()) return it->second;
    uint32_t r = id(); types.op(OpConstant, {tF32, r, bits}); fconst.emplace(bits, r); return r;
  }
  uint32_t cu(uint32_t x) {
    auto it = uconst.find(x); if (it != uconst.end()) return it->second;
    uint32_t r = id(); types.op(OpConstant, {tU32, r, x}); uconst.emplace(x, r); return r;
  }
  uint32_t bin(uint32_t opc, uint32_t ty, uint32_t a, uint32_t b) { uint32_t r = id(); code.op(opc, {ty, r, a, b}); return r; }
  uint32_t fadd(uint32_t a, uint32_t b) { return bin(OpFAdd, tF32, a, b); }
  uint32_t fsub(uint32_t a, uint32_t b) { return bin(OpFSub, tF32, a, b); }
  uint32_t fmul(uint32_t a, uint32_t b) { return bin(OpFMul, tF32, a, b); }
  uint32_t fdiv(uint32_t a, uint32_t b) { return bin(OpFDiv, tF32, a, b); }
  uint32_t fneg(uint32_t a) { uint32_t r = id(); code.op(OpFNegate, {tF32, r, a}); return r; }
  uint32_t flt(uint32_t a, uint32_t b) { return bin(OpFOrdLessThan, tBool, a, b); }
  uint32_t sel(uint32_t ty, uint32_t c, uint32_t x, uint32_t y) { uint32_t r = id(); code.op(OpSelect, {ty, r, c, x, y}); return r; }
  uint32_t gl1(uint32_t ty, uint32_t fn, uint32_t a) { uint32_t r = id(); code.op(OpExtInst, {ty, r, glsl, fn, a}); return r; }
  uint32_t gl2(uint32_t ty, uint32_t fn, uint32_t a, uint32_t b) { uint32_t r = id(); code.op(OpExtInst, {ty, r, glsl, fn, a, b}); return r; }
  uint32_t ac(uint32_t pty, uint32_t base, uint32_t i0) { uint32_t r = id(); code.op(OpAccessChain, {pty, r, base, i0}); return r; }
  uint32_t ac(uint32_t pty, uint32_t base, uint32_t i0, uint32_t i1) { uint32_t r = id(); code.op(OpAccessChain, {pty, r, base, i0, i1}); return r; }
  uint32_t load(uint32_t ty, uint32_t p) { uint32_t r = id(); code.op(OpLoad, {ty, r, p}); return r; }
  uint32_t param(uint32_t member, bool is_float) {
    return load(is_float ? tF32 : tU32, ac(is_float ? pSBf32 : pSBu32, vP, cu(member)));
  }
  void store_out(uint32_t idx, uint32_t val) { code.op(OpStore, {ac(pSBf32, vOut, cu(0), idx), val}); }
  uint32_t label() { uint32_t r = id(); code.op(OpLabel, {r}); return r; }
  void label(uint32_t r) { code.op(OpLabel, {r}); }
};

} // namespace

std::vector<uint32_t> emit_spirv(const Graph& g, const EmitOptions& o, std::vector<float>* consts) {
  Spv s;
  // ---- module preamble and types ----
  s.glsl = s.id();
  s.tVoid = s.id(); s.tFn = s.id(); s.tBool = s.id(); s.tU32 = s.id(); s.tF32 = s.id();
  s.tV2 = s.id(); s.tV3 = s.id(); s.tUV3 = s.id();
  uint32_t sParams = s.id(), aV2 = s.id(), sUV = s.id(), aF = s.id(), sOut = s.id(), sC = s.id();
  uint32_t pParams = s.id(), pUV = s.id(), pOut = s.id(), pC = s.id();
  s.pInUV3 = s.id(); s.pSBu32 = s.id(); s.pSBf32 = s.id(); s.pSBv2 = s.id();
  s.vGid = s.id(); s.vP = s.id(); s.vUV = s.id(); s.vOut = s.id(); s.vC = s.id();
  uint32_t fMain = s.id();

  s.head.op(OpCapability, {1 /*Shader*/});
  s.head.w.insert(s.head.w.end(), {OpExtInstImport | 6u << 16, s.glsl, 0x4c534c47u /*GLSL*/, 0x6474732eu /*.std*/,
                                   0x3035342eu /*.450*/, 0u});
  s.head.op(OpMemoryModel, {0 /*Logical*/, 1 /*GLSL450*/});
  // "s5_main" = 73 35 5f 6d 61 69 6e 00
  s.head.op(OpEntryPoint, {5 /*GLCompute*/, fMain, 0x6d5f3573u, 0x006e6961u, s.vGid, s.vP, s.vUV, s.vOut, s.vC});
  s.head.op(OpExecutionMode, {fMain, 17 /*LocalSize*/, 64, 1, 1});

  s.deco.op(OpDecorate, {s.vGid, DecBuiltIn, 28 /*GlobalInvocationId*/});
  s.deco.op(OpDecorate, {sParams, DecBlock});
  for (uint32_t m = 0; m < 12; ++m) {
    s.deco.op(OpMemberDecorate, {sParams, m, DecOffset, 4 * m});
    s.deco.op(OpMemberDecorate, {sParams, m, DecNonWritable});
  }
  s.deco.op(OpDecorate, {aV2, DecArrayStride, 8});
  s.deco.op(OpDecorate, {aF, DecArrayStride, 4});
  for (uint32_t st : {sUV, sOut, sC}) { s.deco.op(OpDecorate, {st, DecBlock}); s.deco.op(OpMemberDecorate, {st, 0, DecOffset, 0}); }
  s.deco.op(OpMemberDecorate, {sUV, 0, DecNonWritable});
  s.deco.op(OpMemberDecorate, {sC, 0, DecNonWritable});
  uint32_t binding = 0;
  for (uint32_t v : {s.vP, s.vUV, s.vOut, s.vC}) {
    s.deco.op(OpDecorate, {v, DecDescriptorSet, 0});
    s.deco.op(OpDecorate, {v, DecBinding, binding++});
  }

  W& T = s.types;
  T.op(OpTypeVoid, {s.tVoid});
  T.op(OpTypeFunction, {s.tFn, s.tVoid});
  T.op(OpTypeBool, {s.tBool});
  T.op(OpTypeInt, {s.tU32, 32, 0});
  T.op(OpTypeFloat, {s.tF32, 32});
  T.op(OpTypeVector, {s.tV2, s.tF32, 2});
  T.op(OpTypeVector, {s.tV3, s.tF32, 3});
  T.op(OpTypeVector, {s.tUV3, s.tU32, 3});
  T.op(OpTypeStruct, {sParams, s.tU32, s.tU32, s.tU32, s.tU32, s.tF32, s.tF32, s.tF32, s.tF32, s.tF32, s.tF32, s.tF32, s.tF32});
  T.op(OpTypeRuntimeArray, {aV2, s.tV2});
  T.op(OpTypeStruct, {sUV, aV2});
  T.op(OpTypeRuntimeArray, {aF, s.tF32});
  T.op(OpTypeStruct, {sOut, aF});
  T.op(OpTypeStruct, {sC, aF});
  T.op(OpTypePointer, {pParams, SCStorageBuffer, sParams});
  T.op(OpTypePointer, {pUV, SCStorageBuffer, sUV});
  T.op(OpTypePointer, {pOut, SCStorageBuffer, sOut});
  T.op(OpTypePointer, {pC, SCStorageBuffer, sC});
  T.op(OpTypePointer, {s.pInUV3, SCInput, s.tUV3});
  T.op(OpTypePointer, {s.pSBu32, SCStorageBuffer, s.tU32});
  T.op(OpTypePointer, {s.pSBf32, SCStorageBuffer, s.tF32});
  T.op(OpTypePointer, {s.pSBv2, SCStorageBuffer, s.tV2});
  T.op(OpVariable, {s.pInUV3, s.vGid, SCInput});
  T.op(OpVariable, {pParams, s.vP, SCStorageBuffer});
  T.op(OpVariable, {pUV, s.vUV, SCStorageBuffer});
  T.op(OpVariable, {pOut, s.vOut, SCStorageBuffer});
  T.op(OpVariable, {pC, s.vC, SCStorageBuffer});

  // ---- s5_main prologue: header write, bounds check, (u, v) ----
  W& C = s.code;
  C.op(OpFunction, {s.tVoid, fMain, 0, s.tFn});
  s.label();
  uint32_t gid = s.load(s.tUV3, s.vGid);
  uint32_t i = s.id(); C.op(OpCompositeExtract, {s.tU32, i, gid, 0});
  uint32_t lHdr = s.id(), lHdrM = s.id();
  uint32_t isZero = s.bin(OpIEqual, s.tBool, i, s.cu(0));
  C.op(OpSelectionMerge, {lHdrM, 0}); C.op(OpBranchConditional, {isZero, lHdr, lHdrM});
  s.label(lHdr); s.store_out(s.cu(0), s.cf((float)o.nonce)); C.op(OpBranch, {lHdrM});
  s.label(lHdrM);
  uint32_t count = s.param(0, false);
  uint32_t lRet = s.id(), lBody = s.id();
  uint32_t oob = s.bin(OpUGreaterThanEqual, s.tBool, i, count);
  C.op(OpSelectionMerge, {lBody, 0}); C.op(OpBranchConditional, {oob, lRet, lBody});
  s.label(lRet); C.op(OpReturn, {});
  s.label(lBody);
  uint32_t mode = s.param(1, false);
  uint32_t mode0 = s.bin(OpIEqual, s.tBool, mode, s.cu(0));
  uint32_t lM0 = s.id(), lM1 = s.id(), lUV = s.id();
  C.op(OpSelectionMerge, {lUV, 0}); C.op(OpBranchConditional, {mode0, lM0, lM1});
  s.label(lM0);
  uint32_t q = s.load(s.tV2, s.ac(s.pSBv2, s.vUV, s.cu(0), i));
  uint32_t qu = s.id(); C.op(OpCompositeExtract, {s.tF32, qu, q, 0});
  uint32_t qv = s.id(); C.op(OpCompositeExtract, {s.tF32, qv, q, 1});
  C.op(OpBranch, {lUV});
  s.label(lM1);
  uint32_t gw = s.param(2, false), gh = s.param(3, false);
  uint32_t pu0 = s.param(4, true), pu1 = s.param(5, true), pv0 = s.param(6, true), pv1 = s.param(7, true);
  uint32_t x = s.bin(OpUMod, s.tU32, i, gw), y = s.bin(OpUDiv, s.tU32, i, gw);
  auto u2f = [&](uint32_t a) { uint32_t r = s.id(); C.op(OpConvertUToF, {s.tF32, r, a}); return r; };
  uint32_t gu = s.fadd(pu0, s.fmul(s.fsub(pu1, pu0), s.fdiv(u2f(x), u2f(s.bin(OpISub, s.tU32, gw, s.cu(1))))));
  uint32_t ghm = s.bin(OpISub, s.tU32, s.gl2(s.tU32, GLUMax, gh, s.cu(2)), s.cu(1));
  uint32_t gv = s.fadd(pv0, s.fmul(s.fsub(pv1, pv0), s.fdiv(u2f(y), u2f(ghm))));
  C.op(OpBranch, {lUV});
  s.label(lUV);
  uint32_t U = s.id(); C.op(OpPhi, {s.tF32, U, qu, lM0, gu, lM1});
  uint32_t V = s.id(); C.op(OpPhi, {s.tF32, V, qv, lM0, gv, lM1});
  uint32_t Tt = s.param(8, true);

  // ---- expression body: one dual per live node, mirroring emit_kernel ----
  std::vector<Sym> S(g.nodes.size());
  std::vector<int> live = live_nodes(g);
  std::vector<float> cs;
  const uint32_t one = s.cf(1.0f), zero = s.cf(0.0f);
  // add(x, y) with structural zeros, as emit_kernel's `add` lambda.
  auto add = [&](uint32_t xv, bool xz, uint32_t yv, bool yz, uint32_t& out, bool& oz) {
    if (xz && yz) { oz = true; return; }
    oz = false; out = xz ? yv : yz ? xv : s.fadd(xv, yv);
  };
  for (int ni : live) {
    const Node& n = g.nodes[ni];
    Sym& r = S[ni];
    const Sym* A = n.a >= 0 ? &S[n.a] : nullptr; const Sym* B = n.b >= 0 ? &S[n.b] : nullptr;
    const Sym* Cc = n.c >= 0 ? &S[n.c] : nullptr;
    switch (n.op) {
      case Op::Const:
        if (o.hoist_constants) {
          r.v = s.load(s.tF32, s.ac(s.pSBf32, s.vC, s.cu(0), s.cu((uint32_t)cs.size())));
          cs.push_back((float)n.k);
        } else r.v = s.cf((float)n.k);
        break;
      case Op::U: r.v = U; r.a = one; r.az = false; break;
      case Op::V: r.v = V; r.b = one; r.bz = false; break;
      case Op::T: r.v = Tt; break;
      case Op::Add:
        r.v = s.fadd(A->v, B->v);
        add(A->a, A->az, B->a, B->az, r.a, r.az);
        add(A->b, A->bz, B->b, B->bz, r.b, r.bz);
        break;
      case Op::Sub: {
        r.v = s.fsub(A->v, B->v);
        auto sub = [&](uint32_t xv, bool xz, uint32_t yv, bool yz) { return xz ? s.fneg(yv) : yz ? xv : s.fsub(xv, yv); };
        if (!(r.az = A->az && B->az)) r.a = sub(A->a, A->az, B->a, B->az);
        if (!(r.bz = A->bz && B->bz)) r.b = sub(A->b, A->bz, B->b, B->bz);
      } break;
      case Op::Mul:
        r.v = s.fmul(A->v, B->v);
        // emit_kernel builds both product strings but only the non-zero ones are used
        if (A->az && B->az) r.az = true;
        else add(A->az ? 0 : s.fmul(A->a, B->v), A->az, B->az ? 0 : s.fmul(A->v, B->a), B->az, r.a, r.az);
        if (A->bz && B->bz) r.bz = true;
        else add(A->bz ? 0 : s.fmul(A->b, B->v), A->bz, B->bz ? 0 : s.fmul(A->v, B->b), B->bz, r.b, r.bz);
        break;
      case Op::Div: {
        uint32_t vn = r.v = s.fdiv(A->v, B->v);
        auto dq = [&](uint32_t xv, bool xz, uint32_t yv, bool yz) {
          uint32_t num = xz ? s.fneg(s.fmul(vn, yv)) : yz ? xv : s.fsub(xv, s.fmul(vn, yv));
          return s.fdiv(num, B->v);
        };
        if (!(r.az = A->az && B->az)) r.a = dq(A->a, A->az, B->a, B->az);
        if (!(r.bz = A->bz && B->bz)) r.b = dq(A->b, A->bz, B->b, B->bz);
      } break;
      case Op::Neg:
        r.v = s.fneg(A->v);
        if (!(r.az = A->az)) r.a = s.fneg(A->a);
        if (!(r.bz = A->bz)) r.b = s.fneg(A->b);
        break;
      case Op::Sin: case Op::Cos: case Op::Tan: case Op::Exp: case Op::Log: case Op::Sqrt: {
        static const uint32_t fn[] = {GLSin, GLCos, GLTan, GLExp, GLLog, GLSqrt};
        uint32_t vn = r.v = s.gl1(s.tF32, fn[(int)n.op - (int)Op::Sin], A->v);
        if (A->az && A->bz) break;
        uint32_t k = 0;
        switch (n.op) {
          case Op::Sin: k = s.gl1(s.tF32, GLCos, A->v); break;
          case Op::Cos: k = s.fneg(s.gl1(s.tF32, GLSin, A->v)); break;
          case Op::Tan: k = s.fadd(one, s.fmul(vn, vn)); break;
          case Op::Exp: k = vn; break;
          default: break;
        }
        uint32_t two_v = n.op == Op::Sqrt ? s.fmul(s.cf(2.0f), vn) : 0;
        auto der = [&](uint32_t xv) {
          if (n.op == Op::Log) return s.fdiv(xv, A->v);
          if (n.op == Op::Sqrt) return s.fdiv(xv, two_v);
          return s.fmul(k, xv);
        };
        if (!(r.az = A->az)) r.a = der(A->a);
        if (!(r.bz = A->bz)) r.b = der(A->b);
      } break;
      case Op::Abs: {
        uint32_t c = s.flt(A->v, zero);
        r.v = s.sel(s.tF32, c, s.fneg(A->v), A->v);
        if (!(r.az = A->az)) r.a = s.sel(s.tF32, c, s.fneg(A->a), A->a);
        if (!(r.bz = A->bz)) r.b = s.sel(s.tF32, c, s.fneg(A->b), A->b);
      } break;
      case Op::Floor: r.v = s.gl1(s.tF32, GLFloor, A->v); break;
      case Op::Min: case Op::Max: {
        uint32_t c = n.op == Op::Min ? s.flt(A->v, B->v) : s.flt(B->v, A->v);
        r.v = s.sel(s.tF32, c, A->v, B->v);
        if (!(r.az = A->az && B->az)) r.a = s.sel(s.tF32, c, A->az ? zero : A->a, B->az ? zero : B->a);
        if (!(r.bz = A->bz && B->bz)) r.b = s.sel(s.tF32, c, A->bz ? zero : A->b, B->bz ? zero : B->b);
      } break;
      case Op::Lt: r.v = s.flt(A->v, B->v); break;
      case Op::Eq: r.v = s.bin(OpFOrdEqual, s.tBool, A->v, B->v); break;
      case Op::Select:
        r.v = s.sel(s.tF32, A->v, B->v, Cc->v);
        if (!(r.az = B->az && Cc->az)) r.a = s.sel(s.tF32, A->v, B->az ? zero : B->a, Cc->az ? zero : Cc->a);
        if (!(r.bz = B->bz && Cc->bz)) r.b = s.sel(s.tF32, A->v, B->bz ? zero : B->b, Cc->bz ? zero : Cc->b);
        break;
      default: break;
    }
  }
  if (consts) *consts = std::move(cs);
  uint32_t P[3], Pu[3], Pv[3];
  for (int k = 0; k < 3; ++k) {
    const Sym& o3 = S[g.out[k]];
    P[k] = o3.v; Pu[k] = o3.az ? zero : o3.a; Pv[k] = o3.bz ? zero : o3.b;
  }

  // ---- normal and output layout ----
  auto v3 = [&](const uint32_t* c) { uint32_t r = s.id(); C.op(80 /*OpCompositeConstruct*/, {s.tV3, r, c[0], c[1], c[2]}); return r; };
  uint32_t vPu = v3(Pu), vPv = v3(Pv);
  uint32_t surf = s.bin(OpFUnordNotEqual, s.tBool, s.param(9, true), zero);
  uint32_t nS = s.gl1(s.tV3, GLNormalize, s.gl2(s.tV3, GLCross, vPu, vPv));
  uint32_t nC = s.gl1(s.tV3, GLNormalize, vPu);
  uint32_t nv = s.sel(s.tV3, surf, nS, nC);
  uint32_t N[3];
  for (uint32_t k = 0; k < 3; ++k) { N[k] = s.id(); C.op(OpCompositeExtract, {s.tF32, N[k], nv, k}); }
  uint32_t lW0 = s.id(), lW1 = s.id(), lEnd = s.id();
  C.op(OpSelectionMerge, {lEnd, 0}); C.op(OpBranchConditional, {mode0, lW0, lW1});
  s.label(lW0);
  {
    uint32_t base = s.bin(OpIAdd, s.tU32, s.cu(4), s.bin(OpIMul, s.tU32, s.cu(12), i));
    const uint32_t vals[12] = {P[0], P[1], P[2], Pu[0], Pu[1], Pu[2], Pv[0], Pv[1], Pv[2], N[0], N[1], N[2]};
    for (uint32_t k = 0; k < 12; ++k) s.store_out(k ? s.bin(OpIAdd, s.tU32, base, s.cu(k)) : base, vals[k]);
  }
  C.op(OpBranch, {lEnd});
  s.label(lW1);
  {
    uint32_t base = s.bin(OpIAdd, s.tU32, s.cu(4), s.bin(OpIMul, s.tU32, s.cu(8), i));
    const uint32_t vals[8] = {P[0], P[1], P[2], one, N[0], N[1], N[2], zero};
    for (uint32_t k = 0; k < 8; ++k) s.store_out(k ? s.bin(OpIAdd, s.tU32, base, s.cu(k)) : base, vals[k]);
  }
  C.op(OpBranch, {lEnd});
  s.label(lEnd);
  C.op(OpReturn, {});
  C.op(OpFunctionEnd, {});

  std::vector<uint32_t> out;
  out.reserve(5 + s.head.w.size() + s.deco.w.size() + s.types.w.size() + s.code.w.size());
  out.insert(out.end(), {0x07230203u, 0x00010500u, 0u, s.next, 0u});
  for (W* p : {&s.head, &s.deco, &s.types, &s.code}) out.insert(out.end(), p->w.begin(), p->w.end());
  return out;
}

} // namespace s5
