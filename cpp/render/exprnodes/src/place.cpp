#include "palladion/render/exprnodes/place.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "spirv_target.h"

namespace palladion::render::exprnodes {
namespace {
using namespace spirv;

struct At {
  std::uint32_t op, size;
  const std::uint32_t* words;  // the first is the instruction's own
};
std::vector<At> instructions(std::span<const std::uint32_t> m) {
  std::vector<At> out;
  for (std::size_t at = 5; at < m.size();) {
    const std::uint32_t size = m[at] >> 16;
    if (!size || at + size > m.size()) throw std::logic_error("exprnodes: the kernel round a formula is no module");
    out.push_back({m[at] & 0xffffu, size, m.data() + at});
    at += size;
  }
  return out;
}
/// The id that an instruction of a function's body defines, or 0.
std::uint32_t result_of(const At& i) {
  switch (i.op) {
    case OpStore: case OpLoopMerge: case OpSelectionMerge: case OpBranch: case OpBranchConditional: case OpReturn: case OpReturnValue: case OpFunctionEnd: return 0;
    case OpLabel: return i.words[1];
    default: return i.size > 2 ? i.words[2] : 0;
  }
}

class Function final : public Body {
 public:
  explicit Function(std::span<const std::uint32_t> host) : host_(host), all_(instructions(host)) {
    next_ = host[3];
    std::uint32_t function = 0;
    for (const At& i : all_)
      if (i.op == OpName && std::strstr(reinterpret_cast<const char*>(i.words + 2), kPlaceFunction)) function = i.words[1];
    std::uint32_t whole = 0, vec2 = 0;
    for (const At& i : all_) {
      if (i.op == OpExtInstImport) glsl_ = i.words[1];
      if (i.op == OpTypeBool) tBool_ = i.words[1];
      if (i.op == OpTypeInt && i.words[2] == 32 && !i.words[3]) tU32_ = i.words[1];
      if (i.op == OpTypeFloat && i.words[2] == 32) tF32_ = i.words[1];
      if (i.op != OpTypePointer) continue;
      if (i.words[2] == ScPhysicalStorageBuffer && i.words[3] == tU32_ && tU32_) pBufU_ = i.words[1];
      if (i.words[2] == ScPhysicalStorageBuffer && i.words[3] == tF32_ && tF32_) pBufF_ = i.words[1];
      if (i.words[2] == ScFunction) (i.words[3] == tF32_ ? pFnF_ : i.words[3] == tBool_ ? pFnB_ : i.words[3] == tU32_ ? pFnU_ : other_) = i.words[1];
    }
    first_ = std::size_t(std::ranges::find_if(all_, [&](const At& i) { return i.op == OpFunction && i.words[2] == function; }) - all_.begin());
    if (!function || first_ == all_.size()) throw std::logic_error(std::string("exprnodes: the kernel round a formula has no function ") + kPlaceFunction);
    whole = all_[first_].words[1];
    body_ = first_ + 1;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> given;  // type and id
    for (; all_[body_].op == OpFunctionParameter; ++body_) given.emplace_back(all_[body_].words[1], all_[body_].words[2]);
    for (end_ = body_; all_[end_].op != OpFunctionEnd; ++end_) {}
    const auto type_at = [&](std::uint32_t id) { return *std::ranges::find_if(all_, [&](const At& i) { return i.op >= OpTypeVoid && i.op <= OpTypeFunction && i.words[1] == id; }); };
    const At result = type_at(whole);
    bool ok = given.size() == 3 && result.op == OpTypeStruct && result.size == 5 && given[1].first == pBufF_ && given[2].first == pBufU_ && glsl_ && tBool_ && tU32_ && tF32_;
    for (int k = 0; ok && k < 3; ++k) {
      const At v = type_at(result.words[2 + k]);
      ok = v.op == OpTypeVector && v.words[2] == tF32_ && v.words[3] == 3;
      vec3_[k] = result.words[2 + k];
    }
    vec2 = ok ? given[0].first : 0;
    ok = ok && type_at(vec2).op == OpTypeVector && type_at(vec2).words[3] == 2;
    if (!ok) throw std::logic_error(std::string("exprnodes: ") + kPlaceFunction + " takes or gives something else than its formula does");
    whole_ = whole;
    for (auto [pointer, to] : {std::pair{&pFnF_, tF32_}, {&pFnU_, tU32_}, {&pFnB_, tBool_}})
      if (!*pointer) *pointer = id(), types_.op(OpTypePointer, {*pointer, ScFunction, to});
    for (const std::uint32_t pointer : {pBufF_, pBufU_})
      if (std::ranges::none_of(all_, [&](const At& i) { return i.op == OpDecorate && i.words[1] == pointer && i.words[2] == DecArrayStride; })) deco_.op(OpDecorate, {pointer, DecArrayStride, 4});
    buf_[int(Buf::Leaves)] = given[1].second, buf_[int(Buf::Aux)] = given[2].second;
    label_ = id();
    u = inst(OpCompositeExtract, Ty::F, {given[0].second, 0}), v = inst(OpCompositeExtract, Ty::F, {given[0].second, 1});
  }
  V u, v;

  V gid(int) override { throw std::logic_error("exprnodes: a formula asks for no thread"); }

