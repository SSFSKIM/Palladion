#include "exprir.hpp"
#include <cmath>
#include <cstring>
#include <algorithm>

namespace s5 {

const char* op_name(Op o) {
  static const char* n[] = {"const","u","v","t","add","sub","mul","div","neg","sin","cos","tan",
    "exp","log","sqrt","abs","floor","min","max","lt","eq","select"};
  return n[(int)o];
}
bool op_is_bool(Op o) { return o == Op::Lt || o == Op::Eq; }
bool op_is_decision(Op o) {
  return o == Op::Abs || o == Op::Floor || o == Op::Min || o == Op::Max || o == Op::Lt || o == Op::Eq;
}

static uint64_t dbits(double k) { uint64_t b; std::memcpy(&b, &k, 8); return b; }

int Builder::add(Op op, int a, int b, int c, double k) {
  auto key = std::make_tuple((int)op, a, b, c, op == Op::Const ? dbits(k) : 0ull);
  auto it = memo.find(key);
  if (it != memo.end()) return it->second;
  G.nodes.push_back(Node{op, a, b, c, k});
  int id = (int)G.nodes.size() - 1;
  memo[key] = id;
  return id;
}

void eval_cpu(const Graph& g, double u, double v, double t, EvalOut& r,
              const std::map<int,int>* force, double near_rel) {
  std::vector<Dual> R(g.nodes.size());
  r.near.clear();
  auto forced = [&](int i, bool natural) -> bool {
    if (force) { auto it = force->find(i); if (it != force->end()) return it->second != 0; }
    return natural;
  };
  auto note = [&](int i, double margin, double scale) {
    if (near_rel > 0 && margin <= near_rel * scale) r.near.push_back({i, margin});
  };
  for (size_t i = 0; i < g.nodes.size(); ++i) {
    const Node& n = g.nodes[i];
    const Dual A = n.a >= 0 ? R[n.a] : Dual{}, B = n.b >= 0 ? R[n.b] : Dual{}, C = n.c >= 0 ? R[n.c] : Dual{};
    Dual o;
    switch (n.op) {
      case Op::Const: o = {n.k, 0, 0}; break;
      case Op::U: o = {u, 1, 0}; break;
      case Op::V: o = {v, 0, 1}; break;
      case Op::T: o = {t, 0, 0}; break;
      case Op::Add: o = {A.v + B.v, A.du + B.du, A.dv + B.dv}; break;
      case Op::Sub: o = {A.v - B.v, A.du - B.du, A.dv - B.dv}; break;
      case Op::Mul: o = {A.v * B.v, A.du * B.v + A.v * B.du, A.dv * B.v + A.v * B.dv}; break;
      case Op::Div: { double q = A.v / B.v; o = {q, (A.du - q * B.du) / B.v, (A.dv - q * B.dv) / B.v}; } break;
      case Op::Neg: o = {-A.v, -A.du, -A.dv}; break;
      case Op::Sin: { double s = std::sin(A.v), c = std::cos(A.v); o = {s, c * A.du, c * A.dv}; } break;
      case Op::Cos: { double s = std::sin(A.v), c = std::cos(A.v); o = {c, -s * A.du, -s * A.dv}; } break;
      case Op::Tan: { double tt = std::tan(A.v), d = 1.0 + tt * tt; o = {tt, d * A.du, d * A.dv}; } break;
      case Op::Exp: { double e = std::exp(A.v); o = {e, e * A.du, e * A.dv}; } break;
      case Op::Log: o = {std::log(A.v), A.du / A.v, A.dv / A.v}; break;
      case Op::Sqrt: { double s = std::sqrt(A.v); o = {s, A.du / (2.0 * s), A.dv / (2.0 * s)}; } break;
      case Op::Abs: {
        note((int)i, std::fabs(A.v), 1.0);
        bool neg = forced((int)i, A.v < 0.0);
        o = neg ? Dual{-A.v, -A.du, -A.dv} : A;
      } break;
      case Op::Floor: {
        double rd = std::nearbyint(A.v);
        note((int)i, std::fabs(A.v - rd), std::max(1.0, std::fabs(A.v)));
        double f = std::floor(A.v);
        if (force && force->count((int)i)) f = force->at((int)i) ? rd : rd - 1.0;
        o = {f, 0, 0};
      } break;
      case Op::Min: case Op::Max: {
        note((int)i, std::fabs(A.v - B.v), std::max({1.0, std::fabs(A.v), std::fabs(B.v)}));
        bool pickA = forced((int)i, n.op == Op::Min ? (A.v < B.v) : (B.v < A.v));
        o = pickA ? A : B;
      } break;
      case Op::Lt: case Op::Eq: {
        note((int)i, std::fabs(A.v - B.v), std::max({1.0, std::fabs(A.v), std::fabs(B.v)}));
        bool c = forced((int)i, n.op == Op::Lt ? (A.v < B.v) : (A.v == B.v));
        o = {c ? 1.0 : 0.0, 0, 0};
      } break;
      case Op::Select: o = (A.v != 0.0) ? B : C; break;
      default: break;
    }
    R[i] = o;
  }
  for (int k = 0; k < 3; ++k) r.out[k] = (k < g.n_out) ? R[g.out[k]] : Dual{};

  // ---- first-order forward-error bound of an f32 GPU evaluation (registered model, see findings) ----
  // u = 2^-24. Arithmetic rounds once (division and sqrt 3 ulp). sin/cos carry an absolute error of
  // 2^-21 * max(1, |x|/pi) (NVIDIA's fast hardware path, the loosest a target is assumed to use);
  // tan as sin/cos; exp 2 + 1.2|x| ulp; log 2^-21 absolute + 3 ulp. Errors in the derivative channels
  // propagate through the same rules plus the error of the derivative factor itself.
  const double U32 = 1.0 / 16777216.0, TA = 1.0 / 2097152.0;
  std::vector<Dual> Er(g.nodes.size());
  for (size_t i = 0; i < g.nodes.size(); ++i) {
    const Node& n = g.nodes[i];
    const Dual A = n.a >= 0 ? R[n.a] : Dual{}, B = n.b >= 0 ? R[n.b] : Dual{};
    const Dual EA = n.a >= 0 ? Er[n.a] : Dual{}, EB = n.b >= 0 ? Er[n.b] : Dual{}, EC = n.c >= 0 ? Er[n.c] : Dual{};
    const Dual& O = R[i];
    Dual e;
    auto ad = [](double x) { return std::fabs(x); };
    // unary rule: r = f(a), r' = k(a) a', with |f'| = fp, |k'| = kp, value error ef, factor error ek
    auto unary = [&](double fp, double ef, double kv, double kp, double ek) {
      e.v = fp * EA.v + ef;
      e.du = ad(kv) * EA.du + (kp * EA.v + ek) * ad(A.du) + U32 * ad(O.du);
      e.dv = ad(kv) * EA.dv + (kp * EA.v + ek) * ad(A.dv) + U32 * ad(O.dv);
    };
    switch (n.op) {
      case Op::Const: e.v = U32 * ad(n.k); break;
      case Op::U: case Op::V: break;
      case Op::T: e.v = U32 * ad(t); break;
      case Op::Add: case Op::Sub:
        e = {EA.v + EB.v + U32 * ad(O.v), EA.du + EB.du + U32 * ad(O.du), EA.dv + EB.dv + U32 * ad(O.dv)}; break;
      case Op::Mul:
        e.v = ad(B.v) * EA.v + ad(A.v) * EB.v + U32 * ad(O.v);
        e.du = ad(B.v) * EA.du + ad(A.du) * EB.v + ad(A.v) * EB.du + ad(B.du) * EA.v + U32 * (ad(A.du * B.v) + ad(A.v * B.du)) + U32 * ad(O.du);
        e.dv = ad(B.v) * EA.dv + ad(A.dv) * EB.v + ad(A.v) * EB.dv + ad(B.dv) * EA.v + U32 * (ad(A.dv * B.v) + ad(A.v * B.dv)) + U32 * ad(O.dv);
        break;
      case Op::Div: {
        double q = O.v, bi = 1.0 / ad(B.v);
        e.v = (EA.v + ad(q) * EB.v) * bi + 3 * U32 * ad(q);
        e.du = (EA.du + ad(q) * EB.du + ad(B.du) * e.v) * bi + ad(O.du) * EB.v * bi + 4 * U32 * ad(O.du) + U32 * ad(q * B.du) * bi;
        e.dv = (EA.dv + ad(q) * EB.dv + ad(B.dv) * e.v) * bi + ad(O.dv) * EB.v * bi + 4 * U32 * ad(O.dv) + U32 * ad(q * B.dv) * bi;
      } break;
      case Op::Neg: e = EA; break;
      case Op::Sin: case Op::Cos: {
        double s = std::sin(A.v), c = std::cos(A.v), ta = TA * std::max(1.0, ad(A.v) / 3.14159265358979) + 2 * U32 * 1.0;
        if (n.op == Op::Sin) unary(ad(c), ta, c, ad(s), ta); else unary(ad(s), ta, s, ad(c), ta);
      } break;
      case Op::Tan: {
        double tt = O.v, k = 1 + tt * tt, c = std::cos(A.v);
        double ta = TA * std::max(1.0, ad(A.v) / 3.14159265358979);
        double et = (ta + ad(tt) * ta) / ad(c) + 4 * U32 * ad(tt);
        unary(k, et, k, 2 * ad(tt) * k, 2 * ad(tt) * et + 2 * U32 * k);
      } break;
      case Op::Exp: { double ee = ad(O.v) * U32 * (2 + 1.2 * ad(A.v)); unary(ad(O.v), ee, O.v, ad(O.v), ee); } break;
      case Op::Log: { double ia = 1.0 / ad(A.v); unary(ia, TA + 3 * U32 * ad(O.v), ia, ia * ia, 3 * U32 * ia); } break;
      case Op::Sqrt: {
        double s = O.v, k = 0.5 / s;
        unary(k, 3 * U32 * ad(s), k, 0.25 / (ad(A.v) * s), 4 * U32 * ad(k));
      } break;
      case Op::Abs: e = EA; break;
      case Op::Floor: e = {}; break;
      case Op::Min: case Op::Max: e = (O.v == A.v && O.du == A.du && O.dv == A.dv) ? EA : EB; break;
      case Op::Lt: case Op::Eq: e = {}; break;
      case Op::Select: e = (A.v != 0.0) ? EB : EC; break;
      default: break;
    }
    Er[i] = e;
  }
  for (int k = 0; k < 3; ++k) r.err[k] = (k < g.n_out) ? Er[g.out[k]] : Dual{};
}

std::vector<int> live_nodes(const Graph& g) {
  std::vector<char> live(g.nodes.size(), 0);
  for (int k = 0; k < g.n_out; ++k) live[g.out[k]] = 1;
  for (int i = (int)g.nodes.size() - 1; i >= 0; --i) if (live[i]) {
    const Node& n = g.nodes[i];
    if (n.a >= 0) live[n.a] = 1; if (n.b >= 0) live[n.b] = 1; if (n.c >= 0) live[n.c] = 1;
  }
  std::vector<int> r;
  for (size_t i = 0; i < g.nodes.size(); ++i) if (live[i]) r.push_back((int)i);
  return r;
}

uint64_t hash_graph(const Graph& g, bool include_constants) {
  uint64_t h = 1469598103934665603ull;
  auto mix = [&](uint64_t x) { h ^= x; h *= 1099511628211ull; };
  for (const Node& n : g.nodes) {
    mix((uint64_t)n.op); mix((uint64_t)(int64_t)n.a); mix((uint64_t)(int64_t)n.b); mix((uint64_t)(int64_t)n.c);
    if (include_constants && n.op == Op::Const) mix(dbits(n.k));
  }
  for (int k = 0; k < g.n_out; ++k) mix((uint64_t)g.out[k]);
  return h;
}

} // namespace s5
