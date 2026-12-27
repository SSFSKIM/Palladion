// Part 2 of the checker, its rule on loops: every one is counted towards a limit the text states, so no shader can hang a
// device, and the most work one pixel can take is known before any runs (spirv.h, work()).
#include "palladion/shaderc/spirv.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <utility>

#include "pointers.h"

#include <spirv/unified1/spirv.hpp>
#include <spirv/unified1/GLSL.std.450.h>

namespace palladion::shaderc {
namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();

/// What a number may be, whatever the shader is given.
struct Range {
  double low = -kInf, high = kInf;
  bool nan = true;  // or none; false for whole numbers

  bool finite() const { return std::isfinite(low) && std::isfinite(high) && !nan; }
  bool one() const { return low == high && !nan; }
  bool holds(double v) const { return low <= v && v <= high; }
};
Range join(Range a, Range b) { return {std::min(a.low, b.low), std::max(a.high, b.high), a.nan || b.nan}; }

class Loops {
 public:
  Loops(const Module& m, const Given& g) : m_(m), g_(g), pointers_(pointers(m, g)) {}

  Work run() {
    blocks();
    memory();
    for (std::uint32_t b = 0; b < blocks_.size(); ++b) find_loop(b);
    // What one loop counts may be another's limit.
    for (bool more = true; std::exchange(more, false);)
      for (Loop& l : loops_)
        if (!std::isfinite(l.stays) && count(l)) more = true, known_.clear();
    for (const Loop& l : loops_)
      if (!std::isfinite(l.stays)) refuse(l);
    if (out_.faults.empty() && std::none_of(blocks_.begin(), blocks_.end(), [&](const Block& b) { return b.reached && stores(b); }))
      out_.faults.push_back({{}, "never returns: one of its loops has no end"});
    if (out_.faults.empty()) sum();
    return std::move(out_);
  }

 private:
  struct Block {
    std::uint32_t label = 0;
    std::size_t from = 0, end = 0;  // its instructions, the label's and the last included
    std::vector<std::uint32_t> next, before;
    std::uint32_t above = 0;  // the block all ways to it lead through; itself for a function's first
    std::uint32_t order = 0;  // from its function's first, each after those that lead to it but by a loop's way back
    bool reached = false;
  };
  struct Loop {
    std::uint32_t head = 0;
    std::vector<std::uint32_t> back;  // the blocks that lead to it again
    std::vector<bool> holds;          // by block
    double stays = kInf;              // times it may go round, once it has begun
    std::int64_t from = -1;           // the block every round but the last goes through, which no other way leads to
    std::uint32_t test = 0;           // the comparison of a counter whose limit is not known
  };
  /// How far a value lies from a counter's of the same round.
  struct Step {
    double low = 0, high = 0;
    bool nan = false;     // or it is none
    double through = 0;   // the furthest it was on the way and came back from, where a float loses digits
  };
  static Step joined(const Step& a, const Step& b) { return {std::min(a.low, b.low), std::max(a.high, b.high), a.nan || b.nan, std::max(a.through, b.through)}; }
  /// How long a condition keeps a loop going.
  struct Stay {
    double rounds = kInf;  // the first round it fails in, at the latest
    double lasts = 0;      // from there up to this round it doesn't hold again
  };
  static Stay both(const Stay& a, const Stay& b) { return b.rounds < a.rounds ? b : a; }
  static Stay either(const Stay& a, const Stay& b) {
    const Stay s{std::max(a.rounds, b.rounds), std::min(a.lasts, b.lasts)};
    return s.rounds <= s.lasts ? s : Stay{};
  }

  const Instruction* maker(std::uint32_t id) const { return m_.where[id] < 0 ? nullptr : &m_.instructions[std::size_t(m_.where[id])]; }
  const Type& type_of(std::uint32_t id) const { return m_.types[m_.type_of[id]]; }
  const Instruction& last(const Block& b) const { return m_.instructions[b.end - 1]; }
  bool authors(const Instruction& i) const { return i.file && i.line && !g_.is_engines(m_.strings[i.file]); }

  // ---- The blocks and the loops ----

  void blocks() {
    std::map<std::uint32_t, std::uint32_t> of;  // by label
    std::uint32_t function = 0;
    for (std::size_t k = 0; k < m_.instructions.size(); ++k) {
      const Instruction& i = m_.instructions[k];
      if (i.op == spv::OpFunction) function = i.result, first_[function] = std::uint32_t(blocks_.size());
      if (i.op == spv::OpLabel) {
        of[i.result] = std::uint32_t(blocks_.size());
        blocks_.push_back({});
        blocks_.back().label = i.result;
        blocks_.back().from = k;
        blocks_.back().above = std::uint32_t(blocks_.size()) - 1;
      }
      if (blocks_.empty() || blocks_.back().end) continue;
      if (i.op == spv::OpBranch || i.op == spv::OpBranchConditional || i.op == spv::OpSwitch || i.op == spv::OpReturn || i.op == spv::OpReturnValue || i.op == spv::OpUnreachable)
        blocks_.back().end = k + 1;
    }
    std::erase_if(first_, [&](const auto& f) { return f.second >= blocks_.size(); });
    inside_.assign(m_.where.size(), 0);
    for (std::uint32_t b = 0; b < blocks_.size(); ++b) {
      Block& x = blocks_[b];
      for (std::size_t k = x.from; k < x.end; ++k)
        if (m_.instructions[k].result) inside_[m_.instructions[k].result] = b;
      const Instruction& i = last(x);
      const auto o = m_.operands(i);
      const auto to = [&](std::uint32_t label) {
        const auto at = of.find(label);
        if (at != of.end() && std::find(x.next.begin(), x.next.end(), at->second) == x.next.end()) x.next.push_back(at->second);
      };
      if (i.op == spv::OpBranch) to(o[0]);
      if (i.op == spv::OpBranchConditional) to(o[1]), to(o[2]);
      if (i.op == spv::OpSwitch) {
        to(o[1]);
        for (std::size_t k = 3; k < o.size(); k += 2) to(o[k]);
      }
    }
    for (std::uint32_t b = 0; b < blocks_.size(); ++b)
      for (const std::uint32_t n : blocks_[b].next) blocks_[n].before.push_back(b);
    for (const auto& [_, b] : first_) dominators(b);
  }

