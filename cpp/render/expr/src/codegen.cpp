#include "codegen.h"

#include <array>
#include <cmath>
#include <map>
#include <stdexcept>

#include "palladion/eval/expr_ops.h"
#include "palladion/render/expr/abi.h"
#include "palladion/render/expr/columns.h"
#include "palladion/render/expr/rows.h"

namespace palladion::render::expr::detail {

std::uint32_t Target::texel(V, V, V) { throw std::logic_error("expr: a kernel that reads textures, for a target that has none"); }
V Target::component(std::uint32_t, std::uint32_t) { return {}; }

namespace {

struct Dual {
  V v;
  V t[kMaxTangents];  // absent: structurally zero
};

struct Walker {
  const Lowered& L;
  const EmitOptions& o;
  Target& T;
  std::vector<std::vector<Dual>> val;     // [scope][node]
  std::vector<std::vector<Dual>> states;  // per body scope
  std::vector<V> index;                   // per body scope: the iteration as a float
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<Dual>> results;
  V leaf_base, u, v;
  V at[3], ways[kMaxTangents][3];  // of a kernel of places: the place, and two ways from it
  V row, step;  // of rows (rows.h); of forms (abi.h), the form's row
  V forms;      // of forms: where `aux` has the uses, and then the leaves
  // Where an argument lies among a table's samples: columns of one table at one argument share it.
  struct Place {
    V i, f, last, scale;  // the sample before it, how far past that, the last sample
    V slope, smooth;      // whether it has a slope, and whether that is the samples' or the segment's
  };
  V texture_base;                                              // of the step
  std::map<std::array<std::uint32_t, 4>, std::uint32_t> texels;  // by scope, the texture, the two places
  std::map<std::array<std::uint32_t, 3>, Place> places;  // by scope, the table's first column, the argument
  std::span<const V> arguments{};  // of a formula of a place

  V zero() { return T.flit(0.0f); }
  V or_zero(V x) { return x ? x : zero(); }

  // ---- tangent arithmetic with structural zeros (expr_ops.cpp's rules)
  /// tmul: a zero tangent stays zero even where the factor is infinite.
  V tmul(V f, V t) {
    if (!t) return {};
    return T.sel(T.bin(Bin::FEq, t, zero()), zero(), T.bin(Bin::FMul, f, t));
  }
  V tadd(V a, V b) { return !a ? b : !b ? a : T.bin(Bin::FAdd, a, b); }
  V tsub(V a, V b) { return !b ? a : !a ? T.un(Un::FNeg, b) : T.bin(Bin::FSub, a, b); }
  /// num / d, with a zero numerator giving zero.
  V tquot(V num, V d) {
    if (!num) return {};
    return T.sel(T.bin(Bin::FEq, num, zero()), zero(), T.bin(Bin::FDiv, num, d));
  }
  bool any(const Dual& a) {
    for (std::uint32_t k = 0; k < L.tangents(); ++k)
      if (a.t[k]) return true;
    return false;
  }
  Dual chain(const Dual& a, V value, V factor) {
    Dual r{value, {}};
    for (std::uint32_t k = 0; k < L.tangents(); ++k) r.t[k] = tmul(factor, a.t[k]);
    return r;
  }

  /// C's pow, case by case (the interpreter's powValue is the same).
  V pow_value(V a, V b) {
    const V inf = T.flit(INFINITY), nan = T.flit(std::nanf(""));
    const V a_inf = T.un(Un::IsInf, a);
    const V p = T.sel(a_inf, T.sel(T.bin(Bin::FLt, b, zero()), zero(), inf), T.call(ExprOp::Pow, T.un(Un::FAbs, a), b));
    const V integer = T.bin(Bin::FEq, T.call(ExprOp::Floor, b), b);
    const V half = T.bin(Bin::FMul, b, T.flit(0.5f));
    const V odd = T.bin(Bin::And, T.bin(Bin::And, integer, T.bin(Bin::FLt, T.un(Un::FAbs, b), T.flit(16777216.0f))),
                        T.un(Un::Not, T.bin(Bin::FEq, T.call(ExprOp::Floor, half), half)));
    const V neg = T.sel(T.bin(Bin::Or, integer, a_inf), T.sel(odd, T.un(Un::FNeg, p), p), nan);
    V r = T.sel(T.bin(Bin::FLt, a, zero()), neg, p);
    // A zero base: 0 for b > 0, +inf for b < 0, signed by an odd b and a's sign.
    const V z0 = T.sel(T.bin(Bin::FLt, zero(), b), zero(), T.sel(T.bin(Bin::FLt, b, zero()), inf, T.flit(1.0f)));
    const V z = T.sel(T.bin(Bin::And, T.un(Un::SignBit, a), odd), T.un(Un::FNeg, z0), z0);
    r = T.sel(T.bin(Bin::FEq, a, zero()), z, r);
    r = T.sel(T.bin(Bin::Or, T.un(Un::IsNan, a), T.un(Un::IsNan, b)), nan, r);
    const V one_case = T.bin(Bin::Or, T.bin(Bin::Or, T.bin(Bin::FEq, b, zero()), T.bin(Bin::FEq, a, T.flit(1.0f))),
                             T.bin(Bin::And, T.bin(Bin::FEq, a, T.flit(-1.0f)), T.un(Un::IsInf, b)));
    return T.sel(one_case, T.flit(1.0f), r);
  }

