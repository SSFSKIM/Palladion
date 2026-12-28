// The kernel emitters without a GPU: every emitted SPIR-V module passes spirv-val, its
// resource interface is exactly kernel_bindings() with 4-byte array strides (so the
// layout the pipeline is checked against is the layout the code uses), loops are not
// unrolled, and a kernel depends on its graph's structure only.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <set>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

#include "palladion/eval/testing/reference_exprs.h"
#include "palladion/render/expr/abi.h"
#include "palladion/render/expr/emit.h"
#include "palladion/render/expr/kernel_bindings.h"
#include "palladion/render/expr/tape.h"

namespace pe = palladion::eval;
using namespace palladion::render::expr;

namespace {

Lowered must_lower(const pe::testing::ReferenceExpr& e) {
  std::string err;
  auto l = lower(e.graph, e.outputs, e.params, err);
  EXPECT_TRUE(l) << e.id << ": " << err;
  return *l;
}

/// spirv-val's verdict on a module (Vulkan 1.3 environment).
std::string validate(const std::vector<std::uint32_t>& words) {
  char path[] = "/tmp/pld-expr-XXXXXX";
  const int fd = mkstemp(path);
  if (fd < 0) return "cannot create a temporary file";
  if (write(fd, words.data(), words.size() * 4) != static_cast<ssize_t>(words.size() * 4)) return "short write";
  close(fd);
  // Run without a shell: the validator's path is configured, not quoted.
  std::string out;
  int pipefd[2];
  if (pipe(pipefd) != 0) return "cannot create a pipe";
  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);
  posix_spawn_file_actions_adddup2(&fa, pipefd[1], 1);
  posix_spawn_file_actions_adddup2(&fa, pipefd[1], 2);
  posix_spawn_file_actions_addclose(&fa, pipefd[0]);
  char tool[] = PLD_SPIRV_VAL, flag[] = "--target-env", env[] = "vulkan1.3";
  char* argv[] = {tool, flag, env, path, nullptr};
  pid_t pid = 0;
  const int spawned = posix_spawn(&pid, tool, &fa, nullptr, argv, environ);
  posix_spawn_file_actions_destroy(&fa);
  close(pipefd[1]);
  char buf[512];
  for (ssize_t n; (n = read(pipefd[0], buf, sizeof buf)) > 0;) out.append(buf, static_cast<std::size_t>(n));
  close(pipefd[0]);
  int status = 0;
  if (spawned != 0) out = std::string("cannot run ") + tool;
  else if (waitpid(pid, &status, 0) < 0 || !WIFEXITED(status)) out = "spirv-val did not exit";
  else if (WEXITSTATUS(status) != 0 && out.empty()) out = "spirv-val failed";
  unlink(path);
  return out;
}

struct Interface {
  std::map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> binding;  // variable -> (set, binding)
  std::map<std::uint32_t, std::uint32_t> var_type;                           // variable -> pointer type
  std::map<std::uint32_t, std::uint32_t> pointee;                            // pointer type -> struct
  std::set<std::uint32_t> readonly_struct, block;
  std::map<std::uint32_t, std::uint32_t> stride;                             // array type -> stride
  std::map<std::uint32_t, std::uint32_t> member;                             // struct -> member type
};

Interface parse(const std::vector<std::uint32_t>& w) {
  Interface f;
  for (std::size_t i = 5; i < w.size();) {
    const std::uint32_t n = w[i] >> 16, op = w[i] & 0xFFFF;
    const std::uint32_t* a = &w[i + 1];
    if (op == 71 && a[1] == 34) f.binding[a[0]].first = a[2];       // DescriptorSet
    if (op == 71 && a[1] == 33) f.binding[a[0]].second = a[2];      // Binding
    if (op == 71 && a[1] == 6) f.stride[a[0]] = a[2];               // ArrayStride
    if (op == 71 && a[1] == 2) f.block.insert(a[0]);                // Block
    if (op == 72 && a[2] == 24) f.readonly_struct.insert(a[0]);     // NonWritable member
    if (op == 59 && a[2] == 12) f.var_type[a[1]] = a[0];            // StorageBuffer variable
    if (op == 32 && a[1] == 12) f.pointee[a[0]] = a[2];             // StorageBuffer pointer
    if (op == 30 && n == 3) f.member[a[0]] = a[1];                  // one-member struct
    i += n;
  }
  return f;
}

}  // namespace