  void dominators(std::uint32_t first) {
    std::vector<std::uint32_t> after;  // each after all it leads to
    std::vector<std::pair<std::uint32_t, std::size_t>> at = {{first, 0}};
    blocks_[first].reached = true;
    while (!at.empty()) {
      auto& [b, k] = at.back();
      if (k == blocks_[b].next.size()) {
        after.push_back(b);
        at.pop_back();
      } else if (const std::uint32_t n = blocks_[b].next[k++]; !blocks_[n].reached) {
        blocks_[n].reached = true;
        at.push_back({n, 0});
      }
    }
    for (std::uint32_t k = 0; k < after.size(); ++k) blocks_[after[k]].order = std::uint32_t(after.size()) - k;
    std::vector<bool> has(blocks_.size());
    has[first] = true;
    for (bool more = true; std::exchange(more, false);)
      for (std::size_t k = after.size() - 1; k-- > 0;) {
        const std::uint32_t b = after[k];
        std::int64_t above = -1;
        for (std::uint32_t p : blocks_[b].before) {
          if (!has[p]) continue;
          if (above < 0) above = p;
          std::uint32_t q = std::uint32_t(above);
          while (p != q) {
            while (blocks_[p].order > blocks_[q].order) p = blocks_[p].above;
            while (blocks_[q].order > blocks_[p].order) q = blocks_[q].above;
          }
          above = p;
        }
        if (above < 0 || (has[b] && blocks_[b].above == above)) continue;
        blocks_[b].above = std::uint32_t(above), has[b] = more = true;
      }
  }
  bool leads(std::uint32_t a, std::uint32_t b) const {  // whether all ways to b go through a
    while (blocks_[b].order > blocks_[a].order) b = blocks_[b].above;
    return a == b;
  }

  void find_loop(std::uint32_t head) {
    Loop l;
    l.head = head;
    if (!blocks_[head].reached) return;
    for (const std::uint32_t p : blocks_[head].before)
      if (blocks_[p].reached && blocks_[p].order >= blocks_[head].order) l.back.push_back(p);
    if (l.back.empty()) return;
    l.holds.resize(blocks_.size());
    l.holds[head] = true;
    for (std::vector<std::uint32_t> at = l.back; !at.empty();) {
      const std::uint32_t b = at.back();
      at.pop_back();
      if (l.holds[b]) continue;
      l.holds[b] = true;
      for (const std::uint32_t p : blocks_[b].before)
        if (blocks_[p].reached) at.push_back(p);
    }
    heads_.insert(head);
    loops_.push_back(std::move(l));
  }

  // ---- What a number may be ----

  Range all_of(const Type& t) const {
    if (t.kind == Type::Int && t.width == 32) return t.is_signed ? Range{-0x1p31, 0x1p31 - 1, false} : Range{0, 0x1p32 - 1, false};
    if (t.kind == Type::Bool) return {0, 1, false};
    return {};
  }
  Range scalar(const Type& t, std::uint32_t bits) const {
    if (t.kind == Type::Int) return t.is_signed ? Range{double(std::int32_t(bits)), double(std::int32_t(bits)), false} : Range{double(bits), double(bits), false};
    if (t.kind == Type::Bool) return {double(bits), double(bits), false};
    const float v = std::bit_cast<float>(bits);
    return std::isfinite(v) ? Range{v, v, false} : Range{};
  }
  const Type& element(const Type& t) const { return t.kind == Type::Vector ? m_.types[t.of] : t; }
  /// The type of a value's one scalar.
  const Type& leaf_type(const Type& of, std::uint32_t leaf) const {
    const Type* t = &of;
    while (t->kind == Type::Vector || t->kind == Type::Matrix || t->kind == Type::Array || t->kind == Type::Struct) {
      if (t->kind == Type::Struct) {
        std::size_t k = 0;
        for (; k + 1 < t->members.size() && leaf >= m_.types[t->members[k]].leaves; ++k) leaf -= m_.types[t->members[k]].leaves;
        t = &m_.types[t->members[k]];
      } else {
        t = &m_.types[t->of];
        leaf %= std::max(t->leaves, 1u);
      }
    }
    return *t;
  }

  Range range(std::uint32_t id, std::uint32_t lane = 0) {
    const Type& t = type_of(id);
    if (lane >= t.leaves) return {};
    const Type& e = leaf_type(t, lane);
    if (e.kind != Type::Bool && !((e.kind == Type::Int || e.kind == Type::Float) && e.width == 32)) return {};
    if (lane < m_.constants[id].size()) return scalar(e, m_.constants[id][lane]);
    const auto [at, fresh] = known_.try_emplace({id, lane}, all_of(e));
    if (!fresh || deep_ > kDeepest) return at->second;  // or it is being found, and may be anything
    ++deep_;
    Range r = made(id, lane, t, e);
    --deep_;
    if (const auto f = facts_.find(id); f != facts_.end()) r = {std::max(r.low, f->second.low), std::min(r.high, f->second.high), r.nan && f->second.nan};
    if (const Range all = all_of(e); e.kind != Type::Float && !(r.low >= all.low && r.high <= all.high && r.low <= r.high)) r = all;
    if (e.kind == Type::Float) {  // past the largest there is lies infinity
      if (r.low < -std::numeric_limits<float>::max()) r.low = -kInf;
      if (r.high > std::numeric_limits<float>::max()) r.high = kInf;
    }
    known_[{id, lane}] = r;
    return r;
  }