  /// C's atan2 on the signed axes and with both arguments infinite, where backends
  /// differ; elsewhere the intrinsic.
  V atan2_value(V y, V x) {
    const V pi = T.flit(3.14159265358979f), nan = T.flit(std::nanf(""));
    const V sy = T.sel(T.un(Un::SignBit, y), T.flit(-1.0f), T.flit(1.0f));
    const V y0 = T.bin(Bin::FEq, y, zero()), x0 = T.bin(Bin::FEq, x, zero());
    const V on_y_axis = T.sel(y0, T.bin(Bin::FMul, sy, T.sel(T.un(Un::SignBit, x), pi, zero())),
                              T.bin(Bin::FMul, sy, T.flit(0.5f * 3.14159265358979f)));
    const V on_x_axis = T.sel(T.bin(Bin::FLt, zero(), x), y, T.bin(Bin::FMul, sy, pi));
    const V both_inf = T.bin(Bin::And, T.un(Un::IsInf, y), T.un(Un::IsInf, x));
    const V diagonal = T.bin(Bin::FMul, sy, T.sel(T.bin(Bin::FLt, zero(), x), T.flit(0.25f * 3.14159265358979f),
                                                  T.flit(0.75f * 3.14159265358979f)));
    const V r = T.sel(x0, on_y_axis,
                      T.sel(y0, on_x_axis, T.sel(both_inf, diagonal, T.call(ExprOp::Atan2, y, x))));
    return T.sel(T.bin(Bin::Or, T.un(Un::IsNan, y), T.un(Un::IsNan, x)), nan, r);
  }

  /// sin, tan and sinh, by the first two terms of their series where |x| < 2^-5, which are right to f32's last bit or two there.
  /// The card's own may not be: an L4's are 0 below 4e-7 and off by 7e-6 of their value at 1e-2, so `sin(r) / r` had a hole at a
  /// ripple's middle and a slope that is wrong around it. Only where that is divided again (Lowered::divided); the
  /// interpreter's oddValue is the same.
  V odd_value(ExprOp op, V x, bool divided) {
    if (!divided) return T.call(op, x);
    const V third = T.flit(op == ExprOp::Sin ? -1.0f / 6.0f : op == ExprOp::Tan ? 1.0f / 3.0f : 1.0f / 6.0f);
    const V small = T.bin(Bin::FMul, x, T.bin(Bin::FAdd, T.flit(1.0f), T.bin(Bin::FMul, T.bin(Bin::FMul, x, x), third)));
    return T.sel(T.bin(Bin::FLt, T.un(Un::FAbs, x), T.flit(0x1p-5f)), small, T.call(op, x));
  }

  /// tanh saturated where f32's tanh is 1 (|x| >= 10), so a backend's overflowing form
  /// cannot make it NaN; a signed zero and NaN pass through.
  V tanh_value(V x) {
    const V mten = T.flit(-10.0f);
    // clamp(x, -10, 10) as max(min(x, 10), -10), min(x, 10) = -max(-x, -10).
    const V lo = T.un(Un::FNeg, T.bin(Bin::FMax, T.un(Un::FNeg, x), mten));
    const V c = T.bin(Bin::FMax, lo, mten);
    return T.sel(T.bin(Bin::Or, T.un(Un::IsNan, x), T.bin(Bin::FEq, x, zero())), x, T.call(ExprOp::Tanh, c));
  }

  /// a mod b with the operation table's sign rule (the interpreter's modValue is the
  /// same): the quotient's floor, the remainder from it, b added where the remainder's
  /// sign is not b's, a zero given b's sign. `k`: the quotient of the side taken.
  V mod_value(V a, V b, V& k) {
    const V q = T.call(ExprOp::Floor, T.bin(Bin::FDiv, a, b));
    const V nan = T.flit(std::nanf(""));
    const V p = T.sel(T.un(Un::IsInf, b), T.sel(T.un(Un::IsInf, a), nan, a), T.bin(Bin::FSub, a, T.bin(Bin::FMul, b, q)));
    const V p_neg = T.bin(Bin::FLt, p, zero());
    const V signs_differ = T.sel(T.bin(Bin::FLt, b, zero()), T.un(Un::Not, p_neg), p_neg);
    const V step = T.bin(Bin::And, T.un(Un::Not, T.bin(Bin::FEq, p, zero())), signs_differ);
    k = T.sel(step, T.bin(Bin::FSub, q, T.flit(1.0f)), q);
    const V r = T.sel(step, T.bin(Bin::FAdd, p, b), p);
    return T.sel(T.bin(Bin::FEq, r, zero()), T.sel(T.un(Un::SignBit, b), T.un(Un::FNeg, zero()), zero()), r);
  }

  /// Use `k` at this row, or at the one nearest to `at`: not a number where there is none.
  V value_of_table(std::uint32_t k, const Dual* at) {
    if (L.formed) {
      const auto word = [&](std::uint32_t w) { return T.load(Buf::Aux, whole(forms, k * kUseWords + w)); };
      return T.load(Buf::Leaves, T.bin(Bin::IAdd, word(0), T.bin(Bin::IMul, row, word(2))));
    }
    const auto word = [&](std::uint32_t w) {
      return T.load(Buf::Aux, T.ulit(std::uint32_t(L.constants.size() + kColumnHeader * L.columns.size()) + k * kUseWords + w));
    };
    V which = row, there;
    if (at) {
      const V near = T.call(ExprOp::Floor, T.bin(Bin::FAdd, at->v, T.flit(0.5f)));
      there = T.bin(Bin::And, T.bin(Bin::FLe, zero(), near), T.bin(Bin::FLt, near, T.un(Un::UToF, word(3))));
      which = T.un(Un::FToU, T.sel(there, near, zero()));
    }
    const V from = T.bin(Bin::IAdd, word(0), T.bin(Bin::IMul, step, word(1)));
    const V v = T.load(Buf::Uv, T.bin(Bin::IAdd, from, T.bin(Bin::IMul, which, word(2))));
    return at ? T.sel(there, v, T.flit(std::nanf(""))) : v;
  }

