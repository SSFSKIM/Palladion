// The MSL target of the kernel walker (codegen.h): straight-line text, one statement per
// value, loops as `for`. The bind group is the argument-buffer struct Slang emits for a
// ParameterBlock (8 bytes per binding, buffer slot 0), which the Metal backend binds.
#include <bit>
#include <cmath>
#include <cstdio>
#include <string>

#include "codegen.h"
#include "palladion/render/expr/abi.h"

namespace palladion::render::expr {

namespace {

using namespace detail;

class Msl final : public Target {
 public:
  explicit Msl(const EmitOptions& o) : o_(o) { text_.push_back(""); }

  V flit(float f) override {
    char b[64];
    if (std::isfinite(f)) {
      std::snprintf(b, sizeof b, "%.9g", static_cast<double>(f));
      std::string s = b;
      if (s.find_first_of(".en") == std::string::npos) s += ".0";
      s += "f";
      if (s[0] == '-') s = "(" + s + ")";
      return lit(s, Ty::F);
    }
    std::snprintf(b, sizeof b, "as_type<float>(0x%08xu)", std::bit_cast<std::uint32_t>(f));
    return lit(b, Ty::F);
  }
  V ulit(std::uint32_t x) override { return lit(std::to_string(x) + "u", Ty::U); }
  V blit(bool x) override { return lit(x ? "true" : "false", Ty::B); }

  V un(Un op, V a) override {
    const std::string& x = text_[a.id];
    switch (op) {
      case Un::FNeg: return def(Ty::F, "-" + x);
      case Un::Not: return def(Ty::B, "!" + x);
      case Un::IsNan: return def(Ty::B, "isnan(" + x + ")");
      case Un::IsInf: return def(Ty::B, "isinf(" + x + ")");
      case Un::SignBit: return def(Ty::B, "signbit(" + x + ")");
      case Un::FAbs: return def(Ty::F, "fabs(" + x + ")");
      case Un::UToF: return def(Ty::F, "float(" + x + ")");
      case Un::FToU: return def(Ty::U, "uint(" + x + ")");
      case Un::FloatBits: return def(Ty::U, "as_type<uint>(" + x + ")");
      case Un::BitsFloat: return def(Ty::F, "as_type<float>(" + x + ")");
    }
    return {};
  }

  V bin(Bin op, V a, V b) override {
    const std::string &x = text_[a.id], &y = text_[b.id];
    auto infix = [&](Ty t, const char* o) { return def(t, x + " " + o + " " + y); };
    switch (op) {
      case Bin::FAdd: return infix(Ty::F, "+");
      case Bin::FSub: return infix(Ty::F, "-");
      case Bin::FMul: return infix(Ty::F, "*");
      case Bin::FDiv: return infix(Ty::F, "/");
      case Bin::FLt: return infix(Ty::B, "<");
      case Bin::FLe: return infix(Ty::B, "<=");
      case Bin::FEq: return infix(Ty::B, "==");
      case Bin::FMax: return def(Ty::F, "fmax(" + x + ", " + y + ")");
      case Bin::And: return infix(Ty::B, "&&");
      case Bin::Or: return infix(Ty::B, "||");
      case Bin::IAdd: return infix(Ty::U, "+");
      case Bin::IMul: return infix(Ty::U, "*");
      case Bin::UDiv: return infix(Ty::U, "/");
      case Bin::UMod: return infix(Ty::U, "%");
      case Bin::ULt: return infix(Ty::B, "<");
      case Bin::UEq: return infix(Ty::B, "==");
      case Bin::Xor: return infix(Ty::U, "^");
      case Bin::Shr: return infix(Ty::U, ">>");
    }
    return {};
  }

  V call(ExprOp op, V a, V b) override {
    std::string f(find_lowering(static_cast<std::uint32_t>(op))->msl);
    if (!o_.metal_fast_math && f.starts_with("fast::")) f = "precise::" + f.substr(6);
    return def(Ty::F, f + "(" + text_[a.id] + (b ? ", " + text_[b.id] : std::string()) + ")");
  }

  V sel(V c, V a, V b) override { return def(a.ty, text_[c.id] + " ? " + text_[a.id] + " : " + text_[b.id]); }