  /// What is stored where, what each function is called with and what it returns, wherever that is.
  void memory() {
    std::uint32_t function = 0, parameter = 0;
    for (const Instruction& i : m_.instructions) {
      const auto o = m_.operands(i);
      if (i.op == spv::OpFunction) function = i.result, parameter = 0;
      if (i.op == spv::OpFunctionParameter) parameters_[i.result] = {function, parameter++};
      if (i.op == spv::OpFunctionCall) calls_[o[0]].push_back(&i);
      if (i.op == spv::OpReturnValue) returns_[function].push_back(o[0]);
      if (i.op == spv::OpVariable && o.size() > 1) stored_[i.result].push_back({o[1], 0});
      if (i.op == spv::OpStore)
        for (const Pointer& p : pointers_[o[0]]) stored_[p.variable].push_back({o[1], p.leaf});
      if (i.op == spv::OpExtInst)  // Modf's and Frexp's second result
        for (const std::uint32_t k : o.subspan(2))
          for (const Pointer& p : pointers_[k]) written_.insert(p.variable);
    }
  }
  /// Whether a pointer to one of several elements is to one there is: what lies past an array's end may be anything.
  bool within(std::uint32_t pointer) {
    if (pointers_[pointer].size() < 2) return true;
    const Instruction* i = maker(pointer);
    if (!i || (i->op != spv::OpAccessChain && i->op != spv::OpInBoundsAccessChain)) return false;
    const auto o = m_.operands(*i);
    if (!within(o[0])) return false;
    const Type* t = &m_.types[type_of(o[0]).of];
    for (const std::uint32_t index : o.subspan(1)) {
      if (t->kind == Type::Struct) {
        t = &m_.types[t->members[m_.constants[index][0]]];
        continue;
      }
      if (const Range at = range(index); at.low < 0 || at.high >= t->count) return false;
      t = &m_.types[t->of];
    }
    return true;
  }
  /// Of an instruction with no line of a module, the wrapper made it: where it copies a long array it reads no other's entries.
  bool wrappers(const Instruction& i) const { return i.file && m_.strings[i.file].ends_with(kWrapper); }
  /// What the scene is held to, where that is known of a leaf of the pushed block.
  std::optional<Range> held(std::uint32_t leaf, const Type& e) const {
    for (const Given::Held& h : g_.held)
      if (h.leaf == leaf && h.kind == e.kind && (e.kind != Type::Int || h.is_signed == e.is_signed)) return Range{h.low, h.high, false};
    return std::nullopt;
  }
  Range loaded(const Instruction& load, std::uint32_t lane, const Type& e, const Range& all) {
    const std::uint32_t pointer = m_.operands(load)[0];
    if (pointers_[pointer].empty() || !(wrappers(load) || within(pointer))) return all;
    std::optional<Range> r;
    for (const Pointer& p : pointers_[pointer]) {
      const std::uint32_t leaf = p.leaf + lane, storage = m_.operands(*maker(p.variable))[0];
      if (storage == spv::StorageClassPushConstant) {
        const auto v = held(leaf, e);
        if (!v) return all;
        r = r ? join(*r, *v) : *v;
        continue;
      }
      if (storage == spv::StorageClassInput) return {0, Given::kMostExtent, false};  // the pixel's number in its region
      if ((storage != spv::StorageClassFunction && storage != spv::StorageClassPrivate) || written_.count(p.variable)) return all;
      bool set = false;
      for (const auto& [value, from] : stored_[p.variable])
        if (leaf >= from && leaf - from < type_of(value).leaves) {
          const Range v = range(value, leaf - from);
          r = r ? join(*r, v) : v;
          set = true;
        }
      if (!set) return all;
    }
    return r.value_or(all);
  }

  /// The leaf of the pushed block a value is the bits of, or -1.
  std::int64_t pushed(std::uint32_t id, std::uint32_t lane) const {
    for (const Instruction* i = maker(id); i;) {
      const auto o = m_.operands(*i);
      if (i->op == spv::OpBitcast || i->op == spv::OpCopyObject) {
        i = maker(o[0]);
      } else if (i->op == spv::OpCompositeExtract && o.size() == 2 && type_of(o[0]).kind == Type::Vector) {
        lane = o[1];
        i = maker(o[0]);
      } else if (i->op == spv::OpCompositeConstruct && type_of(i->result).kind == Type::Vector && lane < o.size() && type_of(o[lane]).leaves == 1 && type_of(o[0]).leaves == 1) {
        i = maker(o[std::exchange(lane, 0)]);
      } else {
        if (i->op != spv::OpLoad || pointers_[o[0]].size() != 1) return -1;
        const Pointer& p = *pointers_[o[0]].begin();
        return m_.operands(*maker(p.variable))[0] == spv::StorageClassPushConstant ? std::int64_t(p.leaf) + lane : -1;
      }
    }
    return -1;
  }