TEST(EmitSpirv, ReferenceExpressionsValidate) {
  EmitOptions with;
  with.derivative_stream = true;
  for (const auto& e : pe::testing::reference_expressions()) {
    const Lowered l = must_lower(e);
    EXPECT_EQ(validate(emit_spirv(l)), "") << e.id;
    // The derivative stream changes the kernel (it is in the pre-pass's kernel key).
    const auto spv = emit_spirv(l, with);
    EXPECT_EQ(validate(spv), "") << e.id << " with the derivative stream";
    EXPECT_NE(spv, emit_spirv(l)) << e.id;
    EXPECT_NE(emit_msl(l, with), emit_msl(l)) << e.id;
  }
  EXPECT_EQ(validate(emit_spirv(must_lower(pe::testing::epicycles(200)))), "");
}

TEST(EmitSpirv, EveryOperationValidates) {
  // One graph using every op of the table, with a nested loop and Bool states.
  pe::Builder b;
  const auto u = b.param(0), v = b.param(1), t = b.time(), r = b.read(0);
  std::vector<pe::E> terms;
  for (const pe::OpRow& row : pe::op_table()) {
    if (row.flags & (pe::kLeaf | pe::kLoop | pe::kOfGrid | pe::kOfKernel) || row.op == ExprOp::ScaleColor) continue;
    const auto x = u + 0.25, y = v * 0.5 + 0.1;
    if (row.op == ExprOp::Sampled) {
      auto t = std::make_shared<pe::SampledTable>();
      t->dims = 2, t->values = {0, 1, 4, 2, 3, 5};
      terms.insert(terms.end(), {b.sampled(t, 0, x, 0), b.sampled(t, 0, x, 1), b.sampled(t, 0, y, 1)});
      continue;
    }
    if (row.op == ExprOp::Random) {
      const pe::E of[3] = {pe::floor(9.0 * x), pe::floor(9.0 * y), t};
      for (std::size_t k = 1; k <= 3; ++k) terms.push_back(b.random(std::uint32_t(k) << 30, {of, k}));
      continue;
    }
    switch (row.arity) {
      case 1:
        terms.push_back(row.operands[0] == pe::Operand::Bool ? pe::select(b.op(row.op, pe::lt(x, y)), x, y)
                                                              : b.op(row.op, x));
        break;
      case 2:
        terms.push_back(row.operands[0] == pe::Operand::Bool ? pe::select(b.op(row.op, pe::lt(x, y), pe::lt(y, t)), x, y)
                        : row.result == pe::Operand::Bool    ? pe::select(b.op(row.op, x, y), x, y)
                                                             : b.op(row.op, x, y));
        break;
      case 3: terms.push_back(b.op(row.op, pe::lt(x, y), x, y)); break;
    }
  }
  pe::E sum = r;
  for (const auto& x : terms) sum = sum + x;
  const auto loop = b.loop(4, {sum, pe::lt(u, v)}, [&](pe::E k, std::span<const pe::E> s) {
    const auto inner = b.loop(2, {s[0]}, [&](pe::E j, std::span<const pe::E> q) { return std::vector<pe::E>{q[0] * 0.5 + j}; });
    return std::vector<pe::E>{pe::select(s[1], inner[0] + k, inner[0] - k), b.op(ExprOp::Not, s[1])};
  });
  std::string err;
  const auto l = lower(b.graph, std::vector<std::uint32_t>{loop[0].id, sum.id, u.id}, 2, err);
  ASSERT_TRUE(l) << err;
  EXPECT_EQ(validate(emit_spirv(*l)), "");
  const std::string msl = emit_msl(*l);
  EXPECT_NE(msl.find("fast::atan2"), std::string::npos);
  EXPECT_NE(msl.find("for (uint"), std::string::npos);
}

