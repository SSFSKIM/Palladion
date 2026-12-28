#include "palladion/shaderc/spirv.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <utility>

#include "pointers.h"
#include "palladion/shaderc/pushed.h"

#define SPV_ENABLE_UTILITY_CODE
#include <spirv/unified1/spirv.hpp>
#include <spirv/unified1/GLSL.std.450.h>

namespace palladion::shaderc {
namespace {

std::string string_at(std::span<const std::uint32_t> w) {
  const char* c = reinterpret_cast<const char*>(w.data());
  return std::string(c, ::strnlen(c, w.size() * 4));
}

}  // namespace

std::optional<Module> parse(std::span<const std::uint32_t> words, Fault& error, bool far) {
  Module m;
  const auto refuse = [&](std::string what, const Instruction* at = nullptr) {
    error = {at && at->file ? Place{m.strings[at->file], at->line} : Place{}, std::move(what)};
    return std::nullopt;
  };
  if (words.size() < 5 || words[0] != spv::MagicNumber) return refuse("is no SPIR-V");
  m.words.assign(words.begin(), words.end());
  const std::uint32_t bound = m.words[3];
  if (bound > (1u << 24)) return refuse("is no SPIR-V");
  m.types.resize(bound);
  m.constants.resize(bound);
  m.names.resize(bound);
  m.strings.resize(bound);
  m.type_of.resize(bound);
  m.where.assign(bound, -1);
  m.decorations.resize(bound);
  std::uint32_t file = 0, line = 0;
  std::vector<std::uint8_t> wide;  // types made of numbers that have not 32 bits, and how many
  const auto width = [&](std::uint32_t bits) { return "computes in numbers of " + std::to_string(bits) + " bits; a package's shader has float, int, uint and bool, of 32"; };
  for (std::size_t i = 5; i < m.words.size();) {
    const std::uint32_t n = m.words[i] >> 16;
    Instruction x;
    x.op = std::uint16_t(m.words[i] & 0xffff);
    if (!n || i + n > m.words.size()) return refuse("is no SPIR-V");
    std::uint32_t at = std::uint32_t(i) + 1;
    bool result = false, type = false;
    spv::HasResultAndType(spv::Op(x.op), &result, &type);
    if (type) x.type = m.words[at++];
    if (result) x.result = m.words[at++];
    x.at = at;
    x.count = std::uint32_t(i + n - at);
    x.file = file;
    x.line = line;
    i += n;
    if (x.result >= bound || x.type >= bound) return refuse("is no SPIR-V");
    const std::span<const std::uint32_t> o = m.operands(x);
    if (x.result) {
      m.where[x.result] = std::int64_t(m.instructions.size());
      m.type_of[x.result] = x.type;
    }
    const auto leaves = [&](std::uint32_t t) { return m.types[t].leaves; };
    Type t;
    switch (spv::Op(x.op)) {
      case spv::OpLine:
        file = o[0];
        line = o[1];
        break;
      case spv::OpNoLine: file = line = 0; break;
      case spv::OpLabel: break;
      case spv::OpFunctionEnd: file = line = 0; break;
      case spv::OpString: {
        m.strings[x.result] = string_at(o);
        break;
      }
      case spv::OpName: m.names[o[0]] = string_at(o.subspan(1)); break;
      case spv::OpDecorate: m.decorations[o[0]].push_back({o[1], o.size() > 2 ? o[2] : 0}); break;
      case spv::OpExtInstImport:
        if (string_at(o) == "GLSL.std.450") m.standard = x.result;
        break;
      case spv::OpEntryPoint: m.entry = o[1]; break;
      case spv::OpExecutionMode:
        if (o[1] == spv::ExecutionModeLocalSize) m.group = {o[2], o[3], o[4]};
        break;
      case spv::OpTypeVoid: t.kind = Type::Void; break;
      case spv::OpTypeBool: t.kind = Type::Bool, t.leaves = 1; break;
      case spv::OpTypeInt:
      case spv::OpTypeFloat:
        t.kind = x.op == spv::OpTypeInt ? Type::Int : Type::Float;
        t.width = o[0];
        t.is_signed = x.op == spv::OpTypeInt && o[1];
        t.leaves = 1;
        if (t.width != 32 && !far) wide.resize(bound), wide[x.result] = std::uint8_t(t.width);
        break;
      case spv::OpTypeVector: t.kind = Type::Vector, t.of = o[0], t.count = o[1], t.leaves = o[1] * leaves(o[0]); break;
      case spv::OpTypeMatrix: t.kind = Type::Matrix, t.of = o[0], t.count = o[1], t.leaves = o[1] * leaves(o[0]); break;
      case spv::OpTypeArray:
        t.kind = Type::Array, t.of = o[0], t.count = m.constants[o[1]].empty() ? 0 : m.constants[o[1]][0];
        if (std::uint64_t(t.count) * leaves(o[0]) > (1u << 20)) return refuse("holds an array of " + std::to_string(t.count) + " elements; a larger table is a texture");
        t.leaves = t.count * leaves(o[0]);
        break;
      case spv::OpTypeRuntimeArray: t.kind = Type::RuntimeArray, t.of = o[0]; break;
      case spv::OpTypeStruct:
        t.kind = Type::Struct;
        for (const std::uint32_t k : o) t.members.push_back(k), t.leaves += leaves(k);
        t.count = std::uint32_t(o.size());
        break;
      case spv::OpTypePointer: t.kind = Type::Pointer, t.storage = o[0], t.of = o[1], t.leaves = 1; break;
      case spv::OpTypeFunction: t.kind = Type::Function, t.of = o[0]; break;
      case spv::OpTypeImage: t.kind = Type::Image, t.of = o[0], t.count = o[1], t.storage = o[5], t.leaves = 1; break;
      case spv::OpTypeSampler: t.kind = Type::Sampler, t.leaves = 1; break;
      case spv::OpTypeSampledImage: t.kind = Type::SampledImage, t.of = o[0], t.leaves = 2; break;
      case spv::OpConstantTrue: m.constants[x.result] = {1}; break;
      case spv::OpConstantFalse: m.constants[x.result] = {0}; break;
      case spv::OpConstant: m.constants[x.result] = {o[0]}; break;
      case spv::OpConstantNull: m.constants[x.result].assign(leaves(x.type), 0); break;
      case spv::OpConstantComposite: {
        auto& c = m.constants[x.result];
        for (const std::uint32_t k : o) c.insert(c.end(), m.constants[k].begin(), m.constants[k].end());
        if (c.size() != leaves(x.type)) c.clear();  // of a value never set, which is no constant
        break;
      }
      default: break;
    }
    if (!wide.empty()) {
      if ((t.kind == Type::Vector || t.kind == Type::Matrix || t.kind == Type::Array) && wide[t.of]) wide[x.result] = wide[t.of];
      if (x.type && wide[x.type] && x.line) return refuse(width(wide[x.type]), &x);
    }
    if (t.kind != Type::None) m.types[x.result] = std::move(t);
    m.instructions.push_back(x);
  }
  if (const auto w = std::find_if(wide.begin(), wide.end(), [](std::uint8_t b) { return b != 0; }); w != wide.end()) return refuse(width(*w));
  if (!m.entry || m.where[m.entry] < 0) return refuse("has no entry point");
  return m;
}

// ---- What a shader may do -----------------------------------------------------------------------------------------

namespace {

const std::set<std::uint32_t>& allowed_ops() {
  using namespace spv;
  static const std::set<std::uint32_t> ops = {
      OpUndef, OpExtInst, OpFunctionParameter, OpFunction, OpFunctionEnd, OpFunctionCall, OpVariable, OpLoad, OpStore, OpAccessChain,
      OpInBoundsAccessChain, OpVectorExtractDynamic, OpVectorInsertDynamic, OpVectorShuffle, OpCompositeConstruct, OpCompositeExtract,
      OpCompositeInsert, OpCopyObject, OpCopyLogical, OpTranspose, OpSampledImage, OpImage, OpImageSampleExplicitLod, OpImageFetch,
      OpImageGather, OpImageRead, OpImageWrite, OpImageQuerySizeLod, OpImageQuerySize, OpImageQueryLevels, OpConvertFToU, OpConvertFToS,
      OpConvertSToF, OpConvertUToF, OpBitcast, OpSNegate, OpFNegate, OpIAdd, OpFAdd, OpISub, OpFSub, OpIMul, OpFMul, OpUDiv, OpSDiv, OpFDiv,
      OpUMod, OpSRem, OpSMod, OpFRem, OpFMod, OpVectorTimesScalar, OpMatrixTimesScalar, OpVectorTimesMatrix, OpMatrixTimesVector,
      OpMatrixTimesMatrix, OpOuterProduct, OpDot, OpIAddCarry, OpISubBorrow, OpUMulExtended, OpSMulExtended, OpAny, OpAll, OpIsNan, OpIsInf,
      OpLogicalEqual, OpLogicalNotEqual, OpLogicalOr, OpLogicalAnd, OpLogicalNot, OpSelect, OpIEqual, OpINotEqual, OpUGreaterThan, OpSGreaterThan,
      OpUGreaterThanEqual, OpSGreaterThanEqual, OpULessThan, OpSLessThan, OpULessThanEqual, OpSLessThanEqual, OpFOrdEqual, OpFUnordEqual,
      OpFOrdNotEqual, OpFUnordNotEqual, OpFOrdLessThan, OpFUnordLessThan, OpFOrdGreaterThan, OpFUnordGreaterThan, OpFOrdLessThanEqual,
      OpFUnordLessThanEqual, OpFOrdGreaterThanEqual, OpFUnordGreaterThanEqual, OpShiftRightLogical, OpShiftRightArithmetic, OpShiftLeftLogical,
      OpBitwiseOr, OpBitwiseXor, OpBitwiseAnd, OpNot, OpBitFieldInsert, OpBitFieldSExtract, OpBitFieldUExtract, OpBitReverse, OpBitCount, OpPhi,
      OpLoopMerge, OpSelectionMerge, OpLabel, OpBranch, OpBranchConditional, OpSwitch, OpReturn, OpReturnValue, OpUnreachable, OpLine, OpNoLine,
      OpNop};
  return ops;
}

// What the standard's functions may be: all of 32 bits but those that read a neighbour (Interpolate*).
bool allowed_function(std::uint32_t f) { return f && f <= GLSLstd450NClamp && !(f >= GLSLstd450InterpolateAtCentroid && f <= GLSLstd450InterpolateAtOffset) && f != GLSLstd450PackDouble2x32 && f != GLSLstd450UnpackDouble2x32 && f != GLSLstd450IMix; }

std::string about(std::uint32_t op) {
  using namespace spv;
  if ((op >= OpDPdx && op <= OpFwidthCoarse) || op == OpImageSampleImplicitLod || op == OpImageQueryLod)
    return "takes a derivative (ddx, Sample), and neighbouring pixels are not together where it runs; what a pixel covers is passed in, for SampleGrad or resolved()";
  if ((op >= OpAtomicLoad && op <= OpAtomicXor) || op == OpControlBarrier || op == OpMemoryBarrier || op == OpImageTexelPointer)
    return "shares memory between pixels (an atomic operation or a barrier); a pixel's result may depend on its arguments alone";
  if ((op >= OpGroupNonUniformElect && op <= OpGroupNonUniformQuadSwap) || (op >= OpSubgroupBallotKHR && op <= OpSubgroupReadInvocationKHR))
    return "asks what other pixels of its group hold (a Wave or Quad function), which differs between devices";
  if (op == OpKill || op == OpTerminateInvocation || op == OpDemoteToHelperInvocation) return "discards its pixel; it has to return a value";
  return std::string("does what no package's shader may (SPIR-V's ") + OpToString(Op(op)) + ")";
}

/// What is known of each scalar without running it: which of these it may be.
enum Known : std::uint8_t { kNumber = 1, kHandle = 2, kNever = 4 };

/// A scalar. kNever alone: it was never set, or is made of one that was not. That is no fault by itself, for the compiler
/// leaves such parts of a vector where nobody uses them; it is one where a branch, an address or the result hangs on it, and
/// is told where the shader first computed with it.
struct Scalar {
  std::uint8_t may = 0;
  std::uint32_t first = 0;  // of what is made of one never set, the instruction that first computed with that, plus 1
  Scalar(std::uint8_t m = 0, std::uint32_t f = 0) : may(m), first(f) {}
  bool never() const { return may == kNever; }
};

class Scan {
 public:
  Scan(const Module& m, const Given& g) : m_(m), g_(g), values_(m.where.size()), memory_(m.where.size()), pointers_(m.where.size()) {}