  Range made(std::uint32_t id, std::uint32_t lane, const Type& t, const Type& e) {
    using namespace spv;
    const Range all = all_of(e);
    const Instruction* at = maker(id);
    if (!at) return all;
    const Instruction& i = *at;
    const auto o = m_.operands(i);
    const auto in = [&](std::size_t k) { return range(o[k], type_of(o[k]).leaves > 1 ? lane : 0); };
    if (i.op == OpLoad || i.op == OpBitcast || i.op == OpCompositeExtract)
      if (const std::int64_t leaf = pushed(id, lane); leaf >= 0) {
        if (const auto r = held(std::uint32_t(leaf), e)) return *r;
        if (i.op != OpBitcast) return all;
      }
    switch (Op(i.op)) {
      case OpLoad: return loaded(i, lane, e, all);
      case OpFunctionParameter: {
        const auto [function, at_] = parameters_[id];
        std::optional<Range> r;
        for (const Instruction* c : calls_[function]) {
          const Range v = range(m_.operands(*c)[1 + at_], lane);
          r = r ? join(*r, v) : v;
        }
        return r.value_or(all);
      }
      case OpFunctionCall: {
        std::optional<Range> r;
        for (const std::uint32_t k : returns_[o[0]]) {
          const Range v = range(k, lane);
          r = r ? join(*r, v) : v;
        }
        return r.value_or(all);
      }
      case OpBitcast: {
        if (e.kind != Type::Int || element(type_of(o[0])).kind != Type::Int) return all;
        const Range a = in(0);
        return a.low >= all.low && a.high <= all.high ? a : all;
      }
      case OpCopyLogical:
      case OpCopyObject: return in(0);
      case OpCompositeExtract: return range(o[0], leaf_of(type_of(o[0]), o.subspan(1)) + lane);
      case OpCompositeConstruct: {
        for (const std::uint32_t k : o) {
          const std::uint32_t n = type_of(k).leaves;
          if (lane < n) return range(k, lane);
          lane -= n;
        }
        return all;
      }
      case OpCompositeInsert: {
        const std::uint32_t from = leaf_of(t, o.subspan(2));
        return lane >= from && lane - from < type_of(o[0]).leaves ? range(o[0], lane - from) : range(o[1], lane);
      }
      case OpVectorShuffle: {
        const std::uint32_t n = type_of(o[0]).leaves, k = o[2 + lane];
        return k == 0xffffffffu ? all : k < n ? range(o[0], k) : range(o[1], k - n);
      }
      case OpPhi: {
        Range r = in(0);
        for (std::size_t k = 2; k < o.size(); k += 2) r = join(r, in(k));
        return r;
      }
      case OpSelect: return join(in(1), in(2));
      case OpImageQuerySize:
      case OpImageQuerySizeLod: return {0, Given::kMostExtent, false};
      case OpImageQueryLevels: return {0, 32, false};
      case OpSNegate:
      case OpFNegate: {
        const Range a = in(0);
        // The least int is its own negative. Left out, or for (k = -n; k <= n; ++k) had to say that n is not that.
        return {-a.high, std::min(-a.low, all.high), a.nan};
      }
      case OpIAdd:
      case OpFAdd: {
        const Range a = in(0), b = in(1);
        return checked({a.low + b.low, a.high + b.high, !(a.finite() && b.finite())});
      }
      case OpISub:
      case OpFSub: {
        const Range a = in(0), b = in(1);
        return checked({a.low - b.high, a.high - b.low, !(a.finite() && b.finite())});
      }
      case OpIMul:
      case OpFMul: return product(in(0), in(1));
      case OpVectorTimesScalar: return product(range(o[0], lane), range(o[1]));
      case OpFDiv:
      case OpSDiv:
      case OpUDiv: {
        const Range a = in(0), b = in(1);
        if (b.holds(0) || !a.finite() || !b.finite()) return all;
        const double q[] = {a.low / b.low, a.low / b.high, a.high / b.low, a.high / b.high};
        const Range r{*std::min_element(q, q + 4), *std::max_element(q, q + 4), false};
        return i.op == OpFDiv ? r : Range{std::trunc(r.low), std::trunc(r.high), false};
      }
      case OpUMod:
      case OpSRem:
      case OpSMod: {
        const Range a = in(0), b = in(1);
        if (b.low <= 0) return all;
        return {a.low >= 0 || i.op == OpSMod ? 0 : 1 - b.high, a.low >= 0 ? std::min(a.high, b.high - 1) : b.high - 1, false};
      }
      case OpBitwiseAnd: {
        const Range a = in(0), b = in(1);
        if (a.low < 0 && b.low < 0) return all;
        return {0, a.low < 0 ? b.high : b.low < 0 ? a.high : std::min(a.high, b.high), false};
      }
      case OpShiftRightLogical:
      case OpShiftRightArithmetic: {
        const Range a = in(0), b = in(1);
        if (a.low < 0 || b.low < 0 || b.high > 31) return all;
        return {std::floor(std::ldexp(a.low, -int(b.high))), std::floor(std::ldexp(a.high, -int(b.low))), false};
      }
      case OpShiftLeftLogical: {
        const Range a = in(0), b = in(1);
        if (a.low < 0 || b.low < 0 || b.high > 31) return all;
        return {std::ldexp(a.low, int(b.low)), std::ldexp(a.high, int(b.high)), false};
      }
      case OpConvertSToF:
      case OpConvertUToF: {
        const Range a = in(0);  // rounded to a float
        return {std::nextafterf(float(a.low), -INFINITY), std::nextafterf(float(a.high), INFINITY), false};
      }
      case OpConvertFToS:
      case OpConvertFToU: {
        const Range a = in(0);  // of what does not fit, anything
        return a.nan || a.low <= all.low - 1 || a.high >= all.high + 1 ? all : Range{std::trunc(a.low), std::trunc(a.high), false};
      }
      case OpExtInst: return standard(o, lane, all);
      default: return all;
    }
  }
  std::uint32_t leaf_of(const Type& of, std::span<const std::uint32_t> path) const {
    const Type* t = &of;
    std::uint32_t leaf = 0;
    for (const std::uint32_t k : path) {
      if (t->kind == Type::Struct) {
        for (std::uint32_t j = 0; j < k; ++j) leaf += m_.types[t->members[j]].leaves;
        t = &m_.types[t->members[k]];
      } else {
        t = &m_.types[t->of];
        leaf += k * t->leaves;
      }
    }
    return leaf;
  }
  static Range checked(Range r) { return std::isnan(r.low) || std::isnan(r.high) ? Range{} : r; }
  static Range product(Range a, Range b) {
    if (!a.finite() || !b.finite()) return {};
    const double q[] = {a.low * b.low, a.low * b.high, a.high * b.low, a.high * b.high};
    return {*std::min_element(q, q + 4), *std::max_element(q, q + 4), false};
  }
  Range standard(std::span<const std::uint32_t> o, std::uint32_t lane, Range all) {
    if (o[0] != m_.standard) return all;
    const auto in = [&](std::size_t k) { return range(o[2 + k], type_of(o[2 + k]).leaves > 1 ? lane : 0); };
    // Of a number and one that is none, min and max give the number.
    const auto least = [](Range a, Range b, bool nan) {
      const double high = std::min(a.high, b.high);
      return Range{std::min(a.low, b.low), std::max(a.nan ? b.high : high, b.nan ? a.high : high), nan};
    };
    const auto most = [&](Range a, Range b, bool nan) {
      const Range r = least({-a.high, -a.low, a.nan}, {-b.high, -b.low, b.nan}, nan);
      return Range{-r.high, -r.low, nan};
    };
    const auto each = [](Range a, double (*f)(double)) { return Range{f(a.low), f(a.high), a.nan}; };
    switch (o[1]) {
      // The standard leaves open what FMin, FMax and FClamp make of a number and none; devices give the number.
      case GLSLstd450SMin:
      case GLSLstd450UMin:
      case GLSLstd450FMin:
      case GLSLstd450NMin: return least(in(0), in(1), in(0).nan && in(1).nan);
      case GLSLstd450SMax:
      case GLSLstd450UMax:
      case GLSLstd450FMax:
      case GLSLstd450NMax: return most(in(0), in(1), in(0).nan && in(1).nan);
      case GLSLstd450SClamp:
      case GLSLstd450UClamp:
      case GLSLstd450FClamp:
      case GLSLstd450NClamp: {
        const Range a = in(0), b = in(1), c = in(2);
        const Range up = most(a, b, a.nan && b.nan);
        return least(up, c, up.nan && c.nan);
      }
      case GLSLstd450SAbs:
      case GLSLstd450FAbs: {
        const Range a = in(0);
        return {a.holds(0) ? 0 : std::min(std::fabs(a.low), std::fabs(a.high)), std::max(std::fabs(a.low), std::fabs(a.high)), a.nan};
      }
      case GLSLstd450Floor: return each(in(0), std::floor);
      case GLSLstd450Ceil: return each(in(0), std::ceil);
      case GLSLstd450Trunc: return each(in(0), std::trunc);
      case GLSLstd450Round:
      case GLSLstd450RoundEven: {
        const Range a = in(0);
        return {std::floor(a.low), std::ceil(a.high), a.nan};
      }
      case GLSLstd450Fract: return {0, 1, !in(0).finite()};
      case GLSLstd450Sin:
      case GLSLstd450Cos: return {-1, 1, !in(0).finite()};
      case GLSLstd450Sqrt: {
        const Range a = in(0);
        return a.low >= 0 ? Range{std::sqrt(a.low) * (1 - 1e-6), std::sqrt(a.high) * (1 + 1e-6), a.nan} : Range{0, kInf, true};
      }
      case GLSLstd450FMix: {
        const Range a = in(0), b = in(1), c = in(2);
        return a.finite() && b.finite() && c.finite() && c.low >= 0 && c.high <= 1 ? Range{std::min(a.low, b.low), std::max(a.high, b.high), false} : all;
      }
      default: return all;
    }
  }

