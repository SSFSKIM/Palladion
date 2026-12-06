#include "harness.hpp"
#include "check.hpp"
#include "slang_compile.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <unistd.h>
#include <atomic>
#include <thread>

namespace s5 {

static double now_ms() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

namespace {
struct Ctx {
  Backend& b;
  std::unique_ptr<GpuPipeline> interp;
  std::string shader_dir = "out/shaders";
  bool fastmath = false;
  uint32_t nonce_base = 0, nonce_ctr = 0;
  double next_nonce() { return (double)((nonce_base + nonce_ctr++) % 16000000u); }
};

struct EditResult {
  std::unique_ptr<GpuPipeline> owned;
  GpuPipeline* pipe = nullptr;
  std::vector<uint8_t> aux;
  Timing t;
  std::vector<float> out;
  double nonce = 0;
  bool ok = false;
  std::string err;
  int tape_regs = 0;
  size_t code_bytes = 0;
};

ParamsGPU params_for(const ExprDef& e, uint32_t count, uint32_t mode, uint32_t gw, uint32_t gh) {
  ParamsGPU p{};
  p.count = count; p.mode = mode; p.gridW = gw; p.gridH = gh;
  p.u0 = (float)e.u0; p.u1 = (float)e.u1; p.v0 = (float)e.v0; p.v1 = (float)e.v1; p.t = (float)e.t;
  p.surface = e.kind == Kind::Surface ? 1.f : 0.f;
  return p;
}

// One edit: changed graph in memory -> completed first dispatch read back on the CPU.
EditResult edit(Ctx& c, const std::string& path, const ExprDef& e, const std::vector<Sample>& s, bool first_dispatch = true) {
  EditResult r; r.nonce = c.next_nonce();
  EmitOptions o; o.nonce = r.nonce; o.hoist_constants = path == "hoist" || path == "slang-hoist";
  double t0 = now_ms();
  std::string code;
  if (path == "hoist-constedit") {
    // A constant-only edit: the graph's structure is unchanged, so the pipeline built for that structure
    // (constants read from the aux buffer) is reused and only the constants are uploaded.
    static std::map<uint64_t, std::unique_ptr<GpuPipeline>> cache;
    uint64_t key = hash_graph(e.g, false);
    if (!cache.count(key)) {
      EmitOptions h; h.hoist_constants = true; h.nonce = r.nonce;
      std::string code;
      if (c.b.wants_spirv()) { auto w = emit_spirv(e.g, h); code.assign((const char*)w.data(), w.size() * 4); }
      else code = emit_kernel(e.g, Dialect::MSL, h);
      Timing tt; cache[key] = c.b.create(code, tt, r.err);
      if (!cache[key]) return r;
      t0 = now_ms();  // building the structure's pipeline is a structural edit, not this edit
    }
    std::vector<float> consts;
    for (int i : live_nodes(e.g)) if (e.g.nodes[i].op == Op::Const) consts.push_back((float)e.g.nodes[i].k);
    if (consts.empty()) consts.push_back(0.f);
    r.aux.resize(consts.size() * 4); std::memcpy(r.aux.data(), consts.data(), r.aux.size());
    r.t.emit = now_ms() - t0;
    r.pipe = cache[key].get();
  } else if (path == "interp") {
    Tape tp = compile_tape(e.g);
    r.tape_regs = tp.n_regs;
    if (tp.n_regs > 32) { r.err = "tape needs more than 32 registers"; return r; }
    r.aux.resize(tp.words.size() * 4); std::memcpy(r.aux.data(), tp.words.data(), r.aux.size());
    r.t.emit = now_ms() - t0;
    r.pipe = c.interp.get();
  } else {
    std::vector<float> consts;
    if (path == "slang" || path == "slang-hoist") {
      std::string src = emit_kernel(e.g, Dialect::Slang, o, &consts);
      double t1 = now_ms(); r.t.emit = t1 - t0;
      SlangTiming st;
      code = slang_compile(src, c.b.wants_spirv() ? SlangTarget::SPIRV : SlangTarget::Metal, st, r.err);
      r.t.global_session = st.global_session_ms; r.t.session = st.session_ms;
      r.t.front = now_ms() - t1;
      if (code.empty()) return r;
    } else if (c.b.wants_spirv()) {
      std::vector<uint32_t> w = emit_spirv(e.g, o, &consts);
      code.assign((const char*)w.data(), w.size() * 4);
      r.t.emit = now_ms() - t0;
    } else {
      code = emit_kernel(e.g, Dialect::MSL, o, &consts);
      r.t.emit = now_ms() - t0;
    }
    if (consts.empty()) consts.push_back(0.f);
    r.aux.resize(consts.size() * 4); std::memcpy(r.aux.data(), consts.data(), r.aux.size());
    r.code_bytes = code.size();
    r.owned = c.b.create(code, r.t, r.err);
    if (!r.owned) return r;
    r.pipe = r.owned.get();
  }
  if (!first_dispatch) { r.ok = true; r.t.total = now_ms() - t0; return r; }
  double t2 = now_ms();
  ParamsGPU p = params_for(e, (uint32_t)s.size(), 0, 0, 0);
  if (!c.b.run(*r.pipe, p, &s, r.aux.data(), r.aux.size(), 4 + 12 * s.size(), &r.out)) { r.err = "dispatch failed"; return r; }
  r.t.dispatch = now_ms() - t2;
  r.t.total = now_ms() - t0;
  float want = path == "interp" ? -1.f : (float)r.nonce;
  if (path != "hoist-constedit" && r.out[0] != want) { r.err = "header mismatch: stale code ran"; return r; }
  r.ok = true;
  return r;
}

std::string timing_json(const Timing& t) {
  char b[512];
  std::snprintf(b, sizeof b, "{\"emit\":%.4f,\"front\":%.4f,\"back\":%.4f,\"pipe\":%.4f,\"dispatch\":%.4f,\"total\":%.4f,\"global_session\":%.4f,\"session\":%.4f}",
    t.emit, t.front, t.back, t.pipe, t.dispatch, t.total, t.global_session, t.session);
  return b;
}

std::string esc(const std::string& x) {
  std::string r; for (char ch : x) { if (ch == '"' || ch == '\\') r += '\\'; if (ch == '\n') { r += "\\n"; continue; } if ((unsigned char)ch < 32) continue; r += ch; } return r;
}
std::vector<std::string> split(const std::string& s) {
  std::vector<std::string> r; size_t a = 0;
  while (a <= s.size()) { size_t b = s.find(',', a); if (b == std::string::npos) b = s.size(); if (b > a) r.push_back(s.substr(a, b - a)); a = b + 1; }
  return r;
}
}

int harness_main(Backend& b, int argc, char** argv) {
  std::map<std::string, std::string> a;
  for (int i = 1; i + 1 < argc; i += 2) a[argv[i]] = argv[i + 1];
  std::string mode = a.count("--mode") ? a["--mode"] : "correctness";
  Ctx c{b};
  if (a.count("--shaders")) c.shader_dir = a["--shaders"];
  if (a.count("--slang-reuse-session")) slang_reuse_session(a["--slang-reuse-session"] == "1");
  c.nonce_base = (uint32_t)(getpid() * 7919u + (uint32_t)now_ms()) % 8000000u;
  auto exprs = make_exprs();
  if (a.count("--scale")) {  // size probe instead of the 20 expressions
    exprs.clear();
    std::string l = a["--scale"]; size_t q = 0;
    while (q < l.size()) { size_t z = l.find(',', q); if (z == std::string::npos) z = l.size(); exprs.push_back(make_epicycle_expr(std::stoi(l.substr(q, z - q)))); q = z + 1; }
  }
  std::vector<std::string> paths = split(a.count("--paths") ? a["--paths"] : "slang,direct,interp,hoist");
  std::string only = a.count("--expr") ? a["--expr"] : "";
  bool need_interp = std::find(paths.begin(), paths.end(), "interp") != paths.end();
  double ti = 0;
  if (need_interp) {
    Timing t; std::string err; double t0 = now_ms();
    c.interp = b.create(b.interpreter_code(c.shader_dir), t, err);
    ti = now_ms() - t0;
    if (!c.interp) { std::fprintf(stderr, "interpreter pipeline: %s\n", err.c_str()); return 2; }
  }
  const std::string Bname = b.name(); const char* B = Bname.c_str();
  std::printf("{\"event\":\"start\",\"backend\":\"%s\",\"device\":\"%s\",\"mode\":\"%s\",\"interp_pipeline_ms\":%.3f}\n",
    B, b.device().c_str(), mode.c_str(), ti);
  int bad = 0;
  if (mode == "correctness" || mode == "cold" || mode == "warm") {
    int reps = a.count("--reps") ? std::stoi(a["--reps"]) : 1;
    if (mode == "warm" && a.count("--prime")) {  // warm the toolchain with an edit that is not recorded
      for (auto& p : paths) { auto s = make_samples(exprs[0]); edit(c, p, exprs[0], s); }
    }
    for (int rep = 0; rep < reps; ++rep)
      for (auto& p : paths)
        for (auto& e : exprs) {
          if (!only.empty() && e.id != only) continue;
          auto s = make_samples(e);
          ExprDef ed = e;
          if (p == "hoist-constedit")  // the edit: every constant changes (e.g. a frequency 3 -> 3.003)
            for (auto& n : ed.g.nodes) if (n.op == Op::Const) n.k *= 1.0 + 1e-3 * (rep + 1);
          EditResult r = edit(c, p, ed, s);
          std::string chk = "null";
          if (r.ok && (mode == "correctness" || p == "hoist-constedit")) { CheckResult cr = check(ed, s, r.out.data()); chk = to_json(cr); bad += !cr.ok(); }
          if (!r.ok) bad++;
          std::printf("{\"event\":\"edit\",\"backend\":\"%s\",\"mode\":\"%s\",\"path\":\"%s\",\"expr\":\"%s\",\"rep\":%d,\"ok\":%s,\"err\":\"%s\","
                      "\"code_bytes\":%zu,\"tape_regs\":%d,\"timing\":%s,\"check\":%s}\n",
            B, mode.c_str(), p.c_str(), e.id.c_str(), rep, r.ok ? "true" : "false", esc(r.err.substr(0, 300)).c_str(), r.code_bytes, r.tape_regs,
            timing_json(r.t).c_str(), chk.c_str());
          std::fflush(stdout);
        }
  } else if (mode == "batch") {
    // A scene's first build (or an edit to a helper shared by many expressions) needs every expression's
    // pipeline at once: wall-clock to create all 20 never-seen pipelines with T threads (direct path).
    int reps = a.count("--reps") ? std::stoi(a["--reps"]) : 3;
    { auto s = make_samples(exprs[0]); edit(c, "direct", exprs[0], s, false); }  // prime the compiler
    for (int T : {1, 2, 4, 8})
      for (int rep = 0; rep < reps; ++rep) {
        std::vector<std::string> codes;
        for (auto& e : exprs) {
          EmitOptions o; o.nonce = c.next_nonce();
          if (b.wants_spirv()) { auto w = emit_spirv(e.g, o); codes.emplace_back((const char*)w.data(), w.size() * 4); }
          else codes.push_back(emit_kernel(e.g, Dialect::MSL, o));
        }
        std::vector<std::unique_ptr<GpuPipeline>> pipes(codes.size());
        std::atomic<int> next{0}, fails{0};
        double t0 = now_ms();
        std::vector<std::thread> th;
        for (int k = 0; k < T; ++k) th.emplace_back([&] {
          for (int i; (i = next++) < (int)codes.size();) { Timing t; std::string err; pipes[i] = b.create(codes[i], t, err); if (!pipes[i]) fails++; }
        });
        for (auto& x : th) x.join();
        double ms = now_ms() - t0;
        std::printf("{\"event\":\"batch\",\"backend\":\"%s\",\"path\":\"direct\",\"threads\":%d,\"rep\":%d,\"pipelines\":%zu,\"fails\":%d,\"wall_ms\":%.3f}\n",
          B, T, rep, codes.size(), fails.load(), ms);
        std::fflush(stdout);
      }
  } else if (mode == "frame") {
    int reps = a.count("--reps") ? std::stoi(a["--reps"]) : 30;
    const uint32_t N = 1u << 20;
    for (auto& p : paths)
      for (auto& e : exprs) {
        if (!only.empty() && e.id != only) continue;
        auto s = make_samples(e);
        EditResult r = edit(c, p, e, s, false);
        if (!r.ok) { std::printf("{\"event\":\"frame\",\"path\":\"%s\",\"expr\":\"%s\",\"ok\":false,\"err\":\"%s\"}\n", p.c_str(), e.id.c_str(), esc(r.err).c_str()); bad++; continue; }
        ParamsGPU prm = e.kind == Kind::Surface ? params_for(e, N, 1, 1024, 1024) : params_for(e, N, 1, N, 1);
        std::vector<double> ms = b.time_dispatch(*r.pipe, prm, r.aux.data(), r.aux.size(), reps);
        std::sort(ms.begin(), ms.end());
        std::printf("{\"event\":\"frame\",\"backend\":\"%s\",\"path\":\"%s\",\"expr\":\"%s\",\"ok\":true,\"samples\":%u,\"median_ms\":%.5f,\"min_ms\":%.5f,\"max_ms\":%.5f}\n",
          B, p.c_str(), e.id.c_str(), N, ms[ms.size() / 2], ms.front(), ms.back());
        std::fflush(stdout);
      }
  }
  return bad ? 1 : 0;
}

} // namespace s5
