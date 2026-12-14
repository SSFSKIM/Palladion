// The executor's statement that it runs kernels, checked where it must be true. The cases that compare bytes only
// where kernels run (`if (testkit::runsKernels(*d))`) pass, and the ones that declare it (PLD_GPU_COMPARES_KERNEL_BYTES)
// skip, on a device whose backend says it runs none: right on a trace device, a hole on a GPU. run_battery.sh, whose
// executors all run kernels, says so in the environment (PALLADION_GPU_EXECUTOR_RUNS_KERNELS=1); this case fails a run
// there whose device says otherwise, so both forms rest on a statement the battery checks on hardware. The battery
// knows it is on a battery executor by that variable, not by the executor's name: a trace run of the battery by hand,
// or the flow binary's ctests, set no variable and skip the case, and a GPU run by hand outside the script skips it too.
#include "battery.h"

#include <cstdlib>
#include <cstring>

namespace palladion::gpu::battery {
namespace {

TEST(Executor, SaysItRunsKernels) {
    const char* v = std::getenv("PALLADION_GPU_EXECUTOR_RUNS_KERNELS");
    if (!v || std::strcmp(v, "1") != 0)
        GTEST_SKIP() << "not run by run_battery.sh (PALLADION_GPU_EXECUTOR_RUNS_KERNELS is not 1): nothing says this "
                        "executor runs kernels";
    PLD_GPU_OPEN(d, testkit::options());
    EXPECT_TRUE(testkit::runsKernels(*d))
        << "executor " << testkit::executor() << " is run by run_battery.sh, whose executors all run kernels, and its "
        << "device says it runs none: every case that compares bytes only where kernels run would pass here without "
           "comparing one";
}

}  // namespace
}  // namespace palladion::gpu::battery