  // ---- What counts a loop ----

  /// How far `id` lies from the counter `phi`, on every way it may have been made in one round.
  using Steps = std::map<std::uint32_t, std::optional<Step>>;
  std::optional<Step> step(std::uint32_t id, std::uint32_t phi, Steps& had) {
    using namespace spv;
    if (id == phi) return Step{};
    const Instruction* i = maker(id);
    if (!i || !m_.constants[id].empty() || deep_ > kDeepest) return std::nullopt;
    if (const auto [at, fresh] = had.try_emplace(id); !fresh) return at->second;  // or it is being found: what a round before made
    ++deep_;
    const auto o = m_.operands(*i);
    std::optional<Step> r;
    const auto from = [&](std::uint32_t k) {
      const auto s = step(k, phi, had);
      if (s) r = r ? joined(*r, *s) : *s;
      return s.has_value();
    };
    bool ok = false;
    switch (Op(i->op)) {
      case OpCopyObject: ok = from(o[0]); break;
      case OpBitcast: ok = element(type_of(o[0])).kind == Type::Int && element(type_of(id)).kind == Type::Int && from(o[0]); break;
      case OpIAdd:
      case OpFAdd:
      case OpISub:
      case OpFSub: {
        const bool less = i->op == OpISub || i->op == OpFSub;
        for (int side = 0; side < (less ? 1 : 2) && !ok; ++side) {
          ok = from(o[side]);
          if (!ok) continue;
          const Range by = range(o[1 - side]);
          const double low = less ? -by.high : by.low, high = less ? -by.low : by.high;
          double through = r->through;
          if (r->high > 0 && low < 0) through = std::max(through, r->high);
          if (r->low < 0 && high > 0) through = std::max(through, -r->low);
          const bool nan = r->nan || by.nan;
          r = Step{r->low + low, r->high + high, nan, through};
        }
        break;
      }
      case OpSelect: ok = from(o[1]) && from(o[2]); break;
      case OpPhi:
        ok = true;
        for (std::size_t k = 0; k < o.size() && ok; k += 2) ok = from(o[k]);
        break;
      default: break;
    }
    --deep_;
    if (!ok || std::isnan(r->low) || std::isnan(r->high)) r.reset();
    return had[id] = r;
  }
  std::optional<Step> step(std::uint32_t id, std::uint32_t phi) {
    return step(id, phi, steps_[phi]);
  }

  struct Counter {
    std::uint32_t id = 0;
    Range first;
    Step by;
  };
  std::vector<Counter> counters(const Loop& l) {
    std::vector<Counter> all;
    const Block& h = blocks_[l.head];
    for (std::size_t k = h.from; k < h.end; ++k) {
      const Instruction& i = m_.instructions[k];
      if (i.op != spv::OpPhi || (type_of(i.result).kind != Type::Int && type_of(i.result).kind != Type::Float)) continue;
      const auto o = m_.operands(i);
      std::optional<Range> first;
      std::optional<Step> by;
      bool ok = true;
      for (std::size_t n = 0; n + 1 < o.size() && ok; n += 2) {
        const auto from = std::find_if(l.back.begin(), l.back.end(), [&](std::uint32_t b) { return blocks_[b].label == o[n + 1]; });
        if (from == l.back.end()) {
          const Range r = range(o[n]);
          first = first ? join(*first, r) : r;
        } else {
          const auto s = step(o[n], i.result);
          ok = s.has_value();
          if (s) by = by ? joined(*by, *s) : *s;
        }
      }
      if (ok && first && by) all.push_back({i.result, *first, *by});
    }
    return all;
  }

