#include "palladion/daemon/core/core.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(DaemonCoreStub, Links) { EXPECT_EQ(palladion::daemon::core::module_name(), "core"); }
