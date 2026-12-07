#include "palladion/daemon/lint/lint.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(DaemonLintStub, Links) { EXPECT_EQ(palladion::daemon::lint::module_name(), "lint"); }