  /// The times a loop may go round while `a` compares to `b` as `op` says: `<` or `<=`, seen from below or, turned about,
  /// from above.
  Stay rounds(std::uint32_t a, std::uint32_t b, bool up, bool equal, bool is_signed, const Instruction& test) {
    Stay best;
    const Type& t = type_of(a);
    const bool real = t.kind == Type::Float;
    if ((t.kind != Type::Int && !real) || t.width != 32) return {};
    const auto seen_as = [&](Range r) {  // a whole number's bits, as this comparison reads them
      if (!real && !is_signed && r.low < 0) return Range{0, 0x1p32 - 1, false};
      if (!real && is_signed && r.high > 0x1p31 - 1) return Range{-0x1p31, 0x1p31 - 1, false};
      return r;
    };
    for (const Counter& c : counters_) {
      const auto off = step(a, c.id);
      if (!off || !(up ? c.by.low > 0 : c.by.high < 0)) continue;
      const Range limit = seen_as(range(b)), first = seen_as(c.first);
      // Turned about where it counts down, so that all below counts up.
      const double low = up ? first.low : -first.high, high = up ? first.high : -first.low;
      const double least = up ? c.by.low : -c.by.high, most = up ? c.by.high : -c.by.low;
      const double off_low = up ? off->low : -off->high, off_high = up ? off->high : -off->low;
      const double end = (up ? limit.high : -limit.low) - (!real && !equal ? 1 : 0);
      const double wraps = real ? kInf : up ? (is_signed ? 0x1p31 - 1 : 0x1p32 - 1) : is_signed ? 0x1p31 : 0;
      double n = (end - low - off_low) / least;
      if (real) {
        // A step far below its number's last digit would not move it.
        if (!(least >= std::ldexp(std::max({std::fabs(low), std::fabs(end), std::fabs(off_low), c.by.through, off->through}), -20))) n = kInf;
        n *= 1.0625;
      } else if (end - off_low + most + off_high > wraps || end - off_low + most > wraps || high + off_high > wraps) {
        n = kInf;  // a value that is still below the limit may be stepped past the largest there is
      }
      if (!(n < Work::kMostRounds)) {
        limitless_ = test.result;
        continue;
      }
      n = std::max(0.0, std::floor(n) + 1);
      if (n < best.rounds) best = {n, real ? kInf : std::floor((wraps - high - std::max(0.0, off_high)) / most)};
    }
    return best;
  }

  /// The most times a loop may go round with `id` being `want`: kInf where nothing here says.
  Stay holds(const Loop& l, std::uint32_t id, bool want) {
    if (!maker(id) || !l.holds[inside_[id]]) return {};
    const auto [at, fresh] = held_.try_emplace({id, want});
    if (!fresh || deep_ > kDeepest) return at->second;
    ++deep_;
    const Stay n = found(l, id, want);
    --deep_;
    return held_[{id, want}] = n;
  }
  Stay found(const Loop& l, std::uint32_t id, bool want) {
    using namespace spv;
    const Instruction* i = maker(id);
    const auto o = m_.operands(*i);
    const auto never = [&](std::uint32_t k, bool v) { return !m_.constants[k].empty() && bool(m_.constants[k][0]) != v; };
    const auto sub = [&](std::uint32_t k, bool v) { return m_.constants[k].empty() ? holds(l, k, v) : Stay{}; };
    switch (Op(i->op)) {
      case OpLogicalNot: return sub(o[0], !want);
      case OpLogicalAnd:
      case OpLogicalOr: {
        const Stay a = sub(o[0], want), b = sub(o[1], want);
        return want == (i->op == OpLogicalAnd) ? both(a, b) : either(a, b);
      }
      case OpSelect: {
        std::optional<Stay> all;
        if (!never(o[1], want)) all = both(sub(o[0], true), sub(o[1], want));
        if (!never(o[2], want)) {
          const Stay s = both(sub(o[0], false), sub(o[2], want));
          all = all ? either(*all, s) : s;
        }
        return all.value_or(Stay{0, kInf});
      }
      case OpPhi: {
        const std::uint32_t here = inside_[id];
        if (heads_.count(here)) return {};  // of a round before
        std::optional<Stay> all;
        for (std::size_t k = 0; k + 1 < o.size(); k += 2) {
          if (never(o[k], want)) continue;
          // What had to hold on the way from where the ways to here part.
          Stay way = sub(o[k], want);
          std::uint32_t to = here;
          for (std::uint32_t b = inside_[o[k + 1]];; to = b, b = blocks_[b].above) {
            const Instruction& e = last(blocks_[b]);
            if (e.op == OpBranchConditional && (to == here || blocks_[to].before.size() == 1)) {
              const auto x = m_.operands(e);
              if (x[1] != x[2] && (x[1] == blocks_[to].label || x[2] == blocks_[to].label)) way = both(way, sub(x[0], x[1] == blocks_[to].label));
            }
            if (b == blocks_[here].above || b == blocks_[b].above) break;
          }
          all = all ? either(*all, way) : way;
        }
        return all.value_or(Stay{0, kInf});
      }
      default: break;
    }
    // A comparison. A number that is none passes no ordered one, so only those say anything of it.
    struct Kind {
      Op op, opposite;
      bool up, equal, is_signed;
    };
    static constexpr Kind kinds[] = {
        {OpSLessThan, OpSGreaterThanEqual, true, false, true},        {OpSLessThanEqual, OpSGreaterThan, true, true, true},
        {OpSGreaterThan, OpSLessThanEqual, false, false, true},       {OpSGreaterThanEqual, OpSLessThan, false, true, true},
        {OpULessThan, OpUGreaterThanEqual, true, false, false},       {OpULessThanEqual, OpUGreaterThan, true, true, false},
        {OpUGreaterThan, OpULessThanEqual, false, false, false},      {OpUGreaterThanEqual, OpULessThan, false, true, false},
        {OpFOrdLessThan, OpFUnordGreaterThanEqual, true, false, true}, {OpFOrdLessThanEqual, OpFUnordGreaterThan, true, true, true},
        {OpFOrdGreaterThan, OpFUnordLessThanEqual, false, false, true}, {OpFOrdGreaterThanEqual, OpFUnordLessThan, false, true, true},
    };
    for (const Kind& k : kinds)
      if (i->op == (want ? k.op : k.opposite)) return both(rounds(o[0], o[1], k.up, k.equal, k.is_signed, *i), rounds(o[1], o[0], !k.up, k.equal, k.is_signed, *i));
    if (i->op == (want ? OpINotEqual : OpIEqual)) {
      // Met exactly, or never; and left again in the next round.
      for (const auto& [a, b] : {std::pair(o[0], o[1]), std::pair(o[1], o[0])})
        for (const Counter& c : counters_) {
          const auto off = step(a, c.id);
          const Range end = range(b);
          if (!off || off->low != off->high || off->nan || c.by.nan || c.by.low != c.by.high || !c.first.one() || !end.one() || c.by.low == 0) continue;
          const double n = (end.low - c.first.low - off->low) / c.by.low;
          if (n >= 0 && n == std::floor(n) && n < Work::kMostRounds) return {n, n};
          limitless_ = i->result;
        }
    }
    return {};
  }

