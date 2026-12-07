// The evaluator is a field of the resolved preset (FD8), so it is in the preset key, the
// canonical hash of the ResolvedPreset table (FD6). Preset resolution is K2.c's; this
// fills the table by hand.
#include <gtest/gtest.h>

#include "palladion/ir/hash.h"
#include "palladion/render/expr/prepass.h"

namespace schema = palladion::schema;
using namespace palladion::render::expr;

namespace {
std::vector<std::uint8_t> preset(schema::ExprEvaluator e) {
  schema::ResolvedPresetT p;
  p.name = "master-1080p";
  p.settings = std::make_unique<schema::PresetSettingsT>();
  p.settings->output_width = 1920;
  p.settings->output_height = 1080;
  p.settings->samples_3d = 4;
  p.settings->shutter_steps = 1;
  p.settings->expr_evaluator = e;
  flatbuffers::FlatBufferBuilder fbb;
  fbb.ForceDefaults(true);
  fbb.Finish(schema::ResolvedPreset::Pack(fbb, &p));
  return {fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize()};
}
}  // namespace

TEST(PrepassPreset, TheEvaluatorComesFromThePresetAndEntersItsKey) {
  const auto tape = preset(schema::ExprEvaluator::Tape), kernel = preset(schema::ExprEvaluator::Kernel);
  const auto* t = flatbuffers::GetRoot<schema::ResolvedPreset>(tape.data());
  const auto* k = flatbuffers::GetRoot<schema::ResolvedPreset>(kernel.data());
  EXPECT_EQ(evaluator_of(*t), Evaluator::Tape);
  EXPECT_EQ(evaluator_of(*k), Evaluator::Kernel);
  EXPECT_NE(palladion::ir::canonical_hash(*t), palladion::ir::canonical_hash(*k));
}
