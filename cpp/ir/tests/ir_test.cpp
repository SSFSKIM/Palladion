#include "palladion/ir/ir.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(IrStub, Links) { EXPECT_EQ(palladion::ir::module_name(), "ir"); }
