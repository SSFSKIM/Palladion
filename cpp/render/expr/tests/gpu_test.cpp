// K8's GPU tests, one process per backend under the backend's validation, zero backend
// errors required (FD2):
//  * both evaluators within S5's registered tolerance on its 20 expressions, on every
//    operation of the table, and on a 200-term epicycle curve written as a loop;
//  * the pre-pass's streams drawn as given, derived synchronisation bit-identical to
//    oracle mode, with frames in flight and a job with nothing to do;
//  * the flagged fallbacks: no non-finite value in any output, a pole's normal, a cone
//    point, a region outside the function's domain whose triangles draw nothing;
//  * a kernel-preset recording waits for its kernel and never runs the interpreter; a
//    constant-only edit compiles nothing; a KernelGeometry with two shutter steps;
//  * the seam (K8.s): a range that closes holds equal position bits on both sides at every step,
//    a crease keeps both normals, and open ranges, collapsed ranges and abi.h's limits are left as they are.
//
//   pld_render_expr_gpu_test --backend metal|vulkan [--out DIR] [gtest flags]
//
// Without a device the tests skip, unless PALLADION_REQUIRE_GPU=1. Results (JSON lines)
// go to DIR/<backend>/.
#include <gtest/gtest.h>

#include <bit>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <thread>

#include "check.h"
#include "palladion/eval/expr_ops.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/render/expr/abi.h"
#include "palladion/render/expr/prepass.h"
#include "palladion/rhi/shader.h"
#include "palladion/shaders/pld_render_expr_test_shaders.h"

namespace pe = palladion::eval;
namespace rhi = palladion::rhi;
namespace ct = palladion::render::expr::testing;
using namespace palladion::render::expr;
namespace kabi = palladion::render::expr::abi;

namespace {

struct Env {
  rhi::Backend backend = rhi::Backend::Vulkan;
  bool validation = true, require = false;
  std::string out;
  std::unique_ptr<rhi::Device> dev;
};
Env& env() {
  static Env e;
  return e;
}

void log_line(const std::string& file, const std::string& line) {
  if (env().out.empty()) return;
  const std::string dir = env().out + "/" + rhi::backendName(env().backend);
  std::filesystem::create_directories(dir);
  std::ofstream(dir + "/" + file, std::ios::app) << line << "\n";
}

PrepassOptions options(Evaluator e) {
  PrepassOptions o;
  o.evaluator = e;
  return o;
}

const char* name(Evaluator e) { return e == Evaluator::Tape ? "tape" : "kernel"; }

std::unique_ptr<rhi::Device> make_device(rhi::SyncMode sync) {
  rhi::DeviceOptions o;
  o.validation = env().validation;
  o.sync = sync;
  return rhi::createDevice(env().backend, o);
}

class Gpu : public ::testing::Test {
 protected:
  void SetUp() override {
    dev_ = env().dev.get();
    if (!dev_) {
      if (env().require) FAIL() << "no " << rhi::backendName(env().backend) << " device, and PALLADION_REQUIRE_GPU=1";
      GTEST_SKIP() << "no device";
    }
    errors_ = dev_->errorCount();
  }
  void TearDown() override {
    if (dev_) EXPECT_EQ(dev_->errorCount(), errors_) << "backend errors in this test";
  }
  rhi::Device& dev() { return *dev_; }

 private:
  rhi::Device* dev_ = nullptr;
  std::uint32_t errors_ = 0;
};

/// The words of a recording's output buffer, read back.
std::vector<std::uint32_t> read_back(rhi::Device& dev, rhi::CommandEncoder* enc, const Outputs& o) {
  rhi::Buffer* rb = dev.createBuffer({o.bytes(), rhi::kBufReadback | rhi::kBufCopyDst, "expr readback"});
  enc->copyBufferToBuffer(o.buffer, 0, rb, 0, o.bytes());
  dev.wait(dev.submit(enc));
  std::vector<std::uint32_t> w(o.bytes() / 4);
  std::memcpy(w.data(), dev.mapRead(rb), o.bytes());
  dev.destroy(rb);
  return w;
}

float f(std::uint32_t w) { return std::bit_cast<float>(w); }

/// Evaluates `e` at its points on the GPU and judges it.
ct::CheckResult run_check(rhi::Device& dev, Prepass& pp, const pe::testing::ReferenceExpr& e,
                          const std::vector<std::array<double, 2>>& pts) {
  std::string err;
  SurfaceOptions so;
  so.derivative_stream = true;  // the judge reads dP/du and dP/dv
  auto s = pp.prepare(e.graph, e.outputs, e.params, err, so);
  if (!s) {
    ct::CheckResult r;
    r.fail = 1;
    r.first_fail = "prepare: " + err;
    return r;
  }
  std::vector<float> uv;
  for (const auto& p : pts) uv.insert(uv.end(), {static_cast<float>(p[0]), static_cast<float>(p[1])});
  std::vector<float> leaves;
  // The reference expressions' leaves are their Time nodes.
  std::uint32_t times = 0;
  for (const auto& n : e.graph.nodes) times += n.op == pe::ExprOp::Time || n.op == pe::ExprOp::Read;
  leaves.assign(times, static_cast<float>(e.time));
  rhi::CommandEncoder* enc = dev.beginCommands();
  const Outputs o = pp.record_points(*enc, *s, uv, leaves, e.kind == pe::testing::Kind::Surface);
  const auto w = read_back(dev, enc, o);
  std::vector<ct::GpuSample> g;
  const std::size_t a = o.draw_offset(0) / 4, b = o.derivative_offset(0) / 4, fl = o.flags_offset(0) / 4;
  for (std::size_t i = 0; i < pts.size(); ++i) {
    float A[6], B[6];
    for (int k = 0; k < 6; ++k) A[k] = f(w[a + 6 * i + k]), B[k] = f(w[b + 6 * i + k]);
    g.push_back(ct::GpuSample::from_output(A, B, w[fl + i]));
  }
  return ct::check(e, pts, g);
}

class Evaluators : public Gpu, public ::testing::WithParamInterface<Evaluator> {};

TEST_P(Evaluators, S5ReferenceExpressionsWithinTolerance) {
  std::string err;
  auto pp = Prepass::create(dev(), options(GetParam()), err);
  ASSERT_TRUE(pp) << err;
  for (const auto& e : pe::testing::reference_expressions()) {
    const auto r = run_check(dev(), *pp, e, pe::testing::sample_points(e));
    EXPECT_TRUE(r.ok()) << name(GetParam()) << " " << e.id << " " << e.name << ": " << r.json();
    log_line("correctness.jsonl", std::string("{\"evaluator\":\"") + name(GetParam()) + "\",\"expr\":\"" + e.id +
                                      "\",\"result\":" + r.json() + "}");
  }
}

TEST_P(Evaluators, Epicycle200TermsAsALoop) {
  std::string err;
  auto pp = Prepass::create(dev(), options(GetParam()), err);
  ASSERT_TRUE(pp) << err;
  const auto e = pe::testing::epicycles(200);
  const auto r = run_check(dev(), *pp, e, pe::testing::sample_points(e));
  EXPECT_TRUE(r.ok()) << r.json();
  log_line("correctness.jsonl",
           std::string("{\"evaluator\":\"") + name(GetParam()) + "\",\"expr\":\"epicycle-200\",\"result\":" + r.json() + "}");
}

/// One plot per operation of the table (FD4), each where the op is defined and does
/// something, judged like the 20.
struct OpCase {
  std::string id;
  double u0, u1;
  std::function<pe::E(pe::Builder&, pe::E)> f;
};

std::vector<OpCase> op_cases() {
  using pe::E;
  auto un = [](pe::ExprOp op, double u0, double u1) {
    return OpCase{std::string(pe::op_row(op).name), u0, u1, [op](pe::Builder& b, E x) { return b.op(op, x); }};
  };
  std::vector<OpCase> c = {
      {"Add", -2, 2, [](pe::Builder&, E x) { return x + pe::sin(x); }},
      {"Sub", -2, 2, [](pe::Builder&, E x) { return x - pe::cos(x); }},
      {"Mul", -2, 2, [](pe::Builder&, E x) { return x * pe::sin(3.0 * x); }},
      {"Div", 0.2, 3, [](pe::Builder&, E x) { return pe::sin(x) / x; }},
      {"Neg", -2, 2, [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Neg, x * x); }},
      {"Pow", 0.1, 3, [](pe::Builder&, E x) { return pe::pow(x, 2.5 - x); }},
      {"Pow-negative-base-odd", 0, 3, [](pe::Builder& b, E x) { return pe::pow(x - 1.5, b.constant(3)); }},
      {"Pow-negative-base-even", 0, 3, [](pe::Builder& b, E x) { return pe::pow(x - 1.5, b.constant(2)); }},
      un(pe::ExprOp::Sin, -6, 6),
      un(pe::ExprOp::Cos, -6, 6),
      un(pe::ExprOp::Tan, -1.4, 1.4),
      un(pe::ExprOp::Asin, -0.98, 0.98),
      un(pe::ExprOp::Acos, -0.98, 0.98),
      un(pe::ExprOp::Atan, -4, 4),
      {"Atan2", -1, 1, [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Atan2, pe::sin(3.0 * x), pe::cos(3.0 * x) + 0.5); }},
      un(pe::ExprOp::Sinh, -3, 3),
      un(pe::ExprOp::Cosh, -3, 3),
      un(pe::ExprOp::Tanh, -3, 3),
      un(pe::ExprOp::Exp, -3, 3),
      un(pe::ExprOp::Log, 0.05, 4),
      un(pe::ExprOp::Sqrt, 0.05, 4),
      {"Abs", -1, 1, [](pe::Builder&, E x) { return pe::abs(x - 0.2) + 0.5 * x; }},
      {"Floor", -1, 1, [](pe::Builder&, E x) { return pe::floor(3.0 * x) + x; }},
      {"Ceil", -1, 1, [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Ceil, 3.0 * x) + x; }},
      {"Mod", -2, 2, [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Mod, 3.0 * x, b.constant(0.7)) + 0.2 * x; }},
      {"Mod-negative-divisor", -2, 2,
       [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Mod, 2.0 * x + 0.1, b.constant(-0.45)); }},
      {"Mod-varying-divisor", -1, 1,
       [](pe::Builder& b, E x) { return b.op(pe::ExprOp::Mod, x + 2.0, 0.6 + 0.3 * pe::sin(2.0 * x)); }},
      {"Random", -1, 1,
       [](pe::Builder& b, E x) {
         const E n[3] = {pe::floor(6.0 * x + 0.25), b.constant(-3), b.constant(5e9)};
         return b.random(7, {n, 1}) + b.random(0xDEADBEEF, {n, 3}) * x;
       }},
      {"Min", -1, 1, [](pe::Builder&, E x) { return pe::min(x, 0.3 - x * x); }},
      {"Max", -2, 2, [](pe::Builder&, E x) { return pe::max(pe::sin(3.0 * x), pe::cos(2.0 * x)); }},
      {"Lt", -1, 1, [](pe::Builder&, E x) { return pe::select(pe::lt(x, x * x - 0.2), pe::sin(x), pe::cos(x)); }},
      {"Le", -1, 1, [](pe::Builder& b, E x) { return pe::select(b.op(pe::ExprOp::Le, x, b.constant(0.25)), x * x, -x); }},
      {"Eq", -1, 1, [](pe::Builder& b, E x) { return pe::select(pe::eq(pe::floor(4.0 * x), b.constant(1)), x, -x); }},
      {"Not", -1, 1, [](pe::Builder& b, E x) { return pe::select(b.op(pe::ExprOp::Not, pe::lt(x, b.constant(0.3))), x, x * x); }},
      {"And", -1, 1,
       [](pe::Builder& b, E x) {
         return pe::select(b.op(pe::ExprOp::And, pe::lt(x, b.constant(0.5)), pe::lt(b.constant(-0.5), x)), x * x, x);
       }},
      {"Or", -1, 1,
       [](pe::Builder& b, E x) {
         return pe::select(b.op(pe::ExprOp::Or, pe::lt(x, b.constant(-0.5)), pe::lt(b.constant(0.5), x)), x * x, x);
       }},
      {"Select", -1, 1, [](pe::Builder& b, E x) { return pe::select(pe::lt(x, b.constant(0)), pe::exp(x), 1.0 + x); }},
      // A read of another node (C3 AD6), a leaf supplied per step like time; every
      // leaf of a case holds the case's time.
      {"Read", -1, 1, [](pe::Builder& b, E x) { return x * b.read(0) + pe::sin(b.read(1) * x); }},
      {"Loop", -1, 1,
       [](pe::Builder& b, E x) {
         return b.loop(6, {b.constant(0), x}, [&](E k, std::span<const E> s) {
           return std::vector<E>{s[0] + s[1] * (k + 1.0), s[1] * x};
         })[0];
       }},
      {"Curve", 0.125, 5.875,
       [](pe::Builder& b, E x) {
         auto t = std::make_shared<pe::SampledTable>();
         t->domain_max = 6, t->values = {0, 0, 1, 1, 2, 2, -1}, t->between = palladion::schema::SamplesBetween::Curve;
         return b.sampled(t, 0, x);
       }},
      {"Nearest", 0.125, 2.875,
       [](pe::Builder& b, E x) {
         auto t = std::make_shared<pe::SampledTable>();
         t->domain_max = 3, t->values = {0, 1, 0, -1}, t->between = palladion::schema::SamplesBetween::Nearest;
         return b.sampled(t, 0, x);
       }},
      // Finely sampled, so that the smooth slope that the GPU gives is its segment's within the tolerance.
      {"Sampled", -2.5, 2.5,
       [](pe::Builder& b, E x) {
         auto t = std::make_shared<pe::SampledTable>();
         t->domain_min = -2, t->domain_max = 2, t->dims = 2;
         for (int k = 0; k <= 4000; ++k) t->values.insert(t->values.end(), {0.0, std::sin(-2 + k / 1000.0)});
         return b.sampled(t, 0, x, 1);
       }},
  };
  return c;
}

