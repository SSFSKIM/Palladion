#include "codegen.h"

#include <cmath>
#include <map>

#include "palladion/render/expr/abi.h"

namespace palladion::render::expr::detail {

namespace {

struct Dual {
  V v;
  V t[kMaxParams];  // absent: structurally zero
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
    for (std::uint32_t k = 0; k < L.params; ++k)
      if (a.t[k]) return true;
    return false;
  }
  Dual chain(const Dual& a, V value, V factor) {
    Dual r{value, {}};
    for (std::uint32_t k = 0; k < L.params; ++k) r.t[k] = tmul(factor, a.t[k]);
    return r;
  }

  V pow_value(V a, V b) {
    const V p = T.call(ExprOp::Pow, T.un(Un::FAbs, a), b);
    const V integer = T.bin(Bin::FEq, T.call(ExprOp::Floor, b), b);
    const V half = T.bin(Bin::FMul, b, T.flit(0.5f));
    const V odd = T.bin(Bin::And, T.bin(Bin::And, integer, T.bin(Bin::FLt, T.un(Un::FAbs, b), T.flit(16777216.0f))),
                        T.un(Un::Not, T.bin(Bin::FEq, T.call(ExprOp::Floor, half), half)));
    const V nan = T.flit(std::nanf(""));
    const V neg = T.sel(integer, T.sel(odd, T.un(Un::FNeg, p), p), nan);
    V r = T.sel(T.bin(Bin::FLt, a, zero()), neg, p);
    // A zero base: 0 for b > 0, +inf for b < 0, signed by an odd b and a's sign.
    const V z0 = T.sel(T.bin(Bin::FLt, zero(), b), zero(), T.sel(T.bin(Bin::FLt, b, zero()), T.flit(INFINITY), T.flit(1.0f)));
    const V z = T.sel(T.bin(Bin::And, T.un(Un::SignBit, a), odd), T.un(Un::FNeg, z0), z0);
    r = T.sel(T.bin(Bin::FEq, a, zero()), z, r);
    return T.sel(T.bin(Bin::Or, T.bin(Bin::FEq, b, zero()), T.bin(Bin::FEq, a, T.flit(1.0f))), T.flit(1.0f), r);
  }

  V atan2_value(V y, V x) {
    const V origin = T.bin(Bin::And, T.bin(Bin::FEq, y, zero()), T.bin(Bin::FEq, x, zero()));
    const V r0 = T.sel(T.un(Un::SignBit, x), T.flit(3.14159265358979f), zero());
    const V r = T.sel(T.un(Un::SignBit, y), T.un(Un::FNeg, r0), r0);
    return T.sel(origin, r, T.call(ExprOp::Atan2, y, x));
  }

  const Dual& get(std::uint32_t s, std::uint32_t node) { return val[L.home(s, node)][node]; }