  bool count(Loop& l) {
    steps_.clear(), held_.clear();
    counters_ = counters(l);
    limitless_ = 0;
    for (std::uint32_t b = 0; b < blocks_.size(); ++b) {
      if (!l.holds[b] || last(blocks_[b]).op != spv::OpBranchConditional) continue;
      if (!std::all_of(l.back.begin(), l.back.end(), [&](std::uint32_t k) { return leads(b, k); })) continue;  // a round may go past it
      const auto o = m_.operands(last(blocks_[b]));
      if (o[1] == o[2] || !m_.constants[o[0]].empty()) continue;
      const std::uint32_t yes = inside_[o[1]], no = inside_[o[2]];
      if (l.holds[yes] == l.holds[no]) continue;
      const double n = holds(l, o[0], l.holds[yes]).rounds;
      if (!(n < l.stays)) continue;
      l.stays = n;
      const std::uint32_t stay = l.holds[yes] ? yes : no;
      l.from = stay != l.head && blocks_[stay].before.size() == 1 ? std::int64_t(stay) : -1;
    }
    l.test = limitless_;
    if (!std::isfinite(l.stays)) return false;
    // What it counts, inside it and after.
    for (const Counter& c : counters_) {
      if (!c.first.finite() || !std::isfinite(c.by.low) || !std::isfinite(c.by.high)) continue;
      Range r{c.first.low + std::min(0.0, l.stays * c.by.low), c.first.high + std::max(0.0, l.stays * c.by.high), c.by.nan};
      const Range all = all_of(type_of(c.id));
      if (type_of(c.id).kind == Type::Float) {  // each sum is rounded
        const double off = l.stays * 0x1p-23 * std::max(std::fabs(r.low), std::fabs(r.high));
        r.low -= off, r.high += off;
      } else if (r.low < all.low || r.high > all.high) {
        continue;  // it may go round past the largest there is
      }
      facts_[c.id] = r;
    }
    return true;
  }

  // ---- What it comes to ----

  bool stores(const Block& b) const {
    return std::any_of(m_.instructions.begin() + std::ptrdiff_t(b.from), m_.instructions.begin() + std::ptrdiff_t(b.end), [](const Instruction& i) { return i.op == spv::OpImageWrite; });
  }

  void refuse(const Loop& l) {
    const Instruction* at = nullptr;
    if (l.test) at = maker(l.test);
    for (std::uint32_t b = l.head; b < blocks_.size() && !(at && authors(*at)); ++b)
      for (std::size_t k = blocks_[b].from; l.holds[b] && k < blocks_[b].end && !(at && authors(*at)); ++k)
        if (m_.instructions[k].op == spv::OpLine && !g_.is_engines(m_.strings[m_.operands(m_.instructions[k])[0]])) at = &m_.instructions[k + 1 < blocks_[b].end ? k + 1 : k];
    const Place place = at && authors(*at) ? Place{m_.strings[at->file], at->line} : Place{};
    std::string what = l.test ? "goes round a loop more than " + std::to_string(std::uint32_t(Work::kMostRounds)) +
                                    " times for all its text says; give what it counts to a greatest value, as clamp(count, 0, 256), or a [Range(1, 256)] on the field"
                              : "goes round a loop that nothing counts, and one that never ends stops the GPU; count it to a limit, as in for (int i = 0; i < 200 && more; ++i)";
    for (const Fault& f : out_.faults)
      if (f.what == what && f.at.file == place.file && f.at.line == place.line) return;
    out_.faults.push_back({place, std::move(what)});
  }

  // Scalar operations, by what a GPU's take beside an addition; 0 for what moves numbers about. A texture is read apart.
  std::pair<double, double> cost(const Instruction& i) {
    using namespace spv;
    const auto o = m_.operands(i);
    const double n = i.type ? m_.types[i.type].leaves : 0;
    switch (Op(i.op)) {
      case OpImageSampleExplicitLod:
      case OpImageFetch:
      case OpImageGather:
      case OpImageRead: return {0, 1};
      case OpImageWrite: return {g_.call ? Work::kWriteAsOperations : 0, 0};
      case OpDot: return {2.0 * type_of(o[0]).leaves - 1, 0};
      case OpMatrixTimesVector:
      case OpVectorTimesMatrix: return {2.0 * std::max(type_of(o[0]).leaves, type_of(o[1]).leaves), 0};
      case OpMatrixTimesMatrix: return {2.0 * n * type_of(o[0]).count, 0};
      case OpFDiv:
      case OpUDiv:
      case OpSDiv:
      case OpUMod:
      case OpSRem:
      case OpSMod:
      case OpFRem:
      case OpFMod: return {16 * n, 0};  // 4 on an L4, 24 on an M2 Pro
      case OpExtInst:
        switch (o[1]) {
          case GLSLstd450Length:
          case GLSLstd450Distance:
          case GLSLstd450Normalize: return {2.0 * type_of(o[2]).leaves + 4 + n, 0};
          case GLSLstd450Pow: return {12 * n, 0};
          case GLSLstd450MatrixInverse:
          case GLSLstd450Determinant: return {60, 0};
          default: return {o[1] >= GLSLstd450Sin && o[1] <= GLSLstd450InverseSqrt ? 6 * n : n, 0};
        }
      case OpBranchConditional:
      case OpSwitch: return {1, 0};
      default: return {(i.op >= OpConvertFToU && i.op <= OpConvertUToF) || (i.op >= OpSNegate && i.op <= OpBitCount) ? n : 0, 0};
    }
  }