TEST(EmitSpirv, InterfaceIsTheDeclaredBindings) {
  const auto spv = emit_spirv(must_lower(pe::testing::reference_expressions()[18]));
  const Interface f = parse(spv);
  ASSERT_EQ(f.var_type.size(), kernel_bindings().size());
  std::set<std::uint32_t> seen;
  for (const auto& [var, ptr] : f.var_type) {
    const auto [set, binding] = f.binding.at(var);
    const std::uint32_t s = f.pointee.at(ptr);
    EXPECT_TRUE(f.block.count(s));
    EXPECT_EQ(f.stride.at(f.member.at(s)), 4u) << "binding " << binding;
    const auto& use = kernel_bindings()[binding];
    EXPECT_EQ(set, use.group);
    EXPECT_EQ(binding, use.binding);
    EXPECT_EQ(f.readonly_struct.count(s) == 1, use.type == palladion::rhi::BindingType::StorageBufferReadOnly)
        << "binding " << binding;
    seen.insert(binding);
  }
  EXPECT_EQ(seen.size(), static_cast<std::size_t>(palladion::render::expr::abi::kBindingCount));
}

TEST(Emit, LoopsAreLoopsInBothTargets) {
  const Lowered l10 = must_lower(pe::testing::epicycles(10)), l200 = must_lower(pe::testing::epicycles(200));
  // The same code but for the trip count and constants hash-consed differently.
  EXPECT_NEAR(double(emit_spirv(l10).size()), double(emit_spirv(l200).size()), 16);
  const std::string m10 = emit_msl(l10), m200 = emit_msl(l200);
  EXPECT_NEAR(double(m10.size()), double(m200.size()), 64);
  EXPECT_NE(m200.find("< 200u"), std::string::npos);
}

TEST(Emit, AKernelDependsOnItsStructureOnly) {
  auto make = [](double a) {
    pe::Builder b;
    const auto u = b.param(0), v = b.param(1);
    std::string err;
    return *lower(b.graph, std::vector<std::uint32_t>{(pe::cos(u) * a).id, (pe::sin(u) * a).id, (v + b.time()).id}, 2, err);
  };
  const Lowered a = make(1.5), b = make(-7.25);
  EXPECT_EQ(a.structure, b.structure);
  EXPECT_EQ(emit_spirv(a), emit_spirv(b));
  EXPECT_EQ(emit_msl(a), emit_msl(b));
  EmitOptions n;
  n.nonce = 12345;
  EXPECT_NE(emit_spirv(a, n), emit_spirv(a));
  EXPECT_EQ(validate(emit_spirv(a, n)), "");
}

TEST(EmitMsl, MathModeIsChosenByName) {
  const Lowered l = must_lower(pe::testing::reference_expressions()[0]);
  EXPECT_NE(emit_msl(l).find("fast::sin"), std::string::npos);
  EmitOptions precise;
  precise.metal_fast_math = false;
  const std::string p = emit_msl(l, precise);
  EXPECT_EQ(p.find("fast::"), std::string::npos);
  EXPECT_NE(p.find("precise::sin"), std::string::npos);
}

// A read of another node (C3 AD6) is a third leaf class costing exactly what time
// costs on the GPU: the same graph with a Read where a Time was emits the same MSL,
// SPIR-V and tape, only the leaf's value (filled per step by the snapshot producer)
// differs.
TEST(Emit, AReadEmitsWhatTimeEmits) {
  for (const auto& e : pe::testing::reference_expressions()) {
    pe::Graph g = e.graph;
    bool any = false;
    for (pe::ExprNode& n : g.nodes)
      if (n.op == ExprOp::Time) n.op = ExprOp::Read, n.index = 0, any = true;
    if (!any) continue;
    std::string err;
    const auto a = lower(e.graph, e.outputs, e.params, err);
    const auto b = lower(g, e.outputs, e.params, err);
    ASSERT_TRUE(a && b) << e.id << ": " << err;
    EXPECT_EQ(emit_msl(*a), emit_msl(*b)) << e.id;
    EXPECT_EQ(emit_spirv(*a), emit_spirv(*b)) << e.id;
    const auto ta = compile_tape(*a, err), tb = compile_tape(*b, err);
    ASSERT_TRUE(ta && tb) << e.id << ": " << err;
    EXPECT_EQ(ta->words, tb->words) << e.id;
  }
}
