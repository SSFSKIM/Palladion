#include "palladion/render/tier0/tier0.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(RenderTier0Stub, Links) { EXPECT_EQ(palladion::render::tier0::module_name(), "tier0"); }
