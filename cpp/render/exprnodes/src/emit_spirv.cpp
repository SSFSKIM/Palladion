// The Vulkan target of the Kernel evaluator's modules (kernels.h): a second Target behind today's unchanged walker
// (walk_kernel, cpp/render/expr/src/codegen.h). It is today's SPIR-V target (cpp/render/expr/src/emit_spirv.cpp) with
// the interface changed and nothing else: abi.h's five buffers are five physical storage buffer addresses in a
// push-constant block, followed by the chunk (kernels.h ExprPush), and moved on to the record of the surface that the
// workgroup's unit belongs to, which it finds as bind.py's chunkUnit does (unit = base + y kFold + x, returning past the
// end); the invocation id the walker reads is that unit's (step = unit / n; id.x = (unit % n) 64 + the thread's index in
// its workgroup). Every arithmetic instruction, constant and control structure of the body is written exactly as there,
// and each result of floating-point arithmetic is decorated NoContraction (kernels.h).
#include <cstddef>

#include "palladion/render/exprnodes/frame_data.h"
#include "palladion/render/exprnodes/kernels.h"
#include "spirv_target.h"

namespace palladion::render::exprnodes {

namespace {

using namespace spirv;

// The block's members: the six addresses, then the chunk's words (kernels.h ExprPush).
enum : std::uint32_t { kJob, kLeaves, kAux, kUv, kOut, kTextures, kUnitBase, kUnitEnd, kFirst, kCount };

class Pushed final : public Body {
 public:
  explicit Pushed(bool textured) {
    glsl_ = id();
    tVoid_ = id(), tFn_ = id(), tBool_ = id(), tU32_ = id(), tF32_ = id(), tUV3_ = id();
    pBufU_ = id(), pBufF_ = id(), sPush_ = id(), pPush_ = id(), pPcBufU_ = id(), pPcBufF_ = id(), pPcU_ = id();
    pInUV3_ = id(), pFnF_ = id(), pFnU_ = id(), pFnB_ = id();
    vWg_ = id(), vLt_ = id(), vPush_ = id();
    fMain_ = id();

    Words& T = types_;
    T.op(OpTypeVoid, {tVoid_});
    T.op(OpTypeFunction, {tFn_, tVoid_});
    T.op(OpTypeBool, {tBool_});
    T.op(OpTypeInt, {tU32_, 32, 0});
    T.op(OpTypeFloat, {tF32_, 32});
    T.op(OpTypeVector, {tUV3_, tU32_, 3});
    T.op(OpTypePointer, {pBufU_, ScPhysicalStorageBuffer, tU32_});
    T.op(OpTypePointer, {pBufF_, ScPhysicalStorageBuffer, tF32_});
    T.op(OpTypeStruct, {sPush_, pBufU_, pBufF_, pBufU_, pBufF_, pBufU_, pBufU_, tU32_, tU32_, tU32_, tU32_});
    T.op(OpTypePointer, {pPush_, ScPushConstant, sPush_});
    T.op(OpTypePointer, {pPcBufU_, ScPushConstant, pBufU_});
    T.op(OpTypePointer, {pPcBufF_, ScPushConstant, pBufF_});
    T.op(OpTypePointer, {pPcU_, ScPushConstant, tU32_});
    T.op(OpTypePointer, {pInUV3_, ScInput, tUV3_});
    T.op(OpTypePointer, {pFnF_, ScFunction, tF32_});
    T.op(OpTypePointer, {pFnU_, ScFunction, tU32_});
    T.op(OpTypePointer, {pFnB_, ScFunction, tBool_});
    T.op(OpVariable, {pInUV3_, vWg_, ScInput});
    T.op(OpVariable, {pInUV3_, vLt_, ScInput});
    T.op(OpVariable, {pPush_, vPush_, ScPushConstant});

    Words& D = deco_;
    D.op(OpDecorate, {vWg_, DecBuiltIn, 26 /*WorkgroupId*/});
    D.op(OpDecorate, {vLt_, DecBuiltIn, 27 /*LocalInvocationId*/});
    D.op(OpDecorate, {pBufU_, DecArrayStride, 4});
    D.op(OpDecorate, {pBufF_, DecArrayStride, 4});
    D.op(OpDecorate, {sPush_, DecBlock});
    static constexpr std::uint32_t offsets[] = {0, 8, 16, 24, 32, 40, 48, 52, 56, 60};
    static_assert(offsetof(ExprPush, out) == 32 && offsetof(ExprPush, textures) == 40 && offsetof(ExprPush, unit_base) == 48 &&
                  offsetof(ExprPush, unit_end) == 52 && offsetof(ExprPush, first) == 56 && offsetof(ExprPush, count) == 60);
    for (std::uint32_t m = 0; m < 10; ++m) D.op(OpMemberDecorate, {sPush_, m, DecOffset, offsets[m]});

    code_.op(OpFunction, {tVoid_, fMain_, 0, tFn_});
    code_.op(OpLabel, {id()});
    const auto component = [&](std::uint32_t var, std::uint32_t k) {
      const std::uint32_t v = id();
      code_.op(OpLoad, {tUV3_, v, var});
      return inst(OpCompositeExtract, Ty::U, {v, k}).id;
    };
    const auto word = [&](std::uint32_t member) {
      const std::uint32_t p = id();
      code_.op(OpAccessChain, {pPcU_, p, vPush_, ulit(member).id});
      return inst(OpLoad, Ty::U, {p}).id;
    };
    // D21's chunk, one dispatch: the workgroup's unit, past the chunk's end returning, then today's id of its thread.
    const std::uint32_t row = inst(OpIMul, Ty::U, {component(vWg_, 1), ulit(kFold).id}).id;
    const std::uint32_t unit =
        inst(OpIAdd, Ty::U, {inst(OpIAdd, Ty::U, {word(kUnitBase), row}).id, component(vWg_, 0)}).id;
    return_if(un(Un::Not, inst(OpULessThan, Ty::B, {unit, word(kUnitEnd)})));
    for (std::uint32_t b = 0; b < abi::kBindingCount; ++b) {
      const bool f = b == kLeaves || b == kUv;
      const std::uint32_t p = id();
      code_.op(OpAccessChain, {f ? pPcBufF_ : pPcBufU_, p, vPush_, ulit(b).id});
      buf_[b] = id();
      code_.op(OpLoad, {f ? pBufF_ : pBufU_, buf_[b], p});
    }
    const std::uint32_t found = find(unit, word(kFirst), word(kCount));
    const auto advance = [&](Buf b, std::uint32_t words) {
      const bool f = b == Buf::Leaves || b == Buf::Uv;
      const std::uint32_t p = id();
      code_.op(OpPtrAccessChain, {f ? pBufF_ : pBufU_, p, buf_[int(b)], words});
      buf_[int(b)] = p;
    };
    advance(Buf::Job, inst(OpIMul, Ty::U, {found, ulit(kRecordWords).id}).id);
    const auto own = [&](std::size_t offset) { return load(Buf::Job, ulit(std::uint32_t(offset / 4))).id; };
    advance(Buf::Leaves, own(offsetof(Record, leaves)));
    advance(Buf::Aux, own(offsetof(Record, aux)));
    advance(Buf::Uv, own(offsetof(Record, uv)));
    if (textured) {
      const std::uint32_t p = id();
      code_.op(OpAccessChain, {pPcBufU_, p, vPush_, ulit(kTextures).id});
      handles_ = id();
      code_.op(OpLoad, {pBufU_, handles_, p});
      own_textures_ = own(offsetof(Record, textures));
    }
    const std::uint32_t at = inst(OpISub, Ty::U, {unit, own(offsetof(Record, first))}).id, n = own(offsetof(Record, main));
    const std::uint32_t group = inst(OpUMod, Ty::U, {at, n}).id;
    gid_[0] = inst(OpIAdd, Ty::U, {inst(OpIMul, Ty::U, {group, ulit(abi::kGroupSize).id}).id, component(vLt_, 0)}).id;
    gid_[1] = inst(OpUDiv, Ty::U, {at, n}).id;
    gid_[2] = ulit(0).id;
  }