pe::testing::ReferenceExpr op_expr(const OpCase& c) {
  pe::testing::ReferenceExpr e;
  e.id = c.id;
  e.name = c.id;
  e.kind = pe::testing::Kind::Plot;
  e.u0 = c.u0, e.u1 = c.u1;
  pe::Builder b;
  const auto x = b.param(0);
  const auto y = c.f(b, x);
  e.outputs = {x.id, y.id, b.constant(0).id};
  e.graph = std::move(b.graph);
  // The window: the function's range over the samples.
  std::string err;
  const auto prog = pe::Program::compile(e.graph, e.outputs, 1, err);
  double lo = INFINITY, hi = -INFINITY;
  for (const auto& p : pe::testing::grid_points(e)) {
    double out[3];
    const double reads[2] = {e.time, e.time};
    prog->evaluate(pe::Point{e.time, std::span<const double>(&p[0], 1), reads}, out);
    if (std::isfinite(out[1])) lo = std::min(lo, out[1]), hi = std::max(hi, out[1]);
  }
  const double pad = std::max(1e-3, 0.05 * (hi - lo));
  e.lo = {c.u0, lo - pad, -1};
  e.hi = {c.u1, hi + pad, 1};
  return e;
}

TEST_P(Evaluators, EveryOperationWithinTolerance) {
  std::string err;
  auto pp = Prepass::create(dev(), options(GetParam()), err);
  ASSERT_TRUE(pp) << err;
  std::map<pe::ExprOp, bool> covered;
  for (const OpCase& c : op_cases()) {
    const auto e = op_expr(c);
    for (const auto& n : e.graph.nodes) covered[n.op] = true;
    const auto r = run_check(dev(), *pp, e, pe::testing::grid_points(e));
    EXPECT_TRUE(r.ok()) << name(GetParam()) << " " << c.id << ": " << r.json();
    if (c.id == "Curve" || c.id == "Nearest") {
      EXPECT_EQ(r.pos_checked, r.samples) << r.json();
      EXPECT_EQ(r.dir_checked, r.samples) << r.json();
      EXPECT_EQ(r.unbounded, 0) << r.json();
    }
    log_line("operations.jsonl",
             std::string("{\"evaluator\":\"") + name(GetParam()) + "\",\"op\":\"" + c.id + "\",\"result\":" + r.json() + "}");
  }
  for (const pe::OpRow& row : pe::op_table())
    if (row.op != pe::ExprOp::Time && !(row.flags & (pe::kOfRow | pe::kOfGrid | pe::kOfKernel)) && row.op != pe::ExprOp::ScaleColor)
      EXPECT_TRUE(covered[row.op]) << "no GPU case uses " << row.name;
}

INSTANTIATE_TEST_SUITE_P(Both, Evaluators, ::testing::Values(Evaluator::Tape, Evaluator::Kernel),
                         [](const auto& i) { return std::string(name(i.param)); });

// ------------------------------------------------------------------ surfaces drawn from the streams

constexpr double kPi = 3.14159265358979323846;

struct SurfaceDef {
  pe::Graph graph;
  std::array<std::uint32_t, 3> out{};
  Grid grid;
  bool derivatives = false;  // SurfaceOptions::derivative_stream (the frame path asks for none)
};

/// r (sin v cos u, sin v sin u, cos v), r moving with time: a pole at v = 0, where
/// dP/du is exactly zero. (At the f32 value of pi, sin v is -8.7e-8, not zero: the
/// grid's last row lies just past the other pole, where the derivative normal is
/// finite and, faithfully, flipped.)
SurfaceDef sphere() {
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1);
  const auto r = 1.0 + 0.1 * pe::sin(b.time());
  SurfaceDef s{{}, {(r * pe::sin(v) * pe::cos(u)).id, (r * pe::sin(v) * pe::sin(u)).id, (r * pe::cos(v)).id}, {33, 17, 0, float(2 * kPi), 0, float(kPi)}};
  s.graph = std::move(b.graph);
  return s;
}
/// S5's ripple sin(3r - 2t) / (1 + r); the grid hits its cone point, the origin, where
/// K1's rule (a zero tangent stays zero) gives sqrt's derivative 0, so the normal is +z, unflagged.
SurfaceDef ripple() {
  pe::Builder b;
  const auto x = b.param(0), y = b.param(1);
  const auto r = pe::sqrt(x * x + y * y);
  SurfaceDef s{{}, {x.id, y.id, (pe::sin(3.0 * r - 2.0 * b.time()) / (1.0 + r)).id}, {21, 21, -1, 1, -1, 1}};
  s.graph = std::move(b.graph);
  return s;
}
/// A hemisphere sqrt(1 - x^2 - y^2) over [-1.2, 1.2]^2: NaN outside the unit disk.
SurfaceDef hemisphere() {
  pe::Builder b;
  const auto x = b.param(0), y = b.param(1);
  SurfaceDef s{{}, {x.id, y.id, pe::sqrt(1.0 - x * x - y * y + 0.0 * b.time()).id}, {25, 25, -1.2f, 1.2f, -1.2f, 1.2f}};
  s.graph = std::move(b.graph);
  return s;
}

/// (x, y, sqrt x) over [0, 1]^2: dP/dx is infinite along x = 0.
SurfaceDef sqrt_edge() {
  pe::Builder b;
  const auto x = b.param(0), y = b.param(1);
  SurfaceDef s{{}, {x.id, y.id, (pe::sqrt(x) + 0.0 * b.time()).id}, {9, 9, 0, 1, 0, 1}};
  s.graph = std::move(b.graph);
  return s;
}

constexpr std::uint32_t kImage = 256;

struct Frame {
  std::vector<std::uint32_t> words;  // the pre-pass's output buffer
  std::vector<std::uint8_t> pixels;  // the draw
  std::uint32_t cells = 0;
  std::size_t F = 0, I = 0;  // word offsets of the flags and the index stream (step 0)
};

/// Records, for each surface: the pre-pass (encoder 1), a draw of its streams as given
/// (encoder 2), and the readback (encoder 3); `frames` such frames in flight before
/// anything is waited for.
std::vector<Frame> render(rhi::Device& dev, Evaluator ev, const std::vector<SurfaceDef>& defs, int frames) {
  std::string err;
  auto pp = Prepass::create(dev, options(ev), err);
  EXPECT_TRUE(pp) << err;
  if (!pp) return {};
  namespace ts = palladion::render::expr::test_shaders;
  rhi::ShaderModule* m = rhi::createShaderModule(dev, ts::expr_draw());
  const rhi::VertexAttribute attrs[] = {{0, rhi::VertexFormat::Float3, 0}, {1, rhi::VertexFormat::Float3, 12}};
  const rhi::VertexBufferLayout vbl{kabi::kDrawStride, rhi::StepMode::Vertex, attrs};
  rhi::ColorTargetState ct;
  ct.format = rhi::Format::RGBA8Unorm;
  rhi::RenderPipelineDesc rpd;
  rpd.vertex = {m, "vsDraw"};
  rpd.fragment = {m, "fsDraw"};
  rpd.vertexBuffers = std::span(&vbl, 1);
  rpd.colorTargets = std::span(&ct, 1);
  rpd.label = "expr draw";
  rhi::RenderPipeline* rp = dev.createRenderPipeline(rpd);
  EXPECT_TRUE(rp);
  std::vector<std::shared_ptr<Surface>> surfaces;
  for (const SurfaceDef& d : defs) {
    SurfaceOptions so;
    so.derivative_stream = d.derivatives;
    surfaces.push_back(pp->prepare(d.graph, d.out, 2, err, so));
    EXPECT_TRUE(surfaces.back()) << err;
  }
  struct Pending {
    rhi::Buffer *words, *pixels;
    std::uint64_t bytes;
    std::uint32_t cells;
    rhi::Texture* target;
    std::size_t F, I;
  };
  std::vector<Pending> pending;
  rhi::SubmitSerial last = 0;
  for (int fr = 0; fr < frames; ++fr)
    for (std::size_t i = 0; i < defs.size(); ++i) {
      const float t = 0.25f * static_cast<float>(fr);
      rhi::CommandEncoder* e1 = dev.beginCommands();
      const Outputs o = pp->record(*e1, *surfaces[i], defs[i].grid, std::span(&t, 1));
      dev.submit(e1);
      rhi::Texture* target = dev.createTexture({rhi::Format::RGBA8Unorm, kImage, kImage, 1,
                                                rhi::kTexRenderAttachment | rhi::kTexCopySrc, "expr target"});
      rhi::CommandEncoder* e2 = dev.beginCommands();
      rhi::ColorAttachment ca;
      ca.texture = target;
      ca.clear[3] = 1.0;
      rhi::Buffer* vb[] = {o.buffer};
      rhi::RenderPassDesc rd;
      rd.color = std::span(&ca, 1);
      if (o.cells) rd.vertexBuffers = vb, rd.indexBuffers = vb;
      rd.label = "expr draw";
      rhi::RenderPass* pass = e2->beginRenderPass(rd);
      if (o.cells) {
        pass->setPipeline(rp);
        pass->setVertexBuffer(0, o.buffer, o.draw_offset(0));
        pass->setIndexBuffer(o.buffer, rhi::IndexType::Uint32, o.index_offset(0));
        pass->drawIndexed(o.cells * kabi::kCellIndices);
      }
      pass->end();
      dev.submit(e2);
      rhi::CommandEncoder* e3 = dev.beginCommands();
      const std::uint64_t bytes = std::max<std::uint64_t>(o.bytes(), 4);
      rhi::Buffer* wb = dev.createBuffer({bytes, rhi::kBufReadback | rhi::kBufCopyDst, "expr words"});
      rhi::Buffer* pb = dev.createBuffer({kImage * kImage * 4, rhi::kBufReadback | rhi::kBufCopyDst, "expr pixels"});
      if (o.bytes()) e3->copyBufferToBuffer(o.buffer, 0, wb, 0, o.bytes());
      e3->copyTextureToBuffer(target, pb, 0, kImage * 4);
      last = dev.submit(e3);
      pending.push_back({wb, pb, o.bytes(), o.cells, target, o.flags_offset(0) / 4, o.index_offset(0) / 4});
    }
  dev.wait(last);
  std::vector<Frame> out;
  for (const Pending& p : pending) {
    Frame f;
    f.cells = p.cells;
    f.F = p.F;
    f.I = p.I;
    f.words.resize(p.bytes / 4);
    if (p.bytes) std::memcpy(f.words.data(), dev.mapRead(p.words), p.bytes);
    const auto* px = static_cast<const std::uint8_t*>(dev.mapRead(p.pixels));
    f.pixels.assign(px, px + kImage * kImage * 4);
    dev.destroy(p.words);
    dev.destroy(p.pixels);
    dev.destroy(p.target);
    out.push_back(std::move(f));
  }
  dev.destroy(rp);
  dev.destroy(m);
  return out;
}

