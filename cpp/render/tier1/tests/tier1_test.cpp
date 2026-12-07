#include "palladion/render/tier1/tier1.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(RenderTier1Stub, Links) { EXPECT_EQ(palladion::render::tier1::module_name(), "tier1"); }