  std::pair<double, double> total(std::uint32_t function, std::set<std::uint32_t>& within) {
    if (const auto had = totals_.find(function); had != totals_.end()) return had->second;
    if (!within.insert(function).second) {
      if (out_.faults.empty()) out_.faults.push_back({{}, "has a function that calls itself"});
      return {};
    }
    std::pair<double, double> all;
    const auto from = first_.find(function);
    std::uint32_t end = std::uint32_t(blocks_.size());
    for (const auto& [_, b] : first_)
      if (from != first_.end() && b > from->second) end = std::min(end, b);
    std::map<std::uint32_t, std::pair<double, double>> each;  // by block
    for (std::uint32_t b = from == first_.end() ? end : from->second; b < end; ++b) {
      if (!blocks_[b].reached) continue;
      double times = 1;
      const Loop* inner = nullptr;
      for (const Loop& l : loops_)
        if (l.holds[b]) times *= l.from >= 0 && leads(std::uint32_t(l.from), b) ? l.stays : l.stays + 1, inner = &l;
      std::pair<double, double> here;
      for (std::size_t k = blocks_[b].from; k < blocks_[b].end; ++k) {
        const Instruction& i = m_.instructions[k];
        if (inner && wrappers(i)) continue;  // it has no loop but those that copy an array, and what is shipped has none
        const auto c = i.op == spv::OpFunctionCall ? total(m_.operands(i)[0], within) : cost(i);
        here.first += c.first, here.second += c.second;
      }
      here.first *= times, here.second *= times;
      if (inner && here.first + here.second * Work::kReadAsOperations > heaviest_) {
        heaviest_ = here.first + here.second * Work::kReadAsOperations;
        at_heaviest_ = b;
      }
      all.first += here.first, all.second += here.second;
      each[b] = here;
    }
    // Of a shader's formulas (wrapper.h) one is gone through each time that one is asked: the dearest counts. Of an author's own switch
    // all cases do, as one may leave a loop that another goes on in.
    for (const auto& [b, _] : each) {
      const Instruction& which = last(blocks_[b]);
      if (which.op != spv::OpSwitch || !which.file || !m_.strings[which.file].ends_with("pld_formulas.slang")) continue;
      const Instruction& merge = m_.instructions[blocks_[b].end - 2];
      std::vector<std::uint32_t> to = blocks_[b].next;
      if (merge.op == spv::OpSelectionMerge) std::erase_if(to, [&](std::uint32_t t) { return blocks_[t].label == m_.operands(merge)[0]; });
      if (std::ranges::any_of(to, [&](std::uint32_t t) { return blocks_[t].before.size() != 1; })) continue;  // one goes over into another
      std::pair<double, double> sum, dearest;
      for (const std::uint32_t t : to) {
        std::pair<double, double> one;
        for (const auto& [k, here] : each)
          if (leads(t, k)) one.first += here.first, one.second += here.second;
        sum.first += one.first, sum.second += one.second;
        if (one.first + one.second * Work::kReadAsOperations > dearest.first + dearest.second * Work::kReadAsOperations) dearest = one;
      }
      all.first += dearest.first - sum.first, all.second += dearest.second - sum.second;
    }
    within.erase(function);
    return totals_[function] = all;
  }

  void sum() {
    std::set<std::uint32_t> within;
    const auto [operations, reads] = total(m_.entry, within);
    out_.operations = std::uint64_t(std::min(operations, 0x1p62));
    out_.reads = std::uint64_t(std::min(reads, 0x1p62));
    const double all = operations + reads * Work::kReadAsOperations;
    if (all <= (g_.call ? Work::kAdvisedCall : Work::kAdvised)) return;
    Place place;
    if (heaviest_ > 0)
      for (std::size_t k = blocks_[at_heaviest_].from; k < blocks_[at_heaviest_].end && place.line == 0; ++k)
        if (const Instruction& i = m_.instructions[k]; authors(i) && cost(i) != std::pair(0.0, 0.0)) place = {m_.strings[i.file], i.line};
    char s[384];
    if (g_.call) {
      const bool most = all > Work::kMostCall;
      std::snprintf(s, sizeof s, "takes up to %.2g operations in one call, with each loop at its limit, %s", all,
                    most ? "and one thread of the GPU would be at it for a tenth of a second and more; lower the limits of the loops round this line, or give fewer rows at a call"
                         : "most of them here. A call is one thread, which does them one after another: at the limits every frame waits for it, however few calls there are");
      (most ? out_.faults : out_.advice).push_back({place, s});
    } else if (all > Work::kMost) {
      std::snprintf(s, sizeof s, "takes up to %.2g operations at one pixel, with each loop at its limit, and may take %.0g; lower the limits of the loops round this line", all, Work::kMost);
      out_.faults.push_back({place, s});
    } else {
      std::snprintf(s, sizeof s, "takes up to %.2g operations at one pixel, with each loop at its limit, most of them here. What a frame takes is not known from that: it goes by how far the loops do run, often a small part. A Mac goes by the limits, and refuses a frame too wide for them: limits no higher than the loops need keep it from that", all);
      out_.advice.push_back({place, s});
    }
  }

  const Module& m_;
  const Given& g_;
  Work out_;
  std::vector<Block> blocks_;
  std::vector<std::uint32_t> inside_;  // by the id of a result, its block
  std::map<std::uint32_t, std::uint32_t> first_;  // by function, its first block
  std::vector<Loop> loops_;
  std::set<std::uint32_t> heads_;
  std::map<std::pair<std::uint32_t, std::uint32_t>, Range> known_;  // by value and lane
  std::map<std::uint32_t, Range> facts_;                            // of what a loop counts
  std::vector<Counter> counters_;                                   // of the loop in hand
  std::uint32_t limitless_ = 0;
  std::vector<std::set<Pointer>> pointers_;
  std::map<std::uint32_t, std::vector<std::pair<std::uint32_t, std::uint32_t>>> stored_;  // by variable: a value, and its first leaf there
  std::set<std::uint32_t> written_;                                                       // variables something else writes
  std::map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> parameters_;           // by its id: whose, which
  std::map<std::uint32_t, std::vector<const Instruction*>> calls_;                        // by function
  std::map<std::uint32_t, std::vector<std::uint32_t>> returns_;
  std::map<std::uint32_t, Steps> steps_;                     // by counter
  std::map<std::pair<std::uint32_t, bool>, Stay> held_;      // by condition
  static constexpr std::string_view kWrapper = "pld_wrapper.slang";
  static constexpr int kDeepest = 400;                       // expressions this long are not followed
  int deep_ = 0;
  std::map<std::uint32_t, std::pair<double, double>> totals_;
  double heaviest_ = 0;
  std::uint32_t at_heaviest_ = 0;
};

}  // namespace

Work work(const Module& m, const Given& given) { return Loops(m, given).run(); }

}  // namespace palladion::shaderc
