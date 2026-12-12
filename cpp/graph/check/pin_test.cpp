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
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#ifdef __APPLE__
#include <unistd.h>
#endif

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
  return {sh::ops(),     sh::fused(),         sh::kinds(), sh::pkg_texel(), sh::pkg_effect(), sh::pkg_filter(),
          sh::effect_encode(), sh::cost(), palladion::graph::hw::fused_hw8(), palladion::graph::hw::fused_hw16(),
          palladion::graph::hw::cost_hw()};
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

// ---- The Metal half: Apple's compiler, under the backend's options (MTLMathModeSafe), to LLVM IR ---------------------

/// The module's Metal text compiled to LLVM IR, or empty with `why` when the host has no Metal compiler.
std::string metal_ir(const gpu::ShaderModule& m, std::string* why) {
#ifdef __APPLE__
  if (std::system("xcrun -sdk macosx -f metal >/dev/null 2>&1") != 0) {
    *why = "xcrun finds no Metal compiler";
    return {};
  }
  const std::filesystem::path dir = std::filesystem::temp_directory_path() / ("pld-pin-" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir);
  const std::filesystem::path src = dir / (m.id + ".metal"), ir = dir / (m.id + ".ll");
  std::ofstream(src) << m.msl;
  const std::string cmd = "xcrun -sdk macosx metal -fmetal-math-mode=safe -S -emit-llvm -x metal '" + src.string() +
                          "' -o '" + ir.string() + "' 2>/dev/null";
  std::string out;
  if (std::system(cmd.c_str()) == 0) {
    std::ifstream f(ir);
    out.assign(std::istreambuf_iterator<char>(f), {});
  } else {
    *why = "the Metal compiler refused " + m.id;
  }
  std::filesystem::remove_all(dir);
  return out;
#else
  (void)m;
  *why = "no Metal compiler on this host (the Metal half is read on macOS)";
  return {};
#endif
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

TEST(Pin, MetalIntermediateCodeHasNoFusedMultiplyAdd) {
  std::string why;
  if (metal_ir(*sh::ops(), &why).empty() && !why.empty()) GTEST_SKIP() << why;
  for (const Module& m : required()) {
    SCOPED_TRACE(m->id);
    const std::string ir = metal_ir(*m, &why);
    ASSERT_FALSE(ir.empty()) << why;
    EXPECT_EQ(fused(ir), 0u);
  }
  // The reading's control: the unpinned fused kernels are contracted, and the probe's fma is there.
  EXPECT_GT(count(metal_ir(*palladion::graph::control::fused(), &why), "llvm.fmuladd"), 0u) << why;
  EXPECT_GT(fused(metal_ir(*palladion::graph::probe::probe(), &why)), 0u) << why;
}

}  // namespace
}  // namespace palladion::graph::check
