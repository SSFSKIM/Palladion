#include "check.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace s5 {

namespace {
struct V3 { double x = 0, y = 0, z = 0; };
V3 cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double len(V3 a) { return std::sqrt(dot(a, a)); }
bool finite3(V3 a) { return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z); }
double angle(V3 a, V3 b) { return std::atan2(len(cross(a, b)), dot(a, b)); }

struct Outcome { bool pass; double pos_err, dir_err; bool pos_checked, dir_checked; int excl; std::string why; bool wpos = false, wdir = false; };
enum { EX_NONE = 0, EX_NANPOS = 1, EX_OFFSCREEN = 2, EX_DEGEN = 4, EX_NONFINITE_D = 8 };

Outcome judge(const ExprDef& e, const EvalOut& c, const float* g) {
  Outcome r{true, 0, 0, false, false, EX_NONE, ""};
  V3 P{c.out[0].v, c.out[1].v, c.out[2].v}, Pu{c.out[0].du, c.out[1].du, c.out[2].du}, Pv{c.out[0].dv, c.out[1].dv, c.out[2].dv};
  V3 gP{g[0], g[1], g[2]}, gPu{g[3], g[4], g[5]}, gN{g[9], g[10], g[11]};
  double W[3];
  for (int k = 0; k < 3; ++k) W[k] = e.kind == Kind::Plot ? (e.hi[k] - e.lo[k]) : e.extent;
  // ---- position ----
  double cp[3] = {P.x, P.y, P.z}, gp[3] = {gP.x, gP.y, gP.z};
  bool nanpos = std::isnan(cp[0]) || std::isnan(cp[1]) || std::isnan(cp[2]);
  bool offscreen = false;
  if (nanpos) r.excl |= EX_NANPOS;
  else {
    r.pos_checked = true;
    for (int k = 0; k < 3; ++k) {
      double lo = e.lo[k] - CLAMP_MARGIN * W[k], hi = e.hi[k] + CLAMP_MARGIN * W[k];
      if (cp[k] < e.lo[k] || cp[k] > e.hi[k]) offscreen = true;
      if (std::isnan(gp[k])) { r.pass = false; r.why = "gpu NaN position"; r.pos_err = INFINITY; continue; }
      double err = std::fabs(std::clamp(gp[k], lo, hi) - std::clamp(cp[k], lo, hi)) / W[k];
      double tol = std::max(POS_TOL, ERR_K * (k == 0 ? c.err[0].v : k == 1 ? c.err[1].v : c.err[2].v) / W[k]);
      if (tol > POS_TOL) r.wpos = true;
      r.pos_err = std::max(r.pos_err, err);
      if (!(err <= tol)) { r.pass = false; if (r.why.empty()) r.why = "position"; }
    }
  }
  // ---- direction ----
  if (nanpos) return r;
  if (offscreen) { r.excl |= EX_OFFSCREEN; return r; }
  if (!finite3(Pu) || (e.kind == Kind::Surface && !finite3(Pv))) { r.excl |= EX_NONFINITE_D; return r; }
  V3 cd, gd; double bound;
  const double u = 1.0 / 16777216.0;
  V3 ePu{c.err[0].du, c.err[1].du, c.err[2].du}, ePv{c.err[0].dv, c.err[1].dv, c.err[2].dv};
  if (e.kind == Kind::Plot) {
    cd = {Pu.x / W[0], Pu.y / W[1], 0}; gd = {gPu.x / W[0], gPu.y / W[1], 0};
    bound = len(V3{ePu.x / W[0], ePu.y / W[1], 0}) / len(cd);
  } else if (e.kind == Kind::Curve) {
    cd = Pu; gd = gN; bound = len(ePu) / len(cd) + 4 * u;
  } else {
    cd = cross(Pu, Pv); gd = gN;
    bound = (len(ePu) * len(Pv) + len(Pu) * len(ePv)) / len(cd) + 8 * u;
  }
  if (!(bound <= DEGEN_DIR)) { r.excl |= EX_DEGEN; return r; }
  r.dir_checked = true;
  double tol = std::max(DIR_TOL, ERR_K * bound);
  r.wdir = tol > DIR_TOL;
  if (!finite3(gd) || len(gd) == 0) { r.pass = false; r.why = "gpu non-finite direction"; r.dir_err = INFINITY; return r; }
  r.dir_err = angle(cd, gd);
  if (!(r.dir_err <= tol)) { r.pass = false; if (r.why.empty()) r.why = "direction"; }
  return r;
}
}

