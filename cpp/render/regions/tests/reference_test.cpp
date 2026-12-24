#include <gtest/gtest.h>

#include <stdexcept>
#include <variant>

#include "palladion/graph/forms.h"
#include "palladion/graph/today.h"
#include "palladion/render/regions/composite.h"
#include "palladion/render/regions/reference.h"

namespace palladion::render::regions {
namespace {

graph::Registry base() {
  graph::Registry r;
  graph::register_today_kinds(r);
  graph::register_engine_forms(r);
  return r;
}

TEST(MotionReference, EveryPipelineUsesTheDefaultArithmeticInItsOwnGroup) {
  auto production = base();
  register_composite(production);
  const auto* pinned = production.implementation("engine.composite", "motion.composite");
  ASSERT_TRUE(pinned);
  for (bool overlay_first : {false, true}) {
    auto r = base();
    if (overlay_first) ASSERT_TRUE(r.add_form(*production.form(kOverlay)));
    ASSERT_NO_THROW(testing::default_contraction(r));
    const auto* control = r.implementation("engine.composite", "control.default-contraction");
    ASSERT_TRUE(control);
    EXPECT_NE(pinned->group_id(), control->group_id());
    EXPECT_EQ(pinned->forms, control->forms);
    for (auto id : {kOverlay, kOverlayTiled, kPicture, kPicking}) {
      ASSERT_NE(r.form(id), nullptr);
      EXPECT_EQ(*production.form(id), *r.form(id));
    }
    ASSERT_EQ(pinned->exec.pipelines.size(), control->exec.pipelines.size());
    ASSERT_FALSE(control->exec.pipelines.empty());
    for (std::size_t k = 0; k < control->exec.pipelines.size(); ++k) {
      const auto& a = std::get<gpu::ComputePipelineDesc>(pinned->exec.pipelines[k]);
      const auto& b = std::get<gpu::ComputePipelineDesc>(control->exec.pipelines[k]);
      EXPECT_EQ(a.entry, b.entry);
      EXPECT_TRUE(a.module->noContract);
      EXPECT_FALSE(b.module->noContract);
      EXPECT_EQ(a.module->msl, "#pragma METAL fp contract(off)\n" + b.module->msl);
    }
  }
}

TEST(MotionReference, ConflictingProducerLayoutIsNotSilentlyAccepted) {
  auto r = base();
  graph::Component wrong;
  wrong.kind = gpu::SlotKind::Bytes;
  wrong.record_bytes = 8;
  wrong.name = "overlay";
  ASSERT_TRUE(r.add_form({kOverlay, {wrong}, "roundHalf"}));
  EXPECT_THROW(testing::default_contraction(r), std::logic_error);
}

}  // namespace
}  // namespace palladion::render::regions