  V gid(int k) override { return {gid_[k], Ty::U}; }

  /// As Slang has a DescriptorHandle: the image at the low word of the handle, among all the device's.
  std::uint32_t texel(V texture, V x, V y) override {
    if (!heap_) declare_heap();
    const std::uint32_t p = id(), q = id(), at = id(), image = id(), place = id(), r = id();
    const V from = inst(OpIAdd, Ty::U, {texture.id, own_textures_});
    code_.op(OpPtrAccessChain, {pBufU_, p, handles_, inst(OpIMul, Ty::U, {from.id, ulit(2).id}).id});
    code_.op(OpLoad, {tU32_, at, p, MemAligned, 4});
    code_.op(OpAccessChain, {pImage_, q, heap_, at});
    code_.op(OpLoad, {tImage_, image, q});
    code_.op(OpCompositeConstruct, {tUV2_, place, x.id, y.id});
    code_.op(OpImageFetch, {tFV4_, r, image, place, 2 /*Lod*/, ulit(0).id});
    return r;
  }
  V component(std::uint32_t texel, std::uint32_t k) override { return inst(OpCompositeExtract, Ty::F, {texel, k}); }

  std::vector<std::uint32_t> module() {
    code_.op(OpReturn, {});
    code_.op(OpFunctionEnd, {});
    Words head;
    head.op(OpCapability, {CapShader});
    head.op(OpCapability, {CapPhysicalStorageBufferAddresses});
    if (heap_) head.op(OpCapability, {CapRuntimeDescriptorArray});
    {
      std::vector<std::uint32_t> name = string_words("GLSL.std.450");
      head.w.push_back(OpExtInstImport | static_cast<std::uint32_t>(2 + name.size()) << 16);
      head.w.push_back(glsl_);
      head.w.insert(head.w.end(), name.begin(), name.end());
    }
    head.op(OpMemoryModel, {AddrPhysicalStorageBuffer64, 1 /*GLSL450*/});
    {
      std::vector<std::uint32_t> ep = {5 /*GLCompute*/, fMain_};
      std::vector<std::uint32_t> name = string_words(kKernelEntry);
      ep.insert(ep.end(), name.begin(), name.end());
      ep.push_back(vWg_);
      ep.push_back(vLt_);
      ep.push_back(vPush_);
      if (heap_) ep.push_back(heap_);
      head.w.push_back(OpEntryPoint | static_cast<std::uint32_t>(ep.size() + 1) << 16);
      head.w.insert(head.w.end(), ep.begin(), ep.end());
    }
    head.op(OpExecutionMode, {fMain_, 17 /*LocalSize*/, abi::kGroupSize, 1, 1});

    // The function's variables belong in its first block, after its label.
    std::vector<std::uint32_t> fn = code_.w;
    const std::size_t first_label_end = 5 /*OpFunction*/ + 2 /*OpLabel*/;
    fn.insert(fn.begin() + static_cast<std::ptrdiff_t>(first_label_end), vars_.w.begin(), vars_.w.end());

    std::vector<std::uint32_t> out = {0x07230203u, 0x00010500u, 0u, next_, 0u};
    for (const Words* p : {&head, &deco_, &types_}) out.insert(out.end(), p->w.begin(), p->w.end());
    out.insert(out.end(), fn.begin(), fn.end());
    return out;
  }

