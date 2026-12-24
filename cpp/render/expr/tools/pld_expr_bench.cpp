// pld-expr-bench: K8's FD16 measurements of the expression pre-pass, by S5's protocol.
//
//  * frame: GPU time of the pre-pass (evaluation and fix-up passes, by GPU timestamps) per
//    2^20 samples in grid mode (surfaces 1024 x 1024 with the index stream, plots and
//    curves 2^20 x 1), median of --reps dispatches, per expression and evaluator, without
//    the derivative stream (the frame path) and with it.
//  * edit: wall clock from a graph the process and driver have never seen (a fresh nonce
//    in every kernel) to its first dispatch completed and read back on the CPU, warm (the
//    device open and the toolchain used once), median over --edits edits per expression.
//
//   pld-expr-bench --backend metal|vulkan --out FILE.jsonl [--reps 30] [--edits 5] [--only frame|edit|scene|table] [--no-seam]
//
// --only scene: only examples/expr_surface's surface (64 x 96, one step), which `frame` runs after E01-E20 too.
//
// --only table: a sheet whose height is a sine of its place, and the same sheet with the sine read from a table, of few
// and of many samples, once and three times (2^20 samples, one step).
//
// --no-seam records with PrepassOptions::bench.no_seam (abi.h kJobOutS = kNoRegion): closed ranges left as evaluated, the
// attribution arm of K8.s's timed block. The same file builds against a pre-pass without that option (trunk's arm of
// the block), where --no-seam changes nothing.
//
// frame also times every grid surface (E01-E20 with two parameters) at 6,144 samples (64 x 96, expr_surface's size),
// without the derivative stream: rows with "samples":6144.
//
// Timing is valid only on a device with real timestamps (not KosmicKrisp), run under the
// machine's measurement lock (tools/run_bench.sh), with validation off.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"
#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/render/expr/prepass.h"

namespace pe = palladion::eval;
namespace rhi = palladion::rhi;
using namespace palladion::render::expr;

