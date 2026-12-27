// The walker's SPIR-V (cpp/render/expr/src/codegen.h's Target), whatever module it goes into: a kernel of its own
// (emit_spirv.cpp) or a function of another's (place.cpp). Who derives has the types' ids, the four parts of the module and
// where the buffers are.
#pragma once
#include <bit>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <span>
#include <unordered_map>
#include <utility>
#include <vector>

#include "codegen.h"
#include "palladion/render/expr/abi.h"

namespace palladion::render::exprnodes::spirv {

using namespace expr;
using namespace expr::detail;

enum : std::uint32_t {
  OpExtInstImport = 11, OpExtInst = 12, OpMemoryModel = 14, OpEntryPoint = 15, OpExecutionMode = 16,
  OpCapability = 17, OpTypeVoid = 19, OpTypeBool = 20, OpTypeInt = 21, OpTypeFloat = 22, OpTypeVector = 23,
  OpTypeStruct = 30, OpTypePointer = 32, OpTypeFunction = 33, OpConstantTrue = 41,
  OpConstantFalse = 42, OpConstant = 43, OpFunction = 54, OpFunctionEnd = 56, OpVariable = 59, OpLoad = 61,
  OpStore = 62, OpAccessChain = 65, OpPtrAccessChain = 67, OpDecorate = 71, OpMemberDecorate = 72,
  OpCompositeExtract = 81, OpConvertFToU = 109, OpConvertUToF = 112, OpBitcast = 124, OpFNegate = 127, OpIAdd = 128, OpISub = 130, OpIMul = 132,
  OpUDiv = 134, OpUMod = 137, OpIsNan = 156, OpIsInf = 157, OpLogicalOr = 166, OpLogicalAnd = 167, OpLogicalNot = 168,
  OpSelect = 169, OpIEqual = 170, OpULessThan = 176, OpShiftRightLogical = 194, OpBitwiseXor = 198, OpBitwiseAnd = 199,
  OpINotEqual = 171, OpLoopMerge = 246, OpSelectionMerge = 247, OpLabel = 248, OpBranch = 249,
  OpBranchConditional = 250, OpReturn = 253, OpReturnValue = 254, OpFunctionParameter = 55, OpName = 5, OpMemberName = 6,
  OpCompositeConstruct = 80, OpTypeImage = 25, OpTypeRuntimeArray = 29, OpImageFetch = 95,
};
enum : std::uint32_t { DecBlock = 2, DecArrayStride = 6, DecBuiltIn = 11, DecBinding = 33, DecDescriptorSet = 34, DecOffset = 35, DecNoContraction = 42 };
enum : std::uint32_t { ScUniformConstant = 0, ScInput = 1, ScPushConstant = 9, ScFunction = 7, ScPhysicalStorageBuffer = 5349 };
enum : std::uint32_t { GlslFAbs = 4, GlslFMax = 40 };
enum : std::uint32_t { CapShader = 1, CapRuntimeDescriptorArray = 5302, CapPhysicalStorageBufferAddresses = 5347, AddrPhysicalStorageBuffer64 = 5348 };
enum : std::uint32_t { MemAligned = 2 };

struct Words {
  std::vector<std::uint32_t> w;
  void op(std::uint32_t opc, std::initializer_list<std::uint32_t> args) {
    w.push_back(opc | static_cast<std::uint32_t>(args.size() + 1) << 16);
    w.insert(w.end(), args);
  }
};

inline std::vector<std::uint32_t> string_words(const char* s) {
  std::vector<std::uint32_t> out((std::strlen(s) + 4) / 4, 0);
  std::memcpy(out.data(), s, std::strlen(s));
  return out;
}

class Body : public Target {
 public:
  V flit(float f) override {
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(f);
    auto it = fconst_.find(bits);
    if (it == fconst_.end()) {
      const std::uint32_t r = id();
      types_.op(OpConstant, {tF32_, r, bits});
      it = fconst_.emplace(bits, r).first;
    }
    return {it->second, Ty::F};
  }
  V ulit(std::uint32_t x) override {
    auto it = uconst_.find(x);
    if (it == uconst_.end()) {
      const std::uint32_t r = id();
      types_.op(OpConstant, {tU32_, r, x});
      it = uconst_.emplace(x, r).first;
    }
    return {it->second, Ty::U};
  }
  V blit(bool x) override {
    std::uint32_t& r = x ? true_ : false_;
    if (!r) {
      r = id();
      types_.op(x ? OpConstantTrue : OpConstantFalse, {tBool_, r});
    }
    return {r, Ty::B};
  }