  /// The nearest whole number modulo 2^32; of what is no number, or endless, 0.
  V whole_bits(V x) {
    const V some = T.sel(endless(x), zero(), x), under = T.call(ExprOp::Floor, some);
    const V n = T.bin(Bin::FAdd, under, T.sel(T.bin(Bin::FLe, T.flit(0.5f), T.bin(Bin::FSub, some, under)), T.flit(1.0f), zero()));
    const V size = T.un(Un::FAbs, n), over = T.call(ExprOp::Floor, T.bin(Bin::FMul, size, T.flit(0x1p-32f)));
    const V bits = T.un(Un::FToU, T.bin(Bin::FSub, size, T.bin(Bin::FMul, over, T.flit(0x1p32f))));
    return T.sel(T.bin(Bin::FLt, n, zero()), T.bin(Bin::IMul, bits, T.ulit(0xFFFFFFFFu)), bits);
  }
  V endless(V x) { return T.bin(Bin::Or, T.un(Un::IsNan, x), T.un(Un::IsInf, x)); }
  /// The shader module's random(seed, 0, int3(a, b, c)): PCG's three-dimensional hash.
  V chance(std::uint32_t seed, const Dual* const (&of)[3]) {
    const std::uint32_t with[3] = {seed, 0, seed * 0x85ebca6bu};
    V v[3], none;
    for (int k = 0; k < 3; ++k) {
      if (of[k]) none = none ? T.bin(Bin::Or, none, endless(of[k]->v)) : endless(of[k]->v);
      const V n = of[k] ? T.bin(Bin::Xor, whole_bits(of[k]->v), T.ulit(with[k])) : T.ulit(with[k]);
      v[k] = T.bin(Bin::IAdd, T.bin(Bin::IMul, n, T.ulit(1664525u)), T.ulit(1013904223u));
    }
    const auto stir = [&] {
      const V by[3] = {T.bin(Bin::IMul, v[1], v[2]), T.bin(Bin::IMul, v[2], v[0]), T.bin(Bin::IMul, v[0], v[1])};
      for (int k = 0; k < 3; ++k) v[k] = T.bin(Bin::IAdd, v[k], by[k]);
    };
    stir();
    for (V& x : v) x = T.bin(Bin::Xor, x, T.bin(Bin::Shr, x, T.ulit(16)));
    stir();
    const V share = T.bin(Bin::FMul, T.un(Un::UToF, T.bin(Bin::Shr, v[0], T.ulit(8))), T.flit(0x1p-24f));
    return T.sel(none, T.flit(std::nanf("")), share);
  }

  V whole(V i, std::uint32_t more) { return T.bin(Bin::IAdd, i, T.ulit(more)); }
  V bits_at(V index) { return T.un(Un::BitsFloat, T.load(Buf::Aux, index)); }

  /// A column of a table (columns.h) at `x`, node `node` of scope `s`: the operation table's value rule in f32, and the
  /// tangent that the lowering table's row says. Every load is of a sample that the column has, whatever `x` is.
  Dual sampled(std::uint32_t s, std::uint32_t node, const Dual& x) {
    const std::uint32_t k = L.column_of[node], first = static_cast<std::uint32_t>(L.constants.size());
    const std::uint32_t domain = L.columns[k].domain, argument = L.graph.nodes[node].a;
    const auto word = [&](std::uint32_t column, std::uint32_t w) { return T.ulit(first + kColumnHeader * column + w); };
    const V one = T.flit(1.0f), half = T.flit(0.5f);
    const auto [at, fresh] = places.try_emplace({s, domain, L.graph.nodes[argument].op == ExprOp::Const ? kNone - k : argument});
    Place& p = at->second;
    if (fresh) {
      const V words = T.load(Buf::Aux, word(domain, 1)), count = T.bin(Bin::UMod, words, T.ulit(kCorners));
      p.last = T.bin(Bin::FSub, T.un(Un::UToF, count), one);
      p.scale = bits_at(word(domain, 3));
      const V free = T.bin(Bin::FMul, T.bin(Bin::FSub, x.v, bits_at(word(domain, 2))), p.scale);
      const V held = T.sel(T.bin(Bin::FLt, zero(), free), T.sel(T.bin(Bin::FLt, free, p.last), free, p.last), zero());
      const V down = T.call(ExprOp::Floor, held);
      const V low = T.sel(T.bin(Bin::FLt, down, p.last), down, T.bin(Bin::FSub, p.last, one));
      p.i = T.un(Un::FToU, low);
      p.f = T.bin(Bin::FSub, held, low);
      if (any(x)) {
        p.smooth = T.bin(Bin::ULt, words, T.ulit(kCorners));
        // At the domain's two ends the argument may be a rounding outside: the end's own slope holds there.
        const V reach = T.bin(Bin::FAdd, p.last, T.bin(Bin::FMul, T.un(Un::FAbs, x.v), p.scale));
        p.slope = T.bin(Bin::FLe, T.un(Un::FAbs, T.bin(Bin::FSub, free, held)), T.bin(Bin::FMul, T.flit(0x1p-20f), reach));
      }
    }
    const V start = T.bin(Bin::IAdd, T.load(Buf::Aux, word(k, 0)), p.i);
    const V a = bits_at(start), b = bits_at(whole(start, 1)), rise = T.bin(Bin::FSub, b, a);
    const V line = T.sel(T.bin(Bin::FLt, p.f, one), T.bin(Bin::FAdd, a, T.bin(Bin::FMul, p.f, rise)), b);
    const V broken = T.bin(Bin::Or, T.un(Un::IsNan, x.v), T.un(Un::IsInf, x.v));
    const V value = T.sel(broken, T.flit(std::nanf("")), line);
    if (!any(x)) return {value, {}};
    const V one_before = T.bin(Bin::And, p.smooth, T.bin(Bin::ULt, T.ulit(0), p.i));
    const V before = bits_at(T.sel(one_before, whole(start, 0xFFFFFFFFu), start));
    const V more = T.bin(Bin::And, p.smooth, T.bin(Bin::FLt, T.un(Un::UToF, whole(p.i, 1)), p.last));
    const V after = bits_at(T.sel(more, whole(start, 2), start));
    const V m0 = T.sel(one_before, T.bin(Bin::FMul, half, T.bin(Bin::FSub, b, before)), rise);
    const V m1 = T.sel(more, T.bin(Bin::FMul, half, T.bin(Bin::FSub, after, a)), rise);
    const V slope = T.bin(Bin::FMul, T.bin(Bin::FAdd, m0, T.bin(Bin::FMul, p.f, T.bin(Bin::FSub, m1, m0))), p.scale);
    return chain(x, value, T.sel(p.slope, slope, zero()));
  }