class Streams : public Gpu, public ::testing::WithParamInterface<Evaluator> {};

/// FD7's identity rule for the pre-pass: a surface drawn from the pre-pass's buffers
/// under derived synchronisation is bit-identical to oracle mode, with three frames in
/// flight, a job with nothing to do between them, and both readers in later encoders.
TEST_P(Streams, DerivedSynchronisationMatchesOracle) {
  SurfaceDef empty = sphere();
  empty.grid.u = 0;  // count 0: no pass is recorded
  std::vector<SurfaceDef> defs = {sphere(), empty, ripple(), hemisphere()};
  defs[2].derivatives = true;  // one surface with the derivative stream
  auto oracle = make_device(rhi::SyncMode::Oracle);
  auto derived = make_device(rhi::SyncMode::Derived);
  ASSERT_TRUE(oracle && derived);
  const auto a = render(*oracle, GetParam(), defs, 3);  // oracle mode: one frame in flight
  const auto b = render(*derived, GetParam(), defs, 3);
  ASSERT_EQ(a.size(), 3 * defs.size());
  ASSERT_EQ(b.size(), 3 * defs.size());
  for (std::size_t i = 0; i < a.size(); ++i) {
    EXPECT_EQ(a[i].words, b[i].words) << "frame " << i / defs.size() << " surface " << i % defs.size() << ": the buffer";
    EXPECT_EQ(a[i].pixels, b[i].pixels) << "frame " << i / defs.size() << " surface " << i % defs.size() << ": the draw";
  }
  // The frames differ (time moves), so stale data would show.
  EXPECT_NE(b[0].words, b[defs.size()].words);
  EXPECT_EQ(oracle->errorCount(), 0u);
  EXPECT_EQ(derived->errorCount(), 0u);
}

/// No non-finite value in any output; every substitution flagged; fallback normals
/// follow the winding; triangles with a flagged vertex draw nothing.
TEST_P(Streams, FlaggedFallbacks) {
  std::vector<SurfaceDef> defs = {sphere(), ripple(), hemisphere(), sqrt_edge()};
  defs[1].derivatives = defs[3].derivatives = true;  // both forms of the output
  const auto fr = render(dev(), GetParam(), defs, 1);
  ASSERT_EQ(fr.size(), defs.size());
  std::map<std::string, int> counts;
  for (std::size_t s = 0; s < defs.size(); ++s) {
    const Grid& g = defs[s].grid;
    const std::uint32_t count = g.u * g.v, cells = (g.u - 1) * (g.v - 1);
    const auto& w = fr[s].words;
    const std::size_t F = fr[s].F, I = fr[s].I;
    ASSERT_EQ(F, (defs[s].derivatives ? 2u : 1u) * count * 6);
    for (std::size_t k = 0; k < F; ++k) ASSERT_TRUE(std::isfinite(f(w[k]))) << "surface " << s << " word " << k;
    auto flag = [&](std::uint32_t i) { return w[F + i]; };
    for (std::uint32_t c = 0; c < cells; ++c) {
      const std::uint32_t x = c % (g.u - 1), y = c / (g.u - 1), i00 = y * g.u + x;
      const std::uint32_t tri[2][3] = {{i00, i00 + 1, i00 + g.u + 1}, {i00, i00 + g.u + 1, i00 + g.u}};
      for (int t = 0; t < 2; ++t) {
        const bool drop = (flag(tri[t][0]) | flag(tri[t][1]) | flag(tri[t][2])) & kabi::kFlagPosition;
        for (int k = 0; k < 3; ++k)
          EXPECT_EQ(w[I + 6 * c + 3 * t + k], drop ? i00 : tri[t][k]) << "surface " << s << " cell " << c;
      }
    }
    for (std::uint32_t i = 0; i < count; ++i) {
      const std::uint32_t fl = flag(i);
      for (std::uint32_t bit : {kabi::kFlagNormalFallback, kabi::kFlagDerivative, kabi::kFlagPosition, kabi::kFlagNormalUndetermined})
        if (fl & bit) counts[std::to_string(s) + ":" + std::to_string(bit)]++;
      const float n[3] = {f(w[6 * i + 3]), f(w[6 * i + 4]), f(w[6 * i + 5])};
      const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      if (fl & kabi::kFlagNormalUndetermined) EXPECT_EQ(len, 0.0f);
      else EXPECT_NEAR(len, 1.0f, 1e-5) << "surface " << s << " sample " << i;
    }
    const std::string sum = "surface " + std::to_string(s) + " flags: fallback " +
                            std::to_string(counts[std::to_string(s) + ":1"]) + ", derivative " +
                            std::to_string(counts[std::to_string(s) + ":2"]) + ", position " +
                            std::to_string(counts[std::to_string(s) + ":4"]) + ", undetermined " +
                            std::to_string(counts[std::to_string(s) + ":8"]);
    log_line("fallbacks.txt", std::string(name(GetParam())) + " " + sum);
  }
  // The sphere: the whole pole row falls back, to the pole's axis, the way its neighbours face.
  {
    const auto& w = fr[0].words;
    const Grid& g = defs[0].grid;
    // The far row falls back too where the GPU's sin(f32 pi) rounds to zero.
    EXPECT_TRUE(counts["0:1"] == static_cast<int>(g.u) || counts["0:1"] == static_cast<int>(2 * g.u)) << counts["0:1"];
    for (std::uint32_t x = 0; x < g.u; ++x) {
      const std::uint32_t i = x, j = g.u + x;
      EXPECT_EQ(w[fr[0].F + i], kabi::kFlagNormalFallback) << "pole sample " << x;
      const float nz = f(w[6 * i + 5]);
      EXPECT_GT(std::fabs(nz), 0.99f) << "pole sample " << x;
      EXPECT_GT(nz * f(w[6 * j + 5]), 0.0f) << "pole sample " << x << ": against its neighbours' winding";
    }
  }
  // The ripple: its cone point (the centre sample) is unflagged with normal +z; nothing is flagged.
  {
    const auto& w = fr[1].words;
    const std::size_t c = 10 * 21 + 10, F = fr[1].F;
    EXPECT_EQ(w[F + c], 0u);
    EXPECT_EQ(f(w[6 * c + 5]), 1.0f);
    EXPECT_EQ(counts["1:1"] + counts["1:2"] + counts["1:4"] + counts["1:8"], 0);
  }
  // sqrt's edge: the x = 0 column's derivative is not finite; its normals fall back to
  // the ring's, which faces -x as the surface turns vertical there.
  {
    const auto& w = fr[3].words;
    const Grid& g = defs[3].grid;
    const std::size_t F = fr[3].F;
    EXPECT_EQ(counts["3:2"], static_cast<int>(g.v));
    for (std::uint32_t y = 0; y < g.v; ++y) {
      const std::uint32_t i = y * g.u;
      EXPECT_EQ(w[F + i], kabi::kFlagDerivative | kabi::kFlagNormalFallback) << "row " << y;
      EXPECT_LT(f(w[6 * i + 3]), -0.5f) << "row " << y;
      EXPECT_EQ(w[F + i + 1], 0u) << "row " << y;
    }
  }
  // The hemisphere: samples outside the disk are flagged and their triangles draw
  // nothing; the image's corners, outside the disk, keep the clear colour.
  EXPECT_GT(counts["2:4"], 100);
  for (std::uint32_t y : {2u, kImage - 3})
    for (std::uint32_t x : {2u, kImage - 3}) {
      const std::uint8_t* p = &fr[2].pixels[4 * (y * kImage + x)];
      EXPECT_EQ(p[0] | p[1] | p[2], 0) << "a fragment at (" << x << ", " << y << ")";
    }
}

INSTANTIATE_TEST_SUITE_P(Both, Streams, ::testing::Values(Evaluator::Tape, Evaluator::Kernel),
                         [](const auto& i) { return std::string(name(i.param)); });

// ------------------------------------------------------------------ the kernel preset

TEST_F(Gpu, KernelPresetWaitsAndNeverInterprets) {
  std::string err;
  PrepassOptions po = options(Evaluator::Kernel);
  po.bench.hold_compiles = true;  // the compile is still pending when the recording starts
  auto pp = Prepass::create(dev(), po, err);
  ASSERT_TRUE(pp) << err;
  const SurfaceDef d = sphere();
  auto s = pp->prepare(d.graph, d.out, 2, err);
  ASSERT_TRUE(s) << err;
  // While its kernel compiles, the surface is not ready, and recording it waits for the
  // kernel; the interpreter never stands in.
  EXPECT_FALSE(pp->ready(*s));
  std::thread release([&] {
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    pp->release_compiles();
  });
  const float t = 0;
  rhi::CommandEncoder* enc = dev().beginCommands();
  EXPECT_TRUE(pp->record(*enc, *s, d.grid, std::span(&t, 1)).buffer);
  release.join();
  dev().wait(dev().submit(enc));
  EXPECT_TRUE(pp->ready(*s));
  PrepassStats st = pp->stats();
  EXPECT_EQ(st.compile_waits, 1u);
  EXPECT_EQ(st.kernel_dispatches, 1u);
  EXPECT_EQ(st.tape_dispatches, 0u);
  EXPECT_EQ(st.kernels_compiled, 1u);

  // The workers create the pipeline without the recording thread: a new structure becomes
  // ready with no recording at all, and then records without waiting.
  const SurfaceDef r = ripple();
  auto s2 = pp->prepare(r.graph, r.out, 2, err);
  ASSERT_TRUE(s2) << err;
  for (int i = 0; i < 10000 && !pp->ready(*s2); ++i) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  ASSERT_TRUE(pp->ready(*s2));
  const auto waits = pp->stats().compile_waits;
  enc = dev().beginCommands();
  EXPECT_TRUE(pp->record(*enc, *s2, r.grid, std::span(&t, 1)).buffer);
  dev().wait(dev().submit(enc));
  st = pp->stats();
  EXPECT_EQ(st.compile_waits, waits);
  EXPECT_EQ(st.kernels_compiled, 2u);
  EXPECT_EQ(st.tape_dispatches, 0u);
}

