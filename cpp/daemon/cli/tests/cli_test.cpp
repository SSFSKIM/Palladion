#include "palladion/daemon/cli/cli.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(DaemonCliStub, Links) { EXPECT_EQ(palladion::daemon::cli::module_name(), "cli"); }
