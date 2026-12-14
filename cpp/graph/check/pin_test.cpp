// The pin's evidence at build time (evidence.h; C12's writer's ruling on the fusion control, part (c)): the compiled
// modules read on the CPU, failing on a module of the required set that is not pinned as it claims. A ctest in unit
// and unit-sanitize: the SPIR-V half everywhere, the Metal half where the host has Apple's Metal compiler (macOS).
//
//   required set   every module of pld_graph_shaders and pld_graph_hw_shaders: built NO_CONTRACT, NoContraction on
//                  every binary32 add, subtract and multiply in its SPIR-V, the contract(off) pragma in its Metal text,
//                  no fused multiply-add in Metal's intermediate code, and no fma: no N3 kernel that produces a product
//                  in a graph calls fma
//   the control    the unpinned build of the fused kernels (pld_graph_control_shaders) lacks the marks, and Metal
//                  contracts it: the reading can see what it looks for
//   the probe      the one module that calls fma (probe.slang): its fma is there on both targets
#include <gtest/gtest.h>

#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include <fcntl.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

extern "C" char** environ;

#include "evidence.h"
#include "palladion/shaders/pld_graph_control_shaders.h"
#include "palladion/shaders/pld_graph_hw_shaders.h"
#include "palladion/shaders/pld_graph_probe_free_shaders.h"
#include "palladion/shaders/pld_graph_probe_shaders.h"
#include "palladion/shaders/pld_graph_shaders.h"

