#include "check.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

#include "palladion/render/expr/abi.h"

namespace palladion::render::expr::testing {

using eval::testing::Kind;
using eval::testing::ReferenceExpr;

GpuSample GpuSample::from_output(const float* a, const float* b, std::uint32_t flags) {
  constexpr float nan = std::numeric_limits<float>::quiet_NaN();
  GpuSample s;
  s.p_nonfinite = (flags & abi::kFlagPosition) != 0;
  for (int k = 0; k < 3; ++k) {
    s.p[k] = a[k];
    s.n[k] = (flags & abi::kFlagNormalFallback) ? nan : a[3 + k];
    s.du[k] = (flags & abi::kFlagDerivative) ? nan : b[k];
    s.dv[k] = (flags & abi::kFlagDerivative) ? nan : b[3 + k];
  }
  return s;
}

namespace {

struct V3 {
  double x = 0, y = 0, z = 0;
};
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double len(V3 a) { return std::sqrt(dot(a, a)); }
bool finite3(V3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
double angle(V3 a, V3 b) { return std::atan2(len(cross(a, b)), dot(a, b)); }

enum { kExNone = 0, kExNanPos = 1, kExOffscreen = 2, kExDegenerate = 4, kExNonFiniteD = 8 };

struct Outcome {
  bool pass = true;
  double pos_err = 0, dir_err = 0;
  bool pos_checked = false, dir_checked = false;
  int excl = kExNone;
  std::string why;
  bool wpos = false, wdir = false;
};

struct Cpu {
  std::array<eval::Dual, 3> v;
  std::array<eval::Err, 3> e;
  bool unbounded = false;
};

/// S5's judge (spike/s5 check.cpp), unchanged in its rules.
Outcome judge(const ReferenceExpr& e, const Cpu& c, const GpuSample& g) {
  Outcome r;
  const V3 P{c.v[0].v, c.v[1].v, c.v[2].v};
  const V3 Pu{c.v[0].d[0], c.v[1].d[0], c.v[2].d[0]}, Pv{c.v[0].d[1], c.v[1].d[1], c.v[2].d[1]};
  const V3 gPu{g.du[0], g.du[1], g.du[2]}, gN{g.n[0], g.n[1], g.n[2]};
  double W[3];
  for (int k = 0; k < 3; ++k) W[k] = e.kind == Kind::Plot ? (e.hi[k] - e.lo[k]) : e.extent;
  // ---- position ----
  const double cp[3] = {P.x, P.y, P.z}, gp[3] = {g.p[0], g.p[1], g.p[2]};
  const bool nanpos = std::isnan(cp[0]) || std::isnan(cp[1]) || std::isnan(cp[2]);
  bool offscreen = false;
  if (nanpos) {
    r.excl |= kExNanPos;
  } else {
    r.pos_checked = true;
    bool explained = !g.p_nonfinite;  // some component may have been the non-finite one
    for (int k = 0; k < 3; ++k) {
      const double lo = e.lo[k] - kClampMargin * W[k], hi = e.hi[k] + kClampMargin * W[k];
      if (cp[k] < e.lo[k] || cp[k] > e.hi[k]) offscreen = true;
      if (std::isnan(gp[k])) {
        r.pass = false;
        r.why = "gpu NaN position";
        r.pos_err = INFINITY;
        continue;
      }
      const double c_k = std::clamp(cp[k], lo, hi);
      double err = std::fabs(std::clamp(gp[k], lo, hi) - c_k) / W[k];
      const double tol = std::max(kPosTol, kErrK * c.e[k].v / W[k]);
      if (tol > kPosTol) r.wpos = true;
      if (g.p_nonfinite) {
        // Either the written value was this component's, or it stood for an infinity of
        // unknown sign: S5 clamps an infinity to the window's edge, so both edges must pass.
        const double inf_err = std::isfinite(cp[k]) ? std::max(hi - c_k, c_k - lo) / W[k] : 0.0;
        if (inf_err <= tol) explained = true;
        err = std::min(err, inf_err);
      }
      r.pos_err = std::max(r.pos_err, err);
      if (!(err <= tol)) {
        r.pass = false;
        if (r.why.empty()) r.why = "position";
      }
    }
    if (!explained) {
      r.pass = false;
      r.pos_err = INFINITY;
      if (r.why.empty()) r.why = "gpu non-finite position where every component is bounded";
    }
  }
  // ---- direction ----
  if (nanpos) return r;
  if (offscreen) {
    r.excl |= kExOffscreen;
    return r;
  }
  if (!finite3(Pu) || (e.kind == Kind::Surface && !finite3(Pv))) {
    r.excl |= kExNonFiniteD;
    return r;
  }
  V3 cd, gd;
  double bound;
  const double u = 1.0 / 16777216.0;
  const V3 ePu{c.e[0].d[0], c.e[1].d[0], c.e[2].d[0]}, ePv{c.e[0].d[1], c.e[1].d[1], c.e[2].d[1]};
  if (e.kind == Kind::Plot) {
    cd = {Pu.x / W[0], Pu.y / W[1], 0};
    gd = {gPu.x / W[0], gPu.y / W[1], 0};
    bound = len(V3{ePu.x / W[0], ePu.y / W[1], 0}) / len(cd);
  } else if (e.kind == Kind::Curve) {
    cd = Pu;
    gd = gN;
    bound = len(ePu) / len(cd) + 4 * u;
  } else {
    cd = cross(Pu, Pv);
    gd = gN;
    bound = (len(ePu) * len(Pv) + len(Pu) * len(ePv)) / len(cd) + 8 * u;
  }
  if (!(bound <= kDegenerateDir)) {
    r.excl |= kExDegenerate;
    return r;
  }
  r.dir_checked = true;
  const double tol = std::max(kDirTol, kErrK * bound);
  r.wdir = tol > kDirTol;
  if (!finite3(gd) || len(gd) == 0) {
    r.pass = false;
    r.why = "gpu non-finite direction";
    r.dir_err = INFINITY;
    return r;
  }
  r.dir_err = angle(cd, gd);
  if (!(r.dir_err <= tol)) {
    r.pass = false;
    if (r.why.empty()) r.why = "direction";
  }
  return r;
}

Cpu evaluate(const eval::Program& prog, const eval::Point& pt, eval::Decisions* d) {
  Cpu c;
  prog.bound(pt, c.v, c.e, d);
  for (const eval::Err& x : c.e) c.unbounded |= x.unbounded;
  return c;
}

}  // namespace

CheckResult check(const ReferenceExpr& e, const std::vector<std::array<double, 2>>& points,
                  std::span<const GpuSample> gpu) {
  CheckResult R;
  std::string err;
  const auto prog = eval::Program::compile(e.graph, e.outputs, e.params, 0, err);
  if (!prog) {
    R.fail = 1;
    R.first_fail = "the expression does not compile on the CPU: " + err;
    return R;
  }
  R.samples = static_cast<int>(points.size());
  // The time the GPU receives is f32.
  const double time = static_cast<double>(static_cast<float>(e.time));
  // Every leaf holds the time (run_check's leaves), a Read's included (C3 AD6).
  std::size_t read_count = 0;
  for (const auto& n : e.graph.nodes)
    if (n.op == eval::ExprOp::Read) read_count = std::max<std::size_t>(read_count, n.index + 1);
  const std::vector<double> reads(read_count, time);
  for (std::size_t i = 0; i < points.size(); ++i) {
    const double params[2] = {points[i][0], points[i][1]};
    const eval::Point pt{time, {}, std::span<const double>(params, e.params), reads};
    eval::Decisions dec;
    dec.near_margin = kNearRel;
    const Cpu c = evaluate(*prog, pt, &dec);
    Outcome o = judge(e, c, gpu[i]);
    if (!dec.near.empty()) R.near_samples++;
    if (c.unbounded) R.unbounded++;
    if (!o.pass && !dec.near.empty() && dec.near.size() <= 4) {
      // At a decision point either one-sided limit is a correct answer: try every forcing.
      const int k = static_cast<int>(dec.near.size());
      for (int m = 0; m < (1 << k) && !o.pass; ++m) {
        eval::Decisions f;
        for (int j = 0; j < k; ++j) f.forced.push_back({dec.near[j].at, (m >> j) & 1});
        const Cpu cf = evaluate(*prog, pt, &f);
        const Outcome of = judge(e, cf, gpu[i]);
        if (of.pass) {
          o = of;
          R.resolved_by_branch++;
        }
      }
    }
    if (o.excl & kExNanPos) R.excl_nan_pos++;
    if (o.excl & kExOffscreen) R.excl_offscreen_dir++;
    if (o.excl & kExDegenerate) R.excl_degenerate_dir++;
    if (o.excl & kExNonFiniteD) R.excl_nonfinite_deriv++;
    R.pos_checked += o.pos_checked;
    R.dir_checked += o.dir_checked;
    R.widened_pos += o.wpos;
    R.widened_dir += o.wdir;
    if (o.pass && !o.wpos) R.max_pos_err_strict = std::max(R.max_pos_err_strict, o.pos_err);
    if (o.pass && !o.wdir) R.max_dir_err_strict = std::max(R.max_dir_err_strict, o.dir_err);
    R.max_pos_err = std::max(R.max_pos_err, o.pos_err);
    R.max_dir_err = std::max(R.max_dir_err, o.dir_err);
    if (o.pass) {
      R.pass++;
    } else {
      R.fail++;
      if (R.first_fail.empty()) {
        const GpuSample& g = gpu[i];
        char b[640];
        std::snprintf(b, sizeof b,
                      "%s at u=%.9g v=%.9g: cpu P=(%.9g,%.9g,%.9g) Pu=(%.9g,%.9g,%.9g) gpu P=(%.9g,%.9g,%.9g) "
                      "Pu=(%.9g,%.9g,%.9g) n=(%.9g,%.9g,%.9g) pos_err=%.3g dir_err=%.3g",
                      o.why.c_str(), params[0], params[1], c.v[0].v, c.v[1].v, c.v[2].v, c.v[0].d[0], c.v[1].d[0],
                      c.v[2].d[0], g.p[0], g.p[1], g.p[2], g.du[0], g.du[1], g.du[2], g.n[0], g.n[1], g.n[2],
                      o.pos_err, o.dir_err);
        R.first_fail = b;
      }
    }
  }
  return R;
}

std::string CheckResult::json() const {
  char b[1024];
  std::snprintf(b, sizeof b,
                "{\"ok\":%s,\"samples\":%d,\"pass\":%d,\"fail\":%d,\"pos_checked\":%d,\"dir_checked\":%d,"
                "\"excl_nan_pos\":%d,\"excl_offscreen_dir\":%d,\"excl_degenerate_dir\":%d,\"excl_nonfinite_deriv\":%d,"
                "\"near_samples\":%d,\"resolved_by_branch\":%d,\"widened_pos\":%d,\"widened_dir\":%d,\"unbounded\":%d,"
                "\"max_pos_err\":%.4g,\"max_dir_err\":%.4g,\"max_pos_err_strict\":%.4g,\"max_dir_err_strict\":%.4g",
                ok() ? "true" : "false", samples, pass, fail, pos_checked, dir_checked, excl_nan_pos,
                excl_offscreen_dir, excl_degenerate_dir, excl_nonfinite_deriv, near_samples, resolved_by_branch,
                widened_pos, widened_dir, unbounded, std::min(max_pos_err, 1e300), std::min(max_dir_err, 1e300),
                max_pos_err_strict, max_dir_err_strict);
  std::string s = b;
  if (!first_fail.empty()) {
    std::string esc;
    for (char ch : first_fail) {
      if (ch == '"' || ch == '\\') esc += '\\';
      esc += ch;
    }
    s += ",\"first_fail\":\"" + esc + "\"";
  }
  return s + "}";
}

}  // namespace palladion::render::expr::testing