 private:
  static constexpr std::uint32_t kRecordWords = sizeof(Record) / 4;

  // The last of the `count` records from `first` on whose first unit is not past `unit`: halving, so a node of one surface
  // reads nothing.
  std::uint32_t find(std::uint32_t unit, std::uint32_t first, std::uint32_t count) {
    const std::uint32_t at = id(), n = id();
    for (const auto& [var, from] : {std::pair{at, first}, std::pair{n, count}}) {
      vars_.op(OpVariable, {pFnU_, var, ScFunction});
      code_.op(OpStore, {var, from});
    }
    const std::uint32_t header = id(), check = id(), body = id(), cont = id(), merge = id();
    code_.op(OpBranch, {header});
    code_.op(OpLabel, {header});
    code_.op(OpLoopMerge, {merge, cont, 0});
    code_.op(OpBranch, {check});
    code_.op(OpLabel, {check});
    const V left = inst(OpLoad, Ty::U, {n});
    code_.op(OpBranchConditional, {inst(OpULessThan, Ty::B, {ulit(1).id, left.id}).id, body, merge});
    code_.op(OpLabel, {body});
    const V half = inst(OpUDiv, Ty::U, {left.id, ulit(2).id}), from = inst(OpLoad, Ty::U, {at});
    const V middle = inst(OpIAdd, Ty::U, {from.id, half.id});
    const V start = load(Buf::Job, inst(OpIAdd, Ty::U, {inst(OpIMul, Ty::U, {middle.id, ulit(kRecordWords).id}).id,
                                                        ulit(std::uint32_t(offsetof(Record, first) / 4)).id}));
    const V before = inst(OpULessThan, Ty::B, {unit, start.id});
    code_.op(OpStore, {at, sel(before, from, middle).id});
    code_.op(OpStore, {n, sel(before, half, inst(OpISub, Ty::U, {left.id, half.id})).id});
    code_.op(OpBranch, {cont});
    code_.op(OpLabel, {cont});
    code_.op(OpBranch, {header});
    code_.op(OpLabel, {merge});
    return inst(OpLoad, Ty::U, {at}).id;
  }

  void declare_heap() {
    tImage_ = id(), pImage_ = id(), heap_ = id(), tUV2_ = id(), tFV4_ = id();
    const std::uint32_t all = id(), all_at = id();
    types_.op(OpTypeVector, {tUV2_, tU32_, 2});
    types_.op(OpTypeVector, {tFV4_, tF32_, 4});
    types_.op(OpTypeImage, {tImage_, tF32_, 1 /*2D*/, 2, 0, 0, 1, 0});
    types_.op(OpTypePointer, {pImage_, ScUniformConstant, tImage_});
    types_.op(OpTypeRuntimeArray, {all, tImage_});
    types_.op(OpTypePointer, {all_at, ScUniformConstant, all});
    types_.op(OpVariable, {all_at, heap_, ScUniformConstant});
    deco_.op(OpDecorate, {heap_, DecDescriptorSet, 0});
    deco_.op(OpDecorate, {heap_, DecBinding, 2});
  }

  std::uint32_t tVoid_, tFn_, tUV3_, sPush_, pPush_, pPcBufU_, pPcBufF_, pPcU_, pInUV3_, vWg_, vLt_, vPush_, fMain_;
  std::uint32_t gid_[3] = {};
  std::uint32_t tImage_ = 0, pImage_ = 0, heap_ = 0, tUV2_ = 0, tFV4_ = 0, handles_ = 0, own_textures_ = 0;
};

}  // namespace

std::vector<std::uint32_t> kernel_spirv(const expr::Lowered& lowered, const expr::EmitOptions& options) {
  Pushed t(lowered.textures > 0);
  expr::detail::walk_kernel(lowered, options, t);
  return t.module();
}

}  // namespace palladion::render::exprnodes