  std::vector<Fault> run() {
    globals();
    for (const Instruction& i : m_.instructions) {
      author_line(i);
      if (i.op == spv::OpFunction) in_code_ = true;
      if (!in_code_) continue;
      if (!allowed_ops().count(i.op)) say(about(i.op));
      if (i.op == spv::OpExtInst && m_.operands(i)[0] == m_.standard && !allowed_function(m_.operands(i)[1]))
        say("calls a function no package's shader may (GLSL.std.450's " + std::to_string(m_.operands(i)[1]) + ")");
    }
    if (!faults_.empty()) return faults_;  // what follows reads the operations it knows
    const auto code = std::span(m_.instructions).subspan(std::size_t(std::find_if(m_.instructions.begin(), m_.instructions.end(), [](const Instruction& i) { return i.op == spv::OpFunction; }) - m_.instructions.begin()));
    for (bool more = true; std::exchange(more, false);)
      for (const Instruction& i : code) more |= step(i, false);
    Place last;
    for (const Instruction& i : code) {
      author_line(i);
      if (at_.line != last.line || at_.file != last.file) last = at_, authors_.emplace_back(index_of(i), at_);
    }
    for (const Instruction& i : code) {
      author_line(i);
      step(i, true);
    }
    return faults_;
  }
  std::vector<std::set<Pointer>> pointers() && { return std::move(pointers_); }