TEST_F(Gpu, ConstantOnlyEditCompilesNothing) {
  std::string err;
  auto pp = Prepass::create(dev(), options(Evaluator::Kernel), err);
  ASSERT_TRUE(pp) << err;
  auto make = [](double a, double k) {
    pe::Builder b;
    const auto u = b.param(0), v = b.param(1);
    SurfaceDef s{{}, {(pe::cos(u) * a).id, (pe::sin(u) * a).id, (pe::sin(v * k) + b.time()).id}, {8, 8, 0, 1, 0, 1}};
    s.graph = std::move(b.graph);
    return s;
  };
  const float t = 0.5f;
  auto z_at = [&](const SurfaceDef& d) {
    auto s = pp->prepare(d.graph, d.out, 2, err);
    EXPECT_TRUE(s) << err;
    rhi::CommandEncoder* enc = dev().beginCommands();
    const Outputs o = pp->record(*enc, *s, d.grid, std::span(&t, 1));
    const auto w = read_back(dev(), enc, o);
    return f(w[6 * 63 + 2]);  // sample (7, 7): u = v = 1
  };
  const float z0 = z_at(make(1.5, 1.5));  // one constant node, used three times
  const auto first = pp->stats();
  const float z1 = z_at(make(1.5, 3.0));  // two constant nodes: still a constant-only edit
  const auto before = pp->stats();
  const float z2 = z_at(make(2.5, 7.0));
  const auto after = pp->stats();
  EXPECT_EQ(before.kernels_compiled, first.kernels_compiled);
  EXPECT_EQ(after.kernels_compiled, before.kernels_compiled);
  EXPECT_EQ(after.kernel_reuses, before.kernel_reuses + 1);
  EXPECT_NEAR(z0, std::sin(1.5) + 0.5, 1e-5);
  EXPECT_EQ(after.compile_waits, before.compile_waits);
  EXPECT_NEAR(z1, std::sin(3.0) + 0.5, 1e-5);
  EXPECT_NEAR(z2, std::sin(7.0) + 0.5, 1e-5);
  // The derivative stream is part of a kernel's identity: one more kernel, then reused.
  const SurfaceDef d = make(1.5, 3.0);
  SurfaceOptions with;
  with.derivative_stream = true;
  ASSERT_TRUE(pp->prepare(d.graph, d.out, 2, err, with)) << err;
  ASSERT_TRUE(pp->prepare(d.graph, d.out, 2, err, with)) << err;
  EXPECT_EQ(pp->stats().kernels_compiled, after.kernels_compiled + 1);
  EXPECT_EQ(pp->stats().kernel_reuses, after.kernel_reuses + 1);
}

/// A KernelGeometry as a snapshot carries it: the graph checked against leaf_count, the
/// leaves per shutter step (Time, then Read in node order), one set of streams per step.
TEST_P(Streams, KernelGeometryWithTwoShutterSteps) {
  std::string err;
  auto pp = Prepass::create(dev(), options(GetParam()), err);
  ASSERT_TRUE(pp) << err;
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1);
  const auto z = b.time() + 2.0 * b.read(0) + u * v;
  pe::Graph g = b.graph;
  palladion::schema::KernelGeometryT kg;
  kg.outputs = {u.id, v.id, z.id};
  kg.leaf_count = 2;
  kg.params = {1.0f, 10.0f, 2.0f, 20.0f};  // step 0: t = 1, r = 10; step 1: t = 2, r = 20
  kg.u_samples = 3;
  kg.v_samples = 2;
  kg.domain = std::make_unique<palladion::schema::Vec4f>(0.f, 1.f, 0.f, 1.f);
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(palladion::schema::KernelGeometry::Pack(fbb, &kg));
  const auto* geo = flatbuffers::GetRoot<palladion::schema::KernelGeometry>(fbb.GetBufferPointer());
  auto s = pp->prepare(g, *geo, err);
  ASSERT_TRUE(s) << err;
  rhi::CommandEncoder* enc = dev().beginCommands();
  const Outputs o = pp->record(*enc, *s, *geo);
  ASSERT_EQ(o.steps, 2u);
  ASSERT_EQ(o.cells, 2u);
  const auto w = read_back(dev(), enc, o);
  for (std::uint32_t step = 0; step < 2; ++step) {
    const std::size_t a = o.draw_offset(step) / 4;
    for (std::uint32_t i = 0; i < 6; ++i) {
      const float uu = 0.5f * float(i % 3), vv = float(i / 3);
      EXPECT_FLOAT_EQ(f(w[a + 6 * i + 2]), (step + 1) * 21.0f + uu * vv) << "step " << step << " sample " << i;
    }
  }
  kg.leaf_count = 3;
  flatbuffers::FlatBufferBuilder bad;
  bad.Finish(palladion::schema::KernelGeometry::Pack(bad, &kg));
  EXPECT_FALSE(pp->prepare(g, *flatbuffers::GetRoot<palladion::schema::KernelGeometry>(bad.GetBufferPointer()), err));
  EXPECT_NE(err.find("leaf_count"), std::string::npos) << err;
  // abi.h's grid sizes: refused at load for a KernelGeometry, at record for a Grid.
  kg.leaf_count = 2;
  kg.u_samples = 1;
  flatbuffers::FlatBufferBuilder thin;
  thin.Finish(palladion::schema::KernelGeometry::Pack(thin, &kg));
  EXPECT_FALSE(pp->prepare(g, *flatbuffers::GetRoot<palladion::schema::KernelGeometry>(thin.GetBufferPointer()), err));
  EXPECT_NE(err.find("2 x 2"), std::string::npos) << err;
  const float leaves[2] = {1, 10};
  rhi::CommandEncoder* e2 = dev().beginCommands();
  for (const Grid& bad_grid : {Grid{1, 4, 0, 1, 0, 1}, Grid{4, 1, 0, 1, 0, 1}}) {
    const Outputs r = pp->record(*e2, *s, bad_grid, leaves);
    EXPECT_EQ(r.buffer, nullptr);
    EXPECT_NE(r.error.find("at least 2 x 2"), std::string::npos) << r.error;
  }
  // Size limits refuse loudly, before anything is allocated: samples per step (the
  // dispatch size), and bytes (1000 steps of 2000 x 2000 samples, over 200 GB).
  const Outputs wide = pp->record(*e2, *s, Grid{2049, 2049, 0, 1, 0, 1}, leaves);
  EXPECT_EQ(wide.buffer, nullptr);
  EXPECT_NE(wide.error.find("samples per step"), std::string::npos) << wide.error;
  const std::vector<float> many(2 * 1000, 1.0f);
  const Outputs deep = pp->record(*e2, *s, Grid{2000, 2000, 0, 1, 0, 1}, many);
  EXPECT_EQ(deep.buffer, nullptr);
  EXPECT_NE(deep.error.find("largest output binding"), std::string::npos) << deep.error;
  dev().wait(dev().submit(e2));
}

/// Values where backends differ from C: atan2 on the signed axes, tanh where it
/// saturates, pow's special cases. Each component of the position against K1 at the
/// same f32 parameters: finite ones within 2 ulp-ish, non-finite ones flagged.
TEST_P(Streams, SpecialValuesMatchK1) {
  std::string err;
  auto pp = Prepass::create(dev(), options(GetParam()), err);
  ASSERT_TRUE(pp) << err;
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1);
  const std::array<std::uint32_t, 3> outs = {b.op(pe::ExprOp::Atan2, u, v).id, b.op(pe::ExprOp::Tanh, u).id,
                                             pe::pow(u, v).id};
  const float inf = INFINITY, nan = NAN;
  const std::vector<std::array<float, 2>> pts = {
      {1, -0.0f}, {-1, -0.0f}, {1, 0}, {-1, 0}, {-0.0f, -1}, {0, -1}, {-0.0f, 1}, {0, 1}, {0, 0}, {-0.0f, -0.0f},
      {0, -0.0f}, {100, 2}, {-100, 3}, {30, 0.5f}, {-inf, -0.5f}, {-inf, 0.5f}, {-inf, -3}, {-inf, 3}, {0, nan},
      {nan, 0}, {1, nan}, {-1, inf}, {-2, 0.5f}, {-2, 3}, {-0.0f, -3}, {0.5f, inf}, {2, -inf},
      {inf, inf}, {-inf, inf}, {inf, -inf}, {-inf, -inf}};
  SurfaceOptions so;
  so.derivative_stream = true;
  auto s = pp->prepare(b.graph, outs, 2, err, so);
  ASSERT_TRUE(s) << err;
  std::vector<float> uv;
  for (const auto& p : pts) uv.insert(uv.end(), {p[0], p[1]});
  rhi::CommandEncoder* enc = dev().beginCommands();
  const Outputs o = pp->record_points(*enc, *s, uv, {}, true);
  ASSERT_TRUE(o.buffer) << o.error;
  const auto w = read_back(dev(), enc, o);
  const auto prog = pe::Program::compile(b.graph, outs, 2, err);
  ASSERT_TRUE(prog) << err;
  for (std::size_t i = 0; i < pts.size(); ++i) {
    const double par[2] = {pts[i][0], pts[i][1]};
    double cpu[3];
    prog->evaluate(pe::Point{0, par}, cpu);
    const std::uint32_t flags = w[o.flags_offset(0) / 4 + i];
    for (int k = 0; k < 3; ++k) {
      const float g = f(w[o.draw_offset(0) / 4 + 6 * i + k]);
      const float c = static_cast<float>(cpu[k]);
      const std::string at = "(" + std::to_string(pts[i][0]) + ", " + std::to_string(pts[i][1]) + ") output " +
                             std::to_string(k) + " cpu " + std::to_string(cpu[k]) + " gpu " + std::to_string(g);
      if (std::isfinite(c)) {
        EXPECT_NEAR(g, c, 4e-6 * std::max(1.0f, std::fabs(c))) << at;
        EXPECT_EQ(std::signbit(g), std::signbit(c)) << at;
      } else {
        EXPECT_EQ(g, 0.0f) << at;
        EXPECT_TRUE(flags & kabi::kFlagPosition) << at;
      }
    }
  }
}

/// The derivative stream against K1's tangents, per component, on a surface whose dP/du
/// and dP/dv are distinct and non-zero; where one component is not finite (sqrt at 0),
/// the others survive.
TEST_P(Streams, DerivativeStreamMatchesK1) {
  std::string err;
  auto pp = Prepass::create(dev(), options(GetParam()), err);
  ASSERT_TRUE(pp) << err;
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1);
  const std::array<std::uint32_t, 3> outs = {(pe::sin(u) * v + 0.5 * u).id, (u * u - 2.0 * v * v).id,
                                             (pe::sqrt(u) + pe::exp(0.3 * v)).id};
  SurfaceOptions so;
  so.derivative_stream = true;
  auto s = pp->prepare(b.graph, outs, 2, err, so);
  ASSERT_TRUE(s) << err;
  std::vector<float> uv = {0.0f, 0.5f};  // u = 0: dz/du is infinite, the rest finite
  for (int i = 1; i < 40; ++i) uv.insert(uv.end(), {0.05f * float(i), 1.0f - 0.04f * float(i)});
  rhi::CommandEncoder* enc = dev().beginCommands();
  const Outputs o = pp->record_points(*enc, *s, uv, {}, true);
  ASSERT_TRUE(o.buffer) << o.error;
  ASSERT_TRUE(o.derivatives);
  const auto w = read_back(dev(), enc, o);
  const auto prog = pe::Program::compile(b.graph, outs, 2, err);
  ASSERT_TRUE(prog) << err;
  for (std::size_t i = 0; i < uv.size() / 2; ++i) {
    const double par[2] = {uv[2 * i], uv[2 * i + 1]};
    pe::Dual cpu[3];
    prog->evaluate(pe::Point{0, par}, std::span<pe::Dual>(cpu, 3));
    const std::uint32_t flags = w[o.flags_offset(0) / 4 + i];
    for (int t = 0; t < 2; ++t)
      for (int k = 0; k < 3; ++k) {
        const double c = cpu[k].d[t];
        const float g = f(w[o.derivative_offset(0) / 4 + 6 * i + 3 * t + k]);
        const std::string at = "sample " + std::to_string(i) + " d/d" + (t ? "v" : "u") + " component " +
                               std::to_string(k) + " cpu " + std::to_string(c) + " gpu " + std::to_string(g);
        if (std::isfinite(c)) {
          EXPECT_NEAR(g, c, 2e-5 * std::max(1.0, std::fabs(c))) << at;
        } else {
          EXPECT_EQ(g, 0.0f) << at;
          EXPECT_TRUE(flags & kabi::kFlagDerivative) << at;
        }
      }
  }
  EXPECT_NE(f(w[o.derivative_offset(0) / 4 + 0]), 0.0f);  // sample 0's dx/du survives its dz/du
}