  V load(Buf buf, V index) override {
    static const char* name[] = {"job", "leaves", "aux", "uv", "out"};
    const Ty t = buf == Buf::Leaves || buf == Buf::Uv ? Ty::F : Ty::U;
    return def(t, std::string("g->") + name[static_cast<int>(buf)] + "[" + text_[index.id] + "]");
  }
  void store(V index, V value) override { line("g->out[" + text_[index.id] + "] = " + text_[value.id] + ";"); }
  V gid(int k) override { return lit(k == 0 ? "gid.x" : k == 1 ? "gid.y" : "gid.z", Ty::U); }
  std::uint32_t texel(V texture, V x, V y) override {
    const std::string name = "x" + std::to_string(text_.size());
    line("float4 " + name + " = g_textures[" + text_[texture.id] + "].read(uint2(" + text_[x.id] + ", " + text_[y.id] + "), 0u);");
    return lit(name, Ty::F).id;
  }
  V component(std::uint32_t texel, std::uint32_t k) override { return lit(text_[texel] + "." + "xyzw"[k], Ty::F); }
  void return_if(V c) override { line("if (" + text_[c.id] + ") return;"); }

  std::vector<V> loop_begin(std::uint32_t trips, std::span<const V> init, V& index) override {
    const std::uint32_t n = loops_++;
    std::vector<V> st;
    for (std::size_t j = 0; j < init.size(); ++j) {
      const std::string name = "s" + std::to_string(n) + "_" + std::to_string(j);
      line(std::string(type(init[j].ty)) + " " + name + " = " + text_[init[j].id] + ";");
      st.push_back(lit(name, init[j].ty));
    }
    const std::string k = "k" + std::to_string(n);
    line("for (uint " + k + " = 0u; " + k + " < " + std::to_string(trips) + "u; ++" + k + ") {");
    ++indent_;
    open_.push_back(st);
    index = def(Ty::F, "float(" + k + ")");
    return st;
  }

  std::vector<V> loop_end(std::span<const V> updates) override {
    std::vector<V> st = open_.back();
    open_.pop_back();
    // Updates are taken from the states at the iteration's start: copy, then assign.
    std::vector<std::string> tmp;
    for (std::size_t j = 0; j < updates.size(); ++j) tmp.push_back(text_[def(st[j].ty, text_[updates[j].id]).id]);
    for (std::size_t j = 0; j < updates.size(); ++j) line(text_[st[j].id] + " = " + tmp[j] + ";");
    --indent_;
    line("}");
    return st;
  }

  std::string source() const {
    using namespace abi;
    std::string s =
        "// An ExprIR kernel (Palladion K8): generated, do not edit.\n"
        "#include <metal_stdlib>\n"
        "using namespace metal;\n"
        "struct PldExprGroup {\n"
        "    const device uint* job;\n"
        "    const device float* leaves;\n"
        "    const device uint* aux;\n"
        "    const device float* uv;\n"
        "    device uint* out;\n"
        "};\n";
    s += "[[kernel]] void " + std::string(kKernelEntry) +
         "(uint3 gid [[thread_position_in_grid]], PldExprGroup constant* g [[buffer(0)]]) {\n";
    s += body_;
    s += "}\n";
    return s;
  }

 private:
  static const char* type(Ty t) { return t == Ty::F ? "float" : t == Ty::B ? "bool" : "uint"; }
  V lit(const std::string& s, Ty t) {
    text_.push_back(s);
    return {static_cast<std::uint32_t>(text_.size() - 1), t};
  }
  V def(Ty t, const std::string& expr) {
    const std::string name = "t" + std::to_string(text_.size());
    line(std::string(type(t)) + " " + name + " = " + expr + ";");
    return lit(name, t);
  }
  void line(const std::string& s) {
    body_.append(4 * (indent_ + 1), ' ');
    body_ += s;
    body_ += '\n';
  }

  const EmitOptions& o_;
  std::vector<std::string> text_;
  std::string body_;
  int indent_ = 0;
  std::uint32_t loops_ = 0;
  std::vector<std::vector<V>> open_;
};

}  // namespace

std::string emit_msl(const Lowered& lowered, const EmitOptions& options) {
  Msl t(options);
  walk_kernel(lowered, options, t);
  return t.source();
}

}  // namespace palladion::render::expr
