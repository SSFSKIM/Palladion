#include "splice.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>
#include <unordered_map>
#include <utility>

#include <spirv/unified1/spirv.hpp>

namespace palladion::shaderc {
namespace {

using Words = std::vector<std::uint32_t>;
constexpr std::size_t kAll = ~std::size_t(0);

/// Of an instruction that code or its types are made of, which of its operands (after its type and result) are no ids: those from the first
/// number on to the second. Null for one that is not known here.
struct Plain {
  std::size_t from = kAll, to = kAll;
};
std::optional<Plain> plain(const Instruction& i, std::span<const std::uint32_t> o) {
  using namespace spv;
  switch (Op(i.op)) {
    case OpTypeInt: case OpTypeFloat: case OpConstant: case OpString: case OpExtInstImport: return Plain{0, kAll};
    case OpTypeVector: case OpTypeMatrix: case OpTypeImage: case OpLoad: case OpCompositeExtract: case OpSelectionMerge: case OpArrayLength: return Plain{1, kAll};
    case OpTypePointer: case OpVariable: case OpFunction: return Plain{0, 1};
    case OpTypeForwardPointer: return Plain{1, 2};
    case OpExtInst: return Plain{1, 2};
    case OpStore: case OpCompositeInsert: case OpVectorShuffle: case OpLoopMerge: return Plain{2, kAll};
    case OpBranchConditional: return Plain{3, kAll};
    case OpImageSampleExplicitLod: case OpImageFetch: case OpImageRead: return o.size() > 2 ? Plain{2, 3} : Plain{};
    case OpImageGather: case OpImageWrite: return o.size() > 3 ? Plain{3, 4} : Plain{};
    case OpTypeVoid: case OpTypeBool: case OpTypeSampler: case OpTypeSampledImage: case OpTypeArray: case OpTypeRuntimeArray: case OpTypeStruct: case OpTypeFunction:
    case OpConstantTrue: case OpConstantFalse: case OpConstantNull: case OpConstantComposite: case OpUndef:
    case OpFunctionParameter: case OpFunctionEnd: case OpFunctionCall: case OpAccessChain: case OpInBoundsAccessChain: case OpPtrAccessChain: case OpInBoundsPtrAccessChain:
    case OpVectorExtractDynamic: case OpVectorInsertDynamic: case OpCompositeConstruct: case OpCopyObject: case OpCopyLogical: case OpTranspose:
    case OpSampledImage: case OpImage: case OpImageQuerySizeLod: case OpImageQuerySize: case OpImageQueryLevels:
    case OpConvertFToU: case OpConvertFToS: case OpConvertSToF: case OpConvertUToF: case OpUConvert: case OpSConvert: case OpFConvert: case OpConvertPtrToU: case OpConvertUToPtr: case OpBitcast:
    case OpAny: case OpAll: case OpIsNan: case OpIsInf: case OpSelect: case OpPhi: case OpLabel: case OpBranch: case OpSwitch: case OpReturn: case OpReturnValue: case OpUnreachable: case OpNop: return Plain{};
    default:
      if ((i.op >= OpSNegate && i.op <= OpSMulExtended) || (i.op >= OpLogicalEqual && i.op <= OpFUnordGreaterThanEqual) || (i.op >= OpShiftRightLogical && i.op <= OpBitCount)) return Plain{};
      return std::nullopt;
  }
}

/// What a module says beside its code, by id.
struct Notes {
  std::vector<std::vector<Words>> of;  // the words of each decoration after its target; of a member's first ~0, then the member's
  explicit Notes(const Module& m) : of(m.where.size()) {
    for (const Instruction& i : m.instructions) {
      const auto o = m.operands(i);
      if (i.op == spv::OpFunction) break;
      if (i.op == spv::OpDecorate || i.op == spv::OpMemberDecorate) {
        Words w(o.begin() + 1, o.end());
        if (i.op == spv::OpMemberDecorate) w.insert(w.begin(), ~0u);
        of[o[0]].push_back(std::move(w));
      }
    }
    for (auto& w : of) std::sort(w.begin(), w.end());
  }
};

bool global(std::uint16_t op) {
  using namespace spv;
  return (op >= OpTypeVoid && op <= OpTypeForwardPointer) || (op >= OpConstantTrue && op <= OpConstantNull) || op == OpUndef || op == OpVariable || op == OpExtInstImport;
}

/// An instruction whose ids are those of the shell, as what tells it from any other: its words without its result, and its decorations.
/// Two structs of one layout are two types, as two variables are: their names tell which is which.
Words key(const Module& m, const Instruction& i, std::uint32_t type, const Words& operands, const std::vector<Words>& notes) {
  Words k = {i.op, type, std::uint32_t(operands.size())};
  if (i.op == spv::OpTypeStruct || i.op == spv::OpVariable)
    for (const char c : m.names[i.result]) k.push_back(std::uint32_t(static_cast<unsigned char>(c)));
  k.insert(k.end(), operands.begin(), operands.end());
  for (const Words& w : notes) k.push_back(~0u), k.insert(k.end(), w.begin(), w.end());
  return k;
}

struct Function {
  std::size_t from = 0, end = 0;  // instructions
};
std::vector<Function> functions(const Module& m) {
  std::vector<Function> all;
  for (std::size_t k = 0; k < m.instructions.size(); ++k) {
    if (m.instructions[k].op == spv::OpFunction) all.push_back({k, 0});
    if (m.instructions[k].op == spv::OpFunctionEnd) all.back().end = k + 1;
  }
  return all;
}

class Splice {
 public:
  Splice(const Module& shell, const Module& part, std::string& why) : a_(shell), b_(part), a_notes_(shell), b_notes_(part), map_(part.where.size()), bound_(shell.words[3]), why_(why) {}