 private:
  using Set = std::vector<Scalar>;
  std::uint32_t index_of(const Instruction& i) const { return std::uint32_t(&i - m_.instructions.data()); }
  void author_line(const Instruction& i) {
    if (i.op == spv::OpFunction) at_ = {};
    if (i.file && !g_.is_engines(m_.strings[i.file]))
      at_ = {m_.strings[i.file], i.line};
  }
  void say(std::string what) {
    for (const Fault& f : faults_)
      if (f.what == what && f.at.file == at_.file && f.at.line == at_.line) return;
    faults_.push_back({at_, std::move(what)});
  }
  void say_never(Scalar s) {
    const Place here = at_;
    if (s.first)  // the author's line that instruction stands in
      if (const auto after = std::upper_bound(authors_.begin(), authors_.end(), s.first - 1, [](std::uint32_t k, const auto& a) { return k < a.first; }); after != authors_.begin() && std::prev(after)->second.line)
        at_ = std::prev(after)->second;
    say("reads a value that was never set, wherever it comes to this line");
    at_ = here;
  }

  void globals() {
    using namespace spv;
    for (const Instruction& i : m_.instructions) {
      if (i.op == OpFunction) break;
      if (i.op == OpCapability) {
        // Named by an operation or a type below where that is the author's; the rest are what the wrapper needs.
        static const std::set<std::uint32_t> known = {CapabilityMatrix, CapabilityShader, CapabilityImageQuery, CapabilityImageGatherExtended,
                                                      CapabilityStorageImageReadWithoutFormat, CapabilityStorageImageWriteWithoutFormat,
                                                      CapabilityShaderNonUniform, CapabilityRuntimeDescriptorArray,
                                                      CapabilitySampledImageArrayNonUniformIndexing};
        const std::uint32_t c = m_.operands(i)[0];
        if (!known.count(c) && c != CapabilityDerivativeControl && c != CapabilityGroupNonUniform && c != CapabilityDemoteToHelperInvocation &&
            !(c >= CapabilityGroupNonUniform && c <= CapabilityGroupNonUniformQuad) && c != CapabilityComputeDerivativeGroupQuadsKHR &&
            c != CapabilityComputeDerivativeGroupLinearKHR)
          say(std::string("asks the device for what no package's shader may (SPIR-V's ") + CapabilityToString(Capability(c)) + ")");
      }
      if (i.op == OpTypeImage && (m_.operands(i)[1] != Dim2D || m_.operands(i)[3] || m_.operands(i)[4]))
        say("reads a texture that is not Tex2D or Tex2DUint");
      if (i.op == OpUndef || i.op == OpConstantComposite) {
        Set s(m_.types[i.type].leaves, i.op == OpUndef ? kNever : kNumber);
        if (i.op == OpConstantComposite && m_.constants[i.result].empty()) construct(i, s);
        values_[i.result] = s;
      } else if (!m_.constants[i.result].empty()) {
        values_[i.result] = Set(m_.constants[i.result].size(), kNumber);
      }
      if (i.op != OpVariable) continue;
      const std::uint32_t storage = m_.operands(i)[0], of = m_.types[i.type].of;
      const std::string name = m_.names[i.result].empty() ? "a variable" : "\"" + m_.names[i.result] + "\"";
      Set s(m_.types[of].leaves, kNumber);
      switch (storage) {
        case StorageClassPushConstant:
          for (std::uint32_t k = g_.handles_from; k < std::min<std::uint32_t>(g_.handles_to, std::uint32_t(s.size())); ++k) s[k] = kHandle;
          if (std::exchange(pushed_, true)) say("holds " + name + ", a parameter of its own; everything it is given is a field of Params");
          break;
        case StorageClassInput: {
          const auto& d = m_.decorations[i.result];
          if (d.empty() || d[0][0] != DecorationBuiltIn || d[0][1] != BuiltInGlobalInvocationId) say("reads " + name + ", which it was not given");
          break;
        }
        case StorageClassUniformConstant:
          if (m_.names[i.result] != "__slang_resource_heap" || m_.types[of].kind != Type::RuntimeArray)
            say("holds " + name + ", a texture, buffer or sampler of its own; a texture or a sampler is a field of Params");
          break;
        case StorageClassPrivate: s.assign(s.size(), m_.operands(i).size() > 1 ? kNumber : kNever); break;
        case StorageClassWorkgroup: say("holds " + name + ", which is groupshared; a pixel's result may depend on its arguments alone"); break;
        default: say("holds " + name + ", memory of its own; everything it is given is a field of Params");
      }
      memory_[i.result] = std::move(s);
      pointers_[i.result] = {{i.result, 0}};
    }
  }

  void construct(const Instruction& i, Set& out) {
    out.clear();
    for (const std::uint32_t k : m_.operands(i)) out.insert(out.end(), values_[k].begin(), values_[k].end());
    out.resize(m_.types[i.type].leaves, 0);
  }

  // The leaves constant indices lead to, and the type there.
  std::pair<std::uint32_t, std::uint32_t> along(std::uint32_t type, std::span<const std::uint32_t> path) const {
    std::uint32_t leaf = 0;
    for (const std::uint32_t k : path) {
      const Type& t = m_.types[type];
      if (t.kind == Type::Struct) {
        for (std::uint32_t j = 0; j < k; ++j) leaf += m_.types[t.members[j]].leaves;
        type = t.members[k];
      } else {
        leaf += k * m_.types[t.of].leaves;
        type = t.of;
      }
    }
    return {leaf, type};
  }

  static bool add(Scalar& into, Scalar from) {
    const Scalar both(into.may | from.may, into.first ? into.first : from.first);
    const bool more = both.may != into.may || both.first != into.first;
    into = both;
    return more;
  }
  bool merge(Set& into, const Set& from) {
    bool more = into.size() < from.size();
    if (more) into.resize(from.size(), 0);
    for (std::size_t k = 0; k < from.size(); ++k) more |= add(into[k], from[k]);
    return more;
  }

  Set load(const std::set<Pointer>& from, std::uint32_t leaves) const {
    Set s(leaves, 0);
    for (const Pointer& p : from)
      for (std::uint32_t k = 0; k < leaves && p.leaf + k < memory_[p.variable].size(); ++k) add(s[k], memory_[p.variable][p.leaf + k]);
    return s;
  }