/// Triangles face N's side and fallbacks agree with it on domains that run backwards.
TEST_P(Streams, ReversedDomainsKeepTheWinding) {
  auto plane = [](float u0, float u1, float v0, float v1) {
    pe::Builder b;
    const auto u = b.param(0), v = b.param(1);
    SurfaceDef s{{}, {u.id, v.id, (0.1 * pe::sin(3.0 * u + v) + 0.0 * b.time()).id}, {9, 7, u0, u1, v0, v1}};
    s.graph = std::move(b.graph);
    return s;
  };
  SurfaceDef edge = sqrt_edge();
  edge.grid.u0 = 1, edge.grid.u1 = 0;  // x = 0 is the last column
  const std::vector<SurfaceDef> defs = {plane(0, 1, 0, 1), plane(1, 0, 0, 1), plane(0, 1, 1, 0), plane(1, 0, 1, 0),
                                        edge};
  const auto fr = render(dev(), GetParam(), defs, 1);
  ASSERT_EQ(fr.size(), defs.size());
  for (std::size_t s = 0; s < defs.size(); ++s) {
    const auto& w = fr[s].words;
    const Grid& g = defs[s].grid;
    auto pos = [&](std::uint32_t i) {
      return std::array<float, 3>{f(w[6 * i]), f(w[6 * i + 1]), f(w[6 * i + 2])};
    };
    for (std::uint32_t c = 0; c < (g.u - 1) * (g.v - 1); ++c)
      for (int t = 0; t < 2; ++t) {
        const std::uint32_t* tri = &w[fr[s].I + 6 * c + 3 * t];
        if (tri[0] == tri[1]) continue;
        const auto p0 = pos(tri[0]), p1 = pos(tri[1]), p2 = pos(tri[2]);
        const float e1[3] = {p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2]};
        const float e2[3] = {p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2]};
        const float cr[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        float dot = 0;
        for (std::uint32_t k : {tri[0], tri[1], tri[2]})
          for (int j = 0; j < 3; ++j) dot += cr[j] * f(w[6 * k + 3 + j]);
        EXPECT_GT(dot, 0.0f) << "surface " << s << " cell " << c << " triangle " << t;
      }
  }
  // The reversed sqrt edge: the u = 0 column (the last) falls back facing -x, as forwards.
  const auto& w = fr[4].words;
  for (std::uint32_t y = 0; y < defs[4].grid.v; ++y) {
    const std::uint32_t i = y * defs[4].grid.u + defs[4].grid.u - 1;
    EXPECT_TRUE(w[fr[4].F + i] & kabi::kFlagNormalFallback) << "row " << y;
    EXPECT_LT(f(w[6 * i + 3]), -0.5f) << "row " << y;
  }
}

/// What record refuses with a reason: leaves of the wrong shape, a surface of another
/// pre-pass.
// ------------------------------------------------------------------ the seam (abi.h, "A range that closes on itself")

namespace seam {

constexpr double kTau = 2 * kPi;

struct Fixture {
  std::string name;
  pe::Graph graph;
  std::array<std::uint32_t, 3> out{};
  Grid grid;
  std::vector<float> leaves;  // leaf count x steps
};

using Fn = std::function<std::array<pe::E, 3>(pe::E u, pe::E v, pe::E t, pe::E read)>;

/// A surface of (u, v), time and, with `reads`, a read (the second leaf; else it is time again).
Fixture fixture(const std::string& name, Grid g, std::vector<float> leaves, const Fn& fn, bool reads = false) {
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1), t = b.time();
  const auto o = fn(u, v, t, reads ? b.read(0) : t);
  Fixture f{name, {}, {o[0].id, o[1].id, o[2].id}, g, std::move(leaves)};
  f.graph = std::move(b.graph);
  return f;
}

std::array<pe::E, 3> torus(pe::E u0, pe::E v0, pe::E t, double R = 2.0) {
  const auto u = u0 * kTau, w = v0 * kTau;
  const auto ring = R + 0.3 * pe::sin(t) + 0.5 * pe::cos(w);
  return {ring * pe::cos(u), ring * pe::sin(u), 0.5 * pe::sin(w)};
}

/// One recording's words, read back, with the layout to read them by.
struct Recorded {
  Outputs o;
  std::vector<std::uint32_t> w;
  const std::uint32_t* p(std::uint32_t step, std::uint32_t i) const { return w.data() + o.draw_offset(step) / 4 + 6 * i; }
  std::uint32_t flags(std::uint32_t step, std::uint32_t i) const { return w[o.flags_offset(step) / 4 + i]; }
  const std::uint32_t* cell(std::uint32_t step, std::uint32_t c) const { return w.data() + o.index_offset(step) / 4 + 6 * c; }
  /// The step's seam words ORed: the bits the copy reads (abi.h S).
  std::uint32_t seam(std::uint32_t step) const {
    std::uint32_t b = 0;
    for (std::uint32_t k = 0; k < o.seam_words; ++k) b |= w[o.seam_offset(step) / 4 + k];
    return b;
  }
};

/// Prepares `f` with the derivative stream, so every stream the pre-pass can write is compared.
std::shared_ptr<Surface> prepare(Prepass& pp, const Fixture& f) {
  std::string err;
  SurfaceOptions so;
  so.derivative_stream = true;
  auto s = pp.prepare(f.graph, f.out, 2, err, so);
  EXPECT_TRUE(s) << f.name << ": " << err;
  return s;
}

/// Records a prepared surface with `leaves` (by default the fixture's).
Recorded record(rhi::Device& dev, Prepass& pp, Surface& s, const Fixture& f, std::span<const float> leaves) {
  rhi::CommandEncoder* enc = dev.beginCommands();
  Recorded r;
  r.o = pp.record(*enc, s, f.grid, leaves);
  EXPECT_TRUE(r.o.buffer) << f.name << ": " << r.o.error;
  if (!r.o.buffer) return r;
  r.w = read_back(dev, enc, r.o);
  return r;
}

Recorded record(rhi::Device& dev, Prepass& pp, const Fixture& f) {
  auto s = prepare(pp, f);
  if (!s) return {};
  return record(dev, pp, *s, f, f.leaves);
}

/// The pre-pass with the seam (every render's) and without it (abi.h kJobOutS = kNoRegion, the reference).
struct Prepasses {
  std::unique_ptr<Prepass> on, off;
};
Prepasses prepasses(rhi::Device& dev, Evaluator e) {
  std::string err;
  PrepassOptions o = options(e);
  Prepasses p;
  p.on = Prepass::create(dev, o, err);
  EXPECT_TRUE(p.on) << err;
  o.bench.no_seam = true;
  p.off = Prepass::create(dev, o, err);
  EXPECT_TRUE(p.off) << err;
  return p;
}

/// Which ranges close at a step: {u, v}.
using Closure = std::function<std::array<bool, 2>(std::uint32_t step)>;
Closure always(bool u, bool v) {
  return [=](std::uint32_t) { return std::array{u, v}; };
}

/// The seam's whole effect, word by word against the reference: at a step where neither range closes every word is
/// the reference's; where one does, only the position words of its last column (row) differ, and each holds its
/// source's bits ((0, y) for (gridU - 1, y), (x, 0) for (x, gridV - 1), (0, 0) for the corner when both close), a
/// position-flagged one too: within a closed range a destination and its source are flagged alike, and a flagged
/// sample's finite coordinates are copied with the rest. Normals, both derivatives, flags and indices are the
/// reference's everywhere. The step's seam word says the same closure; the reference's seam words are unwritten.
void expect_weld(const Recorded& on, const Recorded& off, const Fixture& f, const Closure& closes) {
  ASSERT_EQ(on.w.size(), off.w.size()) << f.name;
  ASSERT_NE(on.o.cells, 0u) << f.name;
  const Grid& g = f.grid;
  const std::uint32_t count = on.o.count;
  std::vector<std::uint8_t> allowed(on.w.size(), 0);  // words the seam may change
  for (std::uint32_t st = 0; st < on.o.steps; ++st) {
    const auto [cu, cv] = closes(st);
    const std::uint32_t sw = on.seam(st);
    EXPECT_EQ(!(sw & kabi::kSeamOpenU) && (sw & kabi::kSeamExtentU), cu) << f.name << " step " << st << " seam word " << sw;
    EXPECT_EQ(!(sw & kabi::kSeamOpenV) && (sw & kabi::kSeamExtentV), cv) << f.name << " step " << st << " seam word " << sw;
    for (std::uint32_t k = 0; k < on.o.seam_words; ++k) allowed[on.o.seam_offset(st) / 4 + k] = 1;
    for (std::uint32_t i = 0; i < count; ++i) {
      const std::uint32_t x = i % g.u, y = i / g.u;
      const bool dest = (cu && x == g.u - 1) || (cv && y == g.v - 1);
      if (!dest) continue;
      const std::uint32_t src = ((cv && y == g.v - 1) ? 0 : y) * g.u + ((cu && x == g.u - 1) ? 0 : x);
      EXPECT_EQ(off.flags(st, i) & kabi::kFlagPosition, off.flags(st, src) & kabi::kFlagPosition)
          << f.name << " step " << st << " sample (" << x << ", " << y << "): a closed range's pair flagged on one side";
      const std::uint32_t* want = off.p(st, src);
      for (int k = 0; k < 3; ++k) {
        allowed[on.o.draw_offset(st) / 4 + 6 * i + k] = 1;
        EXPECT_EQ(on.p(st, i)[k], want[k]) << f.name << " step " << st << " sample (" << x << ", " << y << ") coordinate " << k;
      }
    }
  }
  int stray = 0;
  for (std::size_t k = 0; k < on.w.size(); ++k)
    if (on.w[k] != off.w[k] && !allowed[k] && ++stray <= 3)
      ADD_FAILURE() << f.name << ": word " << k << " differs from the reference outside the seam's positions";
  EXPECT_EQ(stray, 0) << f.name;
}

/// The index stream is the regular pattern of abi.h (the seam never touches it).
void expect_regular_indices(const Recorded& r, const Grid& g, const std::string& what) {
  const bool flip = (g.u1 < g.u0) != (g.v1 < g.v0);
  for (std::uint32_t st = 0; st < r.o.steps; ++st)
    for (std::uint32_t c = 0; c < r.o.cells; ++c) {
      const std::uint32_t x = c % (g.u - 1), y = c / (g.u - 1), i00 = y * g.u + x, i10 = i00 + 1, i01 = i00 + g.u,
                          i11 = i01 + 1;
      const std::uint32_t tri[2][3] = {{i00, flip ? i11 : i10, flip ? i10 : i11}, {i00, flip ? i01 : i11, flip ? i11 : i01}};
      for (int t = 0; t < 2; ++t) {
        const bool drop = (r.flags(st, tri[t][0]) | r.flags(st, tri[t][1]) | r.flags(st, tri[t][2])) & kabi::kFlagPosition;
        for (int k = 0; k < 3; ++k)
          ASSERT_EQ(r.cell(st, c)[3 * t + k], drop ? i00 : tri[t][k]) << what << " step " << st << " cell " << c;
      }
    }
}

/// Every flag word as the flags pass's rule gives it: kFlagNormalUndetermined exactly where a fallback normal is zero,
/// so a word left unwritten, or written by the wrong rule, shows here.
void expect_flags_by_rule(const Recorded& r, const std::string& what) {
  for (std::uint32_t st = 0; st < r.o.steps; ++st)
    for (std::uint32_t i = 0; i < r.o.count; ++i) {
      const std::uint32_t fl = r.flags(st, i), *p = r.p(st, i);
      const bool zero = (p[3] | p[4] | p[5]) == 0;
      ASSERT_EQ((fl & kabi::kFlagNormalUndetermined) != 0, (fl & kabi::kFlagNormalFallback) != 0 && zero)
          << what << " step " << st << " sample " << i;
    }
}

