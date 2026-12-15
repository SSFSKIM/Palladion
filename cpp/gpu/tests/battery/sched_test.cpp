// The run-queue wait the delivery watchdog judges a stall by (src/watchdog.h, judgeStall), as the system reports it for
// this process: present, and near zero while every thread of the process sleeps. A reading of the host's scheduler, so
// it runs where asked: run_battery.sh sets PALLADION_GPU_SCHED_TESTS=1 on the gate's hosts (the mini, the L4, and
// lavapipe on palladion-cpu); a MacBook never runs the battery. No device is opened.
#include "battery.h"

#include "../../src/watchdog.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace palladion::gpu::battery {
namespace {

TEST(Watchdog, ASleepingProcessWaitsNearlyNothingToRun) {
    const char* asked = std::getenv("PALLADION_GPU_SCHED_TESTS");
    if (!asked || std::strcmp(asked, "1") != 0) GTEST_SKIP() << "reads the host's scheduler: run_battery.sh asks for it";
#if !defined(__linux__) && !defined(__APPLE__)
    GTEST_SKIP() << "no run-queue wait on this system";
#endif
    ASSERT_TRUE(detail::runWaitSource()) << "the system reports no run-queue wait for this process";
    const uint64_t before = detail::processRunWaitNs();
    std::this_thread::sleep_for(std::chrono::seconds(1));
    const uint64_t after = detail::processRunWaitNs();
    ASSERT_NE(after, detail::kNoRunWait);
    const uint64_t waited = after > before ? after - before : 0;
    std::printf("[gpu-battery] %s: a sleeping process waited %.3f ms to run over 1 s\n", testkit::executor().c_str(),
                double(waited) / 1e6);
    // A twentieth of the interval: wake latencies on a loaded host are milliseconds; a figure that counted time on a
    // core, or a process kept runnable, reads near the whole second.
    EXPECT_LT(waited, 50'000'000u);
}

}  // namespace
}  // namespace palladion::gpu::battery