CheckResult check(const ExprDef& e, const std::vector<Sample>& s, const float* gpu) {
  CheckResult R; R.samples = (int)s.size();
  for (size_t i = 0; i < s.size(); ++i) {
    const float* g = gpu + 4 + 12 * i;
    EvalOut c; eval_cpu(e.g, s[i].u, s[i].v, e.t, c, nullptr, NEAR_REL);
    Outcome o = judge(e, c, g);
    if (!c.near.empty()) R.near_samples++;
    if (!o.pass && !c.near.empty() && c.near.size() <= 4) {
      // At a decision point either one-sided limit is a correct answer: try every forcing.
      int k = (int)c.near.size();
      for (int m = 0; m < (1 << k) && !o.pass; ++m) {
        std::map<int,int> f; for (int j = 0; j < k; ++j) f[c.near[j].node] = (m >> j) & 1;
        EvalOut cf; eval_cpu(e.g, s[i].u, s[i].v, e.t, cf, &f);
        Outcome of = judge(e, cf, g);
        if (of.pass) { o = of; R.resolved_by_branch++; }
      }
    }
    if (o.excl & EX_NANPOS) R.excl_nan_pos++;
    if (o.excl & EX_OFFSCREEN) R.excl_offscreen_dir++;
    if (o.excl & EX_DEGEN) R.excl_degenerate_dir++;
    if (o.excl & EX_NONFINITE_D) R.excl_nonfinite_deriv++;
    R.pos_checked += o.pos_checked; R.dir_checked += o.dir_checked; R.widened_pos += o.wpos; R.widened_dir += o.wdir;
    if (o.pass && !o.wpos) R.max_pos_err_strict = std::max(R.max_pos_err_strict, o.pos_err);
    if (o.pass && !o.wdir) R.max_dir_err_strict = std::max(R.max_dir_err_strict, o.dir_err);
    if (o.pass) {
      R.pass++;
      R.max_pos_err = std::max(R.max_pos_err, o.pos_err); R.max_dir_err = std::max(R.max_dir_err, o.dir_err);
    } else {
      R.fail++;
      R.max_pos_err = std::max(R.max_pos_err, o.pos_err); R.max_dir_err = std::max(R.max_dir_err, o.dir_err);
      if (R.first_fail.empty()) {
        char b[512];
        std::snprintf(b, sizeof b, "%s at u=%.9g v=%.9g: cpu P=(%.9g,%.9g,%.9g) Pu=(%.9g,%.9g,%.9g) gpu P=(%.9g,%.9g,%.9g) Pu=(%.9g,%.9g,%.9g) n=(%.9g,%.9g,%.9g) pos_err=%.3g dir_err=%.3g",
          o.why.c_str(), s[i].u, s[i].v, c.out[0].v, c.out[1].v, c.out[2].v, c.out[0].du, c.out[1].du, c.out[2].du,
          g[0], g[1], g[2], g[3], g[4], g[5], g[9], g[10], g[11], o.pos_err, o.dir_err);
        R.first_fail = b;
      }
    }
  }
  return R;
}

std::string to_json(const CheckResult& r) {
  char b[1024];
  std::snprintf(b, sizeof b,
    "{\"ok\":%s,\"samples\":%d,\"pass\":%d,\"fail\":%d,\"pos_checked\":%d,\"dir_checked\":%d,"
    "\"excl_nan_pos\":%d,\"excl_offscreen_dir\":%d,\"excl_degenerate_dir\":%d,\"excl_nonfinite_deriv\":%d,"
    "\"near_samples\":%d,\"resolved_by_branch\":%d,\"widened_pos\":%d,\"widened_dir\":%d,\"max_pos_err\":%.4g,\"max_dir_err\":%.4g,\"max_pos_err_strict\":%.4g,\"max_dir_err_strict\":%.4g",
    r.ok() ? "true" : "false", r.samples, r.pass, r.fail, r.pos_checked, r.dir_checked, r.excl_nan_pos,
    r.excl_offscreen_dir, r.excl_degenerate_dir, r.excl_nonfinite_deriv, r.near_samples, r.resolved_by_branch, r.widened_pos, r.widened_dir,
    std::min(r.max_pos_err, 1e300), std::min(r.max_dir_err, 1e300), r.max_pos_err_strict, r.max_dir_err_strict);
  std::string s = b;
  if (!r.first_fail.empty()) {
    std::string esc; for (char ch : r.first_fail) { if (ch == '"' || ch == '\\') esc += '\\'; esc += ch; }
    s += ",\"first_fail\":\"" + esc + "\"";
  }
  return s + "}";
}

} // namespace s5