/// The reference's closed seams against the bound, as abi.h states it (in double): the largest |a_k - b_k| / bound_k
/// over pairs and coordinates, per range that closes; logged (seam.txt) for abi.h's measured sentence.
void log_ratios(Evaluator e, const Recorded& off, const Fixture& f, const Closure& closes) {
  const Grid& g = f.grid;
  auto P = [&](std::uint32_t st, std::uint32_t i, int k) { return double(std::bit_cast<float>(off.p(st, i)[k])); };
  auto pos = [&](std::uint32_t st, std::uint32_t i) { return (off.flags(st, i) & kabi::kFlagPosition) != 0; };
  for (int along = 0; along < 2; ++along) {
    const bool U = along == 0;
    double worst = 0;
    bool any = false;
    for (std::uint32_t st = 0; st < off.o.steps; ++st) {
      if (!closes(st)[along]) continue;
      any = true;
      const std::uint32_t n = U ? g.u : g.v, m = U ? g.v : g.u, s = U ? 1 : g.u;
      for (std::uint32_t k = 0; k < m; ++k) {
        const std::uint32_t j0 = U ? k * g.u : k, jl = j0 + (n - 1) * s;
        if (pos(st, j0) || pos(st, jl)) continue;
        double c = 0;
        for (int d = -1; d <= 1; ++d) {
          const int kk = int(k) + d;
          if (kk < 0 || kk >= int(m)) continue;
          const std::uint32_t q0 = U ? kk * g.u : kk, ql = q0 + (n - 1) * s;
          for (int q = 0; q < 3; ++q) {
            if (!pos(st, q0) && !pos(st, q0 + s)) c = std::max(c, std::fabs(P(st, q0 + s, q) - P(st, q0, q)));
            if (!pos(st, ql) && !pos(st, ql - s)) c = std::max(c, std::fabs(P(st, ql, q) - P(st, ql - s, q)));
          }
        }
        for (int q = 0; q < 3; ++q) {
          const double a = P(st, j0, q), b = P(st, jl, q);
          const double bound = std::ldexp(double(n - 1) * c, -14) + std::ldexp(std::max(std::fabs(a), std::fabs(b)), -18);
          if (bound > 0) worst = std::max(worst, std::fabs(a - b) / bound);
        }
      }
    }
    if (any) {
      char line[256];
      std::snprintf(line, sizeof line, "%s %s %s: worst gap %.3e of the bound (2^%.1f)", name(e), f.name.c_str(),
                    U ? "u" : "v", worst, worst > 0 ? std::log2(worst) : -INFINITY);
      log_line("seam.txt", line);
    }
  }
}

}  // namespace seam

/// The gate's proof (K8.s): where a range closes, its last column (row) holds the first's position bits at every
/// step, so the cells along the seam share their end vertices' positions and the rasteriser cannot open a crack
/// between them; nothing else differs from the reference without the seam, the index stream included. Closed in u, in
/// v, in both (the three corners), at a pole, with a reversed range, at 3 samples (a grid under one workgroup) and
/// across many workgroups, with pairs outside the domain on both sides, with ends apart by less than the bound on every
/// backend, from 1000 rad, closing only for part of the scene, collapsed to a point then growing, and driven by a
/// read.
TEST_P(Streams, ClosedRangesAreWatertight) {
  using namespace seam;
  Prepasses pp = prepasses(dev(), GetParam());
  ASSERT_TRUE(pp.on && pp.off);
  const std::vector<float> steps = {0.0f, 0.4f, 1.3f, 2.9f};
  struct Case {
    Fixture f;
    Closure closes;
  };
  auto tor = [](auto u, auto v, auto t, auto) { return torus(u, v, t); };
  std::vector<Case> cases;
  cases.push_back({fixture("cylinder, u", {48, 6, 0, float(kTau), -1, 1}, steps,
                           [](auto u, auto z, auto t, auto) { return std::array{(1.0 + 0.2 * pe::sin(t)) * pe::cos(u), pe::sin(u), z}; }),
                   always(true, false)});
  cases.push_back({fixture("cylinder, u reversed", {48, 6, float(kTau), 0, -1, 1}, steps,
                           [](auto u, auto z, auto t, auto) { return std::array{(1.0 + 0.2 * pe::sin(t)) * pe::cos(u), pe::sin(u), z}; }),
                   always(true, false)});
  // expr_surface's ripple: v is the angle, u = 0 a pole where every v sample is the centre.
  cases.push_back({fixture("ripple disk, v and a pole", {32, 48, 0, 1, 0, 1}, steps,
                           [](auto s0, auto a0, auto t, auto) {
                             const auto s = 2.4 * s0, a = kTau * a0;
                             const auto x = s * pe::cos(a), y = s * pe::sin(a), r2 = x * x + y * y;
                             return std::array{x, y, 0.75 * pe::exp(-r2 / 4.0) * pe::cos(3.0 * pe::sqrt(r2 + 0.25) - 2.4 * t)};
                           }),
                   always(false, true)});
  cases.push_back({fixture("torus, u and v", {48, 24, 0, 1, 0, 1}, steps, tor), always(true, true)});
  cases.push_back({fixture("sphere, u with both poles", {33, 17, 0, float(kTau), 0, float(kPi)}, steps,
                           [](auto u, auto v, auto t, auto) {
                             const auto r = 1.0 + 0.1 * pe::sin(t);
                             return std::array{r * pe::sin(v) * pe::cos(u), r * pe::sin(v) * pe::sin(u), r * pe::cos(v)};
                           }),
                   always(true, false)});
  cases.push_back({fixture("torus driven by a read", {40, 20, 0, 1, 0, 1}, {0.0f, 0.0f, 0.5f, 0.7f, 1.0f, -0.4f, 2.0f, 3.5f},
                           [](auto u, auto v, auto t, auto in) {
                             const auto uu = u * kTau, w = v * kTau, ring = 2.0 + in + 0.1 * t + 0.5 * pe::cos(w);
                             return std::array{ring * pe::cos(uu), ring * pe::sin(uu), 0.5 * pe::sin(w)};
                           },
                           true),
                   always(true, true)});
  // Ends exactly 2^-20 apart on every backend (x = u (1 - u) + 2^-20 u at u = 0 and 1), inside the bound: the weld
  // changes the last column's bits wherever it runs, including where an evaluator's seams are equal already.
  cases.push_back({fixture("ends 2^-20 apart", {48, 6, 0, 1, -1, 1}, steps,
                           [](auto u, auto z, auto t, auto) {
                             return std::array{u * (1.0 - u) + u / 1048576.0 + 0.0 * t, 0.3 * pe::sin(kPi * u), z};
                           }),
                   always(true, false)});
  cases.push_back({fixture("torus 3 x 3", {3, 3, 0, 1, 0, 1}, steps, tor), always(true, true)});
  cases.push_back({fixture("torus 96 x 96", {96, 96, 0, 1, 0, 1}, steps, tor), always(true, true)});
  cases.push_back({fixture("torus 2048 x 16", {2048, 16, 0, 1, 0, 1}, steps, tor), always(true, true)});
  // Rows with cos w < 0 lie outside the domain on both sides of the u seam: such a pair counts as coinciding.
  cases.push_back({fixture("torus with rows outside the domain", {48, 24, 0, 1, 0, 1}, steps,
                           [](auto u, auto v, auto t, auto) {
                             auto q = torus(u, v, t);
                             return std::array{q[0], q[1], q[2] + 0.0 * pe::sqrt(pe::cos(v * kTau))};
                           }),
                   always(true, true)});
  cases.push_back({fixture("torus from 1000 rad", {96, 48, 1000, float(1000 + kTau), 0, float(kTau)}, steps,
                           [](auto u, auto w, auto t, auto) {
                             const auto ring = 2.0 + 0.3 * pe::sin(t) + 0.5 * pe::cos(w);
                             return std::array{ring * pe::cos(u), ring * pe::sin(u), 0.5 * pe::sin(w)};
                           }),
                   always(true, true)});
  // Closes only for part of the scene: the angle spans 2 pi - 0.5 max(1 - t, 0), open (by 1.5 cells or more) at the
  // first two steps and closed at the last two.
  cases.push_back({fixture("closes from t = 1", {48, 6, 0, 1, -1, 1}, {0.0f, 0.6f, 1.0f, 1.7f},
                           [](auto u, auto z, auto t, auto) {
                             const auto a = u * (kTau - 0.5 * pe::max(1.0 - t, 0.0 * t));
                             return std::array{pe::cos(a), pe::sin(a), z};
                           }),
                   [](std::uint32_t st) { return std::array{st >= 2, false}; }});
  // Collapsed to a point at t = 0 (a grow-from-centre's first frame), then growing: a range with no extent does not
  // close, so at t = 0 every word is the reference's; the torus closes from the next step.
  cases.push_back({fixture("torus scaled by t", {48, 24, 0, 1, 0, 1}, {0.0f, 1e-4f, 0.5f, 1.0f},
                           [](auto u, auto v, auto t, auto) {
                             auto q = torus(u, v, 0.0 * t);
                             return std::array{t * q[0], t * q[1], t * q[2]};
                           }),
                   [](std::uint32_t st) { return std::array{st >= 1, st >= 1}; }});
  for (const Case& c : cases) {
    const Recorded on = record(dev(), *pp.on, c.f), off = record(dev(), *pp.off, c.f);
    ASSERT_TRUE(on.o.buffer && off.o.buffer) << c.f.name;
    ASSERT_EQ(on.o.steps, 4u) << c.f.name;
    expect_weld(on, off, c.f, c.closes);
    expect_regular_indices(on, c.f.grid, c.f.name);
    expect_flags_by_rule(on, c.f.name);
    log_ratios(GetParam(), off, c.f, c.closes);
    if (c.f.name == "ends 2^-20 apart")  // the reference keeps the ends apart, so a disabled copy fails here everywhere
      for (std::uint32_t st = 0; st < off.o.steps; ++st)
        for (std::uint32_t y = 0; y < c.f.grid.v; ++y)
          EXPECT_NE(std::memcmp(off.p(st, y * c.f.grid.u), off.p(st, y * c.f.grid.u + c.f.grid.u - 1), 12), 0) << "row " << y;
  }
}

/// A crease where a range closes (an airfoil-like section, x = cos v + 0.6 sin(v/2), y = sin v, whose ends meet at a
/// trailing edge, extruded along u): the two sides share position bits and keep their own normals, 33.4 degrees apart,
/// each the derivative normal of its own side.
TEST_P(Streams, ACreaseAtTheSeamKeepsBothNormals) {
  using namespace seam;
  Prepasses pp = prepasses(dev(), GetParam());
  ASSERT_TRUE(pp.on && pp.off);
  const Fixture fx = fixture("crease", {8, 64, -1, 1, 0, float(kTau)}, {0.0f, 1.0f},
                             [](auto u, auto v, auto t, auto) { return std::array{pe::cos(v) + 0.6 * pe::sin(0.5 * v) + 0.0 * t, pe::sin(v), u}; });
  const Recorded r = record(dev(), *pp.on, fx), off = record(dev(), *pp.off, fx);
  ASSERT_TRUE(r.o.buffer && off.o.buffer);
  expect_weld(r, off, fx, always(false, true));
  const Grid& g = fx.grid;
  const double k = 1.0 / std::sqrt(1.09);
  for (std::uint32_t st = 0; st < r.o.steps; ++st)
    for (std::uint32_t x = 0; x < g.u; ++x) {
      // dP/du = (0, 0, 1) and dP/dv = (dx, dy, 0): N = (-dy, dx, 0) / |.|; at v = 0, (-1, 0.3); at v = 2 pi, (-1, -0.3).
      const std::uint32_t* n0 = r.p(st, x) + 3;
      const std::uint32_t* n1 = r.p(st, (g.v - 1) * g.u + x) + 3;
      EXPECT_NEAR(f(n0[0]), -k, 1e-5) << x;
      EXPECT_NEAR(f(n0[1]), 0.3 * k, 1e-5) << x;
      EXPECT_NEAR(f(n1[0]), -k, 1e-5) << x;
      EXPECT_NEAR(f(n1[1]), -0.3 * k, 1e-5) << x;
    }
}