  V un(Un op, V a) override {
    switch (op) {
      case Un::FNeg: return rounded(inst(OpFNegate, Ty::F, {a.id}));
      case Un::Not: return inst(OpLogicalNot, Ty::B, {a.id});
      case Un::IsNan: return inst(OpIsNan, Ty::B, {a.id});
      case Un::IsInf: return inst(OpIsInf, Ty::B, {a.id});
      case Un::SignBit: {
        const V bits = inst(OpBitcast, Ty::U, {a.id});
        const V hi = inst(OpShiftRightLogical, Ty::U, {bits.id, ulit(31).id});
        return inst(OpINotEqual, Ty::B, {hi.id, ulit(0).id});
      }
      case Un::FAbs: return ext(GlslFAbs, {a.id});
      case Un::UToF: return inst(OpConvertUToF, Ty::F, {a.id});
      case Un::FToU: return inst(OpConvertFToU, Ty::U, {a.id});
      case Un::FloatBits: return inst(OpBitcast, Ty::U, {a.id});
      case Un::BitsFloat: return inst(OpBitcast, Ty::F, {a.id});
    }
    return {};
  }

  V bin(Bin op, V a, V b) override {
    switch (op) {
      case Bin::FAdd: return core(ExprOp::Add, Ty::F, a, b);
      case Bin::FSub: return core(ExprOp::Sub, Ty::F, a, b);
      case Bin::FMul: return core(ExprOp::Mul, Ty::F, a, b);
      case Bin::FDiv: return core(ExprOp::Div, Ty::F, a, b);
      case Bin::FLt: return core(ExprOp::Lt, Ty::B, a, b);
      case Bin::FLe: return core(ExprOp::Le, Ty::B, a, b);
      case Bin::FEq: return core(ExprOp::Eq, Ty::B, a, b);
      case Bin::FMax: return ext(GlslFMax, {a.id, b.id});
      case Bin::And: return core(ExprOp::And, Ty::B, a, b);
      case Bin::Or: return core(ExprOp::Or, Ty::B, a, b);
      case Bin::IAdd: return inst(OpIAdd, Ty::U, {a.id, b.id});
      case Bin::IMul: return inst(OpIMul, Ty::U, {a.id, b.id});
      case Bin::UDiv: return inst(OpUDiv, Ty::U, {a.id, b.id});
      case Bin::UMod: return inst(OpUMod, Ty::U, {a.id, b.id});
      case Bin::ULt: return inst(OpULessThan, Ty::B, {a.id, b.id});
      case Bin::UEq: return inst(OpIEqual, Ty::B, {a.id, b.id});
      case Bin::Xor: return inst(OpBitwiseXor, Ty::U, {a.id, b.id});
      case Bin::Shr: return inst(OpShiftRightLogical, Ty::U, {a.id, b.id});
    }
    return {};
  }

  V call(ExprOp op, V a, V b) override {
    const LowerRow* row = find_lowering(static_cast<std::uint32_t>(op));
    if (b) return ext(row->spirv, {a.id, b.id});
    return ext(row->spirv, {a.id});
  }

  V sel(V c, V a, V b) override { return inst(OpSelect, a.ty, {c.id, a.id, b.id}); }

  // Loads and stores through the block's addresses: element `index` of the buffer, aligned to its 4-byte scalar.
  V load(Buf buf, V index) override {
    const bool f = buf == Buf::Leaves || buf == Buf::Uv;
    const std::uint32_t p = id();
    code_.op(OpPtrAccessChain, {f ? pBufF_ : pBufU_, p, buf_[static_cast<int>(buf)], index.id});
    return inst(OpLoad, f ? Ty::F : Ty::U, {p, MemAligned, 4});
  }
  void store(V index, V value) override {
    const std::uint32_t p = id();
    code_.op(OpPtrAccessChain, {pBufU_, p, buf_[static_cast<int>(Buf::Out)], index.id});
    code_.op(OpStore, {p, value.id, MemAligned, 4});
  }
  void return_if(V c) override {
    const std::uint32_t ret = id(), cont = id();
    code_.op(OpSelectionMerge, {cont, 0});
    code_.op(OpBranchConditional, {c.id, ret, cont});
    code_.op(OpLabel, {ret});
    code_.op(OpReturn, {});
    code_.op(OpLabel, {cont});
  }

