// The Slang target of the walker (codegen.h), for a formula that a package's shader asks at places of its own (package.fbs ShaderFormula).
// Its constants stand in the text, where the compiler can work with them: the text is part of what the shader is compiled from.
#include <bit>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>

#include "text_target.h"

namespace palladion::render::expr {
namespace {

using namespace detail;

class Slang final : public TextTarget {
 public:
  explicit Slang(const std::vector<float>& constants) : constants_(constants) {}

  V flit(float f) override {
    if (!std::isfinite(f)) return bits(std::bit_cast<std::uint32_t>(f));
    char b[64];
    std::snprintf(b, sizeof b, "%.9g", static_cast<double>(f));
    std::string s = b;
    if (s.find_first_of(".e") == std::string::npos) s += ".0";
    return lit(std::signbit(f) ? "(" + s + ")" : s, Ty::F);
  }
  V ulit(std::uint32_t x) override {
    const V v = TextTarget::ulit(x);
    whole_[v.id] = x;
    return v;
  }

  V un(Un op, V a) override {
    const std::string& x = text_[a.id];
    switch (op) {
      case Un::FNeg: return def(Ty::F, "-" + x);
      case Un::Not: return def(Ty::B, "!" + x);
      case Un::IsNan: return def(Ty::B, "isnan(" + x + ")");
      case Un::IsInf: return def(Ty::B, "isinf(" + x + ")");
      case Un::SignBit: return def(Ty::B, "asint(" + x + ") < 0");
      case Un::FAbs: return def(Ty::F, "abs(" + x + ")");
      case Un::UToF: return def(Ty::F, "float(" + x + ")");
      case Un::FToU: return def(Ty::U, "uint(" + x + ")");
      case Un::FloatBits: return def(Ty::U, "asuint(" + x + ")");
      case Un::BitsFloat:
        if (const auto known = whole_.find(a.id); known != whole_.end()) return flit(std::bit_cast<float>(known->second));
        return def(Ty::F, "asfloat(" + x + ")");
    }
    return {};
  }

  V call(ExprOp op, V a, V b) override {
    std::string f(find_lowering(static_cast<std::uint32_t>(op))->msl);
    if (f.starts_with("fast::")) f = f.substr(6);
    return def(Ty::F, f + "(" + text_[a.id] + (b ? ", " + text_[b.id] : std::string()) + ")");
  }

  V sel(V c, V a, V b) override { return def(a.ty, "select(" + text_[c.id] + ", " + text_[a.id] + ", " + text_[b.id] + ")"); }

  /// A formula of a place has constants to load, and nothing else.
  V load(Buf, V index) override { return ulit(std::bit_cast<std::uint32_t>(constants_.at(whole_.at(index.id)))); }
  void store(V, V) override {}
  V gid(int) override { return ulit(0); }
  void return_if(V) override {}

  V argument(const std::string& s) { return lit(s, Ty::F); }
  std::string source(std::span<const V> out) const {
    std::string s = body_ + "    return float4(";
    for (std::size_t k = 0; k < 4; ++k) s += (k ? ", " : "") + (k < out.size() ? text_[out[k].id] : "0.0");
    return s + ");\n";
  }

 private:
  V bits(std::uint32_t b) {
    char s[32];
    std::snprintf(s, sizeof s, "asfloat(0x%08xu)", b);
    return lit(s, Ty::F);
  }
  std::string most(const std::string& x, const std::string& y) const override { return "max(" + x + ", " + y + ")"; }

  const std::vector<float>& constants_;
  std::map<std::uint32_t, std::uint32_t> whole_;  // by a value's id, the whole number that it is written as
};

}  // namespace

std::string emit_slang(const Lowered& lowered, std::uint32_t takes, std::uint32_t first) {
  Slang t(lowered.constants);
  std::vector<V> arguments;
  for (std::uint32_t k = 0; k < lowered.arguments; ++k)
    arguments.push_back(t.argument(k < takes ? std::string("x.") + "xyzw"[k] : "pldGiven[" + std::to_string(first + k - takes) + "]"));
  return t.source(walk_place(lowered, arguments, t));
}

}  // namespace palladion::render::expr