  // One instruction's effect on what is known; with `judge`, whether it may be given what it is.
  bool step(const Instruction& i, bool judge) {
    using namespace spv;
    const auto o = m_.operands(i);
    if (i.op == OpFunction) function_ = i.result, parameter_ = 0;
    const auto number = [&](std::uint32_t id) {
      if (!judge) return;
      for (const Scalar k : values_[id]) {
        if (k.may & kHandle) return say(kBits);
        if (k.never()) return say_never(k);
      }
    };
    const auto handle = [&](std::uint32_t id) {
      if (!judge) return;
      for (const Scalar k : values_[id])
        if (k.may != kHandle) return say("reads a texture or a sampler whose handle is not simply a field of Params: it was made of numbers or kept in an array");
    };
    const auto is = [&](Set s) { return merge(values_[i.result], s); };
    switch (Op(i.op)) {
      case OpFunctionParameter: {
        params_[function_].resize(std::max<std::size_t>(params_[function_].size(), parameter_ + 1));
        params_[function_][parameter_++] = i.result;
        return false;
      }
      case OpFunctionCall: {
        bool more = false;
        const auto& to = params_[o[0]];
        for (std::size_t k = 0; k < to.size() && k + 1 < o.size(); ++k) {
          more |= merge(values_[to[k]], values_[o[k + 1]]);
          const std::size_t had = pointers_[to[k]].size();
          pointers_[to[k]].insert(pointers_[o[k + 1]].begin(), pointers_[o[k + 1]].end());
          more |= pointers_[to[k]].size() != had;
        }
        return is(values_[o[0]]) || more;
      }
      case OpReturnValue: return merge(values_[function_], values_[o[0]]);
      case OpVariable:
        if (o[0] == StorageClassFunction && memory_[i.result].empty()) {
          memory_[i.result].assign(m_.types[m_.types[i.type].of].leaves, kNever);
          if (o.size() > 1) memory_[i.result] = values_[o[1]];
          pointers_[i.result] = {{i.result, 0}};
          return true;
        }
        return false;
      case OpAccessChain:
      case OpInBoundsAccessChain: {
        const Instruction& base = m_.instructions[std::size_t(m_.where[o[0]])];
        if (m_.types[base.type].storage == StorageClassUniformConstant) {
          handle(o[1]);
          return is({kHandle});
        }
        std::set<Pointer> at = pointers_[o[0]];
        std::uint32_t type = m_.types[m_.type_of[o[0]]].of;
        for (const std::uint32_t index : o.subspan(1)) {
          const auto& c = m_.constants[index];
          const std::uint32_t count = std::max(m_.types[type].count, 1u);
          std::set<Pointer> next;
          std::uint32_t inner = type;
          for (std::uint32_t k = c.empty() ? 0 : c[0]; k < (c.empty() ? count : c[0] + 1); ++k) {
            const auto [leaf, t] = along(type, std::array{k});
            inner = t;
            for (const Pointer& p : at) next.insert({p.variable, p.leaf + leaf});
          }
          if (c.empty()) number(index);
          at = std::move(next);
          type = inner;
        }
        const bool more = at != pointers_[i.result];
        pointers_[i.result] = std::move(at);
        return more;
      }
      case OpLoad: {
        const std::uint32_t s = m_.types[m_.type_of[o[0]]].storage;
        return is(s == StorageClassUniformConstant ? Set(m_.types[i.type].leaves, kHandle) : load(pointers_[o[0]], m_.types[i.type].leaves));
      }
      case OpStore: {
        bool more = false;
        const Set& v = values_[o[1]];
        for (const Pointer& p : pointers_[o[0]]) {
          Set& to = memory_[p.variable];
          for (std::size_t k = 0; k < v.size() && p.leaf + k < to.size(); ++k) more |= add(to[p.leaf + k], v[k]);
        }
        return more;
      }
      case OpPhi: {
        bool more = false;
        for (std::size_t k = 0; k + 1 < o.size(); k += 2) more |= is(values_[o[k]]);
        return more;
      }
      case OpSelect: {
        const Set& by = values_[o[0]];
        Set s(m_.types[i.type].leaves);
        for (std::size_t k = 0; k < s.size(); ++k) {
          const Scalar c = by.empty() ? Scalar{} : by[by.size() == 1 ? 0 : k % by.size()];
          if (c.may & kHandle && judge) say(kBits);
          if (c.never()) {
            s[k] = made_of(c, i);
            continue;
          }
          for (const std::uint32_t id : o.subspan(1))
            if (k < values_[id].size()) add(s[k], values_[id][k]);
        }
        return is(s);
      }
      case OpCopyObject:
      case OpCopyLogical: return is(values_[o[0]]);
      case OpUndef: return is(Set(m_.types[i.type].leaves, kNever));
      case OpCompositeConstruct: {
        Set s;
        construct(i, s);
        return is(s);
      }
      case OpCompositeExtract: {
        const auto [leaf, t] = along(m_.type_of[o[0]], o.subspan(1));
        const Set& v = values_[o[0]];
        Set s(m_.types[t].leaves, 0);
        for (std::size_t k = 0; k < s.size() && leaf + k < v.size(); ++k) s[k] = v[leaf + k];
        return is(s);
      }
      case OpCompositeInsert: {
        const std::uint32_t leaf = along(i.type, o.subspan(2)).first;
        Set s = values_[o[1]];
        s.resize(m_.types[i.type].leaves, 0);
        for (std::size_t k = 0; k < values_[o[0]].size(); ++k) s[leaf + k] = values_[o[0]][k];
        return is(s);
      }
      case OpVectorShuffle: {
        Set both = values_[o[0]];
        both.resize(m_.types[m_.type_of[o[0]]].leaves, 0);
        Set right = values_[o[1]];
        right.resize(m_.types[m_.type_of[o[1]]].leaves, 0);
        both.insert(both.end(), right.begin(), right.end());
        Set s;
        for (const std::uint32_t k : o.subspan(2)) s.push_back(k < both.size() ? both[k] : Scalar(kNever));
        return is(s);
      }
      case OpVectorExtractDynamic:
      case OpVectorInsertDynamic: {
        Scalar any;
        for (const Scalar k : values_[o[0]]) add(any, k);
        if (i.op == OpVectorInsertDynamic && !values_[o[1]].empty()) add(any, values_[o[1]][0]);
        number(o[i.op == OpVectorInsertDynamic ? 2 : 1]);
        return is(Set(m_.types[i.type].leaves, any));
      }
      case OpSampledImage: return is({kHandle, kHandle});
      case OpImage: return is({kHandle});
      case OpBranchConditional:
      case OpSwitch: return number(o[0]), false;
      case OpExtInst:
        if (by_lane(i)) return is(lanes(i, o.subspan(2), judge));
        {
          std::vector<std::uint32_t> from, to;
          for (const std::uint32_t k : o.subspan(2)) (m_.types[m_.type_of[k]].kind == Type::Pointer ? to : from).push_back(k);
          const Scalar s = whole(i, from, judge);
          bool more = false;
          for (const std::uint32_t k : to)  // Modf's and Frexp's second result
            for (const Pointer& p : pointers_[k])
              for (Scalar& at : memory_[p.variable]) more |= add(at, s);
          return is(Set(m_.types[i.type].leaves, s)) || more;
        }
      case OpImageSampleExplicitLod:
      case OpImageFetch:
      case OpImageGather:
      case OpImageRead: {
        number(o[1]);
        if (i.op == OpImageGather) number(o[2]);
        const std::size_t from = i.op == OpImageGather ? 4 : 3;
        for (std::size_t k = from; k < o.size(); ++k) number(o[k]);
        return is(Set(m_.types[i.type].leaves, kNumber));
      }
      case OpImageWrite: return number(o[1]), number(o[2]), false;  // what it returns
      case OpImageQuerySizeLod: return number(o[1]), is(Set(m_.types[i.type].leaves, kNumber));
      case OpImageQuerySize:
      case OpImageQueryLevels: return is(Set(m_.types[i.type].leaves, kNumber));
      default:
        if (!i.result || !i.type || i.op == OpFunction) return false;
        if (by_lane(i)) return is(lanes(i, o, judge));
        return is(Set(m_.types[i.type].leaves, whole(i, o, judge)));
    }
  }