  std::vector<V> loop_begin(std::uint32_t trips, std::span<const V> init, V& index) override {
    Loop l;
    for (const V& v : init) {
      const std::uint32_t var = id();
      vars_.op(OpVariable, {ptr_fn(v.ty), var, ScFunction});
      code_.op(OpStore, {var, v.id});
      l.vars.push_back({var, v.ty});
    }
    l.counter = id();
    vars_.op(OpVariable, {pFnU_, l.counter, ScFunction});
    code_.op(OpStore, {l.counter, ulit(0).id});
    l.header = id(), l.check = id(), l.body = id(), l.cont = id(), l.merge = id();
    code_.op(OpBranch, {l.header});
    code_.op(OpLabel, {l.header});
    code_.op(OpLoopMerge, {l.merge, l.cont, 0});
    code_.op(OpBranch, {l.check});
    code_.op(OpLabel, {l.check});
    const V k = inst(OpLoad, Ty::U, {l.counter});
    const V go = inst(OpULessThan, Ty::B, {k.id, ulit(trips).id});
    code_.op(OpBranchConditional, {go.id, l.body, l.merge});
    code_.op(OpLabel, {l.body});
    std::vector<V> st;
    for (const auto& [var, ty] : l.vars) st.push_back(inst(OpLoad, ty, {var}));
    index = inst(OpConvertUToF, Ty::F, {inst(OpLoad, Ty::U, {l.counter}).id});
    loops_.push_back(l);
    return st;
  }

  std::vector<V> loop_end(std::span<const V> updates) override {
    const Loop l = loops_.back();
    loops_.pop_back();
    for (std::size_t j = 0; j < updates.size(); ++j) code_.op(OpStore, {l.vars[j].first, updates[j].id});
    code_.op(OpBranch, {l.cont});
    code_.op(OpLabel, {l.cont});
    const V k = inst(OpLoad, Ty::U, {l.counter});
    code_.op(OpStore, {l.counter, inst(OpIAdd, Ty::U, {k.id, ulit(1).id}).id});
    code_.op(OpBranch, {l.header});
    code_.op(OpLabel, {l.merge});
    std::vector<V> out;
    for (const auto& [var, ty] : l.vars) out.push_back(inst(OpLoad, ty, {var}));
    return out;
  }

 protected:
  struct Loop {
    std::vector<std::pair<std::uint32_t, Ty>> vars;
    std::uint32_t counter = 0, header = 0, check = 0, body = 0, cont = 0, merge = 0;
  };

  std::uint32_t id() { return next_++; }
  std::uint32_t type(Ty t) const { return t == Ty::F ? tF32_ : t == Ty::B ? tBool_ : tU32_; }
  std::uint32_t ptr_fn(Ty t) const { return t == Ty::F ? pFnF_ : t == Ty::B ? pFnB_ : pFnU_; }
  V inst(std::uint32_t opc, Ty t, std::initializer_list<std::uint32_t> args) {
    const std::uint32_t r = id();
    code_.w.push_back(opc | static_cast<std::uint32_t>(args.size() + 3) << 16);
    code_.w.push_back(type(t));
    code_.w.push_back(r);
    code_.w.insert(code_.w.end(), args);
    return {r, t};
  }
  // The core arithmetic: rounded once an operation, and never two as one (kernels.h).
  V rounded(V v) {
    if (v.ty == Ty::F) deco_.op(OpDecorate, {v.id, DecNoContraction});
    return v;
  }
  V core(ExprOp op, Ty t, V a, V b) { return rounded(inst(find_lowering(static_cast<std::uint32_t>(op))->spirv, t, {a.id, b.id})); }
  V ext(std::uint32_t instr, std::initializer_list<std::uint32_t> args) {
    const std::uint32_t r = id();
    code_.w.push_back(OpExtInst | static_cast<std::uint32_t>(args.size() + 5) << 16);
    code_.w.insert(code_.w.end(), {tF32_, r, glsl_, instr});
    code_.w.insert(code_.w.end(), args);
    return {r, Ty::F};
  }

  std::uint32_t next_ = 1;
  std::uint32_t glsl_ = 0, tBool_ = 0, tU32_ = 0, tF32_ = 0, pBufU_ = 0, pBufF_ = 0;
  std::uint32_t pFnF_ = 0, pFnU_ = 0, pFnB_ = 0;
  std::uint32_t buf_[abi::kBindingCount] = {};
  std::uint32_t true_ = 0, false_ = 0;
  Words deco_, types_, code_, vars_;
  std::unordered_map<std::uint32_t, std::uint32_t> fconst_, uconst_;
  std::vector<Loop> loops_;
};

}  // namespace palladion::render::exprnodes::spirv
