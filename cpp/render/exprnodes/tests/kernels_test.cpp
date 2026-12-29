// The expression modules without a GPU (D17): the generated module takes the 56-byte block at every entry; the Kernel
// evaluator's MSL compiles and its SPIR-V is valid for Vulkan 1.3; every operation of both is rounded by itself; a module's
// id carries its structure and emit options.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <set>

#include "fixtures.h"
#include "palladion/render/expr/emit.h"
#include "palladion/render/exprnodes/kernels.h"
#include "palladion/shaders/pld_exprnodes_control_shaders.h"
#include "palladion/shaders/pld_exprnodes_shaders.h"

namespace palladion::render::exprnodes::test {
namespace {

/// The generated module, and the negative controls' of it.
std::vector<std::shared_ptr<const gpu::ShaderModule>> generated() {
  return {shaders::exprnodes_fused(), controls::exprnodes_a_fused(), controls::exprnodes_f_fused(),
          controls::exprnodes_i_fused(), controls::exprnodes_s_fused()};
}

TEST(ExprModules, EveryEntryTakesTheFiftySixByteBlockAndSixtyFourThreads) {
  for (const auto& m : generated()) {
    EXPECT_TRUE(m->noContract) << m->id;
    for (const char* e : {"exprInterpretFused", "exprFixupFused", "exprFlagsFused"}) {
      EXPECT_EQ(gpu::pushBytesOf(*m, e), sizeof(ExprPush)) << m->id << " " << e;
      EXPECT_EQ(gpu::groupThreadsOf(*m, e), 64u) << m->id << " " << e;
    }
  }
}

TEST(ExprModules, APatchsEntriesTakeTheirBlockAndSixtyFourThreads) {
  const auto m = shaders::patches();
  EXPECT_TRUE(m->noContract);
  for (const char* e : {"exprPlacePatches", "exprFixupPatches", "exprFlagsPatches"}) {
    EXPECT_EQ(gpu::pushBytesOf(*m, e), sizeof(ExprPush)) << e;
    EXPECT_EQ(gpu::groupThreadsOf(*m, e), 64u) << e;
  }
}

std::optional<expr::Lowered> lowered(const SurfaceCase& c) {
  std::string e;
  auto l = expr::lower(c.graph, c.outputs, 2, e);
  EXPECT_TRUE(l) << c.name << ": " << e;
  return l;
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
[[maybe_unused]] bool msl_compiles(const std::string& msl, std::string& said) {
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

// Every MSL module compiles offline: the generated ones and the corpus's kernels.
TEST(ExprModules, EveryMslModuleCompiles) {
#ifndef __APPLE__
  GTEST_SKIP() << "the offline Metal compiler is macOS's";
#else
  if (std::system("xcrun -sdk macosx -f metal > /dev/null 2>&1") != 0) GTEST_SKIP() << "no Metal toolchain";
  std::vector<std::pair<std::string, std::string>> mods;
  for (const auto& m : generated()) mods.emplace_back(m->id, m->msl);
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

TEST(ExprModules, TheSpirvTargetIsValid) {
  for (const SurfaceCase& c : corpus_cases()) {
    auto l = lowered(c);
    if (!l) continue;
    std::string said;
    EXPECT_TRUE(spirv_valid(kernel_spirv(*l, production_emit_options()), said)) << c.name << ": " << said;
  }
}

// A row's formula reads whole numbers' bits, which no surface of the corpus does.
TEST(ExprModules, TheSpirvTargetOfARandomNumberIsValid) {
  eval::Builder b;
  const eval::E row = b.param(0), of[3] = {row, floor(row / 100.0), b.constant(-7)};
  std::vector<std::uint32_t> outputs;
  for (std::size_t k = 1; k <= 3; ++k) outputs.push_back(b.random(3000000000u + std::uint32_t(k), {of, k}).id);
  std::string said;
  const auto l = expr::lower_rows(b.graph, outputs, said);
  ASSERT_TRUE(l) << said;
  EXPECT_TRUE(spirv_valid(kernel_spirv(*l, production_emit_options()), said)) << said;
}

// The mark is what the code says (kernels.h): NoContraction on every result of the kernels' floating-point arithmetic, and
// Metal's contraction off before anything else.
TEST(ExprModules, EveryOperationOfAKernelIsRoundedByItself) {
  const std::set<std::uint32_t> arithmetic = {127, 129, 131, 133, 136, 140, 141, 142, 148};  // OpFNegate to OpDot, those of floats
  std::size_t operations = 0;
  for (const SurfaceCase& c : corpus_cases()) {
    auto l = lowered(c);
    if (!l) continue;
    const std::vector<std::uint32_t> words = kernel_spirv(*l, production_emit_options());
    std::set<std::uint32_t> marked, results;
    for (std::size_t i = 5; i < words.size(); i += words[i] >> 16) {
      const std::uint32_t op = words[i] & 0xFFFF;
      if (op == 71 /*OpDecorate*/ && words[i + 2] == 42 /*NoContraction*/) marked.insert(words[i + 1]);
      if (arithmetic.contains(op)) results.insert(words[i + 2]);
    }
    EXPECT_EQ(marked, results) << c.name;
    operations += results.size();
    EXPECT_TRUE(kernel_msl(*l, production_emit_options()).starts_with("#pragma METAL fp contract(off)\n")) << c.name;
  }
  EXPECT_GT(operations, 1000u);
}

TEST(ExprModules, AKernelModuleIsNamedByItsStructureAndOptions) {
  const auto cases = two_orders();
  auto l = lowered(cases[0]);
  ASSERT_TRUE(l);
  const auto m = kernel_module(*l, production_emit_options());
  EXPECT_EQ(m->id, "exprnodes.kernel." + l->structure.hex() + ".fast1.deriv0.nocontract");
  EXPECT_TRUE(m->noContract);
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
