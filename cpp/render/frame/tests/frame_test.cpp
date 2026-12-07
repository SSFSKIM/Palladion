#include "palladion/render/frame/frame.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(RenderFrameStub, Links) { EXPECT_EQ(palladion::render::frame::module_name(), "frame"); }
