#include "emit.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace s5 {

static std::string lit(double k, Dialect d) {
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.9g", (double)(float)k);
  std::string s = buf;
  if (s.find_first_of(".en") == std::string::npos) s += ".0";
  if (d != Dialect::WGSL || true) s += "f";
  if (s[0] == '-') s = "(" + s + ")";
  return s;
}

namespace {
struct Sym { std::string v, a, b; bool az = true, bz = true; };

struct TextEmitter {
  Dialect d; std::ostringstream os;
  explicit TextEmitter(Dialect d) : d(d) {}
  const char* F() const { return d == Dialect::WGSL ? "f32" : "float"; }
  void decl(const std::string& name, const std::string& expr, bool is_bool = false) {
    if (d == Dialect::WGSL) os << "  let " << name << ": " << (is_bool ? "bool" : "f32") << " = " << expr << ";\n";
    else os << "  " << (is_bool ? "bool" : "float") << " " << name << " = " << expr << ";\n";
  }
  std::string sel(const std::string& c, const std::string& x, const std::string& y) const {
    return d == Dialect::WGSL ? "select(" + y + ", " + x + ", " + c + ")" : "(" + c + " ? " + x + " : " + y + ")";
  }
  std::string zero() const { return "0.0f"; }
};
}

std::string emit_kernel(const Graph& g, Dialect d, const EmitOptions& o, std::vector<float>* consts) {
  TextEmitter E(d);
  std::vector<Sym> S(g.nodes.size());
  std::vector<int> live = live_nodes(g);
  std::vector<float> cs;
  auto add = [&](const std::string& x, bool xz, const std::string& y, bool yz, std::string& out, bool& oz) {
    if (xz && yz) { oz = true; return; }
    oz = false; out = xz ? y : yz ? x : "(" + x + " + " + y + ")";
  };
  for (int i : live) {
    const Node& n = g.nodes[i];
    Sym& r = S[i];
    std::string id = std::to_string(i);
    std::string vn = "v" + id, an = "a" + id, bn = "b" + id;
    const Sym* A = n.a >= 0 ? &S[n.a] : nullptr; const Sym* B = n.b >= 0 ? &S[n.b] : nullptr;
    const Sym* C = n.c >= 0 ? &S[n.c] : nullptr;
    auto D = [&](bool zero, const std::string& name, const std::string& expr, std::string& slot, bool& z) {
      z = zero; if (!zero) { E.decl(name, expr); slot = name; }
    };
    switch (n.op) {
      case Op::Const:
        if (o.hoist_constants) { E.decl(vn, "gC[" + std::to_string(cs.size()) + "]"); cs.push_back((float)n.k); r.v = vn; }
        else r.v = lit(n.k, d);
        break;
      case Op::U: r.v = "u"; r.a = "1.0f"; r.az = false; break;
      case Op::V: r.v = "v"; r.b = "1.0f"; r.bz = false; break;
      case Op::T: r.v = "t"; break;
      case Op::Add: E.decl(vn, A->v + " + " + B->v); r.v = vn;
        { std::string x; bool z; add(A->a, A->az, B->a, B->az, x, z); D(z, an, x, r.a, r.az);
          add(A->b, A->bz, B->b, B->bz, x, z); D(z, bn, x, r.b, r.bz); } break;
      case Op::Sub: E.decl(vn, A->v + " - " + B->v); r.v = vn;
        { auto sub = [&](const std::string& x, bool xz, const std::string& y, bool yz) {
            return xz ? "(-" + y + ")" : yz ? x : "(" + x + " - " + y + ")"; };
          D(A->az && B->az, an, sub(A->a, A->az, B->a, B->az), r.a, r.az);
          D(A->bz && B->bz, bn, sub(A->b, A->bz, B->b, B->bz), r.b, r.bz); } break;
      case Op::Mul: E.decl(vn, A->v + " * " + B->v); r.v = vn;
        { std::string x; bool z;
          add(A->a + " * " + B->v, A->az, A->v + " * " + B->a, B->az, x, z); D(z, an, x, r.a, r.az);
          add(A->b + " * " + B->v, A->bz, A->v + " * " + B->b, B->bz, x, z); D(z, bn, x, r.b, r.bz); } break;
      case Op::Div: E.decl(vn, A->v + " / " + B->v); r.v = vn;
        { auto dq = [&](const std::string& x, bool xz, const std::string& y, bool yz) {
            std::string num = xz ? "(-(" + vn + " * " + y + "))" : yz ? x : "(" + x + " - " + vn + " * " + y + ")";
            return num + " / " + B->v; };
          D(A->az && B->az, an, dq(A->a, A->az, B->a, B->az), r.a, r.az);
          D(A->bz && B->bz, bn, dq(A->b, A->bz, B->b, B->bz), r.b, r.bz); } break;
      case Op::Neg: E.decl(vn, "-" + A->v); r.v = vn;
        D(A->az, an, "-" + A->a, r.a, r.az); D(A->bz, bn, "-" + A->b, r.b, r.bz); break;
      case Op::Sin: case Op::Cos: case Op::Tan: case Op::Exp: case Op::Log: case Op::Sqrt: {
        static const char* fn[] = {"sin", "cos", "tan", "exp", "log", "sqrt"};
        const char* f = fn[(int)n.op - (int)Op::Sin];
        E.decl(vn, std::string(f) + "(" + A->v + ")"); r.v = vn;
        if (A->az && A->bz) break;
        std::string k;  // derivative factor
        switch (n.op) {
          case Op::Sin: E.decl("c" + id, "cos(" + A->v + ")"); k = "c" + id; break;
          case Op::Cos: E.decl("s" + id, "sin(" + A->v + ")"); k = "(-s" + id + ")"; break;
          case Op::Tan: E.decl("k" + id, "1.0f + " + vn + " * " + vn); k = "k" + id; break;
          case Op::Exp: k = vn; break;
          default: break;
        }
        auto der = [&](const std::string& x) {
          if (n.op == Op::Log) return x + " / " + A->v;
          if (n.op == Op::Sqrt) return x + " / (2.0f * " + vn + ")";
          return k + " * " + x;
        };
        D(A->az, an, der(A->a), r.a, r.az); D(A->bz, bn, der(A->b), r.b, r.bz);
      } break;
      case Op::Abs: {
        std::string c = "c" + id; E.decl(c, A->v + " < 0.0f", true);
        E.decl(vn, E.sel(c, "-" + A->v, A->v)); r.v = vn;
        D(A->az, an, E.sel(c, "-" + A->a, A->a), r.a, r.az); D(A->bz, bn, E.sel(c, "-" + A->b, A->b), r.b, r.bz);
      } break;
      case Op::Floor: E.decl(vn, "floor(" + A->v + ")"); r.v = vn; break;
      case Op::Min: case Op::Max: {
        std::string c = "c" + id;
        E.decl(c, n.op == Op::Min ? A->v + " < " + B->v : B->v + " < " + A->v, true);
        E.decl(vn, E.sel(c, A->v, B->v)); r.v = vn;
        D(A->az && B->az, an, E.sel(c, A->az ? E.zero() : A->a, B->az ? E.zero() : B->a), r.a, r.az);
        D(A->bz && B->bz, bn, E.sel(c, A->bz ? E.zero() : A->b, B->bz ? E.zero() : B->b), r.b, r.bz);
      } break;
      case Op::Lt: E.decl(vn, A->v + " < " + B->v, true); r.v = vn; break;
      case Op::Eq: E.decl(vn, A->v + " == " + B->v, true); r.v = vn; break;
      case Op::Select: {
        E.decl(vn, E.sel(A->v, B->v, C->v)); r.v = vn;
        D(B->az && C->az, an, E.sel(A->v, B->az ? E.zero() : B->a, C->az ? E.zero() : C->a), r.a, r.az);
        D(B->bz && C->bz, bn, E.sel(A->v, B->bz ? E.zero() : B->b, C->bz ? E.zero() : C->b), r.b, r.bz);
      } break;
      default: break;
    }
  }
  if (consts) *consts = cs;
  auto comp = [&](int k, char w) -> std::string {
    const Sym& s = S[g.out[k]];
    if (w == 'v') return s.v; if (w == 'a') return s.az ? E.zero() : s.a; return s.bz ? E.zero() : s.b;
  };
  std::string body = E.os.str();
  std::string F3 = d == Dialect::WGSL ? "vec3<f32>" : "float3";
  auto v3 = [&](char w) { return F3 + "(" + comp(0, w) + ", " + comp(1, w) + ", " + comp(2, w) + ")"; };
  std::ostringstream k;
  char nonce[64]; std::snprintf(nonce, sizeof nonce, "%.1f", o.nonce);
  if (d == Dialect::WGSL) {
    k << "struct Params { count: u32, mode: u32, gridW: u32, gridH: u32, u0: f32, u1: f32, v0: f32, v1: f32,"
         " t: f32, surface: f32, p1: f32, p2: f32 };\n"
         "struct EvalR { P: vec3<f32>, Pu: vec3<f32>, Pv: vec3<f32> };\n"
         "@group(0) @binding(0) var<storage, read> gP: Params;\n"
         "@group(0) @binding(1) var<storage, read> gUV: array<vec2<f32>>;\n"
         "@group(0) @binding(2) var<storage, read_write> gOut: array<f32>;\n"
         "@group(0) @binding(3) var<storage, read> gC: array<f32>;\n"
      << "const NONCE: f32 = " << nonce << ";\n"
      << "fn eval_expr(u: f32, v: f32, t: f32) -> EvalR {\n" << body
      << "  return EvalR(" << v3('v') << ", " << v3('a') << ", " << v3('b') << ");\n}\n"
         "@compute @workgroup_size(64)\n"
         "fn s5_main(@builtin(global_invocation_id) gid: vec3<u32>) {\n"
         "  let i = gid.x;\n"
         "  if (i == 0u) { gOut[0] = NONCE; }\n"
         "  if (i >= gP.count) { return; }\n"
         "  var u: f32; var v: f32;\n"
         "  if (gP.mode == 0u) { let q = gUV[i]; u = q.x; v = q.y; } else {\n"
         "    let x = i % gP.gridW; let y = i / gP.gridW;\n"
         "    u = gP.u0 + (gP.u1 - gP.u0) * (f32(x) / f32(gP.gridW - 1u));\n"
         "    v = gP.v0 + (gP.v1 - gP.v0) * (f32(y) / f32(max(gP.gridH, 2u) - 1u)); }\n"
         "  let r = eval_expr(u, v, gP.t);\n"
         "  var n: vec3<f32>;\n"
         "  if (gP.surface != 0.0) { n = normalize(cross(r.Pu, r.Pv)); } else { n = normalize(r.Pu); }\n"
         "  if (gP.mode == 0u) { let o = 4u + 12u * i;\n"
         "    gOut[o] = r.P.x; gOut[o+1u] = r.P.y; gOut[o+2u] = r.P.z; gOut[o+3u] = r.Pu.x; gOut[o+4u] = r.Pu.y; gOut[o+5u] = r.Pu.z;\n"
         "    gOut[o+6u] = r.Pv.x; gOut[o+7u] = r.Pv.y; gOut[o+8u] = r.Pv.z; gOut[o+9u] = n.x; gOut[o+10u] = n.y; gOut[o+11u] = n.z;\n"
         "  } else { let o = 4u + 8u * i;\n"
         "    gOut[o] = r.P.x; gOut[o+1u] = r.P.y; gOut[o+2u] = r.P.z; gOut[o+3u] = 1.0; gOut[o+4u] = n.x; gOut[o+5u] = n.y; gOut[o+6u] = n.z; gOut[o+7u] = 0.0; }\n"
         "}\n";
    return k.str();
  }
  const bool msl = d == Dialect::MSL;
  std::string evalsig = msl
    ? "static inline void eval_expr(float u, float v, float t, thread float3& P, thread float3& Pu, thread float3& Pv, device const float* gC)"
    : "void eval_expr(float u, float v, float t, out float3 P, out float3 Pu, out float3 Pv)";
  std::string evalfn = evalsig + " {\n" + body + "  P = " + v3('v') + ";\n  Pu = " + v3('a') + ";\n  Pv = " + v3('b') + ";\n}\n";
  return (msl ? std::string("#include <metal_stdlib>\nusing namespace metal;\n") : std::string())
    + "struct Params { uint count; uint mode; uint gridW; uint gridH; float u0; float u1; float v0; float v1;"
      " float t; float surface; float p1; float p2; };\n"
    + (msl ? "constant float NONCE = " : "static const float NONCE = ") + nonce + "f;\n"
    + (msl ? std::string() :
        "[[vk::binding(0,0)]] StructuredBuffer<Params> gP;\n"
        "[[vk::binding(1,0)]] StructuredBuffer<float2> gUV;\n"
        "[[vk::binding(2,0)]] RWStructuredBuffer<float> gOut;\n"
        "[[vk::binding(3,0)]] StructuredBuffer<float> gC;\n")
    + evalfn
    + (msl
        ? "kernel void s5_main(device const Params* gPp [[buffer(0)]], device const float2* gUV [[buffer(1)]],\n"
          "  device float* gOut [[buffer(2)]], device const float* gC [[buffer(3)]], uint i [[thread_position_in_grid]]) {\n"
          "  const Params p = gPp[0];\n"
        : "[shader(\"compute\")] [numthreads(64, 1, 1)]\n"
          "void s5_main(uint3 gid : SV_DispatchThreadID) {\n"
          "  uint i = gid.x; const Params p = gP[0];\n")
    + "  if (i == 0u) gOut[0] = NONCE;\n"
      "  if (i >= p.count) return;\n"
      "  float u, v;\n"
      "  if (p.mode == 0u) { float2 q = gUV[i]; u = q.x; v = q.y; } else {\n"
      "    uint x = i % p.gridW; uint y = i / p.gridW;\n"
      "    u = p.u0 + (p.u1 - p.u0) * (float(x) / float(p.gridW - 1u));\n"
      "    v = p.v0 + (p.v1 - p.v0) * (float(y) / float(max(p.gridH, 2u) - 1u)); }\n"
      "  float3 P, Pu, Pv;\n"
    + (msl ? "  eval_expr(u, v, p.t, P, Pu, Pv, gC);\n" : "  eval_expr(u, v, p.t, P, Pu, Pv);\n")
    + "  float3 n = (p.surface != 0.0f) ? normalize(cross(Pu, Pv)) : normalize(Pu);\n"
      "  if (p.mode == 0u) { uint o = 4u + 12u * i;\n"
      "    gOut[o] = P.x; gOut[o+1] = P.y; gOut[o+2] = P.z; gOut[o+3] = Pu.x; gOut[o+4] = Pu.y; gOut[o+5] = Pu.z;\n"
      "    gOut[o+6] = Pv.x; gOut[o+7] = Pv.y; gOut[o+8] = Pv.z; gOut[o+9] = n.x; gOut[o+10] = n.y; gOut[o+11] = n.z;\n"
      "  } else { uint o = 4u + 8u * i;\n"
      "    gOut[o] = P.x; gOut[o+1] = P.y; gOut[o+2] = P.z; gOut[o+3] = 1.0f; gOut[o+4] = n.x; gOut[o+5] = n.y; gOut[o+6] = n.z; gOut[o+7] = 0.0f; }\n"
      "}\n";
}

