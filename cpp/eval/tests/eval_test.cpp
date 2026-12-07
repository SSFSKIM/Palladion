#include "palladion/eval/eval.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(EvalStub, Links) { EXPECT_EQ(palladion::eval::module_name(), "eval"); }