namespace {

using Clock = std::chrono::steady_clock;

double median(std::vector<double> v) {
  if (v.empty()) return 0;
  std::sort(v.begin(), v.end());
  const std::size_t n = v.size();
  return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

std::string loadavg() {
  double l[3] = {0, 0, 0};
  getloadavg(l, 3);
  char b[64];
  std::snprintf(b, sizeof b, "[%.2f,%.2f,%.2f]", l[0], l[1], l[2]);
  return b;
}

PrepassOptions options(Evaluator e) {
  PrepassOptions o;
  o.evaluator = e;
  return o;
}

const char* name(Evaluator e) { return e == Evaluator::Tape ? "tape" : "kernel"; }

std::vector<float> leaves_of(const pe::testing::ReferenceExpr& e) {
  std::size_t n = 0;
  for (const auto& node : e.graph.nodes) n += node.op == pe::ExprOp::Time || node.op == pe::ExprOp::Read;
  return std::vector<float>(n, static_cast<float>(e.time));
}

/// PrepassOptions::bench.no_seam where the pre-pass has it (K8.s); nothing on one without.
template <class O>
void set_no_seam(O& o, bool v) {
  if constexpr (requires { o.bench.no_seam; }) o.bench.no_seam = v;
}

Grid grid_of(const pe::testing::ReferenceExpr& e, std::uint32_t side) {
  Grid g;
  g.u0 = static_cast<float>(e.u0), g.u1 = static_cast<float>(e.u1);
  if (e.params == 2) {
    g.u = g.v = side;
    g.v0 = static_cast<float>(e.v0), g.v1 = static_cast<float>(e.v1);
  } else {
    g.u = side * side;
    g.v = 1;
  }
  return g;
}

struct Bench {
  rhi::Device& dev;
  std::ofstream& out;
  int reps, edits;

  /// Median GPU ms of (all three passes, evaluation, fix-up and flags, flags alone) over `reps` dispatches.
  std::array<double, 4> frame(Prepass& pp, const pe::Graph& graph, std::span<const std::uint32_t> outputs, std::uint32_t params,
                              const Grid& g, const std::vector<float>& leaves, bool derivatives, const std::string& id) {
    std::string err;
    SurfaceOptions so;
    so.derivative_stream = derivatives;
    auto s = pp.prepare(graph, outputs, params, err, so);
    if (!s) {
      std::fprintf(stderr, "%s: %s\n", id.c_str(), err.c_str());
      std::exit(1);
    }
    std::vector<double> total, eval, fix, flags;
    for (int r = -2; r < reps; ++r) {  // two warm-up dispatches
      rhi::CommandEncoder* enc = dev.beginCommands();
      const Outputs o = pp.record(*enc, *s, g, leaves);
      const rhi::SubmitSerial serial = dev.submit(enc);
      dev.wait(serial);
      std::uint64_t t[4];  // before evaluate, fix-up, flags; after
      if (!dev.readTimestamps(serial, t)) std::exit(1);
      (void)o;
      if (r < 0) continue;
      total.push_back((t[3] - t[0]) * 1e-6);
      eval.push_back((t[1] - t[0]) * 1e-6);
      fix.push_back((t[3] - t[1]) * 1e-6);  // fix-up and flags
      flags.push_back((t[3] - t[2]) * 1e-6);
    }
    return {median(total), median(eval), median(fix), median(flags)};
  }
  std::array<double, 4> frame(Prepass& pp, const pe::testing::ReferenceExpr& e, bool derivatives) {
    return frame(pp, e.graph, e.outputs, e.params, grid_of(e, 1024), leaves_of(e), derivatives, e.id);
  }

  /// Wall ms from the graph to its first dispatch read back, a kernel never seen:
  /// the total, then prepare (lowering, tape or kernel emission), record (CPU, including
  /// the kernel's creation and the surface's buffers), and submit to readback.
  /// `pp` was made with bench.nonce, so every prepare is a kernel never seen; the surface
  /// before it is gone, as in an edit loop.
  std::array<double, 4> edit(Prepass& pp_, const pe::testing::ReferenceExpr& e) {
    Prepass* pp = &pp_;
    std::string err;
    const Grid g = grid_of(e, 64);
    const auto leaves = leaves_of(e);
    rhi::Buffer* rb = dev.createBuffer({64, rhi::kBufReadback | rhi::kBufCopyDst, "bench readback"});
    const pe::Graph graph = e.graph;  // the changed graph, in memory
    auto ms = [](Clock::time_point a, Clock::time_point b) { return std::chrono::duration<double, std::milli>(b - a).count(); };
    const auto t0 = Clock::now();
    auto s = pp->prepare(graph, e.outputs, e.params, err);
    const auto t1 = Clock::now();
    rhi::CommandEncoder* enc = dev.beginCommands();
    const Outputs o = pp->record(*enc, *s, g, leaves);
    enc->copyBufferToBuffer(o.buffer, 0, rb, 0, 64);
    const auto t2 = Clock::now();
    dev.wait(dev.submit(enc));
    volatile std::uint32_t sink = static_cast<const std::uint32_t*>(dev.mapRead(rb))[0];
    (void)sink;
    const auto t3 = Clock::now();
    dev.destroy(rb);
    return {ms(t0, t3), ms(t0, t1), ms(t1, t2), ms(t2, t3)};
  }
};

}  // namespace

int main(int argc, char** argv) {
  rhi::Backend backend = rhi::Backend::Vulkan;
  std::string out_path, only;
  int reps = 30, edits = 5;
  bool no_seam = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    auto next = [&] { return i + 1 < argc ? std::string(argv[++i]) : std::string(); };
    if (a == "--backend") backend = next() == "metal" ? rhi::Backend::Metal : rhi::Backend::Vulkan;
    else if (a == "--out") out_path = next();
    else if (a == "--reps") reps = std::atoi(next().c_str());
    else if (a == "--edits") edits = std::atoi(next().c_str());
    else if (a == "--only") only = next();
    else if (a == "--no-seam") no_seam = true;
    else {
      std::fprintf(stderr, "usage: pld-expr-bench --backend metal|vulkan --out FILE [--reps N] [--edits N] [--only frame|edit|scene|table] [--no-seam]\n");
      return 2;
    }
  }
  if (out_path.empty() || reps < 1 || edits < 1) {
    std::fprintf(stderr, "--out is required; --reps and --edits are at least 1\n");
    return 2;
  }
  rhi::DeviceOptions dopt;
  dopt.validation = false;
  auto dev = rhi::createDevice(backend, dopt);
  if (!dev) {
    std::fprintf(stderr, "no device\n");
    return 1;
  }
  if (!dev->caps().timestamps) {
    std::fprintf(stderr, "this device's timestamps do not bracket work: not valid for timing\n");
    return 1;
  }
  std::ofstream out(out_path, std::ios::app);
  out << "{\"event\":\"meta\",\"backend\":\"" << rhi::backendName(backend) << "\",\"adapter\":\"" << dev->caps().adapter
      << "\",\"driver\":\"" << dev->caps().driverVersion << "\",\"no_seam\":" << (no_seam ? "true" : "false") << ",\"load_start\":" << loadavg() << "}\n";
  Bench b{*dev, out, reps, edits};
  auto exprs = pe::testing::reference_expressions();
  exprs.push_back(pe::testing::epicycles(200));