std::string interpreter_slang(int R) {
  std::ostringstream s;
  s << "// Fixed interpreter over an ExprIR tape: compiled once per target; an edit uploads a new tape.\n"
       "struct Params { uint count; uint mode; uint gridW; uint gridH; float u0; float u1; float v0; float v1;"
       " float t; float surface; float p1; float p2; };\n"
       "[[vk::binding(0,0)]] StructuredBuffer<Params> gP;\n"
       "[[vk::binding(1,0)]] StructuredBuffer<float2> gUV;\n"
       "[[vk::binding(2,0)]] RWStructuredBuffer<float> gOut;\n"
       "[[vk::binding(3,0)]] StructuredBuffer<uint4> gTape;\n"
       "static const uint MAXR = " << R << ";\n"
       "void eval_expr(float u, float v, float t, out float3 P, out float3 Pu, out float3 Pv) {\n"
       "  float rv[MAXR]; float ra[MAXR]; float rb[MAXR];\n"
       "  P = float3(0.0f); Pu = float3(0.0f); Pv = float3(0.0f);\n"
       "  uint n = gTape[0].x;\n"
       "  for (uint pc = 1u; pc <= n; pc++) {\n"
       "    uint4 I = gTape[pc];\n"
       "    uint op = I.x & 255u; uint d = (I.x >> 8u) & (MAXR - 1u);\n"
       "    uint ia = I.y & (MAXR - 1u); uint ib = I.z & (MAXR - 1u); uint ic = I.w & (MAXR - 1u);\n"
       "    float av = rv[ia], aa = ra[ia], ab = rb[ia];\n"
       "    float bv = rv[ib], ba = ra[ib], bb = rb[ib];\n"
       "    float ov = 0.0f, oa = 0.0f, ob = 0.0f;\n"
       "    switch (op) {\n"
       "      case 0u: ov = asfloat(I.y); break;\n"                                // Const
       "      case 1u: ov = u; oa = 1.0f; break;\n"                                // U
       "      case 2u: ov = v; ob = 1.0f; break;\n"                                // V
       "      case 3u: ov = t; break;\n"                                           // T
       "      case 4u: ov = av + bv; oa = aa + ba; ob = ab + bb; break;\n"
       "      case 5u: ov = av - bv; oa = aa - ba; ob = ab - bb; break;\n"
       "      case 6u: ov = av * bv; oa = aa * bv + av * ba; ob = ab * bv + av * bb; break;\n"
       "      case 7u: { float q = av / bv; ov = q; oa = (aa - q * ba) / bv; ob = (ab - q * bb) / bv; } break;\n"
       "      case 8u: ov = -av; oa = -aa; ob = -ab; break;\n"
       "      case 9u: { float c = cos(av); ov = sin(av); oa = c * aa; ob = c * ab; } break;\n"
       "      case 10u: { float sn = sin(av); ov = cos(av); oa = (-sn) * aa; ob = (-sn) * ab; } break;\n"
       "      case 11u: { float tt = tan(av); float k = 1.0f + tt * tt; ov = tt; oa = k * aa; ob = k * ab; } break;\n"
       "      case 12u: { float e = exp(av); ov = e; oa = e * aa; ob = e * ab; } break;\n"
       "      case 13u: ov = log(av); oa = aa / av; ob = ab / av; break;\n"
       "      case 14u: { float sq = sqrt(av); ov = sq; oa = aa / (2.0f * sq); ob = ab / (2.0f * sq); } break;\n"
       "      case 15u: { bool c = av < 0.0f; ov = c ? -av : av; oa = c ? -aa : aa; ob = c ? -ab : ab; } break;\n"
       "      case 16u: ov = floor(av); break;\n"
       "      case 17u: { bool c = av < bv; ov = c ? av : bv; oa = c ? aa : ba; ob = c ? ab : bb; } break;\n"
       "      case 18u: { bool c = bv < av; ov = c ? av : bv; oa = c ? aa : ba; ob = c ? ab : bb; } break;\n"
       "      case 19u: ov = (av < bv) ? 1.0f : 0.0f; break;\n"
       "      case 20u: ov = (av == bv) ? 1.0f : 0.0f; break;\n"
       "      case 21u: { bool c = av != 0.0f; ov = c ? bv : rv[ic]; oa = c ? ba : ra[ic]; ob = c ? bb : rb[ic]; } break;\n"
       "      case 64u: { if (d == 0u) { P.x = av; Pu.x = aa; Pv.x = ab; } else if (d == 1u) { P.y = av; Pu.y = aa; Pv.y = ab; }\n"
       "                  else { P.z = av; Pu.z = aa; Pv.z = ab; } } break;\n"
       "      default: break;\n"
       "    }\n"
       "    if (op != 64u) { rv[d] = ov; ra[d] = oa; rb[d] = ob; }\n"
       "  }\n"
       "}\n"
       "[shader(\"compute\")] [numthreads(64, 1, 1)]\n"
       "void s5_main(uint3 gid : SV_DispatchThreadID) {\n"
       "  uint i = gid.x; const Params p = gP[0];\n"
       "  if (i == 0u) gOut[0] = -1.0f;\n"
       "  if (i >= p.count) return;\n"
       "  float u, v;\n"
       "  if (p.mode == 0u) { float2 q = gUV[i]; u = q.x; v = q.y; } else {\n"
       "    uint x = i % p.gridW; uint y = i / p.gridW;\n"
       "    u = p.u0 + (p.u1 - p.u0) * (float(x) / float(p.gridW - 1u));\n"
       "    v = p.v0 + (p.v1 - p.v0) * (float(y) / float(max(p.gridH, 2u) - 1u)); }\n"
       "  float3 P, Pu, Pv;\n"
       "  eval_expr(u, v, p.t, P, Pu, Pv);\n"
       "  float3 n = (p.surface != 0.0f) ? normalize(cross(Pu, Pv)) : normalize(Pu);\n"
       "  if (p.mode == 0u) { uint o = 4u + 12u * i;\n"
       "    gOut[o] = P.x; gOut[o+1] = P.y; gOut[o+2] = P.z; gOut[o+3] = Pu.x; gOut[o+4] = Pu.y; gOut[o+5] = Pu.z;\n"
       "    gOut[o+6] = Pv.x; gOut[o+7] = Pv.y; gOut[o+8] = Pv.z; gOut[o+9] = n.x; gOut[o+10] = n.y; gOut[o+11] = n.z;\n"
       "  } else { uint o = 4u + 8u * i;\n"
       "    gOut[o] = P.x; gOut[o+1] = P.y; gOut[o+2] = P.z; gOut[o+3] = 1.0f; gOut[o+4] = n.x; gOut[o+5] = n.y; gOut[o+6] = n.z; gOut[o+7] = 0.0f; }\n"
       "}\n";
  return s.str();
}