  static constexpr const char* kBits = "computes with the bits of a texture's or a sampler's handle, which are not the same on two backends";
  Scalar made_of(Scalar never, const Instruction& i) const { return {kNever, never.first ? never.first : index_of(i) + 1}; }

  // Each part of what is made of all its operands' parts together: never set where one of those was not. Of the operations
  // that may do without one, the run says (run.cpp), which knows the numbers.
  Scalar whole(const Instruction& i, std::span<const std::uint32_t> from, bool judge) {
    using namespace spv;
    const bool some = i.op == OpAny || i.op == OpAll || i.op == OpTranspose || (i.op >= OpVectorTimesMatrix && i.op <= OpOuterProduct) || (i.op >= OpIAddCarry && i.op <= OpSMulExtended) ||
                      (i.op == OpExtInst && m_.operands(i)[1] == GLSLstd450Cross);
    Scalar s(kNumber);
    for (const std::uint32_t id : from)
      for (const Scalar k : values_[id]) {
        if (k.may & kHandle && judge) say(kBits);
        if (k.never() && s.may == kNumber) s = made_of(k, i);
      }
    if (some && s.never()) s.may |= kNumber;
    return s;
  }

  // An operation on each lane of its vectors.
  static bool by_lane(const Instruction& i, std::uint32_t function) {
    using namespace spv;
    if (i.op == OpExtInst)
      return function <= GLSLstd450InverseSqrt || (function >= GLSLstd450FMin && function <= GLSLstd450Fma) || function == GLSLstd450Ldexp ||
             (function >= GLSLstd450FindILsb && function <= GLSLstd450FindUMsb) || (function >= GLSLstd450NMin && function <= GLSLstd450NClamp);
    return (i.op >= OpConvertFToU && i.op <= OpConvertUToF) || i.op == OpBitcast || (i.op >= OpSNegate && i.op <= OpMatrixTimesScalar) || i.op == OpIsNan || i.op == OpIsInf ||
           (i.op >= OpLogicalEqual && i.op <= OpBitCount);
  }
  bool by_lane(const Instruction& i) const { return by_lane(i, i.op == spv::OpExtInst ? m_.operands(i)[1] : 0); }
  Set lanes(const Instruction& i, std::span<const std::uint32_t> from, bool judge) {
    const std::uint32_t n = m_.types[i.type].leaves;
    Set s(n, kNumber);
    for (const std::uint32_t id : from) {
      const Set& v = values_[id];
      for (std::size_t k = 0; k < v.size(); ++k) {
        if (v[k].may & kHandle && judge) say(kBits);
        if (!v[k].never()) continue;
        const std::size_t all = v.size() == n ? k + 1 : n;
        for (std::size_t j = v.size() == n ? k : 0; j < all; ++j)
          if (!s[j].never()) s[j] = made_of(v[k], i);
      }
    }
    // `false && x` is false, whatever x is: the run says which.
    if (i.op == spv::OpLogicalAnd || i.op == spv::OpLogicalOr)
      for (Scalar& k : s) k.may |= kNumber;
    return s;
  }

  const Module& m_;
  const Given& g_;
  std::vector<Set> values_, memory_;
  std::vector<std::set<Pointer>> pointers_;
  std::map<std::uint32_t, std::vector<std::uint32_t>> params_;
  std::uint32_t function_ = 0, parameter_ = 0;
  bool in_code_ = false, pushed_ = false;
  Place at_;
  std::vector<std::pair<std::uint32_t, Place>> authors_;  // the author's lines of the code, each from the instruction it begins at
  std::vector<Fault> faults_;
};

}  // namespace

std::vector<Fault> scan(const Module& m, const Given& given) { return Scan(m, given).run(); }

std::vector<std::set<Pointer>> pointers(const Module& m, const Given& given) {
  Scan s(m, given);
  s.run();
  return std::move(s).pointers();
}

namespace {

/// Which of a module's instructions can come to matter: what is the same on every way there is followed, so that code behind a branch
/// that is never taken, or a value that is never chosen, is none of it. The compiler leaves such, where two parts of a struct meet of
/// which it folds one.
class Mattering {
 public:
  explicit Mattering(const Module& m) : m_(m), known_(m.where.size()), ways_(m.where.size()), matters_(m.where.size(), false) {
    for (std::uint32_t id = 0; id < known_.size(); ++id)
      for (const std::uint32_t v : m.constants[id]) known_[id].push_back({Known::One, v});
    while (follow()) {}
    trace();
  }
  bool operator()(std::uint32_t result) const { return matters_[result]; }

 private:
  struct Known {
    enum Kind : std::uint8_t { Nothing, One, Any } kind = Nothing;  // yet; the same on every way so far; or not
    std::uint32_t v = 0;
    bool operator==(const Known&) const = default;
  };
  using All = std::vector<Known>;

  /// From one block to another: whether a way leads there, by the blocks it may come from.
  bool leads(std::uint32_t from, std::uint32_t to) { return ways_[to].insert(from).second; }
  bool reached(std::uint32_t block) const { return block == 0 || !ways_[block].empty(); }  // 0: outside of every function

  static Known joined(Known a, Known b) { return a.kind == Known::Nothing ? b : b.kind == Known::Nothing || a == b ? a : Known{Known::Any}; }
  All leaves(std::uint32_t id) const {
    All out = known_[id];
    out.resize(m_.type_of[id] ? std::max(m_.types[m_.type_of[id]].leaves, 1u) : 1u, Known{out.empty() ? Known::Nothing : Known::Any});
    return out;
  }
  /// Whether all of a condition is known to be the same.
  Known whole(std::uint32_t id) const {
    Known out;
    for (const Known& k : leaves(id)) {
      if (k.kind == Known::Nothing) return k;
      out = joined(out, k);
    }
    return out;
  }
  std::uint32_t leaf_of(std::uint32_t type, std::span<const std::uint32_t> path) const {
    std::uint32_t leaf = 0;
    for (const std::uint32_t k : path) {
      const Type& t = m_.types[type];
      if (t.kind == Type::Struct) {
        for (std::uint32_t n = 0; n < k; ++n) leaf += m_.types[t.members[n]].leaves;
        type = t.members[k];
      } else {
        type = t.of, leaf += k * m_.types[type].leaves;
      }
    }
    return leaf;
  }