  std::optional<Words> run(const std::vector<std::string_view>& names, const std::vector<std::string_view>& engines) {
    const auto of_a = functions(a_), of_b = functions(b_);
    std::set<std::uint32_t> replaced;
    const auto called = [&](const Module& m, const std::vector<Function>& all, std::string_view name) {
      std::vector<std::uint32_t> found;
      for (const Function& f : all)
        if (const std::uint32_t id = m.instructions[f.from].result; m.names[id] == name) found.push_back(id);
      return found;
    };
    std::vector<std::uint32_t> wanted;
    for (const std::string_view name : names) {
      const auto x = called(a_, of_a, name), y = called(b_, of_b, name);
      if (x.empty() && name != names[0]) continue;  // a shell has no use for it
      if (x.size() != 1 || y.size() != 1) return refuse("\"" + std::string(name) + "\" is there " + std::to_string(x.size()) + " and " + std::to_string(y.size()) + " times");
      map_[y[0]] = x[0], replaced.insert(x[0]), wanted.push_back(y[0]);
    }
    for (const std::string_view name : engines) {
      const auto x = called(a_, of_a, name), y = called(b_, of_b, name);
      if (y.empty()) continue;
      if (x.size() != 1 || y.size() != 1) return refuse("\"" + std::string(name) + "\" of the engine's is there " + std::to_string(x.size()) + " and " + std::to_string(y.size()) + " times");
      map_[y[0]] = x[0], kept_.insert(y[0]);
    }
    // A module's own variables are the shell's only where the author's code works on what the engine's does (a gas that tells of its march):
    // elsewhere one of the same name is the author's. And there, of two of a name one is.
    const bool shares = std::ranges::any_of(engines, [&](std::string_view name) { return !called(a_, of_a, name).empty(); });
    const auto own = [](const Module& m, const Instruction& i) { return i.op == spv::OpVariable && m.operands(i)[0] == spv::StorageClassPrivate; };
    if (shares) {
      std::set<std::string> had;
      for (const Instruction& i : b_.instructions) {
        if (!own(b_, i)) continue;
        std::string name = b_.names[i.result];
        if (const std::size_t tail = name.find_last_not_of("0123456789"); tail != name.npos && tail > 0 && tail + 1 < name.size() && name[tail] == '_') name.resize(tail);  // as Slang tells two apart
        if (!had.insert(name).second) return refuse("two variables are called \"" + name + "\"");
      }
    }
    for (const Instruction& i : a_.instructions) {
      if (i.op == spv::OpFunction) break;
      if (!global(i.op) || !i.result || (!shares && own(a_, i))) continue;
      const auto o = a_.operands(i);
      known_.try_emplace(key(a_, i, i.type, Words(o.begin(), o.end()), a_notes_.of[i.result]), i.result);
    }
    // What the wanted functions call, and what of the module's globals all of them use.
    std::map<std::uint32_t, Function> where;
    for (const Function& f : of_b) where[b_.instructions[f.from].result] = f;
    std::vector<Function> taken;
    std::set<std::uint32_t> seen(wanted.begin(), wanted.end());
    for (std::size_t n = 0; n < wanted.size(); ++n) {
      const Function f = where.at(wanted[n]);
      taken.push_back(f);
      for (std::size_t k = f.from; k < f.end; ++k)
        if (b_.instructions[k].op == spv::OpFunctionCall)
          if (const std::uint32_t id = b_.operands(b_.instructions[k])[0]; !kept_.contains(id) && seen.insert(id).second) wanted.push_back(id);
    }
    for (const Function& f : taken)
      for (std::size_t k = f.from; k < f.end; ++k)
        if (!uses(b_.instructions[k])) return std::nullopt;
    // Every function of the two that stands for another is called with the same types.
    for (const auto& [y, x] : pairs())
      if (!uses(b_.instructions[std::size_t(b_.where[y])])) return std::nullopt;
      else if (map_[b_.operands(b_.instructions[std::size_t(b_.where[y])])[1]] != a_.operands(a_.instructions[std::size_t(a_.where[x])])[1]) return refuse("\"" + b_.names[y] + "\" is called with other types");
    if (!starts(of_b, seen)) return std::nullopt;

    for (const Function& f : taken)
      for (std::size_t k = f.from; k < f.end; ++k)
        if (const Instruction& i = b_.instructions[k]; i.result && !map_[i.result]) map_[i.result] = bound_++, noted(i.result);
    for (const Function& f : taken)
      for (std::size_t k = f.from; k < f.end; ++k)
        if (const Instruction& i = b_.instructions[k]; i.op != spv::OpLine && i.op != spv::OpNoLine) put(code_, i, *mapped(i));
    return whole(of_a, replaced);
  }