  const Dual& get(std::uint32_t s, std::uint32_t node) { return val[L.home(s, node)][node]; }

  /// Operand `k` of `consumer` (lowering.h's numbering), read in scope `s`: a constant is
  /// loaded from its use's slot, so the code does not depend on how constants were shared.
  Dual operand(std::uint32_t s, std::uint32_t consumer, std::uint32_t k, std::uint32_t node) {
    const eval::ExprNode& n = L.graph.nodes[node];
    if (n.op != ExprOp::Const) return get(s, node);
    Dual r{T.un(Un::BitsFloat, T.load(Buf::Aux, T.ulit(L.const_uses.at({consumer, k})))), {}};
    if (n.type == eval::ExprType::Bool) r.v = T.un(Un::Not, T.bin(Bin::FEq, r.v, zero()));
    return r;
  }

  void scope(std::uint32_t s) {
    const Scope& sc = L.scopes[s];
    for (std::uint32_t x : sc.nodes) {
      const eval::ExprNode& n = L.graph.nodes[x];
      Dual& r = val[s][x];
      if (n.op == ExprOp::Const) continue;  // loaded where it is used
      Dual a_, b_, c_;
      const Dual* A = n.a != kNone ? &(a_ = operand(s, x, 0, n.a)) : nullptr;
      const Dual* B = n.b != kNone ? &(b_ = operand(s, x, 1, n.b)) : nullptr;
      const Dual* C = n.c != kNone ? &(c_ = operand(s, x, 2, n.c)) : nullptr;
      if (n.op == eval::kHeld) {
        r.v = A->v;
        continue;
      }
      if (n.op == eval::kFetch) {
        const auto [at, fresh] = texels.try_emplace({s, n.index / 4, n.a, n.b});
        // A place that is no number is the first texel: what is mixed there is none either.
        const auto whole = [&](V x) { return T.un(Un::FToU, T.sel(T.bin(Bin::FLe, zero(), x), x, zero())); };
        if (fresh) at->second = T.texel(T.bin(Bin::IAdd, texture_base, T.ulit(n.index / 4)), whole(A->v), whole(B->v));
        r.v = T.component(at->second, n.index % 4);
        continue;
      }
      switch (n.op) {
        case ExprOp::Const: break;  // skipped above
        case ExprOp::Time:
        case ExprOp::Read:
          r.v = L.formed ? bits_at(whole(forms, L.formed * kUseWords + L.leaf_slot[x])) : T.load(Buf::Leaves, T.bin(Bin::IAdd, leaf_base, T.ulit(L.leaf_slot[x])));
          break;
        case ExprOp::Param:
          if (L.arguments) {
            r.v = arguments[n.index];
            break;
          }
          if (L.params == 3) {
            r.v = at[n.index];
            for (std::uint32_t k = 0; k < kMaxTangents; ++k) r.t[k] = ways[k][n.index];
            break;
          }
          r.v = n.index == 0 ? u : v;
          r.t[n.index] = T.flit(1.0f);
          break;
        case ExprOp::LoopIndex: r.v = index[s]; break;
        case ExprOp::LoopState: r = states[s][n.index]; break;
        case ExprOp::LoopResult: r = results.at({L.home(s, n.a), n.a})[n.index]; break;
        case ExprOp::Loop: loop(s, x); break;
        case ExprOp::Add:
          r.v = T.bin(Bin::FAdd, A->v, B->v);
          for (std::uint32_t k = 0; k < L.tangents(); ++k) r.t[k] = tadd(A->t[k], B->t[k]);
          break;
        case ExprOp::Sub:
          r.v = T.bin(Bin::FSub, A->v, B->v);
          for (std::uint32_t k = 0; k < L.tangents(); ++k) r.t[k] = tsub(A->t[k], B->t[k]);
          break;
        case ExprOp::Mul:
          r.v = T.bin(Bin::FMul, A->v, B->v);
          for (std::uint32_t k = 0; k < L.tangents(); ++k) r.t[k] = tadd(tmul(B->v, A->t[k]), tmul(A->v, B->t[k]));
          break;
        case ExprOp::Div:
          r.v = T.bin(Bin::FDiv, A->v, B->v);
          for (std::uint32_t k = 0; k < L.tangents(); ++k) r.t[k] = tquot(tsub(A->t[k], tmul(r.v, B->t[k])), B->v);
          break;
        case ExprOp::Neg:
          r.v = T.un(Un::FNeg, A->v);
          for (std::uint32_t k = 0; k < L.tangents(); ++k)
            if (A->t[k]) r.t[k] = T.un(Un::FNeg, A->t[k]);
          break;
        case ExprOp::Pow: {
          r.v = pow_value(A->v, B->v);
          if (!any(*A) && !any(*B)) break;
          const V ka = any(*A) ? T.sel(T.bin(Bin::FEq, B->v, zero()), zero(),
                                       T.bin(Bin::FMul, B->v, pow_value(A->v, T.bin(Bin::FSub, B->v, T.flit(1.0f)))))
                               : V{};
          const V kb = any(*B) ? T.sel(T.bin(Bin::FEq, r.v, zero()), zero(), T.bin(Bin::FMul, r.v, T.call(ExprOp::Log, A->v)))
                               : V{};
          for (std::uint32_t k = 0; k < L.tangents(); ++k) r.t[k] = tadd(tmul(ka, A->t[k]), tmul(kb, B->t[k]));
        } break;
        case ExprOp::Sin:
        case ExprOp::Cos:
        case ExprOp::Tan:
        case ExprOp::Asin:
        case ExprOp::Acos:
        case ExprOp::Atan:
        case ExprOp::Sinh:
        case ExprOp::Cosh:
        case ExprOp::Tanh:
        case ExprOp::Exp:
        case ExprOp::Log:
        case ExprOp::Sqrt: {
          const V value = n.op == ExprOp::Tanh                                                       ? tanh_value(A->v)
                          : n.op == ExprOp::Sin || n.op == ExprOp::Tan || n.op == ExprOp::Sinh ? odd_value(n.op, A->v, L.divided[x])
                                                                                               : T.call(n.op, A->v);
          if (!any(*A)) {
            r.v = value;
            break;
          }
          V f;
          const V one = T.flit(1.0f);
          switch (n.op) {
            case ExprOp::Sin: f = T.call(ExprOp::Cos, A->v); break;
            case ExprOp::Cos: f = T.un(Un::FNeg, odd_value(ExprOp::Sin, A->v, L.divided[x])); break;
            case ExprOp::Tan: f = T.bin(Bin::FAdd, one, T.bin(Bin::FMul, value, value)); break;
            case ExprOp::Asin:
            case ExprOp::Acos: {
              f = T.bin(Bin::FDiv, one, T.call(ExprOp::Sqrt, T.bin(Bin::FSub, one, T.bin(Bin::FMul, A->v, A->v))));
              if (n.op == ExprOp::Acos) f = T.un(Un::FNeg, f);
            } break;
            case ExprOp::Atan: f = T.bin(Bin::FDiv, one, T.bin(Bin::FAdd, one, T.bin(Bin::FMul, A->v, A->v))); break;
            case ExprOp::Sinh: f = T.call(ExprOp::Cosh, A->v); break;
            case ExprOp::Cosh: f = odd_value(ExprOp::Sinh, A->v, L.divided[x]); break;
            case ExprOp::Tanh: f = T.bin(Bin::FSub, one, T.bin(Bin::FMul, value, value)); break;
            case ExprOp::Exp: f = value; break;
            case ExprOp::Log: f = T.bin(Bin::FDiv, one, A->v); break;
            default: f = T.bin(Bin::FDiv, T.flit(0.5f), value); break;  // Sqrt
          }
          r = chain(*A, value, f);
        } break;
        case ExprOp::Atan2: {
          r.v = atan2_value(A->v, B->v);
          if (!any(*A) && !any(*B)) break;
          const V s2 = T.bin(Bin::FAdd, T.bin(Bin::FMul, B->v, B->v), T.bin(Bin::FMul, A->v, A->v));
          for (std::uint32_t k = 0; k < L.tangents(); ++k) r.t[k] = tquot(tsub(tmul(B->v, A->t[k]), tmul(A->v, B->t[k])), s2);
        } break;
        case ExprOp::Abs: {
          const V neg = T.un(Un::SignBit, A->v);
          r.v = T.un(Un::FAbs, A->v);
          for (std::uint32_t k = 0; k < L.tangents(); ++k)
            if (A->t[k]) r.t[k] = T.sel(neg, T.un(Un::FNeg, A->t[k]), A->t[k]);
        } break;
        case ExprOp::Floor:
        case ExprOp::Ceil: r.v = T.call(n.op, A->v); break;
        case ExprOp::Mod: {
          V k;
          r.v = mod_value(A->v, B->v, k);
          for (std::uint32_t t = 0; t < L.tangents(); ++t) r.t[t] = tsub(A->t[t], tmul(k, B->t[t]));
        } break;
        case ExprOp::Min:
        case ExprOp::Max: {
          const V eq = T.bin(Bin::FEq, A->v, B->v);
          const V sa = T.un(Un::SignBit, A->v);
          const V first = n.op == ExprOp::Min
                              ? T.bin(Bin::Or, T.bin(Bin::FLt, A->v, B->v), T.bin(Bin::And, eq, sa))
                              : T.bin(Bin::Or, T.bin(Bin::FLt, B->v, A->v), T.bin(Bin::And, eq, T.un(Un::Not, sa)));
          r.v = T.sel(T.un(Un::IsNan, A->v), A->v,
                      T.sel(T.un(Un::IsNan, B->v), B->v, T.sel(first, A->v, B->v)));
          for (std::uint32_t k = 0; k < L.tangents(); ++k)
            if (A->t[k] || B->t[k]) r.t[k] = T.sel(first, or_zero(A->t[k]), or_zero(B->t[k]));
        } break;
        case ExprOp::Lt: r.v = T.bin(Bin::FLt, A->v, B->v); break;
        case ExprOp::Le: r.v = T.bin(Bin::FLe, A->v, B->v); break;
        case ExprOp::Eq: r.v = T.bin(Bin::FEq, A->v, B->v); break;
        case ExprOp::Not: r.v = T.un(Un::Not, A->v); break;
        case ExprOp::And: r.v = T.bin(Bin::And, A->v, B->v); break;
        case ExprOp::Or: r.v = T.bin(Bin::Or, A->v, B->v); break;
        case ExprOp::Sampled: r = sampled(s, x, *A); break;
        case ExprOp::Random: r.v = chance(n.index, {A, B, C}); break;
        case ExprOp::Field:
        case ExprOp::ScaleColor: break;  // lowering refused it
        case ExprOp::Column: r.v = value_of_table(n.index, A); break;
        case ExprOp::Select:
          r.v = T.sel(A->v, B->v, C->v);
          for (std::uint32_t k = 0; k < L.tangents(); ++k)
            if (B->t[k] || C->t[k]) r.t[k] = T.sel(A->v, or_zero(B->t[k]), or_zero(C->t[k]));
          break;
      }
    }
  }