  /// Once through all of it; false where nothing new came of that.
  bool follow() {
    using namespace spv;
    bool more = false;
    std::uint32_t block = 0;
    for (const Instruction& i : m_.instructions) {
      const auto o = m_.operands(i);
      if (i.op == OpFunction) block = 0;
      if (i.op == OpLabel) {
        if (!block) more |= leads(i.result, i.result);  // a function's first: every one may be called
        block = i.result;
        continue;
      }
      if (!reached(block)) continue;
      if (i.op == OpBranch) more |= leads(block, o[0]);
      if (i.op == OpSwitch)
        for (std::size_t k = 1; k < o.size(); k += 2) more |= leads(block, o[k]);
      if (i.op == OpBranchConditional) {
        const Known by = whole(o[0]);
        if (by.kind == Known::Any || (by.kind == Known::One && by.v)) more |= leads(block, o[1]);
        if (by.kind == Known::Any || (by.kind == Known::One && !by.v)) more |= leads(block, o[2]);
      }
      if (!i.result || !i.type || !m_.constants[i.result].empty()) continue;
      All now;
      const std::uint32_t n = std::max(m_.types[i.type].leaves, 1u);
      switch (i.op) {
        case OpPhi:
          now.resize(n);
          for (std::size_t k = 0; k + 1 < o.size(); k += 2) {
            if (!ways_[block].contains(o[k + 1])) continue;
            const All one = leaves(o[k]);
            for (std::size_t x = 0; x < n; ++x) now[x] = joined(now[x], one[x]);
          }
          break;
        case OpSelect: {
          const All by = leaves(o[0]), yes = leaves(o[1]), no = leaves(o[2]);
          for (std::size_t x = 0; x < n; ++x) {
            const Known c = by[by.size() == 1 ? 0 : x % by.size()];
            now.push_back(c.kind == Known::Nothing ? Known{} : c.kind == Known::One ? (c.v ? yes : no)[x] : joined(yes[x], no[x]));
          }
          break;
        }
        case OpCopyObject:
        case OpCopyLogical: now = leaves(o[0]); break;
        case OpCompositeConstruct:
          for (const std::uint32_t id : o) {
            const All one = leaves(id);
            now.insert(now.end(), one.begin(), one.end());
          }
          break;
        case OpCompositeExtract: {
          const All of = leaves(o[0]);
          const std::uint32_t from = leaf_of(m_.type_of[o[0]], o.subspan(1));
          now.assign(of.begin() + from, of.begin() + from + n);
          break;
        }
        case OpCompositeInsert: {
          now = leaves(o[1]);
          const All part = leaves(o[0]);
          std::ranges::copy(part, now.begin() + leaf_of(i.type, o.subspan(2)));
          break;
        }
        case OpLogicalNot:
          now = leaves(o[0]);
          for (Known& k : now)
            if (k.kind == Known::One) k.v = !k.v;
          break;
        case OpLogicalAnd:
        case OpLogicalOr: {
          const All a = leaves(o[0]), b = leaves(o[1]);
          const bool ends = i.op == OpLogicalOr;  // the one that settles it, whatever the other is
          for (std::size_t x = 0; x < n; ++x) {
            const auto settled = [&](Known k) { return k.kind == Known::One && bool(k.v) == ends; };
            now.push_back(settled(a[x]) || settled(b[x]) ? Known{Known::One, ends} : a[x].kind == Known::Nothing || b[x].kind == Known::Nothing ? Known{} : a[x].kind == Known::One && b[x].kind == Known::One ? Known{Known::One, !ends} : Known{Known::Any});
          }
          break;
        }
        default: now.assign(n, Known{Known::Any});
      }
      now.resize(n, Known{Known::Any});
      if (now != known_[i.result]) known_[i.result] = std::move(now), more = true;
    }
    return more;
  }

  void trace() {
    using namespace spv;
    std::vector<std::uint32_t> left;
    const auto matters = [&](std::uint32_t id) {
      if (id < matters_.size() && !matters_[id]) matters_[id] = true, left.push_back(id);
    };
    std::uint32_t block = 0;
    std::vector<std::uint32_t> block_of(matters_.size(), 0);
    for (const Instruction& i : m_.instructions) {
      if (i.op == OpFunction) block = 0;
      if (i.op == OpLabel) block = i.result;
      if (i.result) block_of[i.result] = block;
      if (!block || !reached(block)) continue;
      const auto o = m_.operands(i);
      if (i.op == OpBranchConditional && whole(o[0]).kind == Known::Any) matters(o[0]);
      else if (i.op == OpSwitch) matters(o[0]);
      else if (i.op == OpFunctionCall) matters(i.result);
      else if (!i.result && i.op != OpBranchConditional && i.op != OpBranch && i.op != OpSelectionMerge && i.op != OpLoopMerge && i.op != OpLine && i.op != OpNoLine)
        for (const std::uint32_t id : o) matters(id);  // an image's operands' mask is taken for an id then, which costs nothing
    }
    while (!left.empty()) {
      const std::uint32_t id = left.back();
      left.pop_back();
      if (m_.where[id] < 0) continue;
      const Instruction& i = m_.instructions[std::size_t(m_.where[id])];
      const auto o = m_.operands(i);
      if (i.op != OpLoad && i.op != OpFunctionCall && !known_[id].empty() && std::ranges::all_of(known_[id], [](const Known& k) { return k.kind == Known::One; })) continue;
      if (i.op == OpPhi) {
        for (std::size_t k = 0; k + 1 < o.size(); k += 2)
          if (ways_[block_of[id]].contains(o[k + 1])) matters(o[k]);
      } else if (i.op == OpSelect) {
        const Known by = whole(o[0]);
        if (by.kind != Known::One) matters(o[0]);
        if (by.kind != Known::One || by.v) matters(o[1]);
        if (by.kind != Known::One || !by.v) matters(o[2]);
      } else if (i.op == OpCompositeExtract) {
        matters(o[0]);
      } else if (i.op == OpCompositeInsert || i.op == OpVectorShuffle) {
        matters(o[0]), matters(o[1]);
      } else if (i.op == OpExtInst) {
        for (const std::uint32_t k : o.subspan(2)) matters(k);
      } else {
        for (const std::uint32_t k : o) matters(k);
      }
    }
  }

