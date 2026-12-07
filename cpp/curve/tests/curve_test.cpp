#include "palladion/curve/curve.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(CurveStub, Links) { EXPECT_EQ(palladion::curve::module_name(), "curve"); }
