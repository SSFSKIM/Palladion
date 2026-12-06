// Emits every shader source for inspection/validation and self-checks the CPU f32 tape path.
#include "check.hpp"
#include "emit.hpp"
#include "tape_cpu.hpp"
#include "harness.hpp"
#include <cstdio>
#include <fstream>
#include <cmath>
using namespace s5;
template <class T> static void wbin(const std::string& f, const T* p, size_t n) { std::ofstream(f, std::ios::binary).write((const char*)p, n * sizeof(T)); }

// `tool_emit --check <dir>`: verify `<dir>/<Exx>.out.bin` (mode-0 output written by an external runner,
// e.g. the wgpu core-WebGPU runner) against the registered tolerance.
static int check_dir(const std::string& d) {
  int bad = 0;
  for (auto& e : make_exprs()) {
    auto s = make_samples(e);
    std::ifstream f(d + "/" + e.id + ".out.bin", std::ios::binary);
    std::vector<float> out(4 + 12 * s.size());
    if (!f.read((char*)out.data(), out.size() * 4)) { std::printf("{\"expr\":\"%s\",\"ok\":false,\"err\":\"missing output\"}\n", e.id.c_str()); bad++; continue; }
    CheckResult r = check(e, s, out.data());
    std::printf("{\"expr\":\"%s\",\"check\":%s}\n", e.id.c_str(), to_json(r).c_str());
    bad += !r.ok();
  }
  return bad ? 1 : 0;
}

int main(int argc, char** argv) {
  if (argc > 2 && std::string(argv[1]) == "--check") return check_dir(argv[2]);
  std::string dir = argc > 1 ? argv[1] : "out/shaders";
  auto exprs = make_exprs();
  int bad = 0;
  for (auto& e : exprs) {
    EmitOptions o; o.nonce = 1;
    std::ofstream(dir + "/" + e.id + ".slang") << emit_kernel(e.g, Dialect::Slang, o);
    std::ofstream(dir + "/" + e.id + ".metal") << emit_kernel(e.g, Dialect::MSL, o);
    std::ofstream(dir + "/" + e.id + ".wgsl") << emit_kernel(e.g, Dialect::WGSL, o);
    EmitOptions h = o; h.hoist_constants = true; std::vector<float> cs;
    std::ofstream(dir + "/" + e.id + ".hoist.wgsl") << emit_kernel(e.g, Dialect::WGSL, h, &cs);
    std::ofstream(dir + "/" + e.id + ".hoist.metal") << emit_kernel(e.g, Dialect::MSL, h, &cs);
    { auto w = emit_spirv(e.g, o); std::ofstream(dir + "/" + e.id + ".spv", std::ios::binary).write((const char*)w.data(), w.size() * 4); }
    { std::vector<float> cs2; auto w = emit_spirv(e.g, h, &cs2);
      if (cs2 != cs) { std::printf("%s: emit_spirv hoisted constants differ from emit_kernel\n", e.id.c_str()); bad++; }
      std::ofstream(dir + "/" + e.id + ".hoist.spv", std::ios::binary).write((const char*)w.data(), w.size() * 4); }
    Tape tp = compile_tape(e.g);
    auto s = make_samples(e);
    // Inputs for external runners (mode 0): params (48 B), samples (float2), tape words, hoisted constants.
    ParamsGPU prm{(uint32_t)s.size(), 0, 0, 0, (float)e.u0, (float)e.u1, (float)e.v0, (float)e.v1, (float)e.t,
                  e.kind == Kind::Surface ? 1.f : 0.f, 0, 0};
    wbin(dir + "/" + e.id + ".params.bin", &prm, 1);
    wbin(dir + "/" + e.id + ".samples.bin", s.data(), s.size());
    wbin(dir + "/" + e.id + ".tape.bin", tp.words.data(), tp.words.size());
    if (cs.empty()) cs.push_back(0.f);
    wbin(dir + "/" + e.id + ".consts.bin", cs.data(), cs.size());
    std::vector<float> out;
    run_tape_f32(tp, e.kind == Kind::Surface, (float)e.t, s, out);
    CheckResult r = check(e, s, out.data());
    std::printf("%s %-28s nodes=%3zu live=%3zu tape=%3d regs=%2d consts=%2zu cpu-f32-tape %s\n", e.id.c_str(), e.name.c_str(),
      e.g.nodes.size(), live_nodes(e.g).size(), tp.n_instr, tp.n_regs, cs.size(), to_json(r).c_str());
    bad += !r.ok();
    // Mutation check: the registered tolerance must reject a 3x-tolerance position offset and a 5 mrad
    // direction error on (almost) every sample.
    std::vector<float> m1 = out, m2 = out;
    for (size_t i = 0; i < s.size(); ++i) {
      float* a = &m1[4 + 12 * i]; float* b = &m2[4 + 12 * i];
      int k = e.kind == Kind::Plot ? 1 : 0;
      double W = e.kind == Kind::Plot ? e.hi[1] - e.lo[1] : e.extent;
      a[k] += (float)(3 * POS_TOL * W);
      if (e.kind == Kind::Plot) { b[4] += (float)(0.005 * (e.hi[1] - e.lo[1]) / (e.hi[0] - e.lo[0]) * std::max(1.0, std::fabs((double)b[3]))); }
      else { float px = -b[10], py = b[9], pz = 0; if (std::fabs(b[11]) > 0.9f) { px = 0; py = -b[11]; pz = b[10]; }
             float l = std::sqrt(px*px+py*py+pz*pz); b[9] += 0.005f*px/l; b[10] += 0.005f*py/l; b[11] += 0.005f*pz/l; }
    }
    CheckResult r1 = check(e, s, m1.data()), r2 = check(e, s, m2.data());
    std::printf("   mutation: +3tol position -> %d/%d rejected; 5 mrad direction -> %d/%d rejected\n", r1.fail, r1.samples, r2.fail, r2.dir_checked);
  }
  std::ofstream(dir + "/interp.slang") << interpreter_slang(32);
  return bad ? 1 : 0;
}
