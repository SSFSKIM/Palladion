#include "palladion/daemon/jobs/jobs.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(DaemonJobsStub, Links) { EXPECT_EQ(palladion::daemon::jobs::module_name(), "jobs"); }