Tape compile_tape(const Graph& g) {
  // Linear-scan register allocation in topological order. Constants are rematerialized next to each
  // use rather than held in registers: hash-consing shares a constant across distant terms (the radii of
  // symmetric epicycles), which would otherwise keep it live across the whole tape.
  std::vector<int> live;
  for (int i : live_nodes(g)) if (g.nodes[i].op != Op::Const) live.push_back(i);
  const int N = (int)g.nodes.size();
  std::vector<int> last(N, -1), reg(N, -1);
  const int END = (int)live.size();
  for (int k = 0; k < (int)live.size(); ++k) {
    const Node& n = g.nodes[live[k]];
    for (int o : {n.a, n.b, n.c}) if (o >= 0) last[o] = std::max(last[o], k);
  }
  for (int q = 0; q < g.n_out; ++q) last[g.out[q]] = END;
  std::vector<int> free_regs; int nregs = 0;
  auto alloc = [&]() { int d; if (!free_regs.empty()) { d = free_regs.back(); free_regs.pop_back(); } else d = nregs++; return d; };
  Tape t; t.words = {0, 0, 0, 0};
  auto push = [&](uint32_t x, uint32_t a, uint32_t b, uint32_t c) { t.words.insert(t.words.end(), {x, a, b, c}); t.n_instr++; };
  auto konst = [&](double k) { int d = alloc(); float f = (float)k; uint32_t bits; std::memcpy(&bits, &f, 4);
                               push((uint32_t)Op::Const | ((uint32_t)d << 8), bits, 0, 0); return d; };
  for (int k = 0; k < (int)live.size(); ++k) {
    int i = live[k]; const Node& n = g.nodes[i];
    uint32_t ops[3] = {0, 0, 0}; std::vector<int> temps;
    int srcs[3] = {n.a, n.b, n.c};
    for (int j = 0; j < 3; ++j) {
      int o = srcs[j]; if (o < 0) continue;
      if (g.nodes[o].op == Op::Const) { int d = konst(g.nodes[o].k); temps.push_back(d); ops[j] = (uint32_t)d; }
      else ops[j] = (uint32_t)reg[o];
    }
    for (int d : temps) free_regs.push_back(d);
    for (int o : srcs) if (o >= 0 && g.nodes[o].op != Op::Const && last[o] == k && reg[o] >= 0) { free_regs.push_back(reg[o]); reg[o] = -2 - reg[o]; }
    int d = alloc();  // operands were read into ops[]; the interpreter reads every operand before it writes
    reg[i] = d;
    push((uint32_t)n.op | ((uint32_t)d << 8), ops[0], ops[1], ops[2]);
  }
  for (int q = 0; q < g.n_out; ++q) {
    int o = g.out[q];
    uint32_t r = g.nodes[o].op == Op::Const ? (uint32_t)konst(g.nodes[o].k) : (uint32_t)reg[o];
    push(TAPE_OUT | ((uint32_t)q << 8), r, 0, 0);
  }
  t.words[0] = (uint32_t)t.n_instr; t.words[1] = (uint32_t)nregs; t.n_regs = nregs;
  return t;
}

} // namespace s5