/// What the seam leaves as it was, word for word against the reference: open ranges (a patch, a half cylinder, a
/// hemisphere over half the azimuth whose ends meet only at its pole, a torus opened by 1/16 of a cell in u, a plane far
/// along z whose z allowance must not excuse x and y, a range one of whose ends is outside the domain), a patch
/// collapsed to a point and growing, and the limits abi.h names: a flip, a shift along the other parameter, a range
/// closed along part of its edge. Where such a fixture's other range does close (a torus's v), that one is welded.
TEST_P(Streams, OpenRangesAndTheLimitsAreLeftAsTheyAre) {
  using namespace seam;
  Prepasses pp = prepasses(dev(), GetParam());
  ASSERT_TRUE(pp.on && pp.off);
  const std::vector<float> steps = {0.0f, 0.4f, 1.3f, 2.9f};
  struct Case {
    Fixture f;
    Closure closes;
  };
  auto sphere = [](auto u, auto v, auto t, auto) {
    const auto r = 1.0 + 0.1 * pe::sin(t);
    return std::array{r * pe::sin(v) * pe::cos(u), r * pe::sin(v) * pe::sin(u), r * pe::cos(v)};
  };
  std::vector<Case> cases;
  cases.push_back({fixture("patch", {21, 21, -1, 1, -1, 1}, steps,
                           [](auto x, auto y, auto t, auto) { return std::array{x, y, pe::sin(3.0 * pe::sqrt(x * x + y * y) - 2.0 * t)}; }),
                   always(false, false)});
  cases.push_back({fixture("half cylinder", {32, 6, 0, float(kPi), -1, 1}, steps,
                           [](auto u, auto z, auto t, auto) { return std::array{pe::cos(u) + 0.0 * t, pe::sin(u), z}; }),
                   always(false, false)});
  cases.push_back({fixture("hemisphere over half the azimuth", {32, 16, 0, float(kPi), 0, float(kPi / 2)}, steps, sphere),
                   always(false, false)});
  cases.push_back({fixture("torus opened by 1/16 of a cell in u", {48, 24, 0, float(1 - 1.0 / (16 * 47)), 0, 1}, steps,
                           [](auto u, auto v, auto t, auto) { return torus(u, v, t); }),
                   always(false, true)});
  cases.push_back({fixture("plane at z = 2^19", {21, 21, 0, 1, 0, 1}, steps,
                           [](auto x, auto y, auto t, auto) { return std::array{x, y, 524288.0 + 0.0 * t}; }),
                   always(false, false)});
  cases.push_back({fixture("one end outside the domain", {32, 6, 0, float(kTau), -1, 1}, steps,
                           [](auto u, auto z, auto t, auto) {
                             return std::array{pe::cos(u) + 0.0 * pe::sqrt(4.0 - u), pe::sin(u) + 0.0 * t, z};  // u > 4: NaN
                           }),
                   always(false, false)});
  cases.push_back({fixture("patch scaled by t", {21, 21, -1, 1, -1, 1}, {0.0f, 1e-4f, 0.5f, 1.0f},
                           [](auto x, auto y, auto t, auto) {
                             return std::array{t * x, t * y, t * (0.3 * pe::sin(3.0 * x) * pe::cos(2.0 * y))};
                           }),
                   always(false, false)});
  cases.push_back({fixture("Moebius band (a flip)", {48, 6, 0, float(kTau), -1, 1}, steps,
                           [](auto u, auto w, auto t, auto) {
                             const auto r = 1.0 + 0.5 * w * pe::cos(0.5 * u) + 0.0 * t;
                             return std::array{r * pe::cos(u), r * pe::sin(u), 0.5 * w * pe::sin(0.5 * u)};
                           }),
                   always(false, false)});
  cases.push_back({fixture("a shift along v", {48, 24, 0, 1, 0, 1}, steps,
                           [](auto u, auto v, auto t, auto) { return torus(u, v + u / 23.0, t); }),  // u's end meets v's next row
                   always(false, true)});
  cases.push_back({fixture("closed along part of its edge", {48, 24, 0, 1, 0, 1}, steps,
                           [](auto u0, auto v0, auto t, auto) {
                             const auto u = u0 * kTau, w = v0 * kTau;
                             const auto r = 0.5 + 0.2 * pe::max(pe::sin(w), 0.0 * t) * u0;  // rows with sin w > 0 open
                             return std::array{(2.0 + r * pe::cos(w)) * pe::cos(u), (2.0 + r * pe::cos(w)) * pe::sin(u), r * pe::sin(w)};
                           }),
                   always(false, true)});
  // abi.h's named limit, not a hole: a plane at x = 2^19 + u, whose ends are 1 apart along the axis whose coordinate
  // allows 2 (16 ulps of f32 there, the limit of what f32 holds at that distance), is welded.
  cases.push_back({fixture("plane at x = 2^19 + u (the named limit)", {21, 21, 0, 1, 0, 1}, steps,
                           [](auto x, auto y, auto t, auto) { return std::array{524288.0 + x, y, 0.0 * t}; }),
                   always(true, false)});
  for (const Case& c : cases) {
    const Recorded on = record(dev(), *pp.on, c.f), off = record(dev(), *pp.off, c.f);
    ASSERT_TRUE(on.o.buffer && off.o.buffer) << c.f.name;
    expect_weld(on, off, c.f, c.closes);
    expect_regular_indices(on, c.f.grid, c.f.name);
    expect_flags_by_rule(on, c.f.name);
  }
}

/// One pair decides a range: a range closed but for one pair of end samples, displaced far past the bound, stays open.
/// Its lone open bit is raised by one thread and reaches the copy only through its workgroup's combine and the copy's OR
/// over the step's seam words (abi.h S): a combine that dropped one thread's bit, or a copy that read only some of the
/// words, would close a range that must stay open. At 10 x 80 the deciders are threads 0-89 (u pairs 0-79, then v pairs
/// 0-9) in two words: word 0 holds u pairs 0-63, word 1 u pairs 64-79 and v pairs 0-9. The lone pair: u pair 5 (word 0:
/// the control), u pair 63 (word 0's last thread), u pair 64 (word 1's first), u pair 70 (inside word 1, while word 0
/// carries the range's extent bit without its open bit, so only the OR across words keeps the range open), and v pair 9
/// (thread 89, the last decider of a partly filled workgroup). The other range is open in each, so nothing is welded and
/// every word is the reference's; the lone open bit is in its thread's word and in no other, and the words together carry
/// the lone range's extent bit with it, so the range would have closed and the lone bit arrived.
TEST_P(Streams, ARangeOpenAtOnePairStaysOpen) {
  using namespace seam;
  Prepasses pp = prepasses(dev(), GetParam());
  ASSERT_TRUE(pp.on && pp.off);
  const std::vector<float> steps = {0.0f, 0.4f, 1.3f, 2.9f};
  constexpr std::uint32_t kU = 10, kV = 80;
  const Grid g{kU, kV, 0, 1, 0, 1};
  // 1 at the grid's sample `at` along p in [0, 1] (n samples), 0 at every other sample.
  auto spike = [](pe::E p, double at, std::uint32_t n, pe::E zero) {
    return pe::max(1.0 - 2.0 * double(n - 1) * pe::abs(p - at), zero);
  };
  struct Case {
    std::string name;
    std::uint32_t pair;  // the lone open pair: a row (u) or a column (v)
    bool along_u;
  };
  for (const Case& c : {Case{"u pair 5 (word 0: the control)", 5, true}, Case{"u pair 63 (word 0's last)", 63, true},
                        Case{"u pair 64 (word 1's first)", 64, true}, Case{"u pair 70 (inside word 1)", 70, true},
                        Case{"v pair 9 (thread 89, the last decider)", 9, false}}) {
    const double at = double(c.pair) / double((c.along_u ? kV : kU) - 1);
    const Fixture fx = fixture(
        "lone open " + c.name, g, steps, [&](auto u, auto v, auto t, auto) {
          const auto zero = 0.0 * t;
          if (c.along_u) {  // a cylinder closed in u, its last column displaced in one row
            const auto d = 0.5 * spike(u, 1.0, kU, zero) * spike(v, at, kV, zero);
            return std::array{pe::cos(kTau * u) + d, pe::sin(kTau * u), 2.0 * v - 1.0 + zero};
          }
          const auto d = 0.5 * spike(v, 1.0, kV, zero) * spike(u, at, kU, zero);  // closed in v, its last row's
          return std::array{2.0 * u - 1.0 + zero, pe::cos(kTau * v) + d, pe::sin(kTau * v)};
        });
    const Recorded on = record(dev(), *pp.on, fx), off = record(dev(), *pp.off, fx);
    ASSERT_TRUE(on.o.buffer && off.o.buffer) << fx.name;
    expect_weld(on, off, fx, always(false, false));
    const std::uint32_t open = c.along_u ? kabi::kSeamOpenU : kabi::kSeamOpenV;
    const std::uint32_t extent = c.along_u ? kabi::kSeamExtentU : kabi::kSeamExtentV;
    ASSERT_EQ(on.o.seam_words, 2u) << fx.name;
    const std::uint32_t word = (c.along_u ? c.pair : kV + c.pair) / kabi::kGroupSize;  // the deciding thread's
    for (std::uint32_t st = 0; st < on.o.steps; ++st) {
      EXPECT_TRUE(on.seam(st) & extent) << fx.name << " step " << st << ": the lone range's extent bit";
      EXPECT_TRUE(on.seam(st) & open) << fx.name << " step " << st << ": the lone range's open bit";
      for (std::uint32_t k = 0; k < on.o.seam_words; ++k)
        EXPECT_EQ(bool(on.w[on.o.seam_offset(st) / 4 + k] & open), k == word)
            << fx.name << " step " << st << ": the lone open bit in word " << k;
    }
    // The displacement took: the lone pair's ends are apart in the reference.
    const std::uint32_t j0 = c.along_u ? c.pair * kU : c.pair, jl = j0 + (c.along_u ? kU - 1 : (kV - 1) * kU);
    EXPECT_GT(std::fabs(f(off.p(0, jl)[c.along_u ? 0 : 1]) - f(off.p(0, j0)[c.along_u ? 0 : 1])), 0.25) << fx.name;
  }
}

/// Every flag word is written, the outer columns and rows the seam reads included, at every size: a surface outside
/// its domain everywhere, with a derivative that is not finite anywhere, has every normal fall back undetermined, so
/// every flag word carries kFlagNormalUndetermined, which only the flags pass sets.
TEST_P(Streams, EveryFlagWordIsWritten) {
  using namespace seam;
  std::string err;
  auto pp = Prepass::create(dev(), options(GetParam()), err);
  ASSERT_TRUE(pp) << err;
  for (const Grid& g : {Grid{2, 2, 0, 1, 0, 1}, Grid{3, 3, 0, 1, 0, 1}, Grid{5, 70, 0, 1, 0, 1}, Grid{70, 5, 0, 1, 0, 1},
                        Grid{96, 96, 0, 1, 0, 1}, Grid{2048, 4, 0, 1, 0, 1}}) {
    const Fixture fx = fixture("nowhere", g, {0.0f, 1.0f}, [](auto u, auto v, auto t, auto) {
      return std::array{u, v, pe::sqrt(-1.0 - u - t * t)};  // dz/du is NaN everywhere
    });
    const Recorded r = record(dev(), *pp, fx);
    ASSERT_TRUE(r.o.buffer);
    for (std::uint32_t st = 0; st < r.o.steps; ++st)
      for (std::uint32_t i = 0; i < r.o.count; ++i)
        ASSERT_TRUE(r.flags(st, i) & kabi::kFlagNormalUndetermined) << g.u << " x " << g.v << " step " << st << " sample " << i;
    expect_flags_by_rule(r, "nowhere");
  }
}

