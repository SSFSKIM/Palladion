// The expression modules without a GPU (D17): the generated interpreter and seam take the 56-byte block at every entry;
// the Kernel evaluator's MSL is today's text with the two prologue replacements and nothing else; its SPIR-V target is
// valid for Vulkan 1.3 and writes today's arithmetic, instruction for instruction; a module's id carries its structure
// and emit options.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "fixtures.h"
#include "palladion/render/expr/emit.h"
#include "palladion/render/exprnodes/kernels.h"
#include "palladion/shaders/pld_exprnodes_control_shaders.h"
#include "palladion/shaders/pld_exprnodes_shaders.h"

namespace palladion::render::exprnodes::test {
namespace {

TEST(ExprModules, EveryEntryTakesTheFiftySixByteBlockAndSixtyFourThreads) {
  const std::vector<std::string> interp = {"exprInterpret", "exprFixup", "exprFlags"};
  const std::vector<std::string> seam = {"exprSeamDecide", "exprSeamCopy"};
  const std::vector<std::pair<std::shared_ptr<const gpu::ShaderModule>, std::vector<std::string>>> modules = {
      {shaders::exprnodes_interp(), interp}, {shaders::exprnodes_seam(), seam},
      {controls::exprnodes_a_interp(), interp}, {controls::exprnodes_f_interp(), interp},
      {controls::exprnodes_i_interp(), interp}, {controls::exprnodes_s_seam(), seam}};
  for (const auto& [m, entries] : modules) {
    // Compiled as today's are: without the noContract mark (identity with today's needs today's contraction).
    EXPECT_FALSE(m->noContract) << m->id;
    for (const std::string& e : entries) {
      EXPECT_EQ(gpu::pushBytesOf(*m, e), sizeof(ExprPush)) << m->id << " " << e;
      EXPECT_EQ(gpu::groupThreadsOf(*m, e), 64u) << m->id << " " << e;
    }
  }
}

std::optional<expr::Lowered> lowered(const SurfaceCase& c) {
  std::string e;
  auto l = expr::lower(c.graph, c.outputs, 2, e);
  EXPECT_TRUE(l) << c.name << ": " << e;
  return l;
}

TEST(ExprModules, TheMslKernelIsTodaysTextWithTwoPrologueReplacements) {
  for (const SurfaceCase& c : corpus_cases()) {
    auto l = lowered(c);
    if (!l) continue;
    const expr::EmitOptions o = production_emit_options();
    const std::string today = expr::emit_msl(*l, o);
    std::string ours = kernel_msl(*l, o);
    const std::string bases = "    uint sample_base;\n    uint step_base;\n    uint group_base;\n";
    const std::string rebase = "    uint3 gid = uint3(gid_chunk.x + g->sample_base, gid_chunk.y + g->step_base, gid_chunk.z);\n";
    ASSERT_NE(ours.find(bases), std::string::npos) << c.name;
    ASSERT_NE(ours.find(rebase), std::string::npos) << c.name;
    ours.erase(ours.find(bases), bases.size());
    ours.erase(ours.find(rebase), rebase.size());
    ours.replace(ours.find("uint3 gid_chunk [[thread_position_in_grid]]"), 15, "uint3 gid");
    EXPECT_EQ(ours, today) << c.name;
  }
}

/// The instructions that compute (float arithmetic, extended instructions by number, comparisons, selects, conversions
/// and logic), in order: what NVIDIA's compiler contracts or not.
std::vector<std::uint32_t> arithmetic(const std::vector<std::uint32_t>& w) {
  std::vector<std::uint32_t> out;
  for (std::size_t i = 5; i < w.size();) {
    const std::uint32_t op = w[i] & 0xFFFF, n = w[i] >> 16;
    const bool computes = (op >= 112 && op <= 124) || (op >= 126 && op <= 141 && op != 128 && op != 130 && op != 132 &&
                                                       op != 134 && op != 137) ||
                          (op >= 156 && op <= 191) || op == 169;
    if (op == 12 /*OpExtInst*/) out.push_back(0x10000 | w[i + 4]);
    else if (computes) out.push_back(op);
    i += n ? n : 1;
  }
  return out;
}

bool spirv_valid(const std::vector<std::uint32_t>& words, std::string& said) {
  const auto dir = std::filesystem::temp_directory_path() / ("pld-exprnodes-" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir);
  const auto path = dir / "kernel.spv";
  {
    std::ofstream f(path, std::ios::binary);
    f.write(reinterpret_cast<const char*>(words.data()), std::streamsize(words.size() * 4));
  }
  const std::string cmd = std::string("\"") + PLD_SPIRV_VAL + "\" --target-env vulkan1.3 \"" + path.string() + "\" 2>&1";
  FILE* p = ::popen(cmd.c_str(), "r");
  if (!p) return false;
  char buf[512];
  while (std::fgets(buf, sizeof buf, p)) said += buf;
  const int rc = ::pclose(p);
  std::filesystem::remove_all(dir);
  return rc == 0;
}

/// Compiles MSL with the toolchain's offline Metal compiler (macOS); false with what it said.
bool msl_compiles(const std::string& msl, std::string& said) {
  const auto dir = std::filesystem::temp_directory_path() / ("pld-exprnodes-msl-" + std::to_string(::getpid()));
  std::filesystem::create_directories(dir);
  const auto path = dir / "kernel.metal";
  {
    std::ofstream f(path);
    f << msl;
  }
  const std::string cmd = "xcrun -sdk macosx metal -c \"" + path.string() + "\" -o \"" + (dir / "kernel.air").string() +
                          "\" 2>&1";
  FILE* p = ::popen(cmd.c_str(), "r");
  if (!p) return false;
  char buf[512];
  while (std::fgets(buf, sizeof buf, p)) said += buf;
  const int rc = ::pclose(p);
  std::filesystem::remove_all(dir);
  return rc == 0;
}

// Every MSL module compiles offline: the generated interpreter and seam, the controls, and the corpus's kernels.
TEST(ExprModules, EveryMslModuleCompiles) {
#ifndef __APPLE__
  GTEST_SKIP() << "the offline Metal compiler is macOS's";
#else
  if (std::system("xcrun -sdk macosx -f metal > /dev/null 2>&1") != 0) GTEST_SKIP() << "no Metal toolchain";
  std::vector<std::pair<std::string, std::string>> mods;
  for (const auto& m : {shaders::exprnodes_interp(), shaders::exprnodes_seam(), controls::exprnodes_a_interp(),
                        controls::exprnodes_f_interp(), controls::exprnodes_i_interp(), controls::exprnodes_s_seam()})
    mods.emplace_back(m->id, m->msl);
  for (const SurfaceCase& c : corpus_cases()) {
    auto l = lowered(c);
    if (l) mods.emplace_back(c.name, kernel_msl(*l, production_emit_options()));
  }
  for (const auto& [name, msl] : mods) {
    std::string said;
    EXPECT_TRUE(msl_compiles(msl, said)) << name << ": " << said;
  }
#endif
}

TEST(ExprModules, TheSpirvTargetIsValidAndWritesTodaysArithmetic) {
  for (const SurfaceCase& c : corpus_cases()) {
    auto l = lowered(c);
    if (!l) continue;
    const expr::EmitOptions o = production_emit_options();
    const std::vector<std::uint32_t> ours = kernel_spirv(*l, o), today = expr::emit_spirv(*l, o);
    std::string said;
    EXPECT_TRUE(spirv_valid(ours, said)) << c.name << ": " << said;
    EXPECT_EQ(arithmetic(ours), arithmetic(today)) << c.name;
  }
}

TEST(ExprModules, AKernelModuleIsNamedByItsStructureAndOptions) {
  const auto cases = two_orders();
  auto l = lowered(cases[0]);
  ASSERT_TRUE(l);
  const auto m = kernel_module(*l, production_emit_options());
  EXPECT_EQ(m->id, "exprnodes.kernel." + l->structure.hex() + ".fast1.deriv0");
  EXPECT_FALSE(m->noContract);
  ASSERT_EQ(m->entries.size(), 1u);
  EXPECT_EQ(m->entries[0].name, expr::kKernelEntry);
  EXPECT_EQ(m->entries[0].threads[0], 64u);
  EXPECT_EQ(m->entries[0].pushBytes, sizeof(ExprPush));
  EXPECT_EQ(m->entries[0].pushIndex, 0u);
  EXPECT_FALSE(m->msl.empty());
  EXPECT_EQ(m->spirv.size() % 4, 0u);
  expr::EmitOptions precise = production_emit_options();
  precise.metal_fast_math = false;
  EXPECT_NE(kernel_module_id(l->structure, precise), m->id);
}

}  // namespace
}  // namespace palladion::render::exprnodes::test
