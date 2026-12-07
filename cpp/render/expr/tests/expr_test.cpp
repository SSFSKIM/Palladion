#include "palladion/render/expr/expr.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(RenderExprStub, Links) { EXPECT_EQ(palladion::render::expr::module_name(), "expr"); }