  void scope(std::uint32_t s) {
    const Scope& sc = L.scopes[s];
    for (std::uint32_t x : sc.nodes) {
      const eval::ExprNode& n = L.graph.nodes[x];
      Dual& r = val[s][x];
      const Dual* A = n.a != kNone ? &get(s, n.a) : nullptr;
      const Dual* B = n.b != kNone ? &get(s, n.b) : nullptr;
      const Dual* C = n.c != kNone ? &get(s, n.c) : nullptr;
      switch (n.op) {
        case ExprOp::Const: {
          const V bits = T.load(Buf::Aux, T.ulit(L.const_slot[x]));
          r.v = T.un(Un::BitsFloat, bits);
          if (n.type == eval::ExprType::Bool) r.v = T.un(Un::Not, T.bin(Bin::FEq, r.v, zero()));
        } break;
        case ExprOp::Time:
        case ExprOp::RuntimeInput:
          r.v = T.load(Buf::Leaves, T.bin(Bin::IAdd, leaf_base, T.ulit(L.leaf_slot[x])));
          break;
        case ExprOp::Param:
          r.v = n.index == 0 ? u : v;
          r.t[n.index] = T.flit(1.0f);
          break;
        case ExprOp::LoopIndex: r.v = index[s]; break;
        case ExprOp::LoopState: r = states[s][n.index]; break;
        case ExprOp::LoopResult: r = results.at({L.home(s, n.a), n.a})[n.index]; break;
        case ExprOp::Loop: loop(s, x); break;
        case ExprOp::Add:
          r.v = T.bin(Bin::FAdd, A->v, B->v);
          for (std::uint32_t k = 0; k < L.params; ++k) r.t[k] = tadd(A->t[k], B->t[k]);
          break;
        case ExprOp::Sub:
          r.v = T.bin(Bin::FSub, A->v, B->v);
          for (std::uint32_t k = 0; k < L.params; ++k) r.t[k] = tsub(A->t[k], B->t[k]);
          break;
        case ExprOp::Mul:
          r.v = T.bin(Bin::FMul, A->v, B->v);
          for (std::uint32_t k = 0; k < L.params; ++k) r.t[k] = tadd(tmul(B->v, A->t[k]), tmul(A->v, B->t[k]));
          break;
        case ExprOp::Div:
          r.v = T.bin(Bin::FDiv, A->v, B->v);
          for (std::uint32_t k = 0; k < L.params; ++k) r.t[k] = tquot(tsub(A->t[k], tmul(r.v, B->t[k])), B->v);
          break;
        case ExprOp::Neg:
          r.v = T.un(Un::FNeg, A->v);
          for (std::uint32_t k = 0; k < L.params; ++k)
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
          for (std::uint32_t k = 0; k < L.params; ++k) r.t[k] = tadd(tmul(ka, A->t[k]), tmul(kb, B->t[k]));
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
          const V value = T.call(n.op, A->v);
          if (!any(*A)) {
            r.v = value;
            break;
          }
          V f;
          const V one = T.flit(1.0f);
          switch (n.op) {
            case ExprOp::Sin: f = T.call(ExprOp::Cos, A->v); break;
            case ExprOp::Cos: f = T.un(Un::FNeg, T.call(ExprOp::Sin, A->v)); break;
            case ExprOp::Tan: f = T.bin(Bin::FAdd, one, T.bin(Bin::FMul, value, value)); break;
            case ExprOp::Asin:
            case ExprOp::Acos: {
              f = T.bin(Bin::FDiv, one, T.call(ExprOp::Sqrt, T.bin(Bin::FSub, one, T.bin(Bin::FMul, A->v, A->v))));
              if (n.op == ExprOp::Acos) f = T.un(Un::FNeg, f);
            } break;
            case ExprOp::Atan: f = T.bin(Bin::FDiv, one, T.bin(Bin::FAdd, one, T.bin(Bin::FMul, A->v, A->v))); break;
            case ExprOp::Sinh: f = T.call(ExprOp::Cosh, A->v); break;
            case ExprOp::Cosh: f = T.call(ExprOp::Sinh, A->v); break;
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
          for (std::uint32_t k = 0; k < L.params; ++k) r.t[k] = tquot(tsub(tmul(B->v, A->t[k]), tmul(A->v, B->t[k])), s2);
        } break;
        case ExprOp::Abs: {
          const V neg = T.un(Un::SignBit, A->v);
          r.v = T.un(Un::FAbs, A->v);
          for (std::uint32_t k = 0; k < L.params; ++k)
            if (A->t[k]) r.t[k] = T.sel(neg, T.un(Un::FNeg, A->t[k]), A->t[k]);
        } break;
        case ExprOp::Floor:
        case ExprOp::Ceil: r.v = T.call(n.op, A->v); break;
        case ExprOp::Min:
        case ExprOp::Max: {
          const V eq = T.bin(Bin::FEq, A->v, B->v);
          const V sa = T.un(Un::SignBit, A->v);
          const V first = n.op == ExprOp::Min
                              ? T.bin(Bin::Or, T.bin(Bin::FLt, A->v, B->v), T.bin(Bin::And, eq, sa))
                              : T.bin(Bin::Or, T.bin(Bin::FLt, B->v, A->v), T.bin(Bin::And, eq, T.un(Un::Not, sa)));
          r.v = T.sel(T.un(Un::IsNan, A->v), A->v,
                      T.sel(T.un(Un::IsNan, B->v), B->v, T.sel(first, A->v, B->v)));
          for (std::uint32_t k = 0; k < L.params; ++k)
            if (A->t[k] || B->t[k]) r.t[k] = T.sel(first, or_zero(A->t[k]), or_zero(B->t[k]));
        } break;
        case ExprOp::Lt: r.v = T.bin(Bin::FLt, A->v, B->v); break;
        case ExprOp::Le: r.v = T.bin(Bin::FLe, A->v, B->v); break;
        case ExprOp::Eq: r.v = T.bin(Bin::FEq, A->v, B->v); break;
        case ExprOp::Not: r.v = T.un(Un::Not, A->v); break;
        case ExprOp::And: r.v = T.bin(Bin::And, A->v, B->v); break;
        case ExprOp::Or: r.v = T.bin(Bin::Or, A->v, B->v); break;
        case ExprOp::Select:
          r.v = T.sel(A->v, B->v, C->v);
          for (std::uint32_t k = 0; k < L.params; ++k)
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
      const Dual& d = get(s, n.args[j]);
      init.push_back(d.v);
      for (std::uint32_t k = 0; k < L.params; ++k)
        if (masks[j] >> k & 1) init.push_back(or_zero(d.t[k]));
    }
    V idx;
    std::vector<V> inside = T.loop_begin(n.index, init, idx);
    auto unflatten = [&](const std::vector<V>& flat) {
      std::vector<Dual> ds(m);
      std::size_t p = 0;
      for (std::size_t j = 0; j < m; ++j) {
        ds[j].v = flat[p++];
        for (std::uint32_t k = 0; k < L.params; ++k)
          if (masks[j] >> k & 1) ds[j].t[k] = flat[p++];
      }
      return ds;
    };
    states[b] = unflatten(inside);
    index[b] = idx;
    scope(b);
    std::vector<V> upd;
    for (std::size_t j = 0; j < m; ++j) {
      const Dual& d = get(b, n.args[m + j]);
      upd.push_back(d.v);
      for (std::uint32_t k = 0; k < L.params; ++k)
        if (masks[j] >> k & 1) upd.push_back(or_zero(d.t[k]));
    }
    results[{s, x}] = unflatten(T.loop_end(upd));
  }
};

}  // namespace

void walk_kernel(const Lowered& L, const EmitOptions& o, Target& T) {
  using namespace abi;
  Walker w{L, o, T, {}, {}, {}, {}, {}, {}, {}};
  w.val.assign(L.scopes.size(), std::vector<Dual>(L.graph.nodes.size()));
  w.states.resize(L.scopes.size());
  w.index.resize(L.scopes.size());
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

  w.scope(0);

  // Position, derivatives, normal, with every non-finite value replaced and flagged.
  const Dual* out[3] = {&w.get(0, L.outputs[0]), &w.get(0, L.outputs[1]), &w.get(0, L.outputs[2])};
  V P[3], D[2][3];
  for (int k = 0; k < 3; ++k) {
    P[k] = out[k]->v;
    for (std::uint32_t t = 0; t < 2; ++t) D[t][k] = t < L.params ? w.or_zero(out[k]->t[t]) : w.zero();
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
    if (o.skip_derivative_stream) continue;
    put(b, k, T.sel(finite(D[0][k]), D[0][k], w.zero()));
    put(b, 3 + k, T.sel(finite(D[1][k]), D[1][k], w.zero()));
  }
  T.store(f, flags);
}

}  // namespace palladion::render::expr::detail