  const Module& m_;
  std::vector<All> known_;                    // by id, of each part
  std::vector<std::set<std::uint32_t>> ways_;  // by a block, those that lead to it
  std::vector<bool> matters_;                 // by id
};

}  // namespace

std::vector<bool> pushed_leaves_read(const Module& m, const Given& given) {
  std::vector<bool> read;
  const auto to = pointers(m, given);
  const Mattering matters(m);
  for (const Instruction& i : m.instructions) {
    if (i.op != spv::OpLoad || !matters(i.result)) continue;
    for (const Pointer& p : to[m.operands(i)[0]]) {
      const Instruction& v = m.instructions[std::size_t(m.where[p.variable])];
      if (m.operands(v)[0] != spv::StorageClassPushConstant) continue;
      read.resize(std::max<std::size_t>(read.size(), m.types[m.types[v.type].of].leaves));
      for (std::uint32_t k = 0; k < m.types[i.type].leaves; ++k) read[p.leaf + k] = true;
    }
  }
  read.resize(std::max<std::size_t>(read.size(), given.handles_to));
  return read;
}

bool affine_shares(const Module& m, const Given& given) {
  using namespace spv;
  using U = std::uint32_t;
  // Optimized SSA. Storing a dependent value, handing it to an opaque function, branching by it or doing
  // anything else we do not prove affine disqualifies the whole shader. Iterate for back edges of loops.
  const auto to = pointers(m, given);
  std::vector<bool> depends(m.where.size()), unfiltered(m.where.size());
  for (const Instruction& i : m.instructions) {
    if (i.op != OpLoad) continue;
    for (const Pointer& p : to[m.operands(i)[0]]) {
      const auto& var = m.instructions[std::size_t(m.where[p.variable])];
      if (m.operands(var)[0] != StorageClassPushConstant) continue;
      for (U j = 0; j < m.types[i.type].leaves; ++j) {
        // kLampParts and kArrivingParts (wrapper.h). Each Amount is value, slope.x, slope.y.
        const U leaf = p.leaf + j;
        // Coordinates and attributes moved by pointAside. Keep unfiltered spatial masks even when they use
        // arithmetic rather than comparisons (floor, integer conversion, or a steep continuous ramp).
        if (leaf < 18 || (leaf >= kPointUv && leaf < kPointTangent)) unfiltered[i.result] = true;
        const U at = leaf - kPointWords;
        if (at >= 4 * 12 + 21) continue;
        const U field = at < 48 ? (at % 12) / 3 : 4 + (at - 48) / 3;
        if ((field <= 1 || field == 4 || field == 5 || field == 10) && at % 3) return false;
        if (field == 0 || (field >= 4 && field != 9)) depends[i.result] = true;
      }
    }
  }
  if (std::ranges::none_of(depends, [](bool b) { return b; })) return true;
  const auto first = std::ranges::find(m.instructions, std::uint16_t(OpFunction), &Instruction::op);
  for (bool more = true; std::exchange(more, false);) {
    for (const Instruction& i : std::span(first, m.instructions.end())) {
      const auto o = m.operands(i);
      const auto any = [&](std::span<const U> ids) {
        return std::ranges::any_of(ids, [&](U id) { return id < depends.size() && depends[id]; });
      };
      // Even a linear sum can mask off half a pixel. Crossing a shadow, the wrapper itself reads slopes
      // at those extra samples (arrivingAside). The coordinates of a gradient-filtered picture, including
      // a mirrored or repeated mapping, stop at the sampler. The light must still pass the proof below.
      if (i.op == OpLine || i.op == OpNoLine) continue;
      auto inputs = o;
      if (i.op == OpExtInst) inputs = o.subspan(2);
      if (i.op == OpCompositeExtract) inputs = o.first(1);
      if (i.op == OpCompositeInsert || i.op == OpVectorShuffle) inputs = o.first(2);
      const bool moves = std::ranges::any_of(inputs, [&](U id) { return id < unfiltered.size() && unfiltered[id]; });
      const bool filtered = i.op == OpImageSampleExplicitLod && o.size() > 2 && (o[2] & ImageOperandsGradMask);
      if (moves && !filtered) {
        if (!i.result || i.op == OpFunctionCall) return false;
        if (!unfiltered[i.result]) unfiltered[i.result] = more = true;
      }
      if ((i.op >= OpFOrdEqual && i.op <= OpFUnordGreaterThanEqual) ||
          (i.op == OpExtInst && o[0] == m.standard && o[1] == GLSLstd450Step)) return false;
      if (!any(o)) continue;
      switch (i.op) {
        case OpLine: case OpNoLine: case OpImageWrite: continue;
        case OpCompositeExtract:
          if (!depends[o[0]]) continue;
          break;
        case OpCompositeInsert: case OpVectorShuffle:
          if (!depends[o[0]] && !depends[o[1]]) continue;
          break;
        case OpSelect:
          if (depends[o[0]]) return false;
          break;
        case OpFDiv:
          if (depends[o[1]]) return false;
          break;
        case OpFMul: case OpDot: case OpVectorTimesScalar: case OpMatrixTimesScalar: case OpMatrixTimesVector: case OpVectorTimesMatrix:
          if (depends[o[0]] && depends[o[1]]) return false;
          break;
        case OpExtInst:
          if (!any(o.subspan(2))) continue;
          if (o[0] != m.standard || o[1] != GLSLstd450Fma || (depends[o[2]] && depends[o[3]])) return false;
          break;
        case OpFAdd: case OpFSub: case OpFNegate: case OpPhi: case OpCompositeConstruct:
        case OpCopyObject: case OpCopyLogical: case OpBitcast: break;
        default: return false;
      }
      if (!depends[i.result]) depends[i.result] = more = true;
    }
  }
  return true;
}

bool draws_by_place(const Module& m, const Given& given) {
  using namespace spv;
  const auto authors = [&](const Instruction& i) { return i.file && i.line && !given.is_engines(m.strings[i.file]); };
  // Whether member `k` of the type is of where a point lies; shader.slang's MaterialPoint and InsidePoint.
  const auto of_place = [&](std::uint32_t type, std::uint32_t k) {
    if (m.types[type].kind == Type::Pointer) type = m.types[type].of;
    const std::string& name = m.names[type];
    return name == "MaterialPoint" ? k < 6 || (k >= 14 && k < 26) : name == "InsidePoint" && k == 0;
  };
  std::map<std::uint32_t, std::string> kit;  // the engine's functions, by id
  std::uint32_t function = 0;
  for (const Instruction& i : m.instructions) {
    if (i.op == OpFunction) function = i.result;
    if (i.op == OpFunctionEnd) function = 0;
    if (function && i.file && i.line && given.is_engines(m.strings[i.file])) kit.try_emplace(function, m.names[function]);
  }
  const auto fades = [&](std::uint32_t id) {
    const auto at = kit.find(id);
    return at != kit.end() && (at->second.starts_with("noise") || at->second == "MaterialPoint.noise" || at->second == "MaterialPoint.uneven");
  };
  std::vector<bool> place(m.where.size(), false);
  static const std::set<std::uint32_t> leaps = {GLSLstd450Round, GLSLstd450RoundEven, GLSLstd450Trunc, GLSLstd450FSign, GLSLstd450Floor, GLSLstd450Ceil, GLSLstd450Fract, GLSLstd450Step};
  const std::size_t first = std::size_t(std::ranges::find(m.instructions, std::uint16_t(OpFunction), &Instruction::op) - m.instructions.begin());
  for (bool more = true; std::exchange(more, false);)
    for (const Instruction& i : std::span(m.instructions).subspan(first)) {
      const auto o = m.operands(i);
      const auto mark = [&](std::uint32_t id) { if (!place[id]) place[id] = more = true; };
      const auto from = [&](std::size_t k) { return std::any_of(o.begin() + std::ptrdiff_t(std::min(k, o.size())), o.end(), [&](std::uint32_t id) { return id < place.size() && place[id]; }); };
      switch (i.op) {
        case OpAccessChain: case OpInBoundsAccessChain:
          if (o.size() > 1 && !m.constants[o[1]].empty() && authors(i) && of_place(m.type_of[o[0]], m.constants[o[1]][0])) mark(i.result);
          else if (place[o[0]]) mark(i.result);
          break;
        case OpCompositeExtract:
          if ((authors(i) && of_place(m.type_of[o[0]], o[1])) || place[o[0]]) mark(i.result);
          break;
        case OpLoad: case OpCopyObject: case OpFNegate:
          if (place[o[0]]) mark(i.result);
          break;
        case OpStore:
          if (place[o[1]]) mark(o[0]);
          break;
        case OpVectorShuffle:
          if (place[o[0]] || place[o[1]]) mark(i.result);
          break;
        case OpPhi: case OpDot: case OpSelect: case OpFAdd: case OpFSub: case OpFMul: case OpFDiv: case OpVectorTimesScalar: case OpMatrixTimesVector: case OpVectorTimesMatrix: case OpCompositeConstruct:
          if (from(0)) mark(i.result);
          break;
        case OpFunctionCall:
          if (from(1) && !fades(o[0])) return true;
          break;
        case OpImageSampleExplicitLod:
          if (from(1) && !(o.size() > 2 && (o[2] & ImageOperandsGradMask))) return true;
          break;
        case OpExtInst:
          if (!from(2)) break;
          if (o[0] != m.standard || leaps.count(o[1])) return true;
          mark(i.result);
          break;
        case OpCompositeInsert:
          if (place[o[0]] || place[o[1]]) mark(i.result);
          break;
        case OpLine: case OpNoLine: case OpVariable: case OpFunction: case OpLabel: case OpBranch: case OpLoopMerge: case OpSelectionMerge: break;  // no value among their numbers
        default:
          if (from(0)) return true;
      }
    }
  return false;
}

std::vector<std::uint32_t> shipped(const Module& m, bool differ) {
  using namespace spv;
  static const std::set<std::uint32_t> talk = {OpLine, OpNoLine, OpString, OpSource, OpSourceContinued, OpSourceExtension, OpName, OpMemberName, OpModuleProcessed};
  static const std::set<std::uint32_t> notes = {OpDecorate, OpMemberDecorate, OpDecorationGroup, OpGroupDecorate, OpGroupMemberDecorate, OpDecorateId, OpDecorateString, OpMemberDecorateString};
  static const std::set<std::uint32_t> head = {OpCapability, OpExtension, OpExtInstImport, OpMemoryModel, OpEntryPoint, OpExecutionMode, OpExecutionModeId};
  static const std::set<std::string, std::less<>> apart = {"walkMet", "pldAsk", "pldOwnWords"};
  // tools/shaders/pld_shaderc.py's NO_CONTRACT_OPS.
  static const std::set<std::uint32_t> rounded = {OpFNegate, OpFAdd, OpFSub, OpFMul, OpFDiv, OpFRem, OpFMod, OpVectorTimesScalar, OpMatrixTimesScalar,
                                                  OpVectorTimesMatrix, OpMatrixTimesVector, OpMatrixTimesMatrix, OpOuterProduct, OpDot};
  std::vector<std::uint32_t> out(m.words.begin(), m.words.begin() + 5), marks;
  std::set<std::uint32_t> marked;
  for (const Instruction& i : m.instructions)
    if (i.op == OpDecorate && m.operands(i)[1] == DecorationNoContraction) marked.insert(m.operands(i)[0]);
  for (const Instruction& i : m.instructions)
    if (rounded.count(i.op) && marked.insert(i.result).second) marks.insert(marks.end(), {3u << 16 | OpDecorate, i.result, DecorationNoContraction});
  std::set<std::uint32_t> able;  // capabilities it has
  if (differ) {
    for (const Instruction& i : m.instructions)
      if (i.op == OpDecorate && m.operands(i)[1] == DecorationNonUniform) marked.insert(m.operands(i)[0]);
      else if (i.op == OpCapability) able.insert(m.operands(i)[0]);
    // A handle's pointer, what is loaded through it, and the two of a sample joined. Not the picture it writes, which is one.
    const auto varies = [&](std::uint32_t type) {
      if (!type) return false;
      if (m.types[type].kind == Type::Pointer && m.types[type].storage == StorageClassUniformConstant) type = m.types[type].of;
      const Type& t = m.types[type];
      if (t.kind == Type::Sampler || t.kind == Type::SampledImage) return true;
      return t.kind == Type::Image && m.operands(m.instructions[std::size_t(m.where[type])])[5] == 1;
    };
    for (const Instruction& i : m.instructions)
      if (i.op != OpVariable && i.result && varies(i.type) && marked.insert(i.result).second) marks.insert(marks.end(), {3u << 16 | OpDecorate, i.result, DecorationNonUniform});
    for (const std::uint32_t c : {CapabilityShaderNonUniform, CapabilitySampledImageArrayNonUniformIndexing})
      if (!able.count(c)) out.insert(out.end(), {2u << 16 | OpCapability, c});
  }
  bool placed = false;
  for (const Instruction& i : m.instructions) {
    if (talk.count(i.op)) continue;
    if (!placed && !head.count(i.op) && !notes.count(i.op)) {
      out.insert(out.end(), marks.begin(), marks.end());
      placed = true;
    }
    const std::uint32_t from = i.at - (i.result ? 1 : 0) - (i.type ? 1 : 0) - 1;
    out.insert(out.end(), m.words.begin() + from, m.words.begin() + i.at + i.count);
    // The engine's own that stand apart for the compiler's sake; a card that called them so took 7 % longer over a march.
    if (i.op == OpFunction && apart.count(m.names[i.result])) out[out.size() - 2] = (out[out.size() - 2] & ~std::uint32_t(FunctionControlDontInlineMask)) | FunctionControlInlineMask;
  }
  return out;
}

}  // namespace palladion::shaderc