  std::map<std::string, std::vector<double>> summary;
  if (only.empty() || only == "frame") {
    for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
      PrepassOptions po = options(ev);
      po.bench.timestamps = true;
      set_no_seam(po, no_seam);
      std::string err;
      auto pp = Prepass::create(*dev, po, err);
      for (const auto& e : exprs)
        for (bool derivatives : {false, true}) {
          const auto f = b.frame(*pp, e, derivatives);
          std::ostringstream line;
          line << "{\"event\":\"frame\",\"evaluator\":\"" << name(ev) << "\",\"expr\":\"" << e.id
               << "\",\"samples\":1048576,\"surface\":" << (e.params == 2 ? "true" : "false")
               << ",\"derivative_stream\":" << (derivatives ? "true" : "false") << ",\"total_ms\":" << f[0]
               << ",\"eval_ms\":" << f[1] << ",\"fixup_ms\":" << f[2] << ",\"flags_ms\":" << f[3] << "}";
          out << line.str() << "\n";
          if (e.params == 2 && !derivatives) {  // the small-surface cell: 64 x 96
            Grid small = grid_of(e, 1024);
            small.u = 64, small.v = 96;
            const auto fs = b.frame(*pp, e.graph, e.outputs, e.params, small, leaves_of(e), false, e.id);
            out << "{\"event\":\"frame\",\"evaluator\":\"" << name(ev) << "\",\"expr\":\"" << e.id
                << "\",\"samples\":6144,\"surface\":true,\"derivative_stream\":false,\"total_ms\":" << fs[0]
                << ",\"eval_ms\":" << fs[1] << ",\"fixup_ms\":" << fs[2] << ",\"flags_ms\":" << fs[3] << "}\n";
          }
          if (e.id[0] == 'E') {
            const std::string k = std::string(name(ev)) + (derivatives ? " with derivatives" : "");
            summary[k + " frame ms"].push_back(f[0]);
            if (e.params == 2) summary[k + " fixup ms (surfaces)"].push_back(f[2]);
          }
          std::printf("%s\n", line.str().c_str());
          std::fflush(stdout);
        }
    }
  }
  if (only.empty() || only == "frame" || only == "scene") {
    // examples/expr_surface's surface (K8.s's timed block): its formula rebuilt here, at its resolution (64 x 96) and
    // its preview shutter (one step), at t = 3 s (the amplitude grown, the rings travelling).
    pe::Builder sb;
    const auto s0 = sb.param(0), a0 = sb.param(1), t = sb.time();
    const auto sr = 2.4 * s0, a = 6.283185307179586 * a0;
    const auto x = sr * pe::cos(a), y = sr * pe::sin(a), r2 = x * x + y * y;
    const auto z = 0.75 * pe::min(t / 2.0, sb.constant(1.0)) * pe::exp(-r2 / 4.0) * pe::cos(3.0 * pe::sqrt(r2 + 0.25) - 2.4 * t);
    const std::uint32_t outs[3] = {x.id, y.id, z.id};
    const Grid g{64, 96, 0, 1, 0, 1};
    const std::vector<float> leaves = {3.0f};
    for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
      PrepassOptions po = options(ev);
      po.bench.timestamps = true;
      set_no_seam(po, no_seam);
      std::string err;
      auto pp = Prepass::create(*dev, po, err);
      const auto f = b.frame(*pp, sb.graph, outs, 2, g, leaves, false, "expr_surface");
      std::ostringstream line;
      line << "{\"event\":\"frame\",\"evaluator\":\"" << name(ev) << "\",\"expr\":\"expr_surface\",\"samples\":6144,\"surface\":true"
           << ",\"derivative_stream\":false,\"total_ms\":" << f[0] << ",\"eval_ms\":" << f[1] << ",\"fixup_ms\":" << f[2]
           << ",\"flags_ms\":" << f[3] << "}";
      out << line.str() << "\n";
      std::printf("%s\n", line.str().c_str());
      std::fflush(stdout);
    }
  }
  if (only == "table") {
    const auto sine = [](std::uint32_t count) {
      auto t = std::make_shared<pe::SampledTable>();
      t->domain_min = -4, t->domain_max = 4;
      for (std::uint32_t k = 0; k < count; ++k) t->values.push_back(0.2 * std::sin(-4 + 8.0 * k / (count - 1)));
      return t;
    };
    struct Sheet {
      const char* id;
      std::uint32_t samples, reads;  // no samples: the sine itself
    };
    for (const Sheet& sheet : {Sheet{"sine", 0, 1}, {"table of 400", 400, 1}, {"table of 100000", 100000, 1}, {"3 sines", 0, 3},
                               {"table of 400, 3 times", 400, 3}, {"table of 100000, 3 times", 100000, 3}}) {
      pe::Builder tb;
      const auto u = tb.param(0), v = tb.param(1);
      const auto table = sheet.samples ? sine(sheet.samples) : nullptr;
      const auto height = [&](pe::E at) { return table ? tb.sampled(table, 0, at) : 0.2 * pe::sin(at); };
      pe::E z = height(3.0 * u + v);
      if (sheet.reads == 3) z = z + height(2.0 * v - u) + height(u * v * 3.0);
      const std::uint32_t outs[3] = {u.id, v.id, z.id};
      for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
        PrepassOptions po = options(ev);
        po.bench.timestamps = true;
        std::string err;
        auto pp = Prepass::create(*dev, po, err);
        const auto f = b.frame(*pp, tb.graph, outs, 2, Grid{1024, 1024, -1, 1, -1, 1}, {}, false, sheet.id);
        std::ostringstream line;
        line << "{\"event\":\"frame\",\"evaluator\":\"" << name(ev) << "\",\"expr\":\"" << sheet.id
             << "\",\"samples\":1048576,\"total_ms\":" << f[0] << ",\"eval_ms\":" << f[1] << "}";
        out << line.str() << "\n";
        std::printf("%s\n", line.str().c_str());
        std::fflush(stdout);
      }
    }
  }
  if (only.empty() || only == "edit") {
    const std::uint32_t nonce = 0x5eed0000u ^ static_cast<std::uint32_t>(Clock::now().time_since_epoch().count());
    for (Evaluator ev : {Evaluator::Tape, Evaluator::Kernel}) {
      PrepassOptions po = options(ev);
      po.bench.nonce = nonce;
      std::string err;
      auto pp = Prepass::create(*dev, po, err);
      if (!pp) return 1;
      b.edit(*pp, exprs[0]);  // warm: the toolchain used once
      for (const auto& e : exprs) {
        std::vector<double> ms, prep, rec, wait;
        for (int r = 0; r < edits; ++r) {
          const auto t = b.edit(*pp, e);
          ms.push_back(t[0]), prep.push_back(t[1]), rec.push_back(t[2]), wait.push_back(t[3]);
        }
        const double m = median(ms);
        std::ostringstream line;
        line << "{\"event\":\"edit\",\"evaluator\":\"" << name(ev) << "\",\"expr\":\"" << e.id << "\",\"edits\":" << edits
             << ",\"median_ms\":" << m << ",\"min_ms\":" << *std::min_element(ms.begin(), ms.end())
             << ",\"max_ms\":" << *std::max_element(ms.begin(), ms.end()) << ",\"prepare_ms\":" << median(prep)
             << ",\"record_ms\":" << median(rec) << ",\"submit_to_readback_ms\":" << median(wait) << "}";
        out << line.str() << "\n";
        if (e.id[0] == 'E') summary[std::string(name(ev)) + " edit ms"].push_back(m);
        std::printf("%s\n", line.str().c_str());
        std::fflush(stdout);
      }
    }
  }
  std::ostringstream s;
  s << "{\"event\":\"summary\",\"load_end\":" << loadavg();
  for (const auto& [k, v] : summary) s << ",\"" << k << " (median over E01-E20)\":" << median(v);
  s << "}";
  out << s.str() << "\n";
  std::printf("%s\n", s.str().c_str());
  return dev->errorCount() == 0 ? 0 : 1;
}