 private:
  std::nullopt_t refuse(std::string why) { return why_ = std::move(why), std::nullopt; }
  std::vector<std::pair<std::uint32_t, std::uint32_t>> pairs() const {
    std::vector<std::pair<std::uint32_t, std::uint32_t>> all;
    for (std::uint32_t y = 0; y < map_.size(); ++y)
      if (map_[y] && b_.where[y] >= 0 && b_.instructions[std::size_t(b_.where[y])].op == spv::OpFunction) all.emplace_back(y, map_[y]);
    return all;
  }

  /// Its operands in the shell's ids; where one has none yet, nothing.
  std::optional<Words> mapped(const Instruction& i) const {
    const auto o = b_.operands(i);
    const auto p = plain(i, o);
    if (!p) return std::nullopt;
    Words w(o.begin(), o.end());
    for (std::size_t k = 0; k < w.size(); ++k) {
      if ((k >= p->from && k < p->to) || (i.op == spv::OpSwitch && k >= 2 && !(k & 1))) continue;
      if (!(w[k] = map_[w[k]])) return std::nullopt;
    }
    return w;
  }

  /// Sees to it that every global that an instruction names is there.
  bool uses(const Instruction& i) {
    const auto o = b_.operands(i);
    const auto p = plain(i, o);
    if (i.op == spv::OpLine || i.op == spv::OpNoLine) return true;
    if (!p) return refuse("an operation that is not known, " + std::to_string(i.op)), false;
    if (i.type && !have(i.type)) return false;
    for (std::size_t k = 0; k < o.size(); ++k)
      if ((k < p->from || k >= p->to) && !(i.op == spv::OpSwitch && k >= 2 && !(k & 1)))
        if (!have(o[k])) return false;
    return true;
  }
  bool have(std::uint32_t id) {
    if (map_[id] || b_.where[id] < 0) return true;
    const Instruction& i = b_.instructions[std::size_t(b_.where[id])];
    if (!global(i.op)) return true;  // of the function's own
    if (i.op == spv::OpVariable && b_.operands(i)[0] == spv::StorageClassFunction) return true;
    if (i.op == spv::OpVariable && b_.operands(i)[0] != spv::StorageClassPrivate && b_.operands(i)[0] != spv::StorageClassUniformConstant)
      return refuse("it reads \"" + b_.names[id] + "\", which it is not given"), false;
    if (!uses(i)) return false;
    const auto o = mapped(i);
    if (!o) return refuse("a type that is made of itself"), false;
    const std::uint32_t type = i.type ? map_[i.type] : 0;
    if (const auto at = known_.find(key(b_, i, type, *o, b_notes_.of[id])); at != known_.end()) return map_[id] = at->second, true;
    map_[id] = bound_++;
    known_.emplace(key(b_, i, type, *o, b_notes_.of[id]), map_[id]);
    put(i.op == spv::OpExtInstImport ? imports_ : globals_, i, *o);
    if (i.op == spv::OpVariable) variables_.push_back(map_[id]);
    noted(id);
    return true;
  }
  void noted(std::uint32_t id) {
    for (const Words& w : b_notes_.of[id]) {
      const bool member = w[0] == ~0u;
      notes_.push_back(std::uint32_t(w.size() + (member ? 1 : 2)) << 16 | (member ? spv::OpMemberDecorate : spv::OpDecorate));
      notes_.push_back(map_[id]);
      notes_.insert(notes_.end(), w.begin() + member, w.end());
    }
  }
  /// The numbers that the module's own variables begin with, which Slang gives them in the entry point, once for each thread: the entry is left
  /// behind, and the shell's gives them.
  bool starts(const std::vector<Function>& all, const std::set<std::uint32_t>& taken) {
    for (const Function& f : all) {
      if (taken.contains(b_.instructions[f.from].result)) continue;
      for (std::size_t k = f.from; k < f.end; ++k) {
        const Instruction& i = b_.instructions[k];
        if (i.op != spv::OpStore) continue;
        const auto o = b_.operands(i);
        const std::uint32_t to = map_[o[0]];
        if (!to || std::ranges::find(variables_, to) == variables_.end()) continue;
        if (b_.constants[o[1]].empty()) return refuse("\"" + b_.names[o[0]] + "\" begins with what is no constant"), false;
        if (!have(o[1])) return false;
        first_.emplace_back(to, map_[o[1]]);
      }
    }
    return true;
  }

