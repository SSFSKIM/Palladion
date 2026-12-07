#include "palladion/daemon/ipc/ipc.h"

#include <gtest/gtest.h>

static_assert(__cplusplus >= 202302L, "Palladion builds as C++23");

TEST(DaemonIpcStub, Links) { EXPECT_EQ(palladion::daemon::ipc::module_name(), "ipc"); }