/// The seam words left by the last recording into the same buffers decide nothing: every word is written whole in every
/// recording (its workgroup's bits, zero included), so a range closed after a recording where it was open closes, one
/// open after a recording where it closed stays open, and one collapsed to a point after a recording where it closed is
/// not welded (its zeros keep their signs), each word for word as against a fresh reference.
TEST_P(Streams, AStaleSeamWordDecidesNothing) {
  using namespace seam;
  Prepasses pp = prepasses(dev(), GetParam());
  ASSERT_TRUE(pp.on && pp.off);
  struct Case {
    Fixture f;
    std::vector<float> closed;
    Closure closed_closes;
    std::vector<float> other;
  };
  std::vector<Case> cases;
  // The angle spans 2 pi - 0.5 max(1 - t, 0): open before t = 1, closed from it.
  cases.push_back({fixture("closes from t = 1", {48, 6, 0, 1, -1, 1}, {},
                           [](auto u, auto z, auto t, auto) {
                             const auto a = u * (kTau - 0.5 * pe::max(1.0 - t, 0.0 * t));
                             return std::array{pe::cos(a), pe::sin(a), z};
                           }),
                   {1.0f, 1.7f}, always(true, false), {0.0f, 0.6f}});
  cases.push_back({fixture("torus scaled by t", {48, 24, 0, 1, 0, 1}, {},
                           [](auto u, auto v, auto t, auto) {
                             auto q = torus(u, v, 0.0 * t);
                             return std::array{t * q[0], t * q[1], t * q[2]};
                           }),
                   {0.5f, 1.0f}, always(true, true), {0.0f, 0.0f}});
  for (const Case& c : cases) {
    auto s = prepare(*pp.on, c.f), ref = prepare(*pp.off, c.f);
    ASSERT_TRUE(s && ref);
    // Closed, then the other, then closed again, all into the surface's one output buffer.
    const Recorded c1 = record(dev(), *pp.on, *s, c.f, c.closed), o = record(dev(), *pp.on, *s, c.f, c.other),
                   c2 = record(dev(), *pp.on, *s, c.f, c.closed);
    ASSERT_TRUE(c1.o.buffer && o.o.buffer && c2.o.buffer) << c.f.name;
    EXPECT_EQ(c1.o.buffer, o.o.buffer) << c.f.name << ": the buffer was not reused";
    EXPECT_EQ(o.o.buffer, c2.o.buffer) << c.f.name << ": the buffer was not reused";
    const Recorded ro = record(dev(), *pp.off, *ref, c.f, c.other), rc = record(dev(), *pp.off, *ref, c.f, c.closed);
    expect_weld(o, ro, c.f, always(false, false));
    expect_weld(c2, rc, c.f, c.closed_closes);
    EXPECT_EQ(c1.w, c2.w) << c.f.name;
  }
}

/// Root I3 on the seam: the same job recorded twice gives the same words, every seam word included (each is written
/// whole in every recording), at a small grid, at examples/expr_surface's (64 x 96) and at 2^20 samples (1024 x 1024).
/// With PLD_K8S_DUMP_WORDS=<dir>, each job's words are also written there (K8.s's comparison with the in-kernel form).
TEST_P(Streams, SeamIsTheSameRunToRun) {
  using namespace seam;
  std::string err;
  auto pp = Prepass::create(dev(), options(GetParam()), err);
  ASSERT_TRUE(pp) << err;
  const char* dump = std::getenv("PLD_K8S_DUMP_WORDS");
  for (const Grid& g : {Grid{96, 48, 0, 1, 0, 1}, Grid{64, 96, 0, 1, 0, 1}, Grid{1024, 1024, 0, 1, 0, 1}}) {
    const Fixture fx = fixture("torus " + std::to_string(g.u) + " x " + std::to_string(g.v), g, {0.0f, 0.4f, 1.3f, 2.9f},
                               [](auto u, auto v, auto t, auto) { return torus(u, v, t); });
    const Recorded a = record(dev(), *pp, fx), b = record(dev(), *pp, fx);
    ASSERT_TRUE(a.o.buffer && b.o.buffer) << fx.name;
    EXPECT_EQ(a.w, b.w) << fx.name;
    if (dump)
      std::ofstream(std::string(dump) + "/" + name(GetParam()) + "-" + std::to_string(g.u) + "x" + std::to_string(g.v) + ".bin",
                    std::ios::binary)
          .write(reinterpret_cast<const char*>(a.w.data()), std::streamsize(a.w.size() * 4));
  }
}

/// The seam's dispatches are recorded only where a range can be welded (abi.h): never for a curve, explicit points
/// or a grid surface with the weld off, whose recordings dispatch what they did before the seam; two for each
/// recording of a grid surface with it on.
TEST_P(Streams, SeamDispatchesOnlyWhereItWelds) {
  using namespace seam;
  Prepasses pp = prepasses(dev(), GetParam());
  ASSERT_TRUE(pp.on && pp.off);
  const Fixture surface = fixture("torus", {48, 24, 0, 1, 0, 1}, {0.0f, 1.0f},
                                  [](auto u, auto v, auto t, auto) { return torus(u, v, t); });
  auto dispatches = [](Prepass& p) { return p.stats().seam_dispatches; };
  // A surface, weld on: two a recording.
  std::uint64_t before = dispatches(*pp.on);
  ASSERT_TRUE(record(dev(), *pp.on, surface).o.buffer);
  EXPECT_EQ(dispatches(*pp.on), before + 2);
  // A surface, weld off: none.
  before = dispatches(*pp.off);
  ASSERT_TRUE(record(dev(), *pp.off, surface).o.buffer);
  EXPECT_EQ(dispatches(*pp.off), before);
  // A curve (one parameter, gridV 1): none, and no seam words.
  {
    pe::Builder b;
    const auto u = b.param(0), t = b.time();
    const auto x = pe::cos(u + 0.0 * t), y = pe::sin(u), z = 0.0 * u;
    const std::uint32_t out[3] = {x.id, y.id, z.id};
    std::string err;
    auto c = pp.on->prepare(b.graph, out, 1, err, SurfaceOptions{});
    ASSERT_TRUE(c) << err;
    before = dispatches(*pp.on);
    rhi::CommandEncoder* enc = dev().beginCommands();
    const Outputs o = pp.on->record(*enc, *c, Grid{64, 1, 0, float(kTau), 0, 0}, std::vector<float>{0.5f});
    ASSERT_TRUE(o.buffer) << o.error;
    read_back(dev(), enc, o);
    EXPECT_EQ(dispatches(*pp.on), before);
    EXPECT_EQ(o.seam_words, 0u);
  }
  // Explicit points of a surface: none, and no seam words.
  {
    auto s = prepare(*pp.on, surface);
    ASSERT_TRUE(s);
    before = dispatches(*pp.on);
    const std::vector<float> uv = {0.0f, 0.0f, 0.5f, 0.5f, 1.0f, 1.0f};
    rhi::CommandEncoder* enc = dev().beginCommands();
    const Outputs o = pp.on->record_points(*enc, *s, uv, std::vector<float>{0.5f}, true);
    ASSERT_TRUE(o.buffer) << o.error;
    read_back(dev(), enc, o);
    EXPECT_EQ(dispatches(*pp.on), before);
    EXPECT_EQ(o.seam_words, 0u);
  }
}

TEST_F(Gpu, RecordRefusesWhatItCannotRun) {
  std::string err;
  auto pp = Prepass::create(dev(), options(Evaluator::Tape), err);
  auto other = Prepass::create(dev(), options(Evaluator::Kernel), err);
  ASSERT_TRUE(pp && other) << err;
  const SurfaceDef d = sphere();  // one leaf: Time
  auto s = pp->prepare(d.graph, d.out, 2, err);
  ASSERT_TRUE(s) << err;
  rhi::CommandEncoder* enc = dev().beginCommands();
  const float two[2] = {0, 1};
  EXPECT_NE(pp->record(*enc, *s, d.grid, {}).error.find("leaf_count"), std::string::npos);
  EXPECT_TRUE(pp->record(*enc, *s, d.grid, two).error.empty());  // two shutter steps
  EXPECT_NE(other->record(*enc, *s, d.grid, std::span(two, 1)).error.find("another pre-pass"), std::string::npos);
  const float odd[3] = {0, 0, 1};
  EXPECT_NE(pp->record_points(*enc, *s, odd, std::span(two, 1), true).error.find("pairs"), std::string::npos);
  dev().wait(dev().submit(enc));
  EXPECT_EQ(other->stats().tape_dispatches + other->stats().kernel_dispatches, 0u);
}

/// Surfaces dropped before their recordings are submitted, and outputs held past their
/// surface: no later surface's uploads or passes reach a buffer a recording still reads.
TEST_P(Streams, PooledBuffersOutliveTheirRecording) {
  std::string err;
  auto pp = Prepass::create(dev(), options(GetParam()), err);
  ASSERT_TRUE(pp) << err;
  auto line_at = [](double x) {
    pe::Builder b;
    const auto u = b.param(0), v = b.param(1);
    SurfaceDef s{{}, {(u * 0.0 + x).id, v.id, (u + 0.0 * b.time()).id}, {2, 2, 0, 1, 0, 1}};
    s.graph = std::move(b.graph);
    return s;
  };
  const float t = 0;
  rhi::CommandEncoder* enc = dev().beginCommands();
  rhi::Buffer* rb[2];
  for (int k = 0; k < 2; ++k) {
    const SurfaceDef d = line_at(10 + k);
    auto s = pp->prepare(d.graph, d.out, 2, err);  // dropped at the end of the iteration
    ASSERT_TRUE(s) << err;
    const Outputs o = pp->record(*enc, *s, d.grid, std::span(&t, 1));
    ASSERT_TRUE(o.buffer) << o.error;
    rb[k] = dev().createBuffer({4, rhi::kBufReadback | rhi::kBufCopyDst, "pool readback"});
    enc->copyBufferToBuffer(o.buffer, 0, rb[k], 0, 4);
  }
  dev().wait(dev().submit(enc));
  for (int k = 0; k < 2; ++k) {
    EXPECT_EQ(static_cast<const float*>(dev().mapRead(rb[k]))[0], 10.0f + k) << "surface " << k;
    dev().destroy(rb[k]);
  }

  // Outputs held keep their surface's buffer: a later surface of the same frame does not take it.
  const SurfaceDef a = line_at(20), c = line_at(21);
  Outputs held;
  {
    auto s = pp->prepare(a.graph, a.out, 2, err);
    rhi::CommandEncoder* e1 = dev().beginCommands();
    held = pp->record(*e1, *s, a.grid, std::span(&t, 1));
    dev().submit(e1);
  }
  {
    auto s = pp->prepare(c.graph, c.out, 2, err);
    rhi::CommandEncoder* e2 = dev().beginCommands();
    EXPECT_NE(pp->record(*e2, *s, c.grid, std::span(&t, 1)).buffer, held.buffer);
    rhi::Buffer* r = dev().createBuffer({4, rhi::kBufReadback | rhi::kBufCopyDst, "held readback"});
    e2->copyBufferToBuffer(held.buffer, 0, r, 0, 4);
    dev().wait(dev().submit(e2));
    EXPECT_EQ(static_cast<const float*>(dev().mapRead(r))[0], 20.0f);
    dev().destroy(r);
  }
}

}  // namespace

int main(int argc, char** argv) {
  ::testing::InitGoogleTest(&argc, argv);
  Env& e = env();
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    if (a == "--backend" && i + 1 < argc) {
      const std::string b = argv[++i];
      e.backend = b == "metal" ? rhi::Backend::Metal : rhi::Backend::Vulkan;
    } else if (a == "--out" && i + 1 < argc) {
      e.out = argv[++i];
    } else if (a == "--no-validation") {
      e.validation = false;
    }
  }
  const char* req = std::getenv("PALLADION_REQUIRE_GPU");
  e.require = req && std::strcmp(req, "1") == 0;
  e.dev = make_device(rhi::SyncMode::Derived);
  int rc = RUN_ALL_TESTS();
  if (e.dev && e.dev->errorCount() != 0) {
    std::fprintf(stderr, "%u backend errors\n", e.dev->errorCount());
    rc = 1;
  }
  e.dev.reset();  // before static destruction, which the backend's own statics may precede
  return rc;
}
