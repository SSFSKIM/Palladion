#include "palladion/rhi/rhi.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(RhiStub, Links) { EXPECT_EQ(palladion::rhi::module_name(), "rhi"); }
