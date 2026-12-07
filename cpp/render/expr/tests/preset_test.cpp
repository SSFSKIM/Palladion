// The evaluator is a field of the resolved preset (FD8), so it is in the preset key, the
// canonical hash of the ResolvedPreset table (FD6): the built-in presets resolved by K2.c's
// resolution, preview naming the tape and the masters the kernel.
#include <gtest/gtest.h>

#include "palladion/render/expr/prepass.h"
#include "palladion/rhi/preset.h"

namespace rhi = palladion::rhi;
using namespace palladion::render::expr;

namespace {
rhi::ResolvedPreset resolved(const char* name, rhi::Backend backend) {
  rhi::VariantRegistry registry;
  rhi::Caps caps;
  caps.backend = backend;
  caps.sampleCounts = 1 | 4;
  std::string err;
  const auto preset = rhi::builtinPreset(name, registry);
  EXPECT_TRUE(preset) << name;
  auto r = rhi::resolvePreset(*preset, registry, caps, &err);
  EXPECT_TRUE(r) << name << ": " << err;
  return std::move(*r);
}
Evaluator evaluator(const rhi::ResolvedPreset& r) {
  return evaluator_of(*flatbuffers::GetRoot<palladion::schema::ResolvedPreset>(r.buffer.data()));
}
}  // namespace

TEST(PrepassPreset, TheEvaluatorComesFromThePresetAndEntersItsKey) {
  for (rhi::Backend b : {rhi::Backend::Metal, rhi::Backend::Vulkan}) {
    const auto preview = resolved("preview", b), master = resolved("master-1080p", b), master4k = resolved("master-4k", b);
    EXPECT_EQ(evaluator(preview), Evaluator::Tape);
    EXPECT_EQ(evaluator(master), Evaluator::Kernel);
    EXPECT_EQ(evaluator(master4k), Evaluator::Kernel);
    EXPECT_NE(preview.key, master.key);
  }
  // Two presets that differ only in the evaluator have different keys.
  rhi::VariantRegistry registry;
  rhi::Caps caps;
  caps.backend = rhi::Backend::Metal;
  caps.sampleCounts = 1 | 4;
  auto p = *rhi::builtinPreset("master-1080p", registry);
  const auto kernel = *rhi::resolvePreset(p, registry, caps);
  p.settings->expr_evaluator = palladion::schema::ExprEvaluator::Tape;
  const auto tape = *rhi::resolvePreset(p, registry, caps);
  EXPECT_EQ(evaluator(tape), Evaluator::Tape);
  EXPECT_NE(tape.key, kernel.key);
}