  std::vector<std::uint32_t> module(const Answer& a) {
    std::uint32_t part[3];
    for (int k = 0; k < 3; ++k) {
      const V* from = k ? a.slope[k - 1] : a.at;
      part[k] = id();
      code_.op(OpCompositeConstruct, {vec3_[k], part[k], from[0].id, from[1].id, from[2].id});
    }
    const std::uint32_t result = id();
    code_.op(OpCompositeConstruct, {whole_, result, part[0], part[1], part[2]});
    code_.op(OpReturnValue, {result});

    std::set<std::uint32_t> gone;
    for (std::size_t k = body_; k < end_; ++k) gone.insert(result_of(all_[k]));
    std::vector<std::uint32_t> out(host_.begin(), host_.begin() + 5);
    out[3] = next_;
    const auto put = [&](const Words& w) { out.insert(out.end(), w.w.begin(), w.w.end()); };
    bool types = false, functions = false;
    for (std::size_t k = 0; k < all_.size(); ++k) {
      const At& i = all_[k];
      if (!types && i.op >= OpTypeVoid && i.op <= OpVariable) types = true, put(deco_);
      if (!functions && i.op == OpFunction) functions = true, put(types_);
      if (k >= body_ && k < end_) continue;
      if (k == end_) {
        out.insert(out.end(), {2u << 16 | OpLabel, label_});
        put(vars_), put(code_);
      }
      if ((i.op == OpName || i.op == OpDecorate) && gone.contains(i.words[1])) continue;
      out.insert(out.end(), i.words, i.words + i.size);
    }
    return out;
  }

 private:
  std::span<const std::uint32_t> host_;
  std::vector<At> all_;
  std::size_t first_ = 0, body_ = 0, end_ = 0;
  std::uint32_t whole_ = 0, vec3_[3] = {}, label_ = 0, other_ = 0;
};

}  // namespace

std::vector<std::uint32_t> place_spirv(std::span<const std::uint32_t> host, const expr::Lowered& lowered) {
  Function f(host);
  return f.module(walk_place(lowered, {}, f, f.u, f.v));
}

std::shared_ptr<const gpu::ShaderModule> place_module(const gpu::ShaderModule& host, const expr::Lowered& lowered) {
  auto m = std::make_shared<gpu::ShaderModule>(host);
  m->id = host.id + ".place." + lowered.structure.hex();
  std::vector<std::uint32_t> words(host.spirv.size() / 4);
  std::memcpy(words.data(), host.spirv.data(), host.spirv.size());
  words = place_spirv(words, lowered);
  m->spirv.resize(words.size() * 4);
  std::memcpy(m->spirv.data(), words.data(), m->spirv.size());
  m->msl.clear();
  return m;
}

PlaceCost place_cost(const gpu::ShaderModule& module, std::uint32_t most) {
  std::vector<std::uint32_t> words(module.spirv.size() / 4);
  std::memcpy(words.data(), module.spirv.data(), module.spirv.size());
  const std::vector<At> all = instructions(words);
  std::uint32_t function = 0;
  for (const At& i : all)
    if (i.op == OpName && std::strstr(reinterpret_cast<const char*>(i.words + 2), kPlaceFunction)) function = i.words[1];
  const auto from = std::ranges::find_if(all, [&](const At& i) { return i.op == OpFunction && i.words[2] == function; });
  if (!function || from == all.end()) throw std::logic_error(std::string("exprnodes: a module without ") + kPlaceFunction);
  const std::span body(from, std::ranges::find(from, all.end(), OpFunctionEnd, &At::op));

  const auto value_of = [](const At& i) { return i.op == OpLabel || i.op == OpFunction || i.op == OpPtrAccessChain ? 0 : result_of(i); };
  PlaceCost out;
  for (const At& i : body) out.instructions += value_of(i) != 0;
  if (out.instructions > most) return out;

  // From where to where each value is held: a variable from its first store on, though all stand at the function's head. An
  // address is worked out where it is read, and is none.
  struct Held {
    std::size_t from, to;
  };
  std::unordered_map<std::uint32_t, Held> values;
  std::unordered_map<std::uint32_t, std::size_t> labels;
  std::vector<std::pair<std::size_t, std::uint32_t>> loops;  // where each begins, and its merge's label
  std::unordered_set<std::uint32_t> variables;  // not stored to yet
  for (std::size_t k = 0; k < body.size(); ++k) {
    const At& i = body[k];
    if (i.op == OpLabel) labels[i.words[1]] = k;
    if (i.op == OpLoopMerge) loops.emplace_back(k, i.words[1]);
    for (std::uint32_t w = 1; w < i.size; ++w)
      if (const auto it = values.find(i.words[w]); it != values.end()) {
        if (variables.erase(i.words[w])) it->second.from = k;
        it->second.to = k;
      }
    if (const std::uint32_t id = value_of(i)) {
      values[id] = {k, k};
      if (i.op == OpVariable) variables.insert(id);
    }
  }
  // What a loop reads of before it is held until the loop is done: the inner ones first, which an outer one encloses.
  for (auto it = loops.rbegin(); it != loops.rend(); ++it) {
    const std::size_t end = labels.at(it->second);
    for (auto& [id, v] : values)
      if (v.from < it->first && v.to > it->first && v.to < end) v.to = end;
  }
  std::vector<std::int32_t> more(body.size() + 1, 0);
  for (const auto& [id, v] : values) ++more[v.from], --more[v.to];
  std::int32_t now = 0;
  for (const std::int32_t m : more) now += m, out.held = std::max(out.held, std::uint32_t(std::max(now, 0)));
  return out;
}

}  // namespace palladion::render::exprnodes
