// The MSL target of the kernel walker (codegen.h): straight-line text, one statement per
// value, loops as `for`. The bind group is the argument-buffer struct Slang emits for a
// ParameterBlock (8 bytes per binding, buffer slot 0), which the Metal backend binds.
#include <bit>
#include <cmath>
#include <cstdio>
#include <string>

#include "text_target.h"
#include "palladion/render/expr/abi.h"

namespace palladion::render::expr {

namespace {

using namespace detail;

class Msl final : public TextTarget {
 public:
  explicit Msl(const EmitOptions& o) : o_(o) {}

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
  std::string most(const std::string& x, const std::string& y) const override { return "fmax(" + x + ", " + y + ")"; }

  const EmitOptions& o_;
};

}  // namespace

std::string emit_msl(const Lowered& lowered, const EmitOptions& options) {
  Msl t(options);
  walk_kernel(lowered, options, t);
  return t.source();
}

}  // namespace palladion::render::expr