  void loop(std::uint32_t s, std::uint32_t x) {
    const eval::ExprNode& n = L.graph.nodes[x];
    const std::uint32_t b = L.scopes[s].body[x];
    const std::size_t m = n.args.size() / 2;
    const auto& masks = L.scopes[b].state_tangents;
    // Flatten every state's channels: its value, then the tangents it may carry.
    std::vector<V> init;
    for (std::size_t j = 0; j < m; ++j) {
      const Dual d = operand(s, x, 3 + static_cast<std::uint32_t>(j), n.args[j]);
      init.push_back(d.v);
      for (std::uint32_t k = 0; k < L.tangents(); ++k)
        if (masks[j] >> k & 1) init.push_back(or_zero(d.t[k]));
    }
    V idx;
    std::vector<V> inside = T.loop_begin(n.index, init, idx);
    auto unflatten = [&](const std::vector<V>& flat) {
      std::vector<Dual> ds(m);
      std::size_t p = 0;
      for (std::size_t j = 0; j < m; ++j) {
        ds[j].v = flat[p++];
        for (std::uint32_t k = 0; k < L.tangents(); ++k)
          if (masks[j] >> k & 1) ds[j].t[k] = flat[p++];
      }
      return ds;
    };
    states[b] = unflatten(inside);
    index[b] = idx;
    scope(b);
    std::vector<V> upd;
    for (std::size_t j = 0; j < m; ++j) {
      const Dual d = operand(b, x, 3 + static_cast<std::uint32_t>(m + j), n.args[m + j]);
      upd.push_back(d.v);
      for (std::uint32_t k = 0; k < L.tangents(); ++k)
        if (masks[j] >> k & 1) upd.push_back(or_zero(d.t[k]));
    }
    results[{s, x}] = unflatten(T.loop_end(upd));
  }
};

/// A column's kernel (rows.h).
void walk_rows(const Lowered& L, Walker& w, Target& T) {
  auto job = [&](std::uint32_t word) { return T.load(Buf::Job, T.ulit(word)); };
  auto add = [&](V a, V b) { return T.bin(Bin::IAdd, a, b); };
  auto mul = [&](V a, V b) { return T.bin(Bin::IMul, a, b); };
  w.row = T.gid(0), w.step = T.gid(1);
  T.return_if(T.un(Un::Not, T.bin(Bin::ULt, w.row, job(kRowsCount))));
  w.u = w.v = T.un(Un::UToF, w.row);
  w.leaf_base = mul(w.step, job(kRowsLeafStride));
  if (L.textures) w.texture_base = mul(w.step, job(abi::kJobTextureStride));
  w.scope(0);
  const std::uint32_t width = std::uint32_t(L.outputs.size());
  std::vector<V> out(width);
  for (std::uint32_t k = 0; k < width; ++k) out[k] = w.operand(0, kNone, k, L.outputs[k]).v;
  if (width == 4) {
    V sum = T.bin(Bin::FMul, out[0], out[0]);
    for (std::uint32_t k = 1; k < 4; ++k) sum = T.bin(Bin::FAdd, sum, T.bin(Bin::FMul, out[k], out[k]));
    const V length = T.sel(T.bin(Bin::UEq, job(kRowsTurn), T.ulit(1)), T.call(ExprOp::Sqrt, sum), T.flit(1.0f));
    for (V& v : out) v = T.bin(Bin::FDiv, v, length);
  }
  // Which rows are there, only read where some may not be.
  const V asked = T.bin(Bin::UEq, job(kRowsHere), T.ulit(1));
  const V itself = T.load(Buf::Uv, T.sel(asked, add(add(job(kRowsItself), mul(w.step, job(kRowsItselfStride))), w.row), T.ulit(0)));
  const V absent = T.bin(Bin::And, asked, T.un(Un::IsNan, itself));
  const V to = add(add(job(kRowsOut), mul(w.step, job(kRowsOutStride))), mul(w.row, T.ulit(width)));
  for (std::uint32_t k = 0; k < width; ++k)
    T.store(add(to, T.ulit(k)), T.sel(absent, T.ulit(0x7FC00000u), T.un(Un::FloatBits, out[k])));
}

/// A kernel of places (abi.h, kModePlaces).
void walk_places(const Lowered& L, Walker& w, Target& T) {
  using namespace abi;
  auto job = [&](std::uint32_t word) { return T.load(Buf::Job, T.ulit(word)); };
  auto add = [&](V a, V b) { return T.bin(Bin::IAdd, a, b); };
  auto mul = [&](V a, V b) { return T.bin(Bin::IMul, a, b); };
  auto fadd = [&](V a, V b) { return T.bin(Bin::FAdd, a, b); };
  auto fsub = [&](V a, V b) { return T.bin(Bin::FSub, a, b); };
  auto fmul = [&](V a, V b) { return T.bin(Bin::FMul, a, b); };
  auto both = [&](V a, V b) { return T.bin(Bin::And, a, b); };
  auto finite = [&](V a) { return T.un(Un::Not, T.bin(Bin::Or, T.un(Un::IsNan, a), T.un(Un::IsInf, a))); };
  auto all3 = [&](const V a[3]) { return both(both(finite(a[0]), finite(a[1])), finite(a[2])); };
  V i = T.gid(0), form;
  T.return_if(T.un(Un::Not, T.bin(Bin::ULt, i, job(kJobCount))));
  if (L.formed) {
    const V points = job(kJobPlacesPoints), all = i, rows = job(kJobPlacesRows), itself = T.bin(Bin::UEq, rows, T.ulit(kNoRegion));
    form = T.bin(Bin::UDiv, all, points), i = T.bin(Bin::UMod, all, points);
    w.forms = job(kJobPlacesOf);
    w.row = T.sel(itself, form, T.load(Buf::Aux, T.sel(itself, w.forms, add(rows, form))));
    form = mul(form, job(kJobPlacesForm));
  }
  const V from = mul(i, T.ulit(kStreamFloats)), one = T.flit(1.0f);
  V n[3];
  for (std::uint32_t k = 0; k < 3; ++k) w.at[k] = T.load(Buf::Uv, add(from, T.ulit(k))), n[k] = T.load(Buf::Uv, add(from, T.ulit(3 + k)));
  // Two ways that are square to the normal and to each other, the second to the left of the first seen from outside.
  const V side = T.sel(T.bin(Bin::FLt, n[2], w.zero()), T.flit(-1.0f), one);
  const V a = T.un(Un::FNeg, T.bin(Bin::FDiv, one, fadd(side, n[2]))), b = fmul(fmul(n[0], n[1]), a);
  w.ways[0][0] = fadd(one, fmul(side, fmul(fmul(n[0], n[0]), a))), w.ways[0][1] = fmul(side, b), w.ways[0][2] = T.un(Un::FNeg, fmul(side, n[0]));
  w.ways[1][0] = b, w.ways[1][1] = fadd(side, fmul(fmul(n[1], n[1]), a)), w.ways[1][2] = T.un(Un::FNeg, n[1]);
  w.leaf_base = T.ulit(0);
  w.scope(0);
  V P[3], D[2][3];
  for (std::uint32_t k = 0; k < 3; ++k) {
    const Dual out = w.operand(0, kNone, k, L.outputs[k]);
    P[k] = out.v;
    for (std::uint32_t t = 0; t < 2; ++t) D[t][k] = w.or_zero(out.t[t]);
  }
  const V here = all3(P);
  for (std::uint32_t k = 0; k < 3; ++k) P[k] = T.sel(here, P[k], w.at[k]);
  V cross[3];
  for (std::uint32_t k = 0; k < 3; ++k) {
    const std::uint32_t p = (k + 1) % 3, q = (k + 2) % 3;
    cross[k] = fsub(fmul(D[0][p], D[1][q]), fmul(D[0][q], D[1][p]));
  }
  const V most = T.bin(Bin::FMax, T.un(Un::FAbs, cross[0]), T.bin(Bin::FMax, T.un(Un::FAbs, cross[1]), T.un(Un::FAbs, cross[2])));
  const V had = T.bin(Bin::FLt, w.zero(), fadd(fadd(fmul(n[0], n[0]), fmul(n[1], n[1])), fmul(n[2], n[2])));
  const V turns = both(both(here, had), both(all3(cross), T.bin(Bin::FLt, w.zero(), most)));
  const V scale = T.sel(turns, most, one);
  for (V& c : cross) c = T.bin(Bin::FDiv, c, scale);
  const V length = T.call(ExprOp::Sqrt, fadd(fadd(fmul(cross[0], cross[0]), fmul(cross[1], cross[1])), fmul(cross[2], cross[2])));
  const auto in_form = [&](V word) { return form ? add(word, form) : word; };
  const V to = in_form(add(job(kJobOutA), from));
  auto put = [&](V word, V value) { T.store(word, T.un(Un::FloatBits, value)); };
  for (std::uint32_t k = 0; k < 3; ++k) {
    put(add(to, T.ulit(k)), P[k]);
    put(add(to, T.ulit(3 + k)), T.sel(turns, T.bin(Bin::FDiv, cross[k], length), n[k]));
  }
  // What goes along with it, and where it was. What isn't asked for writes the place's own word once more.
  const V none = T.ulit(kNoRegion), values = job(kJobPlacesValuesTo), rest = job(kJobPlacesRestTo);
  const V valued = T.un(Un::Not, T.bin(Bin::UEq, values, none)), rested = T.un(Un::Not, T.bin(Bin::UEq, rest, none));
  put(T.sel(valued, in_form(add(values, i)), to), T.sel(valued, T.load(Buf::Uv, T.sel(valued, add(job(kJobPlacesValues), mul(i, job(kJobPlacesStride))), from)), P[0]));
  for (std::uint32_t k = 0; k < 3; ++k)
    put(T.sel(rested, in_form(add(rest, add(mul(i, T.ulit(3)), T.ulit(k)))), add(to, T.ulit(k))), T.sel(rested, w.at[k], P[k]));
}

Walker walker(const Lowered& L, const EmitOptions& o, Target& T) {
  Walker w{L, o, T};
  w.val.assign(L.scopes.size(), std::vector<Dual>(L.graph.nodes.size()));
  w.states.resize(L.scopes.size());
  w.index.resize(L.scopes.size());
  return w;
}

}  // namespace

Answer walk_place(const Lowered& L, const EmitOptions& o, Target& T, V u, V v) {
  Walker w = walker(L, o, T);
  w.u = u, w.v = v, w.leaf_base = T.ulit(0);
  w.scope(0);
  Answer out;
  for (std::uint32_t k = 0; k < 3; ++k) {
    const Dual one = w.operand(0, kNone, k, L.outputs[k]);
    out.at[k] = one.v;
    for (std::uint32_t t = 0; t < 2; ++t) out.slope[t][k] = t < L.tangents() ? w.or_zero(one.t[t]) : w.zero();
  }
  return out;
}

void walk_kernel(const Lowered& L, const EmitOptions& o, Target& T) {
  using namespace abi;
  Walker w = walker(L, o, T);
  if (L.rows) return walk_rows(L, w, T);
  if (L.params == 3) return walk_places(L, w, T);
  auto job = [&](std::uint32_t word) { return T.load(Buf::Job, T.ulit(word)); };
  auto jobf = [&](std::uint32_t word) { return T.un(Un::BitsFloat, job(word)); };
  auto add = [&](V a, V b) { return T.bin(Bin::IAdd, a, b); };
  auto mul = [&](V a, V b) { return T.bin(Bin::IMul, a, b); };

  const V i = T.gid(0), step = T.gid(1);
  const V count = job(kJobCount);
  T.return_if(T.un(Un::Not, T.bin(Bin::ULt, i, count)));

  // The sample's parameters: explicit points, or the grid.
  const V points = T.bin(Bin::UEq, job(kJobMode), T.ulit(kModePoints));
  const V pi = mul(T.sel(points, i, T.ulit(0)), T.ulit(2));
  const V pu = T.load(Buf::Uv, pi), pv = T.load(Buf::Uv, add(pi, T.ulit(1)));
  const V gu = job(kJobGridU), gv = job(kJobGridV);
  const V one = T.ulit(1);
  const V gu1 = T.sel(T.bin(Bin::ULt, gu, one), one, gu);
  const V x = T.bin(Bin::UMod, i, gu1), y = T.bin(Bin::UDiv, i, gu1);
  auto coord = [&](V k, V n, std::uint32_t w0, std::uint32_t w1) {
    const V span = T.sel(T.bin(Bin::ULt, n, T.ulit(2)), one, T.bin(Bin::IAdd, n, T.ulit(0xFFFFFFFFu)));
    const V f = T.bin(Bin::FDiv, T.un(Un::UToF, k), T.un(Un::UToF, span));
    const V a = jobf(w0);
    return T.bin(Bin::FAdd, a, T.bin(Bin::FMul, T.bin(Bin::FSub, jobf(w1), a), f));
  };
  w.u = T.sel(points, pu, coord(x, gu, kJobU0, kJobU1));
  w.v = T.sel(points, pv, coord(y, gv, kJobV0, kJobV1));
  w.leaf_base = mul(step, job(kJobLeafStride));
  if (L.textures) w.texture_base = mul(step, job(kJobTextureStride));

  w.scope(0);

  // Position, derivatives, normal, with every non-finite value replaced and flagged.
  const Dual outs[3] = {w.operand(0, kNone, 0, L.outputs[0]), w.operand(0, kNone, 1, L.outputs[1]),
                        w.operand(0, kNone, 2, L.outputs[2])};
  const Dual* out[3] = {&outs[0], &outs[1], &outs[2]};
  V P[3], D[2][3];
  for (int k = 0; k < 3; ++k) {
    P[k] = out[k]->v;
    for (std::uint32_t t = 0; t < 2; ++t) D[t][k] = t < L.tangents() ? w.or_zero(out[k]->t[t]) : w.zero();
  }
  auto finite = [&](V a) { return T.un(Un::Not, T.bin(Bin::Or, T.un(Un::IsNan, a), T.un(Un::IsInf, a))); };
  auto all3 = [&](V a[3]) {
    return T.bin(Bin::And, T.bin(Bin::And, finite(a[0]), finite(a[1])), finite(a[2]));
  };
  const V surface = T.un(Un::Not, T.bin(Bin::UEq, job(kJobSurface), T.ulit(0)));
  V cr[3] = {
      T.bin(Bin::FSub, T.bin(Bin::FMul, D[0][1], D[1][2]), T.bin(Bin::FMul, D[0][2], D[1][1])),
      T.bin(Bin::FSub, T.bin(Bin::FMul, D[0][2], D[1][0]), T.bin(Bin::FMul, D[0][0], D[1][2])),
      T.bin(Bin::FSub, T.bin(Bin::FMul, D[0][0], D[1][1]), T.bin(Bin::FMul, D[0][1], D[1][0])),
  };
  V dir[3];
  for (int k = 0; k < 3; ++k) dir[k] = T.sel(surface, cr[k], D[0][k]);
  // Scaled by its largest component before normalizing, so neither a tiny nor a huge
  // derivative normal over- or underflows.
  const V m = T.bin(Bin::FMax, T.un(Un::FAbs, dir[0]), T.bin(Bin::FMax, T.un(Un::FAbs, dir[1]), T.un(Un::FAbs, dir[2])));
  const V ok_n = T.bin(Bin::And, all3(dir), T.bin(Bin::FLt, w.zero(), m));
  const V ms = T.sel(ok_n, m, T.flit(1.0f));
  V nn[3];
  for (int k = 0; k < 3; ++k) nn[k] = T.bin(Bin::FDiv, dir[k], ms);
  const V len = T.call(ExprOp::Sqrt, T.bin(Bin::FAdd, T.bin(Bin::FMul, nn[0], nn[0]),
                                           T.bin(Bin::FAdd, T.bin(Bin::FMul, nn[1], nn[1]), T.bin(Bin::FMul, nn[2], nn[2]))));
  for (int k = 0; k < 3; ++k) nn[k] = T.sel(ok_n, T.bin(Bin::FDiv, nn[k], len), w.zero());
  const V ok_p = all3(P);
  const V ok_d = T.bin(Bin::And, all3(D[0]), all3(D[1]));
  V flags = T.bin(Bin::IAdd, T.sel(ok_n, T.ulit(0), T.ulit(kFlagNormalFallback)),
                  T.bin(Bin::IAdd, T.sel(ok_d, T.ulit(0), T.ulit(kFlagDerivative)),
                        T.sel(ok_p, T.ulit(0), T.ulit(kFlagPosition))));
  if (o.nonce) flags = add(flags, T.sel(T.bin(Bin::UEq, count, T.ulit(0xFFFFFFFFu)), T.ulit(*o.nonce), T.ulit(0)));

  const V six = T.ulit(kStreamFloats);
  const V per_step = mul(step, count);
  const V a = add(add(job(kJobOutA), mul(per_step, six)), mul(i, six));
  const V b = add(add(job(kJobOutB), mul(per_step, six)), mul(i, six));
  const V f = add(add(job(kJobOutF), per_step), i);
  auto put = [&](V base, std::uint32_t k, V value) { T.store(add(base, T.ulit(k)), T.un(Un::FloatBits, value)); };
  for (std::uint32_t k = 0; k < 3; ++k) {
    put(a, k, T.sel(finite(P[k]), P[k], w.zero()));
    put(a, 3 + k, nn[k]);
    if (!o.derivative_stream) continue;
    put(b, k, T.sel(finite(D[0][k]), D[0][k], w.zero()));
    put(b, 3 + k, T.sel(finite(D[1][k]), D[1][k], w.zero()));
  }
  T.store(f, flags);
}

std::vector<V> walk_place(const Lowered& L, std::span<const V> arguments, Target& T) {
  const EmitOptions none;
  Walker w = walker(L, none, T);
  w.arguments = arguments;
  w.scope(0);
  std::vector<V> out;
  for (std::uint32_t k = 0; k < L.outputs.size(); ++k) out.push_back(w.operand(0, kNone, k, L.outputs[k]).v);
  return out;
}

}  // namespace palladion::render::expr::detail
