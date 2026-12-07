#include "palladion/reference/reference.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(ReferenceStub, Links) { EXPECT_EQ(palladion::reference::module_name(), "reference"); }