namespace palladion::graph::check {
namespace {

namespace sh = palladion::graph::shaders;
using Module = std::shared_ptr<const gpu::ShaderModule>;

std::vector<Module> required() {
  return {sh::ops(),          sh::fused(),        sh::kinds(),        sh::pkg_texel(),
          sh::pkg_texel_h16(),  sh::pkg_effect(),   sh::pkg_grain(),    sh::pkg_filter(),
          sh::effect_encode(),  sh::grain_encode(), sh::cost(),         sh::unorm8_check(),   sh::shutter(),
          sh::run_ops(),
          palladion::graph::hw::fused_hw8(), palladion::graph::hw::fused_hw16(), palladion::graph::hw::cost_hw()};
}

bool calls_fma(const std::string& msl) {
  for (std::size_t at = msl.find("fma("); at != std::string::npos; at = msl.find("fma(", at + 1)) {
    const char before = at ? msl[at - 1] : ' ';
    if (!(std::isalnum(static_cast<unsigned char>(before)) || before == '_')) return true;
  }
  return false;
}

TEST(Pin, RequiredModulesMarkEveryOperationAndCallNoFma) {
  for (const Module& m : required()) {
    SCOPED_TRACE(m->id);
    EXPECT_TRUE(m->noContract);
    const SpirvReading r = read_spirv(m->spirv);
    ASSERT_TRUE(r.valid);
    std::printf("pin %s: %u of %u binary32 add, subtract and multiply results marked NoContraction; %u fma\n",
                m->id.c_str(), r.marked, r.arithmetic, r.fma);
    EXPECT_EQ(r.marked, r.arithmetic) << r.arithmetic - r.marked << " operations without NoContraction";
    EXPECT_EQ(r.fma, 0u);
    EXPECT_NE(m->msl.find("#pragma METAL fp contract(off)"), std::string::npos);
    EXPECT_FALSE(calls_fma(m->msl));
  }
}

TEST(Pin, TheUnpinnedBuildLacksTheMarks) {
  const Module m = palladion::graph::control::fused();
  EXPECT_FALSE(m->noContract);
  const SpirvReading r = read_spirv(m->spirv);
  ASSERT_TRUE(r.valid);
  EXPECT_GT(r.arithmetic, 0u);
  EXPECT_EQ(r.marked, 0u);
  // The pinned build of the same source has as many operations, each marked.
  EXPECT_EQ(read_spirv(sh::fused()->spirv).arithmetic, r.arithmetic);
}

TEST(Pin, TheProbeCallsFmaOnBothTargets) {
  for (const Module& m : {palladion::graph::probe::probe(), palladion::graph::probe_free::probe()}) {
    SCOPED_TRACE(m->id);
    EXPECT_GT(read_spirv(m->spirv).fma, 0u);
    EXPECT_TRUE(calls_fma(m->msl));
  }
  const SpirvReading pinned = read_spirv(palladion::graph::probe::probe()->spirv);
  EXPECT_EQ(pinned.marked, pinned.arithmetic);
  EXPECT_EQ(read_spirv(palladion::graph::probe_free::probe()->spirv).marked, 0u);
}

// ---- Running a program without a shell ------------------------------------------------------------------------------

/// Runs `argv` (argv[0] found on PATH) with no shell between, so no argument is ever parsed again, its output and
/// errors to the file `log` (discarded when empty). Its exit status, or -1 when it did not start or was ended by a signal.
int run_argv(const std::vector<std::string>& argv, const std::string& log) {
  std::vector<char*> args;
  for (const std::string& a : argv) args.push_back(const_cast<char*>(a.c_str()));
  args.push_back(nullptr);
  posix_spawn_file_actions_t fa;
  if (posix_spawn_file_actions_init(&fa) != 0) return -1;
  const char* out = log.empty() ? "/dev/null" : log.c_str();
  posix_spawn_file_actions_addopen(&fa, 1, out, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  posix_spawn_file_actions_adddup2(&fa, 1, 2);
  pid_t pid = 0;
  const int started = posix_spawnp(&pid, args[0], &fa, nullptr, args.data(), environ);
  posix_spawn_file_actions_destroy(&fa);
  if (started != 0) return -1;
  int status = 0;
  while (::waitpid(pid, &status, 0) < 0)
    if (errno != EINTR) return -1;
  return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

std::string read_file(const std::filesystem::path& p) {
  std::ifstream f(p);
  return std::string(std::istreambuf_iterator<char>(f), {});
}

// The helper itself, on every host: the arguments reach the program as they are (a quote, spaces and a dollar sign in
// a path are not a shell's), and a failing program's status and output come back.
TEST(Pin, ProgramsRunWithoutAShell) {
  const std::filesystem::path dir =
      std::filesystem::temp_directory_path() / ("pld-pin-argv-" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir);
  const std::filesystem::path odd = dir / "it's a $HOME; file";
  EXPECT_EQ(run_argv({"touch", odd.string()}, ""), 0);
  EXPECT_TRUE(std::filesystem::exists(odd));
  const std::filesystem::path log = dir / "log";
  EXPECT_EQ(run_argv({"sh", "-c", "echo refused >&2; exit 3"}, log.string()), 3);
  EXPECT_EQ(read_file(log), "refused\n");
  EXPECT_EQ(run_argv({"pld-no-such-program-anywhere"}, ""), -1);
  std::filesystem::remove_all(dir);
}

// ---- The Metal half: Apple's compiler, under the backend's options (MTLMathModeSafe), to LLVM IR ---------------------

/// Whether the host has Apple's Metal compiler (the only case the Metal half skips); `why` says what it lacks.
bool metal_compiler(std::string* why) {
#ifdef __APPLE__
  if (run_argv({"xcrun", "-sdk", "macosx", "-f", "metal"}, "") == 0) return true;
  *why = "xcrun finds no Metal compiler";
#else
  *why = "no Metal compiler on this host (the Metal half is read on macOS)";
#endif
  return false;
}

/// The module's Metal text compiled to LLVM IR, or empty with `why` (the compiler's own output) when it failed.
std::string metal_ir(const gpu::ShaderModule& m, std::string* why) {
  const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("pld-pin-" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir);
  const std::filesystem::path src = dir / (m.id + ".metal"), ir = dir / (m.id + ".ll"), log = dir / (m.id + ".log");
  std::ofstream(src) << m.msl;
  const int status = run_argv({"xcrun", "-sdk", "macosx", "metal", "-fmetal-math-mode=safe", "-S", "-emit-llvm", "-x",
                               "metal", src.string(), "-o", ir.string()},
                              log.string());
  std::string out;
  if (status == 0) out = read_file(ir);
  if (out.empty())
    *why = "the Metal compiler gave no intermediate code for " + m.id + " (status " + std::to_string(status) +
           "): " + read_file(log);
  std::filesystem::remove_all(dir);
  return out;
}

std::size_t count(const std::string& s, const std::string& what) {
  std::size_t n = 0;
  for (std::size_t at = s.find(what); at != std::string::npos; at = s.find(what, at + 1)) ++n;
  return n;
}
/// Fused multiply-adds in LLVM IR, declared or called: a contraction (llvm.fmuladd) or an fma (llvm.fma, air.fma).
std::size_t fused(const std::string& ir) {
  return count(ir, "@llvm.fmuladd") + count(ir, "@llvm.fma.") + count(ir, "@air.fma");
}

// Skipped only where the host has no Metal compiler; where it has one, every module must compile to intermediate code
// (a refusal fails, naming the module and the compiler's words).
TEST(Pin, MetalIntermediateCodeHasNoFusedMultiplyAdd) {
  std::string why;
  if (!metal_compiler(&why)) GTEST_SKIP() << why;
  for (const Module& m : required()) {
    SCOPED_TRACE(m->id);
    const std::string ir = metal_ir(*m, &why);
    ASSERT_FALSE(ir.empty()) << why;
    EXPECT_EQ(fused(ir), 0u);
  }
  // The reading's control: the unpinned fused kernels are contracted, and the probe's fma is there.
  const std::string control = metal_ir(*palladion::graph::control::fused(), &why);
  ASSERT_FALSE(control.empty()) << why;
  EXPECT_GT(count(control, "llvm.fmuladd"), 0u);
  const std::string probe = metal_ir(*palladion::graph::probe::probe(), &why);
  ASSERT_FALSE(probe.empty()) << why;
  EXPECT_GT(fused(probe), 0u);
}

}  // namespace
}  // namespace palladion::graph::check
