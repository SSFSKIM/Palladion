#include "palladion/render/delegate/delegate.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(RenderDelegateStub, Links) { EXPECT_EQ(palladion::render::delegate::module_name(), "delegate"); }