  void put(Words& to, const Instruction& i, const Words& operands) const {
    to.push_back(std::uint32_t(1 + (i.type != 0) + (i.result != 0) + operands.size()) << 16 | i.op);
    if (i.type) to.push_back(map_[i.type]);
    if (i.result) to.push_back(map_[i.result]);
    to.insert(to.end(), operands.begin(), operands.end());
  }

  Words whole(const std::vector<Function>& of_a, const std::set<std::uint32_t>& replaced) const {
    using namespace spv;
    Words out(a_.words.begin(), a_.words.begin() + 5);
    out[3] = bound_;
    std::set<std::uint32_t> able;
    for (const Instruction& i : a_.instructions)
      if (i.op == OpCapability) able.insert(a_.operands(i)[0]);
    for (const Instruction& i : b_.instructions)
      if (i.op == OpCapability && able.insert(b_.operands(i)[0]).second) out.insert(out.end(), {2u << 16 | OpCapability, b_.operands(i)[0]});
    std::vector<bool> gone(a_.instructions.size(), false);
    for (const Function& f : of_a)
      if (replaced.contains(a_.instructions[f.from].result)) std::fill(gone.begin() + std::ptrdiff_t(f.from), gone.begin() + std::ptrdiff_t(f.end), true);
    std::vector<bool> lost(a_.where.size(), false);
    for (std::size_t k = 0; k < gone.size(); ++k)
      if (gone[k]) lost[a_.instructions[k].result] = !replaced.contains(a_.instructions[k].result);
    bool noted = false, imported = false, begun = false;
    int entry = 0;  // 1: in the entry point's function, 2: behind its label, 3: past where its variables begin
    for (std::size_t k = 0; k < a_.instructions.size(); ++k) {
      const Instruction& i = a_.instructions[k];
      if (gone[k] || ((i.op == OpDecorate || i.op == OpName) && lost[a_.operands(i)[0]])) continue;
      if (!imported && i.op == OpMemoryModel) out.insert(out.end(), imports_.begin(), imports_.end()), imported = true;
      if (!noted && (global(i.op) && i.op != OpExtInstImport)) out.insert(out.end(), notes_.begin(), notes_.end()), noted = true;
      if (!begun && i.op == OpFunction) out.insert(out.end(), globals_.begin(), globals_.end()), begun = true;
      if (entry == 2 && i.op != OpVariable && i.op != OpLine && i.op != OpNoLine) {
        for (const auto& [variable, value] : first_) out.insert(out.end(), {3u << 16 | OpStore, variable, value});
        entry = 3;
      }
      if (!entry && i.op == OpFunction && i.result == a_.entry) entry = 1;
      if (entry == 1 && i.op == OpLabel) entry = 2;
      const std::uint32_t from = i.at - (i.result ? 1 : 0) - (i.type ? 1 : 0) - 1;
      out.insert(out.end(), a_.words.begin() + from, a_.words.begin() + i.at + i.count);
      if (i.op == OpEntryPoint) {
        const std::size_t head = out.size() - (i.at + i.count - from);
        out.insert(out.end(), variables_.begin(), variables_.end());
        out[head] += std::uint32_t(variables_.size()) << 16;
      }
    }
    out.insert(out.end(), code_.begin(), code_.end());
    return out;
  }

  const Module &a_, &b_;
  const Notes a_notes_, b_notes_;
  std::vector<std::uint32_t> map_;  // of the part's ids, the shell's
  std::uint32_t bound_;
  std::string& why_;
  std::set<std::uint32_t> kept_;                  // functions of the part's for which the shell has its own
  std::map<Words, std::uint32_t> known_;          // the shell's globals, and those that came
  std::vector<std::uint32_t> variables_;          // that came
  std::vector<std::pair<std::uint32_t, std::uint32_t>> first_;  // and what they begin with
  Words imports_, notes_, globals_, code_;
};

}  // namespace

std::optional<std::vector<std::uint32_t>> spliced(const Module& shell, const Module& part, const std::vector<std::string_view>& names, const std::vector<std::string_view>& engines, std::string& why) {
  return Splice(shell, part, why).run(names, engines);
}

}  // namespace palladion::shaderc
